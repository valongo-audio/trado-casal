#pragma once

// Growing the pattern length from the UI (decision 53): the revealed steps [oldN, newN) of each track start as a cyclic copy of
// [0, oldN) when they are completely empty. Message thread only (writes cells with setRawAt). No JUCE, no allocation.

#include "Pattern.h"

namespace trado::stepsextend
{

/** Fills, in `slot`, every track whose steps [oldN, newN) are all cell::kDefault with the cells of [0, oldN) repeated cyclically
    (step oldN + k = step k % oldN, whole cell). Tracks with anything in that range are left alone, locked tracks are not exempt.
    Does nothing unless 0 < oldN < newN <= kMaxSteps. Returns how many tracks were filled. The caller wraps it in one undo edit. */
inline int extend (Pattern& pattern, int slot, int oldN, int newN) noexcept
{
    if (! isValidPatternSlot (slot) || oldN <= 0 || newN <= oldN || newN > kMaxSteps)
        return 0;

    int filled = 0;

    for (int v = 0, numRows = pattern.getNumRows(); v < numRows; ++v)
    {
        bool empty = true;

        for (int s = oldN; s < newN && empty; ++s)
            empty = pattern.getRawAt (slot, v, s) == cell::kDefault;

        if (! empty)
            continue;

        for (int s = oldN; s < newN; ++s)
            pattern.setRawAt (slot, v, s, pattern.getRawAt (slot, v, (s - oldN) % oldN));

        ++filled;
    }

    return filled;
}

} // namespace trado::stepsextend
