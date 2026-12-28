#include "check.h"

#include "Scheduler.h"

#include <memory>
#include <set>
#include <vector>

// Per-track rate, direction and rotation. 120 bpm @ 48 kHz: one beat (ppq 1) = 24000 samples.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0;
constexpr int kSD = 1;
constexpr int kBDNote = 36;
constexpr int kSDNote = 38;
constexpr long long kBeat = 24000;

struct Abs
{
    long long sample;
    int note;
    bool on;
};

struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::vector<Abs> log;
    long long pos = 0;

    explicit Rig (long long startSample = 0) : pos (startSample) { sched.prepare (kSr); }

    void run (double ppq, int n, bool playing = true, double bpm = 120.0)
    {
        sched.process (pattern, { playing, ppq, bpm }, n, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            log.push_back ({ pos + e.offset, e.note, e.isNoteOn });
        }

        pos += n;
    }

    /** Plays `beats` quarter notes from ppq `from` in blocks of `block` samples. */
    void play (double from, double beats, int block = 512)
    {
        const long long total = static_cast<long long> (beats * kBeat);
        long long done = 0;

        while (done < total)
        {
            const int n = static_cast<int> (std::min<long long> (block, total - done));
            run (from + static_cast<double> (done) / kBeat, n);
            done += n;
        }
    }

    std::vector<long long> noteOns (int note) const
    {
        std::vector<long long> v;

        for (const auto& e : log)
            if (e.on && e.note == note)
                v.push_back (e.sample);

        return v;
    }

    std::vector<long long> noteOffs (int note) const
    {
        std::vector<long long> v;

        for (const auto& e : log)
            if (! e.on && e.note == note)
                v.push_back (e.sample);

        return v;
    }
};

void fillTrack (Pattern& p, int voice)
{
    for (int s = 0; s < kMaxSteps; ++s)
        p.set (voice, s, true);
}
} // namespace

TEST (tracks_rate_table_matches_the_spec)
{
    CHECK (rate::kCount == 7);
    CHECK (rate::kDefault == 2);
    CHECK (rate::stepPpq (0) == 1.0 && rate::stepPpq (1) == 0.5 && rate::stepPpq (2) == 0.25 && rate::stepPpq (3) == 0.125);
    CHECK (std::abs (rate::stepPpq (4) - 1.0 / 3.0) < 1e-12);
    CHECK (std::abs (rate::stepPpq (5) - 1.0 / 6.0) < 1e-12);
    CHECK (std::abs (rate::stepPpq (6) - 1.0 / 12.0) < 1e-12);
    CHECK (EventList::kCapacity == 1024);
}

TEST (tracks_every_rate_places_note_ons_on_its_own_grid)
{
    const long long stepSamples[] = { 24000, 12000, 6000, 3000, 8000, 4000, 2000 };

    for (int r = 0; r < rate::kCount; ++r)
    {
        Rig rig;
        fillTrack (rig.pattern, kBD);
        rig.pattern.setTrackRate (kBD, r);
        rig.play (0.0, 2.0);

        const auto on = rig.noteOns (kBDNote);
        const auto off = rig.noteOffs (kBDNote);
        const long long len = stepSamples[r];

        CHECK (static_cast<long long> (on.size()) == 2 * kBeat / len);

        for (std::size_t i = 0; i < on.size(); ++i)
            CHECK (on[i] == static_cast<long long> (i) * len);

        // Half a step later, and every noteOn gets its noteOff.
        for (std::size_t i = 0; i + 1 < on.size(); ++i)
            CHECK (i < off.size() && off[i] == on[i] + len / 2);
    }
}

TEST (tracks_follow_the_pattern_rate_until_they_have_their_own)
{
    Rig rig;
    fillTrack (rig.pattern, kBD);
    fillTrack (rig.pattern, kSD);

    CHECK (rig.pattern.getPatternRate() == rate::kDefault);
    CHECK (rig.pattern.getTrackRate (kBD) == rate::kFollowPattern);
    CHECK (rig.pattern.getEffectiveRate (kBD) == 2);

    rig.pattern.setPatternRate (1); // 1/8: both tracks follow
    CHECK (rig.pattern.getEffectiveRate (kBD) == 1);

    rig.pattern.setTrackRate (kSD, 3); // SD has its own 1/32
    rig.play (0.0, 1.0);

    CHECK (rig.noteOns (kBDNote).size() == 2);  // 1/8: two per beat
    CHECK (rig.noteOns (kSDNote).size() == 8);  // 1/32: eight per beat
}

TEST (tracks_two_tracks_with_different_rates_advance_independently)
{
    Rig rig;
    fillTrack (rig.pattern, kBD);
    fillTrack (rig.pattern, kSD);
    rig.pattern.setTrackRate (kBD, 2);  // 1/16: 6000
    rig.pattern.setTrackRate (kSD, 4);  // 1/8T: 8000
    rig.play (0.0, 2.0);

    const auto bd = rig.noteOns (kBDNote);
    const auto sd = rig.noteOns (kSDNote);
    CHECK (bd.size() == 8 && sd.size() == 6);

    for (std::size_t i = 0; i < bd.size(); ++i)
        CHECK (bd[i] == static_cast<long long> (i) * 6000);

    for (std::size_t i = 0; i < sd.size(); ++i)
        CHECK (sd[i] == static_cast<long long> (i) * 8000);
}

TEST (tracks_each_track_reads_its_own_column_at_its_own_rate)
{
    // BD only has column 4 on. At 1/16 it fires at step 4 (24000 samples); at 1/8 at step 4 = 2 beats = 48000.
    Rig rig;
    rig.pattern.set (kBD, 4, true);
    rig.pattern.set (kSD, 4, true);
    rig.pattern.setTrackRate (kSD, 1);
    rig.play (0.0, 4.0);

    CHECK (rig.noteOns (kBDNote).front() == 4 * 6000);
    CHECK (rig.noteOns (kSDNote).front() == 4 * 12000);
}

TEST (tracks_note_repeat_scales_with_the_track_rate)
{
    // 1/8 step = 12000 samples; repeat 2 = parts of 6000 with a noteOff 3000 later.
    Rig rig;
    rig.pattern.set (kBD, 0, true);
    rig.pattern.setRepeat (kBD, 0, 2);
    rig.pattern.setTrackRate (kBD, 1);
    rig.play (0.0, 0.5);

    CHECK (rig.noteOns (kBDNote) == (std::vector<long long> { 0, 6000 }));
    CHECK (rig.noteOffs (kBDNote) == (std::vector<long long> { 3000, 9000 }));

    // Triplet 1/8T step = 8000 samples; repeat 4 = parts of 2000.
    Rig t;
    t.pattern.set (kBD, 0, true);
    t.pattern.setRepeat (kBD, 0, 4);
    t.pattern.setTrackRate (kBD, 4);
    t.play (0.0, 1.0 / 3.0 + 0.001);

    CHECK (t.noteOns (kBDNote) == (std::vector<long long> { 0, 2000, 4000, 6000 }));
}

TEST (tracks_trackcolumn_forward_backward_pingpong)
{
    const int n = 16;

    for (int k = 0; k < 100; ++k)
    {
        CHECK (Scheduler::trackColumn (0, k, n, direction::kForward, 0) == k % n);
        CHECK (Scheduler::trackColumn (0, k, n, direction::kBackward, 0) == n - 1 - k % n);
    }

    // Ping-pong: 0..15, 14..1, then 0 again (the ends are not repeated); period 30.
    std::vector<int> seq;
    for (int k = 0; k < 32; ++k)
        seq.push_back (Scheduler::trackColumn (0, k, n, direction::kPingPong, 0));

    const std::vector<int> expected { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
                                      14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1 };
    CHECK (seq == expected);

    // Other lengths: period 2n-2.
    for (int len : { 32, 64 })
        for (int k = 0; k < 4 * len; ++k)
        {
            const int c = Scheduler::trackColumn (0, k, len, direction::kPingPong, 0);
            CHECK (c >= 0 && c < len);
            CHECK (c == Scheduler::trackColumn (0, k + 2 * len - 2, len, direction::kPingPong, 0));
        }
}

TEST (tracks_random_direction_is_stateless_and_repeatable)
{
    const int n = 16;
    std::set<int> seen;
    std::vector<int> a, b;

    for (int k = 0; k < n; ++k)
    {
        const int c = Scheduler::trackColumn (3, k, n, direction::kRandom, 0);
        CHECK (c >= 0 && c < n);
        seen.insert (c);
        a.push_back (c);
    }

    CHECK (seen.size() >= 6); // not stuck on a few columns

    // The same on the next loop and on a different "visit" order: depends only on (track, k mod n).
    for (int k = 0; k < n; ++k)
        b.push_back (Scheduler::trackColumn (3, k + 5 * n, n, direction::kRandom, 0));

    CHECK (a == b);

    // Another track reads a different order.
    int differ = 0;

    for (int k = 0; k < n; ++k)
        differ += Scheduler::trackColumn (4, k, n, direction::kRandom, 0) != a[static_cast<std::size_t> (k)] ? 1 : 0;

    CHECK (differ > 0);
}

TEST (tracks_rotation_shifts_the_data_before_the_direction)
{
    const int n = 16;

    // Data column 0 sits at position `rotation` (right shift); so position p reads column p - rotation.
    CHECK (Scheduler::trackColumn (0, 3, n, direction::kForward, 3) == 0);
    CHECK (Scheduler::trackColumn (0, 0, n, direction::kForward, 3) == 13); // wraps
    CHECK (Scheduler::trackColumn (0, 0, n, direction::kForward, 63) == 1); // 63 = 15 mod 16 = one to the left
    CHECK (Scheduler::trackColumn (0, 0, 32, direction::kForward, 63) == 1); // 63 mod 64 is one to the left for every length

    // Applied before the direction: backward reads rotated position 15 - (k mod 16), then maps it back to data.
    CHECK (Scheduler::trackColumn (0, 0, n, direction::kBackward, 3) == 12);
    CHECK (Scheduler::trackColumn (0, 12, n, direction::kBackward, 3) == 0);

    // Every rotation is a bijection of the columns for forward playback.
    for (int rot : { 0, 1, 5, 15, 17, 40, 63 })
    {
        std::set<int> cols;
        for (int k = 0; k < n; ++k)
            cols.insert (Scheduler::trackColumn (0, k, n, direction::kForward, rot));

        CHECK (static_cast<int> (cols.size()) == n);
    }
}

TEST (tracks_scheduler_plays_forward_backward_and_pingpong_columns)
{
    // BD has columns 0, 3 and 15 on; step = 6000 samples at the default rate.
    auto make = [] (int dir)
    {
        auto rig = std::make_unique<Rig>();
        for (int c : { 0, 3, 15 })
            rig->pattern.set (kBD, c, true);
        rig->pattern.setDirection (kBD, dir);
        rig->play (0.0, 8.0); // 32 steps
        return rig;
    };

    auto steps = [] (const Rig& r)
    {
        std::vector<long long> s;
        for (auto on : r.noteOns (kBDNote))
            s.push_back (on / 6000);
        return s;
    };

    CHECK (steps (*make (direction::kForward)) == (std::vector<long long> { 0, 3, 15, 16, 19, 31 }));
    CHECK (steps (*make (direction::kBackward)) == (std::vector<long long> { 0, 12, 15, 16, 28, 31 }));
    // Ping-pong: column 0 at k = 0 and 30, 3 at k = 3 and 27, 15 at k = 15 only.
    CHECK (steps (*make (direction::kPingPong)) == (std::vector<long long> { 0, 3, 15, 27, 30 }));
}

TEST (tracks_scheduler_applies_the_rotation)
{
    Rig rig;
    rig.pattern.set (kBD, 0, true);
    rig.pattern.setRotation (kBD, 3);
    rig.play (0.0, 4.0);
    CHECK (rig.noteOns (kBDNote) == (std::vector<long long> { 3 * 6000 }));

    Rig left;
    left.pattern.set (kBD, 0, true);
    left.pattern.rotate (kBD, -1); // one to the left: 63
    CHECK (left.pattern.getRotation (kBD) == 63);
    left.play (0.0, 4.0);
    CHECK (left.noteOns (kBDNote) == (std::vector<long long> { 15 * 6000 }));

    // 32 steps: -1 puts column 0 on step 31.
    Rig long32;
    long32.pattern.setNumSteps (32);
    long32.pattern.set (kBD, 0, true);
    long32.pattern.rotate (kBD, -1);
    long32.play (0.0, 8.0);
    CHECK (long32.noteOns (kBDNote) == (std::vector<long long> { 31 * 6000 }));
}

TEST (tracks_rate_direction_and_rotation_combine)
{
    // 1/8T (8000), backward, rotation 2, column 5 only: rotated position 7 -> backward reads it at k = 15 - 7 = 8.
    Rig rig;
    rig.pattern.set (kBD, 5, true);
    rig.pattern.setTrackRate (kBD, 4);
    rig.pattern.setDirection (kBD, direction::kBackward);
    rig.pattern.setRotation (kBD, 2);
    rig.play (0.0, 6.0);

    const auto on = rig.noteOns (kBDNote);
    CHECK (! on.empty() && on.front() == 8 * 8000);
}

TEST (tracks_playback_from_a_jump_is_identical_to_continuous_playback)
{
    // Stateless playback: starting at ppq 2.5 gives exactly the events a continuous run produces from there.
    auto setup = [] (Rig& r)
    {
        for (int v : { 0, 1, 4 })
            for (int s = 0; s < 16; ++s)
                r.pattern.set (v, s, (s * 7 + v) % 3 != 0);

        r.pattern.setTrackRate (0, 4);                          // triplet
        r.pattern.setTrackRate (1, 3);                          // 1/32
        r.pattern.setDirection (0, direction::kRandom);
        r.pattern.setDirection (1, direction::kPingPong);
        r.pattern.setRotation (1, 5);
        r.pattern.setRepeat (4, 2, 3);
        r.pattern.setChance (0, 3, 50);
    };

    Rig full;
    setup (full);
    full.play (0.0, 12.0, 300);

    const double from = 2.5;
    const long long fromSample = static_cast<long long> (from * kBeat);
    Rig late (fromSample); // absolute positions line up with the continuous log
    setup (late);
    late.play (from, 6.0, 777);

    // Compare noteOns between ppq 2.5 and 8.5 (late covers 6 beats from 2.5).
    const long long end = static_cast<long long> (8.5 * kBeat);

    for (int note : { 36, 38, 42 })
    {
        std::vector<long long> a, b;

        for (auto s : full.noteOns (note))
            if (s >= fromSample && s < end)
                a.push_back (s);

        for (auto s : late.noteOns (note))
            if (s < end)
                b.push_back (s);

        CHECK (! a.empty());
        CHECK (a == b);
    }
}

TEST (tracks_a_jump_flushes_the_pending_note_off_of_a_slow_track)
{
    // 1/4 rate: the note lasts 12000 samples. Cut the block short, then jump: the noteOff is flushed at offset 0.
    Rig rig;
    fillTrack (rig.pattern, kBD);
    rig.pattern.setTrackRate (kBD, 0);

    rig.run (0.0, 6000);          // noteOn at 0, noteOff pending at 12000
    CHECK (rig.noteOffs (kBDNote).empty());

    rig.run (40.0, 6000);         // locate far away: flush, then a fresh noteOn at the new block start (step boundary)
    CHECK (rig.noteOffs (kBDNote).size() == 1);
    CHECK (rig.noteOffs (kBDNote).front() == 6000);
    CHECK (rig.noteOns (kBDNote).size() == 2);
}

TEST (tracks_stop_flushes_pending_note_offs_of_every_rate)
{
    Rig rig;

    for (int v = 0; v < 7; ++v)
    {
        fillTrack (rig.pattern, v);
        rig.pattern.setTrackRate (v, v);
        rig.pattern.setChoke (v, 0); // this test is not about choke
    }

    rig.run (0.0, 1000);          // every track has just fired and has a pending noteOff
    rig.run (0.0, 100, false);    // stop

    int ons = 0, offs = 0;

    for (const auto& e : rig.log)
        (e.on ? ons : offs)++;

    CHECK (ons == 7);
    CHECK (offs == 7);
}

TEST (tracks_changing_the_rate_while_playing_neither_doubles_nor_hangs_notes)
{
    Rig rig;
    fillTrack (rig.pattern, kBD);

    double ppq = 0.0;
    constexpr int block = 480;

    for (int i = 0; i < 400; ++i)
    {
        if (i % 40 == 20)
            rig.pattern.setTrackRate (kBD, (i / 40) % rate::kCount);

        rig.run (ppq, block);
        ppq += static_cast<double> (block) / kBeat;
    }

    rig.run (ppq, 64, false); // stop

    const auto on = rig.noteOns (kBDNote);
    CHECK (on.size() == rig.noteOffs (kBDNote).size()); // nothing hangs

    for (std::size_t i = 1; i < on.size(); ++i)
        CHECK (on[i] > on[i - 1]); // never two noteOns at the same sample (no double firing at a rate change)
}

TEST (tracks_hidden_tracks_keep_sounding)
{
    Rig a, b;
    fillTrack (a.pattern, kBD);
    fillTrack (b.pattern, kBD);
    b.pattern.setHidden (kBD, true);
    a.play (0.0, 2.0);
    b.play (0.0, 2.0);

    CHECK (! a.noteOns (kBDNote).empty());
    CHECK (a.noteOns (kBDNote) == b.noteOns (kBDNote));
}

TEST (tracks_mute_and_solo_still_apply_with_per_track_rates)
{
    Rig rig;
    fillTrack (rig.pattern, kBD);
    fillTrack (rig.pattern, kSD);
    rig.pattern.setTrackRate (kBD, 3);
    rig.pattern.setMute (kBD, true);
    rig.play (0.0, 1.0);

    CHECK (rig.noteOns (kBDNote).empty());
    CHECK (rig.noteOns (kSDNote).size() == 4);
}

TEST (tracks_dense_pattern_with_fast_rates_stays_bounded_and_nothing_hangs)
{
    Rig rig;

    for (int v = 0; v < kDefaultRows; ++v)
    {
        fillTrack (rig.pattern, v);
        rig.pattern.setTrackRate (v, rate::kCount - 1 - (v % 3)); // 1/32T, 1/16T, 1/8T
        rig.pattern.setDirection (v, v % direction::kCount);
        rig.pattern.setRotation (v, v * 3);

        for (int s = 0; s < kMaxSteps; ++s)
            rig.pattern.setRepeat (v, s, 4);
    }

    rig.pattern.setNumSteps (64);

    rig.run (0.0, 480000, true, 300.0);
    CHECK (rig.list.count <= EventList::kCapacity);
    CHECK (rig.list.count > 256); // the old cap would have cut this

    rig.run (0.0, 64, false);

    int ons = 0, offs = 0;

    for (const auto& e : rig.log)
        (e.on ? ons : offs)++;

    CHECK (ons > 0);
    CHECK (ons == offs);
}

TEST (pattern_track_settings_defaults_ranges_and_rotate)
{
    Pattern p;

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (p.getTrackRate (v) == rate::kFollowPattern);
        CHECK (p.getDirection (v) == direction::kForward);
        CHECK (p.getRotation (v) == 0);
        CHECK (! p.getHidden (v));
    }

    CHECK (p.getPatternRate() == rate::kDefault);

    CHECK (p.setTrackRate (2, 6) && p.getTrackRate (2) == 6);
    CHECK (p.setTrackRate (2, rate::kFollowPattern) && p.getTrackRate (2) == rate::kFollowPattern);
    CHECK (! p.setTrackRate (2, 7) && ! p.setTrackRate (2, -2) && ! p.setTrackRate (-1, 0) && ! p.setTrackRate (kMaxRows, 0));
    CHECK (! p.setPatternRate (-1) && ! p.setPatternRate (7) && p.getPatternRate() == rate::kDefault);
    CHECK (p.setPatternRate (0) && p.getPatternRate() == 0);
    CHECK (p.getEffectiveRate (5) == 0);

    CHECK (p.setDirection (1, 3) && p.getDirection (1) == 3);
    CHECK (! p.setDirection (1, 4) && ! p.setDirection (1, -1) && p.getDirection (1) == 3);

    CHECK (p.setRotation (1, 63) && p.getRotation (1) == 63);
    CHECK (! p.setRotation (1, 64) && ! p.setRotation (1, -1) && p.getRotation (1) == 63);
    p.rotate (1, 1);
    CHECK (p.getRotation (1) == 0);
    p.rotate (1, -1);
    CHECK (p.getRotation (1) == 63);
    p.rotate (1, -64 - 3);
    CHECK (p.getRotation (1) == 60);

    p.setHidden (4, true);
    CHECK (p.getHidden (4) && ! p.getHidden (3));

    // Out-of-range reads are harmless defaults.
    CHECK (p.getTrackRate (99) == rate::kFollowPattern && p.getDirection (99) == 0 && p.getRotation (99) == 0 && ! p.getHidden (99));
}
