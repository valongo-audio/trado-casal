#include "check.h"

#include "MidiExport.h"
#include "OfflineRender.h"
#include "Scheduler.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <tuple>
#include <vector>

// The time offset in the scheduler: every note of a step moves by the step's offset (its part's cell) plus the track's
// (common to the parts), -126..+126 ms; the emission window looks 126 ms further back and ahead; nothing sounds before the restart point:
// the first note of a track there is clamped to it, the rest dropped, and a track that already sent a note across a jump seam gets none.
// 120 bpm @ 48 kHz: a beat = 24000 samples, a bar = 96000, a 1/16 step = 6000, 1 ms = 48 samples (63 ms = 3024, 126 ms = 6048).

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0, kSD = 1, kRS = 2, kCP = 3, kCH = 4, kOH = 5, kLF = 6, kHF = 7;
constexpr int kBDNote = 36, kSDNote = 38, kRSNote = 37, kCPNote = 39, kCHNote = 42, kOHNote = 46, kLFNote = 41, kHFNote = 43;
constexpr long long kMs = 48;
constexpr int kRate8 = 1, kRate32 = 3; // rate::kLabels: 1/8, 1/32

struct Hit
{
    long long sample;
    int note;
    bool on;
    int velocity;

    bool operator== (const Hit& o) const { return std::tie (sample, note, on, velocity) == std::tie (o.sample, o.note, o.on, o.velocity); }
};

using Samples = std::vector<long long>;

/** A host: blocks of any size, a clock of real samples (the log's positions) and a transport position that a locate or a loop moves. */
struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::vector<Hit> log;
    long long clock = 0;    // real samples since the rig started
    double basePpq = 0.0;   // the transport position at `baseClock`
    long long baseClock = 0;
    double bpm = 120.0;

    Rig() { sched.prepare (kSr); }

    double ppqNow() const { return basePpq + static_cast<double> (clock - baseClock) * bpm / 60.0 / kSr; }

    void block (int n, bool playing = true)
    {
        sched.process (pattern, { playing, ppqNow(), bpm }, n, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            CHECK (e.offset >= 0 && e.offset < n);
            log.push_back ({ clock + e.offset, e.note, e.isNoteOn, e.velocity });
        }

        clock += n;
    }

    /** Plays `samples` more in blocks given by `size (index)` (the last one shortened); `before (clock)` runs before each block. */
    void play (long long samples, const std::function<int (int)>& size, const std::function<void (long long)>& before = {})
    {
        const long long end = clock + samples;

        for (int i = 0; clock < end; ++i)
        {
            if (before)
                before (clock);

            block (static_cast<int> (std::min<long long> (std::max (1, size (i)), end - clock)));
        }
    }

    void play (long long samples, int blockSize, const std::function<void (long long)>& before = {})
    {
        play (samples, [blockSize] (int) { return blockSize; }, before);
    }

    /** The next block starts at `ppq` (a locate, or the host looping back). */
    void locate (double ppq)
    {
        basePpq = ppq;
        baseClock = clock;
    }

    void stop() { block (64, false); }

    Samples ons (int note) const
    {
        Samples r;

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

    std::vector<std::pair<long long, int>> onsWithVelocity (int note) const
    {
        std::vector<std::pair<long long, int>> r;

        for (const auto& h : log)
            if (h.on && h.note == note)
                r.emplace_back (h.sample, h.velocity);

        return r;
    }

    /** Every noteOn has its noteOff, and a note is never switched on twice or off when silent. */
    bool balanced() const
    {
        std::map<int, int> open;

        for (const auto& h : log)
        {
            auto& n = open[h.note];

            if (h.on == (n == 1))
                return false;

            n = h.on ? 1 : 0;
        }

        for (const auto& [note, n] : open)
            if (n != 0)
                return false;

        return true;
    }
};

/** The events of every note in order, EXACTLY (events of different notes on one sample may come in another order between block sizes). */
bool sameNotesExactly (const std::vector<Hit>& a, const std::vector<Hit>& b)
{
    if (a.size() != b.size())
        return false;

    for (int note = 0; note < 128; ++note)
    {
        std::vector<Hit> x, y;

        for (const auto& h : a)
            if (h.note == note)
                x.push_back (h);

        for (const auto& h : b)
            if (h.note == note)
                y.push_back (h);

        if (x != y)
            return false;
    }

    return true;
}

/** The same, but a sample apart is the same (a half-sample position rounds by its block start). */
bool sameNotesWithinOneSample (const std::vector<Hit>& a, const std::vector<Hit>& b)
{
    if (a.size() != b.size())
        return false;

    for (int note = 0; note < 128; ++note)
    {
        std::vector<Hit> x, y;

        for (const auto& h : a)
            if (h.note == note)
                x.push_back (h);

        for (const auto& h : b)
            if (h.note == note)
                y.push_back (h);

        if (x.size() != y.size())
            return false;

        for (std::size_t i = 0; i < x.size(); ++i)
            if (std::llabs (x[i].sample - y[i].sample) > 1 || x[i].on != y[i].on || x[i].velocity != y[i].velocity)
                return false;
    }

    return true;
}

/** A pattern with offsets of every kind on several tracks and most of the engine's features. */
void offsetPattern (Pattern& p)
{
    p.setSwing (62);
    p.setHumanizeTiming (10);
    p.setHumanizeVelocity (6);
    p.setFlamTime (30);
    p.setNoteLength (70);

    for (int v = 0; v < 8; ++v)
    {
        for (int s = 0; s < 16; ++s)
        {
            p.set (v, s, (s + v) % 3 != 2);
            p.setVelocity (v, s, 30 + (v * 13 + s * 7) % 90);
            p.setRepeat (v, s, 1 + (v + s) % 4);
            p.setFlam (v, s, (v + s) % 5 == 0);
            p.setChance (v, s, s % 7 == 3 ? 60 : 100);
            CHECK (p.setStepOffset (v, s, (v * 29 + s * 41) % 127 - 63)); // the whole range, both ways
        }
    }

    CHECK (p.setTrackOffset (kBD, -63)); // with a -63 step: -126 ms
    CHECK (p.setTrackOffset (kSD, 63));
    CHECK (p.setTrackOffset (kCH, -20));
    CHECK (p.setTrackOffset (kOH, 41));
    p.setTrackRate (kLF, kRate32); // a fast track: offsets larger than its step reorder its notes
}
} // namespace

TEST (offset_engine_step_and_track_offsets_add_up_and_move_the_note_but_not_its_length)
{
    Rig r;
    r.pattern.set (kBD, 4, true); // 24000
    CHECK (r.pattern.setStepOffset (kBD, 4, -20));
    CHECK (r.pattern.setTrackOffset (kBD, 5));
    r.pattern.set (kSD, 8, true); // 48000, +63 +63
    CHECK (r.pattern.setStepOffset (kSD, 8, 63));
    CHECK (r.pattern.setTrackOffset (kSD, 63));
    r.pattern.set (kRS, 8, true); // 48000, -63 -63
    CHECK (r.pattern.setStepOffset (kRS, 8, -63));
    CHECK (r.pattern.setTrackOffset (kRS, -63));
    r.pattern.set (kCP, 4, true); // no offset at all
    r.play (96000, 512);

    CHECK (r.ons (kBDNote) == Samples { 24000 - 15 * kMs });
    CHECK (r.ons (kSDNote) == Samples { 48000 + 126 * kMs });
    CHECK (r.ons (kRSNote) == Samples { 48000 - 126 * kMs });
    CHECK (r.ons (kCPNote) == Samples { 24000 });

    for (const int note : { kBDNote, kSDNote, kRSNote, kCPNote })
    {
        const auto h = r.of (note);
        CHECK (h.size() == 2 && h[0].on && ! h[1].on && h[1].sample - h[0].sample == 3000); // half a step, as without an offset
    }

    // The track offset is common to the parts; the step offset is the part's own cell.
    Rig p;
    p.pattern.setNumParts (2);
    CHECK (p.pattern.setTrackOffset (kBD, 5));
    p.pattern.set (kBD, 4, true);
    CHECK (p.pattern.setStepOffset (kBD, 4, -10));
    p.pattern.setSelectedPattern (1);
    p.pattern.set (kBD, 4, true);
    CHECK (p.pattern.setStepOffset (kBD, 4, 10));

    offline::Options o;
    o.sampleRate = kSr;
    const auto partTwo = offline::render (p.pattern, o);
    p.pattern.setSelectedPattern (0);
    const auto partOne = offline::render (p.pattern, o);
    CHECK (! partOne.events.empty() && partOne.events.front().sample == 24000 - 5 * kMs);
    CHECK (! partTwo.events.empty() && partTwo.events.front().sample == 24000 + 15 * kMs);
}

TEST (offset_engine_a_note_on_a_block_edge_or_one_sample_either_side_is_played_once_at_its_sample)
{
    // Advanced (-10 ms: 23520, its slot at 24000 lies past the end of the block that emits it) and laid back (+10 ms: 24480).
    for (const int ms : { -10, 10 })
    {
        const long long at = 24000 + ms * kMs;

        for (const long long edge : { at - 1, at, at + 1 })
        {
            Rig r;
            r.pattern.set (kBD, 4, true);
            CHECK (r.pattern.setStepOffset (kBD, 4, ms));
            r.play (48000, [edge] (int i) { return i == 0 ? static_cast<int> (edge) : 512; });

            CHECK (r.ons (kBDNote) == Samples { at });
            CHECK (r.balanced());
        }
    }
}

TEST (offset_engine_every_block_size_gives_the_same_events_on_the_same_samples)
{
    // Without humanize timing every emitted time is a whole sample here, so every block size gives exactly the same events. With it, a
    // position that falls on half a sample may round either way from another block start (as without offsets): within one sample.
    for (const bool humanize : { false, true })
    {
        std::vector<Hit> reference;

        const auto check = [&] (const std::vector<Hit>& log)
        {
            if (reference.empty())
            {
                reference = log;
                CHECK (reference.size() > 150);
                return;
            }

            CHECK (humanize ? sameNotesWithinOneSample (log, reference) : sameNotesExactly (log, reference));
        };

        for (const int block : { 96000, 1, 2, 7, 64, 127, 333, 512, 1000, 4096, 23999 })
        {
            if (humanize && block < 7)
                continue; // the tiny blocks are the slow ones: once is enough

            Rig r;
            offsetPattern (r.pattern);
            CHECK (r.pattern.setHumanizeTiming (humanize ? 10 : 0));
            r.play (96000, block);
            r.stop();
            CHECK (r.balanced());
            check (r.log);
        }

        // Blocks of changing sizes too.
        Rig r;
        offsetPattern (r.pattern);
        CHECK (r.pattern.setHumanizeTiming (humanize ? 10 : 0));
        r.play (96000, [] (int i) { return 1 + (i * 397) % 1500; });
        r.stop();
        check (r.log);
    }
}

TEST (offset_engine_swing_humanize_note_repeat_and_flam_move_with_the_offset)
{
    // Swing delays the odd step, the offset adds to it.
    Rig s;
    CHECK (s.pattern.setSwing (66)); // (66 - 50) / 50 of a step = 1920 samples
    s.pattern.set (kSD, 1, true);
    CHECK (s.pattern.setStepOffset (kSD, 1, 10));
    s.play (24000, 512);
    CHECK (s.ons (kSDNote) == Samples { 6000 + 1920 + 10 * kMs });

    // Note Repeat: every part moves, each keeps its length (half of a third of a step).
    Rig n;
    n.pattern.set (kCP, 4, true);
    n.pattern.setRepeat (kCP, 4, 3);
    CHECK (n.pattern.setStepOffset (kCP, 4, 20));
    n.play (48000, 512);
    CHECK (n.ons (kCPNote) == (Samples { 24000 + 960, 26000 + 960, 28000 + 960 }));

    for (std::size_t i = 0; i + 1 < n.of (kCPNote).size(); i += 2)
        CHECK (n.of (kCPNote)[i + 1].sample - n.of (kCPNote)[i].sample == 1000);

    // Flam: the grace note comes the flam time before the moved hit.
    Rig f;
    CHECK (f.pattern.setFlamTime (20));
    f.pattern.set (kBD, 8, true);
    f.pattern.setFlam (kBD, 8, true);
    f.pattern.setVelocity (kBD, 8, 100);
    CHECK (f.pattern.setStepOffset (kBD, 8, -20));
    f.play (96000, 512);
    CHECK (f.onsWithVelocity (kBDNote) == (std::vector<std::pair<long long, int>> { { 48000 - 1920, 60 }, { 48000 - 960, 100 } }));

    // Humanize timing stays a stateless hash: the same run twice is the same, and a track offset shifts every note by exactly that much.
    const auto run = [] (int trackMs)
    {
        Rig h;
        offsetPattern (h.pattern);

        for (int v = 0; v < 8; ++v)
        {
            h.pattern.setTrackOffset (v, trackMs);

            for (int st = 0; st < 16; ++st)
            {
                h.pattern.setStepOffset (v, st, 0);
                h.pattern.setFlam (v, st, false); // a later hit leaves room for a grace note the run without the offset had to omit
            }
        }

        CHECK (h.pattern.setHumanizeTiming (20));
        h.play (96000 * 2, 700);
        return h.log;
    };

    const auto a = run (0), b = run (0), c = run (30);
    CHECK (a == b);

    std::vector<std::pair<long long, int>> shifted, later;

    for (const auto& h : a)
        if (h.on && h.sample < 96000)
            shifted.emplace_back (h.sample + 30 * kMs, h.velocity);

    for (const auto& h : c)
        if (h.on && h.sample < 96000 + 30 * kMs)
            later.emplace_back (h.sample, h.velocity);

    std::sort (shifted.begin(), shifted.end());
    std::sort (later.begin(), later.end());
    CHECK (shifted.size() > 50 && shifted.size() == later.size());

    for (std::size_t i = 0; i < std::min (shifted.size(), later.size()); ++i)
        CHECK (std::llabs (shifted[i].first - later[i].first) <= 1 && shifted[i].second == later[i].second);
}

TEST (offset_engine_beat_emphasis_is_decided_on_the_nominal_time)
{
    Rig r;
    CHECK (r.pattern.setBeatEmphasis (20));
    r.pattern.set (kRS, 4, true); // on a beat, played 30 ms early: still emphasised
    r.pattern.setVelocity (kRS, 4, 100);
    CHECK (r.pattern.setStepOffset (kRS, 4, -30));
    r.pattern.set (kCP, 2, true); // the off-beat 8th, played late: half of it
    r.pattern.setVelocity (kCP, 2, 100);
    CHECK (r.pattern.setStepOffset (kCP, 2, 63));
    r.pattern.set (kLF, 3, true); // a 16th moved onto the beat (18000 + 6048 = 24048): not emphasised
    r.pattern.setVelocity (kLF, 3, 100);
    CHECK (r.pattern.setStepOffset (kLF, 3, 63));
    CHECK (r.pattern.setTrackOffset (kLF, 63));
    r.pattern.set (kHF, 5, true); // and one from after it (30000 - 6048 = 23952)
    r.pattern.setVelocity (kHF, 5, 100);
    CHECK (r.pattern.setStepOffset (kHF, 5, -63));
    CHECK (r.pattern.setTrackOffset (kHF, -63));
    r.play (48000, 512);

    using V = std::vector<std::pair<long long, int>>;
    CHECK (r.onsWithVelocity (kRSNote) == (V { { 24000 - 1440, 120 } }));
    CHECK (r.onsWithVelocity (kCPNote) == (V { { 12000 + 3024, 110 } }));
    CHECK (r.onsWithVelocity (kLFNote) == (V { { 24048, 100 } }));
    CHECK (r.onsWithVelocity (kHFNote) == (V { { 23952, 100 } }));
}

TEST (offset_engine_a_start_clamps_the_first_advanced_note_to_the_start_and_drops_the_ones_after_it)
{
    // From ppq 0: step 0 at -30 ms would be before the start, so it plays at the start; its flam grace note has no room and is omitted.
    Rig z;
    z.pattern.set (kBD, 0, true);
    z.pattern.setFlam (kBD, 0, true);
    CHECK (z.pattern.setStepOffset (kBD, 0, -30));
    z.pattern.set (kBD, 4, true);
    CHECK (z.pattern.setStepOffset (kBD, 4, -30));
    z.play (48000, 512);
    CHECK (z.ons (kBDNote) == (Samples { 0, 24000 - 1440 }));
    CHECK (z.balanced());

    // From ppq 1 (24000 samples in): step 4 (-83 ms) is clamped to the start; step 5 (-126 ms, 1.25 - 0.252 < 1) would also fall before it
    // and is dropped (no pile-up on the start); step 6 (-63 ms) is after the start and plays where it belongs. The same in every block size.
    for (const int block : { 1, 100, 512, 5000, 48000 })
    {
        Rig r;
        r.locate (1.0);
        CHECK (r.pattern.setTrackOffset (kBD, -63));

        for (const int s : { 4, 5, 6 })
            r.pattern.set (kBD, s, true);

        CHECK (r.pattern.setStepOffset (kBD, 4, -20));
        CHECK (r.pattern.setStepOffset (kBD, 5, -63));
        r.play (24000, block);
        r.stop();
        CHECK (r.ons (kBDNote) == (Samples { 0, 12000 - 3024 }));
        CHECK (r.balanced());
    }

    // From the pre-roll (ppq -1): the advanced step 0 plays at ppq 0, never before it (nothing sounds at a negative position).
    Rig p;
    p.locate (-1.0);
    p.pattern.set (kBD, 0, true);
    CHECK (p.pattern.setStepOffset (kBD, 0, -30));
    p.play (48000, 512);
    CHECK (p.ons (kBDNote) == Samples { 24000 });

    // A note of another track that was not advanced past the start is untouched by the clamp of this one.
    Rig q;
    q.pattern.set (kBD, 0, true);
    CHECK (q.pattern.setTrackOffset (kBD, -10));
    q.pattern.set (kSD, 0, true);
    CHECK (q.pattern.setTrackOffset (kSD, 10));
    q.play (24000, 512);
    CHECK (q.ons (kBDNote) == Samples { 0 });
    CHECK (q.ons (kSDNote) == Samples { 480 });
}

TEST (offset_engine_a_host_loop_plays_the_advanced_downbeat_once_at_the_seam)
{
    // A loop of one bar with an early kick (-20 ms) on beats 1 and 3, and a closed hi-hat on time on beat 1. Before the loop wraps, the
    // kick of the next bar's beat 1 (the same column) is already sent 20 ms early; after the jump back the clamped beat 1 is not added on
    // top of it. The pass sounds like straight playback: one kick per beat, 20 ms early (the very first, clamped to the start).
    for (const int block : { 256, 512, 1000 })
    {
        Rig r;
        r.pattern.set (kBD, 0, true);
        r.pattern.set (kBD, 8, true);
        CHECK (r.pattern.setTrackOffset (kBD, -20));
        r.pattern.set (kCH, 0, true);

        for (int pass = 0; pass < 3; ++pass)
        {
            r.locate (0.0);
            r.play (96000, block);
        }

        r.stop();
        CHECK (r.ons (kBDNote) == (Samples { 0, 47040, 95040, 143040, 191040, 239040, 287040 }));
        CHECK (r.ons (kCHNote) == (Samples { 0, 96000, 192000 }));
        CHECK (r.balanced());
    }

    // A loop of three beats ends where the kick has no note: nothing was sent across the seam, so after each jump back the advanced
    // beat 1 is clamped to the loop start and plays.
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 8, true);
    CHECK (r.pattern.setTrackOffset (kBD, -20));

    for (int pass = 0; pass < 2; ++pass)
    {
        r.locate (0.0);
        r.play (72000, 512);
    }

    r.stop();
    CHECK (r.ons (kBDNote) == (Samples { 0, 47040, 72000, 72000 + 47040 }));
    CHECK (r.balanced());
}

TEST (offset_engine_a_jump_forward_clamps_the_first_note_at_the_new_position)
{
    Rig r;
    r.pattern.set (kBD, 4, true);  // skipped by the jump
    r.pattern.set (kBD, 8, true);  // 2.0, 20 ms early: clamped to the new position
    CHECK (r.pattern.setStepOffset (kBD, 4, -20));
    CHECK (r.pattern.setStepOffset (kBD, 8, -20));
    r.pattern.set (kCH, 9, true);  // 2.25, 63 ms early: still after the new position
    CHECK (r.pattern.setStepOffset (kCH, 9, -63));
    r.play (12000, 512);           // up to ppq 0.5
    r.locate (2.0);
    r.play (24000, 512);
    r.stop();

    CHECK (r.ons (kBDNote) == Samples { 12000 });
    CHECK (r.ons (kCHNote) == Samples { 12000 + 6000 - 3024 });
    CHECK (r.balanced());
}

TEST (offset_engine_a_part_change_at_the_bar_or_the_pattern_end_reads_every_note_from_the_part_of_its_slot)
{
    // Part 1 (velocity 50) and part 2 (velocity 90). The kick of part 2's first step, 40 ms early, goes out before the bar line with
    // part 2's cells; the snare of part 1's last step, 126 ms late, comes after the line with part 1's. Nothing is doubled: part 1's step 0
    // does not sound at the line. The same in every block size.
    for (const int mode : { patswitch::kBar, patswitch::kPatternEnd })
        for (const int block : { 3, 300, 512, 4096 })
        {
            Rig r;
            r.pattern.setNumParts (2);
            r.pattern.setSwitchMode (mode);
            CHECK (r.pattern.setTrackOffset (kSD, 63));

            for (int slot = 0; slot < 2; ++slot)
            {
                const int vel = slot == 0 ? 50 : 90;
                r.pattern.setSelectedPattern (slot);
                r.pattern.set (kBD, 0, true);
                r.pattern.setVelocity (kBD, 0, vel);
                CHECK (r.pattern.setStepOffset (kBD, 0, -40));
                r.pattern.set (kSD, slot == 0 ? 15 : 0, true);
                r.pattern.setVelocity (kSD, slot == 0 ? 15 : 0, vel);
                CHECK (r.pattern.setStepOffset (kSD, slot == 0 ? 15 : 0, slot == 0 ? 63 : -63));
            }

            r.pattern.setSelectedPattern (0);
            r.play (200000, block, [&] (long long clock) { if (clock >= 1000) r.pattern.setSelectedPattern (1); });
            r.stop();

            using V = std::vector<std::pair<long long, int>>;
            CHECK (r.onsWithVelocity (kBDNote) == (V { { 0, 50 }, { 96000 - 1920, 90 }, { 192000 - 1920, 90 } }));
            CHECK (r.onsWithVelocity (kSDNote) == (V { { 96000, 90 }, { 90000 + 6048, 50 }, { 192000, 90 } }));
            CHECK (r.balanced());
        }
}

TEST (offset_engine_what_was_sent_ahead_stays_sent_when_the_part_changes_late_or_at_once)
{
    using V = std::vector<std::pair<long long, int>>;

    const auto twoParts = [] (Rig& r, int mode)
    {
        r.pattern.setNumParts (2);
        r.pattern.setSwitchMode (mode);
        CHECK (r.pattern.setTrackOffset (kBD, -20));

        for (int slot = 0; slot < 2; ++slot)
        {
            r.pattern.setSelectedPattern (slot);

            for (const int s : { 0, 4, 8, 12 })
            {
                r.pattern.set (kBD, s, true);
                r.pattern.setVelocity (kBD, s, slot == 0 ? 50 : 90);
            }
        }

        r.pattern.setSelectedPattern (0);
    };

    // Bar mode, part 2 chosen 500 samples before the line (less than the 20 ms of advance), after the kick of the line went out (95040)
    // from part 1 (velocity 50): part 2's is not added. One kick there, never two; part 2 plays from its next note on.
    {
        Rig r;
        twoParts (r, patswitch::kBar);
        r.play (120000, 500, [&] (long long clock) { if (clock >= 95500) r.pattern.setSelectedPattern (1); });
        r.stop();
        CHECK (r.onsWithVelocity (kBDNote) == (V { { 0, 50 }, { 23040, 50 }, { 47040, 50 }, { 71040, 50 }, { 95040, 50 }, { 119040, 90 } }));
        CHECK (r.balanced());
    }

    // Immediate mode at 23500: the kick of beat 2 (23040) was sent before the switch, from part 1; part 2's is not played. From then on
    // part 2 (velocity 90).
    {
        Rig r;
        twoParts (r, patswitch::kImmediate);
        r.play (96000, 500, [&] (long long clock) { if (clock >= 23500) r.pattern.setSelectedPattern (1); });
        r.stop();
        CHECK (r.onsWithVelocity (kBDNote) == (V { { 0, 50 }, { 23040, 50 }, { 47040, 90 }, { 71040, 90 }, { 95040, 90 } }));
        CHECK (r.balanced());
    }

    // Immediate mode in the middle of a beat: nothing was sent ahead, nothing is lost.
    {
        Rig r;
        twoParts (r, patswitch::kImmediate);
        r.play (96000, 500, [&] (long long clock) { if (clock >= 30000) r.pattern.setSelectedPattern (1); });
        r.stop();
        CHECK (r.onsWithVelocity (kBDNote) == (V { { 0, 50 }, { 23040, 50 }, { 47040, 90 }, { 71040, 90 }, { 95040, 90 } }));
        CHECK (r.balanced());
    }
}

TEST (offset_engine_a_part_at_another_rate_enters_with_its_offset_on_its_own_grid)
{
    // Part 1 at 1/16, part 2 at 1/8; the kick follows the part and plays 30 ms early everywhere. Part 2's first 1/8 goes out before the line.
    for (const int block : { 7, 512, 3000 })
    {
        Rig r;
        r.pattern.setNumParts (2);
        CHECK (r.pattern.setTrackOffset (kBD, -30));

        for (int s = 0; s < 16; ++s)
            r.pattern.set (kBD, s, true);

        r.pattern.setSelectedPattern (1);
        CHECK (r.pattern.setPatternRate (kRate8));

        for (int s = 0; s < 16; ++s)
            r.pattern.set (kBD, s, true);

        r.pattern.setSelectedPattern (0);
        r.play (144000, block, [&] (long long clock) { if (clock >= 1000) r.pattern.setSelectedPattern (1); });
        r.stop();

        Samples expected { 0 };

        for (long long t = 6000; t < 96000; t += 6000)
            expected.push_back (t - 1440);

        for (long long t = 96000; t - 1440 < 144000; t += 12000) // the one at 144000 is sent inside the run, 30 ms early
            expected.push_back (t - 1440);

        CHECK (r.ons (kBDNote) == expected);
        CHECK (r.balanced());
    }
}

TEST (offset_engine_choke_and_retrigger_follow_the_emitted_order)
{
    Rig r;
    // Retrigger: a kick that lasts its whole step is cut by the next step played 40 ms early (the cut noteOff first, one noteOn).
    CHECK (r.pattern.setTrackNoteLength (kBD, 100));
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true);
    CHECK (r.pattern.setStepOffset (kBD, 1, -40));
    // Two snare steps that cross: step 2 late by 63 ms, step 3 early by 63 ms; step 3 sounds first and step 2 cuts it.
    r.pattern.set (kSD, 2, true);
    r.pattern.set (kSD, 3, true);
    CHECK (r.pattern.setStepOffset (kSD, 2, 63));
    CHECK (r.pattern.setStepOffset (kSD, 3, -63));
    // Choke (CH and OH, group 1): the open hat of step 2 lasts its step; the closed hat of step 3, 63 ms early, chokes it there.
    CHECK (r.pattern.setTrackNoteLength (kOH, 100));
    r.pattern.set (kOH, 2, true);
    r.pattern.set (kCH, 3, true);
    CHECK (r.pattern.setStepOffset (kCH, 3, -63));
    r.play (48000, 512);
    r.stop();

    CHECK (r.of (kBDNote) == (std::vector<Hit> { { 0, kBDNote, true, 100 }, { 4080, kBDNote, false, 0 }, { 4080, kBDNote, true, 100 }, { 4080 + 6000, kBDNote, false, 0 } }));
    CHECK (r.of (kSDNote) == (std::vector<Hit> { { 14976, kSDNote, true, 100 }, { 15024, kSDNote, false, 0 }, { 15024, kSDNote, true, 100 }, { 18024, kSDNote, false, 0 } }));
    CHECK (r.of (kOHNote) == (std::vector<Hit> { { 12000, kOHNote, true, 100 }, { 14976, kOHNote, false, 0 } }));
    CHECK (r.ons (kCHNote) == Samples { 14976 });
    CHECK (r.balanced());
}

TEST (offset_engine_the_offline_render_and_the_mid_file_start_at_zero_and_take_nothing_from_the_next_lap)
{
    Pattern p;
    p.set (kBD, 0, true);
    p.set (kBD, 8, true);
    CHECK (p.setTrackOffset (kBD, -30));
    p.set (kSD, 15, true); // 126 ms late: past the end of the last lap
    CHECK (p.setStepOffset (kSD, 15, 63));
    CHECK (p.setTrackOffset (kSD, 63));

    offline::Options o;
    o.sampleRate = kSr;
    o.laps = 1;

    const auto onsOf = [] (const offline::Result& r, int note)
    {
        Samples s;

        for (const auto& e : r.events)
            if (e.isNoteOn && e.note == note)
                s.push_back (e.sample);

        return s;
    };

    // One lap: the first kick is clamped to 0 (never negative), and the early kick of the next lap's beat 1 is not in the file; the late
    // snare of the last step falls past the end and is cut, as the file ends there.
    const auto one = offline::render (p, o);
    CHECK (onsOf (one, kBDNote) == (Samples { 0, 48000 - 1440 }));
    CHECK (onsOf (one, kSDNote).empty());

    for (const auto& e : one.events)
        CHECK (e.sample >= 0);

    // Two laps: the second lap's beat 1 is early, inside the first lap; the first lap's late snare is inside the second.
    o.laps = 2;
    const auto two = offline::render (p, o);
    CHECK (onsOf (two, kBDNote) == (Samples { 0, 48000 - 1440, 96000 - 1440, 144000 - 1440 }));
    CHECK (onsOf (two, kSDNote) == Samples { 90000 + 6048 });

    for (const int block : { 1, 100, 4096 }) // the render does not depend on its block size
    {
        o.blockSize = block;
        const auto b = offline::render (p, o);
        CHECK (onsOf (b, kBDNote) == onsOf (two, kBDNote) && onsOf (b, kSDNote) == onsOf (two, kSDNote));
    }

    // The .mid: every event at tick 0 or later, the first note at tick 0, two kicks in one lap.
    midiexport::FileOptions fo;
    const auto file = midiexport::build (one, fo);
    CHECK (file.getNumTracks() == 1);
    const auto* track = file.getTrack (0);
    int noteOns = 0;
    double firstOn = -1.0;

    for (int i = 0; i < track->getNumEvents(); ++i)
    {
        const auto& m = track->getEventPointer (i)->message;
        CHECK (m.getTimeStamp() >= 0.0);

        if (m.isNoteOn())
        {
            if (noteOns++ == 0)
                firstOn = m.getTimeStamp();
        }
    }

    CHECK (noteOns == 2 && firstOn == 0.0);
}

TEST (offset_engine_mute_solo_and_level_act_as_always_on_moved_notes)
{
    Rig r;
    r.pattern.set (kBD, 4, true);
    CHECK (r.pattern.setStepOffset (kBD, 4, -63));
    CHECK (r.pattern.setLevel (kBD, 50));
    r.pattern.set (kSD, 4, true);
    CHECK (r.pattern.setStepOffset (kSD, 4, -63));
    r.pattern.setMute (kSD, true); // a muted track neither plays nor sends anything ahead
    r.play (48000, 512);

    using V = std::vector<std::pair<long long, int>>;
    CHECK (r.onsWithVelocity (kBDNote) == (V { { 24000 - 3024, 50 } }));
    CHECK (r.ons (kSDNote).empty());
}
