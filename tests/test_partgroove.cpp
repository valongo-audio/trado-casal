#include "check.h"

#include "OfflineRender.h"
#include "PatternState.h"
#include "SongIo.h"
#include "Scheduler.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <tuple>
#include <vector>

// Groove per part: every part has its own swing, humanize, beat emphasis, accent velocity, note length and flam time, and the
// scheduler plays every note with the groove of the part it belongs to; the project, the song and the preset of a part save it.
// 120 bpm @ 48 kHz: a 1/16 step = 6000 samples, a bar = 96000.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr double kBpm = 120.0;
constexpr int kBD = 0, kSD = 1, kCH = 4;
constexpr int kBDNote = 36, kSDNote = 38, kCHNote = 42;

struct Hit
{
    long long sample;
    int note;
    bool on;
    int velocity;

    bool operator== (const Hit& o) const { return std::tie (sample, note, on, velocity) == std::tie (o.sample, o.note, o.on, o.velocity); }
};

struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::vector<Hit> log;
    long long pos = 0;

    Rig() { sched.prepare (kSr); }

    /** Plays blocks of `block` samples up to (not past) `endSample`; `before` runs before each block. */
    void play (long long endSample, int block, const std::function<void (long long)>& before = {})
    {
        while (pos < endSample)
        {
            const int n = static_cast<int> (std::min<long long> (block, endSample - pos));

            if (before)
                before (pos);

            sched.process (pattern, { true, static_cast<double> (pos) / kSr * kBpm / 60.0, kBpm }, n, list);

            for (int i = 0; i < list.count; ++i)
            {
                const auto& e = list.events[static_cast<std::size_t> (i)];
                CHECK (e.offset >= 0 && e.offset < n);
                log.push_back ({ pos + e.offset, e.note, e.isNoteOn, e.velocity });
            }

            pos += n;
        }
    }

    std::vector<long long> ons (int note) const
    {
        std::vector<long long> r;

        for (const auto& h : log)
            if (h.on && h.note == note)
                r.push_back (h.sample);

        return r;
    }

    std::vector<Hit> of (int note) const
    {
        std::vector<Hit> r;

        for (const auto& h : log)
            if (h.note == note)
                r.push_back (h);

        return r;
    }

    bool balanced() const
    {
        std::map<int, int> open;

        for (const auto& h : log)
        {
            if (h.on)
                ++open[h.note];
            else if (--open[h.note] < 0)
                return false;
        }

        for (const auto& [note, n] : open)
            if (n != 0)
                return false;

        return true;
    }
};

/** Writes `g` into part `slot` (and checks it was accepted). */
void setGroove (Pattern& p, int slot, groove::Settings g) { CHECK (p.setGrooveAt (slot, g)); }

groove::Settings swingOnly (int swing)
{
    groove::Settings g;
    g.swing = swing;
    return g;
}

// The scenario of the regression test below, verbatim in a program built against the headers of commit 4b3261e (one groove for every part):
// it printed kSameGrooveHash. With the same groove in every part, the per-part scheduler must give exactly the same events.
constexpr std::uint64_t kSameGrooveHash = 0xef3293a7a40e800bull;

std::uint64_t sameGrooveScenarioHash()
{
    std::uint64_t h = 1469598103934665603ull; // FNV-1a over every event of every run
    const auto mix = [&h] (long long x)
    {
        for (int b = 0; b < 8; ++b)
        {
            h ^= static_cast<std::uint64_t> ((x >> (8 * b)) & 0xff);
            h *= 1099511628211ull;
        }
    };

    for (int mode = 0; mode < patswitch::kCount; ++mode)
        for (const int block : { 1, 97, 512, 4096 })
        {
            Scheduler sched;
            sched.prepare (48000.0);
            Pattern p;
            p.setSwitchMode (mode);

            for (int slot = 0; slot < 4; ++slot)
            {
                p.setSelectedPattern (slot);

                if (! p.setNumStepsAt (slot, slot == 2 ? 32 : 16)) // part 3 is longer than the others; an invalid length fails the hash
                    return 0;

                for (int v = 0; v < kDefaultRows; ++v)
                    for (int s = 0; s < 32; ++s)
                    {
                        if ((v * 5 + s * 3 + slot * 7) % 4 == 0)
                            continue;

                        p.set (v, s, true);
                        p.setVelocity (v, s, 20 + (v * 13 + s * 7 + slot) % 100);
                        p.setRepeat (v, s, 1 + (v + s + slot) % 4);
                        p.setChance (v, s, (s + slot) % 5 == 0 ? 60 : 100);
                        p.setAccent (v, s, (v + s) % 6 == 0);
                        p.setFlam (v, s, (v * 3 + s) % 7 == 0);
                        p.setCondition (v, s, (v + s + slot) % 9 == 0 ? condition::k1of2 : condition::kAlways);
                    }

                // The same groove in every part (old code: one value; new code: the same value in each part).
                p.setSwing (64);
                p.setHumanizeVelocity (9);
                p.setHumanizeTiming (7);
                p.setAccentVelocity (115);
                p.setBeatEmphasis (6);
                p.setNoteLength (70);
                p.setFlamTime (25);
            }

            p.setTrackSwing (3, 71);       // a track with its own swing keeps it
            p.setTrackNoteLength (5, 90);  // and one with its own note length
            p.setSelectedPattern (0);

            EventList list;
            long long pos = 0;
            unsigned seed = 777u + static_cast<unsigned> (mode * 31 + block);

            while (pos < 48000LL * 24) // 24 s = 12 bars at 120 bpm
            {
                seed = seed * 1664525u + 1013904223u;

                if ((seed >> 24) % 23 == 0)
                    p.setSelectedPattern (static_cast<int> ((seed >> 16) % 4));

                const int n = block == 97 ? 1 + static_cast<int> ((seed >> 8) % 700) : block;
                sched.process (p, { true, static_cast<double> (pos) / 48000.0 * 2.0, 120.0 }, n, list);

                for (int i = 0; i < list.count; ++i)
                {
                    const auto& e = list.events[static_cast<std::size_t> (i)];
                    mix (pos + e.offset);
                    mix (e.note);
                    mix (e.isNoteOn ? 1 : 0);
                    mix (e.velocity);
                }

                pos += n;
            }
        }

    return h;
}
} // namespace

TEST (partgroove_every_part_keeps_its_own_seven_values)
{
    Pattern p;
    CHECK (p.getGrooveAt (5) == groove::Settings {}); // a new instance: the defaults in every part

    p.setSelectedPattern (2);
    p.setSwing (66);
    p.setHumanizeVelocity (4);
    p.setHumanizeTiming (3);
    p.setAccentVelocity (90);
    p.setBeatEmphasis (7);
    p.setNoteLength (80);
    p.setFlamTime (35);
    CHECK (p.getGrooveAt (2) == (groove::Settings { 66, 4, 3, 90, 7, 80, 35 }));
    CHECK (p.getGroove() == p.getGrooveAt (2)); // without "At": the selected part
    CHECK (p.getGrooveAt (0) == groove::Settings {} && p.getGrooveAt (3) == groove::Settings {});

    p.setSelectedPattern (0);
    CHECK (p.getSwing() == groove::kDefaultSwing && p.getNoteLength() == notelen::kDefault && p.getFlamTime() == flam::kDefaultMs);

    // One invalid value rejects the whole groove; an invalid slot reads the defaults and ignores writes.
    CHECK (! p.setGrooveAt (2, { 66, 4, 3, 90, 7, 80, 51 }));
    CHECK (p.getGrooveAt (2) == (groove::Settings { 66, 4, 3, 90, 7, 80, 35 }));
    CHECK (! p.setGrooveAt (kNumPatterns, groove::Settings {}) && ! p.setSwingAt (-1, 60));
    CHECK (p.getGrooveAt (-1) == groove::Settings {});
    CHECK (! p.setSwingAt (2, 80) && p.getSwingAt (2) == 66);

    // A track with its own swing or note length keeps it in every part; Auto follows each part.
    p.setTrackSwing (kSD, 58);
    p.setTrackNoteLength (kCH, 25);
    CHECK (p.getEffectiveSwingAt (2, kSD) == 58 && p.getEffectiveSwingAt (0, kSD) == 58);
    CHECK (p.getEffectiveSwingAt (2, kBD) == 66 && p.getEffectiveSwingAt (0, kBD) == groove::kDefaultSwing);
    CHECK (p.getEffectiveNoteLengthAt (2, kCH) == 25 && p.getEffectiveNoteLengthAt (2, kBD) == 80 && p.getEffectiveNoteLengthAt (0, kBD) == notelen::kDefault);
}

TEST (partgroove_the_same_groove_in_every_part_sounds_exactly_as_one_groove_did)
{
    CHECK (sameGrooveScenarioHash() == kSameGrooveHash);
}

TEST (partgroove_a_bar_change_plays_the_late_notes_of_the_old_part_with_its_swing)
{
    // A swings 75 %: the four Note Repeat parts of its step 15 (odd) are delayed half a step, so the last two come out after the bar line,
    // where B (straight) already plays. They are A's notes: A's swing, emitted once, in every block size.
    std::vector<Hit> reference;

    for (const int block : { 1, 300, 512, 4096 })
    {
        Rig r;
        r.pattern.set (kBD, 15, true);
        r.pattern.setRepeat (kBD, 15, 4);
        setGroove (r.pattern, 0, swingOnly (75));
        r.pattern.setSelectedPattern (1);
        r.pattern.set (kSD, 0, true);
        r.pattern.set (kSD, 1, true);
        setGroove (r.pattern, 1, swingOnly (50));
        r.pattern.setSelectedPattern (0);

        r.play (192000, block, [&] (long long pos) { if (pos >= 48000) r.pattern.setSelectedPattern (1); });

        CHECK (r.ons (kBDNote) == (std::vector<long long> { 93000, 94500, 96000, 97500 }));
        CHECK (r.ons (kSDNote) == (std::vector<long long> { 96000, 102000 })); // B straight: its odd step 1 is not delayed
        CHECK (r.balanced());

        if (reference.empty())
            reference = r.log;

        CHECK (r.log == reference);
    }
}

TEST (partgroove_a_change_at_the_pattern_end_keeps_each_parts_swing)
{
    for (const int block : { 1, 512, 4096 })
    {
        Rig r;
        r.pattern.setSwitchMode (patswitch::kPatternEnd);
        CHECK (r.pattern.setNumStepsAt (0, 16)); // A ends at 16 steps = 96000
        r.pattern.set (kBD, 15, true);           // its last step, swung by A (0.5 of a step = 3000) and repeated across the switch
        r.pattern.setRepeat (kBD, 15, 4);
        setGroove (r.pattern, 0, swingOnly (75));
        r.pattern.setSelectedPattern (1);
        CHECK (r.pattern.setNumStepsAt (1, 32));
        r.pattern.set (kSD, 16, true);
        r.pattern.set (kSD, 17, true);
        setGroove (r.pattern, 1, swingOnly (60)); // B swings less: 0.2 of a step = 1200 samples
        r.pattern.setSelectedPattern (0);

        r.play (168000, block, [&] (long long pos) { if (pos >= 30000) r.pattern.setSelectedPattern (1); });

        // A's step 15 (nominal 90000) keeps A's swing, also for the two subnotes after the switch at 96000.
        CHECK (r.ons (kBDNote) == (std::vector<long long> { 93000, 94500, 96000, 97500 }));
        // B enters by absolute time (no phase origin): at step 16 it plays its column 16, so its SD comes at steps 16 and 17, with B's swing.
        CHECK (r.ons (kSDNote) == (std::vector<long long> { 96000, 103200 }));
        CHECK (r.balanced());
    }
}

TEST (partgroove_an_immediate_change_keeps_the_delayed_note_of_the_old_part)
{
    Rig r;
    // 1/4 in both parts (the last value of each groove; the rate is per part since D85): a step is a beat (24000), so A's swing delays
    // its odd step by up to half a beat.
    r.pattern.setSwitchMode (patswitch::kImmediate);
    r.pattern.set (kBD, 1, true); // A: BD on step 1, accented
    r.pattern.setAccent (kBD, 1, true);
    setGroove (r.pattern, 0, { 75, 0, 0, 127, 0, 50, 20, 0 });
    r.pattern.setSelectedPattern (1);
    r.pattern.set (kSD, 2, true); // B: SD on step 2, accented, with B's accent velocity
    r.pattern.setAccent (kSD, 2, true);
    setGroove (r.pattern, 1, { 50, 0, 0, 50, 0, 50, 20, 0 });
    r.pattern.setSelectedPattern (0);

    r.play (28800, 1000);
    r.pattern.setSelectedPattern (1); // inside the delay of A's step 1 (nominal 24000, emitted 36000)
    r.play (72000, 1000);

    const auto bd = r.of (kBDNote), sd = r.of (kSDNote);
    CHECK (bd.size() == 2 && bd[0] == (Hit { 36000, kBDNote, true, 127 })); // A's note, A's swing and accent velocity; released by its own noteOff
    CHECK (sd.size() >= 1 && sd[0] == (Hit { 48000, kSDNote, true, 50 }));  // B's note with B's accent velocity
    CHECK (r.balanced() || r.log.back().on);
}

TEST (partgroove_velocity_note_length_and_flam_are_the_parts_own)
{
    Rig r;
    r.pattern.set (kBD, 4, true); // A: an accented flam on beat 2
    r.pattern.setAccent (kBD, 4, true);
    r.pattern.setFlam (kBD, 4, true);
    setGroove (r.pattern, 0, { 50, 0, 0, 127, 0, 50, 20 });
    r.pattern.setSelectedPattern (1);
    r.pattern.set (kBD, 4, true); // B: the same cell, another groove
    r.pattern.setAccent (kBD, 4, true);
    r.pattern.setFlam (kBD, 4, true);
    setGroove (r.pattern, 1, { 50, 0, 0, 60, 10, 100, 50 });
    r.pattern.setSelectedPattern (0);

    r.play (192000, 512, [&] (long long pos) { if (pos >= 1000) r.pattern.setSelectedPattern (1); });

    // A: grace 20 ms (960) before, at 60 % of 127; the hit lasts half a step (3000).
    // B (from 96000): grace 50 ms (2400) before, accent 60 + emphasis 10 on the beat = 70, grace 42; the hit lasts a whole step (6000).
    CHECK (r.of (kBDNote) == (std::vector<Hit> { { 23040, kBDNote, true, 76 }, { 24000, kBDNote, false, 0 }, { 24000, kBDNote, true, 127 }, { 27000, kBDNote, false, 0 },
                                                 { 117600, kBDNote, true, 42 }, { 120000, kBDNote, false, 0 }, { 120000, kBDNote, true, 70 }, { 126000, kBDNote, false, 0 } }));
}

TEST (partgroove_a_track_with_its_own_swing_keeps_it_and_auto_follows_each_part)
{
    Rig r;
    r.pattern.setTrackSwing (kSD, 60); // 0.2 of a step = 1200 samples, in every part
    r.pattern.set (kSD, 1, true);
    r.pattern.set (kCH, 1, true);
    setGroove (r.pattern, 0, swingOnly (75));
    r.pattern.setSelectedPattern (1);
    r.pattern.set (kSD, 1, true);
    r.pattern.set (kCH, 1, true);
    setGroove (r.pattern, 1, swingOnly (50));
    r.pattern.setSelectedPattern (0);

    r.play (192000, 512, [&] (long long pos) { if (pos >= 1000) r.pattern.setSelectedPattern (1); });

    CHECK (r.ons (kSDNote) == (std::vector<long long> { 7200, 103200 }));
    CHECK (r.ons (kCHNote) == (std::vector<long long> { 9000, 102000 })); // Auto: A's 75 %, then B straight
}

TEST (partgroove_switching_between_grooves_loses_and_doubles_nothing_whatever_the_block_size)
{
    // Four parts, four grooves (swing, humanize timing and flam differ); the selection moves in the middle of bars, so the parts change on
    // the same bar lines in every block size and the notes must be the same ones (a sample of rounding apart).
    std::vector<Hit> reference;

    for (const int block : { 1, 64, 333, 512, 4096 })
    {
        Rig r;

        for (int slot = 0; slot < 4; ++slot)
        {
            r.pattern.setSelectedPattern (slot);

            for (int v = 0; v < 6; ++v)
                for (int s = 0; s < 16; ++s)
                    if ((v * 3 + s + slot) % 3 != 0)
                    {
                        r.pattern.set (v, s, true);
                        r.pattern.setRepeat (v, s, 1 + (v + s + slot) % 4);
                        r.pattern.setFlam (v, s, (v + s) % 5 == 0);
                    }

            setGroove (r.pattern, slot, { 50 + slot * 8, slot * 5, slot * 6, 127, slot * 3, 30 + slot * 20, 5 + slot * 15 });
        }

        r.pattern.setSelectedPattern (0);
        r.play (96000LL * 10, block, [&] (long long pos)
        {
            const long long bar = pos / 96000, inBar = pos % 96000;

            if (inBar >= 48000)
                r.pattern.setSelectedPattern (static_cast<int> ((bar * 3 + 1) % 4));
        });

        CHECK (r.balanced() || r.log.back().on);

        if (reference.empty())
        {
            reference = r.log;
            continue;
        }

        // Per note, in order (events of different notes on the same sample may come in another order between block sizes).
        CHECK (r.log.size() == reference.size());
        bool same = r.log.size() == reference.size();

        for (int note = 0; same && note < 128; ++note)
        {
            const auto mine = r.of (note), theirs = [&] { std::vector<Hit> o; for (const auto& h : reference) if (h.note == note) o.push_back (h); return o; }();
            same = mine.size() == theirs.size();

            for (std::size_t i = 0; same && i < mine.size(); ++i)
                same = std::llabs (mine[i].sample - theirs[i].sample) <= 1 && mine[i].on == theirs[i].on && mine[i].velocity == theirs[i].velocity;
        }

        CHECK (same);
    }

    CHECK (reference.size() > 200);
}

TEST (partgroove_the_offline_render_plays_the_selected_part_with_its_groove)
{
    Pattern p;
    p.set (kBD, 1, true);
    setGroove (p, 0, swingOnly (50));
    p.setSelectedPattern (1);
    p.set (kBD, 1, true);
    setGroove (p, 1, swingOnly (75));

    offline::Options opt;
    opt.sampleRate = kSr;
    const auto b = offline::render (p, opt);
    p.setSelectedPattern (0);
    const auto a = offline::render (p, opt);

    CHECK (! a.events.empty() && ! b.events.empty());
    CHECK (a.events.front().sample == 6000 && b.events.front().sample == 9000);
}

// --- The groove of every part in the files  ---------------------------------------------------------------------------

namespace
{
groove::Settings grooveOfSlot (int slot)
{
    return { 50 + slot % 26, slot % 31, slot % 21, 1 + slot * 4, slot % 21, 10 + slot * 2, 5 + slot };
}

bool readState (Pattern& p, const juce::String& text) { return state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())); }
} // namespace

TEST (partgroove_the_state_round_trips_a_groove_per_part)
{
    Pattern a;
    a.setNumParts (kNumPatterns);

    for (int slot = 1; slot < kNumPatterns; ++slot) // part 0 keeps the default: it writes no GROOVE
        CHECK (a.setGrooveAt (slot, grooveOfSlot (slot)));

    juce::MemoryBlock block;
    state::write (a, block);
    const auto text = block.toString();
    CHECK (text.startsWith ("<TRADO version=\"3\"") && ! text.contains ("<GROOVE slot=\"0\"") && text.contains ("<GROOVE slot=\"31\""));
    CHECK (! text.upToFirstOccurrenceOf (">", false, false).contains ("swing=")); // no groove on the root any more

    Pattern b;
    b.setSwing (70); // part 0 of the target: overwritten by the default
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getGrooveAt (0) == groove::Settings {});

    for (int slot = 1; slot < kNumPatterns; ++slot)
        CHECK (b.getGrooveAt (slot) == grooveOfSlot (slot));
}

TEST (partgroove_an_invalid_groove_in_any_part_rejects_the_whole_state)
{
    const juce::String row = "<ROW id=\"36\" note=\"36\" steps=\"1\"/>";

    for (const char* bad : { "<GROOVE swing=\"60\"/>",                                  // no slot
                             "<GROOVE slot=\"32\" swing=\"60\"/>",                       // out of range
                             "<GROOVE slot=\"-1\" swing=\"60\"/>",
                             "<GROOVE slot=\"x\"/>",
                             "<GROOVE slot=\"3\"/><GROOVE slot=\"3\"/>",                  // repeated
                             "<GROOVE slot=\"31\" flamtime=\"51\"/>",                     // a value out of range, in the last part
                             "<GROOVE slot=\"2\" notelen=\"9\"/>",
                             "<GROOVE slot=\"2\" accvel=\"0\"/>" })
    {
        Pattern p;
        p.set (2, 2, true);
        p.setSwingAt (5, 66);
        CHECK (! readState (p, "<TRADO version=\"1\">" + juce::String (bad) + row + "</TRADO>"));
        CHECK (p.get (2, 2) && p.getSwingAt (5) == 66 && p.getGrooveAt (0) == groove::Settings {});
    }

    Pattern p;
    CHECK (readState (p, "<TRADO version=\"1\"><GROOVE slot=\"4\" swing=\"61\"/>" + row + "</TRADO>")); // the absent attributes: their defaults
    CHECK (p.getGrooveAt (4) == swingOnly (61) && p.getGrooveAt (3) == groove::Settings {});

    // The previous version (one groove on the root) is refused: no migration.
    CHECK (! readState (p, "<TRADO version=\"6\" swing=\"70\">" + row + "</TRADO>") && p.getSwingAt (4) == 61);
}

TEST (partgroove_the_song_of_one_part_carries_its_groove)
{
    Pattern a;
    a.set (0, 0, true);
    CHECK (a.setGrooveAt (2, { 68, 6, 4, 99, 5, 75, 30 }));
    drummer::DrummerState d;
    juce::MemoryBlock block;
    songio::writePartSong (a, d, 2, block);
    CHECK (block.toString().contains ("\"swing\": 68") && block.toString().contains ("\"flam_ms\": 30") && songio::songParts (block.getData(), static_cast<int> (block.getSize())) == 1);

    Pattern b;
    b.setNumParts (8);
    b.setSwingAt (1, 55);
    CHECK (songio::readSongIntoPart (b, d, 5, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getGrooveAt (5) == (groove::Settings { 68, 6, 4, 99, 5, 75, 30 }));
    CHECK (b.getSwingAt (1) == 55 && b.getGrooveAt (0) == groove::Settings {}); // only the part it was loaded into

    // A song without a groove loads the default groove; an invalid one rejects the song and leaves the part as it was.
    const std::string plain = R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 16, "rows": [ { "instrument": "kick", "steps": "1" } ] } ] })";
    CHECK (songio::readSongIntoPart (b, d, 5, plain.data(), static_cast<int> (plain.size())) && b.getGrooveAt (5) == groove::Settings {});
    b.setSwingAt (5, 72);
    const std::string invalid = R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 16, "rows": [ { "instrument": "kick", "steps": "11" } ], "groove": { "humanize_timing_ms": 21 } } ] })";
    CHECK (! songio::readSongIntoPart (b, d, 5, invalid.data(), static_cast<int> (invalid.size())) && b.getSwingAt (5) == 72);

    // The retired preset of one part  is refused, whatever its version.
    const std::string old = "<TRADOPRESET version=\"5\" numSteps=\"16\"><ROW id=\"36\" steps=\"1\"/></TRADOPRESET>";
    CHECK (! songio::readSongIntoPart (b, d, 5, old.data(), static_cast<int> (old.size())) && b.getSwingAt (5) == 72);
}

TEST (partgroove_the_song_round_trips_the_groove_of_its_parts)
{
    Pattern a;
    a.setNumParts (3);

    for (int slot = 0; slot < 3; ++slot)
    {
        a.setSelectedPattern (slot);
        a.set (slot, 0, true);
        CHECK (a.setGrooveAt (slot, grooveOfSlot (slot + 7)));
    }

    a.setSelectedPattern (0);
    juce::MemoryBlock block;
    songio::writeSong (a, drummer::DrummerState {}, block);
    CHECK (block.toString().contains ("\"schema\": 1") && block.toString().contains ("\"groove\""));

    Pattern b;
    drummer::DrummerState d;
    b.setNumParts (6);
    CHECK (b.setGrooveAt (5, swingOnly (73)));
    CHECK (songio::readSong (b, d, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getNumParts() == 3);

    for (int slot = 0; slot < 3; ++slot)
        CHECK (b.getGrooveAt (slot) == grooveOfSlot (slot + 7));

    CHECK (b.getGrooveAt (5) == groove::Settings {}); // a part past the song is emptied, groove included

    // A groove value out of range in one part rejects the song.
    std::string text = block.toString().toStdString();
    const auto at = text.find ("\"swing\": ");
    CHECK (at != std::string::npos);
    text.replace (at + 9, 2, "99");
    Pattern c;
    c.setSwingAt (0, 64);
    CHECK (! songio::readSong (c, d, text.data(), static_cast<int> (text.size())) && c.getSwingAt (0) == 64);
}
