#pragma once

#include "IconId.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace trado
{

/** One grid row: a short label for the UI, the General MIDI note it triggers, its icon and its colour (0xAARRGGBB).
    Colours follow instrument families: kick and toms warm red / orange, snare / rim / clap yellow, hats green / teal,
    cymbals blue / violet. */
struct Voice
{
    const char* label;
    int note;
    IconId icon;
    std::uint32_t colour;
    int choke = 0; // default choke group (0 = none, 1..kMaxChokeGroup); see Pattern::getChoke
};

/** Choke groups: a track of a group that fires cuts the others of the same group. 0 = none. */
inline constexpr int kMaxChokeGroup = 8;

constexpr bool isValidChokeGroup (int g) noexcept
{
    return g >= 0 && g <= kMaxChokeGroup;
}

/** Default MIDI channel (1-based). The user can change it (General MIDI drums use 10). */
inline constexpr int kMidiChannel = 1;

constexpr bool isValidMidiChannel (int ch) noexcept
{
    return ch >= 1 && ch <= 16;
}

/** A track's own MIDI channel: 0 = follow the output channel of the instance, 1..16 = send this track's notes on that channel (one drum per channel
    for multitimbral instruments: Omnisphere parts, one MPC 3 DrumSynth per track, SampleTank, Kontakt). */
namespace trkchan
{
inline constexpr int kFollow = 0;

constexpr bool isValid (int ch) noexcept { return ch >= kFollow && ch <= 16; }
} // namespace trkchan

/** The 14 voices a new instance starts with; UI rows follow this order. kDefaultRows is derived from the table.
    Patterns are saved keyed by MIDI note (not by row index). */
inline constexpr auto kVoices = std::array {
    Voice { "BD",     36, IconId::kick,         0xffe5534b },
    Voice { "SD",     38, IconId::snare,        0xffe8c23d },
    Voice { "RS",     37, IconId::rimshot,      0xfff0d46a },
    Voice { "CP",     39, IconId::clap,         0xffd9a93a },
    Voice { "CH",     42, IconId::hatClosed,    0xff3fb98a, 1 },
    Voice { "OH",     46, IconId::hatOpen,      0xff36c2c2, 1 },
    Voice { "Tom LF", 41, IconId::tomFloorLow,  0xffd9462f },  // Low Floor Tom
    Voice { "Tom HF", 43, IconId::tomFloorHigh, 0xffe2602e },  // High Floor Tom
    Voice { "Tom L",  45, IconId::tomLow,       0xffeb7a35 },  // Low Tom
    Voice { "Tom LM", 47, IconId::tomLowMid,    0xfff0903d },  // Low-Mid Tom
    Voice { "Tom HM", 48, IconId::tomHighMid,   0xfff5a247 },  // Hi-Mid Tom
    Voice { "Tom H",  50, IconId::tomHigh,      0xfff7b05a },  // High Tom
    Voice { "Crash",  49, IconId::crash,        0xff7a8cf0 },
    Voice { "Ride",   51, IconId::ride,         0xffa37ae8 },
};

/** The colour of a row by its icon: the icons of the table (IconId.h) follow the order of kVoices, so a row that carries the hi-hat icon is green
    whatever its name or role (D70). Any other icon gets the kick's. */
constexpr std::uint32_t iconColour (IconId icon) noexcept
{
    const auto i = static_cast<std::size_t> (icon);
    return i < kVoices.size() ? kVoices[i].colour : kVoices[0].colour;
}

/** Rows a new instance starts with: one per voice of the table. */
inline constexpr int kDefaultRows = static_cast<int> (kVoices.size());

/** Rows reserved per part. The audio thread cannot allocate, so every per-row array holds kMaxRows and the engine walks only the active
    ones (Pattern::getNumRows). A row mask fits in a std::uint32_t. */
inline constexpr int kMaxRows = 32;
static_assert (kDefaultRows <= kMaxRows, "the voice table must fit in the reserved rows");

/** The note of a reserved row that no row has been created on yet (a valid note, so the state of such a row is always well formed). */
inline constexpr int kUnassignedNote = 36;

/** Index of the voice that plays `note`, or -1 if there is none. */
constexpr int voiceIndexForNote (int note) noexcept
{
    for (int i = 0; i < kDefaultRows; ++i)
        if (kVoices[static_cast<std::size_t> (i)].note == note)
            return i;

    return -1;
}

/** Storage reserved per voice. The active length (numSteps) is 1..64 (the Drummer writes 16, 32 or 64). */
inline constexpr int kMaxSteps = 64;
inline constexpr int kDefaultSteps = 16;

/** Song parts: up to 32 step grids per instance (each a part with its own MIDI and name), one selected and one playing. */
inline constexpr int kNumPatterns = 32;

/** Parts a new instance starts with (the user adds or deletes parts, E27.5). */
inline constexpr int kDefaultParts = 4;

constexpr bool isValidPatternSlot (int slot) noexcept
{
    return slot >= 0 && slot < kNumPatterns;
}

/** A part's length: any 1..64 steps, so 12 steps are a bar of 3/4 or 6/8 at 1/16, 20 a bar of 5/4 and 14 a bar of 7/8. */
constexpr bool isValidNumSteps (int n) noexcept
{
    return n >= 1 && n <= kMaxSteps;
}

/** The lengths the Drummer writes (its styles are 4/4 bars of 16 steps: 1, 2 or 4 bars). Other lengths are manual parts. */
constexpr bool isDrummerLength (int n) noexcept
{
    return n == 16 || n == 32 || n == 64;
}

} // namespace trado
