#include "check.h"

#include "CasalUndo.h"

namespace
{
casal::PatternBank bank;
void resetBank() { bank.load (casal::PatternBank().snapshot()); }

casal::PartState stateOf (int i) { return { bank.slot (i).snapshot(), bank.recipe (i) }; }
std::array<casal::PartState, casal::kPatterns> all()
{
    std::array<casal::PartState, casal::kPatterns> a;
    for (int i = 0; i < casal::kPatterns; ++i)
        a[(size_t) i] = stateOf (i);
    return a;
}
// What the editor does about every tenth of a second.
bool tick (casal::PartHistory& h, int slot, bool mouseDown = false) { return h.settle (slot, stateOf (slot), mouseDown); }
} // namespace

TEST (casal_undo_a_settled_change_is_one_edit_and_a_drag_is_one_edit)
{
    resetBank();
    casal::PartHistory h;
    h.reset (all());
    CHECK (! tick (h, 0) && ! h.canUndo (0) && ! h.canRedo (0));

    // A drag: the cells change while the mouse is down, nothing is recorded; after the release it is one edit.
    bank.slot (0).setStep (casal::Gate, 3, 0);
    CHECK (! tick (h, 0, true));
    bank.slot (0).setStep (casal::Gate, 4, 1);
    CHECK (! tick (h, 0, true));
    CHECK (tick (h, 0) && h.size (0) == 1);                   // released and still: one edit
    CHECK (! tick (h, 0) && h.size (0) == 1);                 // nothing more

    // Undo goes back to before the drag, redo returns to after it.
    const auto before = stateOf (0);
    const auto* back = h.undo (0, before);
    CHECK (back != nullptr && back->snap.steps[casal::Gate][3] == 1 && back->snap.steps[casal::Gate][4] == 0); // as the demo had them
    bank.slot (0).load (back->snap);
    CHECK (! tick (h, 0) && ! tick (h, 0) && h.size (0) == 1 && ! h.canUndo (0) && h.canRedo (0)); // restoring is not a new edit
    const auto* again = h.redo (0);
    CHECK (again != nullptr && again->snap.steps[casal::Gate][3] == 0 && again->snap.steps[casal::Gate][4] == 1);
    bank.slot (0).load (again->snap);
    CHECK (! tick (h, 0) && ! tick (h, 0) && h.canUndo (0) && ! h.canRedo (0));
}

TEST (casal_undo_each_part_has_its_own_history_and_a_new_edit_drops_the_redo_branch)
{
    resetBank();
    casal::PartHistory h;
    h.reset (all());
    bank.slot (0).setStep (casal::Gate, 1, 1); tick (h, 0); tick (h, 0);
    bank.slot (2).setRoot (7); tick (h, 2); tick (h, 2);
    CHECK (h.canUndo (0) && h.canUndo (2) && ! h.canUndo (1));    // Undo in part 3 does not touch part 1
    const auto* a = h.undo (2, stateOf (2));
    CHECK (a != nullptr && a->snap.root == 0);
    bank.slot (2).load (a->snap);
    CHECK (h.canUndo (0) && ! h.canUndo (2) && h.canRedo (2));
    bank.slot (2).setRoot (5); tick (h, 2); tick (h, 2);           // a new edit after an undo
    CHECK (! h.canRedo (2) && h.canUndo (2) && h.size (2) == 1);

    // Undo asked while a change has not settled yet takes it as the edit.
    bank.slot (1).setStep (casal::Gate, 2, 1);
    const auto* b = h.undo (1, stateOf (1));
    CHECK (b != nullptr && b->snap.steps[casal::Gate][2] == 0);
}

TEST (casal_undo_reset_forgets_everything_and_the_depth_is_limited)
{
    resetBank();
    casal::PartHistory h;
    h.reset (all());
    for (int i = 0; i < (int) casal::PartHistory::kDepth + 10; ++i)
    {
        bank.slot (0).setSwing (51 + (i % 24));
        bank.slot (0).setVelocity (1 + (i % 127) + (i / 127));
        tick (h, 0); tick (h, 0);
    }
    CHECK (h.size (0) == casal::PartHistory::kDepth);
    h.reset (all());
    CHECK (! h.canUndo (0) && ! h.canRedo (0) && h.size (0) == 0);
    CHECK (! tick (h, 0));                                         // the state at the reset is the new origin
    CHECK (h.undo (0, stateOf (0)) == nullptr);
}

TEST (casal_snapshot_equality_sees_every_field)
{
    casal::Snapshot a, b;
    CHECK (a == b && ! (a != b));
    b.steps[casal::PitchA][5] = 3;           CHECK (a != b); b = a;
    b.locks[casal::Gate] = 1;                CHECK (a != b); b = a;
    b.chordDegree[2] = 4;                    CHECK (a != b); b = a;
    b.mode = 5;                              CHECK (a != b); b = a;
    b.voiceLeading = ! a.voiceLeading;       CHECK (a != b); b = a;
    b.pitchMode[1] = casal::PitchChord;      CHECK (a != b); b = a;
    CHECK (a == b);
}

TEST (casal_undo_a_recipe_change_is_an_edit_too)
{
    resetBank();
    casal::PartHistory h;
    h.reset (all());
    bank.setRecipe (4, casal::makeRecipe ("epic-trance", 9, 70, 30));       // the pad was moved: only the recipe changed
    tick (h, 4); tick (h, 4);                                              // seen once, settled on the next look
    CHECK (h.canUndo (4));
    const auto* back = h.undo (4, stateOf (4));
    CHECK (back != nullptr && ! back->recipe.has());                       // before it had none
    bank.setRecipe (4, back->recipe);
    const auto* again = h.redo (4);
    CHECK (again != nullptr && again->recipe == casal::makeRecipe ("epic-trance", 9, 70, 30));
}

// Live harmony: what another instance sends is written into the history, so Undo never brings the old value back.
TEST (casal_undo_what_came_from_another_instance_is_never_undone)
{
    resetBank();
    casal::PartHistory h;
    h.reset (all());
    bank.slot (0).setStep (casal::Gate, 1, 1);
    tick (h, 0); tick (h, 0);
    bank.slot (0).setRoot (4); // an edit that only changed what will come
    tick (h, 0); tick (h, 0);
    CHECK (h.size (0) == 2);

    bank.slot (0).setRoot (9); // arrives
    h.rewrite (0, [] (casal::PartState& s) { s.snap.root = 9; });
    CHECK (h.size (0) == 1);   // the edit that was only the key is gone
    CHECK (! tick (h, 0) && ! tick (h, 0) && h.size (0) == 1); // what came is not an edit

    const auto* before = h.undo (0, stateOf (0));
    CHECK (before != nullptr && before->snap.root == 9 && before->snap.steps[casal::Gate][1] == 0);
    const auto* after = h.redo (0);
    CHECK (after != nullptr && after->snap.root == 9 && after->snap.steps[casal::Gate][1] == 1);
}

TEST (casal_undo_slot_insert_remove_and_swap_keep_histories_aligned)
{
    resetBank();
    casal::PartHistory h;
    h.reset (all());

    // Record a distinct edit on slot 0 and on slot 1
    bank.slot (0).setRoot (3); tick (h, 0); tick (h, 0);
    bank.slot (1).setRoot (7); tick (h, 1); tick (h, 1);
    CHECK (h.canUndo (0) && h.canUndo (1) && ! h.canUndo (2));

    // Insert a fresh slot at index 1 -> old slot 1 moves to index 2
    h.insertSlot (1, casal::PartState { casal::Pattern::emptySnapshot(), {} });
    CHECK (h.canUndo (0) && ! h.canUndo (1) && h.canUndo (2));

    // Swap slot 0 and slot 2 -> histories swap with them
    h.swapSlots (0, 2);
    const auto* u0 = h.undo (0, stateOf (1)); // old slot 1's history is now at 0
    CHECK (u0 != nullptr && u0->snap.root == 0);
    CHECK (h.canUndo (2));

    // Remove slot 1 (empty) -> slot 2 shifts down to slot 1
    h.removeSlot (1, casal::PartState { casal::Pattern::emptySnapshot(), {} });
    CHECK (h.canUndo (1) && ! h.canUndo (2));
}

