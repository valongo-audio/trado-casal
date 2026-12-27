#include "check.h"

#include "CasalLink.h"
#include "CasalPartHandoff.h"
#include "CasalLibrary.h"
#include "CasalMusicData.h"
#include "CasalEngine.h"
#include "CasalState.h"
#include "LinkBus.h"

#include "TestPlatform.h"

// Link: the message, what an instance does with it, the bar line and the mailbox file.
namespace
{
casal::link::Message message (const std::string& from, int n, const std::string& path, const std::string& factory, int part,
                              std::optional<double> at = std::nullopt)
{
    casal::link::Message m;
    m.from = from;
    m.id = from + ":" + std::to_string (n);
    m.song = { path, factory, "Song" };
    m.part = part;
    m.atPpq = at;
    return m;
}

// An instance with a song file loaded, 4 parts.
casal::link::Instance withSong (const std::string& path)
{
    casal::link::Instance me;
    me.self = "me";
    me.link.path = path;
    me.link.track = "Bass";
    me.parts = 4;
    return me;
}
} // namespace

TEST (casal_link_message_round_trips_and_rejects_bad_ones)
{
    using namespace casal::link;
    const auto played = message ("abc", 3, "/Users/x/Songs/a.casalsong", "", 5, 64.0);
    const auto back = readMessage (writeMessage (played));
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->id == "abc:3" && back->from == "abc" && back->song.path == "/Users/x/Songs/a.casalsong" && back->song.factory.empty());
    CHECK (back->song.name == "Song" && back->part == 5 && back->atPpq && std::abs (*back->atPpq - 64.0) < 1e-9);

    const auto stopped = readMessage (writeMessage (message ("abc", 4, "", "pop-ballad", 0)));
    CHECK (stopped.has_value() && ! stopped->atPpq && stopped->song.factory == "pop-ballad");

    const auto rejects = [] (const juce::String& text) { CHECK (! readMessage (text).has_value()); };
    rejects ("");
    rejects ("not json");
    rejects ("[]");
    const juce::String ok = R"({"id":"a:1","from":"a","song":{"path":"/s.casalsong","factory":"","name":""},"part":2,"atPpq":null})";
    CHECK (readMessage (ok).has_value());
    rejects (ok.replace ("\"part\":2", "\"part\":32"));                       // only 32 parts
    rejects (ok.replace ("\"part\":2", "\"part\":-1"));
    rejects (ok.replace ("\"part\":2", "\"part\":1.5"));
    rejects (ok.replace ("\"part\":2", "\"part\":\"2\""));
    rejects (ok.replace (",\"atPpq\":null", ""));                             // atPpq is always there (null when stopped)
    rejects (ok.replace ("\"atPpq\":null", "\"atPpq\":-4"));
    rejects (ok.replace ("\"atPpq\":null", "\"atPpq\":\"8\""));
    rejects (ok.replace ("\"factory\":\"\"", "\"factory\":\"x\""));          // a file and a factory song at once
    rejects (ok.replace ("\"path\":\"/s.casalsong\"", "\"path\":\"\""));      // neither
    rejects (ok.replace ("\"id\":\"a:1\"", "\"id\":\"b:1\""));                // the id is the sender's
    rejects (ok.replace ("\"id\":\"a:1\"", "\"id\":\"a:\""));
    rejects (ok.replace ("\"from\":\"a\"", "\"from\":\"\""));
    rejects (ok.replace ("\"song\":{\"path\":\"/s.casalsong\",\"factory\":\"\",\"name\":\"\"}", "\"song\":\"/s.casalsong\""));
    rejects (ok.replace ("\"part\":2", "\"source\":\"unknown\",\"part\":2"));

    // Trado message (source "trado", no song) round-trips cleanly through the shared common/LinkMailbox.h.
    Message tradoMsg;
    tradoMsg.from = "trado-x";
    tradoMsg.id = "trado-x:1";
    tradoMsg.source = Source::trado;
    tradoMsg.part = 3;
    tradoMsg.atPpq = 16.0;
    const auto backTrado = readMessage (writeMessage (tradoMsg));
    CHECK (backTrado.has_value() && backTrado->source == Source::trado && backTrado->part == 3
           && backTrado->atPpq && std::abs (*backTrado->atPpq - 16.0) < 1e-9);
}

TEST (casal_link_decides_what_to_apply_and_what_to_ignore)
{
    using namespace casal::link;
    const std::string mine = "/Songs/mine.casalsong", other = "/Songs/other.casalsong";

    // A part of the same song (same path, or same factory id): applied if the instance has that part.
    CHECK (decide (message ("x", 1, mine, "", 2), withSong (mine)) == Verdict::part);
    CHECK (decide (message ("x", 1, mine, "", 3), withSong (mine)) == Verdict::part);
    CHECK (decide (message ("x", 1, mine, "", 4), withSong (mine)) == Verdict::ignore); // index past its parts
    auto factory = withSong ("");
    factory.link.factory = "pop-ballad";
    CHECK (decide (message ("x", 1, "", "pop-ballad", 1), factory) == Verdict::part);
    CHECK (decide (message ("x", 1, mine, "", 1), factory) == Verdict::song);              // another song: a load

    // A new song: always loaded by an instance with a song, whatever it had not saved, and by a blank one.
    CHECK (decide (message ("x", 1, other, "", 0), withSong (mine)) == Verdict::song);
    casal::link::Instance blank;
    blank.self = "me";
    blank.blank = true;
    CHECK (decide (message ("x", 1, other, "", 0), blank) == Verdict::song);
    CHECK (decide (message ("x", 1, "", "pop-ballad", 0), blank) == Verdict::song);
    casal::link::Instance written; // no song but something of its own: there is no file to get it back from
    written.self = "me";
    CHECK (decide (message ("x", 1, other, "", 0), written) == Verdict::ignore);
    CHECK (decide (message ("x", 1, "", "pop-ballad", 0), written) == Verdict::ignore);
    auto clipboard = withSong (""); // a song from the clipboard: a track but no file or id; never "the same song"
    CHECK (decide (message ("x", 1, other, "", 0), clipboard) == Verdict::song);

    // Link off, already seen, or its own: ignored whatever it says.
    auto off = withSong (mine);
    off.linkOn = false;
    CHECK (decide (message ("x", 1, mine, "", 1), off) == Verdict::ignore);
    CHECK (decide (message ("x", 1, other, "", 0), off) == Verdict::ignore);
    auto seen = withSong (mine);
    seen.lastSeen = "x:7";
    CHECK (decide (message ("x", 7, mine, "", 1), seen) == Verdict::ignore);
    CHECK (decide (message ("x", 8, mine, "", 1), seen) == Verdict::part);
    CHECK (decide (message ("me", 9, mine, "", 1), withSong (mine)) == Verdict::ignore);  // no echo: its own `from`
    CHECK (decide (message ("me", 9, other, "", 0), withSong (mine)) == Verdict::ignore);
}

TEST (casal_link_part_only_follows_without_changing_song)
{
    casal::link::Message m;
    m.from = "casal-other";
    m.id = "casal-other:1";
    m.part = 1;
    const auto parsed = casal::link::readMessage (casal::link::writeMessage (m));
    CHECK (parsed.has_value());
    if (parsed)
    {
        auto me = withSong ("/other-song");
        CHECK (casal::link::decide (*parsed, me) == casal::link::Verdict::part);
        me.parts = 1;
        CHECK (casal::link::decide (*parsed, me) == casal::link::Verdict::ignore);
        me.linkOn = false;
        CHECK (casal::link::decide (*parsed, me) == casal::link::Verdict::ignore);
    }
}

TEST (casal_link_picks_the_track_and_counts_the_parts)
{
    using namespace casal::link;
    const std::vector<std::string> tracks { "Lead", "Bass", "Pad" };
    CHECK (pickTrack (tracks, "Bass", 0) == 1);  // the same name first
    CHECK (pickTrack (tracks, "Keys", 2) == 2);  // else the same position
    CHECK (pickTrack (tracks, "Keys", 3) == 0);  // else the first
    CHECK (pickTrack (tracks, "", -1) == 0);     // a blank instance
    CHECK (pickTrack ({}, "Bass", 0) == -1);

    casal::PatternBank bank;
    CHECK (isBlank (bank.snapshot())); // as a new instance is born
    bank.slot (0).setChannel (7);
    CHECK (isBlank (bank.snapshot())); // the channel is not work
    bank.slot (0).setRoot (5);
    CHECK (! isBlank (bank.snapshot())); // the demo melody, edited
    bank.slot (0).load (casal::Pattern::emptySnapshot());
    CHECK (isBlank (bank.snapshot())); // nothing written
    bank.setPartName (2, "Verse");
    CHECK (! isBlank (bank.snapshot()));
    bank.setPartName (2, "");
    bank.slot (9).setStep (casal::Gate, 0, 1);
    CHECK (! isBlank (bank.snapshot()));
    bank.slot (9).setStep (casal::Gate, 0, 0);
    bank.slot (0).load (casal::Pattern::defaultSnapshot());
    CHECK (partCount (bank) == 1); // the demo melody in part 1
    bank.setPartName (5, "Chorus");
    CHECK (partCount (bank) == 6);
    bank.slot (9).setStep (casal::Gate, 0, 1);
    CHECK (bank.slot (9).hasNotes() && partCount (bank) == 10); // notes, no name
    bank.setActive (20);
    CHECK (partCount (bank) >= 21); // the part being shown exists
}

TEST (casal_link_places_the_part_change_on_a_bar_line_ahead)
{
    using namespace casal::link;
    // 120 bpm: 250 ms are half a beat. 4/4.
    CHECK (std::abs (barLineAhead (3.0, 120.0, 4.0) - 4.0) < 1e-9);  // 3.5 is before the bar at 4
    CHECK (std::abs (barLineAhead (3.5, 120.0, 4.0) - 4.0) < 1e-9);  // exactly 250 ms ahead: that bar
    CHECK (std::abs (barLineAhead (3.6, 120.0, 4.0) - 8.0) < 1e-9);  // less than 250 ms before it: the next one
    CHECK (std::abs (barLineAhead (0.0, 120.0, 4.0) - 4.0) < 1e-9);
    CHECK (std::abs (barLineAhead (2.0, 120.0, 3.0) - 3.0) < 1e-9);  // 3/4
    CHECK (std::abs (barLineAhead (2.9, 60.0, 3.0) - 6.0) < 1e-9);   // 60 bpm: a quarter of a beat
    CHECK (std::abs (barLineAhead (1.0, 120.0, 0.0) - 4.0) < 1e-9);  // no bar known: 4 beats
    // A bar line that went by: the next one from where the block starts (or that one if it starts on it).
    CHECK (std::abs (barLineAtOrAfter (8.0, 4.0) - 8.0) < 1e-9);
    CHECK (std::abs (barLineAtOrAfter (8.1, 4.0) - 12.0) < 1e-9);

    // RecallState takes the part at that bar line, at its exact sample (what processBlock does with the two atomics).
    casal::PatternBank bank;
    casal::Engine engine;
    casal::RecallState recall;
    casal::Event scratch[casal::Engine::kMaxEvents];
    const double sr = 48000.0;
    const int block = 512;
    const double ppqPerBlock = block * 120.0 / 60.0 / sr;
    recall.pending = 3;
    recall.atPpq = barLineAhead (3.0, 120.0, 4.0);
    double switchedAt = -1.0;
    for (double ppq = 0.0; ppq < 6.0; ppq += ppqPerBlock)
    {
        casal::processBlockWithRecall (engine, bank, recall, casal::factoryShapes(), { true, ppq, 120.0 }, sr, block, scratch,
                                       [] (const casal::Event&, int) {});
        if (switchedAt < 0.0 && bank.getActive() == 3)
            switchedAt = ppq;
    }
    CHECK (bank.getActive() == 3 && recall.pending < 0);
    CHECK (switchedAt > 4.0 - ppqPerBlock - 1e-9 && switchedAt <= 4.0 + 1e-9); // in the block that holds beat 4
}

TEST (casal_link_mailbox_is_written_whole_and_what_was_there_is_seen)
{
    using namespace casal::link;
    const auto dir = juce::File::createTempFile ("casal-link");
    CHECK (dir.createDirectory());
    const auto box = dir.getChildFile ("Casal").getChildFile ("link.json");
    CHECK (! readMailbox (box).has_value()); // no mailbox yet: nothing to read
    CHECK (writeMailbox (box, message ("other", 1, "/Songs/a.casalsong", "", 2)));
    CHECK (writeMailbox (box, message ("other", 2, "/Songs/a.casalsong", "", 3)));
    CHECK (box.getParentDirectory().getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1); // the temporary file was renamed over it

    // A new instance (or one that just loaded a state) takes the id there as seen: the old change is not repeated.
    const auto there = readMailbox (box);
    CHECK (there.has_value() && there->id == "other:2" && there->part == 3);
    auto me = withSong ("/Songs/a.casalsong");
    me.lastSeen = there ? there->id : std::string();
    CHECK (there && decide (*there, me) == Verdict::ignore);
    // The next message of another instance is applied.
    CHECK (writeMailbox (box, message ("other", 3, "/Songs/a.casalsong", "", 1)));
    const auto next = readMailbox (box);
    CHECK (next && decide (*next, me) == Verdict::part);
    CHECK (! (stampOf (box) == Stamp {}));

    box.replaceWithText ("{ broken");
    CHECK (! readMailbox (box).has_value());
    dir.deleteRecursively();
}

TEST (casal_state_v32_keeps_link_and_rejects_older)
{
    casal::PatternBank bank;
    CHECK (bank.getLinkOn()); // on by default
    bank.setLinkOn (false);
    const auto xml = casal::writeState (bank.snapshot());
    CHECK (xml->getIntAttribute ("version") == casal::kStateVersion && xml->getIntAttribute ("link", -1) == 0);
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value() && ! back->linkOn);
    casal::PatternBank other;
    if (back)
        other.load (*back);
    CHECK (! other.getLinkOn());
    bank.setLinkOn (true);
    const auto on = casal::readState (casal::writeState (bank.snapshot()).get());
    CHECK (on.has_value() && on->linkOn);

    const auto reject = [&] (auto&& mutate)
    {
        auto doc = casal::writeState (casal::PatternBank().snapshot());
        mutate (*doc);
        CHECK (! casal::readState (doc.get()).has_value());
    };
    reject ([] (juce::XmlElement& x) { x.setAttribute ("version", 27); });  // no migration
    reject ([] (juce::XmlElement& x) { x.setAttribute ("version", 27); x.removeAttribute ("link"); });
    reject ([] (juce::XmlElement& x) { x.removeAttribute ("link"); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("link", 2); });
}

namespace
{
// The audio side of a part change, as processBlock runs it: blocks of 512 samples at 48 kHz and 120 BPM in 4/4.
struct Host
{
    casal::PatternBank bank;
    casal::Engine engine;
    casal::RecallState recall;
    casal::PartHandoff handoff;
    casal::ChordShapes shapes = casal::factoryLibrary()->shapes;
    std::array<casal::Event, casal::Engine::kMaxEvents> events {};
    double ppq = 0.5;

    void block (bool playing = true)
    {
        casal::Transport t;
        t.playing = playing;
        t.ppq = ppq;
        t.bpm = 120.0;
        handoff.take (bank, recall, playing, ppq, 4.0);
        casal::processBlockWithRecall (engine, bank, recall, shapes, t, 48000.0, 512, events.data(), [] (const casal::Event&, int) {});
        handoff.publish (recall);
        if (playing)
            ppq += 512.0 / 48000.0 * 2.0;
    }
    void playTo (double end)
    {
        while (ppq < end)
            block();
    }
};
} // namespace

TEST (casal_link_a_part_waits_in_sight_until_its_bar_line)
{
    Host h;
    h.block();
    h.handoff.ask (2, 4.0);
    CHECK (h.handoff.waiting() == 2); // from the click, before any block
    h.block();
    CHECK (h.handoff.waiting() == 2 && h.bank.getActive() == 0);
    h.playTo (3.9);
    CHECK (h.handoff.waiting() == 2 && h.bank.getActive() == 0);
    h.playTo (4.1);
    CHECK (h.handoff.waiting() == -1 && h.bank.getActive() == 2);
}

TEST (casal_link_a_waiting_part_starts_when_the_transport_stops_and_a_cancelled_one_never)
{
    Host stopped;
    stopped.block();
    stopped.handoff.ask (3, 4.0);
    stopped.block();
    stopped.block (false);
    CHECK (stopped.bank.getActive() == 3 && stopped.handoff.waiting() == -1);

    Host h;
    h.block();
    h.handoff.ask (3, 4.0);
    h.block();
    h.handoff.cancel(); // another part is set at once
    h.bank.setActive (1);
    CHECK (h.handoff.waiting() == -1);
    h.playTo (4.5);
    CHECK (h.bank.getActive() == 1 && h.handoff.waiting() == -1);
    h.handoff.ask (2, 8.0); // and the next request is heard
    h.playTo (8.1);
    CHECK (h.bank.getActive() == 2);
}

TEST (casal_link_a_recall_by_midi_that_waits_is_in_sight_too)
{
    Host h;
    h.bank.setRecallMode (casal::RecallNextBar);
    h.block();
    casal::recallRequest (h.bank, h.recall, h.bank.getRecallNote() + 5, true, h.ppq, 4.0);
    h.block();
    CHECK (h.handoff.waiting() == 5 && h.bank.getActive() == 0);
    h.playTo (4.1);
    CHECK (h.handoff.waiting() == -1 && h.bank.getActive() == 5);
}

TEST (casal_a_waiting_part_starts_when_the_host_loop_wraps_back)
{
    constexpr double loopEnd = 16.0; // 4 bars in 4/4
    constexpr double blockPpq = 512.0 / 48000.0 * 2.0; // 512 samples at 48 kHz, 120 BPM

    auto initHost = [] (Host& h)
    {
        h.ppq = 0.0;
        for (int i = 0; i < casal::kMaxSteps; ++i)
        {
            h.bank.slot (0).setStep (casal::Gate, i, 1);
            h.bank.slot (0).setStep (casal::ProbAB, i, 0);
            h.bank.slot (0).setStep (casal::PitchA, i, 0);
            h.bank.slot (2).setStep (casal::Gate, i, 1);
            h.bank.slot (2).setStep (casal::ProbAB, i, 0);
            h.bank.slot (2).setStep (casal::PitchA, i, 4);
        }
    };

    // Runs a 4-bar loop cleanly split at beat 16.0 (as DAWs do on a cycle boundary), returning the first note emitted on the wrap block.
    auto runLoopBlocks = [&] (Host& h, double untilPpq)
    {
        while (h.ppq + 1e-9 < untilPpq)
        {
            const double span = std::min (blockPpq, untilPpq - h.ppq);
            const int samples = std::max (1, (int) std::llround (span / 2.0 * 48000.0));
            casal::Transport t;
            t.playing = true;
            t.ppq = h.ppq;
            t.bpm = 120.0;
            h.handoff.take (h.bank, h.recall, true, h.ppq, 4.0);
            casal::processBlockWithRecall (h.engine, h.bank, h.recall, h.shapes, t, 48000.0, samples, h.events.data(),
                                           [] (const casal::Event&, int) {});
            h.handoff.publish (h.recall);
            h.ppq += samples / 48000.0 * 2.0;
        }
    };

    // 1. ▲ ▼ / Link in bar 4 when barLineAhead lands on bar 5 (beat 16.0, right at the loop end).
    {
        Host h;
        initHost (h);
        runLoopBlocks (h, 13.0);
        h.handoff.ask (2, casal::link::barLineAhead (h.ppq, 120.0, 4.0)); // 16.0
        runLoopBlocks (h, loopEnd);
        CHECK (h.bank.getActive() == 0 && h.handoff.waiting() == 2); // still waiting at the end of bar 4

        h.ppq = 0.0; // host loop wraps back to bar 1
        int firstWrapNote = -1;
        casal::Transport t;
        t.playing = true;
        t.ppq = h.ppq;
        t.bpm = 120.0;
        h.handoff.take (h.bank, h.recall, true, h.ppq, 4.0);
        casal::processBlockWithRecall (h.engine, h.bank, h.recall, h.shapes, t, 48000.0, 512, h.events.data(),
                                       [&] (const casal::Event& e, int) { if (e.on && ! e.cc && firstWrapNote < 0) firstWrapNote = e.note; });
        h.handoff.publish (h.recall);
        CHECK (h.bank.getActive() == 2 && h.handoff.waiting() == -1);
        CHECK (firstWrapNote == casal::noteFor (0, 0, 4)); // part 2 sounds right from beat 0 of the new cycle
    }

    // 2. ▲ ▼ / Link late in bar 4 (< 0.25 s before the end): barLineAhead skips to beat 20.0, past the loop.
    {
        Host h;
        initHost (h);
        runLoopBlocks (h, 15.8);
        const double at = casal::link::barLineAhead (h.ppq, 120.0, 4.0);
        CHECK (std::abs (at - 20.0) < 1e-9);
        h.handoff.ask (2, at);
        runLoopBlocks (h, loopEnd);
        CHECK (h.bank.getActive() == 0 && h.handoff.waiting() == 2);

        h.ppq = 0.0;
        h.block();
        CHECK (h.bank.getActive() == 2 && h.handoff.waiting() == -1);
    }

    // 3. Recall by MIDI in bar 4 enters on the wrap; a MIDI recall arriving inside the wrap block itself still waits for its own bar.
    {
        Host h;
        initHost (h);
        h.bank.setRecallMode (casal::RecallNextBar);
        runLoopBlocks (h, 14.0);
        casal::recallRequest (h.bank, h.recall, h.bank.getRecallNote() + 2, true, h.ppq, 4.0);
        runLoopBlocks (h, loopEnd);
        CHECK (h.bank.getActive() == 0 && h.handoff.waiting() == 2);

        h.ppq = 0.0;
        h.block();
        CHECK (h.bank.getActive() == 2 && h.handoff.waiting() == -1);

        // Next wrap: no pending recall from bar 4, but a MIDI note arrives at sample 100 of the wrap block (asking for bar 2).
        runLoopBlocks (h, loopEnd);
        h.ppq = 0.0;
        casal::recallRequest (h.bank, h.recall, h.bank.getRecallNote() + 5, true, 0.01, 4.0);
        h.block();
        CHECK (h.bank.getActive() == 2 && h.handoff.waiting() == 5); // did not jump the gun on beat 0
        h.playTo (4.1);
        CHECK (h.bank.getActive() == 5 && h.handoff.waiting() == -1);
    }
}

TEST (casal_link_follows_trado_contract_priority_anti_loop_and_free_clock)
{
    using namespace casal::link;

    auto tradoMsg = [] (const std::string& from, int n, int part, std::optional<double> at = std::nullopt)
    {
        Message m;
        m.from = from;
        m.id = from + ":" + std::to_string (n);
        m.source = Source::trado;
        m.part = part;
        m.atPpq = at;
        return m;
    };

    // 1. Decision rules for Trado messages: follows part regardless of Casal's song (song loaded, blank, or unsaved),
    //    never triggers Verdict::song, respects Link on/off, lastSeen, and partCount.
    {
        const auto m = tradoMsg ("trado-1", 1, 2, 16.0);
        CHECK (decide (m, withSong ("/Songs/any.casalsong")) == Verdict::part);

        Instance blank;
        blank.self = "c1";
        blank.blank = true;
        blank.parts = 4;
        CHECK (decide (m, blank) == Verdict::part);

        Instance unsavedNoSong;
        unsavedNoSong.self = "c1";
        unsavedNoSong.blank = false;
        unsavedNoSong.parts = 4;
        CHECK (decide (m, unsavedNoSong) == Verdict::part);

        // Out-of-range part ignored (Casal only has 4 parts -> slot 4 ignored).
        CHECK (decide (tradoMsg ("trado-1", 2, 4, 16.0), withSong ("/Songs/any.casalsong")) == Verdict::ignore);

        // Link OFF ignores Trado completely (allows independent Active Part automation on Casal).
        auto off = withSong ("/Songs/any.casalsong");
        off.linkOn = false;
        CHECK (decide (m, off) == Verdict::ignore);

        // Already seen message ignored (anti-duplicate / anti-loop).
        auto seen = withSong ("/Songs/any.casalsong");
        seen.lastSeen = "trado-1:1";
        CHECK (decide (m, seen) == Verdict::ignore);
    }

    // 2. Last-writer-wins & anti-loop through the shared mailbox between Trado and two Casal instances.
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("casal-trado-link-contract-" + juce::Uuid().toString());
        const auto box = dir.getChildFile ("link.json");

        Instance c1 = withSong ("/Songs/set.casalsong");
        c1.self = "casal-1";
        Instance c2 = withSong ("/Songs/set.casalsong");
        c2.self = "casal-2";

        // Trado changes to part 2 -> both Casal instances apply Verdict::part without rewriting the mailbox.
        CHECK (writeMailbox (box, tradoMsg ("trado-1", 1, 2, 16.0)));
        auto cur = readMailbox (box);
        CHECK (cur.has_value());
        CHECK (decide (*cur, c1) == Verdict::part);
        c1.lastSeen = cur->id;
        CHECK (decide (*cur, c2) == Verdict::part);
        c2.lastSeen = cur->id;
        // Re-reading the untouched mailbox yields ignore (zero echo / loop).
        CHECK (decide (*cur, c1) == Verdict::ignore);
        CHECK (decide (*cur, c2) == Verdict::ignore);

        // Later, user manually switches c1 to part 1 -> c1 writes Casal message; c2 follows (last writer wins), c1 ignores its own.
        CHECK (writeMailbox (box, message ("casal-1", 1, "/Songs/set.casalsong", "", 1, 20.0)));
        cur = readMailbox (box);
        CHECK (cur.has_value());
        CHECK (decide (*cur, c1) == Verdict::ignore);
        CHECK (decide (*cur, c2) == Verdict::part);
        c2.lastSeen = cur->id;

        // Next Trado change (part 3) drags both Casals again.
        CHECK (writeMailbox (box, tradoMsg ("trado-1", 2, 3, 24.0)));
        cur = readMailbox (box);
        CHECK (cur.has_value());
        CHECK (decide (*cur, c1) == Verdict::part);
        CHECK (decide (*cur, c2) == Verdict::part);

        dir.deleteRecursively();
    }

    // 3. Boundary alignment with Casal in both Host and Free clock modes  across a 4-bar host loop wrap.
    {
        const auto shapes = casal::factoryShapes();
        constexpr double sr = 48000.0, bpm = 120.0;
        constexpr int block = 240; // 0.01 beats
        const double blockPpq = block * (bpm / 60.0 / sr);
        std::array<casal::Event, casal::Engine::kMaxEvents> ev {};

        casal::PatternBank hostBank, freeBank;
        hostBank.setClockMode (casal::ClockHost);
        freeBank.setClockMode (casal::ClockFree);
        for (int s = 0; s < 4; ++s)
        {
            hostBank.slot (s).load (casal::Pattern::defaultSnapshot());
            freeBank.slot (s).load (casal::Pattern::defaultSnapshot());
        }
        casal::Engine hostEng, freeEng;
        casal::RecallState hostRec, freeRec;
        casal::FreeClock freeClk;
        casal::PartHandoff hostHandoff, freeHandoff;

        double hostPpq = 0.0;
        int hostSwitchedAt = -1, freeSwitchedAt = -1;
        // Run 6 bars of a 4-bar loop (0..16). At bar 4.5 (iteration 1400, hostPpq = 14.0), Trado publishes part 2 at bar 5 (atPpq = 16.0).
        for (int i = 0; i < 2400; ++i)
        {
            if (i == 1400)
            {
                const auto msg = tradoMsg ("trado-1", 1, 2, 16.0);
                hostHandoff.ask (msg.part, *msg.atPpq);
                freeHandoff.ask (msg.part, *msg.atPpq);
            }
            casal::HostBlock hb { true, hostPpq, blockPpq, true, true, 0.0, 16.0 };
            const auto freeStep = freeClk.advance (casal::ClockFree, hb);

            hostHandoff.take (hostBank, hostRec, true, hostPpq, hostPpq, 4.0, hb.looping, hb.hasLoop, hb.loopStart, hb.loopEnd);
            freeHandoff.take (freeBank, freeRec, true, hostPpq, freeStep.ppq, 4.0, hb.looping, hb.hasLoop, hb.loopStart, hb.loopEnd);

            casal::Transport th { true, hostPpq, bpm };
            casal::Transport tf { true, freeStep.ppq, bpm };
            casal::processBlockWithRecall (hostEng, hostBank, hostRec, shapes, th, sr, block, ev.data(), [] (const casal::Event&, int) {}, true);
            casal::processBlockWithRecall (freeEng, freeBank, freeRec, shapes, tf, sr, block, ev.data(), [] (const casal::Event&, int) {}, true);
            hostHandoff.publish (hostRec);
            freeHandoff.publish (freeRec);

            if (hostSwitchedAt < 0 && hostBank.getActive() == 2)
                hostSwitchedAt = i;
            if (freeSwitchedAt < 0 && freeBank.getActive() == 2)
                freeSwitchedAt = i;

            hostPpq += blockPpq;
            if (hostPpq >= 16.0 - 1e-9)
                hostPpq = 0.0;
        }
        CHECK (hostSwitchedAt >= 0 && freeSwitchedAt >= 0);
        CHECK (std::abs (hostSwitchedAt - freeSwitchedAt) <= 1); // same physical bar boundary as Trado (beat 16.0 / wrap)
        CHECK (hostBank.getActive() == 2 && freeBank.getActive() == 2);
    }
}

TEST (casal_link_bus_announces_the_mailbox_and_the_harmony_file_without_stat)
{
    using namespace casal::link;
    // A writer and a reader map one test segment; the reader reads a file only when its generation changed.
    char name[linkbus::kMaxSegmentName + 1] {};
    CHECK (linkbus::segmentName (name, "/pwlcl.", (uint32_t) testProcessId()));
    linkbus::unlinkSegment (name);
    linkbus::Bus writerBus, readerBus;
    const auto t0 = linkbus::nowMs();
    CHECK (writerBus.open (name, t0) == linkbus::OpenState::ready && readerBus.open (name, t0) == linkbus::OpenState::ready);

    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal-gen-test-" + juce::Uuid().toString());
    const auto box = dir.getChildFile ("link.json");

    linkbus::GenerationWatch mailWatch, harmonyWatch;
    using P = linkbus::GenerationWatch::Poll;
    CHECK (mailWatch.poll (readerBus, linkbus::Generation::mailbox) == P::noBus); // first look: records, fallback runs
    CHECK (harmonyWatch.poll (readerBus, linkbus::Generation::harmony) == P::noBus);
    CHECK (mailWatch.poll (readerBus, linkbus::Generation::mailbox) == P::unchanged);

    // The writer renames the file, then announces; the reader reads it once.
    Message m;
    m.from = "writer";
    m.id = "writer:1";
    m.song = { "/Songs/a.casalsong", "", "A" };
    m.part = 2;
    CHECK (writeMailbox (box, m));
    CHECK (mailWatch.poll (readerBus, linkbus::Generation::mailbox) == P::unchanged); // not announced yet: nothing read
    CHECK (writerBus.announce (linkbus::Generation::mailbox, linkbus::nowMs()));
    CHECK (mailWatch.poll (readerBus, linkbus::Generation::mailbox) == P::changed);
    const auto got = readMailbox (box);
    CHECK (got && got->id == "writer:1" && got->part == 2);
    CHECK (mailWatch.poll (readerBus, linkbus::Generation::mailbox) == P::unchanged);
    CHECK (harmonyWatch.poll (readerBus, linkbus::Generation::harmony) == P::unchanged); // the other counter did not move

    // The harmony file has its own counter.
    CHECK (writerBus.announce (linkbus::Generation::harmony, linkbus::nowMs()));
    CHECK (harmonyWatch.poll (readerBus, linkbus::Generation::harmony) == P::changed);
    CHECK (mailWatch.poll (readerBus, linkbus::Generation::mailbox) == P::unchanged);

    writerBus.close();
    readerBus.close();
    linkbus::unlinkSegment (name);
    dir.deleteRecursively();
}

TEST (casal_link_follow_trado_off_ignores_only_the_part_changes_of_trado)
{
    using casal::link::Source;
    using casal::link::Verdict;
    using casal::link::decide;

    auto me = withSong ("/Songs/a.casalsong");
    CHECK (me.followTrado); // on by default: nothing changes for an instance that never touched it

    auto fromTrado = message ("trado-1", 2, "", "", 1);
    fromTrado.source = Source::trado;
    auto fromCasal = message ("other", 2, "/Songs/a.casalsong", "", 2);
    CHECK (decide (fromTrado, me) == Verdict::part);
    CHECK (decide (fromCasal, me) == Verdict::part);

    me.followTrado = false; // cut the tie with Trado only
    CHECK (decide (fromTrado, me) == Verdict::ignore);
    CHECK (decide (fromCasal, me) == Verdict::part); // Link with other Casal stays

    me.linkOn = false; // Link off ignores both, as before; Follow Trado on does not bring Trado back
    me.followTrado = true;
    CHECK (decide (fromTrado, me) == Verdict::ignore && decide (fromCasal, me) == Verdict::ignore);
}
