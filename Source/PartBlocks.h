#pragma once

// The parts that "+ Part" of the song bar adds beyond an empty one: a Variation of the chosen part, a Fill from it, a Break / Stop and
// the four Transitions (Clap roll, Tom break, Build, Rim roll). Pure, no JUCE; message thread only (it allocates names and plans). Each one is a new part
// right behind the chosen one, not selected: the editor selects it afterwards (afterPartsChanged).
//
//  - Variation: a copy of the chosen Drummer part with the pad moved to the right (busier) and written again with the same seed.
//  - Fill: one bar with the chosen part's recipe and the Fills wheel at its top, so the Drummer draws the style's bar fill (a Drummer part).
//  - Break / Stop and the Transitions: one bar of manual steps written by role onto the rows that carry it, so they follow the kit. A block whose
//    roles no row carries is not offered (blockAvailable): there is nothing to write.
// Whatever the size of the bar, positions are given in sixteenths of it: at 16 steps a unit is a step, at 8 or at 4 steps two units share one.

#include "DrummerLive.h"
#include "DrumMap.h"
#include "Parts.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace trado::partblocks
{

/** The parts a block makes besides an empty one or a variation. */
enum class Block : std::uint8_t { fill, breakStop, clapRoll, tomBreak, build, rimRoll };

inline constexpr int kUnitsPerBar = 16;
inline constexpr double kVariationStep = 0.2; // how far the pad moves right (X, the complexity) in a variation

/** The steps of a 4/4 bar at pattern rate `rateIndex` (1/16: 16). */
constexpr int stepsPerBar (int rateIndex) noexcept { return 4 * rate::stepsPerBeat (rateIndex); }

/** The natural bars of part `slot`: its steps at its pattern rate, rounded up to whole 4/4 bars, at least 1. */
inline int naturalBars (const Pattern& pattern, int slot) noexcept
{
    const int perBar = stepsPerBar (pattern.getPatternRateAt (slot));
    return std::max (1, (pattern.getNumStepsAt (slot) + perBar - 1) / perBar);
}

/** The bars the song bar shows for part `slot`: its `bars` in Song mode, else its natural length. */
inline int songBars (const Pattern& pattern, int slot) noexcept
{
    const int bars = pattern.getPartBarsAt (slot);
    return bars > 0 ? bars : naturalBars (pattern, slot);
}

/** "Verse" -> "Verse 2", "Verse 2" -> "Verse 3": the first number no part in `taken` carries. An unnamed part gives an unnamed copy. */
inline std::string nextCopyName (const std::string& name, const std::vector<std::string>& taken)
{
    if (name.empty())
        return name;

    std::size_t digits = name.size();

    while (digits > 0 && std::isdigit (static_cast<unsigned char> (name[digits - 1])))
        --digits;

    const std::string base = digits > 0 && digits < name.size() && name[digits - 1] == ' ' ? name.substr (0, digits - 1) : name;

    for (int n = 2; n < 1000; ++n)
    {
        const auto suffix = " " + std::to_string (n);
        const auto candidate = base.substr (0, std::min (base.size(), kMaxPatternNameBytes - suffix.size())) + suffix;

        if (std::find (taken.begin(), taken.end(), candidate) == taken.end())
            return candidate;
    }

    return base;
}

/** The part names of the song, in order. */
inline std::vector<std::string> namesOf (const Pattern& pattern)
{
    std::vector<std::string> names;

    for (int s = 0; s < pattern.getNumParts(); ++s)
        names.push_back (pattern.getPatternName (s));

    return names;
}

/** "Fill", "Fill 2"... : `base` when no part has it, else its next number. */
inline std::string freshName (const std::string& base, const Pattern& pattern)
{
    const auto taken = namesOf (pattern);
    return std::find (taken.begin(), taken.end(), base) == taken.end() ? base : nextCopyName (base, taken);
}

inline const char* nameOf (Block block) noexcept
{
    switch (block)
    {
        case Block::fill: return "Fill";
        case Block::breakStop: return "Break";
        case Block::clapRoll: return "Clap Roll";
        case Block::tomBreak: return "Tom Break";
        case Block::build: return "Build";
        case Block::rimRoll: return "Rim Roll";
    }

    return "";
}

namespace detail
{
constexpr std::array<style::Role, 6> kToms { style::Role::tom1, style::Role::tom2, style::Role::tom3, style::Role::tom4, style::Role::tom5, style::Role::tom6 };

inline int stepOfUnit (int unit, int steps) noexcept { return std::clamp (unit * steps / kUnitsPerBar, 0, steps - 1); }

/** Writes one hit of `role` at `unit` of the bar (nothing when no row carries the role). Returns whether it did. */
inline bool put (Pattern& pattern, int slot, style::Role role, int unit, int velocity) noexcept
{
    const int row = pattern.getRowOfRole (role);

    if (row < 0)
        return false;

    pattern.setRawAt (slot, row, stepOfUnit (unit, pattern.getNumStepsAt (slot)), cell::pack (true, std::clamp (velocity, cell::kMinVelocity, cell::kMaxVelocity), cell::kDefaultChance, 1));
    return true;
}

/** Velocity of hit `i` of `n` on a ramp from `lo` to `hi`. */
constexpr int ramp (int i, int n, int lo, int hi) noexcept { return n <= 1 ? hi : lo + (hi - lo) * i / (n - 1); }

inline std::vector<style::Role> tomsOf (const Pattern& pattern) // highest first, the ones some row carries
{
    std::vector<style::Role> out;

    for (const auto role : kToms)
        if (pattern.getRowOfRole (role) >= 0)
            out.push_back (role);

    return out;
}
} // namespace detail

/** Can `block` write something on this kit? (The Fill needs a recipe instead: see canFill.) */
inline bool blockAvailable (const Pattern& pattern, Block block) noexcept
{
    const auto has = [&pattern] (style::Role role) { return pattern.getRowOfRole (role) >= 0; };

    switch (block)
    {
        case Block::fill: return false;
        case Block::breakStop: return has (style::Role::kick) || has (style::Role::snare) || has (style::Role::crash);
        case Block::clapRoll: return has (style::Role::clap);
        case Block::tomBreak: return ! detail::tomsOf (pattern).empty();
        case Block::build: return has (style::Role::snare);
        case Block::rimRoll: return has (style::Role::rim);
    }

    return false;
}

/** The hits of `block` on the bar of `slot`, by role. Returns how many it wrote. The slot must be blank and as long as a bar. */
inline int writeBlock (Pattern& pattern, int slot, Block block)
{
    using style::Role;
    int hits = 0;
    const auto put = [&] (Role role, int unit, int velocity) { hits += detail::put (pattern, slot, role, unit, velocity) ? 1 : 0; };

    switch (block)
    {
        case Block::fill: break;

        case Block::breakStop: // the band hits on 1, stops, and a crash leads back in on the last sixteenth
            put (Role::kick, 0, 122);
            put (Role::snare, 0, 118);
            put (Role::crash, 0, 124);
            put (Role::crash, 15, 96);
            break;

        case Block::clapRoll: // sixteenths over the second half of the bar, getting louder
            for (int i = 0; i < 8; ++i)
                put (Role::clap, 8 + i, detail::ramp (i, 8, 52, 122));
            break;

        case Block::tomBreak: // down the toms, high to low, one hit a sixteenth over the second half
        {
            const auto toms = detail::tomsOf (pattern);

            for (int i = 0; i < 8 && ! toms.empty(); ++i)
                put (toms[static_cast<std::size_t> (i) * toms.size() / 8], 8 + i, detail::ramp (i, 8, 96, 122));

            put (Role::crash, 0, 112);
            break;
        }

        case Block::build: // a snare roll: eighths for a half bar, then sixteenths, louder all the way, with the kick on 1 and 3
            for (int u = 0; u < 8; u += 2)
                put (Role::snare, u, detail::ramp (u / 2, 12, 44, 126));

            for (int i = 0; i < 8; ++i)
                put (Role::snare, 8 + i, detail::ramp (4 + i, 12, 44, 126));

            put (Role::kick, 0, 110);
            put (Role::kick, 8, 104);
            break;

        case Block::rimRoll: // a rim roll over the second half of the bar
            for (int i = 0; i < 8; ++i)
                put (Role::rim, 8 + i, detail::ramp (i, 8, 56, 112));
            break;
    }

    return hits;
}

/** A new part after `after` holding `block` (not the Fill: addFill). Returns its slot, or -1 when the song is full, the kit cannot play it, or `block` is the Fill. */
inline int addBlock (Pattern& pattern, drummer::DrummerState& state, undo::SectionStacks& stacks, int after, Block block)
{
    if (block == Block::fill || ! parts::canAdd (pattern) || ! blockAvailable (pattern, block))
        return -1;

    const int at = parts::insertBlankAfter (pattern, state, stacks, after);

    if (at < 0)
        return -1;

    const int bar = stepsPerBar (pattern.getPatternRateAt (at));
    pattern.setNumStepsAt (at, isValidNumSteps (bar) ? bar : kDefaultSteps);
    writeBlock (pattern, at, block);
    pattern.setPatternName (at, freshName (nameOf (block), pattern));
    return at;
}

/** Can part `slot` have a Fill or a Variation made from it? It needs a recipe with a style the library has and a length the Drummer writes. */
inline bool canDerive (const Pattern& pattern, const drummer::DrummerState& state, int slot, const style::Style* style) noexcept
{
    return style != nullptr && state.hasRecipe (slot) && drummer::live::isSupportedLength (pattern.getNumStepsAt (slot)) && parts::canAdd (pattern);
}

namespace detail
{
/** Writes part `slot` again from its recipe (and Fills wheel), respecting its locks. Returns the plan (for the fill it holds). */
inline drummer::DrumPlan rewrite (Pattern& pattern, const drummer::DrummerState& state, int slot, const style::Style& style)
{
    const auto rows = drummer::live::protectedRows (pattern, slot, state);
    const auto plan = drummer::generate (style, drummer::live::controlsFrom (state, slot), state.recipe (slot).seed, drummer::live::guidesFrom (pattern, slot, rows),
                                         pattern.getNumStepsAt (slot), drummer::live::contextFrom (pattern, slot));
    drummer::writePlan (pattern, plan, rows, slot);
    return plan;
}
} // namespace detail

/** "Variation of ...": a copy of part `slot` right behind it, named with the next number, with the pad moved right by kVariationStep (up a little when it
    is already at the right edge) and written again with the same seed. Returns the copy's slot, or -1 (see canDerive). */
inline int addVariation (Pattern& pattern, drummer::DrummerState& state, undo::SectionStacks& stacks, int slot, const style::Style* style)
{
    if (! canDerive (pattern, state, slot, style))
        return -1;

    const auto taken = namesOf (pattern);
    const int copy = parts::duplicate (pattern, state, stacks, slot);

    if (copy < 0)
        return -1;

    auto& recipe = state.recipe (copy);

    if (recipe.complexity + 1e-9 < 1.0)
        recipe.complexity = std::min (1.0, recipe.complexity + kVariationStep);
    else
        recipe.intensity = std::min (1.0, recipe.intensity + kVariationStep * 0.5);

    detail::rewrite (pattern, state, copy, *style);
    pattern.setPatternName (copy, nextCopyName (pattern.getPatternName (slot), taken));
    return copy;
}

/** What addFill did: the new part's slot (-1 when none) and whether the style had a fill of a whole bar to draw. */
struct FillResult
{
    int slot = -1;
    bool drewFill = false;
};

/** "Fill from ...": one bar after part `slot`, with its recipe and the Fills wheel at the top (a whole bar). */
inline FillResult addFill (Pattern& pattern, drummer::DrummerState& state, undo::SectionStacks& stacks, int slot, const style::Style* style)
{
    FillResult result;

    if (! canDerive (pattern, state, slot, style))
        return result;

    const int at = parts::insertBlankAfter (pattern, state, stacks, slot);

    if (at < 0)
        return result;

    const int bar = stepsPerBar (pattern.getPatternRateAt (at));
    pattern.setNumStepsAt (at, isDrummerLength (bar) ? bar : kDefaultSteps);
    state.recipe (at) = state.recipe (slot);
    state.fills[static_cast<std::size_t> (at)] = 1.0;
    result.drewFill = detail::rewrite (pattern, state, at, *style).fill >= 0;
    result.slot = at;
    pattern.setPatternName (at, freshName (nameOf (Block::fill), pattern));
    return result;
}

} // namespace trado::partblocks
