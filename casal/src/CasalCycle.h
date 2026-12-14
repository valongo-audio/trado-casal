#pragma once

// Help with the offset between lanes (docs/CASAL.md §4 bis, C22): every lane has its own length, so the pattern only repeats exactly
// when all of them (and the chord lane) line up again. These pure functions say when, for the UI to show it. No state, no allocation.
#include "CasalLaneIndex.h"
#include "CasalPattern.h"

#include <cmath>
#include <numeric>

namespace casal
{
inline constexpr long long kCycleCap = 1LL << 30; // "practically never": the answer saturates here instead of overflowing

// Least common multiple of two step counts, saturating at kCycleCap.
inline long long lcmSteps (long long a, long long b)
{
    if (a <= 0 || b <= 0)
        return std::max (a, b);
    const long long g = std::gcd (a, b);
    const long long q = a / g;
    return q > kCycleCap / b ? kCycleCap : std::min (q * b, kCycleCap);
}

// Steps of the chord lane's own cycle (the sum of its chords' steps, C31).
inline long long chordCycleSteps (const Snapshot& s)
{
    long long total = 0;
    for (int i = 0; i < s.chordLength; ++i)
        total += s.chordSteps[(size_t) i] > 0 ? s.chordSteps[(size_t) i] : s.stepsPerChord;
    return total;
}

// Steps after which the visible lanes and the chord lane are all back at their first step together.
inline long long cycleSteps (const Snapshot& s)
{
    long long c = chordCycleSteps (s);
    for (int l = 0; l < kLanes; ++l)
        if (s.laneOn[(size_t) l])
            c = lcmSteps (c, laneRepeatSteps (s.length[(size_t) l], s.direction[(size_t) l], s.rateShift[(size_t) l])); // a random lane never repeats and does not count
    return c;
}

// The same cycle in bars (of `beatsPerBar` quarter notes at the pattern's rate).
inline double cycleBars (const Snapshot& s, int beatsPerBar = 4)
{
    return (double) cycleSteps (s) / (stepsPerBeat (s.rate) * std::max (beatsPerBar, 1));
}

// Steps after which two lanes are at their first step together again (a lane index, or -1 for the chord lane).
inline long long realignSteps (const Snapshot& s, int laneA, int laneB)
{
    const auto length = [&] (int l) { return l < 0 ? chordCycleSteps (s) : laneRepeatSteps (s.length[(size_t) l], s.direction[(size_t) l], s.rateShift[(size_t) l]); };
    return lcmSteps (length (laneA), length (laneB));
}

// Length of the chord lane's own cycle in quarter notes (beats) at the pattern's rate.
inline double chordCycleBeats (const Snapshot& s) noexcept
{
    const double spb = stepsPerBeat (s.rate);
    return spb > 0.0 ? (double) chordCycleSteps (s) / spb : 0.0;
}

// How many bars a part lasts in the song: the chord lane's cycle rounded up to whole bars, 1 to 64. Until a part has a field of
// its own for it  this is its natural length, the number its block shows in the song bar.
inline int naturalBars (const Snapshot& s, int beatsPerBar = 4)
{
    const double bars = chordCycleBeats (s) / (double) std::max (beatsPerBar, 1);
    return std::clamp ((int) std::ceil (bars - 1e-6), 1, 64);
}

// Whether the host's loop length is NOT a positive integer multiple of the chord cycle.
struct LoopChordMismatch
{
    bool active = false;
    double loopBars = 0.0;
    double chordBars = 0.0;
};

inline LoopChordMismatch hostLoopMismatch (const Snapshot& s, bool looping, double loopBeats, double beatsPerBar) noexcept
{
    constexpr double kEps = 1e-3;
    if (! looping || ! std::isfinite (loopBeats) || loopBeats <= 0.01 || ! std::isfinite (beatsPerBar) || beatsPerBar <= 0.0)
        return {};
    const double chords = chordCycleBeats (s);
    if (chords <= 0.01)
        return {};
    const double ratio = loopBeats / chords;
    const double nearest = std::round (ratio);
    if (nearest >= 1.0 && std::abs (ratio - nearest) <= kEps)
        return {};
    return { true, loopBeats / beatsPerBar, chords / beatsPerBar };
}
} // namespace casal
