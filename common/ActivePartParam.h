#pragma once

// Active Part host parameter mapping shared by Trado  and Casal:
// 32 discrete parts (slots 0..31, displayed as "1".."32"), normalized in [0, 1].
// Pure C++ (no JUCE, no allocation, no exceptions), safe on any thread including processBlock.

#include <algorithm>
#include <cmath>
#include <string_view>

namespace activepart
{
constexpr int kNumParts = 32;
constexpr const char* kParamId = "activePart";
constexpr int kParamVersion = 1;
constexpr const char* kParamName = "Active Part";

/** Maps a 0-based part slot (0..kNumParts-1) to a normalized host parameter value in [0, 1]. */
inline float slotToNormalised (int slot) noexcept
{
    const int clamped = std::clamp (slot, 0, kNumParts - 1);
    return static_cast<float> (clamped) / static_cast<float> (kNumParts - 1);
}

/** Maps a normalized host parameter value in [0, 1] to the nearest 0-based part slot (0..kNumParts-1). */
inline int normalisedToSlot (float value) noexcept
{
    if (std::isnan (value))
        return 0;

    const float clamped = std::clamp (value, 0.0f, 1.0f);
    return std::clamp (static_cast<int> (std::lround (clamped * static_cast<float> (kNumParts - 1))), 0, kNumParts - 1);
}

namespace detail
{
inline bool isSpace (char c) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
inline char toLowerAscii (char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char> (c - 'A' + 'a') : c; }
} // namespace detail

/** Parses user/host parameter text ("1".."32", or "Part 1".."Part 32") into a 0-based slot (0..kNumParts-1).
    Invalid or empty text falls back to slot 0 (Part 1); out-of-range integers clamp to 1..kNumParts. */
inline int parseText (std::string_view text) noexcept
{
    while (! text.empty() && detail::isSpace (text.front()))
        text.remove_prefix (1);

    while (! text.empty() && detail::isSpace (text.back()))
        text.remove_suffix (1);

    // Optional case-insensitive "part" prefix (e.g. "Part 5").
    if (text.size() >= 4
        && detail::toLowerAscii (text[0]) == 'p'
        && detail::toLowerAscii (text[1]) == 'a'
        && detail::toLowerAscii (text[2]) == 'r'
        && detail::toLowerAscii (text[3]) == 't')
    {
        auto rest = text.substr (4);

        if (! rest.empty() && (detail::isSpace (rest.front()) || rest.front() == '#' || rest.front() == ':'))
        {
            while (! rest.empty() && (detail::isSpace (rest.front()) || rest.front() == '#' || rest.front() == ':'))
                rest.remove_prefix (1);

            text = rest;
        }
    }

    if (text.empty())
        return 0;

    bool negative = false;

    if (text.front() == '+' || text.front() == '-')
    {
        negative = text.front() == '-';
        text.remove_prefix (1);
    }

    if (text.empty())
        return 0;

    int value = 0;

    for (char c : text)
    {
        if (c < '0' || c > '9')
            return 0;

        if (value < 10000)
            value = value * 10 + (c - '0');
    }

    if (negative)
        return 0;

    return std::clamp (value, 1, kNumParts) - 1;
}

/** Parses parameter text into a normalized host value in [0, 1]. */
inline float textToNormalised (std::string_view text) noexcept
{
    return slotToNormalised (parseText (text));
}
} // namespace activepart
