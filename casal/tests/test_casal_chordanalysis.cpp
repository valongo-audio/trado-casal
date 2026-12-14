#include "check.h"

#include "CasalChordAnalysis.h"

namespace
{
const casal::QualityTable& table() { return casal::factoryQualities(); }

// A MIDI file with chords of one bar each (4/4, 480 ticks to the quarter), as lists of notes.
juce::MidiFile fileOf (const std::vector<std::vector<int>>& bars)
{
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    double at = 0.0;
    for (const auto& chord : bars)
    {
        for (int n : chord)
        {
            track.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 90), at);
            track.addEvent (juce::MidiMessage::noteOff (1, n), at + 1900.0);
        }
        at += 1920.0;
    }
    track.updateMatchedPairs();
    juce::MidiFile f;
    f.setTicksPerQuarterNote (480);
    f.addTrack (track);
    return f;
}
} // namespace

TEST (casal_a_midi_file_gives_its_key_and_its_chord_lane)
{
    // C, Am, F, G7 in C major: one bar each.
    const auto file = fileOf ({ { 48, 60, 64, 67 }, { 45, 57, 60, 64 }, { 41, 53, 57, 60 }, { 43, 55, 59, 62, 65 } });
    const auto guess = casal::analysis::detectProgression (file, table(), 8);
    CHECK (guess.has_value());
    if (! guess)
        return;
    CHECK (guess->root == 0 && guess->mode == 0);
    CHECK (guess->chords.size() == 4 && guess->dropped == 0);
    if (guess->chords.size() == 4)
    {
        CHECK (guess->chords[0].chord.degree == 0 && guess->chords[0].chord.quality == 0 && guess->chords[0].name == "C");
        CHECK (guess->chords[1].chord.degree == 5 && guess->chords[1].name == "Am");
        CHECK (guess->chords[2].chord.degree == 3 && guess->chords[2].name == "F");
        CHECK (guess->chords[3].chord.degree == 4 && guess->chords[3].chord.quality == 1 + table().indexOf ("7") && guess->chords[3].name == "G7");
        CHECK (guess->chords[0].steps == 16);  // two half bars of 8 steps, merged
    }
}

TEST (casal_the_key_of_a_minor_progression_is_found_and_foreign_chords_are_dropped)
{
    // Am, F, C, G in A minor (the same chords as C major: A minor is the one the first chord and the tonic choose).
    const auto minor = casal::analysis::detectProgression (fileOf ({ { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } }), table(), 8);
    CHECK (minor.has_value() && minor->root == 9 && minor->mode == 1);
    if (minor)
        CHECK (! minor->alsoFits.empty()); // C major holds the same chords: it is offered as another reading

    // A chord with a root outside the key (an F# in C major) is dropped and the chord before it goes on over it.
    const auto dropped = casal::analysis::detectProgression (fileOf ({ { 48, 52, 55 }, { 48, 52, 55 }, { 54, 58, 61 }, { 55, 59, 62 } }), table(), 8);
    CHECK (dropped.has_value() && dropped->dropped >= 1 && dropped->root == 0);

    CHECK (! casal::analysis::detectProgression (juce::MidiFile(), table(), 8).has_value());
}

TEST (casal_substitutions_offer_function_seventh_tritone_and_the_dominant_of_the_next_chord)
{
    auto s = casal::Pattern::emptySnapshot();
    s.root = 0;
    s.mode = 0;                 // C major
    s.chordLength = 4;
    const int degrees[4] = { 0, 5, 3, 4 };                          // C Am F G
    for (int i = 0; i < 4; ++i)
        s.chordDegree[(size_t) i] = (uint8_t) degrees[i];
    s.chordQuality[3] = (uint8_t) (1 + table().indexOf ("7"));       // G7

    const auto has = [] (const std::vector<casal::analysis::Substitution>& v, const std::string& text)
    {
        for (const auto& x : v)
            if (x.label.find (text) != std::string::npos)
                return true;
        return false;
    };
    const auto c = casal::analysis::substitutions (s, 0, table());
    CHECK (has (c, "Same function: Em") && has (c, "Same function: Am") && has (c, "Seventh: Cmaj7"));
    CHECK (has (c, "Dominant of the next chord: E7"));              // the next chord is Am: its dominant is E7

    const auto g7 = casal::analysis::substitutions (s, 3, table());
    CHECK (has (g7, "Tritone substitution (subV7): Db7")); // Db7 is now offered via modal interchange / chromatic root
    CHECK (has (g7, "Same function")); // B (vii) has the dominant function

    CHECK (casal::analysis::substitutions (s, 9, table()).empty());
}
