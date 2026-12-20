#pragma once

// What the Drummer would write, without writing. The panel asks the pure generator questions on the message thread: which
// pieces sound at the pad's point, where on the pad a piece sounds, where the figure changes along X. Same inputs as a gesture's write
// (DrummerLive.h: the part's locks as guides, its length, the pattern's context), so the answers match what the next gesture writes.
// Read-only: nothing here touches the pattern or the state. No JUCE; message thread only (it allocates).

#include "DrummerLive.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace trado::drummer::preview
{

/** Grid rows that carry a role of `piece`. */
inline std::uint32_t rowsOfPiece (const Pattern& pattern, style::Piece piece) noexcept
{
    std::uint32_t rows = 0;

    for (int r = 0; r < style::kNumRoles; ++r)
        if (const int row = pattern.getRowOfRole (r); row >= 0 && style::pieceOfRole (static_cast<style::Role> (r)) == piece)
            rows |= 1u << row;

    return rows;
}

/** The roles (bit = style::Role) carried by the grid rows of `rows`. */
inline std::uint32_t rolesOfRows (const Pattern& pattern, std::uint32_t rows) noexcept
{
    std::uint32_t roles = 0;

    for (int r = 0; r < style::kNumRoles; ++r)
        if (const int row = pattern.getRowOfRole (r); row >= 0 && ((rows >> row) & 1u) != 0)
            roles |= 1u << r;

    return roles;
}

/** The generator's input for part `slot`, fixed for a series of questions that only vary the controls or the seed. */
struct Input
{
    const style::Style* style = nullptr;
    Guides guides;
    Context context;
    int length = kDefaultSteps;
    std::uint32_t protectedRows = 0;

    bool valid() const noexcept { return style != nullptr && live::isSupportedLength (length); }
};

inline Input inputFor (const Pattern& pattern, int slot, const style::Style* st, const DrummerState& state, std::uint32_t extraProtectedRows = 0)
{
    Input in;
    in.style = st;
    in.length = pattern.getNumStepsAt (slot);
    in.protectedRows = live::protectedRows (pattern, slot, state) | extraProtectedRows;
    in.guides = live::guidesFrom (pattern, slot, in.protectedRows);
    in.context = live::contextFrom (pattern, slot);
    return in;
}

/** The plan the next gesture would write with these controls and seed (an empty plan when the input is not valid). */
inline DrumPlan planFor (const Input& in, const Controls& controls, std::uint64_t seed)
{
    if (! in.valid())
        return {};

    return generate (*in.style, controls, seed, in.guides, in.length, in.context);
}

/** Pieces (bit = style::Piece) with at least one hit in `plan`: what the part will play. A protected row keeps its hits (a guide), so a
    locked piece with hits sounds; `drummerOnly` leaves those out and counts only what the Drummer itself writes. */
inline std::uint32_t soundingPieces (const DrumPlan& plan, bool drummerOnly = false) noexcept
{
    std::uint32_t pieces = 0;

    for (int r = 0; r < style::kNumRoles; ++r)
    {
        const auto role = static_cast<style::Role> (r);

        for (int s = 0; s < plan.length; ++s)
        {
            const auto& c = plan.at (role, s);

            if (c.on && ! (drummerOnly && c.origin == Origin::guide))
            {
                pieces |= 1u << static_cast<int> (style::pieceOfRole (role));
                break;
            }
        }
    }

    return pieces;
}

/** Where `piece` sounds on the pad, switched on: `cols` x `rows` samples at the centres of a grid over the pad, row 0 at the bottom
    (soft). Everything else (the other pieces, manners, seed, the part's Fills, locks) is as in `controls`. */
inline std::vector<bool> zoneOf (const Input& in, Controls controls, std::uint64_t seed, style::Piece piece, int cols, int rows)
{
    std::vector<bool> zone (static_cast<std::size_t> (std::max (0, cols * rows)), false);

    if (! in.valid())
        return zone;

    controls.piece (piece).on = true;
    const auto bit = 1u << static_cast<int> (piece);

    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
        {
            controls.complexity = (c + 0.5) / cols;
            controls.intensity = (r + 0.5) / rows;
            zone[static_cast<std::size_t> (r * cols + c)] = (soundingPieces (planFor (in, controls, seed)) & bit) != 0;
        }

    return zone;
}

/** The X values where the figure changes for the pieces that are on: the ends of the X ranges of the anchor levels (when the kick,
    snare, clap or rim is on) and of the levels of the roles whose piece is on, strictly inside 0..1, sorted, without repeats. The manner
    of a piece shifts its own levels; the notches are drawn for the centred manner. */
inline std::vector<double> figureNotches (const style::Style& st, std::uint32_t piecesOn)
{
    std::vector<double> out;
    const auto add = [&out] (const style::Span& span)
    {
        for (const double v : { span.min, span.max })
            if (v > style::kRangeEpsilon && v < 1.0 - style::kRangeEpsilon)
                out.push_back (v);
    };

    const auto anchorPieces = (1u << static_cast<int> (style::Piece::kick)) | (1u << static_cast<int> (style::Piece::snare))
                            | (1u << static_cast<int> (style::Piece::clap)) | (1u << static_cast<int> (style::Piece::rim));

    if ((piecesOn & anchorPieces) != 0)
        for (const auto& level : st.anchor)
            add (level.x);

    for (const auto& roleLevels : st.roles)
    {
        style::Role role {};

        if (! style::roleFromName (roleLevels.role, role) || ((piecesOn >> static_cast<int> (style::pieceOfRole (role))) & 1u) == 0)
            continue;

        for (const auto& level : roleLevels.levels)
            add (level.x);
    }

    std::sort (out.begin(), out.end());
    out.erase (std::unique (out.begin(), out.end(), [] (double a, double b) { return std::abs (a - b) < style::kRangeEpsilon; }), out.end());
    return out;
}

/** The figure of `piece` in `plan`: on / off and the symbol of each step of its rows (velocities left out). */
inline std::string figureOf (const DrumPlan& plan, style::Piece piece)
{
    std::string out;

    for (int r = 0; r < style::kNumRoles; ++r)
    {
        const auto role = static_cast<style::Role> (r);

        if (style::pieceOfRole (role) != piece)
            continue;

        for (int s = 0; s < plan.length; ++s)
            out += plan.at (role, s).on ? plan.at (role, s).symbol : '.';
    }

    return out;
}

/** Where the figure of `piece` changes along its way (the manner, -kMannerRange..+kMannerRange), at the pad's point and with everything
    else as in `controls`: positions 0..1 along the way's slider, between the `samples` evenly spaced manners where the figure differs.
    Empty = the way changes nothing here (one figure only). The piece is taken as switched on. */
inline std::vector<double> mannerNotches (const Input& in, Controls controls, std::uint64_t seed, style::Piece piece, int samples = 21)
{
    std::vector<double> out;

    if (! in.valid() || samples < 2)
        return out;

    controls.piece (piece).on = true;
    std::string previous;

    for (int k = 0; k < samples; ++k)
    {
        const double t = (double) k / (samples - 1);
        controls.piece (piece).manner = -kMannerRange + t * 2.0 * kMannerRange;
        auto figure = figureOf (planFor (in, controls, seed), piece);

        if (k > 0 && figure != previous)
            out.push_back ((k - 0.5) / (samples - 1));

        previous = std::move (figure);
    }

    return out;
}

/** What a reroll changed in `roles` (bit = style::Role): another figure, only velocities, or nothing at all. */
enum class Change { figures, velocitiesOnly, nothing };

inline Change compare (const DrumPlan& before, const DrumPlan& after, std::uint32_t roles = ~0u) noexcept
{
    bool velocities = false;

    for (int r = 0; r < style::kNumRoles; ++r)
    {
        if (((roles >> r) & 1u) == 0)
            continue;

        for (int s = 0; s < std::max (before.length, after.length); ++s)
        {
            const auto& a = before.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];
            const auto& b = after.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];

            if (a.on != b.on || (a.on && a.symbol != b.symbol))
                return Change::figures;

            velocities = velocities || (a.on && a.velocity != b.velocity);
        }
    }

    return velocities ? Change::velocitiesOnly : Change::nothing;
}

/** Try several seeds, preferring changed hit positions over changes to their attributes. The bounded search does not prove that no
    other figure exists; it only describes the best candidate found. `in` must include the protected rows of the eventual write. */
struct RerollCandidate
{
    std::uint64_t seed;
    Change change;
};

inline RerollCandidate rerollCandidate (const Pattern& pattern, int slot, const Input& in, const Controls& controls,
                                        std::uint64_t currentSeed, std::uint64_t entropy, std::uint32_t rows, int attempts = 24)
{
    RerollCandidate best { currentSeed, Change::nothing };
    rows &= ~in.protectedRows;
    if (! in.valid() || rows == 0 || attempts <= 0)
        return best;

    auto seed = currentSeed;
    for (int i = 0; i < attempts; ++i)
    {
        seed = live::nextSeed (seed, entropy + static_cast<std::uint64_t> (i));
        const auto plan = planFor (in, controls, seed);
        auto change = Change::nothing;
        for (int row = 0; row < pattern.getNumRows() && change != Change::figures; ++row)
        {
            if ((rows & (1u << row)) == 0 || pattern.getRoles (row).empty())
                continue;
            for (int step = 0; step < in.length; ++step)
            {
                if (pattern.getCellLockedAt (slot, row, step))
                    continue;
                const auto before = pattern.getRawAt (slot, row, step);
                const auto after = cellBits (plan, pattern.getRoles (row), step);
                if ((before & cell::kOnBit) != (after & cell::kOnBit))
                {
                    change = Change::figures;
                    break;
                }
                if ((before & cell::kOnBit) && before != after)
                    change = Change::velocitiesOnly;
            }
        }
        if (change == Change::figures)
            return { seed, change };
        if (change == Change::velocitiesOnly && best.change == Change::nothing)
            best = { seed, change };
    }
    return best;
}

/** Where a piece that is silent at the pad's point would sound, looking first along Y at the same X, then along X at the same Y. */
struct Where
{
    enum class Kind { here, alongY, alongX, elsewhere } kind = Kind::elsewhere;
    double from = 0.0, to = 1.0; // the stretch of the axis where it sounds, nearest to the pad's point
};

inline Where whereItSounds (const Input& in, Controls controls, std::uint64_t seed, style::Piece piece, int samples = 21)
{
    Where out;

    if (! in.valid() || samples < 2)
        return out;

    controls.piece (piece).on = true;
    const auto bit = 1u << static_cast<int> (piece);
    const auto soundsAt = [&] (double x, double y)
    {
        auto c = controls;
        c.complexity = x;
        c.intensity = y;
        return (soundingPieces (planFor (in, c, seed), true) & bit) != 0;
    };

    const double x0 = controls.complexity, y0 = controls.intensity;

    if (soundsAt (x0, y0))
    {
        out.kind = Where::Kind::here;
        return out;
    }

    // The stretch of sounding samples along one axis that is nearest to `centre`, if any.
    const auto nearestRun = [&] (bool alongY, double centre, double& from, double& to)
    {
        std::vector<bool> hit (static_cast<std::size_t> (samples));

        for (int k = 0; k < samples; ++k)
        {
            const double v = (double) k / (samples - 1);
            hit[static_cast<std::size_t> (k)] = alongY ? soundsAt (x0, v) : soundsAt (v, y0);
        }

        double best = 2.0;

        for (int k = 0; k < samples;)
        {
            if (! hit[static_cast<std::size_t> (k)])
            {
                ++k;
                continue;
            }

            int end = k;

            while (end + 1 < samples && hit[static_cast<std::size_t> (end + 1)])
                ++end;

            const double a = (double) k / (samples - 1), b = (double) end / (samples - 1);
            const double distance = centre < a ? a - centre : centre > b ? centre - b : 0.0;

            if (distance < best)
            {
                best = distance;
                from = a;
                to = b;
            }

            k = end + 1;
        }

        return best <= 1.0;
    };

    if (nearestRun (true, y0, out.from, out.to))
        out.kind = Where::Kind::alongY;
    else if (nearestRun (false, x0, out.from, out.to))
        out.kind = Where::Kind::alongX;

    return out;
}

} // namespace trado::drummer::preview
