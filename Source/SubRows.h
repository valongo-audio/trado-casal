#pragma once

// The sub-rows of one track  as view state: which values are unfolded under it, in which order, and which ones are tall
// draw lanes. The grid keeps one per row in `EditorMemory::subRows` packed into a uint32 (pack / unpack); it is not saved in the project.
// Pure: no JUCE, no allocation.

#include "ValueDraw.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace trado::subrows
{

/** At most one sub-row per value: Velocity, Chance, Repeat and Offset. */
inline constexpr int kMax = draw::kNumParams;

struct Entry
{
    draw::Param param = draw::Param::velocity;
    bool tall = false; // a draw lane instead of a compact row
};

struct View
{
    bool expanded = false;
    int count = 0;
    std::array<Entry, static_cast<std::size_t> (kMax)> sub {};

    int indexOf (draw::Param p) const noexcept
    {
        for (int i = 0; i < count; ++i)
            if (sub[static_cast<std::size_t> (i)].param == p)
                return i;

        return -1;
    }
};

// Encoding: bits 0-2 = number of sub-rows (0..4), bit 3 = unfolded, then 3 bits per sub-row from bit 4 (bits 0-1 = parameter, bit 2 = draw lane).
inline constexpr std::uint32_t kCountMask = 7u, kExpandedBit = 8u;
inline constexpr int kFirstShift = 4, kFieldBits = 3;

inline std::uint32_t pack (const View& view) noexcept
{
    const int count = view.count < 0 ? 0 : view.count > kMax ? kMax : view.count;
    std::uint32_t bits = static_cast<std::uint32_t> (count) | (view.expanded ? kExpandedBit : 0u);

    for (int i = 0; i < count; ++i)
    {
        const auto& s = view.sub[static_cast<std::size_t> (i)];
        bits |= ((static_cast<std::uint32_t> (s.param) & 3u) | (s.tall ? 4u : 0u)) << (kFirstShift + kFieldBits * i);
    }

    return bits;
}

/** The view packed in `bits`. A count above kMax, a parameter out of range or a repeated one is skipped (corrupt), and a track with no
    sub-rows left is folded. */
inline View unpack (std::uint32_t bits) noexcept
{
    View view;
    const int count = static_cast<int> (bits & kCountMask);

    for (int i = 0; i < count && i < kMax; ++i)
    {
        const auto field = (bits >> (kFirstShift + kFieldBits * i)) & 7u;
        const auto index = field & 3u;
        const auto param = static_cast<draw::Param> (index);

        if (index >= static_cast<std::uint32_t> (draw::kNumParams) || view.indexOf (param) >= 0)
            continue;

        view.sub[static_cast<std::size_t> (view.count++)] = { param, (field & 4u) != 0 };
    }

    view.expanded = (bits & kExpandedBit) != 0 && view.count > 0;
    return view;
}

} // namespace trado::subrows
