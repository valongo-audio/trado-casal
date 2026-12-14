#include "check.h"

#include "OfflineRender.h"
#include "PatternState.h"
#include "SongIo.h"
#include "Undo.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>

// Swing per track: Auto (0, follows the global swing) or 50..75 %. 120 bpm @ 48 kHz: a 1/16 step = 6000 samples.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0, kSD = 1, kCH = 4;
constexpr int kBDNote = 36, kSDNote = 38, kCHNote = 42;

struct Abs
{
    long long sample;
    int note;
    bool on;
    int velocity;
};

struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::vector<Abs> log;
    long long pos = 0;

    Rig() { sched.prepare (kSr); }

    void run (double ppq, int n, bool playing = true)
    {
        sched.process (pattern, { playing, ppq, 120.0 }, n, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            log.push_back ({ pos + e.offset, e.note, e.isNoteOn, e.velocity });
        }

        pos += n;
    }

    /** Plays `total` samples from ppq 0 in blocks of `block`. */
    void play (long long total, int block)
    {
        for (long long done = 0; done < total; done += block)
            run (static_cast<double> (done) * 2.0 / kSr, static_cast<int> (std::min<long long> (block, total - done)));
    }

    std::vector<long long> samples (int note, bool on) const
    {
        std::vector<long long> v;

        for (const auto& e : log)
            if (e.note == note && e.on == on)
                v.push_back (e.sample);

        return v;
    }
};

using Samples = std::vector<long long>;
} // namespace

TEST (trackswing_defaults_to_auto_and_follows_the_global_swing)
{
    Pattern p;

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (p.getTrackSwing (v) == groove::kFollowGlobalSwing && p.getEffectiveSwing (v) == groove::kDefaultSwing);

    p.setSwing (66);
    CHECK (p.getTrackSwing (3) == groove::kFollowGlobalSwing && p.getEffectiveSwing (3) == 66);

    CHECK (p.setTrackSwing (3, 58));
    CHECK (p.getTrackSwing (3) == 58 && p.getEffectiveSwing (3) == 58 && p.getEffectiveSwing (4) == 66);

    CHECK (p.setTrackSwing (3, groove::kFollowGlobalSwing));
    CHECK (p.getEffectiveSwing (3) == 66);
}

TEST (trackswing_setter_accepts_auto_and_50_to_75_only)
{
    Pattern p;

    for (const int v : { 0, 50, 51, 62, 75 })
        CHECK (p.setTrackSwing (2, v) && p.getTrackSwing (2) == v);

    p.setTrackSwing (2, 60);

    for (const int v : { -1, 1, 49, 76, 100 })
        CHECK (! p.setTrackSwing (2, v) && p.getTrackSwing (2) == 60);

    // Out-of-range voices: rejected on write, Auto on read.
    CHECK (! p.setTrackSwing (-1, 60) && ! p.setTrackSwing (kMaxRows, 60));
    CHECK (p.getTrackSwing (-1) == groove::kFollowGlobalSwing && p.getTrackSwing (kMaxRows) == groove::kFollowGlobalSwing);
    CHECK (groove::isValidTrackSwing (0) && groove::isValidTrackSwing (75) && ! groove::isValidTrackSwing (49));
}

TEST (trackswing_is_one_undoable_change_per_track)
{
    using namespace undo;
    Pattern p;
    Snapshot snap;
    capture (p, snap);

    p.setTrackSwing (4, 62);
    p.setSwing (70); // the global swing is a Groove setting: not part of undo
    const auto edit = diff (snap, p);
    CHECK (edit.size() == 1 && edit[0].kind == Kind::swing && edit[0].voice == 4 && edit[0].before == 0 && edit[0].after == 62);
    CHECK (cellRows (edit) == 0); // a track setting does not count as edited cells

    apply (p, edit, true);
    CHECK (p.getTrackSwing (4) == groove::kFollowGlobalSwing && p.getSwing() == 70);
    apply (p, edit, false);
    CHECK (p.getTrackSwing (4) == 62);

    // Through the history, like every other track setting.
    UndoStack stack;
    capture (p, snap);
    p.setTrackSwing (4, 75);
    CHECK (stack.push (diff (snap, p)));
    apply (p, *stack.undo(), true);
    CHECK (p.getTrackSwing (4) == 62);
    apply (p, *stack.redo(), false);
    CHECK (p.getTrackSwing (4) == 75);
}

// --- The scheduler -------------------------------------------------------------------------------------------------------------

TEST (trackswing_delays_the_odd_steps_of_its_own_track_only)
{
    Rig r;
    r.pattern.setTrackSwing (kBD, 75); // half a step: 3000

    for (int s = 0; s < 4; ++s)
    {
        r.pattern.set (kBD, s, true);
        r.pattern.set (kSD, s, true);
    }

    r.play (5 * 6000, 512);
    CHECK (r.samples (kBDNote, true) == (Samples { 0, 9000, 12000, 21000 }));
    CHECK (r.samples (kSDNote, true) == (Samples { 0, 6000, 12000, 18000 })); // Auto with the global swing at 50: straight
    CHECK (r.samples (kBDNote, false) == (Samples { 3000, 12000, 15000, 24000 })); // the length does not change

    // Auto follows the global swing; an own swing of 50 % keeps its track straight whatever the global one.
    Rig q;
    q.pattern.setSwing (66);
    q.pattern.setTrackSwing (kBD, 50);

    for (int s = 0; s < 4; ++s)
    {
        q.pattern.set (kBD, s, true);
        q.pattern.set (kSD, s, true);
    }

    q.play (5 * 6000, 512);
    CHECK (q.samples (kBDNote, true) == (Samples { 0, 6000, 12000, 18000 }));
    CHECK (q.samples (kSDNote, true) == (Samples { 0, 7920, 12000, 19920 }));
}

TEST (trackswing_follows_the_rate_of_its_track_and_moves_note_repeat_parts)
{
    Rig r;
    r.pattern.setTrackRate (kSD, 1);       // 1/8: a step = 12000
    r.pattern.setTrackSwing (kSD, 75);     // delay 6000
    r.pattern.setTrackRate (kCH, 5);       // 1/16T: a step = 4000
    r.pattern.setTrackSwing (kCH, 62);     // delay 0.24 x 4000 = 960
    r.pattern.setTrackSwing (kBD, 75);
    r.pattern.set (kSD, 1, true);
    r.pattern.set (kCH, 0, true);
    r.pattern.set (kCH, 1, true);
    r.pattern.set (kBD, 1, true);
    r.pattern.setRepeat (kBD, 1, 2);       // two parts of 3000, both delayed 3000

    r.play (3 * 12000, 777);
    CHECK (r.samples (kSDNote, true) == (Samples { 18000 }));
    CHECK (r.samples (kCHNote, true) == (Samples { 0, 4960 }));
    CHECK (r.samples (kBDNote, true) == (Samples { 9000, 12000 }));
}

TEST (trackswing_any_block_size_gives_the_same_events)
{
    auto setup = [] (Rig& r)
    {
        r.pattern.setSwing (58);
        r.pattern.setTrackSwing (kBD, 75);
        r.pattern.setTrackSwing (kCH, 66);
        r.pattern.setTrackRate (kCH, 3); // 1/32
        r.pattern.setHumanizeTiming (20);

        for (int s = 0; s < 16; ++s)
        {
            r.pattern.set (kBD, s, true);
            r.pattern.set (kSD, s, s % 2 == 1);
            r.pattern.set (kCH, s, true);
            r.pattern.setRepeat (kSD, s, 1 + s % 4);
        }
    };

    auto sorted = [] (std::vector<Abs> v)
    {
        std::sort (v.begin(), v.end(), [] (const Abs& a, const Abs& b)
                   { return std::tie (a.sample, a.note, a.on, a.velocity) < std::tie (b.sample, b.note, b.on, b.velocity); });
        return v;
    };

    constexpr long long total = 17 * 6000;
    Rig whole;
    setup (whole);
    whole.play (total, static_cast<int> (total));
    const auto expected = sorted (whole.log);
    CHECK (whole.samples (kBDNote, true).size() == 17 && whole.samples (kCHNote, true).size() > 17); // steps 0..16

    for (const int block : { 1, 7, 100, 480, 1024, 2999, 4096, 6000, 20000 })
    {
        Rig r;
        setup (r);
        r.play (total, block);
        const auto got = sorted (r.log);
        CHECK (got.size() == expected.size());

        for (std::size_t i = 0; i < got.size() && i < expected.size(); ++i)
            CHECK (std::llabs (got[i].sample - expected[i].sample) <= 1 && got[i].note == expected[i].note && got[i].on == expected[i].on);
    }
}

TEST (trackswing_stop_while_a_delayed_note_is_due_leaves_nothing_hanging)
{
    Rig r;
    r.pattern.setTrackSwing (kBD, 75);
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true); // nominal 6000, emitted 9000

    r.run (0.0, 7000);
    CHECK (r.samples (kBDNote, true) == (Samples { 0 }));
    r.run (7000 * 2.0 / kSr, 512, false); // stop before the delayed note is due
    CHECK (r.samples (kBDNote, true).size() == 1 && r.samples (kBDNote, false).size() == 1);

    r.run (4.0, 1000); // playing again from elsewhere: no phantom note from before
    CHECK (r.samples (kBDNote, true).size() == 2 && r.samples (kBDNote, false).size() >= 1);
}

TEST (trackswing_the_mid_export_renders_it)
{
    Pattern p;
    p.setTrackSwing (kBD, 75);

    for (int s = 0; s < 4; ++s)
    {
        p.set (kBD, s, true);
        p.set (kSD, s, true);
    }

    offline::Options o;
    o.blockSize = 333;
    const auto r = offline::render (p, o);
    std::vector<std::int64_t> bd, sd;

    for (const auto& n : r.notes)
        (n.voice == kBD ? bd : sd).push_back (n.tickOn);

    // 960 ticks a quarter: a 1/16 step = 240 ticks, half a step of swing = 120.
    CHECK (bd == (std::vector<std::int64_t> { 0, 360, 480, 840 }));
    CHECK (sd == (std::vector<std::int64_t> { 0, 240, 480, 720 }));
}

// --- The saved state (version 3) -------------------------------------------------------------------------------------------------

namespace
{
juce::String stateText (const Pattern& p)
{
    juce::MemoryBlock block;
    state::write (p, block);
    return block.toString();
}

bool readText (Pattern& p, const juce::String& text) { return state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())); }

juce::String voiceState (const char* attributes, int version = state::kVersion)
{
    return "<TRADO version=\"" + juce::String (version) + "\"><ROW id=\"36\" note=\"36\" steps=\"1\" " + attributes + "/></TRADO>";
}
} // namespace

TEST (trackswing_state_round_trips_and_auto_is_not_written)
{
    Pattern a;
    a.setSwing (58);
    a.setTrackSwing (kBD, 50);
    a.setTrackSwing (kCH, 62);
    a.setTrackSwing (kDefaultRows - 1, 75);
    const auto text = stateText (a);
    CHECK (text.startsWith ("<TRADO version=\"3\""));

    Pattern b;
    b.setTrackSwing (kSD, 70); // Auto in the state: must be cleared by the load
    CHECK (readText (b, text));
    CHECK (b.getSwing() == 58);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (b.getTrackSwing (v) == a.getTrackSwing (v));

    // Only the three tracks with their own swing carry the attribute (the root's "swing" is the global one).
    const auto xml = juce::parseXML (text);
    int written = 0;

    for (auto* voice : xml->getChildWithTagNameIterator ("ROW"))
        written += voice->hasAttribute ("swing") ? 1 : 0;

    CHECK (written == 3);
}

TEST (trackswing_state_with_an_invalid_swing_is_rejected_and_leaves_the_pattern_untouched)
{
    CHECK (readText (*std::make_unique<Pattern>(), voiceState ("swing=\"0\""))); // 0 = Auto, as "len"

    for (const char* bad : { "swing=\"49\"", "swing=\"76\"", "swing=\"1\"", "swing=\"-1\"", "swing=\"x\"", "swing=\"\"", "swing=\"62.5\"" })
    {
        Pattern p;
        p.setTrackSwing (kBD, 66);
        p.set (kSD, 2, true);
        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.getTrackSwing (kBD) == 66 && p.get (kSD, 2) && ! p.get (kBD, 0));
    }
}

TEST (trackswing_a_future_state_is_rejected_and_presets_songs_and_kits_stay_at_their_versions)
{
    Pattern p;
    p.setTrackSwing (kBD, 66);
    CHECK (! readText (p, voiceState ("", state::kVersion + 1)));
    CHECK (! readText (p, voiceState ("swing=\"60\"", state::kVersion + 1)));
    CHECK (p.getTrackSwing (kBD) == 66 && ! p.get (kBD, 0));
    CHECK (readText (p, voiceState ("swing=\"60\"")) && p.getTrackSwing (kBD) == 60 && p.get (kBD, 0));

    // A song carries the track settings that change the notes, the swing of a track among them; a kit holds none (kits are at 3 for the factory kits' name, E22.6).
    juce::MemoryBlock preset, song, kit;
    songio::writePartSong (p, drummer::DrummerState {}, 0, preset); // a song of 1 part, what the preset of one part was
    songio::writeSong (p, drummer::DrummerState {}, song);
    state::writeKit (p, kit);
    CHECK (preset.toString().contains ("\"schema\": 1") && preset.toString().contains ("\"instruments\"") && preset.toString().contains ("\"swing\": 60")); // the track's swing, in instruments
    CHECK (song.toString().contains ("\"schema\": 1") && kit.toString().startsWith ("<TRADOKIT version=\"1\""));
    drummer::DrummerState d;
    CHECK (songio::readSongIntoPart (p, d, 1, preset.getData(), static_cast<int> (preset.getSize())));
}
