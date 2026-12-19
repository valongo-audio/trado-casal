#pragma once

// What a new instance starts with: a factory style written into the first part by the Drummer, so Play sounds at once (as Casal's demo
// melody). Only createPluginFilter() calls it: a saved project's state replaces it, and New song stays empty. Message thread only.

#include "DrummerGroove.h"
#include "DrummerLive.h"
#include "DrummerState.h"
#include "DrummerWrite.h"
#include "Library.h"
#include "Pattern.h"
#include "SongStyles.h"

namespace trado::drummer
{

inline constexpr const char* kStarterStyle = "pop";

/** Chooses the starter style in part 1 as the Drummer panel would: the style is copied into the song, the pad and pieces take its start,
    its choke groups and groove are set and the cells are written. False (nothing changed) if the factory does not have the style. */
inline bool writeStarterStyle (Pattern& pattern, DrummerState& state)
{
    const auto* entry = style::factoryLibrary().find (kStarterStyle);

    if (entry == nullptr)
        return false;

    constexpr int slot = 0;
    const auto& st = entry->style;
    const auto key = songstyles::adopt (state, *entry);
    auto& recipe = state.recipe (slot);
    live::chooseStyle (recipe, st);
    recipe.style = key;
    live::applyStyleChoke (pattern, st);
    stylegroove::applyGiven (pattern, st);

    const auto rows = live::protectedRows (pattern, slot, state);
    const auto plan = generate (st, live::controlsFrom (state, slot), recipe.seed, live::guidesFrom (pattern, slot, rows),
                                pattern.getNumStepsAt (slot), live::contextFrom (pattern, slot));
    writePlan (pattern, plan, rows, slot);
    return true;
}

} // namespace trado::drummer
