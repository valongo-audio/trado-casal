#include "check.h"

#include "Audition.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>

// Track level and flam. 120 bpm @ 48 kHz: a 1/16 step = 6000 samples, 20 ms of flam = 960 samples.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0, kSD = 1, kCH = 4, kOH = 5;
constexpr int kBDNote = 36, kSDNote = 38, kCHNote = 42, kOHNote = 46;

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
    Audition audition;
    Pattern pattern;
    Audition::Requests req;
    Audition::Output auditionOut;
    EventList list;
    std::vector<Abs> log;
    long long pos = 0;
    double bpm = 120.0;

    Rig()
    {
        sched.prepare (kSr);
        audition.prepare (kSr);
    }

    void run (double ppq, int n, bool playing = true)
    {
        audition.process (req, pattern, sched, n, auditionOut);
        sched.process (pattern, { playing, ppq, bpm }, n, list);

        for (const EventList* l : { &auditionOut.notes, &list })
            for (int i = 0; i < l->count; ++i)
            {
                const auto& e = l->events[static_cast<std::size_t> (i)];
                log.push_back ({ pos + e.offset, e.note, e.isNoteOn, e.velocity });
            }

        pos += n;
    }

    /** Plays `samples` in blocks of `block`, starting at `startPpq` (the sample positions of the log are relative to that start). */
    void play (long long samples, int block = 512, double startPpq = 0.0)
    {
        const double ppqPerSample = bpm / 60.0 / kSr;

        for (long long done = 0; done < samples; done += block)
            run (startPpq + static_cast<double> (done) * ppqPerSample, static_cast<int> (std::min<long long> (block, samples - done)));
    }

    std::vector<Abs> of (int note, bool on) const
    {
        std::vector<Abs> v;

        for (const auto& e : log)
            if (e.note == note && e.on == on)
                v.push_back (e);

        return v;
    }

    std::vector<long long> samples (int note, bool on) const
    {
        std::vector<long long> v;

        for (const auto& e : of (note, on))
            v.push_back (e.sample);

        return v;
    }
};

using Samples = std::vector<long long>;

bool balanced (const std::vector<Abs>& log)
{
    std::vector<int> sounding (128, 0);

    for (const auto& e : log)
    {
        auto& s = sounding[static_cast<std::size_t> (e.note)];

        if (e.on == (s == 1))
            return false;

        s = e.on ? 1 : 0;
    }

    return std::all_of (sounding.begin(), sounding.end(), [] (int s) { return s == 0; });
}
} // namespace

// --- Level -------------------------------------------------------------------------------------------------------

TEST (level_scales_the_cell_velocity_and_100_is_the_identity)
{
    for (const auto& [lv, expected] : std::vector<std::pair<int, int>> { { 100, 80 }, { 50, 40 }, { 150, 120 }, { 0, 1 }, { 125, 100 } })
    {
        Rig r;
        r.pattern.set (kBD, 0, true);
        r.pattern.setVelocity (kBD, 0, 80);
        r.pattern.setLevel (kBD, lv);
        r.play (4000);
        const auto on = r.of (kBDNote, true);
        CHECK (on.size() == 1 && on[0].velocity == expected);
    }
}

TEST (level_is_clamped_to_1_127_and_follows_the_accent_before_humanize)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setVelocity (kBD, 0, 127);
    r.pattern.setLevel (kBD, 150);
    r.pattern.set (kSD, 0, true);
    r.pattern.setAccent (kSD, 0, true);
    r.pattern.setAccentVelocity (110);
    r.pattern.setLevel (kSD, 50); // 110 * 50 % = 55
    r.play (4000);
    CHECK (r.of (kBDNote, true)[0].velocity == 127);
    CHECK (r.of (kSDNote, true)[0].velocity == 55);

    // Humanize adds after the scaling: with +/-30 the result stays in 1..127 and within 30 of the scaled value.
    Rig h;
    h.pattern.setHumanizeVelocity (30);
    h.pattern.setLevel (kBD, 50);

    for (int s = 0; s < 16; ++s)
    {
        h.pattern.set (kBD, s, true);
        h.pattern.setVelocity (kBD, s, 80); // scaled: 40
    }

    h.play (16 * 6000);
    const auto ons = h.of (kBDNote, true);
    CHECK (ons.size() == 16);

    for (const auto& e : ons)
        CHECK (e.velocity >= 10 && e.velocity <= 70);
}

TEST (level_is_per_track_and_a_test_note_uses_it)
{
    Rig r;
    r.pattern.setLevel (kBD, 60);
    ++r.req.test[kBD];
    ++r.req.test[kSD];
    r.run (0.0, 1000, false);
    CHECK (r.of (kBDNote, true)[0].velocity == 60);
    CHECK (r.of (kSDNote, true)[0].velocity == 100);

    Rig z;
    z.pattern.setLevel (kBD, 0);
    ++z.req.test[kBD];
    z.run (0.0, 1000, false);
    CHECK (z.of (kBDNote, true)[0].velocity == 1); // never 0: a noteOn with velocity 0 is a noteOff in MIDI
}

// --- Flam ----------------------------------------------------------------------------------------------------------

TEST (flam_adds_a_grace_note_before_the_hit_at_60_percent_velocity)
{
    Rig r;
    r.pattern.set (kSD, 1, true); // 6000
    r.pattern.setFlam (kSD, 1, true);
    r.pattern.setVelocity (kSD, 1, 90);
    r.play (12000);
    const auto ons = r.of (kSDNote, true), offs = r.of (kSDNote, false);
    CHECK (ons.size() == 2 && offs.size() == 2);
    CHECK (ons[0].sample == 5040 && ons[0].velocity == 54); // 90 * 0.6
    CHECK (ons[1].sample == 6000 && ons[1].velocity == 90);
    CHECK (offs[0].sample == 6000);                          // the grace note ends exactly where the hit starts
    CHECK (offs[1].sample == 9000);
    CHECK (balanced (r.log));

    // At the shared sample the noteOff comes first.
    long long firstAt6000 = -1;

    for (const auto& e : r.log)
        if (e.sample == 6000 && firstAt6000 < 0)
            firstAt6000 = e.on ? 1 : 0;

    CHECK (firstAt6000 == 0);
}

TEST (flam_time_sets_the_distance_and_the_grace_velocity_is_clamped)
{
    for (const auto& [ms, samples] : std::vector<std::pair<int, long long>> { { 5, 240 }, { 20, 960 }, { 35, 1680 }, { 50, 2400 } })
    {
        Rig r;
        r.pattern.setFlamTime (ms);
        r.pattern.set (kBD, 2, true); // 12000
        r.pattern.setFlam (kBD, 2, true);
        r.pattern.setVelocity (kBD, 2, 1);
        r.play (24000);
        const auto on = r.of (kBDNote, true);
        CHECK (on.size() == 2 && on[0].sample == 12000 - samples && on[1].sample == 12000);
        CHECK (on[0].velocity == 1 && on[1].velocity == 1); // 60 % of 1 is rounded and clamped up to 1
    }
}

TEST (flam_in_the_first_step_after_a_start_or_a_jump_has_no_room_and_is_omitted)
{
    // Step 0 at ppq 0: the grace note would fall before the start.
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setFlam (kBD, 0, true);
    r.play (6000);
    CHECK (r.samples (kBDNote, true) == Samples { 0 });

    // Starting 10 ms before step 1: only 10 ms of room, so there is no grace note...
    Rig a;
    a.pattern.set (kBD, 1, true);
    a.pattern.setFlam (kBD, 1, true);
    a.play (6000, 512, 0.25 - 0.02); // 10 ms at 120 bpm = 0.02 beats
    CHECK (a.samples (kBDNote, true).size() == 1 && a.samples (kBDNote, true)[0] == 480);

    // ...and starting 30 ms before it there is: grace note at 10 ms after the start, hit at 30 ms.
    Rig b;
    b.pattern.set (kBD, 1, true);
    b.pattern.setFlam (kBD, 1, true);
    b.play (6000, 512, 0.25 - 0.06);
    CHECK (b.samples (kBDNote, true) == (Samples { 480, 1440 }));

    // After a jump (locate) the same rule applies from the new position, and the old position leaves nothing behind.
    Rig j;
    j.pattern.set (kBD, 1, true);
    j.pattern.setFlam (kBD, 1, true);
    j.run (0.0, 3000);                 // the grace note of step 1 (5040) is still to come
    j.run (0.25 - 0.02, 6000);         // jump to 10 ms before step 1
    CHECK (j.samples (kBDNote, true) == (Samples { 3000 + 480 }));
    CHECK (balanced (j.log));

    // Pre-roll (negative ppq): step 0 is never played and so is not its grace note.
    Rig p;
    p.pattern.set (kBD, 0, true);
    p.pattern.setFlam (kBD, 0, true);
    p.play (24000, 512, -0.5);
    CHECK (p.samples (kBDNote, true) == Samples { 12000 });
}

TEST (flam_events_are_the_same_for_every_block_size_even_when_the_grace_note_is_in_the_previous_block)
{
    auto setup = [] (Rig& r)
    {
        r.pattern.setFlamTime (47);
        r.pattern.setSwing (70);
        r.pattern.setHumanizeTiming (12);
        r.pattern.setHumanizeVelocity (8);
        r.pattern.setNoteLength (80);

        for (int s = 0; s < 16; ++s)
        {
            r.pattern.set (kBD, s, s % 2 == 0);
            r.pattern.setFlam (kBD, s, true);
            r.pattern.set (kSD, s, s % 3 == 1);
            r.pattern.setFlam (kSD, s, s % 2 == 1);
            r.pattern.setRepeat (kSD, s, 1 + s % 4);
        }

        r.pattern.setLevel (kSD, 80);
    };

    auto sorted = [] (std::vector<Abs> v)
    {
        std::sort (v.begin(), v.end(), [] (const Abs& a, const Abs& b) { return std::tie (a.sample, a.note, a.on, a.velocity) < std::tie (b.sample, b.note, b.on, b.velocity); });
        return v;
    };

    Rig whole;
    setup (whole);
    whole.play (17 * 6000, 17 * 6000);
    CHECK (whole.log.size() > 50);
    const auto expected = sorted (whole.log);

    for (const int block : { 1, 7, 100, 479, 480, 777, 960, 1024, 2999, 4096, 6000, 20000 })
    {
        Rig r;
        setup (r);
        r.play (17 * 6000, block);
        CHECK (balanced (r.log));
        const auto got = sorted (r.log);
        CHECK (got.size() == expected.size());

        for (std::size_t i = 0; i < got.size() && i < expected.size(); ++i)
            CHECK (std::llabs (got[i].sample - expected[i].sample) <= 1 && got[i].note == expected[i].note && got[i].on == expected[i].on
                   && got[i].velocity == expected[i].velocity);
    }
}

TEST (flam_follows_the_swing_delay_and_humanize_and_only_the_first_note_repeat_part_gets_it)
{
    Rig r;
    r.pattern.setSwing (75); // odd steps 3000 late
    r.pattern.set (kBD, 1, true);
    r.pattern.setFlam (kBD, 1, true);
    r.play (24000);
    CHECK (r.samples (kBDNote, true) == (Samples { 8040, 9000 }));

    Rig h;
    h.pattern.setHumanizeTiming (20);
    h.pattern.set (kBD, 2, true);
    h.pattern.setFlam (kBD, 2, true);
    h.play (24000);
    const auto ons = h.samples (kBDNote, true);
    CHECK (ons.size() == 2 && ons[1] - ons[0] == 960);

    Rig n;
    n.pattern.set (kBD, 1, true);
    n.pattern.setFlam (kBD, 1, true);
    n.pattern.setRepeat (kBD, 1, 3); // parts at 6000, 8000, 10000
    n.play (24000);
    CHECK (n.samples (kBDNote, true) == (Samples { 5040, 6000, 8000, 10000 }));
    CHECK (balanced (n.log));
}

TEST (flam_follows_chance_condition_mute_and_the_flam_bit_of_an_off_step_does_nothing)
{
    Rig c;
    c.pattern.set (kBD, 1, true);
    c.pattern.setFlam (kBD, 1, true);
    c.pattern.setChance (kBD, 1, 0);
    c.play (12000);
    CHECK (c.log.empty()); // the hit does not sound, neither does its grace note

    Rig m;
    m.pattern.set (kBD, 1, true);
    m.pattern.setFlam (kBD, 1, true);
    m.pattern.setMute (kBD, true);
    m.play (12000);
    CHECK (m.log.empty());

    Rig o;
    o.pattern.setFlam (kBD, 1, true); // step off
    o.play (12000);
    CHECK (o.log.empty());

    Rig k;
    k.pattern.set (kBD, 1, true);
    k.pattern.setFlam (kBD, 1, true);
    k.pattern.setCondition (kBD, 1, condition::kNotFirst); // lap 0: silent; the second lap plays with its grace note
    k.play (2 * 16 * 6000);
    CHECK (k.samples (kBDNote, true) == (Samples { 16 * 6000 + 6000 - 960, 16 * 6000 + 6000 }));
}

TEST (flam_works_with_the_rate_of_the_track_and_a_long_note_length)
{
    Rig r;
    r.pattern.setTrackRate (kBD, 3); // 1/32: 3000 samples a step
    r.pattern.setNoteLength (100);
    r.pattern.set (kBD, 2, true);   // 6000
    r.pattern.setFlam (kBD, 2, true);
    r.play (12000);
    CHECK (r.samples (kBDNote, true) == (Samples { 5040, 6000 }));
    CHECK (r.samples (kBDNote, false) == (Samples { 6000, 9000 })); // grace: 960 samples; hit: a whole 1/32 step
    CHECK (balanced (r.log));

    // A short note length shortens the grace note too (it never outlasts the hit's own length).
    Rig s;
    s.pattern.setNoteLength (10); // 600 samples
    s.pattern.set (kBD, 1, true);
    s.pattern.setFlam (kBD, 1, true);
    s.play (12000);
    CHECK (s.samples (kBDNote, false) == (Samples { 5640, 6600 }));
}

TEST (flam_choke_cuts_the_group_at_the_grace_note_and_nothing_hangs)
{
    Rig r;
    r.pattern.setTrackRate (kOH, 0); // 1/4
    r.pattern.setTrackNoteLength (kOH, 100);
    r.pattern.set (kOH, 0, true);
    r.pattern.set (kCH, 1, true);   // 6000
    r.pattern.setFlam (kCH, 1, true);
    r.play (30000, 1000);
    CHECK (r.samples (kOHNote, false) == Samples { 5040 }); // cut by the grace note of CH
    CHECK (r.samples (kCHNote, true) == (Samples { 5040, 6000 }));
    CHECK (balanced (r.log));
}

TEST (flam_stop_between_the_grace_note_and_the_hit_leaves_nothing_hanging)
{
    Rig r;
    r.pattern.set (kBD, 1, true);
    r.pattern.setFlam (kBD, 1, true);
    r.run (0.0, 5500);                 // the grace note went out at 5040
    r.run (5500.0 / 24000.0, 100, false);
    CHECK (r.samples (kBDNote, true) == Samples { 5040 });
    CHECK (r.samples (kBDNote, false) == Samples { 5500 });
    CHECK (balanced (r.log));

    // Playing again from the same place gives the hit (a grace note only if there is room: it is 20 ms away, so there is not).
    r.run (5600.0 / 24000.0, 1000);
    CHECK (r.samples (kBDNote, true).size() == 2);

    // Panic after the grace note.
    Rig p;
    p.pattern.set (kBD, 1, true);
    p.pattern.setFlam (kBD, 1, true);
    p.run (0.0, 5500);
    ++p.req.panic;
    p.run (5500.0 / 24000.0, 1000);
    CHECK (p.samples (kBDNote, true) == (Samples { 5040, 6000 }));    // the transport keeps running, so the hit still comes
    CHECK (p.samples (kBDNote, false).front() == 5500);               // the panic released the grace note first
}

TEST (flam_every_step_of_every_track_stays_inside_the_event_budget_and_bounded)
{
    Rig r;
    r.pattern.setFlamTime (50);
    r.bpm = 300.0;

    for (int v = 0; v < kDefaultRows; ++v)
    {
        r.pattern.setTrackRate (v, 3);

        for (int s = 0; s < 16; ++s)
        {
            r.pattern.set (v, s, true);
            r.pattern.setFlam (v, s, true);
            r.pattern.setRepeat (v, s, 1 + s % 4);
        }
    }

    r.play (20000, 20000); // one huge block
    CHECK (r.list.count <= EventList::kCapacity);
    r.play (48000, 777);
    CHECK (r.list.count <= EventList::kCapacity);
}
