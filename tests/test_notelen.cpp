#include "check.h"

#include "Audition.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>

// Note length. 120 bpm @ 48 kHz: a 1/16 step = 6000 samples (default note 3000), a 1/4 step = 24000.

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
                log.push_back ({ pos + e.offset, e.note, e.isNoteOn });
            }

        pos += n;
    }

    /** Plays `samples` from ppq 0 in blocks of `block` samples. */
    void play (long long samples, int block = 512)
    {
        const double ppqPerSample = bpm / 60.0 / kSr;

        for (long long done = 0; done < samples; done += block)
            run (static_cast<double> (done) * ppqPerSample, static_cast<int> (std::min<long long> (block, samples - done)));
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

TEST (notelen_default_reproduces_the_old_half_part_exactly_for_any_tempo_rate_and_repeat)
{
    // The pre-F18 formula was lround (step / repeat / 2 / ppqPerSample); the default must give the same sample count.
    for (const double bpm : { 47.0, 90.0, 120.0, 133.3, 174.0, 200.0, 299.0 })
        for (int rateIndex = 0; rateIndex < rate::kCount; ++rateIndex)
            for (int repeat = 1; repeat <= cell::kMaxRepeat; ++repeat)
            {
                Rig r;
                r.bpm = bpm;
                r.pattern.setPatternRate (rateIndex);
                r.pattern.set (kBD, 0, true);
                r.pattern.setRepeat (kBD, 0, repeat);
                r.play (static_cast<long long> (kSr * 2), 4096);

                const double ppqPerSample = bpm / 60.0 / kSr;
                const int expected = std::max (1, static_cast<int> (std::lround (rate::stepPpq (rateIndex) / repeat / 2.0 / ppqPerSample)));
                const auto ons = r.samples (kBDNote, true), offs = r.samples (kBDNote, false);
                CHECK (! ons.empty() && ons.size() == offs.size());
                CHECK (offs.front() - ons.front() == expected);
            }
}

TEST (notelen_global_value_sets_the_note_off_as_a_share_of_the_part)
{
    for (const auto& [pct, expected] : std::vector<std::pair<int, long long>> { { 10, 600 }, { 25, 1500 }, { 50, 3000 }, { 75, 4500 }, { 100, 6000 } })
    {
        Rig r;
        r.pattern.setNoteLength (pct);
        r.pattern.set (kBD, 0, true);
        r.play (12000);
        CHECK (r.samples (kBDNote, true) == Samples { 0 });
        CHECK (r.samples (kBDNote, false) == Samples { expected });
    }
}

TEST (notelen_track_value_overrides_the_global_one_and_zero_follows_it)
{
    Rig r;
    r.pattern.setNoteLength (25);
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 0, true);
    r.pattern.setTrackNoteLength (kSD, 100);
    r.play (12000);
    CHECK (r.samples (kBDNote, false) == Samples { 1500 });
    CHECK (r.samples (kSDNote, false) == Samples { 6000 });

    // Back to following: the same track now uses the global value.
    Rig f;
    f.pattern.setNoteLength (25);
    f.pattern.setTrackNoteLength (kSD, 100);
    f.pattern.setTrackNoteLength (kSD, notelen::kFollowGlobal);
    f.pattern.set (kSD, 0, true);
    f.play (12000);
    CHECK (f.samples (kSDNote, false) == Samples { 1500 });
}

TEST (notelen_is_relative_to_the_part_with_note_repeat_and_to_the_rate_of_the_track)
{
    // Repeat 3 at 1/16: parts of 2000 samples; 100 % -> each noteOff coincides with the next noteOn (noteOff first), the last at 6000.
    Rig r;
    r.pattern.setNoteLength (100);
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 3);
    r.play (12000);
    CHECK (r.samples (kBDNote, true) == (Samples { 0, 2000, 4000 }));
    CHECK (r.samples (kBDNote, false) == (Samples { 2000, 4000, 6000 }));
    CHECK (balanced (r.log));

    // 40 % of a part of 2000 samples = 800.
    Rig q;
    q.pattern.setNoteLength (40);
    q.pattern.set (kBD, 0, true);
    q.pattern.setRepeat (kBD, 0, 3);
    q.play (12000);
    CHECK (q.samples (kBDNote, false) == (Samples { 800, 2800, 4800 }));

    // A 1/8 track (12000 samples a step) and a 1/32 one (3000) scale the same 50 %.
    Rig t;
    t.pattern.setTrackRate (kBD, 1);
    t.pattern.setTrackRate (kSD, 3);
    t.pattern.set (kBD, 0, true);
    t.pattern.set (kSD, 0, true);
    t.pattern.setTrackNoteLength (kBD, 50);
    t.pattern.setTrackNoteLength (kSD, 20);
    t.play (24000);
    CHECK (t.samples (kBDNote, false) == Samples { 6000 });
    CHECK (t.samples (kSDNote, false) == Samples { 600 });
}

TEST (notelen_a_note_is_at_least_one_sample_long)
{
    Rig r;
    r.bpm = 300.0;
    r.pattern.setPatternRate (6); // 1/32T
    r.pattern.setNoteLength (10);
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 4);
    r.play (2000);
    const auto ons = r.samples (kBDNote, true), offs = r.samples (kBDNote, false);
    CHECK (ons.size() == 4 && offs.size() == 4);

    for (std::size_t i = 0; i < ons.size() && i < offs.size(); ++i)
        CHECK (offs[i] > ons[i]);

    CHECK (balanced (r.log));
}

TEST (notelen_note_off_crosses_block_edges_and_every_block_size_gives_the_same_events)
{
    auto setup = [] (Rig& r)
    {
        r.pattern.setNoteLength (90);
        r.pattern.setTrackNoteLength (kSD, 30);
        r.pattern.setSwing (70);
        r.pattern.setHumanizeTiming (15);
        r.pattern.setHumanizeVelocity (10);

        for (int s = 0; s < 16; ++s)
        {
            r.pattern.set (kBD, s, s % 3 != 1);
            r.pattern.set (kSD, s, true);
            r.pattern.setRepeat (kSD, s, 1 + s % 4);
        }
    };

    auto sorted = [] (std::vector<Abs> v)
    {
        std::sort (v.begin(), v.end(), [] (const Abs& a, const Abs& b) { return std::tie (a.sample, a.note, a.on) < std::tie (b.sample, b.note, b.on); });
        return v;
    };

    Rig whole;
    setup (whole);
    whole.play (17 * 6000, 17 * 6000);
    CHECK (whole.log.size() > 40);
    const auto expected = sorted (whole.log);

    for (const int block : { 1, 7, 100, 480, 777, 1024, 2999, 4096, 6000, 20000 })
    {
        Rig r;
        setup (r);
        r.play (17 * 6000, block);
        const auto got = sorted (r.log);
        CHECK (got.size() == expected.size());

        for (std::size_t i = 0; i < got.size() && i < expected.size(); ++i)
            CHECK (std::llabs (got[i].sample - expected[i].sample) <= 1 && got[i].note == expected[i].note && got[i].on == expected[i].on);
    }
}

TEST (notelen_swing_and_humanize_delay_the_note_on_but_not_the_length)
{
    Rig r;
    r.pattern.setNoteLength (50);
    r.pattern.setSwing (75); // odd steps 3000 samples late
    r.pattern.set (kBD, 1, true);
    r.play (24000);
    CHECK (r.samples (kBDNote, true) == Samples { 9000 });
    CHECK (r.samples (kBDNote, false) == Samples { 12000 });

    Rig h;
    h.pattern.setNoteLength (30);
    h.pattern.setHumanizeTiming (20);
    h.pattern.set (kBD, 0, true);
    h.pattern.set (kBD, 2, true);
    h.play (24000);
    const auto ons = h.samples (kBDNote, true), offs = h.samples (kBDNote, false);
    CHECK (ons.size() == 2 && offs.size() == 2);

    for (std::size_t i = 0; i < ons.size() && i < offs.size(); ++i)
        CHECK (offs[i] - ons[i] == 1800);
}

TEST (notelen_a_100_percent_note_is_cut_by_the_next_note_on_of_the_same_track_when_a_swing_delay_shrinks_the_gap)
{
    // Step 0 straight, step 1 delayed: the gap is 6000 + 3000 samples; step 1 -> 2 shrinks to 3000: the note of step 1 (6000 long)
    // is still sounding when step 2 fires, so it is cut there (noteOff first, then noteOn).
    Rig r;
    r.pattern.setNoteLength (100);
    r.pattern.setSwing (75);
    for (int s = 0; s < 3; ++s)
        r.pattern.set (kBD, s, true);

    r.play (30000);
    CHECK (r.samples (kBDNote, true) == (Samples { 0, 9000, 12000 }));
    CHECK (r.samples (kBDNote, false) == (Samples { 6000, 12000, 18000 }));
    CHECK (balanced (r.log));

    // At the shared sample 12000 the noteOff precedes the noteOn.
    int firstAt12000 = -1;

    for (std::size_t i = 0; i < r.log.size(); ++i)
        if (r.log[i].sample == 12000 && firstAt12000 < 0)
            firstAt12000 = r.log[i].on ? 1 : 0;

    CHECK (firstAt12000 == 0);
}

TEST (notelen_choke_cuts_a_long_note_of_the_group_and_leaves_no_orphans)
{
    Rig r;
    r.pattern.setTrackRate (kOH, 0); // 1/4: 24000 a step
    r.pattern.setTrackNoteLength (kOH, 100);
    r.pattern.set (kOH, 0, true);
    r.pattern.set (kCH, 1, true); // 6000
    r.play (30000, 1000);
    CHECK (r.samples (kOHNote, true) == Samples { 0 });
    CHECK (r.samples (kOHNote, false) == Samples { 6000 });
    CHECK (r.samples (kCHNote, true) == Samples { 6000 });
    CHECK (balanced (r.log));

    // Without a choke the 100 % note runs to the end of its step.
    Rig n;
    n.pattern.setChoke (kOH, 0);
    n.pattern.setChoke (kCH, 0);
    n.pattern.setTrackRate (kOH, 0);
    n.pattern.setTrackNoteLength (kOH, 100);
    n.pattern.set (kOH, 0, true);
    n.pattern.set (kCH, 1, true);
    n.play (30000, 1000);
    CHECK (n.samples (kOHNote, false) == Samples { 24000 });
}

TEST (notelen_stop_jump_and_panic_flush_long_notes)
{
    auto longNote = [] (Rig& r)
    {
        r.pattern.setNoteLength (100);
        r.pattern.setTrackRate (kBD, 0);
        r.pattern.set (kBD, 0, true);
        r.pattern.set (kBD, 1, true);
    };

    // Stop: the pending noteOff goes out at the first stopped block.
    Rig s;
    longNote (s);
    s.run (0.0, 6000);
    s.run (0.25, 100, false);
    CHECK (s.samples (kBDNote, false) == Samples { 6000 });
    CHECK (balanced (s.log));

    // Jump (loop) back: flushed at the jump, then the note restarts.
    Rig j;
    longNote (j);
    j.run (0.0, 6000);
    j.run (0.0, 6000); // jump back to 0
    CHECK (j.samples (kBDNote, false) == Samples { 6000 });
    CHECK (j.samples (kBDNote, true) == (Samples { 0, 6000 }));

    // Panic: the pending noteOff (and the rest of the cleanup) comes out; the scheduler forgets the note.
    Rig p;
    longNote (p);
    p.run (0.0, 6000);
    ++p.req.panic;
    p.run (0.25, 100);
    CHECK (p.samples (kBDNote, false).front() == 6000);
    CHECK (! p.sched.isPending (kBD));
}

TEST (notelen_test_note_keeps_its_fixed_length_whatever_the_track_setting)
{
    // The test note has no tempo to scale with (it also sounds with the transport stopped), so it ignores the note length.
    Rig r;
    r.pattern.setNoteLength (10);
    r.pattern.setTrackNoteLength (kBD, 100);
    ++r.req.test[kBD];
    r.run (0.0, 20000, false);
    CHECK (r.samples (kBDNote, true) == Samples { 0 });
    CHECK (r.samples (kBDNote, false) == Samples { r.audition.getLengthSamples() });
    CHECK (r.audition.getLengthSamples() == 9600);
}
