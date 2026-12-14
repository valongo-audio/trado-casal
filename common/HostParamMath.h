#pragma once

// Pure normalisation and text parsing helpers for discrete/continuous host parameters (shared by Trado D129 and Casal C112).
// No JUCE, no allocations, no locks: safe to call from the audio thread and testable without juce_audio_processors.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>

namespace hostparam
{

/** Maps an integer value in [lo, hi] to [0.0f, 1.0f]. Out-of-range inputs clamp. */
inline float intToNormalised (int value, int lo, int hi) noexcept
{
    if (hi <= lo)
        return 0.0f;

    const int clamped = std::clamp (value, lo, hi);
    return static_cast<float> (clamped - lo) / static_cast<float> (hi - lo);
}

/** Maps a normalised value in [0.0f, 1.0f] back to an integer in [lo, hi]. Non-finite or out-of-range values clamp safely. */
inline int normalisedToInt (float norm, int lo, int hi) noexcept
{
    if (hi <= lo)
        return lo;

    if (std::isnan (norm))
        return lo;

    if (norm <= 0.0f)
        return lo;

    if (norm >= 1.0f)
        return hi;

    return std::clamp (lo + static_cast<int> (std::lround (static_cast<double> (norm) * static_cast<double> (hi - lo))), lo, hi);
}

/** Parses an integer parameter text (e.g. "62 %", "12 ms", "-5 st", "127") into [lo, hi]; returns `fallback` when unparseable. */
inline int parseIntText (std::string_view text, int lo, int hi, int fallback) noexcept
{
    auto trim = [] (std::string_view s) noexcept
    {
        while (! s.empty() && std::isspace (static_cast<unsigned char> (s.front())))
            s.remove_prefix (1);

        while (! s.empty() && std::isspace (static_cast<unsigned char> (s.back())))
            s.remove_suffix (1);

        return s;
    };

    text = trim (text);

    if (text.empty())
        return fallback;

    bool neg = false;

    if (text.front() == '-' || text.front() == '+')
    {
        neg = (text.front() == '-');
        text.remove_prefix (1);
    }

    if (text.empty() || ! std::isdigit (static_cast<unsigned char> (text.front())))
        return fallback;

    long long acc = 0;

    while (! text.empty() && std::isdigit (static_cast<unsigned char> (text.front())))
    {
        acc = acc * 10 + (text.front() - '0');
        text.remove_prefix (1);

        if (acc > 1000000)
            return neg ? lo : hi;
    }

    // Allow optional whitespace and unit suffix ("%", "ms", "st"), reject garbage prefixes/infixes.
    text = trim (text);

    if (! text.empty() && text != "%" && text != "ms" && text != "MS" && text != "st" && text != "ST")
        return fallback;

    const long long signedVal = neg ? -acc : acc;
    return static_cast<int> (std::clamp<long long> (signedVal, lo, hi));
}

/** Case-insensitive ASCII equality helper (allocation-free). */
inline bool equalsIgnoreCase (std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;

    for (std::size_t i = 0; i < a.size(); ++i)
        if (static_cast<char> (std::tolower (static_cast<unsigned char> (a[i])))
            != static_cast<char> (std::tolower (static_cast<unsigned char> (b[i]))))
            return false;

    return true;
}

/** Parses a boolean parameter text ("On", "Off", "1", "0", "true", "false", "yes", "no"). */
inline bool parseBoolText (std::string_view text) noexcept
{
    while (! text.empty() && std::isspace (static_cast<unsigned char> (text.front())))
        text.remove_prefix (1);

    while (! text.empty() && std::isspace (static_cast<unsigned char> (text.back())))
        text.remove_suffix (1);

    return equalsIgnoreCase (text, "on") || equalsIgnoreCase (text, "1")
        || equalsIgnoreCase (text, "yes") || equalsIgnoreCase (text, "true");
}

/** Parses a continuous unit parameter text: percentage ("75 %", "75") or unit float ("0.75"). Returns `fallback` if invalid. */
inline float parseUnitText (std::string_view text, float fallback = 0.5f) noexcept
{
    while (! text.empty() && std::isspace (static_cast<unsigned char> (text.front())))
        text.remove_prefix (1);

    while (! text.empty() && std::isspace (static_cast<unsigned char> (text.back())))
        text.remove_suffix (1);

    if (text.empty())
        return fallback;

    bool hasPercent = false;

    if (text.back() == '%')
    {
        hasPercent = true;
        text.remove_suffix (1);

        while (! text.empty() && std::isspace (static_cast<unsigned char> (text.back())))
            text.remove_suffix (1);
    }

    if (text.empty())
        return fallback;

    bool neg = false;

    if (text.front() == '-' || text.front() == '+')
    {
        neg = (text.front() == '-');
        text.remove_prefix (1);
    }

    if (text.empty())
        return fallback;

    double whole = 0.0, frac = 0.0, fracScale = 0.1;
    bool seenDigit = false, seenDot = false;

    for (char c : text)
    {
        if (std::isdigit (static_cast<unsigned char> (c)))
        {
            seenDigit = true;

            if (! seenDot)
                whole = whole * 10.0 + static_cast<double> (c - '0');
            else
            {
                frac += static_cast<double> (c - '0') * fracScale;
                fracScale *= 0.1;
            }
        }
        else if (c == '.' && ! seenDot)
        {
            seenDot = true;
        }
        else
        {
            return fallback;
        }
    }

    if (! seenDigit)
        return fallback;

    double val = neg ? -(whole + frac) : (whole + frac);

    if (hasPercent || (! seenDot && val > 1.0))
        val *= 0.01;

    return static_cast<float> (std::clamp (val, 0.0, 1.0));
}

} // namespace hostparam

namespace trado::hostparam
{
using ::hostparam::equalsIgnoreCase;
using ::hostparam::intToNormalised;
using ::hostparam::normalisedToInt;
using ::hostparam::parseBoolText;
using ::hostparam::parseIntText;
using ::hostparam::parseUnitText;
} // namespace trado::hostparam
