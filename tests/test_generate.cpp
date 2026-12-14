#include "check.h"

#include "Generate.h"

#include <string>
#include <vector>

using namespace trado;
using gen::Touch;

namespace
{
std::string rhythmText (int hits, int steps, int rotation = 0)
{
    gen::euclid::Bits bits;
    gen::euclid::rhythm (hits, steps, rotation, bits);
    std::string s;

    for (int i = 0; i < steps; ++i)
        s += bits[static_cast<std::size_t> (i)] ? 'x' : '.';

    return s;
}

std::string trackText (const Pattern& p, int voice, int steps)
{
    std::string s;

    for (int i = 0; i < steps; ++i)
        s += p.get (voice, i) ? 'x' : '.';

    return s;
}

int countOn (const Pattern& p, int voice)
{
    int c = 0;

    for (int s = 0; s < p.getNumSteps(); ++s)
        c += p.get (voice, s) ? 1 : 0;

    return c;
}

/** A pattern whose track 0 has every step on with distinct values, to see what a generator changes. */
void fillTrack (Pattern& p, int voice)
{
    for (int s = 0; s < kMaxSteps; ++s)
    {
        p.set (voice, s, true);
        p.setVelocity (voice, s, 30 + s);
        p.setChance (voice, s, 50 + s % 40);
        p.setRepeat (voice, s, 1 + s % 4);
        p.setAccent (voice, s, s % 5 == 0);
    }
}
} // namespace

// --- Euclidean rhythm ------------------------------------------------------------------------------------------------------

TEST (euclid_spec_vectors)
{
    CHECK (rhythmText (3, 8) == "x..x..x.");
    CHECK (rhythmText (5, 8) == "x.xx.xx.");
    CHECK (rhythmText (4, 16) == "x...x...x...x...");
    CHECK (rhythmText (0, 8) == "........");
    CHECK (rhythmText (8, 8) == "xxxxxxxx");
}

TEST (euclid_other_known_rhythms)
{
    CHECK (rhythmText (2, 5) == "x.x..");
    CHECK (rhythmText (3, 4) == "xxx.");
    CHECK (rhythmText (3, 7) == "x.x.x..");
    CHECK (rhythmText (7, 16) == "x..x.x.x..x.x.x.");
    CHECK (rhythmText (5, 16) == "x..x..x..x..x...");
    CHECK (rhythmText (1, 1) == "x" && rhythmText (0, 1) == ".");
    CHECK (rhythmText (1, 16) == "x...............");
}

TEST (euclid_rotation_shifts_to_the_right_and_wraps)
{
    CHECK (rhythmText (3, 8, 1) == ".x..x..x");
    CHECK (rhythmText (3, 8, 2) == "x.x..x..");
    CHECK (rhythmText (3, 8, 3) == ".x.x..x.");
    CHECK (rhythmText (3, 8, 8) == rhythmText (3, 8, 0)); // a full turn
    CHECK (rhythmText (3, 8, -1) == rhythmText (3, 8, 7));
    CHECK (rhythmText (4, 16, 4) == rhythmText (4, 16, 0)); // symmetric rhythm
}

TEST (euclid_has_the_right_number_of_hits_and_is_as_even_as_possible_for_every_size)
{
    for (int steps = 1; steps <= kMaxSteps; ++steps)
        for (int hits = 0; hits <= steps; ++hits)
        {
            gen::euclid::Bits bits;
            gen::euclid::rhythm (hits, steps, 0, bits);

            std::vector<int> at;
            for (int i = 0; i < kMaxSteps; ++i)
            {
                if (bits[static_cast<std::size_t> (i)])
                    at.push_back (i);

                CHECK (i < steps || ! bits[static_cast<std::size_t> (i)]); // nothing beyond `steps`
            }

            CHECK (static_cast<int> (at.size()) == hits);

            if (hits < 2)
                continue;

            // Circular gaps between neighbouring hits differ by at most one step.
            int lo = steps, hi = 0;
            for (std::size_t i = 0; i < at.size(); ++i)
            {
                const int gap = (at[(i + 1) % at.size()] - at[i] + steps) % steps;
                lo = std::min (lo, gap == 0 ? steps : gap);
                hi = std::max (hi, gap == 0 ? steps : gap);
            }

            CHECK (hi - lo <= 1);
        }
}

TEST (euclid_invalid_arguments_give_an_empty_rhythm)
{
    CHECK (rhythmText (9, 8) == "........");
    CHECK (rhythmText (-1, 8) == "........");
    gen::euclid::Bits bits;
    gen::euclid::rhythm (3, 0, 0, bits);
    gen::euclid::rhythm (3, 65, 0, bits);
    for (bool b : bits)
        CHECK (! b);
    CHECK (! gen::euclid::isValid (3, 0) && ! gen::euclid::isValid (3, 65) && ! gen::euclid::isValid (-1, 8) && gen::euclid::isValid (64, 64));
}

TEST (euclid_apply_writes_only_the_on_flags_and_keeps_every_other_value)
{
    Pattern p;
    fillTrack (p, 2);
    p.setCondition (2, 3, condition::k2of3);
    const auto velocity = p.getVelocity (2, 3);
    p.set (2, 3, false);
    p.set (2, 4, false);

    CHECK (gen::euclid::apply (p, 2, 4, 16, 0));
    CHECK (trackText (p, 2, 16) == "x...x...x...x...");
    CHECK (p.getVelocity (2, 3) == velocity && p.getCondition (2, 3) == condition::k2of3 && p.getChance (2, 3) == 50 + 3);
    CHECK (p.getAccent (2, 5) && p.getRepeat (2, 6) == 3);

    // The cell that was off and is turned on again keeps its values (nothing is reset).
    CHECK (gen::euclid::apply (p, 2, 16, 16, 0));
    CHECK (p.get (2, 4) && p.getVelocity (2, 4) == 34);
    CHECK (p.get (2, 16) == true); // beyond the length: untouched (fillTrack had it on)
}

TEST (euclid_apply_repeats_over_the_pattern_length_and_can_exceed_it)
{
    Pattern p;
    p.setNumSteps (32);
    CHECK (gen::euclid::apply (p, 0, 3, 8, 0)); // 8-step rhythm repeated 4 times
    CHECK (trackText (p, 0, 32) == "x..x..x.x..x..x.x..x..x.x..x..x.");

    Pattern q; // 16 steps
    CHECK (gen::euclid::apply (q, 0, 5, 24, 0)); // longer than the pattern: written up to 24 steps
    CHECK (trackText (q, 0, 24) == rhythmText (5, 24));
    CHECK (! q.get (0, 24));
}

TEST (euclid_apply_rejects_invalid_arguments_and_locked_tracks)
{
    Pattern p;
    p.set (1, 0, true);
    CHECK (! gen::euclid::apply (p, 1, 9, 8, 0));
    CHECK (! gen::euclid::apply (p, 1, 3, 0, 0));
    CHECK (! gen::euclid::apply (p, 1, 3, 65, 0));
    CHECK (! gen::euclid::apply (p, -1, 3, 8, 0) && ! gen::euclid::apply (p, kDefaultRows, 3, 8, 0));
    CHECK (trackText (p, 1, 16) == "x...............");

    p.setLocked (1, true);
    CHECK (! gen::euclid::apply (p, 1, 4, 16, 0));
    CHECK (trackText (p, 1, 16) == "x...............");

    p.setLocked (1, false);
    CHECK (gen::euclid::apply (p, 1, 4, 16, 0));
}

// --- Randomise ---------------------------------------------------------------------------------------------------------------

TEST (randomise_density_sets_the_exact_number_of_steps_on)
{
    for (int steps : { 16, 32, 64 })
        for (int density : { 0, 1, 25, 50, 75, 100 })
        {
            Pattern p;
            p.setNumSteps (steps);
            p.set (3, 20, true); // an old step must not survive
            CHECK (gen::randomise (p, 3, { true }, density, 1234));
            CHECK (countOn (p, 3) == (density * steps + 50) / 100);
        }
}

TEST (randomise_is_reproducible_for_a_seed_and_differs_between_seeds)
{
    Touch all { true, true, true, true, true };
    Pattern a, b, c;

    for (auto* p : { &a, &b, &c })
        p->setNumSteps (64);

    gen::randomise (a, 0, all, 50, 7);
    gen::randomise (b, 0, all, 50, 7);
    gen::randomise (c, 0, all, 50, 8);

    int differ = 0;
    for (int s = 0; s < 64; ++s)
    {
        CHECK (a.getRaw (0, s) == b.getRaw (0, s));
        differ += a.getRaw (0, s) != c.getRaw (0, s) ? 1 : 0;
    }

    CHECK (differ > 10);

    // Different tracks get different results from the same seed.
    gen::randomise (a, 1, all, 50, 7);
    int sameAsTrack0 = 0;
    for (int s = 0; s < 64; ++s)
        sameAsTrack0 += a.getRaw (0, s) == a.getRaw (1, s) ? 1 : 0;
    CHECK (sameAsTrack0 < 40);
}

TEST (randomise_only_touches_the_checked_parts)
{
    for (int which = 0; which < 5; ++which)
    {
        Touch t;
        (which == 0 ? t.on : which == 1 ? t.velocity : which == 2 ? t.chance : which == 3 ? t.repeat : t.condition) = true;

        Pattern p, before;
        fillTrack (p, 0);
        fillTrack (before, 0);
        p.setCondition (0, 2, condition::kFirst);
        before.setCondition (0, 2, condition::kFirst);
        CHECK (gen::randomise (p, 0, t, 50, 99));

        bool changed = false;
        for (int s = 0; s < 16; ++s)
        {
            const auto a = before.getCell (0, s), b = p.getCell (0, s);
            CHECK (which == 0 || a.on == b.on);
            CHECK (which == 1 || a.velocity == b.velocity);
            CHECK (which == 2 || a.chance == b.chance);
            CHECK (which == 3 || a.repeat == b.repeat);
            CHECK (which == 4 || a.condition == b.condition);
            CHECK (a.accent == b.accent); // never touched
            changed = changed || before.getRaw (0, s) != p.getRaw (0, s);
        }

        CHECK (changed);
        CHECK (before.getRaw (0, 20) == p.getRaw (0, 20)); // beyond the pattern length
    }
}

TEST (randomise_values_stay_in_range_and_only_land_on_steps_that_are_on)
{
    Pattern last;

    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        Pattern p; // fresh each time: steps that are off must keep the defaults
        p.setNumSteps (64);
        CHECK (gen::randomise (p, 4, { true, true, true, true, true }, 60, seed));

        for (int s = 0; s < 64; ++s)
        {
            const auto c = p.getCell (4, s);
            CHECK (cell::isValidVelocity (c.velocity) && cell::isValidChance (c.chance) && cell::isValidRepeat (c.repeat));
            CHECK (condition::isValid (c.condition) && c.condition <= condition::kNotFirst); // never Fill / not Fill

            if (! c.on)
                CHECK (c.velocity == cell::kDefaultVelocity && c.chance == cell::kDefaultChance && c.repeat == 1 && c.condition == 0);
        }

        for (int s = 0; s < 64; ++s)
            last.setRaw (4, s, p.getRaw (4, s));
    }

    // The values are not all the same: velocity covers a wide range over many steps.
    int lo = 127, hi = 0;
    for (int s = 0; s < 64; ++s)
        if (last.get (4, s))
        {
            lo = std::min (lo, last.getVelocity (4, s));
            hi = std::max (hi, last.getVelocity (4, s));
        }

    CHECK (lo >= 50 && hi <= 127 && hi - lo > 30);
}

TEST (randomise_with_nothing_checked_or_a_locked_track_changes_nothing)
{
    Pattern p;
    fillTrack (p, 0);
    const auto raw = p.getRaw (0, 5);
    CHECK (! gen::randomise (p, 0, Touch {}, 50, 1));
    CHECK (p.getRaw (0, 5) == raw && countOn (p, 0) == 16);

    p.setLocked (0, true);
    CHECK (! gen::randomise (p, 0, { true, true, true, true, true }, 10, 1));
    CHECK (p.getRaw (0, 5) == raw && countOn (p, 0) == 16);
    CHECK (! gen::randomise (p, -1, { true }, 10, 1) && ! gen::randomise (p, kDefaultRows, { true }, 10, 1));
}

TEST (randomise_per_track_skips_locked_tracks)
{
    Pattern p;
    p.setLocked (2, true);
    p.setLocked (7, true);
    p.set (2, 0, true);
    int changed = 0;

    for (int v = 0; v < kDefaultRows; ++v)
        changed += gen::randomise (p, v, { true }, 100, 5) ? 1 : 0;

    CHECK (changed == kDefaultRows - 2);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (countOn (p, v) == (v == 2 ? 1 : v == 7 ? 0 : 16));

    CHECK (! gen::randomise (p, 0, Touch {}, 100, 5));
}

// --- Variation ---------------------------------------------------------------------------------------------------------------

TEST (vary_zero_percent_changes_nothing_and_hundred_toggles_every_step)
{
    Pattern p;
    p.setNumSteps (32);
    gen::randomise (p, 0, { true }, 40, 3);
    const auto before = trackText (p, 0, 32);

    CHECK (gen::vary (p, 0, { true, true, true, true, true }, 0, 9));
    CHECK (trackText (p, 0, 32) == before);

    CHECK (gen::vary (p, 0, { true }, 100, 9));

    for (int s = 0; s < 32; ++s)
        CHECK (p.get (0, s) == (before[static_cast<std::size_t> (s)] == '.'));
}

TEST (vary_mutates_the_requested_share_of_steps)
{
    for (int percent : { 10, 25, 50, 75 })
    {
        Pattern p;
        p.setNumSteps (64);
        gen::randomise (p, 0, { true }, 50, 4);
        const auto before = trackText (p, 0, 64);

        CHECK (gen::vary (p, 0, { true }, percent, 77));
        int flipped = 0;

        for (int s = 0; s < 64; ++s)
            flipped += (trackText (p, 0, 64)[static_cast<std::size_t> (s)] != before[static_cast<std::size_t> (s)]) ? 1 : 0;

        CHECK (flipped == (percent * 64 + 50) / 100);
    }
}

TEST (vary_is_a_soft_mutation_and_gives_new_results_for_new_seeds)
{
    Pattern base;
    gen::euclid::apply (base, 0, 4, 16, 0);

    Pattern a, b;
    gen::euclid::apply (a, 0, 4, 16, 0);
    gen::euclid::apply (b, 0, 4, 16, 0);
    gen::vary (a, 0, { true }, 25, 1);
    gen::vary (b, 0, { true }, 25, 2);

    int sameAsBase = 0, ab = 0;
    for (int s = 0; s < 16; ++s)
    {
        sameAsBase += a.get (0, s) == base.get (0, s) ? 1 : 0;
        ab += a.get (0, s) != b.get (0, s) ? 1 : 0;
    }

    CHECK (sameAsBase == 16 - 4); // exactly 4 of 16 steps mutated
    CHECK (ab > 0);

    // Same seed, same result.
    Pattern c;
    gen::euclid::apply (c, 0, 4, 16, 0);
    gen::vary (c, 0, { true }, 25, 1);
    CHECK (trackText (c, 0, 16) == trackText (a, 0, 16));
}

TEST (vary_values_move_a_little_and_stay_in_range)
{
    Touch values;
    values.velocity = values.chance = values.repeat = values.condition = true;

    for (std::uint32_t seed = 1; seed <= 30; ++seed)
    {
        Pattern p;
        fillTrack (p, 0);
        p.setVelocity (0, 0, 127); // at the limits the direction flips instead of clamping to no change
        p.setVelocity (0, 1, 1);
        p.setChance (0, 0, 100);
        p.setChance (0, 1, 0);
        p.setRepeat (0, 0, 4);
        p.setRepeat (0, 1, 1);
        Pattern before;
        fillTrack (before, 0);
        before.setVelocity (0, 0, 127);
        before.setVelocity (0, 1, 1);
        before.setChance (0, 0, 100);
        before.setChance (0, 1, 0);
        before.setRepeat (0, 0, 4);
        before.setRepeat (0, 1, 1);

        CHECK (gen::vary (p, 0, values, 100, seed));

        for (int s = 0; s < 16; ++s)
        {
            const auto a = before.getCell (0, s), b = p.getCell (0, s);
            CHECK (b.on && a.on == b.on); // values only: steps are not toggled
            CHECK (cell::isValidVelocity (b.velocity) && cell::isValidChance (b.chance) && cell::isValidRepeat (b.repeat));
            CHECK (std::abs (a.velocity - b.velocity) >= 1 && std::abs (a.velocity - b.velocity) <= 25);
            CHECK (std::abs (a.chance - b.chance) >= 5 && std::abs (a.chance - b.chance) <= 30);
            CHECK (std::abs (a.repeat - b.repeat) == 1);
            CHECK (b.condition >= 0 && b.condition <= condition::kNotFirst);
            CHECK (a.accent == b.accent);
        }
    }
}

TEST (vary_only_changes_the_checked_parts_and_ignores_off_steps_for_values)
{
    Pattern p, before;
    for (auto* q : { &p, &before })
    {
        fillTrack (*q, 0);
        q->set (0, 3, false);
    }

    CHECK (gen::vary (p, 0, Touch { false, true, false, false, false }, 100, 5));

    for (int s = 0; s < 16; ++s)
    {
        const auto a = before.getCell (0, s), b = p.getCell (0, s);
        CHECK (a.on == b.on && a.chance == b.chance && a.repeat == b.repeat && a.condition == b.condition);
        CHECK ((a.velocity != b.velocity) == (s != 3)); // the off step keeps its velocity
    }
}

TEST (vary_with_steps_and_values_does_both)
{
    Pattern p;
    fillTrack (p, 0);
    CHECK (gen::vary (p, 0, { true, true, false, false, false }, 100, 11));

    int off = 0, moved = 0;
    for (int s = 0; s < 16; ++s)
    {
        off += p.get (0, s) ? 0 : 1;
        moved += (p.get (0, s) && p.getVelocity (0, s) != 30 + s) ? 1 : 0;
    }

    CHECK (off > 0 && moved > 0 && off + moved == 16);
}

TEST (vary_respects_the_lock_and_the_selection)
{
    Pattern p;
    fillTrack (p, 0);
    fillTrack (p, 1);
    p.setLocked (1, true);
    const auto locked = p.getRaw (1, 4);

    CHECK (! gen::vary (p, 1, { true }, 100, 1));
    CHECK (p.getRaw (1, 4) == locked && countOn (p, 1) == 16);
    CHECK (! gen::vary (p, 0, Touch {}, 100, 1));

    CHECK (gen::vary (p, 0, { true }, 100, 1));
    CHECK (p.getRaw (1, 4) == locked && countOn (p, 1) == 16);
    CHECK (countOn (p, 0) == 0); // 100 % toggled every step of the unlocked track
}

TEST (generators_do_not_touch_mute_solo_note_rotation_or_the_lock)
{
    Pattern p;
    p.setMute (0, true);
    p.setSolo (1, true);
    p.setNote (0, 60);
    p.setRotation (0, 5);
    p.setTrackRate (0, 3);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        gen::randomise (p, v, { true, true, true, true, true }, 50, 1);
        gen::vary (p, v, { true, true, true, true, true }, 50, 2);
    }

    CHECK (p.getMute (0) && p.getSolo (1) && p.getNote (0) == 60 && p.getRotation (0) == 5 && p.getTrackRate (0) == 3);
    CHECK (! p.getLocked (0) && p.getNumSteps() == 16);
}
