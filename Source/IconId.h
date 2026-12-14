#pragma once

#include <array>
#include <string_view>

namespace trado
{

/** Every icon the UI draws. Voice icons belong to a row of the voice table (DrumMap.h), not to a MIDI note,
    so reassigning a note never changes the icon. The drawing itself lives in Icons.cpp (no JUCE needed here). */
enum class IconId
{
    // Instruments
    kick, snare, rimshot, clap, hatClosed, hatOpen,
    tomFloorLow, tomFloorHigh, tomLow, tomLowMid, tomHighMid, tomHigh,
    crash, ride,

    // Per-track controls
    dirForward, dirBackward, dirPingPong, dirRandom,
    rotateLeft, rotateRight, hide, expand,

    // Edit modes
    modeStep, modeVelocity, modeRepeat, modeChance, modeCondition,

    // Top bar actions
    panic, undo, redo, gear, menu,

    // Generate tab
    lock, dice,

    count
};

/** The icons a grid row can carry: the instrument ones, the first of the enum. Their names are what the state and the kit files write. */
inline constexpr int kNumRowIcons = static_cast<int> (IconId::ride) + 1;

inline constexpr std::array<const char*, static_cast<std::size_t> (kNumRowIcons)> kRowIconNames {
    "kick", "snare", "rimshot", "clap", "hatClosed", "hatOpen", "tomFloorLow", "tomFloorHigh", "tomLow", "tomLowMid", "tomHighMid", "tomHigh", "crash", "ride"
};

constexpr bool isRowIcon (IconId icon) noexcept { return static_cast<int> (icon) >= 0 && static_cast<int> (icon) < kNumRowIcons; }

constexpr const char* rowIconName (IconId icon) noexcept { return isRowIcon (icon) ? kRowIconNames[static_cast<std::size_t> (icon)] : kRowIconNames[0]; }

/** Parses a row icon name. Returns false (and leaves `out` alone) for an unknown name. */
constexpr bool rowIconFromName (std::string_view name, IconId& out) noexcept
{
    for (int i = 0; i < kNumRowIcons; ++i)
        if (name == kRowIconNames[static_cast<std::size_t> (i)])
        {
            out = static_cast<IconId> (i);
            return true;
        }

    return false;
}

} // namespace trado
