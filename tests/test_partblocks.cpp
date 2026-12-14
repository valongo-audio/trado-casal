#include "check.h"
#include "drummer_fixture.h"

#include "PartBlocks.h"

// The parts "+ Part" of the song bar adds: Variation, Fill, Break / Stop and the four Transitions.

using namespace trado;
namespace pb = trado::partblocks;

namespace
{
struct Song
{
    Pattern pattern;
    drummer::DrummerState drummer;
    undo::SectionStacks stacks;

    Song()
    {
        pattern.setPatternName (0, "Verse");
        pattern.setPatternName (1, "Chorus");
        pattern.setNumParts (2);
    }

    /** Part `slot` as a Drummer part of the factory style `rock`. */
    const style::Style& drummerPart (int slot, double x = 0.4, double y = 0.5)
    {
        const auto& st = drummer::fixture::factory ("rock");
        drummer::live::chooseStyle (drummer.recipe (slot), st);
        drummer.recipe (slot).complexity = x;
        drummer.recipe (slot).intensity = y;
        drummer.recipe (slot).seed = 7;
        drummer::fixture::own (drummer);
        pattern.setNumStepsAt (slot, 16);
        drummer::live::chooseStyle (drummer.recipe (slot), st);
        drummer.recipe (slot).complexity = x;
        drummer.recipe (slot).intensity = y;
        drummer.recipe (slot).seed = 7;
        const auto rows = drummer::live::protectedRows (pattern, slot, drummer);
        drummer::writePlan (pattern, drummer::generate (st, drummer::live::controlsFrom (drummer, slot), 7, drummer::live::guidesFrom (pattern, slot, rows), 16,
                                                         drummer::live::contextFrom (pattern, slot)), rows, slot);
        return st;
    }

    int hitsIn (int slot, style::Role role) const
    {
        const int row = pattern.getRowOfRole (role);
        int hits = 0;

        for (int s = 0; row >= 0 && s < pattern.getNumStepsAt (slot); ++s)
            hits += (pattern.getRawAt (slot, row, s) & cell::kOnBit) != 0 ? 1 : 0;

        return hits;
    }

    bool on (int slot, style::Role role, int step) const
    {
        const int row = pattern.getRowOfRole (role);
        return row >= 0 && (pattern.getRawAt (slot, row, step) & cell::kOnBit) != 0;
    }

    int velocity (int slot, style::Role role, int step) const
    {
        return static_cast<int> ((pattern.getRawAt (slot, pattern.getRowOfRole (role), step) & cell::kVelocityMask) >> cell::kVelocityShift);
    }
};
} // namespace

TEST (partblocks_steps_per_bar_and_natural_bars_follow_the_rate)
{
    CHECK (pb::stepsPerBar (rate::kDefault) == 16 && pb::stepsPerBar (1) == 8 && pb::stepsPerBar (3) == 32 && pb::stepsPerBar (4) == 12);

    Pattern p;
    p.setNumStepsAt (0, 16);
    CHECK (pb::naturalBars (p, 0) == 1);
    p.setNumStepsAt (0, 64);
    CHECK (pb::naturalBars (p, 0) == 4);
    p.setNumStepsAt (0, 20); // 5/4: a bar and a quarter, rounded up
    CHECK (pb::naturalBars (p, 0) == 2);
    p.setNumStepsAt (0, 12); // a bar of 3/4 is less than a bar of 4/4, but the minimum is 1
    CHECK (pb::naturalBars (p, 0) == 1);

    auto g = p.getGrooveAt (0);
    g.patternRate = 1; // 1/8: 8 steps a bar
    p.setGrooveAt (0, g);
    p.setNumStepsAt (0, 32);
    CHECK (pb::naturalBars (p, 0) == 4);
}

TEST (partblocks_next_copy_name_takes_the_first_free_number)
{
    CHECK (pb::nextCopyName ("Verse", { "Verse" }) == "Verse 2");
    CHECK (pb::nextCopyName ("Verse 2", { "Verse", "Verse 2" }) == "Verse 3");
    CHECK (pb::nextCopyName ("Verse", { "Verse", "Verse 2", "Verse 3" }) == "Verse 4");
    CHECK (pb::nextCopyName ("", { "" }).empty());
    CHECK (pb::nextCopyName ("Chorus 7", {}) == "Chorus 2"); // the number is replaced, and 2 is the first free one
    CHECK (pb::nextCopyName (std::string (24, 'x'), {}).size() <= kMaxPatternNameBytes);
}

TEST (partblocks_a_block_goes_behind_the_chosen_part_and_is_a_manual_bar)
{
    Song s;
    const int at = pb::addBlock (s.pattern, s.drummer, s.stacks, 0, pb::Block::breakStop);
    CHECK (at == 1 && s.pattern.getNumParts() == 3);
    CHECK (s.pattern.getPatternName (1) == "Break" && s.pattern.getPatternName (2) == "Chorus"); // the chosen one's successor moved up
    CHECK (s.pattern.getNumStepsAt (1) == 16 && ! s.drummer.hasRecipe (1));

    // Hits on 1 (kick, snare, crash), silence, a crash on the last sixteenth.
    CHECK (s.on (1, style::Role::kick, 0) && s.on (1, style::Role::snare, 0) && s.on (1, style::Role::crash, 0) && s.on (1, style::Role::crash, 15));
    CHECK (s.hitsIn (1, style::Role::kick) == 1 && s.hitsIn (1, style::Role::snare) == 1 && s.hitsIn (1, style::Role::crash) == 2);
    CHECK (s.hitsIn (1, style::Role::hat) == 0);

    // A second one does not take the same name.
    CHECK (pb::addBlock (s.pattern, s.drummer, s.stacks, 1, pb::Block::breakStop) == 2 && s.pattern.getPatternName (2) == "Break 2");
}

TEST (partblocks_the_transitions_write_by_role_and_get_louder)
{
    Song s;
    int at = pb::addBlock (s.pattern, s.drummer, s.stacks, 1, pb::Block::clapRoll);
    CHECK (at == 2 && s.pattern.getPatternName (2) == "Clap Roll" && s.hitsIn (2, style::Role::clap) == 8);
    CHECK (! s.on (2, style::Role::clap, 7) && s.on (2, style::Role::clap, 8) && s.on (2, style::Role::clap, 15));
    CHECK (s.velocity (2, style::Role::clap, 8) < s.velocity (2, style::Role::clap, 15) && s.hitsIn (2, style::Role::kick) == 0);

    at = pb::addBlock (s.pattern, s.drummer, s.stacks, 2, pb::Block::rimRoll);
    CHECK (s.pattern.getPatternName (at) == "Rim Roll" && s.hitsIn (at, style::Role::rim) == 8);

    at = pb::addBlock (s.pattern, s.drummer, s.stacks, 3, pb::Block::build);
    CHECK (s.pattern.getPatternName (at) == "Build" && s.hitsIn (at, style::Role::snare) == 12 && s.hitsIn (at, style::Role::kick) == 2);
    CHECK (s.velocity (at, style::Role::snare, 0) < s.velocity (at, style::Role::snare, 15));

    at = pb::addBlock (s.pattern, s.drummer, s.stacks, 4, pb::Block::tomBreak);
    int toms = 0;
    for (const auto role : pb::detail::kToms)
        toms += s.hitsIn (at, role);
    CHECK (s.pattern.getPatternName (at) == "Tom Break" && toms == 8 && s.on (at, style::Role::tom1, 8) && s.on (at, style::Role::tom6, 15));
    CHECK (s.hitsIn (at, style::Role::crash) == 1);
}

TEST (partblocks_a_bar_of_another_size_keeps_the_proportions)
{
    Song s;
    auto g = s.pattern.getGrooveAt (0);
    g.patternRate = 1; // 1/8: the bar is 8 steps and a unit is half a step
    s.pattern.setGrooveAt (0, g);
    const int at = pb::addBlock (s.pattern, s.drummer, s.stacks, 0, pb::Block::clapRoll);
    CHECK (s.pattern.getNumStepsAt (at) == 8 && s.pattern.getPatternRateAt (at) == 1);
    CHECK (s.hitsIn (at, style::Role::clap) == 4 && s.on (at, style::Role::clap, 4) && s.on (at, style::Role::clap, 7) && ! s.on (at, style::Role::clap, 3));
}

TEST (partblocks_a_block_the_kit_cannot_play_is_not_offered)
{
    Song s;
    for (int row = 0; row < s.pattern.getNumRows(); ++row)
        if (s.pattern.getRoles (row).contains (static_cast<int> (style::Role::clap)))
            s.pattern.setRoles (row, {}); // the clap row loses its role

    CHECK (! pb::blockAvailable (s.pattern, pb::Block::clapRoll) && pb::blockAvailable (s.pattern, pb::Block::rimRoll));
    CHECK (pb::addBlock (s.pattern, s.drummer, s.stacks, 0, pb::Block::clapRoll) == -1 && s.pattern.getNumParts() == 2);
    CHECK (pb::addBlock (s.pattern, s.drummer, s.stacks, 0, pb::Block::fill) == -1); // the fill has its own function
    CHECK (! pb::blockAvailable (s.pattern, pb::Block::fill));
}

TEST (partblocks_no_room_for_one_more_part)
{
    Song s;
    s.pattern.setNumParts (kNumPatterns);
    CHECK (pb::addBlock (s.pattern, s.drummer, s.stacks, 0, pb::Block::build) == -1 && s.pattern.getNumParts() == kNumPatterns);
}

TEST (partblocks_a_variation_is_a_busier_copy_with_the_same_seed)
{
    Song s;
    const auto& st = s.drummerPart (1, 0.4, 0.5);
    CHECK (pb::canDerive (s.pattern, s.drummer, 1, &st));
    const int copy = pb::addVariation (s.pattern, s.drummer, s.stacks, 1, &st);
    CHECK (copy == 2 && s.pattern.getNumParts() == 3 && s.pattern.getPatternName (2) == "Chorus 2" && s.pattern.getPatternName (1) == "Chorus");
    CHECK (s.drummer.recipe (2).style == s.drummer.recipe (1).style && s.drummer.recipe (2).seed == 7);
    CHECK (std::abs (s.drummer.recipe (2).complexity - 0.6) < 1e-9 && std::abs (s.drummer.recipe (2).intensity - 0.5) < 1e-9);
    CHECK (s.drummer.recipe (1).complexity == 0.4); // the chosen part is as it was

    // The cells are what the Drummer writes at the new pad point.
    Pattern expected;
    drummer::Recipe r = s.drummer.recipe (2);
    drummer::DrummerState d2;
    d2.recipe (0) = r;
    drummer::writePlan (expected, drummer::generate (st, drummer::live::controlsFrom (d2, 0), r.seed, 16), 0, 0);
    bool same = true;
    for (int row = 0; row < expected.getNumRows(); ++row)
        for (int step = 0; step < 16; ++step)
            same = same && ((expected.getRawAt (0, row, step) & cell::kOnBit) == (s.pattern.getRawAt (2, row, step) & cell::kOnBit));
    CHECK (same);
}

TEST (partblocks_a_variation_at_the_right_edge_goes_up_instead)
{
    Song s;
    const auto& st = s.drummerPart (1, 1.0, 0.5);
    const int copy = pb::addVariation (s.pattern, s.drummer, s.stacks, 1, &st);
    CHECK (copy == 2 && s.drummer.recipe (2).complexity == 1.0 && std::abs (s.drummer.recipe (2).intensity - 0.6) < 1e-9);
}

TEST (partblocks_a_manual_part_has_no_variation_and_no_fill)
{
    Song s;
    const auto& st = drummer::fixture::factory ("rock");
    CHECK (! pb::canDerive (s.pattern, s.drummer, 0, &st)); // no recipe
    CHECK (pb::addVariation (s.pattern, s.drummer, s.stacks, 0, &st) == -1 && pb::addFill (s.pattern, s.drummer, s.stacks, 0, &st).slot == -1);
    CHECK (! pb::canDerive (s.pattern, s.drummer, 0, nullptr) && s.pattern.getNumParts() == 2);

    s.drummerPart (0);
    s.pattern.setNumStepsAt (0, 20); // a length the Drummer does not write
    CHECK (! pb::canDerive (s.pattern, s.drummer, 0, &st));
}

TEST (partblocks_a_fill_is_one_bar_of_the_same_recipe_with_the_wheel_at_the_top)
{
    Song s;
    const auto& st = s.drummerPart (1);
    s.drummer.fills[1] = 0.2;
    const auto result = pb::addFill (s.pattern, s.drummer, s.stacks, 1, &st);
    CHECK (result.slot == 2 && s.pattern.getNumParts() == 3 && s.pattern.getPatternName (2) == "Fill");
    CHECK (s.pattern.getNumStepsAt (2) == 16 && s.drummer.hasRecipe (2) && s.drummer.recipe (2) == s.drummer.recipe (1));
    CHECK (s.drummer.fills[2] == 1.0 && s.drummer.fills[1] == 0.2);
    CHECK (s.pattern.hasSteps (2));
    // The style's whole-bar fill is the Drummer's to draw: when the style has one, the part says so.
    const auto plan = drummer::generate (st, drummer::live::controlsFrom (s.drummer, 2), 7, 16);
    CHECK (result.drewFill == (plan.fill >= 0));
}
