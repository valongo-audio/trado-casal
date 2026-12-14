#pragma once

// Pure helpers for drawing per-step values: height -> value per parameter, straight-line interpolation between
// two steps (used by the draw lane and the two-point ramp). No JUCE, no allocation; the UI decides when a gesture begins / ends.

#include "Pattern.h"

#include <algorithm>
#include <cmath>

namespace trado::draw
{

/** The numeric per-step values that can be edited in a sub-row or the draw lane. `offset` is the step's time offset in ms (E33, D90,
    D93): signed, so it is drawn and read from a centre line (isBipolar). Only the first three have an edit mode of their own. */
enum class Param { velocity, chance, repeat, offset };

inline constexpr int kNumParams = 4;

/** A value with a centre at its default: 0 ms in the middle of the lane, up = later, down = earlier. */
constexpr bool isBipolar (Param p) noexcept { return p == Param::offset; }

constexpr int minOf (Param p) noexcept
{
    return p == Param::offset ? nudge::kMinMs
         : p == Param::repeat ? cell::kMinRepeat : p == Param::chance ? cell::kMinChance : cell::kMinVelocity;
}

constexpr int maxOf (Param p) noexcept
{
    return p == Param::offset ? nudge::kMaxMs
         : p == Param::repeat ? cell::kMaxRepeat : p == Param::chance ? cell::kMaxChance : cell::kMaxVelocity;
}

constexpr int defaultOf (Param p) noexcept
{
    return p == Param::offset ? nudge::kDefaultMs
         : p == Param::repeat ? cell::kDefaultRepeat : p == Param::chance ? cell::kDefaultChance : cell::kDefaultVelocity;
}

/** The value `p` of a step of the selected part (also of a step that is off). */
inline int read (const Pattern& pattern, Param p, int voice, int step) noexcept
{
    switch (p)
    {
        case Param::repeat: return pattern.getRepeat (voice, step);
        case Param::chance: return pattern.getChance (voice, step);
        case Param::offset: return pattern.getStepOffset (voice, step);
        case Param::velocity: break;
    }

    return pattern.getVelocity (voice, step);
}

/** Writes the value `p` of a step of the selected part and nothing else of the cell (an out-of-range value is refused by the Pattern). */
inline void write (Pattern& pattern, Param p, int voice, int step, int value) noexcept
{
    switch (p)
    {
        case Param::repeat:   pattern.setRepeat (voice, step, value); break;
        case Param::chance:   pattern.setChance (voice, step, value); break;
        case Param::offset:   pattern.setStepOffset (voice, step, value); break;
        case Param::velocity: pattern.setVelocity (voice, step, value); break;
    }
}

/** Rounds a raw value to the parameter's integer and clamps it to its range (Note Repeat ends up in 1..4, the offset in -63..63). */
inline int quantise (Param p, float raw) noexcept
{
    return std::clamp (static_cast<int> (std::lround (raw)), minOf (p), maxOf (p));
}

/** Raw (unquantised) value for a cursor at `y` pixels from the top of a lane `height` px tall: top = maximum, bottom = 0.
    Same scale as the cell bars (bar height = value / max), so a drawn bar ends where the cursor was. A bipolar value spans the whole lane
    instead: top = maximum, middle = 0, bottom = minimum. */
inline float rawFromHeight (Param p, float y, float height) noexcept
{
    if (height <= 0.0f)
        return static_cast<float> (isBipolar (p) ? defaultOf (p) : minOf (p));

    const float t = 1.0f - std::clamp (y / height, 0.0f, 1.0f);

    if (isBipolar (p))
        return static_cast<float> (minOf (p)) + t * static_cast<float> (maxOf (p) - minOf (p));

    return t * static_cast<float> (maxOf (p));
}

/** Value (already quantised and clamped) for a cursor at `y` in a lane `height` px tall. */
inline int valueFromHeight (Param p, float y, float height) noexcept
{
    return quantise (p, rawFromHeight (p, y, height));
}

/** Fraction of the lane height (0..1, from the bottom) where a bar of `value` ends; the inverse of valueFromHeight up to quantisation.
    For a bipolar value 0.5 is the centre line (0 ms) and the bar is drawn from there. */
constexpr float fractionOf (Param p, int value) noexcept
{
    if (isBipolar (p))
        return static_cast<float> (value - minOf (p)) / static_cast<float> (maxOf (p) - minOf (p));

    return static_cast<float> (value) / static_cast<float> (maxOf (p));
}

/** Raw value at `step` on the straight line from (step0, raw0) to (step1, raw1). The steps may come in either order;
    a single step (step0 == step1) gives raw1. Outside the two steps the line is clamped to the nearest end. */
inline float lineAt (int step0, float raw0, int step1, float raw1, int step) noexcept
{
    if (step0 == step1)
        return raw1;

    if (step0 > step1)
    {
        std::swap (step0, step1);
        std::swap (raw0, raw1);
    }

    if (step <= step0)
        return raw0;

    if (step >= step1)
        return raw1;

    return raw0 + (raw1 - raw0) * static_cast<float> (step - step0) / static_cast<float> (step1 - step0);
}

/** Calls `set (step, value)` once for every step from step0 to step1 inclusive (ascending, whichever order the ends come in)
    with the interpolated value, quantised and clamped to `p`'s range. Steps are clamped to 0..numSteps-1, so a stroke that leaves
    the pattern still fills the part inside. This is the single place where a draw stroke or a ramp writes: the caller wraps it
    in one logical edit (beginEdit / endEdit in the UI). */
template <typename Setter>
void fillLine (Param p, int step0, float raw0, int step1, float raw1, int numSteps, Setter&& set)
{
    if (numSteps <= 0)
        return;

    const int lo = std::max (0, std::min (step0, step1));
    const int hi = std::min (numSteps - 1, std::max (step0, step1));

    for (int s = lo; s <= hi; ++s)
        set (s, quantise (p, lineAt (step0, raw0, step1, raw1, s)));
}

/** Two-point ramp: fills the steps between `step0` and `step1` (inclusive) in a straight line from `value0` to `value1`,
    the values the two end steps already had. With step0 == step1 it writes just that step with value1 (no change). */
template <typename Setter>
void fillRamp (Param p, int step0, int value0, int step1, int value1, int numSteps, Setter&& set)
{
    fillLine (p, step0, static_cast<float> (value0), step1, static_cast<float> (value1), numSteps, std::forward<Setter> (set));
}

} // namespace trado::draw
