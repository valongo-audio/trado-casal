#pragma once

// Local-only, zero-telemetry diagnostic log for Valongo Audio plugins.
//
// Contract:
//   - Writes only on the JUCE message thread. Never call from processBlock.
//   - Bounded rotating UTF-8 text files: <file> and <file>.1 (at most 2 files, <= kDefaultMaxFileBytes each).
//   - Sanitizes the user's home directory prefix ($HOME / userHomeDirectory, %USERPROFILE% on Windows) to "~" so user names are
//     never written. On Windows the match ignores case and takes either slash.
//   - Lazy: constructing a Logger creates no directories or files; disk I/O only happens when log() is called.
//   - Resilient: never throws, never crashes the host; read-only or unavailable paths fail silently and return false.
//   - Zero networking: uses local files only.
#include <juce_events/juce_events.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace diaglog
{
inline constexpr juce::int64 kDefaultMaxFileBytes = 256 * 1024; // 256 KB per file, 2 files max (~512 KB total)
inline constexpr int kMaxFiles = 2;                             // active log + ".1" backup
inline constexpr int kMaxMessageChars = 2048;                   // cap individual messages so one line cannot blow past the file limit

enum class Level
{
    info,
    warn,
    error
};

inline const char* levelTag (Level level) noexcept
{
    switch (level)
    {
        case Level::info:  return "INFO";
        case Level::warn:  return "WARN";
        case Level::error: return "ERROR";
    }
    return "INFO";
}

/** Rotated backup file sibling, e.g. .../Trado/Logs/trado.log.1. */
inline juce::File backupFileFor (const juce::File& activeFile)
{
    return activeFile == juce::File() ? juce::File() : activeFile.getSiblingFile (activeFile.getFileName() + ".1");
}

namespace detail
{
    inline bool isPathNameChar (juce::juce_wchar c) noexcept
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
            || c == '_' || c == '-' || c == '.';
    }

    inline juce::String stripTrailingSlashes (juce::String path)
    {
        while (path.length() > 1 && (path.endsWithChar ('/') || path.endsWithChar ('\\')))
            path = path.dropLastCharacters (1);
        return path;
    }

    inline juce::String replaceHomePrefix (const juce::String& text, const juce::String& rawHome)
    {
        const auto home = stripTrailingSlashes (rawHome.trim());
        const auto find = [&text, &home] (int from)
        {
#if defined(_WIN32)
            return text.indexOfIgnoreCase (from, home); // Windows paths
#else
            return text.indexOf (from, home);
#endif
        };
        if (home.length() <= 1 || find (0) < 0)
            return text;

        juce::String out;
        out.preallocateBytes (static_cast<size_t> (text.getNumBytesAsUTF8()) + 16);

        int pos = 0;
        const int homeLen = home.length();
        const int totalLen = text.length();

        while (pos < totalLen)
        {
            const int found = find (pos);
            if (found < 0)
            {
                out += text.substring (pos);
                break;
            }

            const int after = found + homeLen;
            const bool rightBoundary = (after >= totalLen) || ! isPathNameChar (text[after]);
            const bool leftBoundary = (found == 0) || ! isPathNameChar (text[found - 1]);

            if (leftBoundary && rightBoundary)
            {
                out += text.substring (pos, found);
                out += "~";
                pos = after;
            }
            else
            {
                out += text.substring (pos, after);
                pos = after;
            }
        }

        return out;
    }

    inline juce::String flattenSingleLine (const juce::String& text)
    {
        juce::String out;
        out.preallocateBytes (static_cast<size_t> (text.getNumBytesAsUTF8()));
        bool prevSpace = false;

        for (auto it = text.getCharPointer(); ! it.isEmpty(); ++it)
        {
            const auto c = *it;
            if (c == '\r' || c == '\n' || c == '\t')
            {
                if (! prevSpace)
                {
                    out += ' ';
                    prevSpace = true;
                }
            }
            else if (c >= 0x20 && c != 0x7f)
            {
                out += c;
                prevSpace = false;
            }
        }

        return out.trim();
    }

    // Both plugin formats and all hosts share this directory. Lock it without creating a third file.
#if defined(_WIN32)
    // A named mutex of the folder: a folder cannot be locked on Windows.
    struct DirectoryLock
    {
        explicit DirectoryLock (const juce::File& dir)
            : mutex (CreateMutexW (nullptr, FALSE,
                                   ("Local\\ValongoDiagLog." + juce::String::toHexString (dir.getFullPathName().toLowerCase().hashCode64()))
                                       .toWideCharPointer())),
              acquired (mutex != nullptr && owns (WaitForSingleObject (mutex, 0)))
        {
        }

        ~DirectoryLock()
        {
            if (acquired)
                ReleaseMutex (mutex);
            if (mutex != nullptr)
                CloseHandle (mutex);
        }

        static bool owns (DWORD wait) noexcept { return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED; }

        const HANDLE mutex;
        const bool acquired;
        JUCE_DECLARE_NON_COPYABLE (DirectoryLock)
    };
#else
    struct DirectoryLock
    {
        explicit DirectoryLock (const juce::File& dir)
            : descriptor (::open (dir.getFullPathName().toRawUTF8(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)),
              acquired (descriptor >= 0 && ::flock (descriptor, LOCK_EX | LOCK_NB) == 0)
        {
        }

        ~DirectoryLock() { if (descriptor >= 0) ::close (descriptor); }

        const int descriptor;
        const bool acquired;
        JUCE_DECLARE_NON_COPYABLE (DirectoryLock)
    };
#endif

    // Replaces `to` with `from` in one step; an existing `to` file is overwritten.
    inline bool replaceByRename (const juce::File& from, const juce::File& to) noexcept
    {
#if defined(_WIN32)
        return MoveFileExW (from.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(),
                            MOVEFILE_REPLACE_EXISTING) != 0;
#else
        return std::rename (from.getFullPathName().toRawUTF8(), to.getFullPathName().toRawUTF8()) == 0;
#endif
    }
} // namespace detail

/** Replaces occurrences of the user's home directory path (both explicit `homeOverride` if provided,
    or JUCE's userHomeDirectory and $HOME) with "~". */
inline juce::String sanitizePaths (const juce::String& text, const juce::String& homeOverride = {})
{
    if (text.isEmpty())
        return text;

    // A Windows home also shows up with forward slashes (file:// links, chat text).
    const auto replace = [] (juce::String in, const juce::String& home)
    {
        in = detail::replaceHomePrefix (in, home);
#if defined(_WIN32)
        in = detail::replaceHomePrefix (in, home.replaceCharacter ('\\', '/'));
#endif
        return in;
    };

    if (homeOverride.isNotEmpty())
        return replace (text, homeOverride);

    juce::String out = text;
    const auto juceHome = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
    out = replace (out, juceHome);

#if defined(_WIN32)
    const auto envHome = juce::SystemStats::getEnvironmentVariable ("USERPROFILE", {});
#else
    const auto envHome = juce::SystemStats::getEnvironmentVariable ("HOME", {});
#endif
    if (envHome.isNotEmpty() && envHome != juceHome)
        out = replace (out, envHome);

    return out;
}

/** Escapes and wraps a value in quotes for concise key="value" structured fields, keeping logs single-line. */
inline juce::String quoteField (const juce::String& value, const juce::String& homeOverride = {})
{
    auto clean = detail::flattenSingleLine (sanitizePaths (value, homeOverride));
    clean = clean.replace ("\"", "'");
    if (clean.length() > 512)
        clean = clean.substring (0, 509) + "...";
    return "\"" + clean + "\"";
}

/** Formats one sanitized log line with an ISO 8601 timestamp, ending with '\n'. */
inline juce::String formatLine (Level level,
                                const juce::String& category,
                                const juce::String& message,
                                const juce::String& homeOverride = {},
                                juce::Time timestamp = juce::Time::getCurrentTime())
{
    const auto iso = timestamp.toISO8601 (true);
    const auto cat = detail::flattenSingleLine (category.isEmpty() ? juce::String ("general") : sanitizePaths (category, homeOverride));
    auto msg = detail::flattenSingleLine (sanitizePaths (message, homeOverride));
    if (msg.length() > kMaxMessageChars)
        msg = msg.substring (0, kMaxMessageChars - 3) + "...";

    juce::String line;
    line << iso << " " << levelTag (level) << " " << cat;
    if (msg.isNotEmpty())
        line << " " << msg;
    line << "\n";
    return line;
}

/** Appends a single sanitized UTF-8 line to `activeFile`, rotating to `<activeFile>.1` when the
    file would exceed `maxFileBytes`. Never throws; returns false silently on any I/O failure.
    Calls from outside the JUCE message thread return false before doing file I/O. */
inline bool appendLine (const juce::File& activeFile,
                        Level level,
                        const juce::String& category,
                        const juce::String& message,
                        juce::int64 maxFileBytes = kDefaultMaxFileBytes,
                        const juce::String& homeOverride = {}) noexcept
{
    if (! juce::MessageManager::existsAndIsCurrentThread())
        return false;

    try
    {
        if (activeFile == juce::File())
            return false;

        const juce::int64 limit = std::max<juce::int64> (128, maxFileBytes);
        auto line = formatLine (level, category, message, homeOverride);

        // Enforce strict per-file bound even when tests pass a small maxFileBytes.
        const auto utf8Size = static_cast<juce::int64> (line.getNumBytesAsUTF8());
        if (utf8Size > limit)
        {
            const auto keep = static_cast<int> (std::max<juce::int64> (1, limit - 1));
            line = line.substring (0, keep);
            while (static_cast<juce::int64> (line.getNumBytesAsUTF8()) + 1 > limit && line.isNotEmpty())
                line = line.dropLastCharacters (1);
            line += "\n";
        }

        const auto lineBytes = static_cast<juce::int64> (line.getNumBytesAsUTF8());
        const auto parent = activeFile.getParentDirectory();
        if (parent == juce::File())
            return false;

        if (! parent.isDirectory() && ! parent.createDirectory().wasOk())
            return false;

        const detail::DirectoryLock lock (parent);
        if (! lock.acquired || activeFile.isDirectory() || activeFile.isSymbolicLink())
            return false;

        const auto currentSize = activeFile.getSize();
        if (currentSize > limit)
        {
            if (! activeFile.deleteFile())
                return false;
        }
        else if (currentSize > limit - lineBytes)
        {
            const auto backup = backupFileFor (activeFile);
            // Atomically replace the backup. If rotation fails, leave the existing log intact.
            if (backup.isSymbolicLink() || ! detail::replaceByRename (activeFile, backup))
                return false;
        }

        juce::FileOutputStream out (activeFile);
        if (! out.openedOk())
            return false;

        const bool wrote = out.write (line.toRawUTF8(), static_cast<size_t> (lineBytes));
        out.flush();
        return wrote && out.getStatus().wasOk();
    }
    catch (...)
    {
        return false;
    }
}

/** Lightweight, lazy per-instance handle to a bounded local diagnostic log.
    Disabled by default (no file path -> no I/O), so tools and unit tests never touch user logs
    unless explicitly configured via configure(). */
class Logger
{
public:
    Logger() = default;

    void configure (const juce::File& file,
                    juce::int64 maxBytes = kDefaultMaxFileBytes,
                    const juce::String& homeOverride = {}) noexcept
    {
        try
        {
            targetFile = file;
            maxFileBytes = std::max<juce::int64> (128, maxBytes);
            home = homeOverride;
        }
        catch (...)
        {
            targetFile = juce::File();
        }
    }

    void disable() noexcept
    {
        try
        {
            targetFile = juce::File();
        }
        catch (...)
        {
        }
    }

    bool isEnabled() const noexcept { return targetFile != juce::File(); }
    const juce::File& getFile() const noexcept { return targetFile; }

    bool log (Level level, const juce::String& category, const juce::String& message) const noexcept
    {
        if (! juce::MessageManager::existsAndIsCurrentThread() || targetFile == juce::File())
            return false;
        return appendLine (targetFile, level, category, message, maxFileBytes, home);
    }

    bool info (const juce::String& category, const juce::String& message) const noexcept  { return log (Level::info, category, message); }
    bool warn (const juce::String& category, const juce::String& message) const noexcept  { return log (Level::warn, category, message); }
    bool error (const juce::String& category, const juce::String& message) const noexcept { return log (Level::error, category, message); }

private:
    juce::File targetFile;
    juce::int64 maxFileBytes = kDefaultMaxFileBytes;
    juce::String home;
};
} // namespace diaglog
