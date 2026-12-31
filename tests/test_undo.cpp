#include "check.h"

#include "Undo.h"
#include "GrooveUndo.h"
#include "Parts.h"

using namespace trado;
using namespace trado::undo;

namespace
{
Edit editOf (int voice, int step, std::uint32_t before, std::uint32_t after)
{
    return { Change { Kind::cell, voice, step, before, after } };
}
} // namespace

TEST (pattern_raw_cell_round_trips_with_the_reserved_bits)
{
    Pattern p;
    const std::uint32_t bits = cell::pack (true, 77, 33, 3) | cell::kAccentMask | (5u << cell::kConditionShift);
    p.setRaw (2, 9, bits);
    CHECK (p.getRaw (2, 9) == bits);
    CHECK (p.get (2, 9) && p.getVelocity (2, 9) == 77 && p.getChance (2, 9) == 33 && p.getRepeat (2, 9) == 3);
    CHECK (p.getRaw (-1, 0) == cell::kDefault);
    p.setRaw (99, 0, 1u); // ignored
}

TEST (pattern_setCell_writes_all_four_values_and_keeps_the_reserved_bits)
{
    Pattern p;
    p.setRaw (1, 4, cell::kDefault | cell::kAccentMask | (9u << cell::kConditionShift));
    CHECK (p.setCell (1, 4, { true, 10, 20, 4 }));
    CHECK (p.get (1, 4) && p.getVelocity (1, 4) == 10 && p.getChance (1, 4) == 20 && p.getRepeat (1, 4) == 4);
    CHECK ((p.getRaw (1, 4) & cell::kReservedMask) == (cell::kAccentMask | (9u << cell::kConditionShift)));

    CHECK (! p.setCell (1, 4, { true, 0, 20, 4 }));     // velocity 0 is invalid
    CHECK (! p.setCell (1, 4, { true, 10, 101, 4 }));
    CHECK (! p.setCell (1, 4, { true, 10, 20, 5 }));
    CHECK (! p.setCell (1, 99, { true, 10, 20, 4 }));
    CHECK (p.getVelocity (1, 4) == 10 && p.getChance (1, 4) == 20 && p.getRepeat (1, 4) == 4); // unchanged
}

TEST (undo_diff_of_an_untouched_pattern_is_empty)
{
    Pattern p;
    Snapshot snap;
    capture (p, snap);
    CHECK (diff (snap, p).empty());
}

TEST (undo_diff_finds_cells_and_track_settings)
{
    Pattern p;
    Snapshot snap;
    capture (p, snap);

    p.set (0, 3, true);
    p.setVelocity (5, 63, 12);
    p.setNote (2, 60);
    p.rotate (3, 5);
    p.setTrackRate (4, 6);
    p.setDirection (6, direction::kPingPong);
    p.setChoke (2, 5);
    p.setTrackNoteLength (7, 30);
    p.setLevel (9, 120);
    p.setNoteLength (80); // not covered: the global note length is a pattern setting, like swing
    p.setMute (1, true); // not covered: mute is not an edit

    const auto edit = diff (snap, p);
    CHECK (edit.size() == 9);

    int cells = 0, notes = 0, rotations = 0, rates = 0, directions = 0, chokes = 0, lengths = 0, levels = 0;

    for (const auto& c : edit)
    {
        cells += c.kind == Kind::cell;
        notes += c.kind == Kind::note;
        rotations += c.kind == Kind::rotation;
        rates += c.kind == Kind::rate;
        directions += c.kind == Kind::direction;
        chokes += c.kind == Kind::choke;
        lengths += c.kind == Kind::noteLength;
        levels += c.kind == Kind::level;
    }

    CHECK (cells == 2 && notes == 1 && rotations == 1 && rates == 1 && directions == 1 && chokes == 1 && lengths == 1 && levels == 1);
}

TEST (undo_apply_reverts_and_reapplies_everything_including_reserved_bits)
{
    Pattern p;
    p.setRaw (7, 0, cell::pack (true, 90, 50, 2) | cell::kAccentMask);
    Snapshot snap;
    capture (p, snap);
    const auto start = p.getRaw (7, 0);

    p.set (7, 0, false);
    p.setVelocity (7, 0, 5);
    p.setNote (7, 99);
    p.rotate (7, -3);
    p.setTrackRate (7, 1);
    p.setDirection (7, direction::kRandom);
    p.setCell (13, 63, { true, 1, 0, 4 });

    const auto after7 = p.getRaw (7, 0), after13 = p.getRaw (13, 63);
    const auto edit = diff (snap, p);

    apply (p, edit, true);
    CHECK (p.getRaw (7, 0) == start);
    CHECK (p.getRaw (13, 63) == cell::kDefault);
    CHECK (p.getNote (7) == kVoices[7].note);
    CHECK (p.getRotation (7) == 0 && p.getTrackRate (7) == rate::kFollowPattern && p.getDirection (7) == direction::kForward);

    apply (p, edit, false);
    CHECK (p.getRaw (7, 0) == after7 && p.getRaw (13, 63) == after13);
    CHECK (p.getNote (7) == 99 && p.getRotation (7) == kMaxSteps - 3 && p.getTrackRate (7) == 1 && p.getDirection (7) == direction::kRandom);
}

TEST (undo_stack_undo_and_redo_walk_the_history)
{
    UndoStack st;
    CHECK (! st.canUndo() && ! st.canRedo() && st.undo() == nullptr && st.redo() == nullptr);

    CHECK (st.push (editOf (0, 0, 1, 2)));
    CHECK (st.push (editOf (0, 1, 3, 4)));
    CHECK (st.size() == 2 && st.canUndo() && ! st.canRedo());

    const Edit* e = st.undo();
    CHECK (e != nullptr && (*e)[0].step == 1); // the latest first
    CHECK (st.canRedo());
    e = st.undo();
    CHECK (e != nullptr && (*e)[0].step == 0);
    CHECK (! st.canUndo() && st.undo() == nullptr);

    e = st.redo();
    CHECK (e != nullptr && (*e)[0].step == 0);
    e = st.redo();
    CHECK (e != nullptr && (*e)[0].step == 1);
    CHECK (! st.canRedo() && st.redo() == nullptr);
}

TEST (undo_stack_editing_after_undo_drops_the_redo_branch)
{
    UndoStack st;
    st.push (editOf (0, 0, 0, 1));
    st.push (editOf (0, 1, 0, 1));
    st.push (editOf (0, 2, 0, 1));
    st.undo();
    st.undo();
    CHECK (st.canRedo());

    CHECK (st.push (editOf (0, 9, 0, 1)));
    CHECK (! st.canRedo() && st.size() == 2); // only the first edit and the new one remain
    CHECK ((*st.undo())[0].step == 9);
    CHECK ((*st.undo())[0].step == 0);
}

TEST (undo_stack_ignores_empty_edits_and_keeps_the_redo_branch_then)
{
    UndoStack st;
    st.push (editOf (0, 0, 0, 1));
    st.undo();
    CHECK (! st.push (Edit {}));
    CHECK (st.canRedo() && st.size() == 1);
}

TEST (undo_stack_depth_is_limited_and_drops_the_oldest)
{
    UndoStack st (3);
    CHECK (st.maxDepth() == 3);

    for (int i = 0; i < 10; ++i)
        st.push (editOf (0, i, 0, 1));

    CHECK (st.size() == 3);
    CHECK ((*st.undo())[0].step == 9);
    CHECK ((*st.undo())[0].step == 8);
    CHECK ((*st.undo())[0].step == 7);
    CHECK (st.undo() == nullptr);

    CHECK (UndoStack().maxDepth() == 100);
    CHECK (UndoStack (0).maxDepth() == 1); // never zero
}

TEST (undo_stack_clear_forgets_everything)
{
    UndoStack st;
    st.push (editOf (0, 0, 0, 1));
    st.clear();
    CHECK (! st.canUndo() && ! st.canRedo() && st.size() == 0);
}

TEST (undo_history_stale_catches_a_state_load_made_while_the_editor_was_closed)
{
    // A load with the window open: the editor sees it directly and clears right away.
    CHECK (historyStale (1, 0));
    CHECK (! historyStale (1, 1));

    // Two loads while the window is closed (e.g. the host switches A/B states): still stale against the last cleared value,
    // and still stale after clearing once more against the earlier of the two.
    CHECK (historyStale (3, 1));
}

TEST (undo_covers_the_flam_bit_and_the_track_level)
{
    using namespace undo;
    Pattern p;
    p.set (2, 5, true);
    Snapshot snap;
    capture (p, snap);

    p.setFlam (2, 5, true);
    p.setLevel (4, 130);
    const auto edit = diff (snap, p);
    CHECK (edit.size() == 2);

    apply (p, edit, true);
    CHECK (! p.getFlam (2, 5) && p.get (2, 5) && p.getLevel (4) == 100);
    apply (p, edit, false);
    CHECK (p.getFlam (2, 5) && p.getLevel (4) == 130);
}

// --- Section-pinned undo  --------------------------------------------

TEST (undo_capture_diff_and_apply_of_an_explicit_slot_ignore_the_selected_one)
{
    Pattern p;
    p.setRawAt (1, 3, 4, cell::pack (true, 70, 100, 1));
    p.setSelectedPattern (2);

    Snapshot snap;
    capture (p, 1, snap);
    CHECK (snap.cells[static_cast<std::size_t> (3 * kMaxSteps + 4)] == cell::pack (true, 70, 100, 1));

    p.setRawAt (1, 0, 0, cell::pack (true, 90, 100, 1)); // slot B changes
    p.set (5, 5, true);                                  // the selected slot C changes too: not part of B's diff
    const auto edit = diff (snap, p, 1);
    CHECK (edit.size() == 1 && edit[0].kind == Kind::cell && edit[0].voice == 0 && edit[0].step == 0);

    apply (p, 1, edit, true);
    CHECK (p.getRawAt (1, 0, 0) == cell::kDefault && p.getRawAt (2, 5, 5) != cell::kDefault);
    apply (p, 1, edit, false);
    CHECK (p.getRawAt (1, 0, 0) == cell::pack (true, 90, 100, 1));

    // The overloads without a slot keep using the selected pattern.
    Snapshot sel;
    capture (p, sel);
    p.set (6, 6, true);
    const auto selEdit = diff (sel, p);
    CHECK (selEdit.size() == 1 && selEdit[0].voice == 6);
    apply (p, selEdit, true);
    CHECK (! p.getCellAt (2, 6, 6).on);

    // An invalid slot reads as empty and writes nothing.
    apply (p, 9, edit, true);
    CHECK (p.getRawAt (1, 0, 0) == cell::pack (true, 90, 100, 1));
}

TEST (undo_section_gesture_keeps_its_slot_when_the_selection_changes)
{
    Pattern p;
    SectionStacks stacks;

    // B already has an edit of its own in its history.
    p.setSelectedPattern (1);
    SectionGesture g;
    g.begin (p);
    CHECK (g.isOpen() && g.slot() == 1);
    p.setRawAt (1, 2, 2, cell::pack (true, 50, 100, 1));
    CHECK (g.end (p, stacks));
    CHECK (! g.isOpen() && stacks[1].size() == 1);
    const auto bCell = p.getRawAt (1, 2, 2);

    // A gesture starts in A; mid-gesture the selection moves to B (MIDI input); the gesture keeps writing A.
    p.setSelectedPattern (0);
    g.begin (p);
    p.setRawAt (g.slot(), 0, 0, cell::pack (true, 100, 100, 1));
    p.setSelectedPattern (1);
    p.setRawAt (g.slot(), 0, 4, cell::pack (true, 80, 100, 1));
    CHECK (g.end (p, stacks)); // ends with B selected

    CHECK (stacks[0].size() == 1 && stacks[1].size() == 1 && stacks[2].size() == 0 && stacks[3].size() == 0);
    CHECK (stacks[1].canUndo() && ! stacks[1].canRedo()); // B's history untouched

    // B's cells are those of B's own edit: the gesture wrote nothing there.
    int bDiffers = 0;

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            bDiffers += p.getRawAt (1, v, s) != ((v == 2 && s == 2) ? bCell : cell::kDefault);

    CHECK (bDiffers == 0);

    // Undoing A's section with B selected restores A and leaves B intact.
    CHECK (undoSection (p, stacks, 0));
    CHECK (p.getRawAt (0, 0, 0) == cell::kDefault && p.getRawAt (0, 0, 4) == cell::kDefault);
    CHECK (p.getRawAt (1, 2, 2) == bCell && stacks[1].canUndo());
    CHECK (! undoSection (p, stacks, 0));

    CHECK (redoSection (p, stacks, 0));
    CHECK (p.getRawAt (0, 0, 0) == cell::pack (true, 100, 100, 1) && p.getRawAt (0, 0, 4) == cell::pack (true, 80, 100, 1));
    CHECK (p.getRawAt (1, 2, 2) == bCell);

    // B's own edit still undoes in B.
    CHECK (undoSection (p, stacks, 1));
    CHECK (p.getRawAt (1, 2, 2) == cell::kDefault && p.getRawAt (0, 0, 0) == cell::pack (true, 100, 100, 1));
}

TEST (undo_section_gesture_without_changes_or_with_a_bad_slot_records_nothing)
{
    Pattern p;
    SectionStacks stacks;
    SectionGesture g;

    CHECK (! g.end (p, stacks)); // never begun

    g.begin (p, 3);
    p.setSelectedPattern (0);
    p.set (0, 0, true); // A changes, not D
    CHECK (! g.end (p, stacks));
    CHECK (stacks[3].size() == 0 && stacks[0].size() == 0);

    g.begin (p, kNumPatterns);
    CHECK (! g.isOpen() && g.slot() == -1);
    CHECK (! g.end (p, stacks));

    g.begin (p, 2);
    p.setRawAt (2, 1, 1, cell::pack (true, 10, 100, 1));
    g.cancel();
    CHECK (! g.end (p, stacks) && stacks[2].size() == 0);

    CHECK (! undoSection (p, stacks, -1) && ! redoSection (p, stacks, 4));
}

// a Drummer gesture records the recipe of its part, and undo gives it back with the cells.
TEST (undo_a_recipe_change_is_applied_only_with_the_drummer_state_and_to_its_part)
{
    Pattern p;
    drummer::DrummerState state;
    drummer::Recipe before, after;
    after.style = "rock";
    after.complexity = 0.8;
    state.recipe (2) = after;

    const Edit edit { recipeEdit (before, after) };
    apply (p, 2, edit, true); // without the state: nothing to restore it into
    CHECK (state.recipe (2) == after);
    apply (p, 2, edit, true, &state);
    CHECK (state.recipe (2) == before && ! state.hasRecipe (2));
    CHECK (state.recipe (0) == drummer::Recipe {} && state.recipe (3) == drummer::Recipe {});
    apply (p, 2, edit, false, &state);
    CHECK (state.recipe (2) == after);
    CHECK (cellRows (edit) == 0 && ! changesRows (edit));
}

TEST (undo_section_gesture_with_the_drummer_state_records_the_recipe_when_it_changed)
{
    Pattern p;
    SectionStacks stacks;
    drummer::DrummerState state;
    state.recipe (1).style = "rock";
    const auto original = state.recipe (1);

    // Only the recipe changes (a pad move that writes no cell): still one edit, and undoing it gives the pad back.
    SectionGesture g;
    g.begin (p, 1, &state);
    state.recipe (1).complexity = 0.9;
    std::uint32_t rows = 0;
    CHECK (g.end (p, stacks, rows, &state));
    CHECK (stacks[1].size() == 1 && rows == 0);
    CHECK (undoSection (p, stacks, 1, &state));
    CHECK (state.recipe (1) == original);
    CHECK (redoSection (p, stacks, 1, &state));
    CHECK (drummer::DrummerLimits::sameValue (state.recipe (1).complexity, 0.9));

    // Cells and recipe in one gesture: one edit restores both.
    g.begin (p, 1, &state);
    p.setRawAt (1, 0, 4, cell::pack (true, 90, 100, 1));
    state.recipe (1).seed = 77;
    CHECK (g.end (p, stacks, rows, &state));
    CHECK (stacks[1].size() == 2 && rows == 1u);
    CHECK (undoSection (p, stacks, 1, &state));
    CHECK (p.getRawAt (1, 0, 4) == cell::kDefault && state.recipe (1).seed == drummer::DrummerLimits::kDefaultSeed);

    // Nothing changed: nothing recorded. Begun without the state: the recipe is not part of the edit.
    g.begin (p, 1, &state);
    CHECK (! g.end (p, stacks, rows, &state));
    g.begin (p, 1);
    state.recipe (1).seed = 5;
    CHECK (! g.end (p, stacks, rows, &state));
}

TEST (groove_undo_drag_is_one_step_pinned_to_its_part_and_only_its_field)
{
    Pattern p;
    SectionStacks stacks;
    GrooveGesture g;
    g.begin (1);
    for (int v = 51; v <= 68; ++v)
        CHECK (g.set (p, GrooveField::swing, v));
    p.setHumanizeTimingAt (1, 12); // simultaneous host automation: excluded
    p.setSelectedPattern (2);
    CHECK (g.end (stacks));
    CHECK (stacks[1].size() == 1 && stacks[2].size() == 0);
    CHECK (undoSection (p, stacks, 1));
    CHECK (p.getSwingAt (1) == 50 && p.getHumanizeTimingAt (1) == 12);
    CHECK (redoSection (p, stacks, 1));
    CHECK (p.getSwingAt (1) == 68 && p.getSwingAt (2) == 50);
}

TEST (groove_undo_every_field_and_apply_to_all_restore_only_explicit_writes)
{
    Pattern p;
    SectionStacks stacks;
    GrooveGesture g;
    const auto original = p.getGrooveAt (0);
    const int values[] = { 66, 8, 4, 110, 9, 75, 35, 0 };
    g.begin (0);
    for (int f = 0; f < 8; ++f)
        CHECK (g.set (p, static_cast<GrooveField> (f), values[f]));
    CHECK (g.end (stacks));
    const auto changed = p.getGrooveAt (0);
    CHECK (undoSection (p, stacks, 0) && p.getGrooveAt (0) == original);
    CHECK (redoSection (p, stacks, 0) && p.getGrooveAt (0) == changed);
    for (int target : { 1, 2 })
    {
        g.begin (target);
        g.setAll (p, changed);
        CHECK (g.end (stacks) && stacks[target].size() == 1);
        CHECK (undoSection (p, stacks, target));
        CHECK (p.getGrooveAt (target) == original && p.getGrooveAt (0) == changed);
        CHECK (redoSection (p, stacks, target));
        CHECK (p.getGrooveAt (target) == changed);
    }
}

TEST (groove_automation_and_untouched_or_cancelled_gestures_create_no_steps)
{
    Pattern p;
    SectionStacks stacks;
    GrooveGesture g;
    g.begin (0);
    p.setSwing (61); // host writes with a gesture open but no UI write
    CHECK (! g.end (stacks) && stacks[0].size() == 0);
    g.begin (0);
    CHECK (! g.set (p, GrooveField::swing, 61));
    CHECK (! g.set (p, GrooveField::swing, 100));
    CHECK (! g.end (stacks));
    g.begin (0);
    g.set (p, GrooveField::swing, 70);
    g.set (p, GrooveField::swing, 61);
    CHECK (! g.end (stacks));
    SectionGesture cellGesture;
    cellGesture.begin (p);
    p.setSwing (73);
    CHECK (! cellGesture.end (p, stacks));
    g.begin (0);
    g.set (p, GrooveField::swing, 65);
    g.cancel();
    CHECK (! g.end (stacks));
}

TEST (groove_undo_history_follows_a_part_when_an_earlier_part_is_inserted_or_moved)
{
    Pattern p;
    drummer::DrummerState state;
    SectionStacks stacks;
    GrooveGesture g;
    g.begin (1);
    g.set (p, GrooveField::swing, 66);
    CHECK (g.end (stacks));
    CHECK (parts::insertBlankAfter (p, state, stacks, 0) == 1);
    CHECK (p.getSwingAt (2) == 66 && stacks[2].size() == 1);
    CHECK (undoSection (p, stacks, 2) && p.getSwingAt (2) == 50);
    CHECK (redoSection (p, stacks, 2) && p.getSwingAt (2) == 66);
    CHECK (parts::swap (p, state, stacks, 2, 3));
    CHECK (undoSection (p, stacks, 3) && p.getSwingAt (3) == 50 && p.getSwingAt (2) == 50);
}

TEST (groove_style_writes_share_the_cell_gesture_without_capturing_automation)
{
    Pattern p;
    SectionStacks stacks;
    SectionGesture edit;
    edit.begin (p, 0);
    edit.setGroove (p, GrooveField::swing, 61);
    edit.setGroove (p, GrooveField::swing, 66);
    p.setHumanizeTiming (15); // unrelated host parameter
    p.set (0, 0, true);
    CHECK (edit.end (p, stacks) && stacks[0].size() == 1);
    CHECK (undoSection (p, stacks, 0));
    CHECK (p.getSwing() == 50 && ! p.get (0, 0) && p.getHumanizeTiming() == 15);
    CHECK (redoSection (p, stacks, 0));
    CHECK (p.getSwing() == 66 && p.get (0, 0));
}

TEST (groove_undo_one_scroll_is_one_step_and_only_joins_its_own_field)
{
    Pattern p;
    SectionStacks stacks;
    GrooveGesture g;
    const auto event = [&] (GrooveField field, int value, bool continues)
    {
        g.begin (0);
        g.set (p, field, value);
        g.end (stacks, continues);
    };
    event (GrooveField::swing, 51, false);
    for (int v = 52; v <= 60; ++v)
        event (GrooveField::swing, v, true);
    CHECK (stacks[0].size() == 1);
    CHECK (undoSection (p, stacks, 0) && p.getSwing() == 50);
    event (GrooveField::swing, 55, true); // after an Undo there is nothing to continue
    CHECK (stacks[0].size() == 1 && undoSection (p, stacks, 0) && p.getSwing() == 50);
    CHECK (redoSection (p, stacks, 0) && p.getSwing() == 55);
    event (GrooveField::humanizeTiming, 9, true); // another field: its own step
    CHECK (stacks[0].size() == 2);
    event (GrooveField::swing, 57, false); // a later scroll: its own step
    CHECK (stacks[0].size() == 3);
    event (GrooveField::swing, 55, true); // scrolled back to where it started
    CHECK (stacks[0].size() == 2 && p.getSwing() == 55);
}
