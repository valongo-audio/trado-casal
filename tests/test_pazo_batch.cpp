// E78.6 (Casal C136, Trado D144): Pazo's all-or-nothing batch with two Casal and one Trado on one private bus, through the real
// tools/pazo_link.h (list, pull, push). The Pazo helpers below do what pazo/src/pazo/link.py does: compare `list` with the pull before
// writing any patch, push once, and revert by pushing the pulled snapshot expecting each new_edit_rev.
#include "check.h"

#include "CasalProcessor.h"
#include "CasalUserData.h"
#include "Library.h"
#include "CasalSong.h"
#include "PatternState.h"
#include "PluginProcessor.h"
#include "SongFileParse.h"
#include "SongLibrary.h"
#include "pazo_link.h"
#include "HostSim.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include "TestPlatform.h"

namespace
{
struct Snap
{
    juce::String kind;
    juce::int64 editRev = 0;
    juce::var payload;
};

struct BatchRig
{
    juce::File dir;
    std::string segment;
    CasalProcessor bass, keys;
    TradoProcessor drums;
    linkbus::Bus pazo; // pazo-link's mapping

    BatchRig()
    {
        static int count = 0;
        ++count;
        dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile ("pazo-batch-" + juce::String ((int) testProcessId()) + "-" + juce::String (count));
        dir.deleteRecursively();
        dir.createDirectory();
        segment = "/pwlbt" + std::to_string (testProcessId() % 100000) + "n" + std::to_string (count);
        linkbus::unlinkSegment (segment.c_str());
        const auto mailbox = dir.getChildFile ("link.json");

        // The two Casal are two tracks of one song, so live harmony  is on between them.
        int track = 0;
        for (auto* c : { &bass, &keys })
        {
            c->setRateAndBufferSizeDetails (48000.0, 512);
            c->prepareToPlay (48000.0, 512);
            c->getBank().setSongLink ({ "", track++ == 0 ? "Bass" : "Keys", false, "Live test", "live-test" });
            c->startLinkForTests (mailbox, segment.c_str());
        }

        auto& p = drums.getPattern();
        p.setNumParts (2);
        p.setSendToCasal (true);
        for (int part = 0; part < 2; ++part)
        {
            p.clearPattern (part);
            p.setNumStepsAt (part, 16);
        }
        p.setSelectedPattern (0);
        drums.prepareToPlay (48000.0, 512);
        drums.startLink (mailbox, segment.c_str());

        tick();
        pazo.open (segment.c_str(), linkbus::nowMs());
        ticks (9);
    }

    ~BatchRig()
    {
        linkbus::unlinkSegment (segment.c_str());
        dir.deleteRecursively();
    }

    void tick()
    {
        bass.runLinkTimerStep();
        keys.runLinkTimerStep();
        drums.runLinkTimerStep();
    }
    void ticks (int n) { for (int i = 0; i < n; ++i) tick(); }
    juce::File live() const { return dir.getChildFile ("live"); }
    std::string bassId() { return bass.getLiveId(); }
    std::string keysId() { return keys.getLiveId(); }
    std::string drumsId() { return drums.getLinkId(); }
    std::array<std::string, 3> ids() { return { bassId(), keysId(), drumsId() }; }

    // One pazo-link command on its own thread while the instances' timers run.
    juce::var command (const char* name)
    {
        pazolink::Options options;
        options.segment = segment;
        options.liveDir = live().getFullPathName().toStdString();
        options.pullWaitMs = options.pushWaitMs = 3000; // they end as soon as all answered
        std::atomic<bool> done { false };
        pazolink::Result result;
        std::thread t ([&]
        {
            const std::string c = name;
            result = c == "pull" ? pazolink::pull (pazo, options) : pazolink::push (pazo, options);
            done = true;
        });
        while (! done)
        {
            tick();
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        t.join();
        CHECK (result.exitCode == pazolink::kExitOk);
        return juce::JSON::parse (juce::String (result.json));
    }

    // Every instance's snapshot, read and deleted as Pazo does.
    std::map<std::string, Snap> pull()
    {
        std::map<std::string, Snap> out;
        const auto index = command ("pull");
        if (auto* a = index["instances"].getArray())
            for (const auto& inst : *a)
            {
                const auto file = live().getChildFile (inst["file"].toString());
                const auto v = juce::JSON::parse (file.loadFileAsString());
                CHECK (v.isObject());
                out[inst["id"].toString().toStdString()] = { v["kind"].toString(), (juce::int64) v["edit_rev"], v["payload"] };
                file.deleteFile();
            }
        return out;
    }

    std::map<std::string, juce::int64> listed()
    {
        std::map<std::string, juce::int64> out;
        const auto v = juce::JSON::parse (juce::String (pazolink::list (pazo).json));
        if (auto* a = v["instances"].getArray())
            for (const auto& inst : *a)
                out[inst["id"].toString().toStdString()] = (juce::int64) inst["edit_rev"];
        return out;
    }

    void writePatch (const std::string& id, const Snap& s, const juce::var& payload, juce::int64 editRev)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", juce::String (id));
        o->setProperty ("kind", s.kind);
        o->setProperty ("edit_rev", editRev);
        o->setProperty ("payload", payload);
        CHECK (liveedit::writeAtomically (liveedit::patchFile (live(), id), juce::JSON::toString (juce::var (o))));
    }

    juce::var push() { return command ("push")["results"]; }
};

juce::var ackOf (const juce::var& results, const std::string& id) { return results[juce::Identifier (juce::String (id))]; }
juce::String statusOf (const juce::var& results, const std::string& id) { return ackOf (results, id)["status"].toString(); }
juce::int64 newRevOf (const juce::var& results, const std::string& id) { return (juce::int64) ackOf (results, id)["new_edit_rev"]; }
juce::String textOf (const juce::var& payload) { return juce::JSON::toString (payload, true); }

// Pazo's change to a Casal track: another first note in part 1 and part 2 renamed (the name is common to the song).
juce::var casalPatch (const Snap& snap)
{
    const auto song = casal::readSongFile (juce::JSON::toString (snap.payload));
    CHECK (song.has_value());
    if (! song)
        return {};
    auto b = casal::instanceBank (*song, 0);
    auto& step = b.patterns[0].steps[(size_t) casal::PitchA][0];
    step = (uint8_t) (step == 2 ? 3 : 2);
    b.names[1] = "Drop";
    std::array<std::string, casal::kPatterns> chords, keys;
    for (int i = 0; i < casal::kPatterns; ++i)
    {
        chords[(size_t) i] = casal::chordKey (b.patterns[(size_t) i]);
        keys[(size_t) i] = casal::keyKey (b.patterns[(size_t) i]);
    }
    return juce::JSON::parse (casal::writeSongFile (song->root, song->tracks[0].name, song->tracks[0].ownHarmony, b, *song->library, chords, keys));
}

// Pazo's change to the groove: one more hit in part 1.
juce::var tradoPatch (TradoProcessor& processor)
{
    juce::MemoryBlock block;
    trado::state::write (processor.getPattern(), processor.getDrummerState(), block);
    auto scratch = std::make_unique<trado::Pattern>();
    trado::drummer::DrummerState ds;
    CHECK (trado::state::read (*scratch, ds, block.getData(), (int) block.getSize()));
    scratch->setRawAt (0, 1, 4, trado::cell::pack (true, 90, 100, 1));
    return juce::JSON::parse (juce::String (trado::songfile::songText (*scratch, ds, "Trado song")));
}

std::map<std::string, juce::var> patchesFor (BatchRig& rig, const std::map<std::string, Snap>& snaps)
{
    return { { rig.bassId(), casalPatch (snaps.at (rig.bassId())) },
             { rig.keysId(), casalPatch (snaps.at (rig.keysId())) },
             { rig.drumsId(), tradoPatch (rig.drums) } };
}

// What each instance holds now, as a snapshot says it.
std::map<std::string, juce::String> heldBy (BatchRig& rig)
{
    std::map<std::string, juce::String> out;
    for (const auto& [id, s] : rig.pull())
        out[id] = textOf (s.payload);
    return out;
}

// The batch as Pazo writes it, one push: returns the acknowledgements.
juce::var applyBatch (BatchRig& rig, const std::map<std::string, Snap>& snaps, const std::map<std::string, juce::var>& patches)
{
    for (const auto& [id, payload] : patches)
        rig.writePatch (id, snaps.at (id), payload, snaps.at (id).editRev);
    return rig.push();
}

// Unsaved edits in the three: none of them has a song file.
void editAll (BatchRig& rig)
{
    rig.bass.getBank().slot (0).setStep (casal::PitchA, 3, 5);
    rig.keys.getBank().slot (0).setStep (casal::PitchA, 5, 4);
    rig.drums.getPattern().set (2, 5, true);
    rig.ticks (9);
}
} // namespace

TEST (casal_part_selection_reaches_trado_and_other_casal_without_replacing_songs)
{
    BatchRig rig;
    rig.bass.getBank().setPartName (1, "Verse");
    rig.keys.getBank().setPartName (1, "Verse");
    rig.keys.getBank().setSongLink ({ "", "Keys", false, "Other song", "other-song" });
    rig.bass.selectPart (1);
    rig.ticks (3);
    CHECK (rig.drums.getPattern().getSelectedPattern() == 1);
    CHECK (rig.keys.getBank().getActive() == 1);
    CHECK (rig.keys.getBank().getSongLink().factory == "other-song");
    rig.keys.selectPart (0);
    rig.ticks (3);
    CHECK (rig.drums.getPattern().getSelectedPattern() == 0);
    CHECK (rig.bass.getBank().getActive() == 0);
    CHECK (rig.bass.getBank().getSongLink().factory == "live-test");
    rig.bass.getBank().setSongLink ({}); // a track with no song can lead too
    rig.bass.selectPart (1);
    rig.ticks (3);
    CHECK (rig.drums.getPattern().getSelectedPattern() == 1);
    CHECK (rig.keys.getBank().getActive() == 1);
}

TEST (pazo_batch_pull_has_the_unsaved_edits_and_one_push_changes_the_three)
{
    BatchRig rig;
    editAll (rig);
    const auto snaps = rig.pull();
    CHECK (snaps.size() == 3);
    for (const auto& id : rig.ids())
        CHECK (snaps.count (id) == 1);

    const auto stepOf = [&] (const std::string& id, int step)
    {
        const auto song = casal::readSongFile (juce::JSON::toString (snaps.at (id).payload));
        return song ? (int) casal::instanceBank (*song, 0).patterns[0].steps[(size_t) casal::PitchA][(size_t) step] : -1;
    };
    CHECK (stepOf (rig.bassId(), 3) == 5);
    CHECK (stepOf (rig.keysId(), 5) == 4);
    const auto drumSong = trado::songfile::parseAndValidate (textOf (snaps.at (rig.drumsId()).payload).toStdString());
    CHECK (drumSong.parsed && drumSong.report.ok());
    const auto plan = trado::drummer::batch::plan (drumSong.value, trado::drummer::batch::rowsOf (rig.drums.getPattern()));
    CHECK (plan.ok() && (plan.parts[0].cells[2][5] & trado::cell::kOnBit) != 0);

    const auto patches = patchesFor (rig, snaps);
    for (const auto& id : rig.ids()) // nobody edited: Pazo's check against `list` passes
        CHECK (rig.listed().at (id) == snaps.at (id).editRev);
    const auto results = applyBatch (rig, snaps, patches);
    for (const auto& id : rig.ids())
    {
        CHECK (statusOf (results, id) == "applied");
        CHECK (newRevOf (results, id) == snaps.at (id).editRev + 1);
    }
    CHECK (rig.drums.getPattern().get (2, 5) && rig.drums.getPattern().getCellAt (0, 1, 4).on);
    CHECK (rig.bass.getBank().slot (0).step (casal::PitchA, 3) == 5);

    // Live harmony between the two Casal sends nothing of the patch back: no editRev moves again.
    std::this_thread::sleep_for (std::chrono::milliseconds (casal::link::kHarmonyQuietMs + 100));
    rig.ticks (9);
    std::this_thread::sleep_for (std::chrono::milliseconds (casal::link::kHarmonyQuietMs + 100));
    rig.ticks (9);
    for (const auto& id : rig.ids())
        CHECK (rig.listed().at (id) == newRevOf (results, id));
}

TEST (pazo_batch_is_not_written_when_list_shows_an_edit_after_the_pull)
{
    BatchRig rig;
    const auto snaps = rig.pull();
    rig.keys.getBank().slot (0).setStep (casal::PitchA, 7, 3);
    rig.ticks (9);
    const auto held = heldBy (rig);

    const auto now = rig.listed();
    CHECK (now.at (rig.keysId()) != snaps.at (rig.keysId()).editRev);
    CHECK (now.at (rig.bassId()) == snaps.at (rig.bassId()).editRev);
    CHECK (now.at (rig.drumsId()) == snaps.at (rig.drumsId()).editRev);
    // Pazo writes no patch: a push finds none and nothing changes.
    const auto results = rig.push();
    CHECK (results.getDynamicObject() != nullptr && results.getDynamicObject()->getProperties().isEmpty());
    CHECK (heldBy (rig) == held);
}

TEST (pazo_batch_late_conflict_overwrites_nothing_and_the_applied_ones_are_reverted)
{
    BatchRig rig;
    editAll (rig);
    const auto snaps = rig.pull();
    const auto before = heldBy (rig);
    const auto patches = patchesFor (rig, snaps);
    for (const auto& id : rig.ids())
        CHECK (rig.listed().at (id) == snaps.at (id).editRev);

    rig.keys.getBank().slot (0).setStep (casal::PitchA, 7, 3); // after the check, before the push
    const auto results = applyBatch (rig, snaps, patches);
    CHECK (statusOf (results, rig.keysId()) == "conflict");
    CHECK ((juce::int64) ackOf (results, rig.keysId())["current_edit_rev"] == snaps.at (rig.keysId()).editRev + 1);
    CHECK (statusOf (results, rig.bassId()) == "applied");
    CHECK (statusOf (results, rig.drumsId()) == "applied");
    CHECK (rig.keys.getBank().slot (0).step (casal::PitchA, 7) == 3);
    CHECK (rig.keys.getBank().slot (0).step (casal::PitchA, 5) == 4);
    CHECK (rig.keys.getBank().partName (1) != "Drop");

    for (const auto& id : { rig.bassId(), rig.drumsId() })
        rig.writePatch (id, snaps.at (id), snaps.at (id).payload, newRevOf (results, id));
    const auto reverted = rig.push();
    const auto after = heldBy (rig);
    for (const auto& id : { rig.bassId(), rig.drumsId() })
    {
        CHECK (statusOf (reverted, id) == "applied");
        CHECK (after.at (id) == before.at (id));
    }
    CHECK (rig.keys.getBank().slot (0).step (casal::PitchA, 7) == 3);
}

TEST (pazo_batch_revert_is_refused_where_the_user_edited_or_undid_after_the_change)
{
    BatchRig rig;
    editAll (rig);
    const auto snaps = rig.pull();
    const auto before = heldBy (rig);
    const auto results = applyBatch (rig, snaps, patchesFor (rig, snaps));
    for (const auto& id : rig.ids())
        CHECK (statusOf (results, id) == "applied");

    rig.bass.getBank().slot (0).setStep (casal::PitchA, 9, 6);                       // an edit
    CHECK (trado::undo::undoSection (rig.drums.getPattern(), rig.drums.editorMemory.undoStacks, 0, // an undo
                                     &rig.drums.getDrummerState()));
    rig.ticks (9);
    const auto mine = heldBy (rig);

    for (const auto& id : rig.ids())
        rig.writePatch (id, snaps.at (id), snaps.at (id).payload, newRevOf (results, id));
    const auto reverted = rig.push();
    CHECK (statusOf (reverted, rig.bassId()) == "conflict");
    CHECK (statusOf (reverted, rig.drumsId()) == "conflict");
    CHECK (statusOf (reverted, rig.keysId()) == "applied");
    const auto after = heldBy (rig);
    CHECK (after.at (rig.bassId()) == mine.at (rig.bassId()));
    CHECK (after.at (rig.drumsId()) == mine.at (rig.drumsId()));
    CHECK (after.at (rig.keysId()) == before.at (rig.keysId()));
}

// both processors play in the shared host simulator, linked without any GUI module.
TEST (pazo_batch_both_processors_play_in_the_headless_host_simulator)
{
    auto notesOfOneBar = [] (auto& sim)
    {
        std::vector<hostsim::CapturedEvent> events;
        sim.playHead.playing = true;

        for (int block = 0; block < 188; ++block) // 2 s at 120 bpm
            sim.processBlock (512, &events);

        return std::count_if (events.begin(), events.end(), [] (const auto& e) { return e.kind == 1; });
    };

    auto drums = std::make_unique<hostsim::HostSimulator<TradoProcessor>>();
    drums->processor.getPattern().set (0, 0, true);
    CHECK (notesOfOneBar (*drums) > 0);

    auto bass = std::make_unique<hostsim::HostSimulator<CasalProcessor>>();
    bass->processor.getBank().slot (0).load (casal::Pattern::defaultSnapshot());
    CHECK (notesOfOneBar (*bass) > 0);
}

// Not a test: a live Trado and a live Casal on the user's real Link segment, for the end-to-end checks of
// pazo/tests/test_link_e2e.py. It runs only when PAZO_E2E_SERVE_DIR is set, so a plain run of this
// binary skips it; pazo-link and pazo-mcp from Python then talk to these two real processors, with nothing mocked.
// Run it alone: `PAZO_E2E_SERVE_DIR=<dir> pazo_batch_tests pazo_e2e_serve`. It writes <dir>/ready.json once both answer,
// and ends when <dir>/stop exists (or after PAZO_E2E_SERVE_SECONDS, 300 by default).
TEST (pazo_e2e_serve)
{
    const char* serve = std::getenv ("PAZO_E2E_SERVE_DIR");
    if (serve == nullptr || serve[0] == '\0')
        return;

    const juce::File dir (serve);
    CHECK (dir.isDirectory());
    char segment[linkbus::kMaxSegmentName + 1];
    CHECK (linkbus::defaultSegmentName (segment));
    const auto mailbox = dir.getChildFile ("link.json");

    CasalProcessor bass;
    TradoProcessor drums;
    bass.setRateAndBufferSizeDetails (48000.0, 512);
    bass.prepareToPlay (48000.0, 512);
    bass.getBank().setSongLink ({ "", "Bass", false, "E2E song", "e2e-song" });
    bass.startLinkForTests (mailbox, segment);

    auto& p = drums.getPattern();
    p.setNumParts (2);
    for (int part = 0; part < 2; ++part)
    {
        p.clearPattern (part);
        p.setNumStepsAt (part, 16);
    }
    p.setSelectedPattern (0);
    drums.prepareToPlay (48000.0, 512);
    drums.startLink (mailbox, segment);

    const auto tick = [&] { bass.runLinkTimerStep(); drums.runLinkTimerStep(); };
    for (int i = 0; i < 20; ++i)
        tick();

    auto* ready = new juce::DynamicObject();
    ready->setProperty ("trado", juce::String (drums.getLinkId()));
    ready->setProperty ("casal", juce::String (bass.getLiveId()));
    CHECK (liveedit::writeAtomically (dir.getChildFile ("ready.json"), juce::JSON::toString (juce::var (ready))));

    int seconds = 300;
    if (const char* s = std::getenv ("PAZO_E2E_SERVE_SECONDS"))
        seconds = std::max (1, std::atoi (s));
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds (seconds);
    while (! dir.getChildFile ("stop").exists() && std::chrono::steady_clock::now() < end)
    {
        tick();
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
}

// Not a test either: what Trado's Drummer browser and Casal's user data find in the folders Pazo wrote a `.style` into
// (PAZO_E2E_LIBRARY_DIR holds `trado/` and `casal/`, laid out like the user's data folders). Writes <dir>/library.json.
TEST (pazo_e2e_library)
{
    const char* given = std::getenv ("PAZO_E2E_LIBRARY_DIR");
    if (given == nullptr || given[0] == '\0')
        return;

    const juce::File dir (given);
    const auto library = trado::style::loadLibrary ({}, dir.getChildFile ("trado"));
    juce::Array<juce::var> tradoStyles, tradoDiscarded;
    for (const auto& entry : library.styles)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", juce::String (entry.style.id));
        o->setProperty ("file", juce::String (entry.fileName));
        o->setProperty ("from_user", entry.fromUser);
        tradoStyles.add (juce::var (o));
    }
    for (const auto& d : library.discarded)
        tradoDiscarded.add (juce::String (d.fileName));

    const auto loaded = casal::userdata::load (dir.getChildFile ("casal"));
    juce::Array<juce::var> casalNames, casalDiscarded;
    if (const auto lib = casal::buildLibrary (loaded.custom))
        for (const auto& id : lib->styles.names.id)
            casalNames.add (juce::String (id));
    for (const auto& d : loaded.discarded)
        casalDiscarded.add (d.file + ": " + d.reason);

    auto* out = new juce::DynamicObject();
    auto* tradoObject = new juce::DynamicObject();
    tradoObject->setProperty ("styles", tradoStyles);
    tradoObject->setProperty ("discarded", tradoDiscarded);
    auto* casalObject = new juce::DynamicObject();
    casalObject->setProperty ("accepted", loaded.accepted);
    casalObject->setProperty ("styles", casalNames);
    casalObject->setProperty ("discarded", casalDiscarded);
    out->setProperty ("trado", juce::var (tradoObject));
    out->setProperty ("casal", juce::var (casalObject));
    CHECK (liveedit::writeAtomically (dir.getChildFile ("library.json"), juce::JSON::toString (juce::var (out))));
}
