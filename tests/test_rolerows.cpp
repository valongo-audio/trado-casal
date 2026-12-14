#include "check.h"
#include "drummer_fixture.h"

#include "DrummerNotices.h"
#include "DrummerPreview.h"
#include "Rows.h"

// Roles on rows: the Drummer speaks roles; a row may carry one and the Drummer writes only those rows.

using namespace trado;
using namespace trado::drummer;

namespace
{
const style::Style& rock() { return fixture::factory ("rock"); }

constexpr int kKick = static_cast<int> (style::Role::kick);
constexpr int kSnare = static_cast<int> (style::Role::snare);
constexpr int kHat = static_cast<int> (style::Role::hat);
constexpr int kOpenHat = static_cast<int> (style::Role::hatOpen);

bool rowHasHits (const Pattern& p, int row)
{
    for (int s = 0; s < p.getNumSteps(); ++s)
        if (p.get (row, s))
            return true;

    return false;
}

/** A pattern of 20 rows whose kick is on row 17 and whose row 0 is a plain row (no role). */
void kickOnRow17 (Pattern& p)
{
    p.setNumRows (20);
    p.setRole (0, Pattern::kNoRole);
    p.setRole (17, kKick);
}
} // namespace

TEST (rolerows_a_new_pattern_gives_each_default_row_its_role_and_other_rows_none)
{
    Pattern p;

    for (int row = 0; row < kDefaultRows; ++row)
        CHECK (p.getRole (row) == static_cast<int> (style::roleOfRow (row)) && p.getRowOfRole (p.getRole (row)) == row);

    for (int row = kDefaultRows; row < kMaxRows; ++row)
        CHECK (p.getRole (row) == Pattern::kNoRole);

    CHECK (p.getRoleRows() == (1u << kDefaultRows) - 1u);
    CHECK (p.getRole (-1) == Pattern::kNoRole && p.getRole (kMaxRows) == Pattern::kNoRole && p.getRowOfRole (Pattern::kNoRole) == -1);
}

TEST (rolerows_a_role_is_on_one_row_at_most_and_moving_it_frees_the_old_row)
{
    Pattern p;
    p.setNumRows (20);
    CHECK (p.setRole (18, kHat));
    CHECK (p.getRole (18) == kHat && p.getRole (4) == Pattern::kNoRole && p.getRowOfRole (kHat) == 18); // the hat left row 4

    CHECK (p.setRole (18, Pattern::kNoRole) && p.getRowOfRole (kHat) == -1);
    CHECK (! p.setRole (0, style::kNumRoles) && ! p.setRole (0, -2) && ! p.setRole (kMaxRows, kHat) && p.getRole (0) == static_cast<int> (style::Role::kick));

    // Only active rows count as "the row of a role"; the role stays stored on the inactive one.
    p.setRole (19, kHat);
    p.setNumRows (10);
    CHECK (p.getRowOfRole (kHat) == -1 && (p.getRoleRows() & (1u << 19)) == 0);
    p.setNumRows (20);
    CHECK (p.getRowOfRole (kHat) == 19);
}

TEST (rolerows_the_drummer_writes_the_row_that_carries_the_role_and_leaves_the_others_alone)
{
    Pattern p;
    kickOnRow17 (p);
    p.set (0, 5, true); // a hand-made hit on the plain row
    p.set (19, 3, true); // and on a plain row that never had a role

    const auto plan = generate (rock(), startControls (rock()), 7, 16);
    CHECK (plan.hits (style::Role::kick) > 0);
    CHECK (writePlan (p, plan) > 0);

    CHECK (rowHasHits (p, 17));
    for (int s = 0; s < 16; ++s)
        CHECK (p.get (17, s) == plan.at (style::Role::kick, s).on);

    CHECK (p.get (0, 5) && p.get (19, 3)); // rows without a role are not touched
    int others = 0;
    for (int s = 0; s < 16; ++s)
        others += (p.get (0, s) ? 1 : 0) + (p.get (19, s) ? 1 : 0);
    CHECK (others == 2);

    // The snare still lands on row 1; a role no row carries writes nothing anywhere.
    CHECK (rowHasHits (p, 1));
    Pattern q;
    q.setRole (1, Pattern::kNoRole);
    writePlan (q, plan);
    CHECK (! rowHasHits (q, 1) && rowHasHits (q, 0));
}

TEST (rolerows_protected_rows_and_guides_follow_the_roles)
{
    Pattern p;
    kickOnRow17 (p);
    p.set (17, 0, true);
    p.set (17, 8, true);
    p.setLocked (17, true); // Generate lock on the kick's row
    p.setLocked (0, true);  // ... and on a row the Drummer ignores
    p.set (0, 2, true);

    DrummerState state;
    live::chooseStyle (state.recipe (0), rock());
    CHECK (locks::protectedRows (p, 0, state) == (1u << 17));
    CHECK (locks::rowsWithHits (p, 0) == (1u << 17)); // the plain row has hits but the Drummer does not play it

    const auto guides = live::guidesFrom (p, 0, locks::protectedRows (p, 0, state));
    CHECK (guides.isProtected (style::Role::kick) && guides.isGuide (style::Role::kick, 16) && ! guides.isProtected (style::Role::snare));
    CHECK (guides.velocity[kKick][0] > 0 && guides.velocity[kKick][8] > 0 && guides.velocity[kKick][4] == 0);

    const auto rows = locks::planRows (p, 0, state);
    CHECK (rows.guides == (1u << 17) && rows.silences == 0);
    CHECK ((rows.rewritten & 1u) == 0 && (rows.rewritten & (1u << 1)) != 0 && locks::countRows (rows.rewritten) == kDefaultRows - 1); // the 14 roles are on 14 rows; one is kept

    // The next gesture keeps the guide and plays around it.
    live::LiveGesture gesture;
    undo::SectionStacks stacks;
    gesture.begin (p);
    gesture.update (p, &rock(), state, 0.0);
    CHECK (p.get (17, 0) && p.get (17, 8) && ! p.get (17, 4)); // untouched
    CHECK (p.get (0, 2)); // the plain row is not rewritten
}

TEST (rolerows_choke_style_and_notices_follow_the_rows)
{
    Pattern p;
    p.setNumRows (20);
    p.setRole (4, Pattern::kNoRole);
    p.setRole (16, kHat);
    p.setRole (5, Pattern::kNoRole);
    p.setRole (18, kOpenHat);
    p.setChoke (4, 0); // the old hat rows: plain now
    p.setChoke (5, 0);
    p.setChoke (16, 0);
    p.setChoke (18, 0);

    const auto st = rock();
    live::applyStyleChoke (p, st);

    if (! st.choke.empty())
        CHECK (p.getChoke (16) != 0 && p.getChoke (16) == p.getChoke (18) && p.getChoke (4) == 0 && p.getChoke (5) == 0);

    CHECK (live::contextFrom (p).chokeShared == (p.getChoke (16) != 0));
    p.setChoke (16, 0);
    p.setChoke (18, 0);
    CHECK (! live::contextFrom (p).chokeShared);

    // Without a hat on any row there is nothing to warn about.
    p.setRole (16, Pattern::kNoRole);
    CHECK (live::contextFrom (p).chokeShared);

    // The track-setting warnings name the row and carry its role.
    p.setRotation (16, 3);
    p.setRotation (18, 5);
    const auto ctx = live::contextFrom (p);
    CHECK (ctx.trackSettings.size() == 1 && ctx.trackSettings[0].row == 18 && ctx.trackSettings[0].role == kOpenHat);

    DrummerState state;
    live::chooseStyle (state.recipe (0), rock());
    const auto in = notices::inputFrom (p, 0, state, &rock());
    CHECK (in.roleRows[kHat] == -1 && in.roleRows[kOpenHat] == 18 && in.roleRows[kKick] == 0);
    CHECK ((in.pieceRows & (1u << 18)) != 0 && (in.pieceRows & (1u << 16)) == 0);
}

TEST (rolerows_preview_and_compare_speak_roles)
{
    Pattern p;
    kickOnRow17 (p);
    DrummerState state;
    live::chooseStyle (state.recipe (0), rock());

    const auto in = preview::inputFor (p, 0, &rock(), state);
    const auto plan = preview::planFor (in, live::controlsFrom (state, 0), state.recipe (0).seed);
    CHECK (plan.hits (style::Role::kick) > 0);
    CHECK (preview::rowsOfPiece (p, style::Piece::kick) == (1u << 17));
    CHECK (preview::rolesOfRows (p, 1u << 17) == (1u << kKick));

    auto other = plan;
    other.rows[kSnare][3] = { true, 80, 'x', Origin::level, 0 };
    CHECK (preview::compare (plan, other, preview::rolesOfRows (p, 1u << 17)) == preview::Change::nothing); // not in the kick's row
    CHECK (preview::compare (plan, other, preview::rolesOfRows (p, 1u << 1)) == preview::Change::figures);
}

TEST (rows_reset_track_settings_puts_a_new_instances_back)
{
    // Bugs 18 and 19: loading a whole song or starting a new one brings the musical track settings back to a fresh instance's, and leaves the rows and the instrument's setup (level, choke, offset, channel).
    Pattern p;
    Pattern fresh;

    for (int r = 0; r < p.getNumRows(); ++r)
    {
        p.setDirection (r, direction::kRandom);
        p.setTrackRate (r, rate::kDefault);
        p.setRotation (r, 3);
        p.setChoke (r, 5);
        p.setLevel (r, 40);
        p.setTrackSwing (r, 60);
        p.setTrackOffset (r, 12);
        p.setLocked (r, true);
    }

    p.setMute (2, true);
    rows::resetTrackSettings (p);

    for (int r = 0; r < p.getNumRows(); ++r)
    {
        CHECK (p.getDirection (r) == fresh.getDirection (r) && p.getTrackRate (r) == fresh.getTrackRate (r) && p.getRotation (r) == fresh.getRotation (r));
        CHECK (p.getTrackSwing (r) == fresh.getTrackSwing (r) && p.getLocked (r) == fresh.getLocked (r));
        CHECK (p.getChoke (r) == 5 && p.getLevel (r) == 40 && p.getTrackOffset (r) == 12); // the instrument's setup stays
        CHECK (p.getNote (r) == fresh.getNote (r) && p.getRole (r) == fresh.getRole (r));
    }

    CHECK (p.getMute (2)); // mute and solo are not track settings of the song
}
