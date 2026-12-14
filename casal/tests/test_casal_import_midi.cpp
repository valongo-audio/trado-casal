#include "check.h"

#include "CasalImportMidi.h"

namespace
{
struct Note { int step; int pitch; int velocity = 100; double lengthSteps = 1.0; double offset = 0.0; };

// A one-track file at 480 ppq; a step of 1/16 is 120 ticks. The notes are made up for the test.
juce::MidiFile fileOf (const std::vector<Note>& notes)
{
    juce::MidiMessageSequence seq;
    for (const auto& n : notes)
    {
        const double on = (n.step + n.offset) * 120.0;
        seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), on + n.lengthSteps * 120.0);
    }
    seq.updateMatchedPairs();
    juce::MidiFile f;
    f.setTicksPerQuarterNote (480);
    f.addTrack (seq);
    return f;
}

casal::Snapshot baseCMajor()
{
    auto s = casal::Pattern::defaultSnapshot();
    s.root = 0; s.mode = 0; s.rate = casal::Rate16;
    return s;
}
} // namespace

TEST (casal_import_midi_notes_become_degrees_gate_length_and_velocity)
{
    // C3 D3 E3 (60 is C4 in the plugin's numbering: degree 0 of C is note 48) -> C3 = 48 = degree 0, D = 1, E = 2, G = 4, C one octave up = 7.
    const auto r = casal::midiimport::importMidi (fileOf ({ { 0, 48, 100, 1.0 }, { 2, 50, 80, 0.5 }, { 4, 52, 64, 2.0 }, { 8, 55, 127, 1.0 }, { 12, 60, 90, 1.0 } }), baseCMajor());
    CHECK (r.ok && r.error.isEmpty());
    const auto& s = r.snapshot;
    CHECK (r.report.notes == 5 && r.report.used == 5 && r.report.steps == 16 && r.report.bars == 1);
    CHECK (r.report.outOfScale == 0 && r.report.offGrid == 0 && r.report.beyond == 0 && r.report.octavesUp == 0);
    for (int l : { (int) casal::Gate, (int) casal::PitchA, (int) casal::Length, (int) casal::Velocity })
        CHECK (s.length[(size_t) l] == 16 && s.laneOn[(size_t) l]);
    CHECK (s.steps[casal::Gate][0] == 1 && s.steps[casal::Gate][1] == 0 && s.steps[casal::Gate][2] == 1 && s.steps[casal::Gate][4] == 1
           && s.steps[casal::Gate][8] == 1 && s.steps[casal::Gate][12] == 1);
    CHECK (s.steps[casal::PitchA][0] == 0 && s.steps[casal::PitchA][2] == 1 && s.steps[casal::PitchA][4] == 2 && s.steps[casal::PitchA][8] == 4
           && s.steps[casal::PitchA][12] == 7);
    CHECK (s.steps[casal::Velocity][2] == 80 && s.steps[casal::Velocity][8] == 127);
    CHECK (s.steps[casal::Length][2] == 50 && s.steps[casal::Length][0] == 100 && s.steps[casal::Length][4] == 100); // half a step, a step, two steps (capped)
    CHECK (s.pitchMode[0] == casal::PitchScale);
    CHECK (s.valid());
}

TEST (casal_import_midi_warns_about_notes_off_the_scale_and_the_grid_and_chords)
{
    const auto r = casal::midiimport::importMidi (fileOf ({ { 0, 49, 100, 1.0 },                 // C# in C major: outside the scale -> the degree below (C)
                                                          { 1, 50, 100, 1.0, 0.4 },              // D, 0.4 step late: off the grid
                                                          { 2, 52, 100, 1.0 }, { 2, 55, 100, 1.0 } }), baseCMajor()); // a dyad: the highest stays
    CHECK (r.ok);
    CHECK (r.report.outOfScale == 1 && r.report.offGrid == 1 && r.report.chordNotes == 1 && r.report.used == 3);
    CHECK (r.snapshot.steps[casal::PitchA][0] == 0 && r.snapshot.steps[casal::PitchA][1] == 1 && r.snapshot.steps[casal::PitchA][2] == 4);
    const auto text = casal::midiimport::describe (r.report, casal::Rate16);
    CHECK (text.contains ("outside the scale") && text.contains ("off the grid") && text.contains ("one note per step") && text.contains ("1/16"));
}

TEST (casal_import_midi_loop_length_octaves_and_the_cap_of_32_steps)
{
    // Notes below degree 0 are moved up whole octaves.
    const auto low = casal::midiimport::importMidi (fileOf ({ { 0, 36, 100, 1.0 }, { 4, 43, 100, 1.0 } }), baseCMajor()); // C2 and G2
    CHECK (low.ok && low.report.octavesUp == 1);
    CHECK (low.snapshot.steps[casal::PitchA][0] == 0 && low.snapshot.steps[casal::PitchA][4] == 4);

    // Long files: 32 steps at most, the rest is reported.
    std::vector<Note> many;
    for (int i = 0; i < 40; ++i)
        many.push_back ({ i, 48 + (i % 7), 100, 1.0 });
    const auto big = casal::midiimport::importMidi (fileOf (many), baseCMajor());
    CHECK (big.ok && big.report.steps == 32 && big.report.bars == 2 && big.report.beyond == 8 && big.report.used == 32);

    // A pitch above the cell's range is lowered to the highest degree.
    const auto high = casal::midiimport::importMidi (fileOf ({ { 0, 120, 100, 1.0 } }), baseCMajor());
    CHECK (high.ok && high.report.clamped == 1 && high.snapshot.steps[casal::PitchA][0] == casal::kMaxDegree);

    // A different rate changes the grid: at 1/8 a step is 240 ticks, so notes every 240 ticks are on the grid.
    auto eighths = baseCMajor();
    eighths.rate = casal::Rate8;
    juce::MidiMessageSequence seq;
    for (int i = 0; i < 4; ++i)
    {
        seq.addEvent (juce::MidiMessage::noteOn (1, 48 + i, (juce::uint8) 100), i * 240.0);
        seq.addEvent (juce::MidiMessage::noteOff (1, 48 + i), i * 240.0 + 200.0);
    }
    juce::MidiFile f;
    f.setTicksPerQuarterNote (480);
    f.addTrack (seq);
    const auto e = casal::midiimport::importMidi (f, eighths);
    CHECK (e.ok && e.report.offGrid == 0 && e.report.steps == 8 && e.report.bars == 1 && e.snapshot.steps[casal::Gate][3] == 1);
}

TEST (casal_import_midi_never_touches_the_key_or_the_chord_lane_and_rejects_empty_files)
{
    auto base = baseCMajor();
    base.root = 2; base.mode = 4;
    base.chordLength = 2; base.stepsPerChord = 8; base.chordDegree[0] = 5; base.chordDegree[1] = 1;
    base.swing = 60; base.channel = 4;
    const auto r = casal::midiimport::importMidi (fileOf ({ { 0, 50, 100, 1.0 }, { 4, 53, 100, 1.0 } }), base);
    CHECK (r.ok);
    CHECK (r.snapshot.root == 2 && r.snapshot.mode == 4 && r.snapshot.chordLength == 2 && r.snapshot.stepsPerChord == 8
           && r.snapshot.chordDegree == base.chordDegree && r.snapshot.swing == 60 && r.snapshot.channel == 4);
    CHECK (r.snapshot.steps[casal::PitchA][0] == 0 && r.snapshot.steps[casal::PitchA][4] == 2); // D3 = degree 0 of D Dorian, F = degree 2

    juce::MidiFile empty;
    empty.setTicksPerQuarterNote (480);
    const auto none = casal::midiimport::importMidi (empty, base);
    CHECK (! none.ok && none.error.isNotEmpty());
    juce::MidiFile smpte;
    smpte.setSmpteTimeFormat (25, 40);
    CHECK (! casal::midiimport::importMidi (smpte, base).ok);

    // From disk: a file written with the JUCE writer reads back to the same result; a text file is rejected.
    juce::TemporaryFile tmp (".mid");
    {
        juce::FileOutputStream out (tmp.getFile());
        CHECK (fileOf ({ { 0, 50, 100, 1.0 }, { 4, 53, 100, 1.0 } }).writeTo (out));
    }
    const auto disk = casal::midiimport::importMidiFile (tmp.getFile(), base);
    CHECK (disk.ok && disk.snapshot.steps == r.snapshot.steps);
    tmp.getFile().replaceWithText ("not midi");
    CHECK (! casal::midiimport::importMidiFile (tmp.getFile(), base).ok);
}
