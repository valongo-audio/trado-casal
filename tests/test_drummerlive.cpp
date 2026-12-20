#include "check.h"
#include "drummer_fixture.h"

#include "DrummerLive.h"

// Drummer live writing: pad mapping, the 30 Hz limit, "only cells that differ", the pinned section and
// one undo edit per gesture.

using namespace trado;
using namespace trado::drummer;

namespace
{
const style::Style& rock() { return fixture::factory ("rock"); }

/** A state with rock chosen, as the panel leaves it after choosing the style. */
DrummerState rockState()
{
    DrummerState s;
    live::chooseStyle (s.recipe (0), rock());
    return s;
}

bool slotEquals (const Pattern& p, int slot, const std::array<std::uint32_t, kDefaultRows * kMaxSteps>& cells)
{
    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            if (p.getRawAt (slot, v, s) != cells[static_cast<std::size_t> (v * kMaxSteps + s)])
                return false;

    return true;
}

std::array<std::uint32_t, kDefaultRows * kMaxSteps> cellsOf (const Pattern& p, int slot)
{
    std::array<std::uint32_t, kDefaultRows * kMaxSteps> out {};

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            out[static_cast<std::size_t> (v * kMaxSteps + s)] = p.getRawAt (slot, v, s);

    return out;
}

int hitsIn (const Pattern& p, int slot)
{
    int n = 0;

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            n += (p.getRawAt (slot, v, s) & cell::kOnBit) != 0 ? 1 : 0;

    return n;
}
} // namespace

TEST (drummerlive_pad_maps_pixels_both_ways_and_clamps)
{
    // x grows to the right (Complex), y grows upwards (Hard): the top-left corner is Simple / Hard.
    auto p = live::padFromPixels (0.0, 0.0, 100.0, 80.0);
    CHECK (p.x == 0.0 && p.y == 1.0);
    p = live::padFromPixels (100.0, 80.0, 100.0, 80.0);
    CHECK (p.x == 1.0 && p.y == 0.0);
    p = live::padFromPixels (25.0, 60.0, 100.0, 80.0);
    CHECK (std::abs (p.x - 0.25) < 1e-12 && std::abs (p.y - 0.25) < 1e-12);

    // Outside the pad clamps to its edge; a pad with no size gives the centre.
    p = live::padFromPixels (-30.0, 500.0, 100.0, 80.0);
    CHECK (p.x == 0.0 && p.y == 0.0);
    p = live::padFromPixels (10.0, 10.0, 0.0, 80.0);
    CHECK (p.x == 0.5 && p.y == 0.5);

    double px = 0.0, py = 0.0;
    live::pixelsFromPad ({ 0.25, 0.25 }, 100.0, 80.0, px, py);
    CHECK (std::abs (px - 25.0) < 1e-12 && std::abs (py - 60.0) < 1e-12);
}

TEST (drummerlive_rate_limiter_allows_thirty_writes_a_second)
{
    live::RateLimiter r (30);
    CHECK (r.ready (0.0)); // the first request of a gesture is never held back
    r.mark (0.0);
    CHECK (! r.ready (0.01));
    CHECK (! r.ready (0.033));
    CHECK (r.ready (1.0 / 30.0));
    r.mark (0.04);
    CHECK (! r.ready (0.07));
    CHECK (r.ready (0.08));
    r.reset();
    CHECK (r.ready (0.0401));

    // Over one simulated second of a drag at 1 kHz, at most 30 writes (+1 for the first one).
    live::RateLimiter d;
    int writes = 0;

    for (int ms = 0; ms < 1000; ++ms)
        if (d.ready (ms / 1000.0))
        {
            d.mark (ms / 1000.0);
            ++writes;
        }

    CHECK (writes <= kWriteRateHz + 1 && writes >= kWriteRateHz);
}

TEST (drummerlive_choose_style_turns_every_piece_with_material_on_and_centres_the_manners)
{
    DrummerState s;
    s.fills[0] = 0.7;
    s.recipe (0).seed = 99;
    s.recipe (0).pieces = DrummerState::kAllPieces;
    s.recipe (0).setManner (style::Piece::hihat, 0.4);
    s.setLocked (1, 3, true);

    const auto& st = rock();
    live::chooseStyle (s.recipe (0), st);
    CHECK (s.recipe (0).style == st.id);
    CHECK (s.recipe (0).complexity == st.start.x && s.recipe (0).intensity == st.start.y);
    CHECK (s.recipe (0).pieces == style::piecesWithMaterial (st)); // a complete kit, whatever start.pieces says
    CHECK (s.recipe (0).getManner (style::Piece::hihat) == 0.0);
    CHECK (s.fills[0] == 0.7 && s.recipe (0).seed == 99); // not part of the style
    CHECK (s.isLocked (1, 3));              // the sections' locks stay

    // A piece the style has no material for never starts on (the line above already says so, per piece).
    for (int p = 0; p < style::kNumPieces; ++p)
        if ((style::piecesWithMaterial (st) & (1u << p)) == 0)
            CHECK (! s.recipe (0).isPieceOn (static_cast<style::Piece> (p)));

    const auto c = live::controlsFrom (s);
    CHECK (c.complexity == s.recipe (0).complexity && c.intensity == s.recipe (0).intensity && c.fills == s.fills[0]);

    for (int p = 0; p < style::kNumPieces; ++p)
        CHECK (c.pieces[static_cast<std::size_t> (p)].on == s.recipe (0).isPieceOn (static_cast<style::Piece> (p)));
}

TEST (drummerlive_dice_always_draws_another_seed)
{
    std::uint64_t seed = 1;

    for (std::uint64_t i = 0; i < 100; ++i)
    {
        const auto next = live::nextSeed (seed, i);
        CHECK (next != seed);
        seed = next;
    }

    CHECK (live::nextSeed (5, 7) == live::nextSeed (5, 7)); // deterministic for the same input
}

TEST (drummerlive_context_reads_the_choke_and_the_track_settings)
{
    Pattern p;
    auto c = live::contextFrom (p);
    CHECK (c.chokeShared); // CH and OH share group 1 by default
    CHECK (c.trackSettings.empty());

    p.setChoke (style::roleRow (style::Role::hatOpen), 0);
    p.setRotation (0, 3);
    p.setDirection (1, direction::kBackward);
    p.setPatternRate (rate::kDefault + 1);
    c = live::contextFrom (p);
    CHECK (! c.chokeShared);
    CHECK (c.trackSettings.size() == 3);
    CHECK (c.trackSettings[0].row == 0 && c.trackSettings[0].setting == TrackSetting::rotation && c.trackSettings[0].value == 3);
    CHECK (c.trackSettings[1].row == 1 && c.trackSettings[1].setting == TrackSetting::direction);
    CHECK (c.trackSettings[2].row == -1 && c.trackSettings[2].setting == TrackSetting::patternRate);
}

TEST (drummerlive_begin_writes_nothing_and_only_a_write_changes_cells)
{
    Pattern p;
    const auto before = cellsOf (p, 0);
    live::LiveGesture g;
    g.begin (p);
    CHECK (g.isOpen() && g.slot() == 0);
    CHECK (slotEquals (p, 0, before)); // opening the gesture (entering the view) writes nothing

    const auto state = rockState();
    const int n = g.update (p, &rock(), state, 0.0);
    CHECK (n > 0);
    CHECK (g.lastStatus() == live::WriteStatus::ok);
    CHECK (hitsIn (p, 0) == g.lastPlan().hits());

    // The same state again writes nothing: only cells that differ are written.
    CHECK (g.update (p, &rock(), state, 1.0) == 0);
    g.cancel();
}

TEST (drummerlive_writes_at_most_thirty_times_a_second_and_always_the_final_state)
{
    Pattern p;
    undo::SectionStacks stacks;
    live::LiveGesture g;
    auto state = rockState();
    const auto* st = &rock();

    g.begin (p);
    state.recipe (0).complexity = 0.1;
    CHECK (g.update (p, st, state, 0.000) > 0);       // the first one goes through

    state.recipe (0).complexity = 0.9;                            // a big move 10 ms later: held back
    CHECK (g.update (p, st, state, 0.010) == 0);
    CHECK (g.isPending() && g.lastStatus() == live::WriteStatus::pending);
    CHECK (g.tick (p, st, state, 0.020) == 0);         // the timer: still too early
    CHECK (g.isPending());
    CHECK (g.tick (p, st, state, 0.034) > 0);          // the timer flushes it once the interval has passed
    CHECK (! g.isPending());

    auto expected = generate (*st, live::controlsFrom (state), state.recipe (0).seed, Guides {}, 16);
    CHECK (g.lastPlan().sameAs (expected));

    // A move that is still pending when the mouse is released is written by end().
    state.recipe (0).complexity = 0.4;
    CHECK (g.update (p, st, state, 0.040) == 0);
    CHECK (g.end (p, st, state, stacks));
    expected = generate (*st, live::controlsFrom (state), state.recipe (0).seed, Guides {}, 16);
    CHECK (g.lastPlan().sameAs (expected));
    CHECK (hitsIn (p, 0) == expected.hits());

    // The whole gesture is one edit of section A, and undoing it gives the empty pattern back.
    CHECK (stacks[0].size() == 1);
    CHECK (undo::undoSection (p, stacks, 0));
    CHECK (hitsIn (p, 0) == 0);
}

TEST (drummerlive_gesture_keeps_its_section_when_the_selected_pattern_changes)
{
    Pattern p;
    undo::SectionStacks stacks;
    const auto* st = &rock();
    auto state = rockState();

    // Section B already holds something of its own, with an edit in its history.
    p.setRawAt (1, 0, 3, cell::pack (true, 90, 100, 1));
    stacks[1].push ({ { undo::Kind::cell, 0, 3, cell::kDefault, cell::pack (true, 90, 100, 1) } });
    const auto bBefore = cellsOf (p, 1);
    const auto aBefore = cellsOf (p, 0);

    live::LiveGesture g;
    g.begin (p); // A is selected
    CHECK (g.slot() == 0);
    CHECK (g.update (p, st, state, 0.0) > 0);

    p.setSelectedPattern (1); // MIDI input switches to B in the middle of the drag
    state.recipe (0).complexity = 0.95;
    state.recipe (0).intensity = 0.9;
    g.update (p, st, state, 0.5);
    state.recipe (0).complexity = 0.05;
    g.update (p, st, state, 0.51); // pending
    CHECK (g.end (p, st, state, stacks));

    CHECK (slotEquals (p, 1, bBefore));  // B was never written...
    CHECK (stacks[1].size() == 1);       // ...and its history is the one it had
    CHECK (stacks[0].size() == 1);       // the gesture is one edit of A

    const auto expected = generate (*st, live::controlsFrom (state), state.recipe (0).seed, Guides {}, p.getNumStepsAt (0));
    CHECK (hitsIn (p, 0) == expected.hits());

    // Undo of A with B still selected puts A back and leaves B alone; B's own undo still undoes B's edit.
    CHECK (undo::undoSection (p, stacks, 0));
    CHECK (slotEquals (p, 0, aBefore));
    CHECK (slotEquals (p, 1, bBefore));
    CHECK (undo::undoSection (p, stacks, 1));
    CHECK (p.getRawAt (1, 0, 3) == cell::kDefault);
}

TEST (drummerlive_protects_generate_locked_rows_and_uses_their_hits_as_guides)
{
    Pattern p;
    undo::SectionStacks stacks;
    const auto* st = &rock();
    auto state = rockState();
    const int kick = style::roleRow (style::Role::kick), snare = style::roleRow (style::Role::snare);

    // The kick is a guide (locked with hits); the snare is a decided silence (locked, empty).
    p.setLocked (kick, true);
    p.setLocked (snare, true);
    const auto guideCell = cell::pack (true, 77, 40, 2);
    p.setRawAt (0, kick, 0, guideCell);
    p.setRawAt (0, kick, 6, guideCell);

    live::LiveGesture g;
    CHECK (live::oneShot (g, p, st, state, stacks));

    // Locked rows are not touched, not even the chance and repeat of the guide's cells.
    CHECK (p.getRawAt (0, kick, 0) == guideCell && p.getRawAt (0, kick, 6) == guideCell);

    for (int s = 0; s < kMaxSteps; ++s)
    {
        if (s != 0 && s != 6)
            CHECK (p.getRawAt (0, kick, s) == cell::kDefault);

        CHECK (p.getRawAt (0, snare, s) == cell::kDefault);
    }

    // The plan saw the kick as a guide (copied with its velocity) and the snare as protected.
    const auto& plan = g.lastPlan();
    CHECK (plan.at (style::Role::kick, 0).origin == Origin::guide && plan.at (style::Role::kick, 0).velocity == 77);
    CHECK (plan.hits (style::Role::snare) == 0);
    CHECK (hitsIn (p, 0) == plan.hits());
}

// regenerating a single piece (Alt+click on the dice) protects every row but the chosen one for that write only, on top of
// whatever the section's own locks already protect.
TEST (drummerlive_extra_protected_rows_keep_every_other_row_untouched)
{
    Pattern p;
    undo::SectionStacks stacks;
    const auto* st = &rock();
    auto state = rockState();

    live::LiveGesture g;
    CHECK (live::oneShot (g, p, st, state, stacks));
    const auto before = cellsOf (p, 0);

    const int kick = style::roleRow (style::Role::kick);
    const std::uint32_t everyRowButKick = DrummerState::kAllRows & ~(1u << kick);

    state.recipe (0).seed = live::nextSeed (state.recipe (0).seed, 1); // a different seed, so an unprotected row would be free to change
    live::LiveGesture g2;
    live::oneShot (g2, p, st, state, stacks, everyRowButKick);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        if (v == kick)
            continue;

        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getRawAt (0, v, s) == before[static_cast<std::size_t> (v * kMaxSteps + s)]);
    }
}

TEST (drummerlive_writes_the_whole_phrase_of_the_sections_length_and_never_changes_it)
{
    Pattern p;
    undo::SectionStacks stacks;
    const auto* st = &rock();
    auto state = rockState();
    state.recipe (2) = state.recipe (0); // part 2 has its own recipe; the other parts' recipes play no part
    state.fills[2] = 1.0;
    p.setNumStepsAt (2, 64);
    p.setSelectedPattern (2);

    live::LiveGesture g;
    CHECK (live::oneShot (g, p, st, state, stacks));
    CHECK (p.getNumStepsAt (2) == 64);
    CHECK (g.lastPlan().length == 64);
    CHECK (hitsIn (p, 2) == g.lastPlan().hits());
    CHECK (hitsIn (p, 0) == 0);
    CHECK (stacks[2].size() == 1 && stacks[0].size() == 0);
}

TEST (drummerlive_without_a_style_or_a_gesture_nothing_is_written)
{
    Pattern p;
    undo::SectionStacks stacks;
    live::LiveGesture g;
    const auto state = rockState();

    CHECK (g.update (p, &rock(), state, 0.0) == 0);
    CHECK (g.lastStatus() == live::WriteStatus::noGesture);
    CHECK (! g.end (p, &rock(), state, stacks));

    g.begin (p);
    CHECK (g.update (p, nullptr, state, 0.0) == 0);
    CHECK (g.lastStatus() == live::WriteStatus::noStyle);
    CHECK (! g.end (p, nullptr, state, stacks)); // nothing changed: no edit
    CHECK (stacks[0].size() == 0 && hitsIn (p, 0) == 0);

    CHECK (live::isSupportedLength (16) && live::isSupportedLength (32) && live::isSupportedLength (64));
    CHECK (! live::isSupportedLength (48) && ! live::isSupportedLength (20) && ! live::isSupportedLength (0));
}

TEST (drummerlive_choosing_a_style_sets_its_choke_groups)
{
    Pattern p;
    const int ch = style::roleRow (style::Role::hat), oh = style::roleRow (style::Role::hatOpen), kick = style::roleRow (style::Role::kick);
    p.setChoke (ch, 0);
    p.setChoke (oh, 0);
    p.setChoke (kick, 5);

    live::applyStyleChoke (p, rock());
    CHECK (p.getChoke (ch) != 0 && p.getChoke (ch) == p.getChoke (oh));
    CHECK (p.getChoke (kick) == 5);  // a role the style does not name is left alone

    auto st = fixture::emptyStyle();
    st.choke = { { "hat", "hat_open" }, { "snare", "rim" } };
    live::applyStyleChoke (p, st);
    CHECK (p.getChoke (ch) == 1 && p.getChoke (oh) == 1);
    CHECK (p.getChoke (style::roleRow (style::Role::snare)) == 2 && p.getChoke (style::roleRow (style::Role::rim)) == 2);
}

TEST (drummerlive_choosing_a_style_as_one_gesture_makes_its_choke_change_undoable)
{
    // Mirrors DrummerPanel::applyStyleChosen: applyStyleChoke must run between begin() (the snapshot) and end() (the diff), not
    // before begin(), or the snapshot already shows the new groups and Cmd+Z would not restore the old ones.
    undo::SectionStacks stacks;
    Pattern p;
    const int ch = style::roleRow (style::Role::hat);
    p.setChoke (ch, 0);
    const auto cellsBefore = cellsOf (p, 0);

    live::LiveGesture g;
    DrummerState state = rockState();
    g.begin (p);
    live::applyStyleChoke (p, rock());
    CHECK (p.getChoke (ch) != 0);
    CHECK (g.end (p, &rock(), state, stacks)); // one edit for both the cells and the choke

    CHECK (undo::undoSection (p, stacks, 0));
    CHECK (p.getChoke (ch) == 0);
    CHECK (slotEquals (p, 0, cellsBefore));
}

TEST (drummerlive_choosing_a_style_does_not_mix_its_choke_with_the_users_groups)
{
    // Finding 3: the user already shares group 1 between Crash and Ride; choosing a style that only names hats must not
    // reuse group 1 for them, or the closed hat would cut the crash.
    Pattern p;
    const int ch = style::roleRow (style::Role::hat), oh = style::roleRow (style::Role::hatOpen);
    const int crash = style::roleRow (style::Role::crash), ride = style::roleRow (style::Role::ride);
    p.setChoke (crash, 1);
    p.setChoke (ride, 1);

    live::applyStyleChoke (p, rock()); // rock names only hat and hat_open, and would start counting from 1
    CHECK (p.getChoke (ch) != 0 && p.getChoke (ch) == p.getChoke (oh));
    CHECK (p.getChoke (ch) != p.getChoke (crash));
    CHECK (p.getChoke (crash) == 1 && p.getChoke (ride) == 1); // left alone
}

TEST (drummerlive_each_part_uses_its_own_fills_wheel)
{
    const auto* st = &rock();
    auto state = rockState();
    state.recipe (1) = state.recipe (0); // the same recipe in both parts: only the wheel differs
    state.fills[1] = 1.0; // a whole-bar fill in part 1 only
    CHECK (live::controlsFrom (state, 0).fills == 0.0 && live::controlsFrom (state, 1).fills == 1.0 && live::controlsFrom (state, 2).fills == 0.0);
    CHECK (live::controlsFrom (state, kNumPatterns).fills == 0.0);

    undo::SectionStacks stacks;
    Pattern p;
    p.setNumStepsAt (0, 32);
    p.setNumStepsAt (1, 32);

    live::LiveGesture g;
    p.setSelectedPattern (0);
    CHECK (live::oneShot (g, p, st, state, stacks));
    CHECK (g.lastPlan().fill < 0);

    p.setSelectedPattern (1);
    live::LiveGesture g1;
    CHECK (live::oneShot (g1, p, st, state, stacks));
    CHECK (g1.lastPlan().fill >= 0 && g1.lastPlan().fillLength == 16);
}

TEST (drummerlive_each_part_writes_with_its_own_recipe_and_a_manual_part_writes_nothing)
{
    const auto* st = &rock();
    DrummerState state;
    live::chooseStyle (state.recipe (0), rock());
    live::chooseStyle (state.recipe (1), rock());
    state.recipe (0).complexity = 0.15;
    state.recipe (1).complexity = 0.9;
    state.recipe (1).intensity = 0.85;
    state.recipe (1).seed = 4242;
    state.recipe (1).setPieceOn (style::Piece::crash, false);

    // Choosing a style touches only the recipe it is given.
    const auto zero = state.recipe (0);
    live::chooseStyle (state.recipe (1), rock());
    CHECK (state.recipe (0) == zero);
    CHECK (state.recipe (1).seed == 4242); // the seed is not part of the style
    state.recipe (1).complexity = 0.9;
    state.recipe (1).intensity = 0.85;
    state.recipe (1).setPieceOn (style::Piece::crash, false);

    // The controls of each part are its recipe's.
    CHECK (live::controlsFrom (state, 0).complexity == 0.15 && live::controlsFrom (state, 1).complexity == 0.9);
    CHECK (live::controlsFrom (state, 1).intensity == 0.85 && ! live::controlsFrom (state, 1).piece (style::Piece::crash).on);
    CHECK (live::controlsFrom (state, 0).piece (style::Piece::crash).on == state.recipe (0).isPieceOn (style::Piece::crash));

    Pattern p;
    undo::SectionStacks stacks;
    p.setSelectedPattern (1);
    live::LiveGesture g;
    CHECK (live::oneShot (g, p, st, state, stacks));
    const auto expected = generate (*st, live::controlsFrom (state, 1), 4242, Guides {}, p.getNumStepsAt (1));
    CHECK (g.lastPlan().sameAs (expected));
    CHECK (hitsIn (p, 1) == expected.hits() && hitsIn (p, 0) == 0);
    CHECK (! g.lastPlan().sameAs (generate (*st, live::controlsFrom (state, 0), state.recipe (0).seed, Guides {}, p.getNumStepsAt (1))));

    // Part 2 is manual: even with a style handed in, the gesture writes nothing and records nothing.
    p.setRawAt (2, 0, 0, cell::pack (true, 100, 100, 1)); // its hand-made cells
    const auto manualBefore = cellsOf (p, 2);
    p.setSelectedPattern (2);
    live::LiveGesture m;
    CHECK (! live::oneShot (m, p, st, state, stacks));
    CHECK (m.lastStatus() == live::WriteStatus::noStyle);
    CHECK (slotEquals (p, 2, manualBefore) && stacks[2].size() == 0);
}

TEST (drummerlive_browsing_styles_is_one_edit_and_esc_takes_it_back)
{
    const auto& a = fixture::factory ("rock");
    const auto& b = fixture::factory ("house");
    CHECK (! a.id.empty() && ! b.id.empty());

    Pattern p;
    undo::SectionStacks stacks;
    DrummerState state;
    live::chooseStyle (state.recipe (0), a);
    live::LiveGesture first;
    live::oneShot (first, p, &a, state, stacks);
    const auto cellsOf = [&]
    {
        std::vector<std::uint32_t> v;

        for (int r = 0; r < p.getNumRows(); ++r)
            for (int s = 0; s < p.getNumStepsAt (0); ++s)
                v.push_back (p.getRawAt (0, r, s));

        return v;
    };

    const auto atOpen = cellsOf();
    const auto stateAtOpen = state;
    const auto depthAtOpen = stacks[0].size();

    // Done: three styles looked at, one edit.
    live::LiveGesture g (1000);
    g.begin (p);
    live::previewStyle (p, state.recipe (0), b);
    g.update (p, &b, state, 1.0);
    live::previewStyle (p, state.recipe (0), a);
    g.update (p, &a, state, 2.0);
    live::previewStyle (p, state.recipe (0), b);
    g.update (p, &b, state, 3.0);
    CHECK (cellsOf() != atOpen && state.recipe (0).style == b.id);
    CHECK (g.end (p, &b, state, stacks) && stacks[0].size() == depthAtOpen + 1);
    CHECK (undo::undoSection (p, stacks, 0, &state) && cellsOf() == atOpen);

    // Esc: the same visit leaves the cells, the state and the history as they were.
    state = stateAtOpen;
    live::LiveGesture h (1000);
    h.begin (p);
    live::previewStyle (p, state.recipe (0), b);
    h.update (p, &b, state, 1.0);
    CHECK (cellsOf() != atOpen);
    live::revertStyleSession (h, p, &b, state, stateAtOpen, stacks);
    CHECK (cellsOf() == atOpen);
    CHECK (state.recipe (0).style == stateAtOpen.recipe (0).style && state.recipe (0).pieces == stateAtOpen.recipe (0).pieces && state.recipe (0).complexity == stateAtOpen.recipe (0).complexity);
    CHECK (stacks[0].size() == depthAtOpen && ! stacks[0].canRedo()); // the visit left nothing, not even a redo
}

// Cmd+Z of a Drummer gesture gives back the cells AND the recipe of its part.
TEST (drummerlive_a_gesture_begun_with_the_state_undoes_the_recipe_with_the_cells)
{
    Pattern p;
    undo::SectionStacks stacks;
    const auto* st = &rock();
    auto state = rockState();
    live::LiveGesture first;
    CHECK (live::oneShot (first, p, st, state, stacks));
    const auto cellsBefore = cellsOf (p, 0);
    const auto recipeBefore = state.recipe (0);

    // A pad drag: the recipe changes after begin(), as the panel does it.
    live::LiveGesture g;
    g.begin (p, state);
    state.recipe (0).complexity = 0.95;
    state.recipe (0).intensity = 0.9;
    g.update (p, st, state, 0.0);
    CHECK (g.end (p, st, state, stacks));
    CHECK (! slotEquals (p, 0, cellsBefore));

    CHECK (undo::undoSection (p, stacks, 0, &state));
    CHECK (slotEquals (p, 0, cellsBefore) && state.recipe (0) == recipeBefore);
    CHECK (undo::redoSection (p, stacks, 0, &state));
    CHECK (DrummerLimits::sameValue (state.recipe (0).complexity, 0.95) && ! slotEquals (p, 0, cellsBefore));

    // A manual part that gets a recipe in the gesture (the pad on a manual part): undo makes it manual again, with its hand-made cells.
    p.setRawAt (1, 0, 2, cell::pack (true, 100, 100, 1));
    const auto manualCells = cellsOf (p, 1);
    p.setSelectedPattern (1);
    live::LiveGesture m;
    m.begin (p, state);
    state.recipe (1) = state.recipe (0);
    state.recipe (1).complexity = 0.3;
    CHECK (m.end (p, st, state, stacks));
    CHECK (state.hasRecipe (1) && ! slotEquals (p, 1, manualCells));
    CHECK (undo::undoSection (p, stacks, 1, &state));
    CHECK (! state.hasRecipe (1) && state.recipe (1).isDefault() && slotEquals (p, 1, manualCells));
}

TEST (drummerlive_a_manual_part_starts_from_the_last_recipe_used_or_the_nearest_part)
{
    DrummerState state;
    const auto any = [] (const std::string&) { return true; };
    const auto noHouse = [] (const std::string& id) { return id != "house"; };

    // Nothing to copy: no style, the pad waits for a style.
    CHECK (! live::startRecipe (state, 2, 4, nullptr, any).hasStyle());
    Recipe none;
    CHECK (! live::startRecipe (state, 2, 4, &none, any).hasStyle());

    // The last recipe used wins, wherever it came from (a part since deleted, or moved).
    Recipe last;
    last.style = "house";
    last.complexity = 0.2;
    last.seed = 99;
    state.recipe (0).style = "rock";
    state.recipe (3).style = "funk";
    CHECK (live::startRecipe (state, 2, 4, &last, any) == last);

    // Its style is not in the library: the nearest part with one, the earlier first at the same distance.
    CHECK (live::startRecipe (state, 2, 4, &last, noHouse).style == "funk");   // part 3 is one away, part 0 two
    CHECK (live::startRecipe (state, 1, 4, nullptr, any).style == "rock");     // part 0 is one away, part 3 two
    state.recipe (2).style = "pop";
    CHECK (live::startRecipe (state, 1, 4, nullptr, any).style == "rock");     // 0 and 2 both one away: the earlier
    CHECK (live::startRecipe (state, 1, 4, nullptr, noHouse).style == "rock");

    // Only the parts that exist count, and a part never copies itself.
    state.recipe (2) = {};
    state.recipe (3).style = "funk";
    CHECK (! live::startRecipe (state, 0, 1, nullptr, any).hasStyle());
    CHECK (! live::startRecipe (state, 1, 3, nullptr, [] (const std::string& id) { return id != "rock"; }).hasStyle()); // part 3 does not exist
}

TEST (drummerlive_piece_reroll_respects_other_rows_and_undoes_in_one_step)
{
    Pattern p;
    undo::SectionStacks stacks;
    const auto* st = &rock();
    auto state = rockState();
    live::LiveGesture g;
    CHECK (live::oneShot (g, p, st, state, stacks));
    const auto before = cellsOf (p, 0);
    const auto seedBefore = state.recipe (0).seed;

    const int ch = style::roleRow (style::Role::hat);
    const int oh = style::roleRow (style::Role::hatOpen);
    const std::uint32_t hatRows = (1u << ch) | (1u << oh);

    // Reroll only the hat rows across several seeds until hat changes; non-hat rows must stay identical.
    bool changed = false;
    for (int i = 1; i <= 8 && ! changed; ++i)
    {
        g.begin (p, state);
        state.recipe (0).seed = live::nextSeed (state.recipe (0).seed, static_cast<std::uint64_t> (i) * 12345u);
        changed = g.end (p, st, state, stacks, ~hatRows);

        for (int v = 0; v < kDefaultRows; ++v)
            if (((hatRows >> v) & 1u) == 0)
                for (int s = 0; s < kMaxSteps; ++s)
                    CHECK (p.getRawAt (0, v, s) == before[static_cast<std::size_t> (v * kMaxSteps + s)]);
    }

    CHECK (changed);
    CHECK (undo::undoSection (p, stacks, 0, &state));
    CHECK (slotEquals (p, 0, before) && state.recipe (0).seed == seedBefore);
}

TEST (drummerlive_piece_gesture_protects_other_rows_during_update_and_tick)
{
    Pattern pattern;
    auto state = rockState();
    live::LiveGesture gesture;
    undo::SectionStacks stacks;
    live::oneShot (gesture, pattern, &rock(), state, stacks);
    const auto before = cellsOf (pattern, 0);
    const auto kick = static_cast<unsigned> (pattern.getRowOfRole (static_cast<int> (style::Role::kick)));
    const std::uint32_t protectedRows = ~(1u << kick);
    gesture.begin (pattern, state);
    state.recipe (0).complexity = 0.9;
    gesture.update (pattern, &rock(), state, 0.0, protectedRows);
    state.recipe (0).complexity = 0.4;
    gesture.update (pattern, &rock(), state, 0.001, protectedRows);
    gesture.tick (pattern, &rock(), state, 1.0, protectedRows);
    gesture.end (pattern, &rock(), state, stacks, protectedRows);
    for (int row = 0; row < kDefaultRows; ++row)
        if (static_cast<unsigned> (row) != kick)
            for (int step = 0; step < kMaxSteps; ++step)
                CHECK (pattern.getRawAt (0, row, step) == before[static_cast<std::size_t> (row * kMaxSteps + step)]);
}
