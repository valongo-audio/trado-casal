#pragma once

// A fresh instance starts with one generated factory style in Part mode.
#include "DrummerLive.h"
#include "DrummerGroove.h"
#include "Library.h"
#include "SongStyles.h"

namespace trado::drummer
{
inline constexpr const char* kStarterStyle = "synthpop-horizon-115";

inline bool writeStarterStyle (Pattern& pattern, DrummerState& state)
{
    const auto* entry = style::factoryLibrary().find (kStarterStyle);
    if (entry == nullptr)
        return false;
    auto& recipe = state.recipe (0);
    live::chooseStyle (recipe, entry->style);
    recipe.style = songstyles::adopt (state, *entry);
    recipe.complexity = 0.55;
    recipe.intensity = 0.60;
    live::applyStyleChoke (pattern, entry->style);
    stylegroove::applyGiven (pattern, entry->style);
    const auto protectedRows = live::protectedRows (pattern, 0, state);
    const auto plan = generate (entry->style, live::controlsFrom (state, 0), recipe.seed,
                                live::guidesFrom (pattern, 0, protectedRows), pattern.getNumStepsAt (0),
                                live::contextFrom (pattern, 0));
    writePlan (pattern, plan, protectedRows, 0);
    pattern.setNumParts (1);
    pattern.setSelectedPattern (0);
    pattern.setSongMode (false);
    return true;
}
} // namespace trado::drummer
