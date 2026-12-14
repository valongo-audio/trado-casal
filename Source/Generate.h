#pragma once

// Pattern generators: euclidean rhythms, randomise and variation. Pure: no JUCE, no allocation beyond fixed
// arrays on the stack, message thread only (they write the pattern's atomics, like any other UI edit). Randomness comes from a
// stateless hash of an explicit seed, so tests can reproduce a result; the UI passes a new seed on every use so that repeating the
// action gives a new result.
//
// The track lock (Pattern::getLocked) is enforced HERE: every function leaves a locked track untouched and reports false. Hand edits
// (paste, clear, rotate, the range operations, drawing) do not go through this file and are never blocked.

#include "Pattern.h"
#include "RangeOps.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace trado::gen
{

/** Which parts of a cell a generator may change (the "what to touch" checkboxes). */
struct Touch
{
    bool on = false;        // which steps are on
    bool velocity = false;
    bool chance = false;
    bool repeat = false;
    bool condition = false;

    bool anyValue() const noexcept { return velocity || chance || repeat || condition; }
    bool any() const noexcept { return on || anyValue(); }
};

// --- Euclidean rhythm ---------------------------------------------------------------------------------------------------------

namespace euclid
{
using Bits = std::array<bool, kMaxSteps>;

inline bool isValid (int hits, int steps) noexcept { return steps >= 1 && steps <= kMaxSteps && hits >= 0 && hits <= steps; }

/** Bjorklund's algorithm: `hits` onsets spread as evenly as possible over `steps` steps, then shifted `rotation` steps to the
    right (wrapping). Deterministic. Writes out[0..steps) and clears the rest; invalid arguments give an empty rhythm.
    E(3,8) = x..x..x.   E(5,8) = x.xx.xx.   E(4,16) = x...x...x...x...   E(0,n) is empty and E(n,n) full. */
inline void rhythm (int hits, int steps, int rotation, Bits& out) noexcept
{
    out.fill (false);

    if (! isValid (hits, steps))
        return;

    Bits base {};

    if (hits == steps)
    {
        base.fill (true);
    }
    else if (hits > 0)
    {
        struct Seq
        {
            std::array<bool, kMaxSteps> v {};
            int len = 0;
        };

        std::array<Seq, kMaxSteps> a {}, b {}, rest {};
        int na = hits, nb = steps - hits;

        for (int i = 0; i < na; ++i)
            a[static_cast<std::size_t> (i)] = { { true }, 1 };

        for (int i = 0; i < nb; ++i)
            b[static_cast<std::size_t> (i)] = { { false }, 1 };

        while (nb > 1)
        {
            const int m = std::min (na, nb);
            int nr = 0;

            if (na > nb)
                for (int i = m; i < na; ++i)
                    rest[static_cast<std::size_t> (nr++)] = a[static_cast<std::size_t> (i)];
            else
                for (int i = m; i < nb; ++i)
                    rest[static_cast<std::size_t> (nr++)] = b[static_cast<std::size_t> (i)];

            for (int i = 0; i < m; ++i)
            {
                auto& x = a[static_cast<std::size_t> (i)];
                const auto& y = b[static_cast<std::size_t> (i)];

                for (int j = 0; j < y.len; ++j)
                    x.v[static_cast<std::size_t> (x.len++)] = y.v[static_cast<std::size_t> (j)];
            }

            na = m;
            nb = nr;
            b = rest;
        }

        int pos = 0;

        for (int i = 0; i < na; ++i)
            for (int j = 0; j < a[static_cast<std::size_t> (i)].len; ++j)
                base[static_cast<std::size_t> (pos++)] = a[static_cast<std::size_t> (i)].v[static_cast<std::size_t> (j)];

        for (int i = 0; i < nb; ++i)
            for (int j = 0; j < b[static_cast<std::size_t> (i)].len; ++j)
                base[static_cast<std::size_t> (pos++)] = b[static_cast<std::size_t> (i)].v[static_cast<std::size_t> (j)];
    }

    const int shift = ((rotation % steps) + steps) % steps;

    for (int i = 0; i < steps; ++i)
        out[static_cast<std::size_t> ((i + shift) % steps)] = base[static_cast<std::size_t> (i)];
}

/** Writes the rhythm into the on/off flags of a track; velocity, chance, repeat, accent and condition of every step are kept
    (new steps keep whatever the cell already holds, which is the default for a fresh pattern). The rhythm repeats every `steps`
    steps over the track length (its own, or the pattern's; or over `steps` steps when that is longer). Returns false, changing nothing,
    when the arguments are invalid or the track is locked. */
inline bool apply (Pattern& pattern, int voice, int hits, int steps, int rotation) noexcept
{
    if (voice < 0 || voice >= pattern.getNumRows() || pattern.getLocked (voice) || ! isValid (hits, steps))
        return false;

    Bits bits;
    rhythm (hits, steps, rotation, bits);
    const int count = std::min (kMaxSteps, std::max (pattern.getEffectiveLength (voice), steps)); // the track's own length

    for (int s = 0; s < count; ++s)
        if (! pattern.getCellLocked (voice, s)) // a hit made by hand  stays as it is
            pattern.set (voice, s, bits[static_cast<std::size_t> (s % steps)]);

    return true;
}
} // namespace euclid

// --- Randomise and variation ---------------------------------------------------------------------------------------------------

namespace detail
{
/** Uniform value in [0, 1) from (seed, what, voice, step): `salt` keeps the different decisions of one step independent. */
inline float rnd (std::uint32_t seed, std::uint32_t salt, int voice, int step) noexcept
{
    return range::hash01 (seed * 0x9e3779b1u + salt * 0x85ebca6bu + 0x27d4eb2fu, voice, step);
}

/** Marks exactly `count` of the first `n` steps (the ones with the smallest hash value, ties by index). */
inline void pickSteps (std::uint32_t seed, std::uint32_t salt, int voice, int n, int count, std::array<bool, kMaxSteps>& chosen) noexcept
{
    chosen.fill (false);
    std::array<std::pair<float, int>, kMaxSteps> order {};

    for (int s = 0; s < n; ++s)
        order[static_cast<std::size_t> (s)] = { rnd (seed, salt, voice, s), s };

    std::sort (order.begin(), order.begin() + n);

    for (int i = 0; i < std::min (count, n); ++i)
        chosen[static_cast<std::size_t> (order[static_cast<std::size_t> (i)].second)] = true;
}

/** round (percent * n / 100) for percent 0..100. */
inline int share (int percent, int n) noexcept { return (std::clamp (percent, 0, 100) * n + 50) / 100; }

inline int randomCondition (float r) noexcept { return 1 + std::min (condition::kNotFirst - 1, static_cast<int> (r * (condition::kNotFirst))); } // 1..11
} // namespace detail

namespace euclid
{
/** Feel (bug 13): gives the steps the euclidean rhythm just switched on (off in `before`, the raw cells of the track) a slight, repeatable variation
    of velocity so the track does not sound like a machine: up to +-`feel` percent of 30 velocity points, plus a small lift on the steps that fall on a
    beat (every fourth step). `feel` 0 changes nothing. Steps that were already on, cell-locked steps and locked tracks are left as they are. The values
    come from the hash of (seed, voice, step), so the same seed gives the same feel. */
inline bool humanise (Pattern& pattern, int voice, const std::array<std::uint32_t, kMaxSteps>& before, int feel, std::uint32_t seed) noexcept
{
    if (voice < 0 || voice >= pattern.getNumRows() || pattern.getLocked (voice) || feel <= 0)
        return false;

    const float spread = 30.0f * static_cast<float> (std::min (feel, 100)) / 100.0f;
    const int count = std::min (kMaxSteps, pattern.getEffectiveLength (voice));

    for (int s = 0; s < count; ++s)
    {
        if (! pattern.get (voice, s) || (before[static_cast<std::size_t> (s)] & cell::kOnBit) != 0 || pattern.getCellLocked (voice, s))
            continue;

        const float r = detail::rnd (seed, 8, voice, s) * 2.0f - 1.0f; // -1..1
        const float lift = s % 4 == 0 ? 0.25f * spread : 0.0f;
        const int v = pattern.getVelocity (voice, s) + static_cast<int> (std::lround (r * spread + lift));
        pattern.setVelocity (voice, s, std::clamp (v, 1, 127));
    }

    return true;
}
} // namespace euclid

/** Randomise a track. With `touch.on`, exactly round (density % of the track length) steps are switched on
    and the rest off. The other checked parts get new random values on the steps that are on afterwards (velocity 50-127,
    chance 20-100 in steps of 5 and mostly 100, repeat mostly 1, condition mostly "always"). Steps beyond the track length are not
    touched. Returns false, changing nothing, for a locked track or an empty selection. */
inline bool randomise (Pattern& pattern, int voice, const Touch& touch, int density, std::uint32_t seed) noexcept
{
    if (voice < 0 || voice >= pattern.getNumRows() || pattern.getLocked (voice) || ! touch.any())
        return false;

    const int n = pattern.getEffectiveLength (voice); // the track's own length: what actually plays

    if (touch.on)
    {
        std::array<bool, kMaxSteps> chosen {};
        detail::pickSteps (seed, 1, voice, n, detail::share (density, n), chosen);

        for (int s = 0; s < n; ++s)
            if (! pattern.getCellLocked (voice, s))
                pattern.set (voice, s, chosen[static_cast<std::size_t> (s)]);
    }

    for (int s = 0; s < n; ++s)
    {
        if (! pattern.get (voice, s) || pattern.getCellLocked (voice, s))
            continue;

        if (touch.velocity)
            pattern.setVelocity (voice, s, 50 + static_cast<int> (detail::rnd (seed, 2, voice, s) * 78.0f));

        if (touch.chance)
            pattern.setChance (voice, s, detail::rnd (seed, 3, voice, s) < 0.7f ? 100 : 20 + 5 * static_cast<int> (detail::rnd (seed, 4, voice, s) * 16.0f));

        if (touch.repeat)
        {
            const float r = detail::rnd (seed, 5, voice, s);
            pattern.setRepeat (voice, s, r < 0.7f ? 1 : r < 0.85f ? 2 : r < 0.93f ? 3 : 4);
        }

        if (touch.condition)
            pattern.setCondition (voice, s, detail::rnd (seed, 6, voice, s) < 0.75f ? condition::kAlways : detail::randomCondition (detail::rnd (seed, 7, voice, s)));
    }

    return true;
}

/** Variation: mutates exactly round (percent % of the track length) steps of the track instead of regenerating.
    A chosen step is toggled on / off when `touch.on` is checked (and, if value parts are also checked, half of the time or whenever
    it is off); otherwise its checked values are nudged when it is on: velocity by 1-25, chance by 5-30, repeat by 1 (the direction is
    flipped when the value would leave its range) and the condition toggles between "always" and a random one. A step switched on
    keeps the values its cell holds. 0 % changes nothing. Returns false for a locked track or an empty selection. */
inline bool vary (Pattern& pattern, int voice, const Touch& touch, int percent, std::uint32_t seed) noexcept
{
    if (voice < 0 || voice >= pattern.getNumRows() || pattern.getLocked (voice) || ! touch.any())
        return false;

    const int n = pattern.getEffectiveLength (voice); // the track's own length
    std::array<bool, kMaxSteps> chosen {};
    detail::pickSteps (seed, 11, voice, n, detail::share (percent, n), chosen);

    // Move `value` by `amount`, going the other way when that would leave [lo, hi].
    auto nudged = [] (int value, int amount, bool up, int lo, int hi)
    {
        const int moved = value + (up ? amount : -amount);
        return moved >= lo && moved <= hi ? moved : std::clamp (value + (up ? -amount : amount), lo, hi);
    };

    for (int s = 0; s < n; ++s)
    {
        if (! chosen[static_cast<std::size_t> (s)] || pattern.getCellLocked (voice, s))
            continue;

        const bool isOn = pattern.get (voice, s);

        if (touch.on && (! isOn || ! touch.anyValue() || detail::rnd (seed, 12, voice, s) < 0.5f))
        {
            pattern.set (voice, s, ! isOn);
            continue;
        }

        if (! isOn)
            continue;

        const bool up = detail::rnd (seed, 13, voice, s) < 0.5f;

        if (touch.velocity)
            pattern.setVelocity (voice, s, nudged (pattern.getVelocity (voice, s), 1 + static_cast<int> (detail::rnd (seed, 14, voice, s) * 25.0f), up,
                                                   cell::kMinVelocity, cell::kMaxVelocity));

        if (touch.chance)
            pattern.setChance (voice, s, nudged (pattern.getChance (voice, s), 5 + static_cast<int> (detail::rnd (seed, 15, voice, s) * 26.0f), up,
                                                 cell::kMinChance, cell::kMaxChance));

        if (touch.repeat)
            pattern.setRepeat (voice, s, nudged (pattern.getRepeat (voice, s), 1, up, cell::kMinRepeat, cell::kMaxRepeat));

        if (touch.condition)
            pattern.setCondition (voice, s, pattern.getCondition (voice, s) != condition::kAlways ? condition::kAlways
                                                                                                  : detail::randomCondition (detail::rnd (seed, 16, voice, s)));
    }

    return true;
}

} // namespace trado::gen
