#pragma once

// pazo-link: what Pazo runs to see and drive the live instances over the Link bus (Casal C136, Trado D144; E78.2). No JUCE.
// The logic lives here so the tests can drive it against their own segment and folder; tools/pazo_link.cpp is only main().
//
//   list  the live slots.
//   pull  bumps pullGeneration and waits for each instance's snapshot, live/<id>.json (.xml for Reza); returns the index.
//         The snapshots stay on disk: Pazo reads and deletes them.
//   push  bumps pushGeneration and waits for live/<id>.ack.json of every id with a patch (live/<id>.patch.json or .xml); returns
//         the acknowledgements and deletes them.
//
// Every command prints one JSON object; the contract is the one pazo/src/pazo/link.py reads. In it active_part is 1-based (the
// bus holds it 0-based). pull and push hold a lock on live/.lock. Snapshots and acknowledgements carry "gen", the generation that
// asked for them: one of another generation is ignored and deleted. Paths are UTF-8 strings (Windows included).

#include "LinkBus.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if ! defined(_WIN32)
#include <sys/file.h>
#endif
// LinkBus.h brings <windows.h> on Windows.

namespace pazolink
{
// Helper contract spoken to Pazo (same number as pazo-midi's kContract; Pazo's HELPER_CONTRACT_VERSION).
inline constexpr int kContract = 1;
inline constexpr int kExitOk = 0;
inline constexpr int kExitError = 1;
inline constexpr int kExitNoBus = 2;
inline constexpr int kExitBusy = 3;

struct Options
{
    std::string segment;   // shm name of the bus
    std::string liveDir;   // the exchange folder
    int pullWaitMs = 2000;
    int pushWaitMs = 500;
    int pollMs = 5;
};

struct Result
{
    int exitCode = kExitOk;
    std::string json;
};

// --- A little JSON ----------------------------------------------------------------------------------------------------------

inline std::string quoted (std::string_view s)
{
    std::string out = "\"";
    for (const char c : s)
    {
        if (c == '"' || c == '\\')
        {
            out += '\\';
            out += c;
        }
        else if (static_cast<unsigned char> (c) < 0x20)
        {
            char buffer[8];
            std::snprintf (buffer, sizeof (buffer), "\\u%04x", static_cast<unsigned> (c));
            out += buffer;
        }
        else
            out += c;
    }
    return out + '"';
}

namespace json
{
inline void skipSpace (std::string_view s, size_t& i)
{
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
}

inline bool skipString (std::string_view s, size_t& i)
{
    if (i >= s.size() || s[i] != '"')
        return false;
    for (++i; i < s.size(); ++i)
    {
        if (s[i] == '\\')
            ++i;
        else if (s[i] == '"')
        {
            ++i;
            return true;
        }
        else if (static_cast<unsigned char> (s[i]) < 0x20)
            return false;
    }
    return false;
}

// Moves i past one value; false if the text there is not one. `topKey`, when the value is an object, receives the raw text of that
// member's value.
inline bool skipValue (std::string_view s, size_t& i, int depth = 0, std::string_view topKey = {}, std::string_view* found = nullptr)
{
    skipSpace (s, i);
    if (i >= s.size() || depth > 64)
        return false;

    if (s[i] == '"')
        return skipString (s, i);

    if (s[i] == '{' || s[i] == '[')
    {
        const bool object = s[i] == '{';
        const char close = object ? '}' : ']';
        ++i;
        skipSpace (s, i);
        if (i < s.size() && s[i] == close)
        {
            ++i;
            return true;
        }
        while (i < s.size())
        {
            std::string_view key;
            if (object)
            {
                skipSpace (s, i);
                const size_t keyStart = i;
                if (! skipString (s, i))
                    return false;
                key = s.substr (keyStart + 1, i - keyStart - 2);
                skipSpace (s, i);
                if (i >= s.size() || s[i++] != ':')
                    return false;
            }
            skipSpace (s, i);
            const size_t valueStart = i;
            if (! skipValue (s, i, depth + 1))
                return false;
            if (found != nullptr && object && key == topKey)
                *found = s.substr (valueStart, i - valueStart);
            skipSpace (s, i);
            if (i >= s.size())
                return false;
            if (s[i] == close)
            {
                ++i;
                return true;
            }
            if (s[i++] != ',')
                return false;
        }
        return false;
    }

    for (const std::string_view word : { std::string_view ("true"), std::string_view ("false"), std::string_view ("null") })
        if (s.substr (i, word.size()) == word)
        {
            i += word.size();
            return true;
        }

    const size_t start = i;
    while (i < s.size() && std::string_view ("+-.eE0123456789").find (s[i]) != std::string_view::npos)
        ++i;
    return i > start;
}

// The document without a BOM or surrounding space if it is one well-formed object, otherwise empty. `member` receives the raw
// value of the top-level `key` (empty if it is not there).
inline std::string_view object (std::string_view text, std::string_view key, std::string_view& member)
{
    if (text.substr (0, 3) == "\xef\xbb\xbf")
        text.remove_prefix (3);
    size_t i = 0;
    skipSpace (text, i);
    const size_t start = i;
    member = {};
    if (i >= text.size() || text[i] != '{' || ! skipValue (text, i, 0, key, &member))
        return {};
    const size_t end = i;
    skipSpace (text, i);
    return i == text.size() ? text.substr (start, end - start) : std::string_view();
}
} // namespace json

// The value of `name` in the root element's start tag, or empty.
inline std::string_view xmlRootAttribute (std::string_view xml, std::string_view name)
{
    size_t start = 0;
    for (;;)
    {
        start = xml.find ('<', start);
        if (start == std::string_view::npos || start + 1 >= xml.size())
            return {};
        if (xml[start + 1] != '?' && xml[start + 1] != '!')
            break;
        ++start;
    }
    const std::string_view tag = xml.substr (start, xml.find ('>', start) - start);
    const std::string needle = std::string (name) + "=\"";
    for (size_t at = tag.find (needle); at != std::string_view::npos; at = tag.find (needle, at + 1))
    {
        if (at == 0 || (tag[at - 1] != ' ' && tag[at - 1] != '\n' && tag[at - 1] != '\t' && tag[at - 1] != '\r'))
            continue;
        const size_t from = at + needle.size();
        const size_t to = tag.find ('"', from);
        return to == std::string_view::npos ? std::string_view() : tag.substr (from, to - from);
    }
    return {};
}

// --- Files ------------------------------------------------------------------------------------------------------------------

inline std::filesystem::path fsPath (const std::string& utf8) { return std::filesystem::u8path (utf8); }

inline void sleepMs (int ms) { std::this_thread::sleep_for (std::chrono::milliseconds (ms)); }

inline bool readFile (const std::string& path, std::string& out)
{
    std::ifstream in (fsPath (path), std::ios::binary);
    if (! in)
        return false;
    out.assign (std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>());
    return true;
}

inline void removeFile (const std::string& path)
{
    std::error_code error;
    std::filesystem::remove (fsPath (path), error);
}

inline bool makeDirectories (const std::string& path)
{
#if defined(_WIN32)
    std::error_code error;
    std::filesystem::create_directories (fsPath (path), error);
    return std::filesystem::is_directory (fsPath (path), error);
#else
    for (size_t slash = path.find ('/', 1); slash != std::string::npos; slash = path.find ('/', slash + 1))
        mkdir (path.substr (0, slash).c_str(), 0700);
    mkdir (path.c_str(), 0700);
    struct stat st {};
    return stat (path.c_str(), &st) == 0 && S_ISDIR (st.st_mode);
#endif
}

inline bool endsWith (std::string_view s, std::string_view suffix)
{
    return s.size() >= suffix.size() && s.substr (s.size() - suffix.size()) == suffix;
}

// The visible file names in the folder, sorted.
inline std::vector<std::string> fileNames (const std::string& dir)
{
    std::vector<std::string> names;
    std::error_code error;
    for (std::filesystem::directory_iterator it (fsPath (dir), error), end; ! error && it != end; it.increment (error))
    {
        const std::string name = it->path().filename().u8string();
        if (! name.empty() && name[0] != '.')
            names.push_back (name);
    }
    std::sort (names.begin(), names.end());
    return names;
}

// Anything an earlier run left behind that is not a patch: snapshots and acknowledgements (the counters restart with the machine,
// so "gen" alone would not tell an old one apart).
inline void sweepAnswers (const std::string& dir)
{
    for (const auto& name : fileNames (dir))
        if (name.find (".patch.") == std::string::npos && (endsWith (name, ".json") || endsWith (name, ".xml")))
            removeFile (dir + "/" + name);
}

// An exclusive, non-blocking lock on a file, released with the object.
class Lock
{
public:
#if defined(_WIN32)
    explicit Lock (const std::string& path)
        : file_ (CreateFileW (fsPath (path).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr))
    {
        if (file_ == INVALID_HANDLE_VALUE)
            return;
        OVERLAPPED region {};
        held_ = LockFileEx (file_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &region) != 0;
        busy_ = ! held_ && GetLastError() == ERROR_LOCK_VIOLATION;
    }
    ~Lock()
    {
        if (file_ == INVALID_HANDLE_VALUE)
            return;
        if (held_)
        {
            OVERLAPPED region {};
            UnlockFileEx (file_, 0, 1, 0, &region);
        }
        CloseHandle (file_);
    }
#else
    explicit Lock (const std::string& path) : fd_ (::open (path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600))
    {
        held_ = fd_ >= 0 && flock (fd_, LOCK_EX | LOCK_NB) == 0;
        busy_ = fd_ >= 0 && ! held_ && errno == EWOULDBLOCK;
    }
    ~Lock()
    {
        if (fd_ >= 0)
            ::close (fd_); // releases the flock
    }
#endif
    Lock (const Lock&) = delete;
    Lock& operator= (const Lock&) = delete;

    bool held() const noexcept { return held_; }
    bool busy() const noexcept { return busy_; }

private:
#if defined(_WIN32)
    HANDLE file_ = INVALID_HANDLE_VALUE;
#else
    int fd_;
#endif
    bool held_ = false, busy_ = false;
};

// --- Instances --------------------------------------------------------------------------------------------------------------

// An id becomes a file name: the characters Pazo accepts.
inline bool safeId (std::string_view id)
{
    if (id.empty() || id == "." || id == "..")
        return false;
    return std::all_of (id.begin(), id.end(), [] (char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    });
}

inline const char* kindName (linkbus::Kind kind)
{
    switch (kind)
    {
        case linkbus::Kind::casal: return "casal";
        case linkbus::Kind::trado: return "trado";
        case linkbus::Kind::reza:  return "reza";
        case linkbus::Kind::none:  break;
    }
    return nullptr;
}

inline std::vector<linkbus::Presence> liveInstances (const linkbus::Bus& bus)
{
    std::vector<linkbus::Presence> out;
    const int64_t now = linkbus::nowMs();
    for (int i = 0; i < linkbus::kSlots; ++i)
    {
        if (bus.ownerOf (i) == 0 || ! linkbus::isLiveHeartbeat (bus.heartbeatOf (i), now))
            continue;
        linkbus::Presence p;
        uint32_t seen = linkbus::kNeverSeen;
        if (bus.read (i, seen, p) != linkbus::ReadResult::changed || kindName (p.kind) == nullptr || ! safeId (p.idView()))
            continue;
        if (std::none_of (out.begin(), out.end(), [&p] (const linkbus::Presence& o) { return o.idView() == p.idView(); }))
            out.push_back (p);
    }
    return out;
}

// The members of one instance's object, without the braces.
inline std::string instanceFields (const linkbus::Presence& p)
{
    return "\"id\":" + pazolink::quoted (p.idView())
         + ",\"kind\":" + pazolink::quoted (kindName (p.kind))
         + ",\"track\":" + pazolink::quoted (p.trackView())
         + ",\"song_name\":" + pazolink::quoted (p.songNameView())
         + ",\"active_part\":" + std::to_string (p.activePart + 1)
         + ",\"song_mode\":" + (p.songMode != 0 ? "true" : "false")
         + ",\"playing\":" + (p.playing != 0 ? "true" : "false")
         + ",\"edit_rev\":" + std::to_string (p.editRev);
}

// --- Commands ---------------------------------------------------------------------------------------------------------------

inline Result failure (int exitCode, const char* status, const std::string& message)
{
    return { exitCode, "{\"status\":" + pazolink::quoted (status) + ",\"error\":" + pazolink::quoted (message) + "}" };
}

inline bool openBus (linkbus::Bus& bus, const std::string& segment)
{
    bus.open (segment.c_str(), linkbus::nowMs());
    while (bus.state() == linkbus::OpenState::waiting)
    {
        sleepMs (5);
        bus.poll (linkbus::nowMs());
    }
    return bus.ready();
}

inline Result list (const linkbus::Bus& bus)
{
    std::string out;
    for (const auto& p : liveInstances (bus))
        out += (out.empty() ? "{" : ",{") + instanceFields (p) + "}";
    return { kExitOk, "{\"status\":\"ok\",\"instances\":[" + out + "]}" };
}

inline Result pull (linkbus::Bus& bus, const Options& options)
{
    const auto instances = liveInstances (bus);
    sweepAnswers (options.liveDir);
    bus.bump (linkbus::Generation::pull);
    const uint64_t gen = bus.generation (linkbus::Generation::pull);
    const std::string genText = std::to_string (gen);

    std::vector<std::string> files (instances.size());
    const int64_t deadline = linkbus::nowMs() + options.pullWaitMs;
    for (;;)
    {
        size_t arrived = 0;
        for (size_t i = 0; i < instances.size(); ++i)
        {
            if (files[i].empty())
            {
                const bool xml = instances[i].kind == linkbus::Kind::reza;
                const std::string name = std::string (instances[i].idView()) + (xml ? ".xml" : ".json");
                const std::string path = options.liveDir + "/" + name;
                std::string text;
                if (readFile (path, text))
                {
                    std::string_view fileGen;
                    if (xml)
                    {
                        fileGen = xmlRootAttribute (text, "gen");
                        if (fileGen.empty())
                            fileGen = xmlRootAttribute (text, "pazoGen");
                    }
                    else if (json::object (text, "gen", fileGen).empty())
                        fileGen = {};
                    if (fileGen == genText)
                        files[i] = name;
                    else
                        removeFile (path);
                }
            }
            arrived += files[i].empty() ? 0 : 1;
        }
        if (arrived == instances.size() || linkbus::nowMs() >= deadline)
            break;
        sleepMs (options.pollMs);
    }

    // An instance that did not answer is listed without "file": Pazo reports it.
    std::string out;
    for (size_t i = 0; i < instances.size(); ++i)
    {
        out += (out.empty() ? "{" : ",{") + instanceFields (instances[i]);
        if (! files[i].empty())
            out += ",\"file\":" + pazolink::quoted (files[i]);
        out += "}";
    }
    return { kExitOk, "{\"status\":\"ok\",\"gen\":" + genText + ",\"instances\":[" + out + "]}" };
}

inline Result push (linkbus::Bus& bus, const Options& options)
{
    struct Waiting
    {
        std::string id, ack;
        bool live;
    };

    const auto instances = liveInstances (bus);
    std::vector<Waiting> waiting;
    std::vector<std::string> patches;
    for (const auto& name : fileNames (options.liveDir))
    {
        const size_t at = name.find (".patch.");
        if (at == std::string::npos || (! endsWith (name, ".patch.json") && ! endsWith (name, ".patch.xml")))
            continue;
        patches.push_back (name);
        const std::string id = name.substr (0, at);
        if (! safeId (id) || std::any_of (waiting.begin(), waiting.end(), [&id] (const Waiting& w) { return w.id == id; }))
            continue;
        const bool live = std::any_of (instances.begin(), instances.end(), [&id] (const linkbus::Presence& p) { return p.idView() == id; });
        waiting.push_back ({ id, {}, live });
    }

    sweepAnswers (options.liveDir);
    bus.bump (linkbus::Generation::push);
    const std::string genText = std::to_string (bus.generation (linkbus::Generation::push));

    const int64_t deadline = linkbus::nowMs() + options.pushWaitMs;
    for (;;)
    {
        size_t pending = 0;
        for (auto& w : waiting)
        {
            if (w.ack.empty())
            {
                const std::string path = options.liveDir + "/" + w.id + ".ack.json";
                std::string text;
                if (readFile (path, text))
                {
                    std::string_view ackGen;
                    const std::string_view ack = json::object (text, "gen", ackGen);
                    if (! ack.empty() && ackGen == genText)
                        w.ack = ack;
                    removeFile (path);
                }
            }
            pending += w.live && w.ack.empty() ? 1 : 0;
        }
        if (pending == 0 || linkbus::nowMs() >= deadline)
            break;
        sleepMs (options.pollMs);
    }

    // A patch nobody took is removed, so that a later push cannot apply it after Pazo was told "timeout".
    for (const auto& name : patches)
        removeFile (options.liveDir + "/" + name);

    std::string out;
    for (const auto& w : waiting)
        out += (out.empty() ? "" : ",") + pazolink::quoted (w.id) + ":"
             + (w.ack.empty() ? "{\"status\":\"timeout\",\"gen\":" + genText + "}" : w.ack);
    return { kExitOk, "{\"status\":\"ok\",\"gen\":" + genText + ",\"results\":{" + out + "}}" };
}

inline Result run (std::string_view command, const Options& options)
{
    if (command != "list" && command != "pull" && command != "push")
        return failure (kExitError, "error", "usage: pazo-link list|pull|push");

    linkbus::Bus bus;
    if (! openBus (bus, options.segment))
        return failure (kExitNoBus, "bridge_unavailable", "No Link bus available.");
    if (command == "list")
        return list (bus);

    if (! makeDirectories (options.liveDir))
        return failure (kExitError, "error", "Cannot create " + options.liveDir);
    const Lock lock (options.liveDir + "/.lock");
    if (lock.busy())
        return failure (kExitBusy, "busy", "Another Pazo session is using the live bridge (live/.lock held).");
    if (! lock.held())
        return failure (kExitError, "error", "Cannot lock " + options.liveDir + "/.lock");

    return command == "pull" ? pull (bus, options) : push (bus, options);
}
} // namespace pazolink
