#include "check.h"
#include "drummer_fixture.h"

#include "Parts.h"
#include "PatternState.h"

// Adding, duplicating and deleting song parts, each with its own Drummer recipe  and groove.

using namespace trado;

namespace
{
/** The recipe part `original` starts with: its own style, pad and seed; part 2 is manual (no recipe). */
drummer::Recipe recipeOf (int original)
{
    drummer::Recipe r;

    if (original == 2)
        return r;

    r.style = "style-" + std::to_string (original);
    r.complexity = 0.2 * (original + 1);
    r.intensity = 0.9 - 0.1 * original;
    r.seed = 100u + static_cast<std::uint64_t> (original);
    r.pieces = 1u << original;
    r.manners[static_cast<std::size_t> (original)] = 0.25;
    return r;
}

/** The groove part `original` starts with: every value its own. */
groove::Settings grooveOf (int original)
{
    return { 50 + 5 * original, original, 2 * original, 100 + original, original, 40 + 10 * original, 10 + 5 * original, (original + 3) % rate::kCount }; // the pattern rate too
}

struct Song
{
    Pattern pattern;
    drummer::DrummerState drummer;
    undo::SectionStacks stacks;

    Song()
    {
        // Parts 0..3, each with a different hit, name, length, recipe (part 2 is manual), lock, wheel and a one-edit history.
        for (int slot = 0; slot < 4; ++slot)
        {
            pattern.setSelectedPattern (slot);
            pattern.set (slot, slot, true);
            pattern.setPatternName (slot, "P" + std::to_string (slot));
            pattern.setNumStepsAt (slot, slot == 1 ? 32 : 16);
            drummer.locks[static_cast<std::size_t> (slot)] = 1u << slot;
            drummer.fills[static_cast<std::size_t> (slot)] = 0.1 * (slot + 1);
            drummer.recipe (slot) = recipeOf (slot);
            pattern.setGrooveAt (slot, grooveOf (slot));
            undo::Edit e;
            e.push_back ({ undo::Kind::cell, slot, slot, cell::kDefault, cell::kOnBit });
            stacks[static_cast<std::size_t> (slot)].push (e);
        }

        pattern.setNumParts (4);
        drummer::fixture::own (drummer); // the song carries the styles its recipes name
    }
};

bool holds (const Pattern& p, drummer::DrummerState& d, undo::SectionStacks& st, int slot, int original)
{
    return (p.getRawAt (slot, original, original) & cell::kOnBit) != 0 && p.getPatternName (slot) == "P" + std::to_string (original)
        && p.getNumStepsAt (slot) == (original == 1 ? 32 : 16) && d.locks[static_cast<std::size_t> (slot)] == (1u << original)
        && d.fills[static_cast<std::size_t> (slot)] == 0.1 * (original + 1) && st[static_cast<std::size_t> (slot)].size() == 1
        && d.recipe (slot) == recipeOf (original) && d.hasRecipe (slot) == (original != 2) && p.getGrooveAt (slot) == grooveOf (original);
}
} // namespace

TEST (parts_insert_a_blank_part_after_another_moves_the_later_ones_up)
{
    Song s;
    const int at = parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, 1);
    CHECK (at == 2 && s.pattern.getNumParts() == 5);
    CHECK (holds (s.pattern, s.drummer, s.stacks, 0, 0) && holds (s.pattern, s.drummer, s.stacks, 1, 1));
    CHECK (holds (s.pattern, s.drummer, s.stacks, 3, 2) && holds (s.pattern, s.drummer, s.stacks, 4, 3));

    CHECK (! s.pattern.hasSteps (2) && s.pattern.getPatternName (2).empty() && s.pattern.getNumStepsAt (2) == kDefaultSteps);
    CHECK (s.drummer.locks[2] == 0 && s.drummer.fills[2] == 0.0 && s.stacks[2].size() == 0);
    CHECK (! s.drummer.hasRecipe (2) && s.drummer.recipe (2).isDefault()); // a new part is manual
    CHECK (s.drummer.recipe (3) == recipeOf (2) && s.drummer.recipe (4) == recipeOf (3)); // the recipes moved up with their parts
    CHECK (s.drummer.recipe (5).isDefault());
}

TEST (parts_insert_after_the_last_and_before_the_first)
{
    Song s;
    CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, 3) == 4 && s.pattern.getNumParts() == 5);
    CHECK (holds (s.pattern, s.drummer, s.stacks, 3, 3) && ! s.pattern.hasSteps (4));
    CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, -1) == 0 && s.pattern.getNumParts() == 6);
    CHECK (! s.pattern.hasSteps (0) && holds (s.pattern, s.drummer, s.stacks, 1, 0) && holds (s.pattern, s.drummer, s.stacks, 4, 3));
}

TEST (parts_duplicate_copies_the_midi_the_cell_locks_the_name_the_lock_and_the_wheel_but_not_the_history)
{
    Song s;
    s.pattern.setCellLockedAt (2, 2, 2, true);
    const int copy = parts::duplicate (s.pattern, s.drummer, s.stacks, 2);
    CHECK (copy == 3 && s.pattern.getNumParts() == 5);
    CHECK (s.pattern.getRawAt (3, 2, 2) == s.pattern.getRawAt (2, 2, 2) && s.pattern.getCellLockedAt (3, 2, 2));
    CHECK (s.pattern.getPatternName (3) == "P2" && s.pattern.getNumStepsAt (3) == 16);
    CHECK (s.drummer.locks[3] == s.drummer.locks[2] && s.drummer.fills[3] == s.drummer.fills[2]);
    CHECK (s.stacks[3].size() == 0 && s.stacks[2].size() == 1);
    CHECK (s.drummer.recipe (3) == s.drummer.recipe (2) && ! s.drummer.hasRecipe (3)); // a copy of a manual part is manual

    // Duplicating a part with a recipe copies the recipe; changing the copy's recipe leaves the original's alone.
    const int other = parts::duplicate (s.pattern, s.drummer, s.stacks, 1);
    CHECK (other == 2 && s.drummer.recipe (2) == recipeOf (1) && s.drummer.recipe (1) == recipeOf (1));
    CHECK (s.drummer.recipe (4) == recipeOf (2) && s.drummer.recipe (5) == recipeOf (3)); // the later ones moved up with their recipes
    s.drummer.recipe (2).complexity = 0.01;
    CHECK (s.drummer.recipe (1) == recipeOf (1));
    s.drummer.recipe (2) = recipeOf (1);
    CHECK (holds (s.pattern, s.drummer, s.stacks, 5, 3) && s.pattern.getNumParts() == 6);
    parts::remove (s.pattern, s.drummer, s.stacks, 2);
    CHECK (holds (s.pattern, s.drummer, s.stacks, 4, 3)); // the old last part moved up

    // Editing the copy leaves the original alone.
    s.pattern.setRawAt (3, 2, 2, cell::kDefault);
    CHECK ((s.pattern.getRawAt (2, 2, 2) & cell::kOnBit) != 0);
    CHECK (parts::duplicate (s.pattern, s.drummer, s.stacks, 9) == -1);
}

TEST (parts_remove_shifts_the_later_ones_down_and_blanks_the_freed_slot)
{
    Song s;
    CHECK (parts::remove (s.pattern, s.drummer, s.stacks, 1) && s.pattern.getNumParts() == 3);
    CHECK (holds (s.pattern, s.drummer, s.stacks, 0, 0) && holds (s.pattern, s.drummer, s.stacks, 1, 2) && holds (s.pattern, s.drummer, s.stacks, 2, 3));
    CHECK (! s.pattern.hasSteps (3) && s.pattern.getPatternName (3).empty() && s.drummer.locks[3] == 0 && s.drummer.fills[3] == 0.0 && s.stacks[3].size() == 0);
    CHECK (s.drummer.recipe (1) == recipeOf (2) && ! s.drummer.hasRecipe (1) && s.drummer.recipe (3).isDefault()); // the freed slot keeps no recipe

    CHECK (parts::remove (s.pattern, s.drummer, s.stacks, 2) && s.pattern.getNumParts() == 2);
    CHECK (parts::remove (s.pattern, s.drummer, s.stacks, 0) && s.pattern.getNumParts() == 1);
    CHECK (! parts::remove (s.pattern, s.drummer, s.stacks, 0) && s.pattern.getNumParts() == 1); // the last part stays
    CHECK (! parts::canRemove (s.pattern));
    CHECK (! parts::remove (s.pattern, s.drummer, s.stacks, 5));
}

TEST (parts_there_is_room_for_exactly_kNumPatterns)
{
    Song s;

    while (parts::canAdd (s.pattern))
        CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, s.pattern.getNumParts() - 1) >= 0);

    CHECK (s.pattern.getNumParts() == kNumPatterns);
    CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, 0) == -1 && parts::duplicate (s.pattern, s.drummer, s.stacks, 0) == -1);
    CHECK (s.pattern.getNumParts() == kNumPatterns);
}

TEST (parts_the_number_of_parts_is_saved_and_a_part_with_content_always_exists)
{
    Song s;
    parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, 3);
    parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, 4); // two empty parts at the end

    juce::MemoryBlock block;
    state::write (s.pattern, block);
    Pattern back;
    CHECK (state::read (back, block.getData(), static_cast<int> (block.getSize())));
    CHECK (back.getNumParts() == 6); // empty parts are still parts

    Pattern fewer; // a state that never said "parts" but has content in part 9
    fewer.setNumParts (1);
    fewer.setSelectedPattern (9);
    fewer.set (0, 0, true);
    state::write (fewer, block);
    Pattern loaded;
    CHECK (state::read (loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (loaded.getNumParts() == 10 && loaded.getSelectedPattern() == 9);

    CHECK (! Pattern().setNumParts (0) && ! Pattern().setNumParts (kNumPatterns + 1));
}

TEST (parts_every_structure_change_moves_the_recipe_with_its_part)
{
    Song s;

    // Insert before the first: every recipe moves up one slot, the new part 0 is manual.
    CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, -1) == 0);
    CHECK (! s.drummer.hasRecipe (0));

    for (int original = 0; original < 4; ++original)
        CHECK (holds (s.pattern, s.drummer, s.stacks, original + 1, original));

    // Delete the inserted part and the one that was part 1: the rest come back down with their recipes; the freed slots are manual.
    CHECK (parts::remove (s.pattern, s.drummer, s.stacks, 0) && parts::remove (s.pattern, s.drummer, s.stacks, 1));
    CHECK (holds (s.pattern, s.drummer, s.stacks, 0, 0) && holds (s.pattern, s.drummer, s.stacks, 1, 2) && holds (s.pattern, s.drummer, s.stacks, 2, 3));

    for (int slot = 3; slot < kNumPatterns; ++slot)
        CHECK (s.drummer.recipe (slot).isDefault());

    // copyPart moves the recipe too (the source is left as it was).
    parts::copyPart (s.pattern, s.drummer, s.stacks, 2, 5);
    CHECK (s.drummer.recipe (5) == recipeOf (3) && s.drummer.recipe (2) == recipeOf (3));
    parts::blankPart (s.pattern, s.drummer, s.stacks, 5);
    CHECK (s.drummer.recipe (5).isDefault() && ! s.drummer.hasRecipe (5));

    // What a save keeps: each part's recipe in its new place.
    juce::MemoryBlock block;
    state::write (s.pattern, s.drummer, block);
    Pattern back;
    drummer::DrummerState loaded;
    CHECK (state::read (back, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (loaded.recipe (0) == recipeOf (0) && loaded.recipe (1) == recipeOf (2) && loaded.recipe (2) == recipeOf (3) && loaded == s.drummer);
}

// --- Move earlier / later  ---------------------------------------------------------------------------------------------

TEST (parts_swap_exchanges_everything_that_belongs_to_the_two_parts)
{
    Song s;
    s.pattern.setCellLockedAt (1, 1, 1, true);
    s.pattern.setRawAt (3, kMaxRows - 1, kMaxSteps - 1, cell::pack (true, 77, 50, 2)); // a reserved row past the active ones travels too
    s.stacks[3].push ({ { undo::Kind::cell, 0, 5, cell::kDefault, cell::kOnBit } }); // part 3 has two edits

    CHECK (parts::swap (s.pattern, s.drummer, s.stacks, 1, 3));
    CHECK (s.pattern.getNumParts() == 4);
    CHECK (holds (s.pattern, s.drummer, s.stacks, 0, 0) && holds (s.pattern, s.drummer, s.stacks, 2, 2));

    // Part 1 now holds what part 3 had, and the other way round: cells, cell locks, length, name, recipe, lock, wheel and history.
    CHECK ((s.pattern.getRawAt (1, 3, 3) & cell::kOnBit) != 0 && (s.pattern.getRawAt (1, 1, 1) & cell::kOnBit) == 0);
    CHECK ((s.pattern.getRawAt (3, 1, 1) & cell::kOnBit) != 0 && s.pattern.getCellLockedAt (3, 1, 1) && ! s.pattern.getCellLockedAt (1, 1, 1));
    CHECK (s.pattern.getRawAt (1, kMaxRows - 1, kMaxSteps - 1) == cell::pack (true, 77, 50, 2) && s.pattern.getRawAt (3, kMaxRows - 1, kMaxSteps - 1) == cell::kDefault);
    CHECK (s.pattern.getNumStepsAt (1) == 16 && s.pattern.getNumStepsAt (3) == 32);
    CHECK (s.pattern.getPatternName (1) == "P3" && s.pattern.getPatternName (3) == "P1");
    CHECK (s.drummer.recipe (1) == recipeOf (3) && s.drummer.recipe (3) == recipeOf (1));
    CHECK (s.drummer.locks[1] == (1u << 3) && s.drummer.locks[3] == (1u << 1));
    CHECK (s.drummer.fills[1] == 0.1 * 4 && s.drummer.fills[3] == 0.1 * 2);
    CHECK (s.stacks[1].size() == 2 && s.stacks[3].size() == 1);

    // Undo follows the part: undoing in its new slot takes back its own last edit there.
    CHECK (undo::undoSection (s.pattern, s.stacks, 3));
    CHECK ((s.pattern.getRawAt (3, 1, 1) & cell::kOnBit) == 0 && (s.pattern.getRawAt (1, 3, 3) & cell::kOnBit) != 0);

    // Swapping back restores the first arrangement (the redo writes the edit's own bits, without the cell lock set by hand above).
    CHECK (undo::redoSection (s.pattern, s.stacks, 3));
    CHECK (parts::swap (s.pattern, s.drummer, s.stacks, 3, 1));
    CHECK (holds (s.pattern, s.drummer, s.stacks, 1, 1) && holds (s.pattern, s.drummer, s.stacks, 0, 0) && s.stacks[3].size() == 2);
    CHECK (s.pattern.getRawAt (3, kMaxRows - 1, kMaxSteps - 1) == cell::pack (true, 77, 50, 2));
}

TEST (parts_swap_refuses_the_same_part_and_parts_that_do_not_exist)
{
    Song s;
    const auto before = s.drummer;
    CHECK (! parts::swap (s.pattern, s.drummer, s.stacks, 2, 2));
    CHECK (! parts::swap (s.pattern, s.drummer, s.stacks, 0, 4));  // only 4 parts exist
    CHECK (! parts::swap (s.pattern, s.drummer, s.stacks, -1, 0));
    CHECK (! parts::swap (s.pattern, s.drummer, s.stacks, 0, kNumPatterns));
    CHECK (s.drummer == before);

    for (int slot = 0; slot < 4; ++slot)
        CHECK (holds (s.pattern, s.drummer, s.stacks, slot, slot));
}

TEST (parts_move_earlier_and_later_swap_with_the_neighbour_and_stop_at_the_ends)
{
    Song s;
    CHECK (parts::canMove (s.pattern, 1, -1) && parts::canMove (s.pattern, 1, 1) && parts::canMove (s.pattern, 3, -1));
    CHECK (! parts::canMove (s.pattern, 0, -1) && ! parts::canMove (s.pattern, 3, 1) && ! parts::canMove (s.pattern, 1, 2) && ! parts::canMove (s.pattern, 1, 0));
    CHECK (! parts::canMove (s.pattern, 4, -1)); // not a part

    CHECK (parts::move (s.pattern, s.drummer, s.stacks, 0, -1) == -1 && parts::move (s.pattern, s.drummer, s.stacks, 3, 1) == -1);
    CHECK (parts::move (s.pattern, s.drummer, s.stacks, 1, 2) == -1 && parts::move (s.pattern, s.drummer, s.stacks, 1, 0) == -1);

    for (int slot = 0; slot < 4; ++slot)
        CHECK (holds (s.pattern, s.drummer, s.stacks, slot, slot));

    // Part 0 walks to the end, one step at a time; the others move down one place each.
    int at = 0;

    for (int step = 0; step < 3; ++step)
    {
        const int next = parts::move (s.pattern, s.drummer, s.stacks, at, 1);
        CHECK (next == at + 1);
        at = next;
    }

    CHECK (at == 3 && holds (s.pattern, s.drummer, s.stacks, 3, 0));
    CHECK (holds (s.pattern, s.drummer, s.stacks, 0, 1) && holds (s.pattern, s.drummer, s.stacks, 1, 2) && holds (s.pattern, s.drummer, s.stacks, 2, 3));

    // And back to the front with Move earlier.
    while (at > 0)
        at = parts::move (s.pattern, s.drummer, s.stacks, at, -1);

    for (int slot = 0; slot < 4; ++slot)
        CHECK (holds (s.pattern, s.drummer, s.stacks, slot, slot));

    // With all 32 parts there is no free slot, and none is needed.
    while (parts::canAdd (s.pattern))
        parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, s.pattern.getNumParts() - 1);

    CHECK (s.pattern.getNumParts() == kNumPatterns);
    CHECK (parts::move (s.pattern, s.drummer, s.stacks, 3, 1) == 4 && holds (s.pattern, s.drummer, s.stacks, 4, 3) && ! s.pattern.hasSteps (3));
    CHECK (parts::move (s.pattern, s.drummer, s.stacks, kNumPatterns - 1, 1) == -1);
}

TEST (parts_the_selection_follows_the_moved_part)
{
    CHECK (parts::followSwap (2, 2, 3) == 3 && parts::followSwap (3, 2, 3) == 2 && parts::followSwap (0, 2, 3) == 0);

    Song s;
    s.pattern.setSelectedPattern (2);
    const int to = parts::move (s.pattern, s.drummer, s.stacks, 2, -1);
    s.pattern.setSelectedPattern (parts::followSwap (s.pattern.getSelectedPattern(), 2, to));
    CHECK (to == 1 && s.pattern.getSelectedPattern() == 1 && s.pattern.getPatternName (s.pattern.getSelectedPattern()) == "P2");
    CHECK (! s.drummer.hasRecipe (1) && s.drummer.hasRecipe (2)); // the manual part moved; part 1's recipe went to slot 2
}

TEST (parts_a_moved_arrangement_round_trips_through_the_state)
{
    Song s;
    CHECK (parts::move (s.pattern, s.drummer, s.stacks, 2, 1) == 3);
    juce::MemoryBlock block;
    state::write (s.pattern, s.drummer, block);

    Pattern back;
    drummer::DrummerState loaded;
    undo::SectionStacks none;
    CHECK (state::read (back, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (loaded == s.drummer && back.getPatternName (2) == "P3" && back.getPatternName (3) == "P2");
    CHECK (loaded.hasRecipe (2) && ! loaded.hasRecipe (3) && loaded.recipe (2) == recipeOf (3));
    CHECK (back.getNumStepsAt (2) == 16 && (back.getRawAt (2, 3, 3) & cell::kOnBit) != 0 && (back.getRawAt (3, 2, 2) & cell::kOnBit) != 0);
    CHECK (back.getGrooveAt (2) == grooveOf (3) && back.getGrooveAt (3) == grooveOf (2)); // the groove went with its part
}

// the undo history travels with its part, so Cmd+Z of a Drummer gesture made before a move gives the recipe back where the part is now.
TEST (parts_a_recipe_undo_recorded_before_a_move_restores_the_part_where_it_went)
{
    Song s;
    s.pattern.setSelectedPattern (1);
    undo::SectionGesture g;
    g.begin (s.pattern, 1, &s.drummer);
    s.drummer.recipe (1).complexity = 0.05;
    s.drummer.recipe (1).seed = 4242;
    std::uint32_t rows = 0;
    CHECK (g.end (s.pattern, s.stacks, rows, &s.drummer));

    CHECK (parts::move (s.pattern, s.drummer, s.stacks, 1, 1) == 2); // part 1 is now at 2, part 2 (manual) at 1
    CHECK (s.drummer.recipe (2).seed == 4242 && ! s.drummer.hasRecipe (1));
    CHECK (undo::undoSection (s.pattern, s.stacks, 2, &s.drummer));
    CHECK (s.drummer.recipe (2) == recipeOf (1));
    CHECK (s.drummer.recipe (1) == recipeOf (2) && ! s.drummer.hasRecipe (1)); // the neighbour is left alone
}

// --- Groove per part  --------------------------------------------------------------------------------------------------

TEST (parts_a_new_part_takes_the_groove_of_its_neighbour_and_a_freed_slot_the_default)
{
    Song s;
    CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, 1) == 2);
    CHECK (s.pattern.getGrooveAt (2) == grooveOf (1) && ! s.drummer.hasRecipe (2) && ! s.pattern.hasSteps (2)); // empty and manual, with part 1's feel
    CHECK (holds (s.pattern, s.drummer, s.stacks, 3, 2) && holds (s.pattern, s.drummer, s.stacks, 4, 3));

    CHECK (parts::insertBlankAfter (s.pattern, s.drummer, s.stacks, -1) == 0);
    CHECK (s.pattern.getGrooveAt (0) == grooveOf (0)); // the first: the groove of the one after it

    CHECK (parts::remove (s.pattern, s.drummer, s.stacks, 0) && parts::remove (s.pattern, s.drummer, s.stacks, 2));
    CHECK (holds (s.pattern, s.drummer, s.stacks, 2, 2) && holds (s.pattern, s.drummer, s.stacks, 3, 3));

    for (int slot = 4; slot < kNumPatterns; ++slot)
        CHECK (s.pattern.getGrooveAt (slot) == groove::Settings {}); // the freed slots go back to the default

    CHECK (parts::duplicate (s.pattern, s.drummer, s.stacks, 3) == 4 && s.pattern.getGrooveAt (4) == grooveOf (3));
    parts::copyPart (s.pattern, s.drummer, s.stacks, 1, 6);
    CHECK (s.pattern.getGrooveAt (6) == grooveOf (1) && s.pattern.getGrooveAt (1) == grooveOf (1));
    parts::blankPart (s.pattern, s.drummer, s.stacks, 6);
    CHECK (s.pattern.getGrooveAt (6) == groove::Settings {});
}

TEST (parts_apply_to_all_parts_gives_every_existing_part_the_groove_of_one)
{
    Song s;
    CHECK (parts::grooveDiffers (s.pattern, 2));
    CHECK (parts::applyGrooveToAll (s.pattern, 2) == 3);

    for (int slot = 0; slot < 4; ++slot)
        CHECK (s.pattern.getGrooveAt (slot) == grooveOf (2));

    CHECK (s.pattern.getGrooveAt (4) == groove::Settings {}); // a slot that is not a part keeps the default
    CHECK (! parts::grooveDiffers (s.pattern, 0) && parts::applyGrooveToAll (s.pattern, 0) == 0);
    CHECK (parts::applyGrooveToAll (s.pattern, kNumPatterns) == 0 && parts::applyGrooveToAll (s.pattern, -1) == 0);

    // Only the groove: cells, names, recipes and the rest stay where they were.
    CHECK ((s.pattern.getRawAt (3, 3, 3) & cell::kOnBit) != 0 && s.pattern.getPatternName (1) == "P1" && s.drummer.recipe (1) == recipeOf (1));
}
