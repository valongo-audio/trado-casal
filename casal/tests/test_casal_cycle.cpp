#include "check.h"

#include "CasalCycle.h"

TEST (casal_cycle_is_the_least_common_multiple_of_the_visible_lanes)
{
    // The demo: lanes of 16, 16, 16 and 12 against a chord lane of 4 chords x 16 steps: they meet again after 192 steps = 12 bars.
    auto s = casal::Pattern::defaultSnapshot();
    CHECK (casal::cycleSteps (s) == 192);
    CHECK (casal::cycleBars (s) == 12.0 && casal::cycleBars (s, 3) == 16.0);

    // Seven against eight, no chords to speak of (one chord of 1 step): 56 steps.
    auto p = casal::Pattern::emptySnapshot();
    p.chordLength = 1; p.stepsPerChord = 1;
    p.length[casal::Gate] = 7; p.length[casal::PitchA] = 8; p.length[casal::ProbAB] = 8; p.length[casal::PitchB] = 8;
    CHECK (casal::cycleSteps (p) == 56);
    CHECK (casal::realignSteps (p, casal::Gate, casal::PitchA) == 56 && casal::realignSteps (p, casal::PitchA, casal::PitchB) == 8);

    // A hidden lane does not count; turning it on does.
    p.length[casal::Hold] = 5;
    CHECK (casal::cycleSteps (p) == 56);
    p.laneOn[casal::Hold] = true;
    CHECK (casal::cycleSteps (p) == 280);

    // Three chords of 8 steps against a figure of 32 meet every 96 (the example of the spec).
    auto h = casal::Pattern::emptySnapshot();
    h.length.fill (32);
    h.chordLength = 3; h.stepsPerChord = 8;
    CHECK (casal::cycleSteps (h) == 96 && casal::realignSteps (h, -1, casal::Gate) == 96);
}

TEST (casal_cycle_saturates_instead_of_overflowing)
{
    auto s = casal::Pattern::emptySnapshot();
    s.length = { 32, 31, 29, 27, 25, 23, 19, 17, 13, 11, 7, 5, 3, 2 };
    s.laneOn.fill (true);
    s.chordLength = 16; s.stepsPerChord = 63;
    const auto c = casal::cycleSteps (s);
    CHECK (c > 0 && c <= casal::kCycleCap);
    CHECK (casal::lcmSteps (casal::kCycleCap, 3) == casal::kCycleCap); // stays at the cap
    CHECK (casal::lcmSteps (4, 6) == 12 && casal::lcmSteps (7, 7) == 7 && casal::lcmSteps (1, 32) == 32);
}

TEST (casal_natural_bars_are_the_chord_cycle_rounded_up_to_whole_bars)
{
    // The demo: 4 chords of 16 steps at 1/16 = 64 steps = 16 beats = 4 bars, whatever the lanes do (they do not count).
    auto s = casal::Pattern::defaultSnapshot();
    CHECK (casal::naturalBars (s) == 4);
    s.length[casal::Gate] = 7; // a lane of its own length changes the cycle (12 bars), not the part's natural length
    CHECK (casal::naturalBars (s) == 4);

    auto e = casal::Pattern::emptySnapshot(); // one chord of the default length
    CHECK (casal::naturalBars (e) >= 1);
    e.chordLength = 1; e.stepsPerChord = 1;
    CHECK (casal::naturalBars (e) == 1); // never below one bar
    e.stepsPerChord = 17; // 17 steps at 1/16 are a bit more than one bar of 4/4: two bars
    CHECK (casal::naturalBars (e) == 2);
    e.chordLength = 16; e.stepsPerChord = 64; // 16 x 64 steps = 64 bars: the top
    CHECK (casal::naturalBars (e) == 64);
    e.stepsPerChord = 63;
    e.chordLength = 16; // 1008 steps = 63 bars
    CHECK (casal::naturalBars (e) == 63 || casal::naturalBars (e) == 64);
}
