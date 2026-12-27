// E78.2 (Casal C136, Trado D144): pazo-link's list, pull and push. The test maps the segment a second time, claims the slots of
// two instances and answers from another thread as the plugins will.
#include "check.h"
#include "TestPlatform.h"
#include "pazo_link.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>

namespace
{
using namespace linkbus;

struct Rig
{
    char name[kMaxSegmentName + 1] {};
    std::string dir;
    Bus bus; // the plugins' mapping
    pazolink::Options options;

    Rig()
    {
        char prefix[24];
        std::snprintf (prefix, sizeof (prefix), "/pwplt.%d.", static_cast<int> (testProcessId()));
        static int counter = 0;
        segmentName (name, prefix, static_cast<uint32_t> (++counter));
        unlinkSegment (name);

        dir = (std::filesystem::temp_directory_path()
               / ("pazo-link-test-" + std::to_string (testProcessId()) + "-" + std::to_string (counter)))
                  .u8string();
        std::error_code error;
        std::filesystem::remove_all (pazolink::fsPath (dir), error);
        options.segment = name;
        options.liveDir = dir + "/live";
        options.pullWaitMs = options.pushWaitMs = 2000;
        options.pollMs = 1;
        pazolink::makeDirectories (options.liveDir);
        bus.open (name, nowMs());
    }

    ~Rig()
    {
        std::error_code error;
        std::filesystem::remove_all (pazolink::fsPath (dir), error);
        unlinkSegment (name);
    }

    std::string path (const std::string& file) const { return options.liveDir + "/" + file; }

    void write (const std::string& file, const std::string& text) const
    {
        const std::string temporary = path (".tmp-" + file);
        if (std::FILE* f = std::fopen (temporary.c_str(), "wb"))
        {
            std::fputs (text.c_str(), f);
            std::fclose (f);
            std::error_code error; // replaces an existing file on every system (std::rename does not on Windows)
            std::filesystem::rename (pazolink::fsPath (temporary), pazolink::fsPath (path (file)), error);
        }
    }

    bool exists (const std::string& file) const { return std::filesystem::exists (pazolink::fsPath (path (file))); }

    int claim (const char* id, Kind kind, const char* track, int activePart, bool playing, uint32_t editRev, int64_t now)
    {
        Presence p;
        makePresence (p, id, kind, 0, track, {}, {}, "Neon \"Live\"");
        setLiveState (p, activePart, true, playing, editRev);
        return bus.claim (makeToken(), now, p);
    }

    // Waits for the generation to move, as a plugin's timer would, then answers.
    template <typename Answer>
    std::thread answerWhen (Generation g, Answer answer)
    {
        const uint64_t before = bus.generation (g);
        return std::thread ([this, g, before, answer] {
            for (int i = 0; i < 5000 && bus.generation (g) == before; ++i)
                pazolink::sleepMs (1);
            answer (std::to_string (bus.generation (g)));
        });
    }
};

bool contains (const std::string& text, const char* part) { return text.find (part) != std::string::npos; }
} // namespace

TEST (pazo_link_lists_the_live_slots_with_their_state)
{
    Rig rig;
    CHECK (rig.claim ("casal-1", Kind::casal, "Bass", 1, true, 7, nowMs()) >= 0);
    CHECK (rig.claim ("trado-1", Kind::trado, "Drums", 0, false, 3, nowMs()) >= 0);
    CHECK (rig.claim ("gone", Kind::casal, "Old", 0, false, 1, nowMs() - kTtlMs - 1000) >= 0);
    CHECK (rig.claim ("../up", Kind::casal, "Bad", 0, false, 1, nowMs()) >= 0);

    const auto result = pazolink::run ("list", rig.options);
    CHECK (result.exitCode == pazolink::kExitOk);
    CHECK (result.json
           == "{\"status\":\"ok\",\"instances\":["
              "{\"id\":\"casal-1\",\"kind\":\"casal\",\"track\":\"Bass\",\"song_name\":\"Neon \\\"Live\\\"\",\"active_part\":2,"
              "\"song_mode\":true,\"playing\":true,\"edit_rev\":7},"
              "{\"id\":\"trado-1\",\"kind\":\"trado\",\"track\":\"Drums\",\"song_name\":\"Neon \\\"Live\\\"\",\"active_part\":1,"
              "\"song_mode\":true,\"playing\":false,\"edit_rev\":3}]}");
}

TEST (pazo_link_pull_waits_for_the_snapshots_of_its_generation)
{
    Rig rig;
    rig.claim ("casal-1", Kind::casal, "Bass", 0, false, 5, nowMs());
    rig.claim ("reza-1", Kind::reza, "Kit", 0, false, 2, nowMs());
    rig.write ("casal-1.json", "{\"gen\":1}"); // left by an interrupted run
    rig.write ("stray.ack.json", "{}");

    auto plugin = rig.answerWhen (Generation::pull, [&rig] (const std::string& gen) {
        rig.write ("casal-1.json", "{\"payload\":{\"gen\":0},\"gen\":99}"); // another generation: ignored and deleted
        pazolink::sleepMs (20);
        rig.write ("casal-1.json", "{\"id\":\"casal-1\",\"payload\":{\"gen\":0},\"gen\":" + gen + "}");
        rig.write ("reza-1.xml", "<?xml version=\"1.0\"?>\n<PAZO_LIVE id=\"reza-1\" gen=\"" + gen + "\"><REZA/></PAZO_LIVE>");
    });
    const auto result = pazolink::run ("pull", rig.options);
    plugin.join();

    CHECK (result.exitCode == pazolink::kExitOk);
    CHECK (contains (result.json, "{\"status\":\"ok\",\"gen\":1,"));
    CHECK (contains (result.json, "\"edit_rev\":5,\"file\":\"casal-1.json\"}"));
    CHECK (contains (result.json, "\"edit_rev\":2,\"file\":\"reza-1.xml\"}"));
    CHECK (rig.exists ("casal-1.json")); // Pazo reads and deletes it
    CHECK (! rig.exists ("stray.ack.json"));

    rig.options.pullWaitMs = 20; // nobody answers: listed without a file
    const auto silent = pazolink::run ("pull", rig.options);
    CHECK (contains (silent.json, "\"gen\":2,"));
    CHECK (! contains (silent.json, "\"file\""));
    CHECK (! rig.exists ("casal-1.json"));
}

TEST (pazo_link_default_pull_accepts_a_snapshot_after_the_old_deadline)
{
    Rig rig;
    rig.options.pullWaitMs = pazolink::Options {}.pullWaitMs;
    rig.claim ("casal-1", Kind::casal, "Bass", 0, true, 5, nowMs());
    auto plugin = rig.answerWhen (Generation::pull, [&rig] (const std::string& gen) {
        pazolink::sleepMs (300);
        rig.write ("casal-1.json", "{\"gen\":" + gen + "}");
    });
    const auto result = pazolink::run ("pull", rig.options);
    plugin.join();

    CHECK (result.exitCode == pazolink::kExitOk);
    CHECK (contains (result.json, "\"file\":\"casal-1.json\""));
}

TEST (pazo_link_push_returns_and_deletes_the_acknowledgements)
{
    Rig rig;
    rig.claim ("casal-1", Kind::casal, "Bass", 0, true, 5, nowMs());
    rig.claim ("trado-1", Kind::trado, "Drums", 0, true, 3, nowMs());
    rig.write ("casal-1.patch.json", "{\"edit_rev\":5,\"payload\":{}}");
    rig.write ("trado-1.patch.json", "{\"edit_rev\":3,\"payload\":{}}");
    rig.write ("closed.patch.json", "{\"edit_rev\":1,\"payload\":{}}");

    auto plugin = rig.answerWhen (Generation::push, [&rig] (const std::string& gen) {
        rig.write ("trado-1.ack.json", "{\"status\":\"conflict\",\"gen\":77}");
        pazolink::sleepMs (20);
        rig.write ("casal-1.ack.json", "{\"status\":\"queued\",\"new_edit_rev\":6,\"gen\":" + gen + "}\n");
        rig.write ("trado-1.ack.json", "{\"status\":\"conflict\",\"current_edit_rev\":4,\"gen\":" + gen + "}");
    });
    const auto result = pazolink::run ("push", rig.options);
    plugin.join();

    CHECK (result.exitCode == pazolink::kExitOk);
    CHECK (result.json
           == "{\"status\":\"ok\",\"gen\":1,\"results\":{"
              "\"casal-1\":{\"status\":\"queued\",\"new_edit_rev\":6,\"gen\":1},"
              "\"closed\":{\"status\":\"timeout\",\"gen\":1},"
              "\"trado-1\":{\"status\":\"conflict\",\"current_edit_rev\":4,\"gen\":1}}}");
    CHECK (pazolink::fileNames (rig.options.liveDir).empty());
}

TEST (pazo_link_says_busy_while_the_lock_is_held_and_exits_2_without_a_bus)
{
    Rig rig;
    {
        const pazolink::Lock other (rig.path (".lock"));
        CHECK (other.held());
        for (const char* command : { "pull", "push" })
        {
            const auto result = pazolink::run (command, rig.options);
            CHECK (result.exitCode == pazolink::kExitBusy);
            CHECK (contains (result.json, "\"status\":\"busy\""));
        }
        CHECK (pazolink::run ("list", rig.options).exitCode == pazolink::kExitOk);
    }
    CHECK (rig.bus.generation (Generation::pull) == 0);
    CHECK (rig.bus.generation (Generation::push) == 0);
    CHECK (pazolink::run ("push", rig.options).exitCode == pazolink::kExitOk);

    rig.options.segment = "/a-segment-name-far-too-long-for-macos-shm";
    const auto noBus = pazolink::run ("list", rig.options);
    CHECK (noBus.exitCode == pazolink::kExitNoBus);
    CHECK (contains (noBus.json, "bridge_unavailable"));
}
