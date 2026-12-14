#pragma once

// The families of the expanded song bar: the rows of the kit grouped as a drummer reads them (Kick, Snare, Hats, Toms, Cymbals
// and, only when the song uses it, Perc), and what each family does in each part (the hits per step of the part's first bar). Pure, no JUCE.
#include "PartBlocks.h"
#include "Pattern.h"
#include "Roles.h"

#include <algorithm>
#include <string>
#include <vector>

namespace trado::songfamilies
{
enum class Family : int { kick, snare, hats, toms, cymbals, perc };

inline constexpr int kNumFamilies = 6;

inline const char* familyName (Family f) noexcept
{
    constexpr const char* names[kNumFamilies] = { "Kick", "Snare", "Hats", "Toms", "Cymbals", "Perc" };
    return names[static_cast<int> (f)];
}

/** The family of a role, from its piece (Roles.h): snare, clap and rim go with the Snare; ride and crash are the Cymbals; perc and cowbell are Perc. */
inline Family familyOfRole (int role) noexcept
{
    if (role < 0 || role >= style::kNumRoles)
        return Family::perc;

    switch (style::pieceOfRole (static_cast<style::Role> (role)))
    {
        case style::Piece::kick:  return Family::kick;
        case style::Piece::snare:
        case style::Piece::clap:
        case style::Piece::rim:   return Family::snare;
        case style::Piece::hihat: return Family::hats;
        case style::Piece::toms:  return Family::toms;
        case style::Piece::ride:
        case style::Piece::crash: return Family::cymbals;
        case style::Piece::perc:  return Family::perc;
    }

    return Family::perc;
}

/** One row of the expanded bar: a family, the grid rows that belong to it (in grid order) and the small line under its name. */
struct FamilyRow
{
    Family family = Family::kick;
    std::vector<int> rows;
    std::string detail; // "BD", "SD · RS", "4 rows"
};

/** What a family does in a part: one value per step of the part's first bar, 0 = nothing, otherwise the loudest hit (velocity / 127, at least 1/127)
    over the family's rows and over every bar of the part (the later bars are folded onto the first). Empty when the part has no steps. */
inline std::vector<float> hitsOf (const Pattern& pattern, int slot, const std::vector<int>& rows)
{
    const int steps = pattern.getNumStepsAt (slot);
    const int columns = std::min (steps, partblocks::stepsPerBar (pattern.getPatternRateAt (slot)));

    if (columns <= 0)
        return {};

    std::vector<float> out (static_cast<std::size_t> (columns), 0.0f);

    for (const int row : rows)
        for (int step = 0; step < steps; ++step)
        {
            const auto cell = pattern.getCellAt (slot, row, step);

            if (cell.on)
                out[static_cast<std::size_t> (step % columns)] = std::max (out[static_cast<std::size_t> (step % columns)], static_cast<float> (cell.velocity) / 127.0f);
        }

    return out;
}

inline bool hasHits (const std::vector<float>& hits) noexcept
{
    return std::any_of (hits.begin(), hits.end(), [] (float h) { return h > 0.0f; });
}

/** The rows of the expanded bar, in the order Kick, Snare, Hats, Toms, Cymbals, Perc: a family shows when the kit has a row for it; Perc only when some
    part has hits in its rows (provisional, D133). A row with no role (the Drummer never writes it) belongs to Perc. */
inline std::vector<FamilyRow> familiesOf (const Pattern& pattern)
{
    std::vector<FamilyRow> all (kNumFamilies);

    for (int f = 0; f < kNumFamilies; ++f)
        all[static_cast<std::size_t> (f)].family = static_cast<Family> (f);

    for (int row = 0, n = pattern.getNumRows(); row < n; ++row)
        all[static_cast<std::size_t> (familyOfRole (pattern.getRole (row)))].rows.push_back (row);

    std::vector<FamilyRow> out;

    for (auto& fr : all)
    {
        if (fr.rows.empty())
            continue;

        if (fr.family == Family::perc)
        {
            bool used = false;

            for (int slot = 0, parts = pattern.getNumParts(); slot < parts && ! used; ++slot)
                used = hasHits (hitsOf (pattern, slot, fr.rows));

            if (! used)
                continue;
        }

        if (fr.rows.size() == 1)
            fr.detail = pattern.getRowLabel (fr.rows[0]);
        else if (fr.rows.size() == 2)
            fr.detail = pattern.getRowLabel (fr.rows[0]) + " \xc2\xb7 " + pattern.getRowLabel (fr.rows[1]);
        else
            fr.detail = std::to_string (fr.rows.size()) + " rows";

        out.push_back (std::move (fr));
    }

    return out;
}

/** The bars of the whole song, as the header counts them. */
inline int totalBars (const Pattern& pattern) noexcept
{
    int bars = 0;

    for (int slot = 0, n = pattern.getNumParts(); slot < n; ++slot)
        bars += partblocks::songBars (pattern, slot);

    return bars;
}
} // namespace trado::songfamilies
