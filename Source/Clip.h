#pragma once

// Clipboard for steps: copy / cut / paste / duplicate / clear of a run of steps of one track, and the text form that goes
// to the system clipboard (so it can be pasted into another instance of the plugin). No JUCE. Only on, velocity, chance and repeat travel;
// the reserved bits (accent, condition) of the destination cells are left as they are. Message thread only (it allocates).

#include "RangeOps.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace trado::clip
{

struct Step
{
    bool on = false;
    int velocity = cell::kDefaultVelocity, chance = cell::kDefaultChance, repeat = cell::kDefaultRepeat;
};

using Clip = std::vector<Step>;

/** Copies steps first..last (clipped to the grid: the pattern length or the longest track, SPEC-v2 §10.3) of a track. */
inline Clip capture (const Pattern& pattern, int voice, range::Range r)
{
    Clip out;
    const int last = std::min (r.last, pattern.getGridSteps() - 1);

    for (int s = r.first; s <= last; ++s)
    {
        const auto c = pattern.getCell (voice, s);
        out.push_back ({ c.on, c.velocity, c.chance, c.repeat });
    }

    return out;
}

/** Writes the clip from `start` on; whatever falls beyond the grid (the pattern length or the longest track) is dropped. Returns the range written (length 0 when nothing fit). */
inline range::Range paste (Pattern& pattern, int voice, int start, const Clip& clip)
{
    int written = 0;

    for (std::size_t i = 0; i < clip.size() && start >= 0 && start + static_cast<int> (i) < pattern.getGridSteps(); ++i)
    {
        const auto& s = clip[i];

        if (pattern.setCell (voice, start + static_cast<int> (i), { s.on, s.velocity, s.chance, s.repeat }))
        {
            ++written;

            if (! s.on)
                pattern.setCellLocked (voice, start + static_cast<int> (i), false); // pasting never locks; an erased hit is free again
        }
    }

    return { start, start + written - 1 };
}

/** First step a paste goes to: the start of the selection, or (no selection) the first step of the visible page, clamped to the grid. */
inline int pasteStart (bool hasSelection, range::Range selection, int visiblePage, int stepsPerPage, int numSteps)
{
    const int start = hasSelection ? selection.first : visiblePage * stepsPerPage;
    return std::clamp (start, 0, std::max (0, numSteps - 1));
}

/** Resets the steps to an empty cell: off, default velocity, chance and repeat, and no accent, flam, condition, time offset or lock. */
inline void clear (Pattern& pattern, int voice, range::Range r)
{
    for (int s = std::max (0, r.first); s <= r.last && s < pattern.getGridSteps(); ++s)
        pattern.setRaw (voice, s, cell::kDefault);
}

/** The whole track emptied, also the steps past its own length and past the grid (they come back when a length grows). */
inline void clearTrack (Pattern& pattern, int voice)
{
    for (int s = 0; s < kMaxSteps; ++s)
        pattern.setRaw (voice, s, cell::kDefault);
}

/** Copies the range to the steps right after it. Returns the new copy's range (length 0 when there is no room left). */
inline range::Range duplicate (Pattern& pattern, int voice, range::Range r)
{
    return paste (pattern, voice, r.last + 1, capture (pattern, voice, r));
}

// --- Text form ---------------------------------------------------------------------------------------------------------
// "TRADO-CLIP 1 <n> <on>/<velocity>/<chance>/<repeat> ..." with n in 1..kMaxSteps. Anything else is rejected.

inline constexpr std::string_view kPrefix = "TRADO-CLIP 1 ";

inline std::string toText (const Clip& clip)
{
    std::string out (kPrefix);
    out += std::to_string (clip.size());

    for (const auto& s : clip)
        out += " " + std::to_string (s.on ? 1 : 0) + "/" + std::to_string (s.velocity) + "/" + std::to_string (s.chance) + "/" + std::to_string (s.repeat);

    return out;
}

namespace detail
{
inline bool readInt (std::string_view& in, int& out)
{
    std::size_t i = 0;
    int value = 0;

    while (i < in.size() && in[i] >= '0' && in[i] <= '9' && i < 6)
        value = value * 10 + (in[i++] - '0');

    if (i == 0 || (i < in.size() && in[i] >= '0' && in[i] <= '9'))
        return false;

    out = value;
    in.remove_prefix (i);
    return true;
}

inline bool readChar (std::string_view& in, char c)
{
    if (in.empty() || in.front() != c)
        return false;

    in.remove_prefix (1);
    return true;
}
} // namespace detail

/** Parses text produced by toText. Returns nothing for foreign text, a wrong count or any value out of range. Trailing whitespace is accepted. */
inline std::optional<Clip> fromText (std::string_view text)
{
    using namespace detail;

    while (! text.empty() && (text.back() == ' ' || text.back() == '\n' || text.back() == '\r' || text.back() == '\t'))
        text.remove_suffix (1);

    if (text.substr (0, kPrefix.size()) != kPrefix)
        return std::nullopt;

    text.remove_prefix (kPrefix.size());

    int n = 0;

    if (! readInt (text, n) || n < 1 || n > kMaxSteps)
        return std::nullopt;

    Clip out;

    for (int i = 0; i < n; ++i)
    {
        int on = 0, velocity = 0, chance = 0, repeat = 0;

        if (! (readChar (text, ' ') && readInt (text, on) && readChar (text, '/') && readInt (text, velocity) && readChar (text, '/')
               && readInt (text, chance) && readChar (text, '/') && readInt (text, repeat)))
            return std::nullopt;

        if (on > 1 || ! cell::isValidVelocity (velocity) || ! cell::isValidChance (chance) || ! cell::isValidRepeat (repeat))
            return std::nullopt;

        out.push_back ({ on == 1, velocity, chance, repeat });
    }

    if (! text.empty())
        return std::nullopt;

    return out;
}

} // namespace trado::clip
