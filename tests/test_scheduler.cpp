#include "check.h"

#include "Scheduler.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0; // voice indices in kVoices
constexpr int kSD = 1;
constexpr int kBDNote = 36;

struct Abs
{
    long long sample;
    int note;
    bool on;
    int velocity;
};

/** Plays blocks through a Scheduler and records events at absolute sample positions. */
struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::vector<Abs> log;
    long long pos = 0;

    Rig() { sched.prepare (kSr); }

    void run (double ppq, double bpm, int n, bool playing = true)
    {
        sched.process (pattern, { playing, ppq, bpm }, n, list);

        int last = -1;
        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            CHECK (e.offset >= last); // sorted
            CHECK (e.offset >= 0 && e.offset < n);
            last = e.offset;
            log.push_back ({ pos + e.offset, e.note, e.isNoteOn, e.velocity });
        }
        pos += n;
    }

    int count (bool on, int note = -1) const
    {
        int c = 0;
        for (const auto& e : log)
            c += (e.on == on && (note < 0 || e.note == note)) ? 1 : 0;
        return c;
    }
};
} // namespace

// 120 bpm @ 48 kHz: 1 step = 6000 samples, note length = 3000.
TEST (scheduler_block_crossing_several_steps)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true);
    r.pattern.set (kBD, 2, true);

    r.run (0.0, 120.0, 16384);

    CHECK (r.log.size() == 6);
    CHECK (r.log[0].sample == 0 && r.log[0].on);
    CHECK (r.log[1].sample == 3000 && ! r.log[1].on);
    CHECK (r.log[2].sample == 6000 && r.log[2].on);
    CHECK (r.log[3].sample == 9000 && ! r.log[3].on);
    CHECK (r.log[4].sample == 12000 && r.log[4].on);
    CHECK (r.log[5].sample == 15000 && ! r.log[5].on);
    CHECK (r.log[0].note == kBDNote);
}

TEST (scheduler_exact_offset_mid_step)
{
    Rig r;
    r.pattern.set (kBD, 1, true);

    // Block starts at ppq 0.1; step 1 is at ppq 0.25 = 0.15 ppq later = 3600 samples @ 120 bpm.
    r.run (0.1, 120.0, 4096);
    CHECK (r.log.size() == 1);
    CHECK (r.log[0].sample == 3600 && r.log[0].on);
}

TEST (scheduler_other_tempo)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true);

    // 90 bpm: step = 8000 samples, note = 4000.
    r.run (0.0, 90.0, 10000);
    CHECK (r.log.size() == 3); // the second noteOff (12000) is past the block
    CHECK (r.log[0].sample == 0 && r.log[0].on);
    CHECK (r.log[1].sample == 4000 && ! r.log[1].on);
    CHECK (r.log[2].sample == 8000 && r.log[2].on);
}

TEST (scheduler_note_off_in_next_block)
{
    Rig r;
    r.pattern.set (kBD, 0, true);

    // 512-sample blocks: noteOn at 0, noteOff at absolute sample 3000 = block 5, offset 440.
    double ppq = 0.0;
    for (int b = 0; b < 8; ++b)
    {
        r.run (ppq, 120.0, 512);
        ppq += 512 * 120.0 / 60.0 / kSr;
    }

    CHECK (r.log.size() == 2);
    CHECK (r.log[0].sample == 0 && r.log[0].on);
    CHECK (r.log[1].sample == 3000 && ! r.log[1].on);
}

TEST (scheduler_no_drift_or_double_fire)
{
    // Every step on; odd block size and tempo; host ppq recomputed from the sample count.
    for (double bpm : { 120.0, 133.3, 97.0, 200.0 })
    {
        Rig r;
        for (int s = 0; s < 64; ++s)
            r.pattern.set (kBD, s, true);
        r.pattern.setNumSteps (64);

        const int block = 441;
        const int blocks = 1000;
        for (int b = 0; b < blocks; ++b)
            r.run (static_cast<double> (b) * block * bpm / 60.0 / kSr, bpm, block);

        const double totalPpq = blocks * block * bpm / 60.0 / kSr;
        const int expectedOns = static_cast<int>(std::ceil (totalPpq / 0.25 - 1e-9));
        CHECK (r.count (true) == expectedOns);
        CHECK (r.count (false) >= expectedOns - 1); // last off may still be pending
    }
}

TEST (scheduler_num_steps_change)
{
    Rig r;
    r.pattern.set (kBD, 16, true); // only column 16

    // Step 16 is at ppq 4.0. With 16 steps it plays column 0 (empty); with 32 it plays column 16.
    r.run (3.9, 120.0, 4096);
    CHECK (r.count (true) == 0);

    r.pattern.setNumSteps (32);
    r.run (3.9, 120.0, 4096);
    CHECK (r.count (true) == 1);

    // And wrapping: with 32 steps, step 48 (ppq 12.0) plays column 16 again.
    r.run (11.9, 120.0, 4096);
    CHECK (r.count (true) == 2);
}

TEST (scheduler_negative_ppq_preroll)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 15, true); // would be step -1 if negative steps played

    // Block from ppq -0.5: step 0 is 0.5 ppq = 12000 samples in.
    r.run (-0.5, 120.0, 16384);
    CHECK (r.count (true) == 1);
    CHECK (r.log[0].sample == 12000 && r.log[0].on);

    // Fully inside pre-roll: nothing.
    Rig q;
    q.pattern.set (kBD, 15, true);
    q.run (-2.0, 120.0, 4096);
    CHECK (q.log.empty());
}

TEST (scheduler_stop_flushes_note_offs)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 0, true);

    r.run (0.0, 120.0, 512); // both on, offs pending
    CHECK (r.count (true) == 2 && r.count (false) == 0);

    r.run (0.0, 120.0, 512, false); // stopped
    CHECK (r.count (false) == 2);
    CHECK (r.log[2].sample == 512 && r.log[3].sample == 512);

    r.run (0.0, 120.0, 512, false); // still stopped: silence
    CHECK (r.log.size() == 4);
}

TEST (scheduler_jump_back_flushes_and_restarts)
{
    Rig r;
    r.pattern.set (kBD, 0, true);

    r.run (0.0, 120.0, 512);                       // on at 0, off pending
    r.run (4.0, 120.0, 512);                       // jump forward: off flushed at offset 0, step 16 = col 0 on
    CHECK (r.count (false) == 1);
    CHECK (r.log[1].sample == 512 && ! r.log[1].on);
    CHECK (r.log[2].sample == 512 && r.log[2].on); // off before on at equal offset

    r.run (0.0, 120.0, 512);                       // loop back to the start: step 0 plays again
    CHECK (r.count (true) == 3);
    CHECK (r.count (false) == 2);
}

TEST (scheduler_retrigger_cuts_pending_off)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true);

    // 60 bpm: note = 6000 samples. After 100 samples jump to 600 bpm (step = 1200 samples, no jump:
    // the block starts exactly where the previous one ended).
    r.run (0.0, 60.0, 100);
    const double ppq = 100 * 60.0 / 60.0 / kSr;
    r.run (ppq, 600.0, 2000);

    // Step 1 (ppq 0.25) starts the BD again while the first noteOff (due ~5900 samples later) is
    // still pending: expect off, then on, at the same offset.
    CHECK (r.log.size() == 4); // on, cut off, on, off (600 samples at 600 bpm)
    CHECK (r.log[0].on);
    CHECK (! r.log[1].on && r.log[2].on && ! r.log[3].on);
    CHECK (r.log[1].sample == r.log[2].sample);
}

TEST (scheduler_invalid_input_is_silent)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.run (0.0, 0.0, 512);
    r.run (0.0, -120.0, 512);
    r.run (std::nan (""), 120.0, 512);
    r.run (0.0, 120.0, 0);
    CHECK (r.log.empty());
}

TEST (scheduler_event_list_is_bounded)
{
    Rig r;
    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < 64; ++s)
            r.pattern.set (v, s, true);
    r.pattern.setNumSteps (64);

    // Huge block at high tempo: far more events than capacity; must not overflow.
    r.run (0.0, 300.0, 480000);
    CHECK (r.list.count <= EventList::kCapacity);
    CHECK (r.count (false) <= r.count (true));
}

TEST (scheduler_uses_the_reassigned_note)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setNote (kBD, 60);

    r.run (0.0, 120.0, 4096);
    CHECK (r.log.size() == 2);
    CHECK (r.log[0].note == 60 && r.log[0].on);
    CHECK (r.log[1].note == 60 && ! r.log[1].on);
    CHECK (r.list.events[0].voice == kBD);
}

TEST (scheduler_note_off_releases_the_note_that_was_played)
{
    Rig r;
    r.pattern.set (kBD, 0, true);

    r.run (0.0, 120.0, 512);        // noteOn 36, off pending
    r.pattern.setNote (kBD, 70);    // reassigned while sounding
    r.run (512 * 120.0 / 60.0 / kSr, 120.0, 4096);

    CHECK (r.log.size() == 2);
    CHECK (r.log[1].note == 36 && ! r.log[1].on);
}

TEST (scheduler_mute)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 0, true);
    r.pattern.setMute (kBD, true);

    r.run (0.0, 120.0, 4096);
    CHECK (r.count (true) == 1);
    CHECK (r.count (true, 38) == 1);
}

TEST (scheduler_solo_overrides_mute_and_silences_the_rest)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 0, true);
    r.pattern.set (2, 0, true);
    r.pattern.setSolo (kSD, true);
    r.pattern.setMute (kSD, true); // solo wins

    r.run (0.0, 120.0, 4096);
    CHECK (r.count (true) == 1);
    CHECK (r.count (true, 38) == 1);
}

TEST (scheduler_mute_lets_a_sounding_note_end)
{
    Rig r;
    r.pattern.set (kBD, 0, true);

    r.run (0.0, 120.0, 512);
    r.pattern.setMute (kBD, true);
    r.run (512 * 120.0 / 60.0 / kSr, 120.0, 4096);

    CHECK (r.count (true) == 1 && r.count (false) == 1);
}

TEST (scheduler_note_on_uses_the_cell_velocity_and_note_off_carries_zero)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true);
    r.pattern.set (kBD, 2, true);
    r.pattern.setVelocity (kBD, 0, 127);
    r.pattern.setVelocity (kBD, 1, 1);
    // step 2 keeps the default

    r.run (0.0, 120.0, 24000);

    std::vector<int> ons;
    for (const auto& e : r.log)
    {
        if (e.on)
            ons.push_back (e.velocity);
        else
            CHECK (e.velocity == 0);
    }

    CHECK (ons.size() == 3);
    CHECK (ons[0] == 127 && ons[1] == 1 && ons[2] == 100);
}

TEST (scheduler_velocity_is_per_voice_and_ignored_for_off_steps)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 0, true);
    r.pattern.setVelocity (kBD, 0, 30);
    r.pattern.setVelocity (kSD, 0, 90);
    r.pattern.setVelocity (kBD, 1, 55); // step 1 is off: must not play

    r.run (0.0, 120.0, 12000);

    int bd = 0, sd = 0, ons = 0;
    for (const auto& e : r.log)
        if (e.on)
        {
            ++ons;
            (e.note == kBDNote ? bd : sd) = e.velocity;
        }

    CHECK (ons == 2 && bd == 30 && sd == 90);
}

// --- Chance ---------------------------------------------------------------------------------

namespace
{
/** Columns (0..15) of voice `kBD` that sounded in each of `loops` passes over a 16-step pattern. */
std::vector<std::vector<int>> playedColumnsPerLoop (Rig& r, int loops)
{
    r.run (0.0, 120.0, loops * 16 * 6000); // 1 step = 6000 samples

    std::vector<std::vector<int>> out (static_cast<std::size_t> (loops));
    for (const auto& e : r.log)
        if (e.on)
            out[static_cast<std::size_t> (e.sample / (16 * 6000))].push_back (static_cast<int> (e.sample / 6000 % 16));
    return out;
}
} // namespace

TEST (scheduler_chance_100_always_sounds_and_0_never_does)
{
    Rig always, never;

    for (int s = 0; s < 16; ++s)
    {
        always.pattern.set (kBD, s, true);
        never.pattern.set (kBD, s, true);
        never.pattern.setChance (kBD, s, 0);
    }

    always.run (0.0, 120.0, 16 * 6000 * 4);
    never.run (0.0, 120.0, 16 * 6000 * 4);

    CHECK (always.count (true) == 64);
    CHECK (never.log.empty());
}

TEST (scheduler_chance_is_repeatable_for_the_same_position_and_after_a_relaunch)
{
    auto fill = [] (Rig& r)
    {
        for (int s = 0; s < 16; ++s)
        {
            r.pattern.set (kBD, s, true);
            r.pattern.setChance (kBD, s, 50);
        }
    };

    Rig a, b;
    fill (a);
    fill (b);

    const auto first = playedColumnsPerLoop (a, 4);
    const auto second = playedColumnsPerLoop (b, 4); // a fresh scheduler: "relaunch"

    CHECK (! first[0].empty() && first[0].size() < 16); // 50 % really filters something
    // Each lap decides again (bug 1): the laps are not all the same...
    CHECK (first[1] != first[0] || first[2] != first[0] || first[3] != first[0]);
    // ...but the same position of the arrangement always gives the same answer.
    CHECK (second == first);

    // Also across block sizes: tiny blocks must make the same decisions.
    Rig c;
    fill (c);
    for (int i = 0; i < 16 * 4 * 6000 / 100; ++i)
        c.run (i * 100 * 2.0 / kSr, 120.0, 100);
    CHECK (c.log.size() == a.log.size());
    for (std::size_t i = 0; i < c.log.size() && i < a.log.size(); ++i)
        CHECK (c.log[i].sample == a.log[i].sample);

    // Starting playback in the middle (a locate to lap 2) reproduces what lap 2 played from the start.
    Rig d;
    fill (d);
    d.pos = 2 * 16 * 6000;
    d.run (8.0, 120.0, 16 * 6000); // 2 laps = 32 steps = 8 ppq
    std::vector<int> lap2;
    for (const auto& e : d.log)
        if (e.on)
            lap2.push_back (static_cast<int> (e.sample / 6000 % 16));
    CHECK (lap2 == first[2]);
}

TEST (scheduler_chance_fires_in_roughly_the_chance_share_of_laps)
{
    for (const int chance : { 60, 70 })
    {
        Rig r;
        r.pattern.set (kSD, 15, true);
        r.pattern.setChance (kSD, 15, chance);
        constexpr int kLaps = 200;
        r.run (0.0, 120.0, kLaps * 16 * 6000);

        const int n = r.count (true);
        CHECK (n > kLaps * (chance - 12) / 100 && n < kLaps * (chance + 12) / 100);
        CHECK (n != 0 && n != kLaps); // not "always" nor "never" (bug 1)
    }
}

TEST (scheduler_chance_extremes_are_independent_of_the_lap)
{
    for (std::int64_t k = 0; k < 500; ++k)
    {
        CHECK (Scheduler::chancePasses (0, 3, 0, 100, k));
        CHECK (! Scheduler::chancePasses (0, 3, 0, 0, k));
    }
}

TEST (scheduler_chance_differs_between_laps_voices_and_repeats)
{
    int lapDiffer = 0, voiceDiffer = 0, repeatDiffer = 0;
    for (std::int64_t k = 0; k < 200; ++k)
    {
        lapDiffer += Scheduler::chancePasses (kBD, 5, 0, 50, k) != Scheduler::chancePasses (kBD, 5, 0, 50, k + 16) ? 1 : 0;
        voiceDiffer += Scheduler::chancePasses (kBD, 5, 0, 50, k) != Scheduler::chancePasses (kSD, 5, 0, 50, k) ? 1 : 0;
        repeatDiffer += Scheduler::chancePasses (kBD, 5, 0, 50, k) != Scheduler::chancePasses (kBD, 5, 1, 50, k) ? 1 : 0;
    }
    CHECK (lapDiffer > 40 && voiceDiffer > 40 && repeatDiffer > 40);

    // Pure function: the same arguments always give the same answer.
    for (std::int64_t k = 0; k < 200; ++k)
        CHECK (Scheduler::chancePasses (2, 7, 1, 40, k) == Scheduler::chancePasses (2, 7, 1, 40, k));
}

TEST (scheduler_chance_with_a_track_rate_counts_the_laps_of_that_track)
{
    // Double-time track (1/32 = 8 steps per beat): its step counter k runs twice as fast, so lap 1 is not lap 0 either.
    Rig r;
    r.pattern.set (kBD, 4, true);
    r.pattern.setChance (kBD, 4, 50);
    r.pattern.setTrackRate (kBD, 3); // 1/32
    r.run (0.0, 120.0, 40 * 16 * 3000); // 3000 samples per 1/8 step
    std::vector<int> lapsHit;
    for (const auto& e : r.log)
        if (e.on)
            lapsHit.push_back (static_cast<int> (e.sample / (16 * 3000)));
    CHECK (lapsHit.size() > 8 && lapsHit.size() < 32);

    for (const auto lap : lapsHit)
        CHECK (Scheduler::chancePasses (kBD, 4, 0, 50, lap * 16 + 4));
}

TEST (scheduler_chance_proportion_is_reasonable_over_many_steps)
{
    int passes = 0, total = 0;

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s, ++total)
            passes += Scheduler::chancePasses (v, s, 0, 50) ? 1 : 0;

    CHECK (passes > total * 40 / 100 && passes < total * 60 / 100);

    int low = 0, high = 0;
    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
        {
            low += Scheduler::chancePasses (v, s, 0, 10) ? 1 : 0;
            high += Scheduler::chancePasses (v, s, 0, 90) ? 1 : 0;
            // Monotonic: whatever sounds at 10 % also sounds at 50 % and 90 %.
            CHECK (! Scheduler::chancePasses (v, s, 0, 10) || Scheduler::chancePasses (v, s, 0, 50));
            CHECK (! Scheduler::chancePasses (v, s, 0, 50) || Scheduler::chancePasses (v, s, 0, 90));
        }

    CHECK (low < total * 20 / 100 && high > total * 80 / 100);

    // Different repeats of the same step are independent decisions (needed by Note Repeat).
    int differ = 0;
    for (int s = 0; s < kMaxSteps; ++s)
        differ += Scheduler::chancePasses (0, s, 0, 50) != Scheduler::chancePasses (0, s, 1, 50) ? 1 : 0;
    CHECK (differ > 10);
}

TEST (scheduler_chance_is_decided_per_voice_and_off_steps_stay_silent)
{
    Rig r;

    for (int s = 0; s < 16; ++s)
    {
        r.pattern.set (kBD, s, true);
        r.pattern.set (kSD, s, true);
        r.pattern.setChance (kBD, s, 50);
        r.pattern.setChance (kSD, s, 50);
        r.pattern.setChance (2, s, 100); // voice 2 has chance but its steps are off
    }

    r.run (0.0, 120.0, 16 * 6000);

    int bd = 0, sd = 0, other = 0;
    for (const auto& e : r.log)
        if (e.on)
            (e.note == kBDNote ? bd : e.note == r.pattern.getNote (kSD) ? sd : other)++;

    CHECK (other == 0);
    CHECK (bd + sd > 0 && bd + sd < 32);

    // The two voices do not make the same decisions (otherwise chance would be a global gate).
    bool differ = false;
    for (int s = 0; s < 16; ++s)
        differ = differ || Scheduler::chancePasses (kBD, s, 0, 50) != Scheduler::chancePasses (kSD, s, 0, 50);
    CHECK (differ);
}

// --- Note Repeat -----------------------------------------------------------------------------
// 120 bpm @ 48 kHz: step = 6000 samples. A part of an n-way step is 6000/n samples, its note half of that.

namespace
{
/** Absolute sample positions of the noteOns / noteOffs of one note in a log. */
std::vector<long long> samplesOf (const Rig& r, bool on, int note = kBDNote)
{
    std::vector<long long> out;
    for (const auto& e : r.log)
        if (e.on == on && e.note == note)
            out.push_back (e.sample);
    return out;
}
} // namespace

TEST (scheduler_repeat_2_3_4_place_exact_note_ons_and_half_part_note_offs)
{
    for (int n = 2; n <= 4; ++n)
    {
        Rig r;
        r.pattern.set (kBD, 0, true);
        r.pattern.setRepeat (kBD, 0, n);
        r.run (0.0, 120.0, 6000); // exactly one step

        const int part = 6000 / n;
        const auto ons = samplesOf (r, true);
        const auto offs = samplesOf (r, false);

        CHECK (static_cast<int> (ons.size()) == n);
        CHECK (static_cast<int> (offs.size()) == n);

        for (int k = 0; k < n && k < static_cast<int> (ons.size()) && k < static_cast<int> (offs.size()); ++k)
        {
            CHECK (ons[static_cast<std::size_t> (k)] == k * part);
            CHECK (offs[static_cast<std::size_t> (k)] == k * part + part / 2);
        }
    }
}

TEST (scheduler_repeat_1_is_identical_to_the_plain_step)
{
    Rig a, b;
    for (int s : { 0, 1, 3 })
    {
        a.pattern.set (kBD, s, true);
        b.pattern.set (kBD, s, true);
        b.pattern.setRepeat (kBD, s, 1);
    }
    a.run (0.0, 120.0, 4 * 6000);
    b.run (0.0, 120.0, 4 * 6000);

    CHECK (a.log.size() == 6 && b.log.size() == a.log.size());
    for (std::size_t i = 0; i < a.log.size() && i < b.log.size(); ++i)
        CHECK (a.log[i].sample == b.log[i].sample && a.log[i].on == b.log[i].on && a.log[i].velocity == b.log[i].velocity);
}

TEST (scheduler_every_part_carries_the_cell_velocity)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 3);
    r.pattern.setVelocity (kBD, 0, 77);
    r.run (0.0, 120.0, 6000);

    int ons = 0;
    for (const auto& e : r.log)
    {
        CHECK (e.velocity == (e.on ? 77 : 0));
        ons += e.on ? 1 : 0;
    }
    CHECK (ons == 3);
}

TEST (scheduler_repeat_parts_are_independent_of_block_size)
{
    Rig big, small;
    for (auto* r : { &big, &small })
    {
        r->pattern.set (kBD, 0, true);
        r->pattern.setRepeat (kBD, 0, 3);
        r->pattern.set (kSD, 1, true);
        r->pattern.setRepeat (kSD, 1, 4);
    }

    big.run (0.0, 120.0, 2 * 6000);

    for (int i = 0; i < 2 * 6000 / 77; ++i)
        small.run (i * 77 * 2.0 / kSr, 120.0, 77);
    small.run ((2 * 6000 / 77) * 77 * 2.0 / kSr, 120.0, 2 * 6000 - (2 * 6000 / 77) * 77);

    CHECK (big.log.size() == 14); // 3 + 4 notes, on and off
    CHECK (small.log.size() == big.log.size());
    for (std::size_t i = 0; i < big.log.size() && i < small.log.size(); ++i)
        CHECK (big.log[i].sample == small.log[i].sample && big.log[i].on == small.log[i].on);
}

TEST (scheduler_part_note_off_and_part_can_cross_the_block_boundary)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 2); // parts at 0 and 3000; noteOffs at 1500 and 4500

    r.run (0.0, 120.0, 3500);  // second part starts inside, its noteOff (4500) is in the next block
    CHECK (r.log.size() == 3);
    r.run (3500 * 2.0 / kSr, 120.0, 3500);
    CHECK (r.log.size() == 4);
    CHECK (r.log[3].sample == 4500 && ! r.log[3].on);

    // A part that itself begins in the next block.
    Rig q;
    q.pattern.set (kBD, 0, true);
    q.pattern.setRepeat (kBD, 0, 4); // parts at 0, 1500, 3000, 4500
    q.run (0.0, 120.0, 2000);
    q.run (2000 * 2.0 / kSr, 120.0, 4000);
    q.run (6000 * 2.0 / kSr, 120.0, 1);
    CHECK (samplesOf (q, true) == (std::vector<long long> { 0, 1500, 3000, 4500 }));
    CHECK (samplesOf (q, false) == (std::vector<long long> { 750, 2250, 3750, 5250 }));
}

TEST (scheduler_repeat_chance_is_decided_per_part_and_is_repeatable)
{
    // Chance 0 / 100 on the whole step.
    Rig none, all;
    for (auto* r : { &none, &all })
    {
        r->pattern.set (kBD, 0, true);
        r->pattern.setRepeat (kBD, 0, 4);
    }
    none.pattern.setChance (kBD, 0, 0);
    none.run (0.0, 120.0, 6000);
    all.run (0.0, 120.0, 6000);
    CHECK (none.log.empty());
    CHECK (all.count (true) == 4);

    // With 50 % some parts sound and some do not, per the hash of (voice, column, part).
    auto play = [] (int loops)
    {
        auto r = std::make_unique<Rig>();
        for (int s = 0; s < 16; ++s)
        {
            r->pattern.set (kBD, s, true);
            r->pattern.setRepeat (kBD, s, 4);
            r->pattern.setChance (kBD, s, 50);
        }
        r->run (0.0, 120.0, loops * 16 * 6000);
        return r;
    };

    const auto a = play (1);
    const auto b = play (1); // fresh scheduler: "relaunch"
    const auto c = play (3); // three loops

    CHECK (a->count (true) > 0 && a->count (true) < 64);
    CHECK (a->log.size() == b->log.size());

    // Expected from the hash alone (the step counter k = lap * 16 + column enters the hash, so laps differ).
    auto expectedLaps = [] (int laps)
    {
        int expected = 0;
        for (int k = 0; k < 16 * laps; ++k)
            for (int part = 0; part < 4; ++part)
                expected += Scheduler::chancePasses (kBD, k % 16, part, 50, k) ? 1 : 0;
        return expected;
    };
    CHECK (a->count (true) == expectedLaps (1));
    CHECK (c->count (true) == expectedLaps (3));

    for (std::size_t i = 0; i < a->log.size() && i < b->log.size(); ++i)
        CHECK (a->log[i].sample == b->log[i].sample);

    // Parts of one step are not all-or-nothing.
    bool someStepSplit = false;
    for (int s = 0; s < 16; ++s)
    {
        int passed = 0;
        for (int k = 0; k < 4; ++k)
            passed += Scheduler::chancePasses (kBD, s, k, 50) ? 1 : 0;
        someStepSplit = someStepSplit || (passed > 0 && passed < 4);
    }
    CHECK (someStepSplit);
}

namespace
{
/** Plays `passes` passes of a one-bar host loop (ppq 0..4, one block per pass, then the host jumps back to 0) over a 16-step pattern.
    Returns the columns of `kBD` that sounded in each pass. */
std::vector<std::vector<int>> hostLoopPasses (Rig& r, int passes)
{
    std::vector<std::vector<int>> out;

    for (int p = 0; p < passes; ++p)
    {
        const auto before = r.log.size();
        const auto start = r.pos;
        r.run (0.0, 120.0, 16 * 6000);
        out.emplace_back();

        for (auto i = before; i < r.log.size(); ++i)
            if (r.log[i].on)
                out.back().push_back (static_cast<int> ((r.log[i].sample - start) / 6000));
    }
    return out;
}
} // namespace

TEST (scheduler_chance_decides_again_on_every_pass_of_a_host_loop)
{
    // Host loop of one bar: every pass jumps back to ppq 0. The passes count on like a linear timeline (pass p = steps 16p..16p+15),
    // instead of replaying the decisions of steps 0..15 (bug: a looped step at 50 % sounded on every pass or on none).
    Rig r;
    for (int s = 0; s < 16; ++s)
    {
        r.pattern.set (kBD, s, true);
        r.pattern.setChance (kBD, s, 50);
    }

    const auto passes = hostLoopPasses (r, 6);
    bool someDiffer = false;

    for (std::size_t p = 0; p < passes.size(); ++p)
    {
        std::vector<int> expected;
        for (int s = 0; s < 16; ++s)
            if (Scheduler::chancePasses (kBD, s, 0, 50, static_cast<std::int64_t> (p) * 16 + s))
                expected.push_back (s);

        CHECK (passes[p] == expected);
        someDiffer = someDiffer || passes[p] != passes[0];
    }
    CHECK (someDiffer);
}

TEST (scheduler_a_stop_restarts_the_count_of_host_loops)
{
    // A relaunch from the same place gives the same answers: stopping forgets the loops played.
    Rig r;
    for (int s = 0; s < 16; ++s)
    {
        r.pattern.set (kBD, s, true);
        r.pattern.setChance (kBD, s, 50);
    }

    const auto first = hostLoopPasses (r, 3);
    r.run (4.0, 120.0, 512, false); // stop
    const auto again = hostLoopPasses (r, 3);
    CHECK (first == again);
}

TEST (scheduler_conditions_count_the_passes_of_a_host_loop_as_laps)
{
    // A 1:2 step in a one-bar loop of a 16-step pattern sounds on every other pass, not on all of them.
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setCondition (kBD, 0, condition::k1of2);

    const auto passes = hostLoopPasses (r, 4);
    CHECK (passes[0] == std::vector<int> { 0 });
    CHECK (passes[1].empty());
    CHECK (passes[2] == std::vector<int> { 0 });
    CHECK (passes[3].empty());
}

TEST (scheduler_ratchet_note_ons_always_come_after_the_previous_part_ended)
{
    Rig r;
    for (int s = 0; s < 4; ++s)
    {
        r.pattern.set (kBD, s, true);
        r.pattern.setRepeat (kBD, s, 4);
    }
    r.run (0.0, 120.0, 4 * 6000);

    int sounding = 0;
    for (const auto& e : r.log)
    {
        sounding += e.on ? 1 : -1;
        CHECK (sounding >= 0 && sounding <= 1);
    }
    CHECK (sounding == 0);
    CHECK (r.count (true) == 16);
}

TEST (scheduler_fast_tempo_cuts_a_part_still_sounding_before_the_next_one)
{
    // At 60 bpm a note is half a part long; changing to a very fast tempo mid-way leaves a long pending
    // noteOff that the next part must cut (noteOff first, then noteOn at the same offset).
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true);
    r.pattern.setRepeat (kBD, 0, 2);

    r.run (0.0, 60.0, 100); // part 0 on at 0, noteOff due at 6000
    const double ppq = 100 * 60.0 / 60.0 / kSr;
    r.run (ppq, 600.0, 4000);

    int sounding = 0;
    for (const auto& e : r.log)
    {
        sounding += e.on ? 1 : -1;
        CHECK (sounding >= 0 && sounding <= 1);
    }
}

TEST (scheduler_stop_flushes_pending_ratchet_note_offs)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 4);
    r.pattern.set (kSD, 0, true);
    r.pattern.setRepeat (kSD, 0, 3);

    r.run (0.0, 120.0, 1600); // BD part 1 (at 1500) is sounding; SD part 0 (at 0, off 1000) ended
    CHECK (r.count (true) == 3); // BD parts 0 and 1, SD part 0 (its part 1 starts at 2000)
    const int onsBefore = r.count (true);
    const int offsBefore = r.count (false);
    CHECK (onsBefore - offsBefore == 1); // only the BD part at 1500 is open

    r.run (1600 * 2.0 / kSr, 120.0, 512, false); // stop
    CHECK (r.count (false) == r.count (true));
    CHECK (r.log.back().sample == 1600);

    r.run (0.0, 120.0, 512, false);
    CHECK (r.count (false) == r.count (true)); // nothing else
}

TEST (scheduler_jump_flushes_pending_ratchet_note_offs_and_restarts)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 4);

    r.run (0.0, 120.0, 1600);  // parts at 0 and 1500; the second is open
    r.run (8.0, 120.0, 512);   // locate to a step boundary (column 0 again): flush, then a new ratchet

    CHECK (r.count (true) == 3);
    CHECK (r.count (false) == 2);
    CHECK (r.log[3].sample == 1600 && ! r.log[3].on); // flushed at the start of the new block
    CHECK (r.log[4].sample == 1600 && r.log[4].on);   // noteOff precedes noteOn
}

TEST (scheduler_event_list_stays_bounded_with_all_voices_ratcheting_and_no_note_hangs)
{
    Rig r;
    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < 64; ++s)
        {
            r.pattern.set (v, s, true);
            r.pattern.setRepeat (v, s, 4);
        }
    r.pattern.setNumSteps (64);

    // Huge block at high tempo: way more events than the list can hold.
    r.run (0.0, 300.0, 480000);
    CHECK (r.list.count <= EventList::kCapacity);

    // Every noteOn that made it into the list has its noteOff (in this block or flushed on stop).
    r.run (0.0, 300.0, 64, false);
    CHECK (r.count (true) > 0);
    CHECK (r.count (true) == r.count (false));

    // A normal block with the same dense pattern: everything fits, nothing is dropped.
    Rig q;
    for (int v = 0; v < kDefaultRows; ++v)
    {
        q.pattern.setChoke (v, 0); // this test is not about choke
        q.pattern.set (v, 0, true);
        q.pattern.setRepeat (v, 0, 4);
    }
    q.run (0.0, 120.0, 6000);
    CHECK (q.count (true) == kDefaultRows * 4);
    CHECK (q.count (false) == kDefaultRows * 4);
}

TEST (scheduler_muted_voice_does_not_ratchet_and_off_step_stays_silent)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 4);
    r.pattern.setMute (kBD, true);
    r.pattern.setRepeat (kSD, 0, 4); // repeat set but the step is off
    r.run (0.0, 120.0, 6000);
    CHECK (r.log.empty());
}

TEST (scheduler_plays_the_right_column_on_every_page_of_32_and_64)
{
    for (int len : { 32, 64 })
    {
        Rig r;
        r.pattern.setNumSteps (len);

        // One distinct velocity per page: a hit on column 16*p + 3 for each page p.
        const int pages = len / 16;
        for (int p = 0; p < pages; ++p)
        {
            r.pattern.set (kBD, 16 * p + 3, true);
            r.pattern.setVelocity (kBD, 16 * p + 3, 10 + p);
        }

        // Two full loops, one 4096-sample block per step-ish chunk.
        const double loopPpq = len * 0.25;
        for (int b = 0; b < 2 * len; ++b)
            r.run (b * 0.25, 120.0, 6000); // 6000 samples at 120 bpm = 0.25 ppq

        CHECK (r.count (true) == 2 * pages);

        int i = 0;
        for (const auto& e : r.log)
        {
            if (! e.on)
                continue;
            const int expectedPage = (i % pages);
            CHECK (e.velocity == 10 + expectedPage);
            CHECK (e.sample == static_cast<long long> (std::lround (((i / pages) * loopPpq + (16 * expectedPage + 3) * 0.25) / 0.25 * 6000)));
            ++i;
        }
    }
}

TEST (scheduler_changing_the_length_while_playing_leaves_no_hanging_notes)
{
    Rig r;
    for (int s = 0; s < 64; ++s)
        r.pattern.set (kBD, s, true);

    const int lengths[] = { 16, 64, 32, 16, 64, 16, 32, 64 };
    double ppq = 0.0;

    for (int b = 0; b < 200; ++b)
    {
        r.pattern.setNumSteps (lengths[b % 8]);
        r.run (ppq, 120.0, 3000); // blocks shorter than half a step: noteOffs span blocks
        ppq += 3000 * 120.0 / 60.0 / kSr;
    }

    // Stop: every pending noteOff is flushed, so ons == offs.
    r.run (ppq, 120.0, 512, false);
    CHECK (r.count (true) > 0);
    CHECK (r.count (true) == r.count (false));
}

TEST (scheduler_shrinking_the_length_wraps_to_the_new_length)
{
    Rig r;
    r.pattern.setNumSteps (64);
    r.pattern.set (kBD, 40, true); // only on page 3

    r.run (10.0, 120.0, 12000); // step 40 at ppq 10.0 plays
    CHECK (r.count (true) == 1);

    r.pattern.setNumSteps (16); // column 40 is now hidden: step 40 -> column 8, empty
    r.run (20.0, 120.0, 12000);
    CHECK (r.count (true) == 1);
}

// --- Groove: swing, humanize, accent  ----------------------------------------------------------------------------------
// 120 bpm @ 48 kHz: 1/16 step = 6000 samples, ppq advances 2/48000 per sample.

namespace
{
/** Plays `total` samples in blocks of `block` (the last one shorter) from ppq 0 at 120 bpm. */
void playBlocks (Rig& r, long long total, int block)
{
    for (long long done = 0; done < total; done += block)
    {
        const int n = static_cast<int> (std::min<long long> (block, total - done));
        r.run (static_cast<double> (done) * 2.0 / kSr, 120.0, n);
    }
}

std::vector<long long> onsOf (const Rig& r) { return samplesOf (r, true); }
} // namespace

TEST (groove_swing_50_is_straight_and_swing_delays_only_the_odd_steps)
{
    for (const int swing : { 50, 58, 66, 75 })
    {
        Rig r;
        r.pattern.setSwing (swing);

        for (int s = 0; s < 4; ++s)
            r.pattern.set (kBD, s, true);

        r.run (0.0, 120.0, 4 * 6000 + 6000); // one more step so the last delayed note is inside
        const long long delay = std::lround ((swing - 50) / 50.0 * 6000.0);
        CHECK (onsOf (r) == (std::vector<long long> { 0, 6000 + delay, 12000, 18000 + delay }));

        // The note keeps its length: half a step after its (delayed) noteOn.
        CHECK (samplesOf (r, false) == (std::vector<long long> { 3000, 9000 + delay, 15000, 21000 + delay }));
    }

    // 66 %: the triplet feel, the second step of the pair at ~2/3 of the pair.
    Rig t;
    t.pattern.setSwing (66);
    t.pattern.set (kBD, 1, true);
    t.run (0.0, 120.0, 12000);
    CHECK (onsOf (t) == (std::vector<long long> { 6000 + 1920 }));
}

TEST (groove_swing_moves_note_repeat_parts_with_the_step)
{
    Rig r;
    r.pattern.setSwing (75); // delay = half a step = 3000
    r.pattern.set (kBD, 1, true);
    r.pattern.setRepeat (kBD, 1, 2);
    r.run (0.0, 120.0, 4 * 6000);
    CHECK (onsOf (r) == (std::vector<long long> { 9000, 12000 }));
}

TEST (groove_delayed_notes_cross_block_edges_without_loss_or_duplicates)
{
    auto setup = [] (Rig& r)
    {
        r.pattern.setSwing (75);
        r.pattern.setHumanizeTiming (20);
        r.pattern.setHumanizeVelocity (30);

        for (int s = 0; s < 16; ++s)
        {
            r.pattern.set (kBD, s, true);
            r.pattern.set (kSD, s, s % 2 == 1);
            r.pattern.setRepeat (kSD, s, 1 + s % 4);
            r.pattern.setChance (kSD, s, 70);
        }
    };

    // Events at the same sample may come out in a different order (the list is per block), so compare sorted.
    auto sorted = [] (std::vector<Abs> v)
    {
        std::sort (v.begin(), v.end(), [] (const Abs& a, const Abs& b)
                   { return std::tie (a.sample, a.note, a.on, a.velocity) < std::tie (b.sample, b.note, b.on, b.velocity); });
        return v;
    };

    Rig whole;
    setup (whole);
    playBlocks (whole, 16 * 6000 + 6000, 16 * 6000 + 6000);
    CHECK (whole.count (true) > 20);
    const auto expected = sorted (whole.log);

    // Any block size gives the same events at the same samples (no loss, no duplicates).
    for (const int block : { 1, 7, 100, 480, 777, 1024, 2999, 4096, 6000, 20000 })
    {
        Rig r;
        setup (r);
        playBlocks (r, 16 * 6000 + 6000, block);
        const auto got = sorted (r.log);
        CHECK (got.size() == expected.size());

        for (std::size_t i = 0; i < got.size() && i < expected.size(); ++i)
            // +/- 1 sample: a fractional emission time rounds to the nearest sample in a big block but falls into the block
            // that contains it in a tiny one.
            CHECK (std::llabs (got[i].sample - expected[i].sample) <= 1 && got[i].note == expected[i].note && got[i].on == expected[i].on
                   && got[i].velocity == expected[i].velocity);
    }
}

TEST (groove_stop_while_a_delayed_note_is_due_leaves_nothing_hanging)
{
    Rig r;
    r.pattern.setSwing (75);
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 1, true); // nominal 6000, emitted 9000

    r.run (0.0, 120.0, 7000);
    CHECK (onsOf (r) == (std::vector<long long> { 0 }));
    r.run (7000 * 2.0 / kSr, 120.0, 512, false); // stop before the delayed note is due
    CHECK (r.count (true) == 1 && r.count (false) == 1); // the first note's off was flushed; the delayed on never came

    // Playing on after the stop restarts cleanly from the new position (no phantom note from before).
    r.run (4.0, 120.0, 1000);
    CHECK (r.count (true) == 2 && r.count (false) >= 1);
}

TEST (groove_a_jump_does_not_play_delayed_notes_of_the_old_position)
{
    Rig r;
    r.pattern.setSwing (75);
    r.pattern.set (kBD, 1, true);

    // Block ends at 7000 samples (step 1 nominal 6000, would be emitted at 9000), then the transport jumps to 2.0 ppq (sample 48000).
    r.run (0.0, 120.0, 7000);
    r.pos = 48000;
    r.run (2.0, 120.0, 12000); // steps 8..9: step 9 is off in column 9; nothing at all
    CHECK (r.count (true) == 0);

    // Landing just after the nominal time of an odd step: that step is NOT played late (it is before the anchor).
    Rig q;
    q.pattern.setSwing (75);
    q.pattern.set (kBD, 1, true);
    q.run (0.3, 120.0, 12000); // starts after step 1's nominal time (0.25 ppq)
    CHECK (q.count (true) == 0);
}

TEST (groove_humanize_timing_only_delays_by_at_most_the_amount_and_is_repeatable)
{
    for (const int ms : { 1, 5, 20 })
    {
        auto setup = [&] (Rig& r)
        {
            r.pattern.setHumanizeTiming (ms);

            for (int s = 0; s < 16; ++s)
                r.pattern.set (kBD, s, true);
        };

        Rig a, b;
        setup (a);
        setup (b);
        playBlocks (a, 4 * 16 * 6000, 4 * 16 * 6000);
        playBlocks (b, 4 * 16 * 6000, 333);

        const auto ons = onsOf (a);
        CHECK (ons.size() >= 63);
        CHECK (ons == onsOf (b)); // same positions, same jitter, whatever the block size

        const long long maxDelay = std::lround (ms * 48.0);
        std::set<long long> distinct;

        for (std::size_t i = 0; i < ons.size(); ++i)
        {
            const long long late = ons[i] - static_cast<long long> (i) * 6000;
            CHECK (late >= 0 && late <= maxDelay + 1); // never early
            distinct.insert (late);
        }

        if (ms >= 5)
            CHECK (distinct.size() > 10); // it really jitters
    }

    // Zero is exactly straight.
    Rig z;
    z.pattern.set (kBD, 3, true);
    z.run (0.0, 120.0, 6000 * 5);
    CHECK (onsOf (z) == (std::vector<long long> { 18000 }));
}

TEST (groove_humanize_timing_follows_the_tempo_in_ppq_not_in_samples)
{
    // 20 ms is the same wall-clock time at any tempo, so at 240 bpm (a step = 3000 samples) it is still up to 960 samples.
    Rig r;
    r.pattern.setHumanizeTiming (20);

    for (int s = 0; s < 16; ++s)
        r.pattern.set (kBD, s, true);

    constexpr int kBlock = 3000 * 16;
    r.run (0.0, 240.0, kBlock);
    const auto ons = onsOf (r);
    CHECK (ons.size() == 16);

    for (std::size_t i = 0; i < ons.size(); ++i)
        CHECK (ons[i] >= static_cast<long long> (i) * 3000 && ons[i] <= static_cast<long long> (i) * 3000 + 961);
}

TEST (groove_humanize_velocity_stays_in_range_and_clamps)
{
    Rig r;
    r.pattern.setHumanizeVelocity (30);

    for (int s = 0; s < 16; ++s)
    {
        r.pattern.set (kBD, s, true); // 100 +/- 30
        r.pattern.set (kSD, s, true);
        r.pattern.setVelocity (kSD, s, 127); // clamps at 127
        r.pattern.set (2, s, true);
        r.pattern.setVelocity (2, s, 1); // clamps at 1
    }

    playBlocks (r, 4 * 16 * 6000, 4 * 16 * 6000);
    std::set<int> bd;
    bool sdBelow = false, rsAbove = false;

    for (const auto& e : r.log)
    {
        if (! e.on)
            continue;

        CHECK (e.velocity >= 1 && e.velocity <= 127);

        if (e.note == kBDNote)
        {
            CHECK (e.velocity >= 70 && e.velocity <= 130 && e.velocity <= 127);
            bd.insert (e.velocity);
        }
        else if (e.note == r.pattern.getNote (kSD))
            sdBelow = sdBelow || e.velocity < 127;
        else if (e.note == r.pattern.getNote (2))
            rsAbove = rsAbove || e.velocity > 1;
    }

    CHECK (bd.size() > 10 && sdBelow && rsAbove);

    // Zero amount: exactly the cell's velocity.
    Rig z;
    z.pattern.set (kBD, 0, true);
    z.pattern.setVelocity (kBD, 0, 88);
    z.run (0.0, 120.0, 100);
    CHECK (z.log.front().velocity == 88);
}

TEST (groove_accent_replaces_the_velocity_of_accented_steps_only)
{
    Rig r;

    for (int s = 0; s < 4; ++s)
    {
        r.pattern.set (kBD, s, true);
        r.pattern.setVelocity (kBD, s, 60 + s);
    }

    r.pattern.setAccent (kBD, 1, true);
    r.pattern.setAccent (kBD, 3, true);
    r.pattern.setAccent (kBD, 7, true); // accent on an OFF step: nothing sounds
    r.run (0.0, 120.0, 8 * 6000);

    std::vector<int> vel;
    for (const auto& e : r.log)
        if (e.on)
            vel.push_back (e.velocity);

    CHECK (vel == (std::vector<int> { 60, 127, 62, 127 })); // default accent velocity 127

    Rig q;
    q.pattern.setAccentVelocity (110);
    q.pattern.set (kBD, 0, true);
    q.pattern.setAccent (kBD, 0, true);
    q.pattern.set (kBD, 1, true);
    q.run (0.0, 120.0, 2 * 6000);
    CHECK (q.log.front().velocity == 110);
    CHECK (q.log[2].velocity == 100); // the unaccented step keeps its own
}

TEST (groove_accent_applies_to_every_part_of_a_repeat_and_stacks_with_humanize)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 3);
    r.pattern.setAccent (kBD, 0, true);
    r.pattern.setAccentVelocity (100);
    r.pattern.setHumanizeVelocity (10);
    r.run (0.0, 120.0, 6000);

    int n = 0;
    for (const auto& e : r.log)
        if (e.on)
        {
            CHECK (e.velocity >= 90 && e.velocity <= 110);
            ++n;
        }

    CHECK (n == 3);
}

TEST (groove_never_leaves_a_note_hanging_with_everything_on)
{
    Rig r;
    r.pattern.setNumSteps (32);
    r.pattern.setSwing (75);
    r.pattern.setHumanizeTiming (20);
    r.pattern.setHumanizeVelocity (30);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        r.pattern.setTrackRate (v, v % rate::kCount);
        r.pattern.setDirection (v, v % direction::kCount);

        for (int s = 0; s < 32; ++s)
        {
            r.pattern.set (v, s, (s + v) % 3 != 0);
            r.pattern.setRepeat (v, s, 1 + (s * 3 + v) % 4);
            r.pattern.setChance (v, s, s % 2 ? 100 : 60);
            r.pattern.setAccent (v, s, s % 5 == 0);
        }
    }

    constexpr int sizes[] = { 1, 33, 480, 2000, 64, 5000 };
    double ppq = 0.0;

    for (int b = 0; b < 600; ++b)
    {
        const int n = sizes[b % 6];
        r.run (ppq, 120.0, n);
        ppq += n * 2.0 / kSr;
    }

    r.run (ppq, 120.0, 256, false); // stop: flush
    CHECK (r.count (true) > 200);
    CHECK (r.count (true) == r.count (false));

    // Per note, ons and offs strictly alternate (on first): nothing sounds twice, nothing is released without having started.
    std::map<int, int> sounding;
    for (const auto& e : r.log)
    {
        int& s = sounding[e.note];
        s += e.on ? 1 : -1;
        CHECK (s >= 0 && s <= 1);
    }
}

TEST (groove_muted_tracks_stay_silent_and_a_late_mute_still_ends_sounding_notes)
{
    Rig r;
    r.pattern.setSwing (75);
    r.pattern.set (kBD, 1, true);
    r.run (0.0, 120.0, 8000); // the delayed note (emitted 9000) is not yet due
    r.pattern.setMute (kBD, true);
    r.run (8000 * 2.0 / kSr, 120.0, 8000);
    CHECK (r.log.empty()); // a muted track schedules nothing, delayed or not
}

// --- step conditions (stateless, from the track's step counter) --------------------------------------------------------
// 120 bpm @ 48 kHz: a 16-step lap at 1/16 is 4 beats = 96000 samples.

namespace
{
/** Plays `laps` laps of a Rig whose BD step 0 is on with the given condition and returns the laps (0-based) where it sounded. */
std::vector<int> lapsThatSound (int cond, int laps, int numSteps = 16, int rateIndex = rate::kFollowPattern)
{
    Rig r;
    r.pattern.setNumSteps (numSteps);
    r.pattern.set (kBD, 0, true);
    r.pattern.setCondition (kBD, 0, cond);
    r.pattern.setTrackRate (kBD, rateIndex);

    const int stepsPerBeat = rate::stepsPerBeat (r.pattern.getEffectiveRate (kBD));
    const long long lapSamples = static_cast<long long> (numSteps) * 24000 / stepsPerBeat;
    const long long total = lapSamples * laps;

    for (long long done = 0; done < total; done += 4096)
        r.run (static_cast<double> (done) / 24000.0, 120.0, static_cast<int> (std::min<long long> (4096, total - done)));

    std::vector<int> result;

    for (const auto& e : r.log)
        if (e.on)
            result.push_back (static_cast<int> (e.sample / lapSamples));

    return result;
}

std::vector<int> expectedLaps (int period, int index, int laps)
{
    std::vector<int> v;

    for (int l = 0; l < laps; ++l)
        if (l % period == index)
            v.push_back (l);

    return v;
}
} // namespace

TEST (condition_lap_based_conditions_play_on_the_right_laps)
{
    constexpr int laps = 12;
    CHECK (lapsThatSound (condition::kAlways, laps) == expectedLaps (1, 0, laps));
    CHECK (lapsThatSound (condition::k1of2, laps) == expectedLaps (2, 0, laps));
    CHECK (lapsThatSound (condition::k2of2, laps) == expectedLaps (2, 1, laps));
    CHECK (lapsThatSound (condition::k1of3, laps) == expectedLaps (3, 0, laps));
    CHECK (lapsThatSound (condition::k2of3, laps) == expectedLaps (3, 1, laps));
    CHECK (lapsThatSound (condition::k3of3, laps) == expectedLaps (3, 2, laps));
    CHECK (lapsThatSound (condition::k1of4, laps) == expectedLaps (4, 0, laps));
    CHECK (lapsThatSound (condition::k2of4, laps) == expectedLaps (4, 1, laps));
    CHECK (lapsThatSound (condition::k3of4, laps) == expectedLaps (4, 2, laps));
    CHECK (lapsThatSound (condition::k4of4, laps) == expectedLaps (4, 3, laps));
    CHECK (lapsThatSound (condition::kFirst, laps) == (std::vector<int> { 0 }));

    std::vector<int> notFirst;
    for (int l = 1; l < laps; ++l)
        notFirst.push_back (l);
    CHECK (lapsThatSound (condition::kNotFirst, laps) == notFirst);
}

TEST (condition_lap_follows_the_pattern_length)
{
    // 32 steps: a lap is 8 beats; 2:2 sounds on the second lap only within two laps.
    CHECK (lapsThatSound (condition::k2of2, 4, 32) == (std::vector<int> { 1, 3 }));
    CHECK (lapsThatSound (condition::k1of2, 4, 64) == (std::vector<int> { 0, 2 }));
}

TEST (condition_uses_the_track_step_counter_with_other_rates)
{
    // 1/8 (rate index 1): a 16-step lap is 8 beats; 1/32T (index 6): a lap is 4/3 beats. The lap is always k / numSteps.
    CHECK (lapsThatSound (condition::k2of3, 9, 16, 1) == (std::vector<int> { 1, 4, 7 }));
    CHECK (lapsThatSound (condition::k1of2, 6, 16, 6) == (std::vector<int> { 0, 2, 4 }));
    CHECK (lapsThatSound (condition::kFirst, 4, 16, 3) == (std::vector<int> { 0 }));
}

TEST (condition_works_with_direction_rotation_and_other_tracks_at_their_own_rate)
{
    // BD: 1/8, backward, only column 0 on with 2:2. Backward reads column 0 at k = 15 (lap 0) and k = 31 (lap 1): only the second sounds.
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setCondition (kBD, 0, condition::k2of2);
    r.pattern.setTrackRate (kBD, 1);
    r.pattern.setDirection (kBD, direction::kBackward);

    // SD at the default rate, rotated by 2: its column 0 plays at k = 2 of every lap, first lap only.
    r.pattern.set (kSD, 0, true);
    r.pattern.setCondition (kSD, 0, condition::kFirst);
    r.pattern.setRotation (kSD, 2);

    constexpr long long total = 2 * 16 * 12000; // two laps of the 1/8 track
    for (long long done = 0; done < total; done += 4096)
        r.run (static_cast<double> (done) / 24000.0, 120.0, static_cast<int> (std::min<long long> (4096, total - done)));

    std::vector<long long> bd, sd;
    for (const auto& e : r.log)
        if (e.on)
            (e.note == kBDNote ? bd : sd).push_back(e.sample);

    CHECK (bd == (std::vector<long long> { 31 * 12000 }));
    CHECK (sd == (std::vector<long long> { 2 * 6000 }));
}

TEST (condition_applies_to_the_whole_step_and_combines_with_chance)
{
    // Note Repeat 3 with 2:2: all three parts sound on lap 1 and none on lap 0.
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 3);
    r.pattern.setCondition (kBD, 0, condition::k2of2);
    constexpr long long total = 2 * 96000;
    for (long long done = 0; done < total; done += 4096)
        r.run (static_cast<double> (done) / 24000.0, 120.0, static_cast<int> (std::min<long long> (4096, total - done)));

    CHECK (r.count (true) == 3);
    for (const auto& e : r.log)
        if (e.on)
            CHECK (e.sample >= 96000);

    // Condition AND chance: chance 0 never sounds even when the condition passes; chance 100 follows the condition.
    CHECK (lapsThatSound (condition::kAlways, 4).size() == 4);

    Rig z;
    z.pattern.set (kBD, 0, true);
    z.pattern.setChance (kBD, 0, 0);
    for (long long done = 0; done < 96000; done += 4096)
        z.run (static_cast<double> (done) / 24000.0, 120.0, 4096);
    CHECK (z.count (true) == 0);
}

TEST (condition_does_not_restart_when_the_transport_starts_mid_song)
{
    // Starting at lap 3 (ppq 12): "first" never sounds (the count is from ppq 0), 1:2 sounds on lap 4 (index 4 % 2 == 0), not on 3.
    auto run = [] (int cond)
    {
        Rig r;
        r.pattern.set (kBD, 0, true);
        r.pattern.setCondition (kBD, 0, cond);
        for (long long done = 0; done < 2 * 96000; done += 4096)
            r.run (12.0 + static_cast<double> (done) / 24000.0, 120.0, static_cast<int> (std::min<long long> (4096, 2 * 96000 - done)));
        return r.count (true);
    };

    CHECK (run (condition::kFirst) == 0);
    CHECK (run (condition::k1of2) == 1);
    CHECK (run (condition::k2of2) == 1);
    CHECK (run (condition::k1of4) == 1);
}

TEST (condition_block_size_does_not_change_the_result)
{
    auto run = [] (int block)
    {
        Rig r;
        r.pattern.set (kBD, 0, true);
        r.pattern.set (kBD, 5, true);
        r.pattern.setCondition (kBD, 0, condition::k2of3);
        r.pattern.setCondition (kBD, 5, condition::kNotFirst);
        constexpr long long total = 6 * 96000;
        for (long long done = 0; done < total; done += block)
            r.run (static_cast<double> (done) / 24000.0, 120.0, static_cast<int> (std::min<long long> (block, total - done)));
        std::vector<long long> ons;
        for (const auto& e : r.log)
            if (e.on)
                ons.push_back (e.sample);
        return ons;
    };

    const auto a = run (64), b = run (1000), c = run (16384);
    CHECK (a == b && b == c);
    CHECK (a.size() == 2 + 5);
}

TEST (scheduler_transpose_moves_the_notes_that_start_and_each_noteOff_carries_its_own_noteOn_note)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kBD, 2, true);
    r.sched.setTranspose (3);

    // 120 bpm @ 48 kHz: step 0 at sample 0 (off at 3000), step 2 at 12000. The transposition changes while the first note sounds.
    double ppq = 0.0;
    for (int b = 0; b < 40; ++b)
    {
        if (b == 3)
            r.sched.setTranspose (-5); // the first note is still sounding: its noteOff must be the +3 one

        r.run (ppq, 120.0, 512);
        ppq += 512 * 120.0 / 60.0 / kSr;
    }

    CHECK (r.log.size() == 4);
    CHECK (r.log[0].on && r.log[0].note == kBDNote + 3);
    CHECK (! r.log[1].on && r.log[1].note == kBDNote + 3 && r.log[1].sample == 3000);
    CHECK (r.log[2].on && r.log[2].note == kBDNote - 5);
    CHECK (! r.log[3].on && r.log[3].note == kBDNote - 5);
}

TEST (scheduler_transpose_clamps_to_the_midi_range_and_zero_changes_nothing)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setNote (kBD, 126);
    r.sched.setTranspose (24);
    r.run (0.0, 120.0, 512);
    CHECK (r.count (true, 127) == 1);

    Rig z;
    z.pattern.set (kBD, 0, true);
    z.pattern.setNote (kBD, 2);
    z.sched.setTranspose (-24);
    z.run (0.0, 120.0, 512);
    CHECK (z.count (true, 0) == 1);

    Rig plain;
    plain.pattern.set (kBD, 0, true);
    plain.run (0.0, 120.0, 512);
    CHECK (plain.count (true, kBDNote) == 1); // the default: no transposition
}
