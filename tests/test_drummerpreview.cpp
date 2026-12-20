#include "check.h"
#include "drummer_fixture.h"

#include "DrummerPreview.h"

// What the Drummer would write, without writing: the panel's read-only questions to the pure generator.

using namespace trado;
using namespace trado::drummer;

namespace
{
const style::Style& rock() { return fixture::factory ("rock"); }

DrummerState rockState()
{
    DrummerState s;
    live::chooseStyle (s.recipe (0), rock());
    return s;
}

constexpr std::uint32_t pieceBit (style::Piece p) noexcept { return 1u << static_cast<int> (p); }
} // namespace

TEST (drummerpreview_rows_of_a_piece_are_its_roles_rows)
{
    Pattern pattern;
    const auto hat = preview::rowsOfPiece (pattern, style::Piece::hihat);
    CHECK (hat == ((1u << style::roleRow (style::Role::hat)) | (1u << style::roleRow (style::Role::hatOpen))));
    CHECK (preview::rowsOfPiece (pattern, style::Piece::kick) == (1u << style::roleRow (style::Role::kick)));

    std::uint32_t all = 0;

    for (int p = 0; p < style::kNumPieces; ++p)
        all |= preview::rowsOfPiece (pattern, static_cast<style::Piece> (p));

    CHECK (all == pattern.getRoleRows()); // every row with a role belongs to exactly one piece

    // The rows follow the roles: move the hat to another row and the piece's rows move with it.
    pattern.setNumRows (20);
    pattern.setRole (4, Pattern::kNoRole);
    pattern.setRole (17, static_cast<int> (style::Role::hat));
    CHECK (preview::rowsOfPiece (pattern, style::Piece::hihat) == ((1u << 17) | (1u << style::roleRow (style::Role::hatOpen))));
    CHECK (preview::rolesOfRows (pattern, 1u << 17) == (1u << static_cast<int> (style::Role::hat)));
}

TEST (drummerpreview_plan_is_what_the_next_gesture_writes_and_writes_nothing)
{
    Pattern pattern;
    auto state = rockState();
    state.setLocked (0, style::roleRow (style::Role::snare), true);
    pattern.set (style::roleRow (style::Role::snare), 4, true); // a guide

    const auto before = pattern.getRaw (0, 0);
    const auto in = preview::inputFor (pattern, 0, &rock(), state);
    const auto plan = preview::planFor (in, live::controlsFrom (state, 0), state.recipe (0).seed);
    CHECK (pattern.getRaw (0, 0) == before); // asking writes nothing

    live::LiveGesture g;
    undo::SectionStacks stacks;
    live::oneShot (g, pattern, &rock(), state, stacks);
    CHECK (g.hasPlan() && g.lastPlan().sameAs (plan));
}

TEST (drummerpreview_reroll_prefers_a_figure_and_respects_the_role_mask)
{
    Pattern pattern;
    const auto& cinema = fixture::factory ("ballad-cinema-pulse-86");
    DrummerState state;
    live::chooseStyle (state.recipe (0), cinema);
    state.recipe (0).complexity = 0.64;
    state.recipe (0).intensity = 0.68;
    state.recipe (0).seed = 2902;
    state.fills[0] = 1.0;
    pattern.setNumStepsAt (0, 64);
    live::LiveGesture gesture;
    undo::SectionStacks stacks;
    live::oneShot (gesture, pattern, &cinema, state, stacks);
    const auto in = preview::inputFor (pattern, 0, &cinema, state);
    const auto controls = live::controlsFrom (state, 0);
    const auto original = state.recipe (0).seed;
    const auto candidate = preview::rerollCandidate (pattern, 0, in, controls, original, 42, ~0u);
    CHECK (candidate.change == preview::Change::figures);
    CHECK (candidate.seed != original);
    const auto none = preview::rerollCandidate (pattern, 0, in, controls, original, 42, 0);
    CHECK (none.seed == original && none.change == preview::Change::nothing);
}

TEST (drummerpreview_sounding_pieces_and_guides)
{
    Pattern pattern;
    auto state = rockState();
    const auto in = preview::inputFor (pattern, 0, &rock(), state);
    const auto plan = preview::planFor (in, live::controlsFrom (state, 0), state.recipe (0).seed);
    const auto sounding = preview::soundingPieces (plan);
    CHECK ((sounding & pieceBit (style::Piece::kick)) != 0);
    CHECK ((sounding & pieceBit (style::Piece::snare)) != 0);
    CHECK ((sounding & ~state.recipe (0).pieces) == 0); // only pieces that are on

    // A locked snare row with a hit: it sounds (a guide), but the Drummer does not write it.
    state.setLocked (0, style::roleRow (style::Role::snare), true);
    pattern.set (style::roleRow (style::Role::snare), 4, true);
    const auto in2 = preview::inputFor (pattern, 0, &rock(), state);
    const auto plan2 = preview::planFor (in2, live::controlsFrom (state, 0), state.recipe (0).seed);
    CHECK ((preview::soundingPieces (plan2) & pieceBit (style::Piece::snare)) != 0);
    CHECK ((preview::soundingPieces (plan2, true) & pieceBit (style::Piece::snare)) == 0);

    // No style, or a length the Drummer does not write: an empty plan.
    const auto none = preview::inputFor (pattern, 0, nullptr, state);
    CHECK (preview::soundingPieces (preview::planFor (none, live::controlsFrom (state, 0), state.recipe (0).seed)) == 0);
}

TEST (drummerpreview_zone_of_a_piece_follows_the_pad)
{
    Pattern pattern;
    const auto state = rockState();
    const auto in = preview::inputFor (pattern, 0, &rock(), state);
    const auto controls = live::controlsFrom (state, 0);

    // The kick is in every anchor level of rock: it sounds everywhere on the pad.
    const auto kick = preview::zoneOf (in, controls, state.recipe (0).seed, style::Piece::kick, 10, 4);
    CHECK (kick.size() == 40);
    CHECK (std::find (kick.begin(), kick.end(), false) == kick.end());

    // Each cell agrees with a plan at that point, with the piece switched on (even if it is off in the state).
    auto off = controls;
    off.piece (style::Piece::crash).on = false;
    const auto crash = preview::zoneOf (in, off, state.recipe (0).seed, style::Piece::crash, 6, 3);

    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 6; ++c)
        {
            auto at = controls;
            at.piece (style::Piece::crash).on = true;
            at.complexity = (c + 0.5) / 6;
            at.intensity = (r + 0.5) / 3;
            const bool sounds = (preview::soundingPieces (preview::planFor (in, at, state.recipe (0).seed)) & pieceBit (style::Piece::crash)) != 0;
            CHECK (crash[static_cast<std::size_t> (r * 6 + c)] == sounds);
        }

    // Without a style there is no zone.
    const auto none = preview::zoneOf (preview::inputFor (pattern, 0, nullptr, state), controls, state.recipe (0).seed, style::Piece::kick, 4, 2);
    CHECK (none.size() == 8 && std::find (none.begin(), none.end(), true) == none.end());
}

TEST (drummerpreview_figure_notches_are_sorted_inside_the_pad)
{
    const auto state = rockState();
    const auto notches = preview::figureNotches (rock(), state.recipe (0).pieces);
    CHECK (! notches.empty());

    for (std::size_t i = 0; i < notches.size(); ++i)
    {
        CHECK (notches[i] > 0.0 && notches[i] < 1.0);

        if (i > 0)
            CHECK (notches[i] > notches[i - 1]);
    }

    // With no piece on, nothing changes along X.
    CHECK (preview::figureNotches (rock(), 0).empty());
}

TEST (drummerpreview_manner_notches_mark_where_the_figure_changes)
{
    Pattern pattern;
    const auto state = rockState();
    const auto in = preview::inputFor (pattern, 0, &rock(), state);
    const auto controls = live::controlsFrom (state, 0);

    // Each notch sits between two samples whose figures differ; between notches the figure stays the same.
    for (int p = 0; p < style::kNumPieces; ++p)
    {
        const auto piece = static_cast<style::Piece> (p);
        const auto notches = preview::mannerNotches (in, controls, state.recipe (0).seed, piece, 11);

        for (const double n : notches)
        {
            CHECK (n > 0.0 && n < 1.0);
            auto a = controls, b = controls;
            a.piece (piece).on = b.piece (piece).on = true;
            a.piece (piece).manner = -kMannerRange + (n - 0.05) * 2.0 * kMannerRange;
            b.piece (piece).manner = -kMannerRange + (n + 0.05) * 2.0 * kMannerRange;
            CHECK (preview::figureOf (preview::planFor (in, a, state.recipe (0).seed), piece) != preview::figureOf (preview::planFor (in, b, state.recipe (0).seed), piece));
        }
    }

    // Rock's hat changes figure somewhere along its way from the start point; a piece rock has no material for never does.
    CHECK (! preview::mannerNotches (in, controls, state.recipe (0).seed, style::Piece::hihat).empty()
           || ! preview::mannerNotches (in, controls, state.recipe (0).seed, style::Piece::kick).empty());
    CHECK (preview::mannerNotches (in, controls, state.recipe (0).seed, style::Piece::clap).empty());
}

TEST (drummerpreview_compare_tells_figures_from_velocities)
{
    DrumPlan a;
    a.length = 16;
    auto b = a;
    CHECK (preview::compare (a, b) == preview::Change::nothing);

    a.rows[0][0] = { true, 100, 'x', Origin::anchor, 0 };
    b.rows[0][0] = { true, 90, 'x', Origin::anchor, 0 };
    CHECK (preview::compare (a, b) == preview::Change::velocitiesOnly);

    b.rows[0][0].symbol = 'X';
    CHECK (preview::compare (a, b) == preview::Change::figures);
    CHECK (preview::compare (a, b, ~1u) == preview::Change::nothing); // row 0 left out

    b = a;
    b.rows[4][3] = { true, 80, 'x', Origin::level, 0 };
    CHECK (preview::compare (a, b) == preview::Change::figures);
    CHECK (preview::compare (a, b, 1u) == preview::Change::nothing);
}

TEST (drummerpreview_where_a_silent_piece_sounds)
{
    Pattern pattern;
    auto state = rockState();
    const auto in = preview::inputFor (pattern, 0, &rock(), state);

    // A piece that sounds at the point: here.
    auto controls = live::controlsFrom (state, 0);
    CHECK (preview::whereItSounds (in, controls, state.recipe (0).seed, style::Piece::kick).kind == preview::Where::Kind::here);

    // Every piece rock has: if it is silent at the point, the stretch it reports really sounds, at its ends.
    for (int p = 0; p < style::kNumPieces; ++p)
    {
        const auto piece = static_cast<style::Piece> (p);
        const auto w = preview::whereItSounds (in, controls, state.recipe (0).seed, piece);

        if (w.kind != preview::Where::Kind::alongY && w.kind != preview::Where::Kind::alongX)
            continue;

        CHECK (w.from <= w.to);

        for (const double v : { w.from, w.to })
        {
            auto at = controls;
            at.piece (piece).on = true;
            (w.kind == preview::Where::Kind::alongY ? at.intensity : at.complexity) = v;
            CHECK ((preview::soundingPieces (preview::planFor (in, at, state.recipe (0).seed), true) & (1u << p)) != 0);
        }
    }

    // A piece the style has no material for sounds nowhere.
    CHECK (preview::whereItSounds (in, controls, state.recipe (0).seed, style::Piece::clap).kind == preview::Where::Kind::elsewhere);
}
