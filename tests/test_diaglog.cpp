#include "check.h"

#include "DiagLog.h"

#include <thread>
#if ! defined(_WIN32)
#include <sys/stat.h>
#endif
#include "TestPlatform.h"

namespace
{
struct TempDir
{
    juce::ScopedJuceInitialiser_GUI messageManager;
    juce::File dir;

    explicit TempDir (const char* tag)
    {
        static int seq = 0;
        dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile ("trado-diaglog-" + juce::String (tag) + "-" + juce::String (static_cast<int> (testProcessId()))
                                 + "-" + juce::String (++seq));
        dir.deleteRecursively();
        dir.createDirectory();
    }

    ~TempDir()
    {
#if ! defined(_WIN32)
        // Restore writable permissions on any read-only subdir before deleting.
        for (const auto& entry : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFilesAndDirectories))
            ::chmod (entry.getFile().getFullPathName().toRawUTF8(), 0755);
        ::chmod (dir.getFullPathName().toRawUTF8(), 0755);
#endif
        dir.deleteRecursively();
    }
};
} // namespace

TEST (diaglog_lazy_init_creates_nothing_until_logged)
{
    TempDir tmp ("lazy");
    const auto logFile = tmp.dir.getChildFile ("Logs").getChildFile ("trado.log");

    diaglog::Logger logger;
    CHECK (! logger.isEnabled());
    CHECK (! logger.info ("startup", "should be ignored while disabled"));
    CHECK (! logFile.getParentDirectory().exists());

    logger.configure (logFile);
    CHECK (logger.isEnabled());
    // Still lazy: configuring does not touch the disk until a real event is written.
    CHECK (! logFile.getParentDirectory().exists());
    CHECK (! logFile.existsAsFile());

    bool wroteOnWorker = true;
    std::thread worker ([&] { wroteOnWorker = logger.info ("startup", "worker event"); });
    worker.join();
    CHECK (! wroteOnWorker);
    CHECK (! logFile.getParentDirectory().exists());

    CHECK (logger.info ("startup", "version=1.0.0 format=VST3"));
    CHECK (logFile.existsAsFile());
    const auto text = logFile.loadFileAsString();
    CHECK (text.contains ("INFO startup version=1.0.0 format=VST3"));
}

TEST (diaglog_sanitizes_home_paths_and_flattens_newlines)
{
    const juce::String fakeHome ("/Users/secretperson");

    CHECK (diaglog::sanitizePaths ("/Users/secretperson/Library/Application Support/Valongo Audio/Trado", fakeHome)
           == "~/Library/Application Support/Valongo Audio/Trado");
    CHECK (diaglog::sanitizePaths ("dir=\"/Users/secretperson\" file=/Users/secretperson/song.tradosong", fakeHome)
           == "dir=\"~\" file=~/song.tradosong");
    CHECK (diaglog::sanitizePaths ("file:///Users/secretperson/Music/kit.xml", fakeHome)
           == "file://~/Music/kit.xml");
    // Must not corrupt another username sharing the same prefix.
    CHECK (diaglog::sanitizePaths ("/Users/secretperson2/file.txt", fakeHome)
           == "/Users/secretperson2/file.txt");

    // Default home sanitization strips the real home directory.
    const auto realHome = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
    if (realHome.length() > 1)
    {
        const auto sanitized = diaglog::sanitizePaths ("path=" + realHome + "/Documents/test.tradosong");
        CHECK (sanitized == "path=~/Documents/test.tradosong");
        CHECK (! sanitized.contains (realHome));
    }

    // Multiline messages are flattened into a single UTF-8 line.
    const auto line = diaglog::formatLine (diaglog::Level::warn, "song.import",
                                           "failed\npath=/Users/secretperson/bad.tradosong\r\ndetail=\"bad\"",
                                           fakeHome);
    CHECK (line.endsWithChar ('\n'));
    CHECK (line.dropLastCharacters (1).indexOfAnyOf ("\r\n") < 0);
    CHECK (! line.contains ("secretperson"));
    CHECK (line.contains ("~/bad.tradosong"));
}

TEST (diaglog_rotates_and_enforces_size_and_file_count_bounds)
{
    TempDir tmp ("rotate");
    const auto logsDir = tmp.dir.getChildFile ("Logs");
    const auto active = logsDir.getChildFile ("trado.log");
    const auto backup = diaglog::backupFileFor (active);

    constexpr juce::int64 kCap = 512;
    diaglog::Logger logger;
    logger.configure (active, kCap, "/Users/alice");

    for (int i = 0; i < 40; ++i)
    {
        CHECK (logger.warn ("state.load",
                            "entry=" + juce::String (i) + " path=/Users/alice/Projects/song_" + juce::String (i) + ".tradosong"));
    }

    CHECK (active.existsAsFile());
    CHECK (backup.existsAsFile());
    CHECK (active.getSize() > 0 && active.getSize() <= kCap);
    CHECK (backup.getSize() > 0 && backup.getSize() <= kCap);

    // At most 2 files in the Logs directory (trado.log and trado.log.1).
    int fileCount = 0;
    for (const auto& entry : juce::RangedDirectoryIterator (logsDir, false, "*", juce::File::findFiles))
    {
        const auto name = entry.getFile().getFileName();
        CHECK (name == "trado.log" || name == "trado.log.1");
        ++fileCount;
    }
    CHECK (fileCount == 2);

    const auto activeText = active.loadFileAsString();
    const auto backupText = backup.loadFileAsString();
    CHECK (activeText.contains ("entry=39"));
    CHECK (! activeText.contains ("alice"));
    CHECK (! backupText.contains ("alice"));
    CHECK (activeText.contains ("~/Projects/song_39.tradosong"));
}

TEST (diaglog_fails_silently_on_readonly_or_invalid_paths)
{
    TempDir tmp ("readonly");

    // Case 1: parent path is a regular file, so Logs/trado.log cannot be created.
    const auto blocker = tmp.dir.getChildFile ("not-a-dir");
    CHECK (blocker.replaceWithText ("file"));
    const auto impossible = blocker.getChildFile ("trado.log");
    CHECK (! diaglog::appendLine (impossible, diaglog::Level::error, "test", "cannot write"));

    // Case 2: target path is an existing directory.
    const auto asDir = tmp.dir.getChildFile ("dir-as-file");
    CHECK (asDir.createDirectory().wasOk());
    CHECK (! diaglog::appendLine (asDir, diaglog::Level::error, "test", "cannot write"));

#if ! defined(_WIN32) // a read-only attribute does not stop new files in a Windows folder
    // Case 3: read-only directory (skip check if running as root, which bypasses 0555).
    if (::geteuid() != 0)
    {
        const auto roDir = tmp.dir.getChildFile ("ro-logs");
        CHECK (roDir.createDirectory().wasOk());
        CHECK (::chmod (roDir.getFullPathName().toRawUTF8(), 0555) == 0);
        const auto roFile = roDir.getChildFile ("trado.log");
        CHECK (! diaglog::appendLine (roFile, diaglog::Level::warn, "test", "readonly dir"));
        CHECK (! roFile.existsAsFile());
        ::chmod (roDir.getFullPathName().toRawUTF8(), 0755);
    }
#endif
}

TEST (diaglog_preserves_the_active_file_when_rotation_fails)
{
    TempDir tmp ("blocked-rotation");
    const auto active = tmp.dir.getChildFile ("trado.log");
    const auto backup = diaglog::backupFileFor (active);
    constexpr juce::int64 kCap = 128;
    CHECK (diaglog::appendLine (active, diaglog::Level::info, "test",
                               juce::String::repeatedString ("x", 128), kCap));
    const auto before = active.loadFileAsString();
    CHECK (active.getSize() == kCap);
    CHECK (backup.createDirectory().wasOk());
    CHECK (backup.getChildFile ("keep").replaceWithText ("existing"));

    CHECK (! diaglog::appendLine (active, diaglog::Level::warn, "test", "blocked", kCap));
    CHECK (active.loadFileAsString() == before);
    CHECK (backup.getChildFile ("keep").existsAsFile());
}

TEST (diaglog_audio_engine_headers_have_zero_diaglog_dependency)
{
    const juce::File sourceDir = juce::File (TRADO_DOCS_DIR).getParentDirectory().getChildFile ("Source");
    CHECK (sourceDir.isDirectory());

    for (const char* header : { "Pattern.h", "Scheduler.h", "SongMode.h", "Audition.h", "MidiInput.h", "Activity.h", "TradoLiveEdit.h" })
    {
        const auto file = sourceDir.getChildFile (header);
        CHECK (file.existsAsFile());
        const auto content = file.loadFileAsString();
        CHECK (! content.contains ("DiagLog"));
        CHECK (! content.contains ("diaglog"));
    }
}
