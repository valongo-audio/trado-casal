#include "check.h"

#include "Clip.h"
#include "DrummerWrite.h"
#include "Generate.h"
#include "PatternState.h"
#include "Undo.h"

// Cell lock: bit 24 of the cell. A hit the user made or edited by hand is locked; the Drummer and Generate skip it.

using namespace trado;

namespace
{
drummer::DrumPlan plan (bool kickOnEveryStep)
{
    drummer::DrumPlan p;
    p.length = 16;

    for (int s = 0; s < 16; ++s)
    {
        auto& c = p.rows[0][static_cast<std::size_t> (s)];
        c.on = kickOnEveryStep;
        c.velocity = kickOnEveryStep ? 90 : 0;
    }

    return p;
}
} // namespace

TEST (celllock_is_bit_24_and_does_not_change_how_the_cell_sounds)
{
    CHECK (cell::kLockMask == (1u << 24));
    Pattern p;
    p.set (0, 3, true);
    p.setVelocity (0, 3, 77);
    const auto before = p.getCell (0, 3);
    CHECK (! p.getCellLocked (0, 3));
    p.setCellLocked (0, 3, true);
    CHECK (p.getCellLocked (0, 3) && (p.getRaw (0, 3) & cell::kLockMask) != 0);

    const auto after = p.getCell (0, 3);
    CHECK (after.on == before.on && after.velocity == before.velocity && after.chance == before.chance && after.repeat == before.repeat
           && after.accent == before.accent && after.condition == before.condition && after.flam == before.flam);

    // The other setters keep it, and it is per slot.
    p.setVelocity (0, 3, 20);
    p.setAccent (0, 3, true);
    p.set (0, 3, false);
    CHECK (p.getCellLocked (0, 3));
    CHECK (! p.getCellLockedAt (1, 0, 3));
    p.setCellLocked (0, 3, false);
    CHECK (! p.getCellLocked (0, 3));
    p.setCellLockedAt (kNumPatterns, 0, 3, true); // invalid slot: ignored
    p.setCellLocked (-1, 3, true);
    CHECK (! p.getCellLocked (0, 3));
}

TEST (celllock_the_drummer_skips_locked_cells_and_leaves_the_rest)
{
    Pattern p;
    p.set (0, 2, true);
    p.setVelocity (0, 2, 55);
    p.setCellLocked (0, 2, true);
    p.set (0, 5, true); // a free hit: the Drummer owns it

    const auto raw = p.getRaw (0, 2);
    const int written = drummer::writePlan (p, plan (false)); // an empty kick: erases the free hit, keeps the locked one
    CHECK (written == 1 && p.getRaw (0, 2) == raw && p.get (0, 2) && ! p.get (0, 5));

    drummer::writePlan (p, plan (true));
    CHECK (p.getRaw (0, 2) == raw && p.getVelocity (0, 2) == 55); // not overwritten
    CHECK (p.get (0, 4) && p.getVelocity (0, 4) == 90 && ! p.getCellLocked (0, 4));
    CHECK (drummer::writePlan (p, plan (true)) == 0); // idempotent
}

TEST (celllock_generate_skips_locked_cells)
{
    Pattern p;
    p.set (3, 0, true);
    p.setVelocity (3, 0, 33);
    p.setCellLocked (3, 0, true);
    p.set (3, 1, true); // free

    CHECK (gen::euclid::apply (p, 3, 4, 16, 0));
    CHECK (p.get (3, 0) && p.getVelocity (3, 0) == 33); // x... would also be on, but the value of the locked cell is untouched
    CHECK (p.get (3, 4) && ! p.get (3, 1));

    // A rhythm that would switch the locked hit off leaves it on.
    Pattern q;
    q.set (3, 0, true);
    q.setCellLocked (3, 0, true);
    CHECK (gen::euclid::apply (q, 3, 1, 16, 5)); // the only hit moves to step 5
    CHECK (q.get (3, 0) && q.get (3, 5));

    gen::Touch all;
    all.on = all.velocity = all.chance = all.repeat = all.condition = true;
    Pattern r;
    r.set (2, 7, true);
    r.setVelocity (2, 7, 12);
    r.setChance (2, 7, 40);
    r.setCellLocked (2, 7, true);

    for (std::uint32_t seed = 1; seed <= 40; ++seed)
    {
        CHECK (gen::randomise (r, 2, all, 0, seed)); // density 0: would clear every free hit
        CHECK (r.get (2, 7) && r.getVelocity (2, 7) == 12 && r.getChance (2, 7) == 40);
        CHECK (gen::vary (r, 2, all, 100, seed));
        CHECK (r.get (2, 7) && r.getVelocity (2, 7) == 12 && r.getChance (2, 7) == 40);
    }
}

TEST (celllock_clear_frees_the_cell_and_paste_never_locks)
{
    Pattern p;
    p.set (1, 0, true);
    p.set (1, 1, true);
    p.setCellLocked (1, 0, true);
    p.setCellLocked (1, 1, true);

    const auto clip = clip::capture (p, 1, { 0, 3 });
    clip::paste (p, 1, 8, clip);
    CHECK (p.get (1, 8) && ! p.getCellLocked (1, 8)); // a pasted hit is free
    CHECK (p.getCellLocked (1, 0));                   // the source keeps its lock

    clip::clear (p, 1, { 0, 1 });
    CHECK (! p.get (1, 0) && ! p.getCellLocked (1, 0) && ! p.getCellLocked (1, 1));

    // Pasting an empty step over a locked hit erases it and frees the cell.
    Pattern q;
    q.set (1, 8, true);
    q.setCellLocked (1, 8, true);
    clip::paste (q, 1, 8, clip::capture (p, 1, { 4, 4 }));
    CHECK (! q.get (1, 8) && ! q.getCellLocked (1, 8));
}

TEST (celllock_undo_restores_the_lock_with_the_cell)
{
    Pattern p;
    undo::Snapshot snap;
    undo::capture (p, snap);
    p.set (4, 4, true);
    p.setCellLocked (4, 4, true);
    const auto edit = undo::diff (snap, p);
    CHECK (edit.size() == 1);

    undo::apply (p, edit, true);
    CHECK (! p.get (4, 4) && ! p.getCellLocked (4, 4));
    undo::apply (p, edit, false);
    CHECK (p.get (4, 4) && p.getCellLocked (4, 4));
}

TEST (celllock_state_round_trip_writes_clk_only_for_voices_with_a_lock)
{
    Pattern a;
    a.set (0, 1, true);
    a.setCellLocked (0, 1, true);
    a.set (1, 2, true);
    a.setSelectedPattern (7);
    a.set (5, 9, true);
    a.setCellLocked (5, 9, true);
    a.setSelectedPattern (0);

    juce::MemoryBlock block;
    state::write (a, block);
    const std::string text (static_cast<const char*> (block.getData()), block.getSize());

    int count = 0;

    for (auto at = text.find ("clk="); at != std::string::npos; at = text.find ("clk=", at + 1))
        ++count;

    CHECK (count == 2); // voice 0 of part 0 and voice 5 of part 7

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getCellLockedAt (0, 0, 1) && ! b.getCellLockedAt (0, 1, 2) && b.getCellLockedAt (7, 5, 9) && ! b.getCellLockedAt (7, 0, 1));

    // A bad clk rejects the whole state.
    auto bad = text;
    bad.replace (bad.find ("clk=\"") + 5, 1, "x");
    Pattern c;
    c.set (9, 9, true);
    CHECK (! state::read (c, bad.data(), static_cast<int> (bad.size())) && c.get (9, 9));
}
