#include "check.h"

#include "StepsExtend.h"
#include "Undo.h"

using namespace trado;

namespace
{
std::uint32_t on (int vel, int chance = 100, int rep = 1) { return cell::pack (true, vel, chance, rep); }

/** A pattern with 16 distinct-ish steps on voice 0 (step s on when s % 4 == 0, velocity 20 + s). */
void fill16 (Pattern& p, int slot, int voice = 0)
{
    for (int s = 0; s < 16; s += 4)
        p.setRawAt (slot, voice, s, on (20 + s));
}
} // namespace

TEST (stepsextend_16_to_32_copies_block)
{
    Pattern p;
    fill16 (p, 0);
    CHECK (stepsextend::extend (p, 0, 16, 32) == kDefaultRows);
    for (int s = 0; s < 16; ++s)
        CHECK (p.getRawAt (0, 0, 16 + s) == p.getRawAt (0, 0, s));
}

TEST (stepsextend_16_to_64_repeats_three_times)
{
    Pattern p;
    fill16 (p, 0);
    stepsextend::extend (p, 0, 16, 64);
    for (int s = 16; s < 64; ++s)
        CHECK (p.getRawAt (0, 0, s) == p.getRawAt (0, 0, s % 16));
}

TEST (stepsextend_8_to_20_cuts_the_last_repeat)
{
    Pattern p;
    for (int s = 0; s < 8; ++s)
        p.setRawAt (0, 1, s, on (10 + s));
    stepsextend::extend (p, 0, 8, 20);
    for (int s = 8; s < 20; ++s)
        CHECK (p.getRawAt (0, 1, s) == on (10 + s % 8));
    CHECK (p.getRawAt (0, 1, 20) == cell::kDefault);
}

TEST (stepsextend_non_empty_track_untouched_others_filled)
{
    Pattern p;
    fill16 (p, 0, 0);
    fill16 (p, 0, 1);
    p.setRawAt (0, 1, 20, on (99)); // hidden content on track 1
    stepsextend::extend (p, 0, 16, 32);
    CHECK (p.getRawAt (0, 0, 16) == on (20));
    CHECK (p.getRawAt (0, 1, 16) == cell::kDefault);
    CHECK (p.getRawAt (0, 1, 20) == on (99));
}

TEST (stepsextend_empty_track_stays_empty)
{
    Pattern p;
    fill16 (p, 0, 0);
    stepsextend::extend (p, 0, 16, 32);
    for (int s = 0; s < 32; ++s)
        CHECK (p.getRawAt (0, 5, s) == cell::kDefault);
}

TEST (stepsextend_copies_whole_cell)
{
    Pattern p;
    const std::uint32_t c = on (77, 40, 3) | (1u << 18) | (1u << 23) | (5u << 19);
    p.setRawAt (0, 2, 3, c);
    stepsextend::extend (p, 0, 16, 32);
    CHECK (p.getRawAt (0, 2, 19) == c);
}

TEST (stepsextend_twice_is_cyclic_and_second_call_is_idempotent)
{
    Pattern p;
    fill16 (p, 0);
    stepsextend::extend (p, 0, 16, 32);
    stepsextend::extend (p, 0, 32, 64);
    for (int s = 0; s < 64; ++s)
        CHECK (p.getRawAt (0, 0, s) == p.getRawAt (0, 0, s % 16));
    // Repeating the same extension leaves the filled track alone.
    CHECK (stepsextend::extend (p, 0, 16, 32) == kDefaultRows - 1);
}

TEST (stepsextend_ignores_bad_arguments_and_does_not_shrink)
{
    Pattern p;
    fill16 (p, 0);
    CHECK (stepsextend::extend (p, 0, 32, 16) == 0);
    CHECK (stepsextend::extend (p, 0, 16, 16) == 0);
    CHECK (stepsextend::extend (p, 0, 0, 16) == 0);
    CHECK (stepsextend::extend (p, 0, 16, kMaxSteps + 1) == 0);
    for (int s = 0; s < 16; ++s)
        CHECK (p.getRawAt (0, 0, s) == (s % 4 == 0 ? on (20 + s) : cell::kDefault));
}

TEST (stepsextend_does_not_touch_other_slots)
{
    Pattern p;
    fill16 (p, 0);
    fill16 (p, 1);
    stepsextend::extend (p, 0, 16, 32);
    for (int s = 16; s < 32; ++s)
        CHECK (p.getRawAt (1, 0, s) == cell::kDefault);
}

TEST (stepsextend_applies_to_locked_tracks)
{
    Pattern p;
    fill16 (p, 0);
    p.setLocked (0, true);
    stepsextend::extend (p, 0, 16, 32);
    CHECK (p.getRawAt (0, 0, 16) == on (20));
}

TEST (stepsextend_undo_restores_previous_state)
{
    Pattern p;
    fill16 (p, 0);
    undo::SectionStacks stacks;
    undo::SectionGesture g;
    g.begin (p, 0);
    stepsextend::extend (p, 0, 16, 32);
    CHECK (g.end (p, stacks));
    CHECK (p.getRawAt (0, 0, 16) == on (20));
    CHECK (undo::undoSection (p, stacks, 0));
    for (int s = 16; s < 32; ++s)
        CHECK (p.getRawAt (0, 0, s) == cell::kDefault);
    CHECK (p.getRawAt (0, 0, 4) == on (24));
}
