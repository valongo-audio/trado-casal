#pragma once

// CC automation lanes for Trado. Pure model definitions, no JUCE, no allocations.
// Up to 4 lanes: each lane has global config (enabled, CC number 0..127, MIDI channel 0 = global or 1..16,
// mode Latch or Slide, independent length 0 = follow part or 1..64) and per-part step values (0..127 x 64 steps).

#include "DrumMap.h"

#include <array>
#include <cstddef>

namespace trado::cc
{

inline constexpr int kNumLanes = 4;
inline constexpr int kMinNumber = 0, kMaxNumber = 127;
inline constexpr int kMinValue = 0, kMaxValue = 127, kDefaultValue = 0;
inline constexpr int kFollowGlobalChannel = 0; // 0 = Pattern::getMidiChannel(), 1..16 = own channel
inline constexpr int kFollowPartLength = 0;    // 0 = part's numSteps, 1..64 = own length
inline constexpr int kMaxSlideMessagesPerStep = 8; // SPEC-v4 §2 / hard cap on interpolated CCs per step

enum class Mode : int
{
    latch = 0,
    slide = 1
};

inline constexpr int kModeCount = 2;

/** Default CC numbers for lanes 1..4: Modulation (1), Expression (11), Filter Cutoff (74), Resonance (71). */
inline constexpr std::array<int, static_cast<std::size_t> (kNumLanes)> kDefaultNumbers { 1, 11, 74, 71 };

constexpr bool isValidLane (int lane) noexcept { return lane >= 0 && lane < kNumLanes; }
constexpr bool isValidNumber (int cc) noexcept { return cc >= kMinNumber && cc <= kMaxNumber; }
constexpr bool isValidValue (int v) noexcept { return v >= kMinValue && v <= kMaxValue; }
constexpr bool isValidChannel (int ch) noexcept { return ch >= kFollowGlobalChannel && ch <= 16; }
constexpr bool isValidLength (int n) noexcept { return n == kFollowPartLength || (n >= 1 && n <= kMaxSteps); }
constexpr bool isValidMode (int m) noexcept { return m == static_cast<int> (Mode::latch) || m == static_cast<int> (Mode::slide); }

struct LaneConfig
{
    bool enabled = false;
    int ccNumber = 1;
    int channel = kFollowGlobalChannel;
    Mode mode = Mode::latch;
    int length = kFollowPartLength;

    bool operator== (const LaneConfig& o) const noexcept
    {
        return enabled == o.enabled && ccNumber == o.ccNumber && channel == o.channel && mode == o.mode && length == o.length;
    }

    bool operator!= (const LaneConfig& o) const noexcept { return ! (*this == o); }
};

constexpr LaneConfig defaultConfig (int lane) noexcept
{
    return { false, isValidLane (lane) ? kDefaultNumbers[static_cast<std::size_t> (lane)] : 1,
             kFollowGlobalChannel, Mode::latch, kFollowPartLength };
}

constexpr bool isValidConfig (const LaneConfig& c) noexcept
{
    return isValidNumber (c.ccNumber) && isValidChannel (c.channel)
        && isValidMode (static_cast<int> (c.mode)) && isValidLength (c.length);
}

constexpr const char* modeToName (Mode m) noexcept
{
    return m == Mode::slide ? "slide" : "latch";
}

} // namespace trado::cc
