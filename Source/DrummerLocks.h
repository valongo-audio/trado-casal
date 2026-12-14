#pragma once

// Drummer locks and guides. No JUCE; message thread only.
//
// - Masks are over grid rows (bit r = row r), and only over the rows that carry a role (Pattern::getRole, D70): the Drummer ignores the others.
// - A row is PROTECTED in a section (pattern slot) if it has the Drummer lock of that section (DrummerState::locks, saved with the
//   project, not part of undo) or the Generate lock (Pattern::getLocked, shared by every part).
// - A protected row WITH hits in the section is a guide (the generator plays around it, §5.6); a protected row WITHOUT hits is a decided
//   silence: it is not touched and is not a guide. The other rows are rewritten by the next gesture (the dice included).
// - In the Drummer view, editing a row's cells by hand in the grid gives it the Drummer lock of the section it was edited in. In the
//   Sequencer view no lock is ever set automatically.

#include "DrummerState.h"
#include "Pattern.h"

#include <cstdint>
#include <string>

namespace trado::drummer::locks
{

/** Rows with a role and the Generate lock (shared by every part). */
inline std::uint32_t generateLockedRows (const Pattern& pattern) noexcept
{
    std::uint32_t mask = 0;

    for (int row = 0, n = pattern.getNumRows(); row < n; ++row)
        if (pattern.getLocked (row))
            mask |= 1u << row;

    return mask & pattern.getRoleRows();
}

/** The Drummer lock of section `slot` (0 for an invalid slot). */
inline std::uint32_t drummerLockedRows (const DrummerState& state, int slot) noexcept
{
    return isValidPatternSlot (slot) ? state.locks[static_cast<std::size_t> (slot)] & DrummerState::kAllRows : 0u;
}

/** The rows the Drummer must not touch in section `slot`: its Drummer lock or the Generate lock (of the rows it plays). */
inline std::uint32_t protectedRows (const Pattern& pattern, int slot, const DrummerState& state) noexcept
{
    return (generateLockedRows (pattern) | drummerLockedRows (state, slot)) & pattern.getRoleRows();
}

/** Rows with a role and at least one hit in the first numSteps of section `slot` (the phrase the Drummer writes). */
inline std::uint32_t rowsWithHits (const Pattern& pattern, int slot) noexcept
{
    std::uint32_t mask = 0;
    const int length = pattern.getNumStepsAt (slot);

    for (int row = 0, n = pattern.getNumRows(); row < n; ++row)
    {
        if (pattern.getRole (row) == Pattern::kNoRole)
            continue;

        for (int step = 0; step < length && step < kMaxSteps; ++step)
            if ((pattern.getRawAt (slot, row, step) & cell::kOnBit) != 0)
            {
                mask |= 1u << row;
                break;
            }
    }

    return mask;
}

/** What the next gesture does with each row of a section. The four masks split the rows the Drummer plays: guides | silences = protected. */
struct RowPlan
{
    std::uint32_t protectedRows = 0;  // not written
    std::uint32_t guides = 0;         // protected with hits: the generator plays around them
    std::uint32_t silences = 0;       // protected without hits: a decided silence (not a guide)
    std::uint32_t rewritten = 0;      // not protected: the next gesture rewrites them
};

/** The plan of rows from the protected rows and the rows with hits (pure masks); `playedRows` are the rows the Drummer plays. */
constexpr RowPlan planRows (std::uint32_t protectedMask, std::uint32_t hitsMask, std::uint32_t playedRows = DrummerState::kAllRows) noexcept
{
    RowPlan p;
    p.protectedRows = protectedMask & playedRows;
    p.guides = p.protectedRows & hitsMask;
    p.silences = p.protectedRows & ~hitsMask;
    p.rewritten = playedRows & ~p.protectedRows;
    return p;
}

/** The plan of rows of section `slot` as the pattern and the Drummer state are now. */
inline RowPlan planRows (const Pattern& pattern, int slot, const DrummerState& state) noexcept
{
    return planRows (protectedRows (pattern, slot, state), rowsWithHits (pattern, slot), pattern.getRoleRows());
}

/** Automatic lock (§3.5): a hand edit that changed the cells of `editedRows` in section `slot` locks those rows for the Drummer in that
    section, but only in the Drummer view. Returns the rows that were not locked before (0 when nothing changes). */
inline std::uint32_t autoLock (DrummerState& state, int slot, std::uint32_t editedRows, bool drummerView) noexcept
{
    if (! drummerView || ! isValidPatternSlot (slot))
        return 0;

    auto& mask = state.locks[static_cast<std::size_t> (slot)];
    const auto added = editedRows & DrummerState::kAllRows & ~mask;
    mask |= added;
    return added;
}

/** A click on a row's lock: toggles the Drummer lock of that row in section `slot`. Returns the new value. */
inline bool toggleLock (DrummerState& state, int slot, int row) noexcept
{
    const bool locked = ! state.isLocked (slot, row);
    state.setLocked (slot, row, locked);
    return state.isLocked (slot, row);
}

/** Number of rows in a mask. */
constexpr int countRows (std::uint32_t mask) noexcept
{
    int n = 0;

    for (int row = 0; row < kMaxRows; ++row)
        n += (mask >> row) & 1u ? 1 : 0;

    return n;
}

/** The grid label of a row: the pattern's (its name, or "Row n"), and without a pattern the voice table's for the rows of a new instance. */
inline std::string rowLabel (int row, const Pattern* pattern = nullptr)
{
    if (pattern != nullptr)
        return pattern->getRowLabel (row);

    return row >= 0 && row < kDefaultRows ? kVoices[static_cast<std::size_t> (row)].label : "Row " + std::to_string (row + 1);
}

/** The grid labels of the rows of `mask`, in row order, separated by ", " (at most `maxNames`, then "+n"). */
inline std::string rowNames (std::uint32_t mask, int maxNames = kMaxRows, const Pattern* pattern = nullptr)
{
    std::string out;
    int shown = 0, rest = 0;

    for (int row = 0; row < kMaxRows; ++row)
    {
        if (((mask >> row) & 1u) == 0)
            continue;

        if (shown >= maxNames)
        {
            ++rest;
            continue;
        }

        if (! out.empty())
            out += ", ";

        out += rowLabel (row, pattern);
        ++shown;
    }

    if (rest > 0)
        out += " +" + std::to_string (rest);

    return out;
}

/** What the panel says about the next gesture (§3.5: "which tracks will be regenerated"). */
inline std::string summary (const RowPlan& p, const Pattern* pattern = nullptr)
{
    if (p.protectedRows == 0)
        return "Next gesture rewrites every track";

    if (p.rewritten == 0)
        return "Every track is locked: the Drummer writes nothing";

    return "Rewrites " + std::to_string (countRows (p.rewritten)) + " \xc2\xb7 keeps " + rowNames (p.protectedRows, 4, pattern);
}

} // namespace trado::drummer::locks
