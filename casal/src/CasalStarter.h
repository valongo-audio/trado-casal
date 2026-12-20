#pragma once

// Starter style for a fresh Casal plugin instance (C146, mirrors Source/DrummerStarter.h in Trado):
// applies factory style "pop-piano-blocks" in part 1 so Compose opens ready to play with an active recipe.
// Only createPluginFilter() (and UI snapshot tools) call it; saved project states replace it and New song clears it.
// Message thread only.
#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalPattern.h"

namespace casal::starter
{
inline constexpr const char* kStarterStyle = "pop-piano-blocks";
inline constexpr uint32_t kStarterSeed = 1;
inline constexpr int kStarterX = 50;
inline constexpr int kStarterY = 50;

/** Applies the starter style to part 1 of `bank` using `lib` (on top of Pattern::newSongSnapshot(), preserving channel).
    Returns false (nothing changed) if the library does not contain kStarterStyle. */
inline bool writeStarterStyle (PatternBank& bank, const Library& lib)
{
    const int styleIdx = lib.styles.names.indexOf (kStarterStyle);
    if (styleIdx < 0 || styleIdx >= lib.styles.size())
        return false;

    const auto& style = lib.styles.items[(size_t) styleIdx];
    auto s = Pattern::newSongSnapshot();
    s.channel = bank.slot (0).getChannel();
    s = generate (s, style, lib.sources(), kStarterSeed, kStarterX, kStarterY);
    applySuggested (s, style);

    bank.slot (0).load (s);
    bank.setRecipe (0, makeRecipe (kStarterStyle, kStarterSeed, kStarterX, kStarterY));
    return true;
}

/** True while the bank still holds the untouched starter state (ignoring instance MIDI channel changes). */
inline bool isUntouchedStarter (const BankSnapshot& now, const BankSnapshot& baseline)
{
    if (! now.link.track.empty())
        return false;

    auto adjusted = baseline;
    for (int i = 0; i < kPatterns; ++i)
        adjusted.patterns[(size_t) i].channel = now.patterns[(size_t) i].channel;

    return sameWork (now, adjusted) && now.recipes == adjusted.recipes;
}
} // namespace casal::starter
