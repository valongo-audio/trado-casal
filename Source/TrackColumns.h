#pragma once

// The columns of the Tracks page (E10.6 layout C; Offset from E33.4, D93; Channel from E37, D110): their order, titles and geometry. Pure, so the layout can be
// tested without a window; StepGrid::TrackColumn follows the same order.

#include <cstddef>

namespace trado::trackcols
{

enum Index { level, trackSteps, rate, direction, rotate, choke, noteLength, swing, offset, channel, lock, hide, kCount };

/** The cells area the layout is drawn for (the default window); a narrower or wider one scales every column. */
inline constexpr float kDesignWidth = 766.0f;

/** Left and width of each column at kDesignWidth, with a gap of 6 between columns; the last one ends at 762. */
inline constexpr float kX[kCount] = { 0, 114, 170, 232, 322, 388, 452, 514, 572, 636, 688, 728 };
inline constexpr float kW[kCount] = { 108, 50, 56, 84, 60, 58, 56, 52, 58, 46, 34, 34 };

inline constexpr const char* kTitles[kCount] = { "Level", "Steps", "Rate", "Direction", "Rotate", "Choke", "Note len", "Swing", "Offset", "Chan", "Lock", "Hide" };

struct Span
{
    float start = 0.0f, end = 0.0f;
};

/** Left and right of column `i`, from the left of a cells area `width` px wide. */
constexpr Span span (int i, float width) noexcept
{
    const float scale = width / kDesignWidth;
    const auto k = static_cast<std::size_t> (i);
    return { kX[k] * scale, (kX[k] + kW[k]) * scale };
}

} // namespace trado::trackcols
