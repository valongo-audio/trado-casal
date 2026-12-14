#pragma once

// Tied cells: a Hold (or a Slide) makes one note out of several steps, so whatever writes a pattern must treat the cells behind
// that note as one. Otherwise a pitch changed in the middle of a tie sounds as a new attack, off the rhythm the style wrote. The engine
// is not concerned: what is drawn by hand plays as drawn. Pure, message thread.
#include "CasalLaneIndex.h"

namespace casal
{
// Steps walked to find which cells tie: enough for any mix of lane lengths that repeats within 128 bars of 32 steps.
inline constexpr int kTieHorizon = 4096;

// For every cell of a lane, the lowest cell of its tie set: a cell on its own is its own.
using TieSets = std::array<int, kMaxSteps>;

// The tie sets of `lane`: two of its cells share one when a note that is tied from a step to the next reads them. `slides` counts the
// Slide lane as a tie too.
inline TieSets tieSets (const Snapshot& s, int lane, bool slides)
{
    TieSets root {};
    for (int i = 0; i < kMaxSteps; ++i)
        root[(size_t) i] = i;
    const auto find = [&root] (int i)
    {
        while (root[(size_t) i] != i)
            i = root[(size_t) i];
        return i;
    };
    const auto cellOf = [&s] (int l, long long k)
    {
        return laneStepIndex (s.length[(size_t) l], s.direction[(size_t) l], s.rotation[(size_t) l], s.rateShift[(size_t) l], k, l, s.seed);
    };
    const auto valueAt = [&s, &cellOf] (int l, long long k)
    {
        return s.laneOn[(size_t) l] ? (int) s.steps[(size_t) l][(size_t) cellOf (l, k)] : laneNeutral (l);
    };
    const bool glides = slides && s.voiceMode == VoiceMono;

    for (long long k = 0; k < kTieHorizon; ++k)
        if (valueAt (Gate, k) != 0 && valueAt (Gate, k + 1) != 0 && (valueAt (Hold, k) != 0 || (glides && valueAt (Slide, k) != 0)))
        {
            const int a = find (cellOf (lane, k)), b = find (cellOf (lane, k + 1));
            root[(size_t) std::max (a, b)] = std::min (a, b);
        }

    for (int i = 0; i < kMaxSteps; ++i)
        root[(size_t) i] = find (i);
    return root;
}

inline int tieSetSize (const TieSets& sets, int length, int set)
{
    int n = 0;
    for (int i = 0; i < length; ++i)
        n += sets[(size_t) i] == set;
    return n;
}

// The lanes that would add or move an attack if their cells differed inside a tie.
inline constexpr bool mustAgreeInTies (int lane)
{
    return lane == PitchA || lane == PitchB || lane == Octave || lane == Transpose || lane == ProbAB || lane == Chance || lane == Ratchet;
}

// Makes the unlocked cells of `lane` agree inside every Hold (not Slide: it ties two different notes on purpose). Pitch, Octave and
// Transpose take the value of the set's first locked cell, or of its first cell; Prob A/B, Chance and Ratchet, which decide each step on
// its own, take the value that never splits a note.
inline void keepTies (Snapshot& s, int lane)
{
    if (! mustAgreeInTies (lane) || ! s.laneOn[(size_t) lane])
        return;
    const auto sets = tieSets (s, lane, false);
    const int length = s.length[(size_t) lane];
    const auto locked = [&s, lane] (int i) { return (s.locks[(size_t) lane] & (1u << i)) != 0; };

    for (int set = 0; set < length; ++set)
    {
        if (sets[(size_t) set] != set || tieSetSize (sets, length, set) < 2)
            continue;
        int source = set;
        for (int i = length - 1; i >= 0; --i)
            if (sets[(size_t) i] == set && locked (i))
                source = i;
        const int value = lane == ProbAB ? 0 : lane == Chance ? 100 : lane == Ratchet ? 1 : s.steps[(size_t) lane][(size_t) source];
        for (int i = 0; i < length; ++i)
            if (sets[(size_t) i] == set && ! locked (i))
                s.steps[(size_t) lane][(size_t) i] = (uint8_t) value;
    }
}

// After a die rewrote `rolled` (UI thread): rolling the Gate or Hold changes which cells tie, so every lane is checked; rolling any other
// lane only touches that one, and what the user drew in the rest stays.
inline void keepTiesAfterRoll (Pattern& p, int rolled)
{
    auto s = p.playedSnapshot(); // glides tie only in the voice that is heard
    const auto before = s.steps;
    for (int l = 0; l < kLanes; ++l)
        if (l == rolled || rolled == Gate || rolled == Hold)
            keepTies (s, l);
    for (int l = 0; l < kLanes; ++l)
        for (int i = 0; i < kMaxSteps; ++i)
            if (s.steps[(size_t) l][(size_t) i] != before[(size_t) l][(size_t) i])
                p.setStep (l, i, s.steps[(size_t) l][(size_t) i]);
}
} // namespace casal
