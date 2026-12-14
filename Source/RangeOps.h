#pragma once

// Operations on a range of steps of one track for the numeric values: ramp up / down, flat, random, +10 % / -10 %,
// invert. Pure: they read and write through callbacks, like ValueDraw.h; the UI wraps each call in one edit. No JUCE, no allocation.
// Values are also written on steps that are off. The lock of F9 does not exist yet and will not protect from these (they are manual edits).

#include "ValueDraw.h"

#include <algorithm>
#include <cstdint>

namespace trado::range
{

using draw::Param;

/** An inclusive range of absolute steps, first <= last. */
struct Range
{
    int first = 0, last = 0;

    int length() const noexcept { return last - first + 1; }
    bool contains (int step) const noexcept { return step >= first && step <= last; }
};

/** The range between two steps given in any order, clipped to 0..numSteps-1. */
constexpr Range normalised (int a, int b, int numSteps) noexcept
{
    const int top = std::max (0, numSteps - 1);
    return { std::clamp (std::min (a, b), 0, top), std::clamp (std::max (a, b), 0, top) };
}

/** Deterministic value in [0, 1) from a seed, a track and a step (splitmix64 finaliser): no generator state, so tests and the UI
    agree. The UI passes a new seed on each use so that repeating the operation gives a new result. */
inline float hash01 (std::uint32_t seed, int voice, int step) noexcept
{
    std::uint64_t z = (static_cast<std::uint64_t> (seed) << 32) ^ (static_cast<std::uint64_t> (static_cast<std::uint32_t> (voice)) << 16)
                    ^ static_cast<std::uint64_t> (static_cast<std::uint32_t> (step));
    z += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return static_cast<float> (z >> 40) / 16777216.0f; // 24 bits
}

/** Size of one "+10 %" step: 10 % of the value's maximum, at least 1 (Velocity 13, Chance 10, Note Repeat 1, time offset 6 ms). */
inline int nudgeAmount (Param p) noexcept
{
    return std::max (1, static_cast<int> (std::lround (0.1 * static_cast<double> (draw::maxOf (p)))));
}

/** Straight line over the range from the parameter's minimum to its maximum (`up`) or from the maximum to the minimum.
    A one-step range gets the end value (maximum when going up, minimum when going down). */
template <typename Setter>
void ramp (Param p, Range r, bool up, Setter&& set)
{
    const float lo = static_cast<float> (draw::minOf (p)), hi = static_cast<float> (draw::maxOf (p));
    draw::fillLine (p, r.first, up ? lo : hi, r.last, up ? hi : lo, r.last + 1, std::forward<Setter> (set));
}

/** Every step of the range gets `value` (clamped to the parameter's range). */
template <typename Setter>
void flat (Param p, Range r, int value, Setter&& set)
{
    const int v = std::clamp (value, draw::minOf (p), draw::maxOf (p));

    for (int s = r.first; s <= r.last; ++s)
        set (s, v);
}

/** Every step gets a pseudo-random value over the whole span of the parameter, from `hash01 (seed, voice, step)`. */
template <typename Setter>
void randomise (Param p, Range r, std::uint32_t seed, int voice, Setter&& set)
{
    const float lo = static_cast<float> (draw::minOf (p)), hi = static_cast<float> (draw::maxOf (p));

    for (int s = r.first; s <= r.last; ++s)
        set (s, draw::quantise (p, lo + (hi - lo) * hash01 (seed, voice, s)));
}

/** Adds `direction` (+1 or -1) times nudgeAmount to every step, stopping at the limits of the parameter. */
template <typename Getter, typename Setter>
void nudge (Param p, Range r, int direction, Getter&& get, Setter&& set)
{
    const int delta = (direction < 0 ? -1 : 1) * nudgeAmount (p);

    for (int s = r.first; s <= r.last; ++s)
        set (s, std::clamp (get (s) + delta, draw::minOf (p), draw::maxOf (p)));
}

/** Mirrors every value inside the parameter's range: value -> min + max - value (the time offset changes sign: later <-> earlier). */
template <typename Getter, typename Setter>
void invert (Param p, Range r, Getter&& get, Setter&& set)
{
    for (int s = r.first; s <= r.last; ++s)
        set (s, std::clamp (draw::minOf (p) + draw::maxOf (p) - get (s), draw::minOf (p), draw::maxOf (p)));
}

} // namespace trado::range
