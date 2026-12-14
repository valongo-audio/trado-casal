#include "CasalFollow.h"
#include "check.h"

namespace
{
casal::FollowSettings follow (bool followOn = true, bool transposeOn = true)
{
    casal::FollowSettings s;
    s.followOn = followOn;
    s.transposeOn = transposeOn;
    return s;
}
}

TEST (casal_follow_two_held_notes_are_the_chord_by_pitch_class)
{
    casal::MidiFollow f;
    const auto s = follow();
    for (int n : { 40, 44, 47 }) // E, G#, B in the range
        f.noteOn (n, s);
    CHECK (f.chordActive (true));
    const auto c = f.chord();
    CHECK (c.count == 3 && c.root == casal::kBaseNote + 4 && c.offset[0] == 0 && c.offset[1] == 4 && c.offset[2] == 7);
    f.noteOff (44, s);
    CHECK (f.chord().count == 2);
    f.noteOff (47, s);
    CHECK (! f.chordActive (true));
}

TEST (casal_follow_inversions_and_octaves_collapse_to_pitch_classes)
{
    casal::MidiFollow f;
    const auto s = follow();
    for (int n : { 36, 43, 52, 48 }) // C, G, E, C: a doubled root and a first-inversion order of entry
        f.noteOn (n, s);
    const auto c = f.chord();
    CHECK (c.count == 3 && c.root == casal::kBaseNote && c.offset[0] == 0 && c.offset[1] == 4 && c.offset[2] == 7);
}

TEST (casal_follow_off_means_no_chord_and_plain_transpose)
{
    casal::MidiFollow f;
    const auto s = follow (false);
    f.noteOn (50, s);
    f.noteOn (52, s);
    CHECK (! f.chordActive (false));
    CHECK (f.transpose() == 4); // the last note played stays, as in Transpose by MIDI
    f.noteOff (52, s);
    f.noteOff (50, s);
    CHECK (f.transpose() == 4);
}

TEST (casal_follow_a_lone_note_transposes_and_a_chord_discards_its_first_note)
{
    casal::MidiFollow f;
    const auto s = follow();
    f.noteOn (50, s); // C2 + 2
    CHECK (f.transpose() == 2);
    f.noteOff (50, s);
    CHECK (f.transpose() == 2 && ! f.chordActive (true)); // tapped: stays

    f.noteOn (55, s); // the start of a chord...
    CHECK (f.transpose() == 7);
    f.noteOn (59, s); // ...a second note joins: back to the previous transposition
    CHECK (f.transpose() == 2 && f.chordActive (true));
    f.noteOff (55, s);
    f.noteOff (59, s);
    CHECK (f.transpose() == 2);
}

TEST (casal_follow_ignores_notes_outside_the_range_and_all_notes_off_clears)
{
    casal::MidiFollow f;
    const auto s = follow();
    f.noteOn (30, s);
    f.noteOn (70, s);
    CHECK (f.heldCount() == 0);
    f.noteOn (40, s);
    f.noteOn (43, s);
    CHECK (f.heldCount() == 2);
    f.allNotesOff();
    CHECK (f.heldCount() == 0 && ! f.chordActive (true));
}
