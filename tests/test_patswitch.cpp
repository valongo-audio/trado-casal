#include "check.h"

#include "Scheduler.h"

#include <cmath>
#include <functional>
#include <map>
#include <vector>

// Switching between patterns A-D while the transport runs.
// 120 bpm @ 48 kHz: 1 beat = 24000 samples, 1 step (1/16) = 6000, a bar of 4 beats = 96000.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr double kBpm = 120.0;
constexpr int kBD = 0, kSD = 1;
constexpr int kBDNote = 36, kSDNote = 38;

struct Hit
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
    std::vector<Hit> log;
    long long pos = 0;
    double beatsPerBar = 4.0;

    Rig() { sched.prepare (kSr); }

    /** Plays blocks of `block` samples from the current position up to (not past) `endSample`; `before` runs before each block. */
    void play (long long endSample, int block, const std::function<void (long long)>& before = {}, bool playing = true)
    {
        while (pos < endSample)
        {
            const int n = static_cast<int> (std::min<long long> (block, endSample - pos));

            if (before)
                before (pos);

            Transport t { playing, static_cast<double> (pos) / kSr * kBpm / 60.0, kBpm };
            t.beatsPerBar = beatsPerBar;
            sched.process (pattern, t, n, list);

            for (int i = 0; i < list.count; ++i)
            {
                const auto& e = list.events[static_cast<std::size_t> (i)];
                CHECK (e.offset >= 0 && e.offset < n);
                log.push_back ({ pos + e.offset, e.note, e.isNoteOn });
            }

            pos += n;
        }
    }

    static long long beats (double b) { return static_cast<long long> (std::llround (b * kSr * 60.0 / kBpm)); }

    std::vector<long long> ons (int note) const
    {
        std::vector<long long> r;

        for (const auto& h : log)
            if (h.on && h.note == note)
                r.push_back (h.sample);

        return r;
    }

    std::vector<long long> offs (int note) const
    {
        std::vector<long long> r;

        for (const auto& h : log)
            if (! h.on && h.note == note)
                r.push_back (h.sample);

        return r;
    }

    /** noteOn/noteOff balance per note: a noteOff never comes without its noteOn, and none is left open. */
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

/** A: BD on step 2 only. B: BD on step 3 only (so which pattern played is visible in the position of the hit). */
void setUpAB (Pattern& p)
{
    p.set (kBD, 2, true);
    p.setSelectedPattern (1);
    p.set (kBD, 3, true);
    p.setSelectedPattern (0);
}
} // namespace

TEST (patswitch_a_stopped_transport_takes_the_selection_at_once)
{
    Rig r;
    setUpAB (r.pattern);
    r.pattern.setSelectedPattern (1);
    r.play (1000, 500, {}, false);
    CHECK (r.sched.getPlayingSlot() == 1 && r.log.empty());

    // Starting plays B from the first bar, even though A was playing before the stop.
    r.pattern.setSelectedPattern (0);
    r.play (Rig::beats (2.0), 480);
    CHECK (r.sched.getPlayingSlot() == 0);
}

TEST (patswitch_a_start_with_another_pattern_selected_plays_it_from_the_start)
{
    Rig r;
    setUpAB (r.pattern);
    r.pattern.setSelectedPattern (1);
    r.play (Rig::beats (1.0), 512);
    CHECK (r.sched.getPlayingSlot() == 1);
    CHECK (r.ons (kBDNote) == std::vector<long long> { Rig::beats (0.75) }); // step 3
}

TEST (patswitch_bar_mode_waits_for_the_next_bar_line)
{
    Rig r;
    setUpAB (r.pattern);
    r.play (Rig::beats (8.0), 500, [&] (long long pos) { if (pos >= Rig::beats (1.0) && r.pattern.getSelectedPattern() == 0) r.pattern.setSelectedPattern (1); });

    // Bar 0 is A (step 2 = 0.5 beat); selected during beat 1 -> bar 1 (beat 4) is B (step 3 = 4.75); bar 2 stays B (8.75 is past the end).
    CHECK (r.ons (kBDNote) == (std::vector<long long> { Rig::beats (0.5), Rig::beats (4.75) }));
    CHECK (r.sched.getPlayingSlot() == 1 && r.balanced());
}

TEST (patswitch_the_boundary_is_exact_whatever_the_block_size)
{
    std::vector<long long> reference;

    for (int block : { 64, 100, 333, 1024, 4096, 24000, 96000 })
    {
        Rig r;
        setUpAB (r.pattern);
        r.play (Rig::beats (12.0), block, [&] (long long pos) { if (pos >= Rig::beats (0.3) && r.pattern.getSelectedPattern() == 0) r.pattern.setSelectedPattern (1); });
        const auto ons = r.ons (kBDNote);

        if (reference.empty())
            reference = ons;

        CHECK (ons == reference);
        CHECK (ons == (std::vector<long long> { Rig::beats (0.5), Rig::beats (4.75), Rig::beats (8.75) }));
        CHECK (r.balanced());
    }
}

TEST (patswitch_a_block_that_contains_the_bar_line_splits_it_exactly)
{
    Rig r;
    setUpAB (r.pattern);
    r.pattern.set (kSD, 0, true); // A also has the SD on step 0; B has none there
    r.play (Rig::beats (3.9), 512);
    r.pattern.setSelectedPattern (1);
    r.play (Rig::beats (8.0), 200000); // one huge block spanning the bar line at beat 4

    // Bar 1 is B: no SD on its step 0 (beat 4) and its BD on step 3, even in the block that began in A.
    CHECK (r.ons (kSDNote) == std::vector<long long> { 0 });
    CHECK (r.ons (kBDNote) == (std::vector<long long> { Rig::beats (0.5), Rig::beats (4.75) }));
}

TEST (patswitch_bar_mode_follows_the_beats_per_bar_of_the_host)
{
    Rig r;
    r.beatsPerBar = 3.0; // 3/4
    setUpAB (r.pattern);
    r.play (Rig::beats (7.0), 700, [&] (long long pos) { if (pos >= Rig::beats (1.0) && r.pattern.getSelectedPattern() == 0) r.pattern.setSelectedPattern (1); });
    // The pattern repeats every 4 beats (A: 0.5, 4.5), the bar line is at beat 3: B takes over there, so 4.5 is B's step... B hit at 4.75.
    CHECK (r.ons (kBDNote) == (std::vector<long long> { Rig::beats (0.5), Rig::beats (4.75) }));
}

TEST (patswitch_pattern_end_mode_waits_for_the_end_of_the_playing_pattern)
{
    Rig r;
    setUpAB (r.pattern);
    r.pattern.setNumStepsAt (0, 32); // A lasts 8 beats
    r.pattern.setSwitchMode (patswitch::kPatternEnd);
    r.play (Rig::beats (16.0), 600, [&] (long long pos) { if (pos >= Rig::beats (1.0) && r.pattern.getSelectedPattern() == 0) r.pattern.setSelectedPattern (1); });

    // A: hits at 0.5 and 4.5 (a 32-step A repeats nothing earlier than 8 beats; step 2 only -> 0.5 only), then B (16 steps) from beat 8.
    CHECK (r.ons (kBDNote) == (std::vector<long long> { Rig::beats (0.5), Rig::beats (8.75), Rig::beats (12.75) }));
}

TEST (patswitch_immediate_mode_switches_at_the_block_and_releases_the_ringing_notes)
{
    Rig r;
    // A: BD on every step; B: SD on every step.
    for (int s = 0; s < 16; ++s)
    {
        r.pattern.set (kBD, s, true);
    }
    r.pattern.setSelectedPattern (1);
    for (int s = 0; s < 16; ++s)
        r.pattern.set (kSD, s, true);
    r.pattern.setSelectedPattern (0);
    r.pattern.setSwitchMode (patswitch::kImmediate);

    r.play (1000, 1000); // the BD of step 0 sounds (noteOff due at 3000)
    r.pattern.setSelectedPattern (1);
    r.play (7000, 500);

    CHECK (r.ons (kBDNote) == std::vector<long long> { 0 });
    CHECK (r.offs (kBDNote) == std::vector<long long> { 1000 }); // released at the start of the block that switched, not at 3000
    CHECK (r.ons (kSDNote) == std::vector<long long> { 6000 });  // the next step of B
    CHECK (r.balanced() || r.log.back().on); // only the SD of 6000 may still ring
}

TEST (patswitch_a_delayed_note_of_the_old_pattern_is_not_taken_over_by_the_new_one)
{
    Rig r;
    r.pattern.setPatternRate (0); // 1/4: a step is a beat, so the swing delay of an odd step is up to half a beat
    r.pattern.setPatternRateAt (1, 0); // the rate is per part: B runs at 1/4 too
    r.pattern.setSwing (75);
    r.pattern.setSwitchMode (patswitch::kImmediate);
    r.pattern.set (kBD, 1, true); // A: BD on step 1 (nominal beat 1, emitted at beat 1.5)
    r.pattern.setSelectedPattern (1);
    r.pattern.set (kSD, 1, true); // B: SD on step 1
    r.pattern.set (kSD, 2, true);
    r.pattern.setSelectedPattern (0);

    r.play (Rig::beats (1.2), 1000);
    r.pattern.setSelectedPattern (1); // switch inside the delay of step 1
    r.play (Rig::beats (3.0), 1000);

    CHECK (r.ons (kBDNote) == std::vector<long long> { Rig::beats (1.5) }); // A's step still comes out, delayed
    CHECK (r.ons (kSDNote) == std::vector<long long> { Rig::beats (2.0) }); // B starts with its step 2
}

TEST (patswitch_changing_the_target_before_the_boundary_uses_the_last_choice)
{
    Rig r;
    setUpAB (r.pattern);
    r.pattern.setSelectedPattern (2);
    r.pattern.set (kSD, 1, true);
    r.pattern.setSelectedPattern (0);
    r.play (Rig::beats (1.0), 512);
    r.pattern.setSelectedPattern (1);
    r.play (Rig::beats (2.0), 512);
    r.pattern.setSelectedPattern (2);
    r.play (Rig::beats (3.0), 512);
    r.pattern.setSelectedPattern (0); // back to the playing one: nothing is pending any more
    r.play (Rig::beats (9.0), 512);
    CHECK (r.sched.getPlayingSlot() == 0);
    CHECK (r.ons (kBDNote) == (std::vector<long long> { Rig::beats (0.5), Rig::beats (4.5), Rig::beats (8.5) }));
    CHECK (r.ons (kSDNote).empty());
}

TEST (patswitch_a_locate_takes_the_selected_pattern_at_once)
{
    Rig r;
    setUpAB (r.pattern);
    r.play (Rig::beats (1.0), 512);
    r.pattern.setSelectedPattern (1);

    // Jump to beat 8: a locate, so the new pattern is read without waiting for a bar line.
    r.pos = Rig::beats (8.0);
    r.play (Rig::beats (9.0), 512);
    CHECK (r.sched.getPlayingSlot() == 1);
    CHECK (r.ons (kBDNote).back() == Rig::beats (8.75));
}

TEST (patswitch_random_switching_never_leaves_a_note_hanging)
{
    for (int mode = 0; mode < patswitch::kCount; ++mode)
    {
        Rig r;
        r.pattern.setSwitchMode (mode);

        for (int slot = 0; slot < kNumPatterns; ++slot)
        {
            r.pattern.setSelectedPattern (slot);
            r.pattern.setNumStepsAt (slot, slot == 2 ? 32 : 16);

            for (int v = 0; v < kDefaultRows; ++v)
                for (int s = 0; s < 16; ++s)
                {
                    r.pattern.set (v, s, ((v * 7 + s * 3 + slot * 5) % 4) != 0);
                    r.pattern.setRepeat (v, s, 1 + (v + s + slot) % 4);
                }

            r.pattern.setSwing (50 + (slot * 5) % 26); // the groove is per part: every part swings its own way
        }

        r.pattern.setSelectedPattern (0);
        unsigned seed = 12345u + static_cast<unsigned> (mode);

        r.play (Rig::beats (40.0), 777, [&] (long long)
        {
            seed = seed * 1664525u + 1013904223u;

            if ((seed >> 24) % 5 == 0)
                r.pattern.setSelectedPattern (static_cast<int> ((seed >> 16) % 4));
        });

        // Stop the transport: whatever is still ringing is released.
        r.play (r.pos + 1000, 500, {}, false);
        CHECK (r.balanced());
        CHECK (! r.log.empty());
    }
}
