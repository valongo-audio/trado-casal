#pragma once

// The generator (docs/CASAL.md §4 bis, C18): style + seed + a point of the X/Y pad -> a Snapshot. Pure, message thread (like Trado's
// Drummer.*); the audio thread never sees it, only the lanes it writes. Deterministic: the same inputs give the same pattern.
//   The seed chooses the figure from the style's pool. X (density) is a threshold on the figure's Gate weights: a step plays when
//   weight + X >= 100 (the heaviest steps are the fixed hits and always play). Y (Soft to Hard, C59) is intensity and tension together: it
//   scales the velocity of every step (written into the Velocity lane, from the part's Velocity) and acts on the pitch: the strong steps keep
//   the figure's notes; the weak ones become neighbour notes with a chance that grows with Y. Y also scales Prob A/B and switches the passing
//   chord on.
//   A tie is one note (C96, CasalTies.h): X keeps or drops its steps together and Y moves them together, so the attacks come only from
//   the figure's rhythm and X. Y never moves or adds one.
//   It NEVER touches the key (root and scale) or the harmony (the Chord lane, its steps and the steps per chord): only the user does
//: a style has neither.
#include "CasalStyles.h"
#include "CasalTies.h"

namespace casal
{
// Index (into style.variants) of the pattern the seed chooses.
inline int pickStyleFigure (const Style& style, uint32_t seed)
{
    return (int) (hash64 (0, 2, seed) % (uint64_t) std::max (style.numFigures(), 1));
}

// What Generate leaves alone besides the key and the harmony: the cells with a lock (as Randomize and Reset do, C9).
struct GenerateOptions
{
    bool respectLocks = true; // a locked cell of a lane the new figure uses keeps its value
};

// `base` keeps what the style does not decide (root, swing, velocity, channel, locks, controller numbers, harmonize and the rest);
// x and y are 0-100. The result is always valid. At least one Gate step always plays.
inline Snapshot generate (const Snapshot& base, const Style& style, const StyleSources& /*sources: nothing to resolve any more since C57*/, uint32_t seed, int x, int y,
                          const GenerateOptions& options = {})
{
    x = std::clamp (x, 0, 100);
    y = std::clamp (y, 0, 100);
    Snapshot s = base;
    s.seed = seed;

    // Key and harmony stay as `base` has them.
    if (style.rate >= 0)
        s.rate = style.rate;

    // Figure: the lanes, then tension on Prob A/B (only when the figure has a B melody to choose).
    const auto& figure = style.variants[(size_t) pickStyleFigure (style, seed)];
    applyFigure (s, figure);

    // Density: a step plays when weight + X >= 100; the threshold never rises above the heaviest step the figure has.
    const int gateLength = s.length[Gate];
    std::array<int, kMaxSteps> weight {};
    for (int i = 0; i < gateLength; ++i)
        weight[(size_t) i] = figure.hasWeights ? figure.weights[(size_t) i] : defaultStepWeight (s.rate, i);
    // The steps of a tie play or drop together, with the heaviest of their weights: dropping only the first one would move the attack.
    const auto gateTies = tieSets (s, Gate, true);
    std::array<int, kMaxSteps> noteWeight {};
    for (int i = 0; i < gateLength; ++i)
        noteWeight[(size_t) gateTies[(size_t) i]] = std::max (noteWeight[(size_t) gateTies[(size_t) i]], weight[(size_t) i]);
    int heaviest = 0;
    for (int i = 0; i < gateLength; ++i)
        if (s.steps[Gate][(size_t) i] != 0)
            heaviest = std::max (heaviest, weight[(size_t) i]);
    const int threshold = std::min (100 - x, heaviest);
    for (int i = 0; i < gateLength; ++i)
        if (s.steps[Gate][(size_t) i] != 0 && noteWeight[(size_t) gateTies[(size_t) i]] < threshold)
            s.steps[Gate][(size_t) i] = 0;

    // Tension on the pitch: a weak note (not a fixed hit) of Pitch A may become a neighbour note, with a chance of up to 60 % at Y = 100.
    // The cells of a tie move together or not at all. With a lane of another length than the Gate (polyrhythm) there is no step to
    // compare with: only the note of the first cell is kept.
    if (figure.set[PitchA])
    {
        const auto written = s.steps[PitchA];
        const auto pitchTies = tieSets (s, PitchA, true);
        const int length = s.length[PitchA];
        for (int i = 0; i < length; ++i)
        {
            const int note = pitchTies[(size_t) i];
            const auto h = hash64 (note, 3, seed);
            const int move = (h >> 20) & 1 ? 1 : -1;
            if ((int) (h % 100) >= y * 60 / 100)
                continue;
            bool keep = false;
            for (int j = 0; j < length; ++j)
                if (pitchTies[(size_t) j] == note)
                {
                    const int v = written[(size_t) j] + move;
                    keep = keep || (gateLength == length ? weight[(size_t) j] >= 100 : j == 0) || v < laneMin (PitchA) || v > laneMax (PitchA);
                }
            if (! keep)
                s.steps[PitchA][(size_t) i] = (uint8_t) (written[(size_t) i] + move);
        }
    }

    // Tension on Prob A/B (only when the figure has a B melody to choose).
    if (figure.set[PitchB])
    {
        const int tension = style.probLo + (style.probHi - style.probLo) * y / 100; // percent of the figure's own Prob A/B
        if (! figure.set[ProbAB])
            s.length[ProbAB] = figure.length[PitchB];
        for (int i = 0; i < kMaxSteps; ++i)
        {
            const int base100 = figure.set[ProbAB] ? figure.steps[ProbAB][(size_t) i] : 100;
            s.steps[ProbAB][(size_t) i] = (uint8_t) std::clamp ((base100 * tension + 50) / 100, laneMin (ProbAB), laneMax (ProbAB));
        }
    }

    // The dice that run step by step never split a note.
    for (int lane : { (int) ProbAB, (int) Chance, (int) Ratchet })
        keepTies (s, lane);

    // Intensity: the velocity of every step goes from soft (x0.5) to hard (x1.5, clamped), with the part's Velocity as the level (100 =
    // as the figure is written at Y = 50). The figure's own Velocity lane gives the accents; without one the strong steps are a little harder
    // than the weak ones, so there is always some shape. The lane is written (and shown) so the dynamics are visible and editable.
    {
        const int steps = figure.set[Velocity] ? figure.length[Velocity] : gateLength;
        s.length[Velocity] = std::clamp (steps, 1, kMaxSteps);
        s.laneOn[Velocity] = true;
        const double k = (50 + y) / 100.0 * s.velocity / 100.0;
        for (int i = 0; i < kMaxSteps; ++i)
        {
            const int base = figure.set[Velocity] ? figure.steps[Velocity][(size_t) i]
                                                  : weight[(size_t) (i % std::max (gateLength, 1))] >= 100 ? 100 : 90;
            s.steps[Velocity][(size_t) i] = (uint8_t) std::clamp ((int) std::lround (base * k), laneMin (Velocity), laneMax (Velocity));
        }
    }

    // Voice: the figure chose mono or chord; the style adds the voicing, the strum and, from enough tension, the passing chord.
    if (style.voicing >= 0)
        s.voicing = style.voicing;
    if (style.strum >= 0)
        s.strum = style.strum + 1;
    if (style.voiceLeading >= 0)
        s.voiceLeading = style.voiceLeading != 0;
    s.passing = style.passing >= 0 && y >= style.passingFrom ? style.passing + 1 : 0;

    if (options.respectLocks)
        for (int l = 0; l < kLanes; ++l)
            if (s.laneOn[(size_t) l]) // a lane the figure hides plays nothing: its locked cells have nothing to protect
                for (int i = 0; i < kMaxSteps; ++i)
                    if (base.locks[(size_t) l] & (1u << i))
                        s.steps[(size_t) l][(size_t) i] = base.steps[(size_t) l][(size_t) i];
    return s;
}
} // namespace casal
