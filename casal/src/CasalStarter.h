#pragma once

// A fresh instance starts with one generated factory style in Part mode.
#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalStyles.h"

namespace casal::starter
{
inline constexpr const char* kStarterStyle = "horizon-synth-pulse";
inline constexpr uint32_t kStarterSeed = 1;
inline constexpr int kStarterX = 55;
inline constexpr int kStarterY = 60;

inline bool writeStarterStyle (PatternBank& bank, const Library& lib)
{
    const int index = lib.styles.names.indexOf (kStarterStyle);
    if (index < 0)
        return false;
    auto snap = Pattern::newSongSnapshot();
    snap.channel = bank.slot (0).getChannel();
    const auto& style = lib.styles.items[(size_t) index];
    snap = generate (snap, style, lib.sources(), kStarterSeed, kStarterX, kStarterY);
    applySuggested (snap, style);
    snap.laneOn[(size_t) Cc1] = true;
    snap.laneOn[(size_t) Cc2] = true;
    snap.ccNumber[0] = 1;
    snap.ccNumber[1] = 74;
    bank.slot (0).load (snap);
    bank.setRecipe (0, makeRecipe (kStarterStyle, kStarterSeed, kStarterX, kStarterY));
    bank.setSongMode (false);
    return true;
}

/** True while the bank still holds the untouched starter state (ignoring instance MIDI channel changes). */
inline bool isUntouchedStarter (const BankSnapshot& now, const BankSnapshot& baseline)
{
    auto adjusted = baseline;
    for (int i = 0; i < kPatterns; ++i)
        adjusted.patterns[(size_t) i].channel = now.patterns[(size_t) i].channel;

    return sameWork (now, adjusted) && now.recipes == adjusted.recipes && now.link == adjusted.link;
}
} // namespace casal::starter
