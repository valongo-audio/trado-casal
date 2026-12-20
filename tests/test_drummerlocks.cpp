#include "check.h"
#include "drummer_fixture.h"

#include "DrummerLive.h"
#include "DrummerLocks.h"

// Drummer locks per section and the automatic lock: protected = Drummer lock of the section or Generate lock;
// protected with hits = guide, protected without hits = decided silence; the dice rewrites only the rest; a hand edit locks its rows
// only in the Drummer view; the lock is not part of undo.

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

constexpr std::uint32_t bit (int row) { return 1u << row; }

const int kick = style::roleRow (style::Role::kick);
const int snare = style::roleRow (style::Role::snare);
const int hat = style::roleRow (style::Role::hat);
const int ride = style::roleRow (style::Role::ride);
} // namespace

TEST (drummerlocks_protected_is_the_sections_drummer_lock_or_the_generate_lock)
{
    Pattern p;
    DrummerState s;
    CHECK (locks::protectedRows (p, 0, s) == 0);

    s.setLocked (0, snare, true); // Drummer lock of section A only
    p.setLocked (ride, true);     // Generate lock: the four sections
    CHECK (locks::protectedRows (p, 0, s) == (bit (snare) | bit (ride)));
    CHECK (locks::protectedRows (p, 1, s) == bit (ride));
    CHECK (locks::drummerLockedRows (s, 0) == bit (snare));
    CHECK (locks::drummerLockedRows (s, 7) == 0); // invalid slot
    CHECK (locks::generateLockedRows (p) == bit (ride));
    CHECK (live::protectedRows (p, 0, s) == locks::protectedRows (p, 0, s)); // the live writer uses the same rule
}

TEST (drummerlocks_protected_rows_with_hits_are_guides_and_empty_ones_are_silences)
{
    const auto plan = locks::planRows (bit (kick) | bit (snare), bit (kick) | bit (hat));
    CHECK (plan.protectedRows == (bit (kick) | bit (snare)));
    CHECK (plan.guides == bit (kick));    // protected with hits
    CHECK (plan.silences == bit (snare)); // protected and empty
    CHECK (plan.rewritten == (DrummerState::kAllRows & ~(bit (kick) | bit (snare))));
    CHECK ((plan.guides | plan.silences | plan.rewritten) == DrummerState::kAllRows);
    CHECK (locks::countRows (plan.rewritten) == kMaxRows - 2);

    // Hits beyond the section's length do not make a guide (the phrase is the pattern's length).
    Pattern p;
    p.setRawAt (0, kick, 20, cell::pack (true, 90, 100, 1)); // A has 16 steps
    p.setRawAt (0, hat, 3, cell::pack (true, 90, 100, 1));
    CHECK (locks::rowsWithHits (p, 0) == bit (hat));
    DrummerState s;
    s.setLocked (0, kick, true);
    s.setLocked (0, hat, true);
    const auto fromPattern = locks::planRows (p, 0, s);
    CHECK (fromPattern.guides == bit (hat) && fromPattern.silences == bit (kick));
}

TEST (drummerlocks_a_drummer_locked_row_is_a_guide_in_its_section_and_rewritten_in_the_others)
{
    Pattern p;
    undo::SectionStacks stacks;
    auto state = rockState();
    const auto guideCell = cell::pack (true, 66, 50, 2);

    // A and B hold the same hand-made kick; only A has it locked.
    for (int slot : { 0, 1 })
    {
        p.setRawAt (slot, kick, 0, guideCell);
        p.setRawAt (slot, kick, 7, guideCell);
    }

    state.setLocked (0, kick, true);
    state.setLocked (0, snare, true); // a decided silence in A

    live::LiveGesture g;
    CHECK (live::oneShot (g, p, &rock(), state, stacks));
    const auto& plan = g.lastPlan();
    CHECK (plan.at (style::Role::kick, 7).origin == Origin::guide); // the generator saw it as a guide
    CHECK (plan.hits (style::Role::snare) == 0);

    for (int s = 0; s < kMaxSteps; ++s)
    {
        const auto want = (s == 0 || s == 7) ? guideCell : cell::kDefault;
        CHECK (p.getRawAt (0, kick, s) == want); // untouched, chance and repeat included
        CHECK (p.getRawAt (0, snare, s) == cell::kDefault);
    }

    // In B nothing is locked: the same gesture rewrites the kick with the Drummer's own cells.
    p.setSelectedPattern (1);
    state.recipe (1) = state.recipe (0); // B has the same recipe
    CHECK (live::oneShot (g, p, &rock(), state, stacks));
    CHECK (p.getRawAt (1, kick, 7) != guideCell);
    CHECK (p.getRawAt (1, kick, 0) != guideCell); // the Drummer's own cell: chance 100, repeat 1
}

TEST (drummerlocks_the_dice_rewrites_only_the_rows_that_are_not_protected)
{
    Pattern p;
    undo::SectionStacks stacks;
    auto state = rockState();
    state.recipe (0).complexity = 0.9;
    state.recipe (0).intensity = 0.8;
    live::LiveGesture g;
    CHECK (live::oneShot (g, p, &rock(), state, stacks)); // the Drummer writes the whole kit

    // Lock the hat (with hits: a guide) and roll the dice until something changes elsewhere.
    state.setLocked (0, hat, true);
    std::array<std::uint32_t, kMaxSteps> hatBefore {};
    for (int s = 0; s < kMaxSteps; ++s)
        hatBefore[static_cast<std::size_t> (s)] = p.getRawAt (0, hat, s);

    bool changed = false;

    for (int roll = 0; roll < 12 && ! changed; ++roll)
    {
        state.recipe (0).seed = live::nextSeed (state.recipe (0).seed, static_cast<std::uint64_t> (roll) * 7919u);
        changed = live::oneShot (g, p, &rock(), state, stacks);

        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getRawAt (0, hat, s) == hatBefore[static_cast<std::size_t> (s)]);
    }

    CHECK (changed); // the dice did rewrite the other rows
}

TEST (drummerlocks_a_hand_edit_locks_its_rows_only_in_the_drummer_view)
{
    DrummerState s;
    CHECK (locks::autoLock (s, 0, bit (kick) | bit (hat), false) == 0); // Sequencer view: never
    CHECK (s.locks[0] == 0);

    CHECK (locks::autoLock (s, 2, bit (kick) | bit (hat), true) == (bit (kick) | bit (hat))); // Drummer view, section C
    CHECK (s.locks[2] == (bit (kick) | bit (hat)));
    CHECK (s.locks[0] == 0 && s.locks[1] == 0 && s.locks[3] == 0); // only that section

    CHECK (locks::autoLock (s, 2, bit (kick) | bit (snare), true) == bit (snare)); // only the new ones are reported
    CHECK (locks::autoLock (s, 2, 0, true) == 0);
    CHECK (locks::autoLock (s, -1, bit (kick), true) == 0);
    CHECK (locks::autoLock (s, 0, 1u << 20, true) == (1u << 20)); // any of the 32 reserved rows
    CHECK (s.isValid());

    // A click on the lock takes it off (and puts it back).
    CHECK (! locks::toggleLock (s, 2, kick));
    CHECK (! s.isLocked (2, kick));
    CHECK (locks::toggleLock (s, 2, kick));
}

TEST (drummerlocks_the_rows_of_a_hand_edit_come_from_its_cells_and_the_lock_survives_undo)
{
    Pattern p;
    undo::SectionStacks stacks;
    undo::SectionGesture edit;
    DrummerState s;

    // A grid gesture paints two cells of the snare and changes the hat's note: only cells count.
    edit.begin (p);
    p.set (snare, 2, true);
    p.set (snare, 9, true);
    p.setNote (hat, 44);
    std::uint32_t rows = 0;
    CHECK (edit.end (p, stacks, rows));
    CHECK (rows == bit (snare));
    CHECK (locks::autoLock (s, 0, rows, true) == bit (snare));

    // Undo puts the cells back; the Drummer lock is not part of undo and stays.
    CHECK (undo::undoSection (p, stacks, 0));
    CHECK (! p.get (snare, 2));
    CHECK (s.isLocked (0, snare));

    // A gesture that changes nothing reports no rows.
    edit.begin (p);
    CHECK (! edit.end (p, stacks, rows));
    CHECK (rows == 0);

    undo::Edit e { { undo::Kind::cell, kick, 0, 0, 1 }, { undo::Kind::rotation, ride, 0, 0, 3 }, { undo::Kind::cell, hat, 4, 0, 1 } };
    CHECK (undo::cellRows (e) == (bit (kick) | bit (hat)));
}

TEST (drummerlocks_the_panel_summary_names_what_the_next_gesture_keeps)
{
    CHECK (locks::summary (locks::planRows (0, 0)) == "Next gesture rewrites every track");
    CHECK (locks::summary (locks::planRows (DrummerState::kAllRows, 0)) == "Every track is locked: the Drummer writes nothing");
    CHECK (locks::summary (locks::planRows (bit (snare) | bit (hat), 0, (1u << kDefaultRows) - 1u)) == "Rewrites 12 \xc2\xb7 keeps SD, CH");
    CHECK (locks::rowNames (bit (0) | bit (1) | bit (2) | bit (3) | bit (4) | bit (5), 4) == "BD, SD, RS, CP +2");
}

TEST (drummerlocks_piece_card_lock_protects_all_rows_of_piece_across_reroll)
{
    Pattern p;
    undo::SectionStacks stacks;
    auto state = rockState();
    state.recipe (0).complexity = 0.85;
    state.recipe (0).intensity = 0.85;
    live::LiveGesture g;
    CHECK (live::oneShot (g, p, &rock(), state, stacks));

    const int oh = style::roleRow (style::Role::hatOpen);
    const std::uint32_t hatMask = bit (hat) | bit (oh);
    for (int row : { hat, oh })
        state.setLocked (0, row, true);

    CHECK ((locks::drummerLockedRows (state, 0) & hatMask) == hatMask);

    std::array<std::uint32_t, kMaxSteps> chBefore {}, ohBefore {};
    for (int s = 0; s < kMaxSteps; ++s)
    {
        chBefore[static_cast<std::size_t> (s)] = p.getRawAt (0, hat, s);
        ohBefore[static_cast<std::size_t> (s)] = p.getRawAt (0, oh, s);
    }

    state.recipe (0).seed = live::nextSeed (state.recipe (0).seed, 98765u);
    live::oneShot (g, p, &rock(), state, stacks);

    for (int s = 0; s < kMaxSteps; ++s)
    {
        CHECK (p.getRawAt (0, hat, s) == chBefore[static_cast<std::size_t> (s)]);
        CHECK (p.getRawAt (0, oh, s) == ohBefore[static_cast<std::size_t> (s)]);
    }
}
