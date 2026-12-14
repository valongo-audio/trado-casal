#pragma once

// Song parts: add, duplicate, delete and move (swap with a neighbour) a part of the pattern, keeping everything that belongs to a part together: its cells
// and length, its name, its groove with its pattern rate, its Drummer recipe, lock and Fills wheel, and its undo history. Slots 0.. getNumParts()-1 exist, in order; adding or deleting
// shifts the later ones. No JUCE. Message thread only (it allocates names and moves undo histories). The audio thread only sees the cells
// change one by one, like a hand edit; a structure change while the part plays may sound odd for a moment.

#include "DrummerState.h"
#include "Pattern.h"
#include "Undo.h"

#include <algorithm>
#include <utility>

namespace trado::parts
{

/** Moves everything of part `from` onto part `to` (the source is left as it was; the caller clears it when it is a move). */
inline void copyPart (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int from, int to)
{
    if (from == to || ! isValidPatternSlot (from) || ! isValidPatternSlot (to))
        return;

    pattern.copyPattern (from, to);
    pattern.copyCc (from, to);
    pattern.setPatternName (to, pattern.getPatternName (from));
    pattern.setGrooveAt (to, pattern.getGrooveAt (from));
    pattern.setPartBarsAt (to, pattern.getPartBarsAt (from));
    drummerState.recipe (to) = drummerState.recipe (from);
    drummerState.locks[static_cast<std::size_t> (to)] = drummerState.locks[static_cast<std::size_t> (from)];
    drummerState.fills[static_cast<std::size_t> (to)] = drummerState.fills[static_cast<std::size_t> (from)];
    drummerState.copyUnmapped (from, to);
    stacks[static_cast<std::size_t> (to)] = std::move (stacks[static_cast<std::size_t> (from)]);
}

/** A part with nothing in it: empty cells, 16 steps, no name, the default groove, no recipe (a manual part), no lock, wheel 0, no history. */
inline void blankPart (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int slot)
{
    if (! isValidPatternSlot (slot))
        return;

    pattern.clearPattern (slot);
    pattern.clearCcAt (slot);
    pattern.setNumStepsAt (slot, kDefaultSteps);
    pattern.setPatternName (slot, {});
    pattern.setGrooveAt (slot, groove::Settings {});
    pattern.setPartBarsAt (slot, 0);
    drummerState.recipe (slot) = {};
    drummerState.locks[static_cast<std::size_t> (slot)] = 0;
    drummerState.fills[static_cast<std::size_t> (slot)] = 0.0;
    drummerState.blankUnmapped (slot);
    stacks[static_cast<std::size_t> (slot)].clear();
}

inline bool canAdd (const Pattern& pattern) noexcept { return pattern.getNumParts() < kNumPatterns; }
inline bool canRemove (const Pattern& pattern) noexcept { return pattern.getNumParts() > 1; }

/** Opens an empty slot right after `after` (the later parts move up by one) and returns it, or -1 when all kNumPatterns exist. The
    new part is not selected. It is empty and manual, but it takes the GROOVE of the part before it (of the one after it when it is the
    first): a song usually keeps one feel, so a new section starts with its neighbour's (D84). */
inline int insertBlankAfter (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int after)
{
    if (! canAdd (pattern))
        return -1;

    const int count = pattern.getNumParts();
    const int at = std::min (std::max (after, -1), count - 1) + 1;

    for (int slot = count; slot > at; --slot)
        copyPart (pattern, drummerState, stacks, slot - 1, slot);

    blankPart (pattern, drummerState, stacks, at);
    pattern.setGrooveAt (at, pattern.getGrooveAt (at > 0 ? at - 1 : at + 1));
    pattern.setNumParts (count + 1);
    return at;
}

/** A copy of part `slot` right after it (cells with their cell locks, length, name, groove, recipe, lock and wheel; not the history). Returns the copy's slot or -1. */
inline int duplicate (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int slot)
{
    if (! isValidPatternSlot (slot) || slot >= pattern.getNumParts())
        return -1;

    const int copy = insertBlankAfter (pattern, drummerState, stacks, slot);

    if (copy < 0)
        return -1;

    pattern.copyPattern (slot, copy);
    pattern.copyCc (slot, copy);
    pattern.setPatternName (copy, pattern.getPatternName (slot));
    pattern.setGrooveAt (copy, pattern.getGrooveAt (slot));
    pattern.setPartBarsAt (copy, pattern.getPartBarsAt (slot));
    drummerState.recipe (copy) = drummerState.recipe (slot);
    drummerState.locks[static_cast<std::size_t> (copy)] = drummerState.locks[static_cast<std::size_t> (slot)];
    drummerState.fills[static_cast<std::size_t> (copy)] = drummerState.fills[static_cast<std::size_t> (slot)];
    drummerState.copyUnmapped (slot, copy);
    return copy;
}

/** Deletes part `slot` (the later ones move down by one). Returns false when it is the only part or does not exist. The caller fixes the selection. */
inline bool remove (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int slot)
{
    const int count = pattern.getNumParts();

    if (! canRemove (pattern) || slot < 0 || slot >= count)
        return false;

    for (int s = slot; s < count - 1; ++s)
        copyPart (pattern, drummerState, stacks, s + 1, s);

    blankPart (pattern, drummerState, stacks, count - 1);
    pattern.setNumParts (count - 1);
    return true;
}

/** Swaps parts `a` and `b` whole: cells with their cell locks, length, name, groove, Drummer recipe, lock and Fills wheel, and undo history.
    Both must exist (0 .. getNumParts()-1) and differ; returns false and changes nothing otherwise. Not undoable (like adding and deleting a
    part). The caller moves the selection with the part (followSwap). The groove carries the part's pattern rate (E31.10), so it moves too. */
inline bool swap (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int a, int b)
{
    const int count = pattern.getNumParts();

    if (a == b || a < 0 || b < 0 || a >= count || b >= count)
        return false;

    for (int v = 0; v < kMaxRows; ++v) // every reserved row, like copyPattern: a row past getNumRows() keeps its cells with its part
        for (int s = 0; s < kMaxSteps; ++s)
        {
            const auto bits = pattern.getRawAt (a, v, s);
            pattern.setRawAt (a, v, s, pattern.getRawAt (b, v, s));
            pattern.setRawAt (b, v, s, bits);
        }

    const int steps = pattern.getNumStepsAt (a);
    pattern.setNumStepsAt (a, pattern.getNumStepsAt (b));
    pattern.setNumStepsAt (b, steps);
    pattern.swapCc (a, b);

    auto name = pattern.getPatternName (a);
    pattern.setPatternName (a, pattern.getPatternName (b));
    pattern.setPatternName (b, std::move (name));

    const auto grooveA = pattern.getGrooveAt (a);
    pattern.setGrooveAt (a, pattern.getGrooveAt (b));
    pattern.setGrooveAt (b, grooveA);

    const int barsA = pattern.getPartBarsAt (a); // Song mode's bars  go with the part
    pattern.setPartBarsAt (a, pattern.getPartBarsAt (b));
    pattern.setPartBarsAt (b, barsA);

    const auto ia = static_cast<std::size_t> (a), ib = static_cast<std::size_t> (b);
    std::swap (drummerState.recipes[ia], drummerState.recipes[ib]);
    std::swap (drummerState.locks[ia], drummerState.locks[ib]);
    std::swap (drummerState.fills[ia], drummerState.fills[ib]);
    drummerState.swapUnmapped (a, b);
    std::swap (stacks[ia], stacks[ib]);
    return true;
}

/** Where a selected (or playing) slot goes after swap (a, b): it follows its part. */
constexpr int followSwap (int slot, int a, int b) noexcept { return slot == a ? b : (slot == b ? a : slot); }

/** Move earlier / later: swaps part `slot` with its neighbour `slot + direction` (direction -1 or +1). Returns the part's new slot, or
    -1 when there is no such neighbour (the first part cannot go earlier, the last one later) or `direction` is not -1 or +1. With 32 slots
    there is no need for a free one. */
inline int move (Pattern& pattern, drummer::DrummerState& drummerState, undo::SectionStacks& stacks, int slot, int direction)
{
    if (direction != -1 && direction != 1)
        return -1;

    const int to = slot + direction;
    return swap (pattern, drummerState, stacks, slot, to) ? to : -1;
}

inline bool canMove (const Pattern& pattern, int slot, int direction) noexcept
{
    const int to = slot + direction;
    return (direction == -1 || direction == 1) && slot >= 0 && slot < pattern.getNumParts() && to >= 0 && to < pattern.getNumParts();
}

/** True when some existing part (0 .. getNumParts()-1) has a groove other than part `slot`'s: what "Apply to all parts" would change. */
inline bool grooveDiffers (const Pattern& pattern, int slot) noexcept
{
    const auto g = pattern.getGrooveAt (slot);

    for (int s = 0; s < pattern.getNumParts(); ++s)
        if (pattern.getGrooveAt (s) != g)
            return true;

    return false;
}

/** "Apply to all parts" (the Groove panel, D81, D84): every existing part takes the groove of part `slot`, its pattern rate included. The parts past getNumParts() keep
    the default (a new part takes its neighbour's anyway). Not undoable, like the Groove panel. Returns how many parts changed. */
inline int applyGrooveToAll (Pattern& pattern, int slot) noexcept
{
    if (! isValidPatternSlot (slot))
        return 0;

    const auto g = pattern.getGrooveAt (slot);
    int changed = 0;

    for (int s = 0; s < pattern.getNumParts(); ++s)
        if (pattern.getGrooveAt (s) != g)
        {
            pattern.setGrooveAt (s, g);
            ++changed;
        }

    return changed;
}

} // namespace trado::parts
