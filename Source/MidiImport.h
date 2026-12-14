#pragma once

// Importing a.mid into a part. The logic is pure (no JUCE): notes in quarter-note positions -> a 1/16 grid of velocities ->
// the cells of a part. Reading the file lives in MidiImport.cpp. Message thread only (it allocates and writes the cells one by one).

#include "DrumMap.h"
#include "Pattern.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace trado::midiimport
{

/** A note on of the file: `beats` = position in quarter notes from the start, `note` and `velocity` as in the file. */
struct Note
{
    double beats = 0.0;
    int note = 0;
    int velocity = 100;
};

/** The notes quantised to the 1/16 grid and mapped to the tracks. */
struct Grid
{
    int numSteps = kDefaultSteps; // 16, 32 or 64
    std::array<std::array<std::uint8_t, kMaxSteps>, kMaxRows> velocity {}; // 0 = no hit

    int hits = 0;       // cells that got a hit
    int unmapped = 0;   // notes that no row plays (their note is not in the note map, nor the General MIDI note of a piece that has a row)
    int truncated = 0;  // notes past the 64th step
    int merged = 0;     // notes that fell on a cell already taken (the louder one stays)
};

/** The row a note plays: the first active row whose current note equals it, else the row that carries the piece (role) of that General MIDI note;
    -1 when there is none. */
inline int rowForNote (const Pattern& pattern, int note) noexcept
{
    for (int v = 0, n = pattern.getNumRows(); v < n; ++v)
        if (pattern.getNote (v) == note)
            return v;

    const int voice = voiceIndexForNote (note);
    return voice < 0 ? -1 : pattern.getRowOfRole (static_cast<int> (style::roleOfRow (voice)));
}

/** Quantises `notes` to sixteenths (nearest step) and maps them with rowForNote. The length of the part is the file's length in whole bars
    (`lengthBeats`, 0 = unknown) or, when that is shorter than the last note, the bars that hold the last note; 16, 32 or 64 steps (more than
    4 bars are cut: `truncated`). Pure and deterministic. */
inline Grid quantise (const Pattern& pattern, const std::vector<Note>& notes, double lengthBeats)
{
    Grid grid;
    int lastStep = -1;

    for (const auto& n : notes)
    {
        const int row = rowForNote (pattern, n.note);

        if (row < 0)
        {
            ++grid.unmapped;
            continue;
        }

        const double raw = n.beats * 4.0; // sixteenths, unrounded; a malformed file can make this huge

        if (raw >= 1.0e6)
        {
            ++grid.truncated;
            continue;
        }

        const double base = std::floor (raw < 0.0 ? 0.0 : raw);
        const double frac = (raw < 0.0 ? 0.0 : raw) - base;

        // Round to the nearest sixteenth, ties DOWN rather than up: a note exactly half a step past its step is either the
        // second note of a Note Repeat 2 (ARQUITECTURA §3.2) or a step delayed a full half-step by swing 75 (Scheduler.h,
        // swingPpq), and both belong to that earlier step, not to a new one past it.
        constexpr double kTieEpsilon = 1e-6; // absorbs the float error of beats = ticks / ppq
        int step = static_cast<int> (base) + (frac > 0.5 + kTieEpsilon ? 1 : 0);

        // A note that rounds past a step this row already has a hit on (one beyond a tie, e.g. the third note of a Note
        // Repeat 3 at +2/3) is a later subdivision of that step, not a new hit one step later: fold it back instead of
        // inventing a step. This does not reconstruct Note Repeat (the step comes back as Repeat 1): it only stops the
        // extra subnotes from becoming hits of their own.
        if (step > 0 && step - 1 < kMaxSteps && frac > 0.5 + kTieEpsilon
            && grid.velocity[static_cast<std::size_t> (row)][static_cast<std::size_t> (step - 1)] != 0)
            --step;

        // A note that rounds to exactly the end of a file with a declared length (lengthBeats > 0) is a pickup that wrapped
        // from the end of the loop back to its start, not a reason to grow the part past that length (finding 5: a note at
        // 3.9 beats in a 1-bar file would otherwise round to step 16, the first step of a second bar it does not have).
        if (lengthBeats > 0.0)
        {
            const auto declaredSteps = static_cast<int> (std::lround (lengthBeats * 4.0));

            if (declaredSteps > 0 && step == declaredSteps)
                step = 0;
        }

        if (step >= kMaxSteps)
        {
            ++grid.truncated;
            continue;
        }

        auto& cell = grid.velocity[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
        const auto velocity = static_cast<std::uint8_t> (n.velocity < 1 ? 1 : (n.velocity > 127 ? 127 : n.velocity));

        if (cell != 0)
            ++grid.merged;
        else
            ++grid.hits;

        if (velocity > cell)
            cell = velocity;

        lastStep = lastStep < step ? step : lastStep;
    }

    // Whole bars of 16 steps: the file's length, or the bars holding the last note if the file says less.
    int bars = lengthBeats > 0.0 ? static_cast<int>((lengthBeats / 4.0) - 1.0e-3) + 1 : 1;
    const int barsForNotes = lastStep < 0 ? 1 : lastStep / 16 + 1;
    bars = bars < barsForNotes ? barsForNotes : bars;
    grid.numSteps = bars <= 1 ? 16 : (bars == 2 ? 32 : 64);
    return grid;
}

/** Replaces the whole part `slot`: its length, and every cell (a hit with the file's velocity, chance 100 %, Note Repeat 1, no accent, condition
    or flam, and no cell lock: the part holds what the file holds). Returns how many hits it wrote. */
inline int write (Pattern& pattern, const Grid& grid, int slot)
{
    if (! isValidPatternSlot (slot))
        return 0;

    pattern.clearPattern (slot);
    pattern.setNumStepsAt (slot, grid.numSteps);
    int written = 0;

    for (int row = 0, numRows = pattern.getNumRows(); row < numRows; ++row)
        for (int step = 0; step < grid.numSteps; ++step)
        {
            const auto v = grid.velocity[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];

            if (v != 0)
            {
                pattern.setRawAt (slot, row, step, cell::pack (true, v, cell::kDefaultChance, cell::kDefaultRepeat));
                ++written;
            }
        }

    return written;
}

} // namespace trado::midiimport
