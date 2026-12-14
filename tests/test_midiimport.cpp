#include "check.h"

#include "MidiExport.h"
#include "MidiImportFile.h"

// Importing a.mid into a part.

using namespace trado;

namespace
{
std::vector<midiimport::Note> notesOf (std::initializer_list<std::array<double, 3>> list)
{
    std::vector<midiimport::Note> out;

    for (const auto& n : list)
        out.push_back ({ n[0], static_cast<int> (n[1]), static_cast<int> (n[2]) });

    return out;
}
} // namespace

TEST (midiimport_quantises_to_sixteenths_and_maps_the_notes_to_tracks)
{
    Pattern p;
    // beat 0 kick, 0.26 (-> step 1) snare, 1.0 (-> step 4) closed hat, a note nobody plays, a note past 4 bars
    const auto g = midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 }, { 0.26, 38, 90 }, { 1.0, 42, 70 }, { 0.5, 100, 80 }, { 17.0, 36, 100 } }), 4.0);
    CHECK (g.numSteps == 16 && g.hits == 3 && g.unmapped == 1 && g.truncated == 1);
    CHECK (g.velocity[0][0] == 100 && g.velocity[1][1] == 90 && g.velocity[4][4] == 70);
}

TEST (midiimport_uses_the_note_map_first_then_general_midi)
{
    Pattern p;
    p.setNote (0, 60); // the kick now plays 60
    p.setNote (5, 61);
    const auto g = midiimport::quantise (p, notesOf ({ { 0.0, 60, 100 }, { 0.25, 61, 100 }, { 0.5, 38, 100 }, { 0.75, 36, 100 } }), 0.0);
    CHECK (g.velocity[0][0] == 100 && g.velocity[5][1] == 100 && g.velocity[1][2] == 100); // 60 -> kick, 61 -> OH, 38 -> snare by General MIDI
    CHECK (g.unmapped == 0 && g.velocity[0][3] == 100); // 36 is nobody's note now, but it is the General MIDI note of the kick row: it still lands there
}

TEST (midiimport_length_follows_the_file_in_whole_bars_and_the_last_note)
{
    Pattern p;
    CHECK (midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 } }), 4.0).numSteps == 16);
    CHECK (midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 } }), 4.5).numSteps == 32);
    CHECK (midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 } }), 8.0).numSteps == 32);
    CHECK (midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 } }), 12.0).numSteps == 64);
    CHECK (midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 } }), 0.0).numSteps == 16);                  // unknown length
    CHECK (midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 }, { 6.0, 38, 100 } }), 4.0).numSteps == 32); // a note in bar 2 beats a short file
}

TEST (midiimport_collisions_keep_the_louder_hit_and_velocity_is_clamped)
{
    Pattern p;
    const auto g = midiimport::quantise (p, notesOf ({ { 0.0, 36, 60 }, { 0.05, 36, 110 }, { 1.0, 38, 0 }, { 2.0, 38, 300 } }), 4.0);
    CHECK (g.velocity[0][0] == 110 && g.merged == 1 && g.hits == 3);
    CHECK (g.velocity[1][4] == 1 && g.velocity[1][8] == 127);
}

TEST (midiimport_a_pickup_note_at_the_files_declared_end_wraps_to_step_0)
{
    Pattern p;
    // A 1-bar file (lengthBeats 4.0): a note at beat 3.9 rounds to step 16, exactly the file's declared end (the first step
    // of a second bar it does not have). It must wrap to step 0, not grow the part to 32 steps (finding 5).
    const auto g = midiimport::quantise (p, notesOf ({ { 3.9, 36, 100 } }), 4.0);
    CHECK (g.numSteps == 16 && g.hits == 1);
    CHECK (g.velocity[0][0] == 100);

    // A note genuinely past the end (not landing exactly on the boundary) still grows the part as before.
    const auto g2 = midiimport::quantise (p, notesOf ({ { 4.25, 36, 100 } }), 4.0);
    CHECK (g2.numSteps == 32 && g2.velocity[0][17] == 100);
}

TEST (midiimport_note_repeat_2_subnote_merges_into_the_same_step_instead_of_inventing_one)
{
    Pattern p;
    // Step 0 (beat 0) plus its Note Repeat 2 subnote at +0.5 step (beat 0.125): the second note must fold back into step 0,
    // not invent a hit at step 1 (finding 4).
    const auto g = midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 }, { 0.125, 36, 90 } }), 4.0);
    CHECK (g.hits == 1 && g.merged == 1);
    CHECK (g.velocity[0][0] == 100 && g.velocity[0][1] == 0);
}

TEST (midiimport_note_repeat_3_third_subnote_merges_into_the_same_step_instead_of_inventing_one)
{
    Pattern p;
    // Step 0 plus its Note Repeat 3 subnotes at +1/3 and +2/3 step: none should create a hit at step 1.
    const auto g = midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 }, { 1.0 / 12.0, 36, 80 }, { 2.0 / 12.0, 36, 70 } }), 4.0);
    CHECK (g.hits == 1 && g.merged == 2);
    CHECK (g.velocity[0][0] == 100 && g.velocity[0][1] == 0);
}

TEST (midiimport_a_note_delayed_exactly_half_a_step_by_swing_75_rounds_down_to_its_own_step)
{
    Pattern p;
    // Step 1 (beat 0.25) delayed half a step (0.125 beat) by swing 75 lands on beat 0.375: it must stay on step 1, not jump
    // to step 2 (finding 4). No other hit on this row, so this is the tie-breaking rule alone, not the Note Repeat fold-back.
    const auto g = midiimport::quantise (p, notesOf ({ { 0.375, 36, 100 } }), 4.0);
    CHECK (g.hits == 1 && g.velocity[0][1] == 100 && g.velocity[0][2] == 0);
}

TEST (midiimport_write_replaces_the_whole_part_and_never_locks)
{
    Pattern p;
    p.setSelectedPattern (2);
    p.set (3, 3, true);
    p.setCellLocked (3, 3, true);
    p.setSelectedPattern (0);

    const auto g = midiimport::quantise (p, notesOf ({ { 0.0, 36, 100 }, { 4.0, 38, 80 } }), 8.0);
    CHECK (midiimport::write (p, g, 2) == 2);
    CHECK (p.getNumStepsAt (2) == 32);
    CHECK ((p.getRawAt (2, 0, 0) & cell::kOnBit) != 0 && (p.getRawAt (2, 1, 16) & cell::kOnBit) != 0);
    CHECK ((p.getRawAt (2, 3, 3) & cell::kOnBit) == 0 && ! p.getCellLockedAt (2, 3, 3) && ! p.getCellLockedAt (2, 0, 0));
    CHECK (p.getCellAt (2, 0, 0).velocity == 100 && p.getCellAt (2, 0, 0).chance == 100 && p.getCellAt (2, 0, 0).repeat == 1);
    CHECK (midiimport::write (p, g, kNumPatterns) == 0);
}

TEST (midiimport_a_part_exported_as_mid_comes_back_the_same)
{
    Pattern a;
    a.setNumParts (2);
    a.setSelectedPattern (1);
    a.setNumSteps (32);
    a.set (0, 0, true);
    a.set (0, 10, true);
    a.set (1, 4, true);
    a.set (1, 20, true);
    a.set (4, 31, true);
    a.setVelocity (1, 20, 77);

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_midiimport_test");
    dir.deleteRecursively();
    CHECK (midiexport::writeAllParts (a, 0, 120.0, dir) == 2);

    Pattern b;
    const auto outcome = midiimport::importInto (b, 3, dir.getChildFile (midiexport::partFileStem ("", 1, "", 2) + ".mid"));
    CHECK (outcome.read && outcome.written == 5 && outcome.grid.numSteps == 32);

    for (int row = 0; row < kDefaultRows; ++row)
        for (int step = 0; step < 32; ++step)
            CHECK (((b.getRawAt (3, row, step) & cell::kOnBit) != 0) == ((a.getRawAt (1, row, step) & cell::kOnBit) != 0));

    CHECK (b.getCellAt (3, 1, 20).velocity == 77);
    CHECK (b.getNumStepsAt (3) == 32);

    // Not a MIDI file, missing, empty: nothing is read and the part is untouched.
    dir.getChildFile ("junk.mid").replaceWithText ("not midi");
    CHECK (! midiimport::importInto (b, 3, dir.getChildFile ("junk.mid")).read);
    CHECK (! midiimport::importInto (b, 3, dir.getChildFile ("missing.mid")).read);
    CHECK (b.getNumStepsAt (3) == 32 && b.getCellAt (3, 1, 20).velocity == 77);
    dir.deleteRecursively();
}

TEST (midiimport_repeat_2_repeat_3_and_swing_75_round_trip_without_inventing_hits)
{
    // Finding 4: a step exported with Note Repeat invents a hit one step later on import, and so does a step delayed half a
    // step by swing 75 (the maximum). Real export timing (Scheduler, through writeAllParts), not the hand-built beats of the
    // quantise() tests above.
    Pattern a;
    a.setNumParts (1);
    a.setSelectedPattern (0);
    a.setNumSteps (16);
    a.setSwing (75);
    a.set (0, 0, true);
    CHECK (a.setRepeat (0, 0, 2)); // even step: swing does not delay it, isolating the Note Repeat fold-back
    a.set (1, 4, true);
    CHECK (a.setRepeat (1, 4, 3)); // even step, Repeat 3: its third subnote (+2/3 step) is the one past a tie
    a.set (2, 3, true); // odd step, Repeat 1: swing alone delays it exactly half a step

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_midiimport_repeat_swing_test");
    dir.deleteRecursively();
    CHECK (midiexport::writeAllParts (a, 0, 120.0, dir) == 1);

    Pattern b;
    const auto outcome = midiimport::importInto (b, 0, dir.getChildFile (midiexport::partFileStem ("", 0, "", 1) + ".mid"));
    CHECK (outcome.read && outcome.grid.hits == 3 && outcome.grid.merged == 3); // 3 steps; Repeat 2 and 3 add 1 and 2 merges

    CHECK ((b.getRawAt (0, 0, 0) & cell::kOnBit) != 0 && (b.getRawAt (0, 0, 1) & cell::kOnBit) == 0);
    CHECK ((b.getRawAt (0, 1, 4) & cell::kOnBit) != 0 && (b.getRawAt (0, 1, 5) & cell::kOnBit) == 0);
    CHECK ((b.getRawAt (0, 2, 3) & cell::kOnBit) != 0 && (b.getRawAt (0, 2, 4) & cell::kOnBit) == 0);
    dir.deleteRecursively();
}
