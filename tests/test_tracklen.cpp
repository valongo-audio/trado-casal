#include "check.h"

#include "Clip.h"
#include "Generate.h"
#include "Scheduler.h"
#include "Undo.h"

#include <algorithm>
#include <vector>

// Track length / polymeter.

using namespace trado;

TEST (tracklen_defaults_follow_the_pattern)
{
    Pattern p;

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (p.getTrackLength (v) == tracklen::kFollowPattern);
        CHECK (p.getEffectiveLength (v) == 16);
    }

    p.setNumSteps (32);
    CHECK (p.getEffectiveLength (3) == 32);
    p.setNumSteps (64);
    CHECK (p.getEffectiveLength (3) == 64);
}

TEST (tracklen_accepts_0_and_1_to_64_and_rejects_the_rest)
{
    Pattern p;

    for (int n : { 1, 2, 3, 5, 7, 15, 16, 17, 40, 63, 64 })
        CHECK (p.setTrackLength (2, n) && p.getTrackLength (2) == n && p.getEffectiveLength (2) == n);

    CHECK (p.setTrackLength (2, 0) && p.getTrackLength (2) == 0 && p.getEffectiveLength (2) == 16);
    p.setTrackLength (2, 9);
    CHECK (! p.setTrackLength (2, -1) && ! p.setTrackLength (2, 65) && ! p.setTrackLength (-1, 8) && ! p.setTrackLength (kMaxRows, 8));
    CHECK (p.getTrackLength (2) == 9);

    // Out-of-range reads are harmless defaults; other tracks are untouched.
    CHECK (p.getTrackLength (99) == tracklen::kFollowPattern && p.getTrackLength (3) == tracklen::kFollowPattern);
}

TEST (tracklen_a_track_length_does_not_follow_the_pattern_length)
{
    Pattern p;
    p.setTrackLength (1, 5);
    p.setNumSteps (64);
    CHECK (p.getEffectiveLength (1) == 5 && p.getEffectiveLength (0) == 64);
}

TEST (tracklen_grid_steps_cover_the_longest_in_whole_pages)
{
    Pattern p;
    CHECK (p.getGridSteps() == 16);

    p.setTrackLength (0, 5);
    CHECK (p.getGridSteps() == 16); // shorter tracks add nothing

    p.setTrackLength (1, 17);
    CHECK (p.getGridSteps() == 32);
    p.setTrackLength (1, 40);
    CHECK (p.getGridSteps() == 48);
    p.setTrackLength (4, 64);
    CHECK (p.getGridSteps() == 64);

    p.setTrackLength (4, 0);
    p.setTrackLength (1, 0);
    p.setNumSteps (32);
    CHECK (p.getGridSteps() == 32); // the pattern length is never lost
}

TEST (tracklen_rotate_wraps_at_the_track_length_when_it_has_one)
{
    Pattern p;
    p.setTrackLength (3, 5);

    for (int i = 0; i < 5; ++i)
        p.rotate (3, 1);

    CHECK (p.getRotation (3) == 0); // five presses go round a 5-step track
    p.rotate (3, -1);
    CHECK (p.getRotation (3) == 4);
    p.rotate (3, -7);
    CHECK (p.getRotation (3) == 2);

    // A stored rotation beyond the length is folded in.
    p.setRotation (3, 12);
    p.rotate (3, 1);
    CHECK (p.getRotation (3) == 3);

    // Following the pattern keeps the historical modulo 64.
    p.setTrackLength (3, 0);
    p.setRotation (3, 63);
    p.rotate (3, 1);
    CHECK (p.getRotation (3) == 0);
    p.rotate (3, -1);
    CHECK (p.getRotation (3) == 63);
}

TEST (tracklen_undo_covers_the_track_length)
{
    using namespace undo;
    Pattern p;
    Snapshot snap;
    capture (p, snap);

    p.setTrackLength (6, 7);
    const auto edit = diff (snap, p);
    CHECK (edit.size() == 1 && edit[0].kind == Kind::trackLength && edit[0].voice == 6);

    apply (p, edit, true);
    CHECK (p.getTrackLength (6) == 0);
    apply (p, edit, false);
    CHECK (p.getTrackLength (6) == 7);

    capture (p, snap);
    p.setTrackLength (6, 0); // back to "follow": also a change
    CHECK (diff (snap, p).size() == 1);
    capture (p, snap);
    CHECK (diff (snap, p).empty());
}

// --- Scheduler: 120 bpm @ 48 kHz, a 1/16 step = 6000 samples ----------------------------------------------------------------

namespace
{
constexpr double kSr = 48000.0;
constexpr long long kStep = 6000;

struct Hit
{
    long long sample;
    int voice;
    bool on;
    int velocity;

    bool operator== (const Hit& o) const { return sample == o.sample && voice == o.voice && on == o.on && velocity == o.velocity; }
};

/** Plays `totalSamples` from ppq 0 in blocks of `block` samples and logs every event with its absolute sample. */
std::vector<Hit> play (Pattern& pattern, long long totalSamples, int block)
{
    Scheduler sched;
    sched.prepare (kSr);
    EventList list;
    std::vector<Hit> log;

    for (long long pos = 0; pos < totalSamples; pos += block)
    {
        sched.process (pattern, { true, static_cast<double> (pos) / 24000.0, 120.0 }, block, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            if (pos + e.offset < totalSamples) // the last block may overshoot the requested length
                log.push_back ({ pos + e.offset, e.voice, e.isNoteOn, e.velocity });
        }
    }

    return log;
}

std::vector<long long> onsOf (const std::vector<Hit>& log, int voice)
{
    std::vector<long long> out;

    for (const auto& h : log)
        if (h.on && h.voice == voice)
            out.push_back (h.sample);

    return out;
}

/** Steps at which the track's noteOns fall (sample / 6000), checking they are exact multiples. */
std::vector<int> onSteps (const std::vector<Hit>& log, int voice)
{
    std::vector<int> out;

    for (const auto s : onsOf (log, voice))
    {
        CHECK (s % kStep == 0);
        out.push_back (static_cast<int> (s / kStep));
    }

    return out;
}

std::vector<int> multiples (int length, int upTo, int offset = 0)
{
    std::vector<int> out;

    for (int k = offset; k < upTo; k += length)
        out.push_back (k);

    return out;
}
} // namespace

TEST (tracklen_sched_tracks_of_3_5_7_and_16_loop_independently_with_exact_offsets)
{
    Pattern p;

    for (int v = 0; v < 4; ++v)
        p.set (v, 0, true);

    p.setTrackLength (0, 3);
    p.setTrackLength (1, 5);
    p.setTrackLength (2, 7);
    // track 3 follows the pattern: 16

    constexpr int steps = 3 * 5 * 7 * 2; // 210 steps cover the least common multiple of 3, 5 and 7
    const auto big = play (p, steps * kStep, 4096);

    CHECK (onSteps (big, 0) == multiples (3, steps));
    CHECK (onSteps (big, 1) == multiples (5, steps));
    CHECK (onSteps (big, 2) == multiples (7, steps));
    CHECK (onSteps (big, 3) == multiples (16, steps));

    // The result does not depend on how the host chops the timeline.
    CHECK (play (p, steps * kStep, 480) == big);
    CHECK (play (p, steps * kStep, 997) == big);
    CHECK (play (p, steps * kStep, 64) == big);
}

TEST (tracklen_sched_steps_beyond_the_track_length_never_sound_and_the_cycle_reads_each_column)
{
    Pattern p;
    p.setTrackLength (0, 3);
    p.set (0, 0, true);
    p.set (0, 2, true);
    p.set (0, 3, true); // beyond the length: dimmed in the UI, silent here
    p.set (0, 9, true);

    const auto log = play (p, 12 * kStep, 1024);
    CHECK (onSteps (log, 0) == (std::vector<int> { 0, 2, 3, 5, 6, 8, 9, 11 }));

    // A track of length 1 plays its single column on every step.
    Pattern q;
    q.setTrackLength (1, 1);
    q.set (1, 0, true);
    q.set (1, 1, true); // beyond
    CHECK (onSteps (play (q, 6 * kStep, 777), 1) == multiples (1, 6));
}

TEST (tracklen_sched_default_reproduces_the_pattern_length_exactly)
{
    for (const int patternLength : { 16, 32, 64 })
    {
        Pattern a, b;
        a.setNumSteps (patternLength);
        b.setNumSteps (patternLength);

        for (int v = 0; v < kDefaultRows; ++v)
        {
            a.setDirection (v, v % 4);
            b.setDirection (v, v % 4);
            a.setRotation (v, (v * 5) % 64);
            b.setRotation (v, (v * 5) % 64);
            b.setTrackLength (v, patternLength); // explicit value equal to the pattern's

            for (int s = 0; s < kMaxSteps; ++s)
                if ((s * 7 + v * 3) % 5 < 2)
                {
                    for (auto* pt : { &a, &b })
                    {
                        pt->set (v, s, true);
                        pt->setChance (v, s, 60 + (s % 3) * 20);
                        pt->setCondition (v, s, (s + v) % condition::kCount);
                        pt->setRepeat (v, s, 1 + (s % 4));
                    }
                }
        }

        const auto total = static_cast<long long> (patternLength) * 4 * kStep;
        const auto logA = play (a, total, 1000);
        CHECK (! logA.empty());
        CHECK (logA == play (b, total, 1000));
    }
}

TEST (tracklen_sched_a_longer_track_plays_the_columns_beyond_the_pattern_length)
{
    Pattern p; // pattern length 16
    p.setTrackLength (0, 40);
    p.set (0, 39, true);
    p.set (0, 20, true);

    CHECK (onSteps (play (p, 90 * kStep, 2000), 0) == (std::vector<int> { 20, 39, 60, 79 }));
}

TEST (tracklen_sched_direction_and_rotation_use_the_track_length)
{
    // Backward over 5 steps with only column 4 set: k = 0 reads column 4.
    {
        Pattern p;
        p.setTrackLength (0, 5);
        p.setDirection (0, direction::kBackward);
        p.set (0, 4, true);
        CHECK (onSteps (play (p, 20 * kStep, 700), 0) == multiples (5, 20));
    }

    // Ping-pong over 4 steps is 0 1 2 3 2 1 | 0 ...: column 3 only at k = 3 of every 6.
    {
        Pattern p;
        p.setTrackLength (0, 4);
        p.setDirection (0, direction::kPingPong);
        p.set (0, 3, true);
        CHECK (onSteps (play (p, 24 * kStep, 700), 0) == (std::vector<int> { 3, 9, 15, 21 }));
    }

    // Rotation 2 of a 5-step track: data column 0 moves to position 2.
    {
        Pattern p;
        p.setTrackLength (0, 5);
        p.setRotation (0, 2);
        p.set (0, 0, true);
        CHECK (onSteps (play (p, 20 * kStep, 700), 0) == multiples (5, 20, 2));
    }

    // Rotation larger than the length folds in (7 mod 5 = 2), and wraps to the right place when going backward too:
    // rotated position 2 is read at k = 5-1-2 = 2.
    {
        Pattern p;
        p.setTrackLength (0, 5);
        p.setRotation (0, 7);
        p.setDirection (0, direction::kBackward);
        p.set (0, 0, true);
        CHECK (onSteps (play (p, 20 * kStep, 700), 0) == multiples (5, 20, 2));
    }

    // Random direction: every step reads trackColumn(...) with the track length, and it repeats every lap.
    {
        Pattern p;
        p.setTrackLength (0, 5);
        p.setDirection (0, direction::kRandom);
        p.set (0, 2, true);
        std::vector<int> expected;

        for (int k = 0; k < 30; ++k)
            if (Scheduler::trackColumn (0, k, 5, direction::kRandom, 0) == 2)
                expected.push_back (k);

        CHECK (onSteps (play (p, 30 * kStep, 700), 0) == expected);

        for (int k = 5; k < 30; ++k)
            CHECK (Scheduler::trackColumn (0, k, 5, direction::kRandom, 0) == Scheduler::trackColumn (0, k % 5, 5, direction::kRandom, 0));
    }
}

TEST (tracklen_sched_track_column_is_safe_for_one_and_two_step_tracks)
{
    for (int dir = 0; dir < direction::kCount; ++dir)
    {
        for (std::int64_t k = 0; k < 10; ++k)
        {
            CHECK (Scheduler::trackColumn (0, k, 1, dir, 0) == 0);
            CHECK (Scheduler::trackColumn (0, k, 1, dir, 37) == 0);
            const int c = Scheduler::trackColumn (0, k, 2, dir, 0);
            CHECK (c == 0 || c == 1);
        }
    }

    CHECK (Scheduler::trackColumn (0, 0, 2, direction::kPingPong, 0) == 0 && Scheduler::trackColumn (0, 1, 2, direction::kPingPong, 0) == 1
           && Scheduler::trackColumn (0, 2, 2, direction::kPingPong, 0) == 0);

    // The same call as the pattern default gives the historical value.
    CHECK (Scheduler::trackColumn (3, 21, 16, direction::kForward, 0) == 5);
}

TEST (tracklen_sched_conditions_count_laps_of_the_track_length)
{
    Pattern p; // the pattern is 16 steps; the track loops over 3
    p.setTrackLength (0, 3);
    p.set (0, 0, true);
    p.setCondition (0, 0, condition::k1of2); // laps 0, 2, 4...
    p.set (1, 1, true);
    p.setTrackLength (1, 3);
    p.setCondition (1, 1, condition::kFirst);
    p.set (2, 2, true);
    p.setTrackLength (2, 3);
    p.setCondition (2, 2, condition::k3of3); // laps 2, 5, 8...

    const auto log = play (p, 40 * kStep, 1500);
    CHECK (onSteps (log, 0) == (std::vector<int> { 0, 6, 12, 18, 24, 30, 36 }));
    CHECK (onSteps (log, 1) == (std::vector<int> { 1 }));
    CHECK (onSteps (log, 2) == (std::vector<int> { 8, 17, 26, 35 }));

    // With the default length the lap is the pattern's: 1:2 on a 16-step pattern plays every 32 steps.
    Pattern q;
    q.set (0, 0, true);
    q.setCondition (0, 0, condition::k1of2);
    CHECK (onSteps (play (q, 80 * kStep, 1500), 0) == (std::vector<int> { 0, 32, 64 }));
}

TEST (tracklen_sched_chance_decides_again_on_every_lap_of_the_track)
{
    Pattern p;
    p.setTrackLength (0, 3);
    p.set (0, 0, true);
    p.setChance (0, 0, 50);

    std::vector<int> expected;

    for (int k = 0; k < 150; k += 3)
        if (Scheduler::chancePasses (0, 0, 0, 50, k))
            expected.push_back (k);

    CHECK (expected.size() > 10 && expected.size() < 40); // neither always nor never over 50 laps
    CHECK (onSteps (play (p, 150 * kStep, 1111), 0) == expected);
}

TEST (tracklen_sched_changing_a_length_while_playing_leaves_no_note_hanging)
{
    Pattern p;

    for (int v = 0; v < 4; ++v)
        for (int s = 0; s < 8; ++s)
            p.set (v, s, true);

    p.setNoteLength (100); // long notes: more chance of one still sounding at the change

    Scheduler sched;
    sched.prepare (kSr);
    EventList list;
    int ons = 0, offs = 0;
    constexpr int block = 480;
    const int lengths[] { 3, 8, 1, 5, 64, 2, 7, 0, 4, 13, 0, 6 };

    for (int b = 0; b < 480; ++b)
    {
        if (b % 8 == 3)
            for (int v = 0; v < 4; ++v)
                p.setTrackLength (v, lengths[(b / 8 + v) % 12]);

        sched.process (p, { true, static_cast<double> (b) * block / 24000.0, 120.0 }, block, list);

        for (int i = 0; i < list.count; ++i)
            (list.events[static_cast<std::size_t> (i)].isNoteOn ? ons : offs)++;
    }

    // Stop: whatever is still pending is flushed.
    sched.process (p, { false, 0.0, 120.0 }, block, list);

    for (int i = 0; i < list.count; ++i)
        (list.events[static_cast<std::size_t> (i)].isNoteOn ? ons : offs)++;

    CHECK (ons > 100);
    CHECK (ons == offs);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (! sched.isPending (v));
}

TEST (tracklen_sched_tracks_of_different_length_and_rate_combine)
{
    Pattern p;
    p.set (0, 0, true);
    p.setTrackLength (0, 3);
    p.setTrackRate (0, 3); // 1/32: 3000-sample steps
    p.set (1, 0, true);
    p.setTrackLength (1, 2);

    const auto log = play (p, 24 * kStep, 1000);
    const auto fast = onsOf (log, 0);
    CHECK (fast.size() == 16);

    for (std::size_t i = 0; i < fast.size(); ++i)
        CHECK (fast[i] == static_cast<long long> (i) * 9000);

    CHECK (onSteps (log, 1) == multiples (2, 24));
}

// --- Generators and clipboard use the track length ----------------------------------------------------------------------------

TEST (tracklen_euclid_randomise_and_variation_work_over_the_track_length)
{
    using gen::Touch;
    Touch touch;
    touch.on = true;

    // Euclid: E(3,8) repeats over a track of 8 and of 12 steps; the steps beyond the track are not written.
    {
        Pattern p;
        p.setTrackLength (0, 12);
        p.set (0, 13, true); // beyond: stays as it is
        CHECK (gen::euclid::apply (p, 0, 3, 8, 0));
        std::string text;

        for (int s = 0; s < 14; ++s)
            text += p.get (0, s) ? 'x' : '.';

        CHECK (text == "x..x..x.x..x.x"); // E(3,8) x..x..x. then it starts again on the 9th step, up to the 12th, then untouched 12 (.) and 13 (x)
    }

    // Default length: the rhythm covers the pattern as before.
    {
        Pattern p;
        CHECK (gen::euclid::apply (p, 1, 4, 16, 0));
        int on = 0;

        for (int s = 0; s < kMaxSteps; ++s)
            on += p.get (1, s) ? 1 : 0;

        CHECK (on == 4 && p.get (1, 0) && p.get (1, 4) && p.get (1, 8) && p.get (1, 12));
    }

    // Randomise: exactly round (density x length) steps, all inside the track's length.
    {
        Pattern p;
        p.setTrackLength (2, 10);
        p.set (2, 11, true);
        p.set (2, 40, true);
        CHECK (gen::randomise (p, 2, touch, 50, 1234u));
        int inside = 0;

        for (int s = 0; s < 10; ++s)
            inside += p.get (2, s) ? 1 : 0;

        CHECK (inside == 5);
        CHECK (p.get (2, 11) && p.get (2, 40)); // outside the length: untouched
    }

    // Variation: 100 % mutates every step of the track and none beyond it.
    {
        Pattern p;
        p.setTrackLength (3, 6);
        p.set (3, 7, true);
        CHECK (gen::vary (p, 3, touch, 100, 99u));

        for (int s = 0; s < 6; ++s)
            CHECK (p.get (3, s)); // all were off, all toggled on

        CHECK (p.get (3, 7) && ! p.get (3, 6) && ! p.get (3, 8));
    }

    // A locked track is still skipped.
    {
        Pattern p;
        p.setTrackLength (4, 6);
        p.setLocked (4, true);
        CHECK (! gen::randomise (p, 4, touch, 50, 5u) && ! gen::vary (p, 4, touch, 50, 5u) && ! gen::euclid::apply (p, 4, 2, 6, 0));
    }
}

TEST (tracklen_clipboard_reaches_the_whole_grid_not_only_the_pattern_length)
{
    Pattern p; // pattern 16 steps
    p.setTrackLength (0, 40);
    p.set (0, 35, true);

    // The grid is 48 steps wide because of the 40-step track: copy and paste may use all of it.
    const auto clip = clip::capture (p, 0, { 32, 47 });
    CHECK (clip.size() == 16 && clip[3].on);

    const auto written = clip::paste (p, 1, 32, clip);
    CHECK (written.first == 32 && written.last == 47 && p.get (1, 35));
    CHECK (clip::paste (p, 1, 40, clip).last == 47); // what does not fit in the grid is dropped

    // Without long tracks nothing changes: the grid is the pattern length.
    Pattern q;
    CHECK (clip::capture (q, 0, { 8, 40 }).size() == 8);
    CHECK (clip::paste (q, 0, 12, clip::Clip (10)).last == 15);
}
