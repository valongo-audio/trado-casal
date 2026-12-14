#pragma once

// Drummer: writes a DrumPlan into a pattern slot. No JUCE. Message thread only (the live writer of E4 runs there;
// the audio thread only reads the atomics, like with a hand-painted cell).
//
// The cell is the Drummer's in every row that carries a role (Pattern::getRoles, D70) and is not protected; a row without a role is never touched: on = the plan's velocity, the style's chance (100 % without one), Note Repeat (1) and flam (none; D100), no accent, no
// condition, the time offset of the style's feel (E33, D99; 0 without feel, so a Drummer write erases whatever offset was there); off = cell::kDefault. Whatever was there is erased. Protected rows and locked cells (hits made by hand) are never touched. Only cells that differ
// from what is stored are written, so a second call with the same plan writes nothing.

#include "Drummer.h"
#include "Pattern.h"

#include <algorithm>
#include <cstdint>

namespace trado::drummer
{

/** The raw cell the Drummer stores for a plan cell. */
constexpr std::uint32_t cellBits (const PlanCell& c) noexcept
{
    if (! c.on)
        return cell::kDefault;

    const int v = c.velocity < cell::kMinVelocity ? cell::kMinVelocity : (c.velocity > cell::kMaxVelocity ? cell::kMaxVelocity : c.velocity);
    return cell::pack (true, v, c.chance, c.repeat) | (c.flam ? cell::kFlamMask : 0u) | cell::packOffset (c.offsetMs);
}

/** The raw cell a row with these roles gets at `step`: the plan's, or with several roles the stronger of theirs. Off beyond the plan's length. */
inline std::uint32_t cellBits (const DrumPlan& plan, const style::RoleList& roles, int step) noexcept
{
    std::uint32_t bits = cell::kDefault;

    if (step < plan.length)
        for (const int role : roles)
            bits = cell::stronger (bits, cellBits (plan.rows[static_cast<std::size_t> (role)][static_cast<std::size_t> (step)]));

    return bits;
}

/** Writes `plan` into pattern `slot` (the selected one when `slot` < 0) on the steps 0 .. numSteps-1 of that slot; the plan counts
    as off beyond its own length. Each role of the plan goes to the row that carries it. `protectedRows` has bit r set for a grid row that
    must not be touched. Does not change numSteps.
    Returns how many cells were written (those that changed). */
inline int writePlan (Pattern& pattern, const DrumPlan& plan, std::uint32_t protectedRows = 0, int slot = -1)
{
    if (slot < 0)
        slot = pattern.getSelectedPattern();

    if (! isValidPatternSlot (slot))
        return 0;

    const int steps = std::min (pattern.getNumStepsAt (slot), kMaxSteps);
    int written = 0;

    for (int row = 0, numRows = pattern.getNumRows(); row < numRows; ++row)
    {
        const auto& roles = pattern.getRoles (row);

        if (roles.empty() || (protectedRows & (1u << row)) != 0)
            continue;

        for (int step = 0; step < steps; ++step)
        {
            if (pattern.getCellLockedAt (slot, row, step))
                continue;

            const std::uint32_t bits = cellBits (plan, roles, step);

            if (pattern.getRawAt (slot, row, step) != bits)
            {
                pattern.setRawAt (slot, row, step, bits);
                ++written;
            }
        }
    }

    return written;
}

} // namespace trado::drummer
