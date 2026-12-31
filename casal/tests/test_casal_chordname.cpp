#include <set>
#include "check.h"

#include "CasalChordName.h"

namespace
{
const casal::QualityTable& table() { return casal::factoryQualities(); }
std::string name (std::initializer_list<int> notes)
{
    std::vector<int> v (notes);
    const auto found = casal::identifyChord (v.data(), (int) v.size(), table());
    return found ? casal::chordNameText (*found, table()) : std::string ("?");
}
} // namespace

TEST (casal_chord_names_triads_and_sevenths_in_any_octave_and_order)
{
    CHECK (name ({ 60, 64, 67 }) == "C");
    CHECK (name ({ 62, 65, 69 }) == "Dm");
    CHECK (name ({ 67, 71, 74, 77 }) == "G7");
    CHECK (name ({ 62, 65, 69, 72 }) == "Dm7");
    CHECK (name ({ 60, 64, 67, 71 }) == "Cmaj7");
    CHECK (name ({ 76, 60, 67, 72, 64 }) == "C");                 // octaves and repeats do not matter
    CHECK (name ({ 59, 62, 65 }) == "B\xC2\xB0" || name ({ 59, 62, 65 }).rfind ("B", 0) == 0); // a diminished triad on B
}

TEST (casal_chord_names_say_the_inversion_and_the_omitted_fifth)
{
    CHECK (name ({ 52, 60, 67 }) == "C/E");                          // the bass is the third
    CHECK (name ({ 52, 60, 67, 71 }) == "Cmaj7/E");                // Cmaj7 over its third
    CHECK (name ({ 53, 62, 69, 72 }) == "F6");                      // F A C D is F6 and Dm7/F: the bass as the root wins
    CHECK (name ({ 60, 64, 70 }) == "C7(no5)");                      // a dominant seventh with no fifth
    CHECK (name ({ 60, 63, 70 }) == "Cm7(no5)");
    CHECK (name ({ 60, 67 }) != "?");                               // a power chord is a chord
}

TEST (casal_chord_names_give_up_politely)
{
    CHECK (name ({ 60 }) == "?" && name ({ 60, 72 }) == "?");         // one pitch class is not a chord
    CHECK (name ({ 60, 61, 62, 63, 64, 65 }) == "?");                // a cluster nothing in the table names
    CHECK (! casal::identifyChord (nullptr, 0, table()).has_value());
}

TEST (casal_notes_are_spelled_by_the_key)
{
    CHECK (casal::prefersFlats (0, 1));        // C minor: Ab and Bb
    CHECK (casal::prefersFlats (5, 0));        // F major
    CHECK (casal::prefersFlats (3, 0));        // Eb major
    CHECK (! casal::prefersFlats (0, 0));      // C major: no accidentals, sharps by default
    CHECK (! casal::prefersFlats (9, 1));      // A minor
    CHECK (! casal::prefersFlats (2, 0));      // D major (F#, C#)
    CHECK (! casal::prefersFlats (6, 0));      // F# major stays sharp
    CHECK (std::string (casal::pitchClassName (8, true)) == "Ab" && std::string (casal::pitchClassName (8, false)) == "G#");
    CHECK (std::string (casal::tonicName (10)) == "Bb" && std::string (casal::tonicName (6)) == "F#");
    // The chord lane of C natural minor writes VI as Ab and VII as Bb.
    CHECK (casal::chordLabel (table(), casal::kBaseNote, 1, 5, 0, casal::Diatonic, 0, casal::prefersFlats (0, 1)).name == "Ab");
    CHECK (casal::chordLabel (table(), casal::kBaseNote, 1, 6, 0, casal::Diatonic, 0, casal::prefersFlats (0, 1)).name == "Bb");
    CHECK (casal::chordLabel (table(), casal::kBaseNote, 1, 5, 0, casal::Diatonic, 0).name == "G#");   // the default is unchanged
}

TEST (casal_scale_table_keeps_the_saved_indices_and_spells_the_added_scales)
{
    CHECK (std::string (casal::scaleDef (13).name) == "Chromatic"); // the plug-in state saves the index
    std::set<std::string> names;
    for (int m = 0; m < casal::kNumModes; ++m)
    {
        const auto& s = casal::scaleDef (m);
        names.insert (s.name);
        CHECK (s.size >= 5 && s.size <= 12 && s.semis[0] == 0 && s.semis[s.size - 1] < 12);
        for (int i = 1; i < s.size; ++i)
            CHECK (s.semis[i] > s.semis[i - 1]);
    }
    CHECK ((int) names.size() == casal::kNumModes);

    const auto mode = [] (const char* name)
    {
        for (int m = 0; m < casal::kNumModes; ++m)
            if (std::string (casal::scaleDef (m).name) == name)
                return m;
        return -1;
    };
    CHECK (casal::prefersFlats (0, mode ("Double harmonic major"))); // C Db E F G Ab B
    CHECK (casal::prefersFlats (2, mode ("Phrygian dominant")));     // D Eb F# G A Bb C
    CHECK (! casal::prefersFlats (4, mode ("Phrygian dominant")));   // E F G# A B C D
    CHECK (casal::prefersFlats (0, mode ("Harmonic major")));        // Ab
    CHECK (! casal::prefersFlats (9, mode ("Harmonic major")));      // C#, G#
}

TEST (casal_chord_numerals_count_from_the_major_scale_in_every_scale)
{
    const auto mode = [] (const char* scale)
    {
        for (int m = 0; m < casal::kNumModes; ++m)
            if (std::string (casal::scaleDef (m).name) == scale)
                return m;
        return -1;
    };
    const auto numerals = [&] (const char* scale)
    {
        std::string out;
        for (int d = 0; d < casal::scaleDef (mode (scale)).size; ++d)
            out += (d > 0 ? " " : "") + casal::chordLabel (table(), 0, mode (scale), d, table().indexOf ("maj") + 1, casal::Diatonic, 0).roman;
        return out;
    };
    CHECK (numerals ("Major") == "I II III IV V VI VII");
    CHECK (numerals ("Natural minor") == "I II bIII IV V bVI bVII");
    CHECK (numerals ("Harmonic minor") == "I II bIII IV V bVI VII");
    CHECK (numerals ("Dorian") == "I II bIII IV V VI bVII");
    CHECK (numerals ("Phrygian") == "I bII bIII IV V bVI bVII");
    CHECK (numerals ("Lydian") == "I II III #IV V VI VII");
    CHECK (numerals ("Mixolydian") == "I II III IV V VI bVII");
    CHECK (numerals ("Minor pentatonic") == "I bIII IV V bVII");
    // As they are in the key, with the minor ones in lower case.
    const auto own = [&] (int d) { return casal::chordLabel (table(), 0, mode ("Natural minor"), d, 0, casal::Diatonic, 0).roman; };
    CHECK (own (0) == "i" && own (1) == "ii\xC2\xB0" && own (2) == "bIII" && own (3) == "iv" && own (4) == "v" && own (5) == "bVI" && own (6) == "bVII");
}

TEST (casal_spelling_writes_eb_minor_with_its_flats_and_keeps_g_sharp_minor)
{
    CHECK (std::string (casal::tonicName (3, 1)) == "Eb" && std::string (casal::tonicName (8, 1)) == "G#");
    for (const int m : { 1, 2, 3, 4, 10, 11 })                          // the minor scales, the pentatonic and the blues
        CHECK (std::string (casal::tonicName (3, m)) == "Eb");
    CHECK (std::string (casal::tonicName (3, 5)) == "D#" && std::string (casal::tonicName (3, 8)) == "D#"); // Phrygian and Locrian: a signature of sharps
    const auto chord = [] (int root, int mode, int degree) { return casal::chordLabel (table(), root, mode, degree, 0, casal::Diatonic, 0, casal::prefersFlats (root, mode)).name; };
    CHECK (chord (3, 1, 0) == "Ebm" && chord (3, 1, 2) == "Gb" && chord (3, 1, 6) == "Db");
    CHECK (chord (10, 1, 5) == "Gb" && chord (1, 0, 3) == "Gb");        // Bb minor and Db major have Gb, not F#
    CHECK (chord (6, 0, 0) == "F#" && chord (8, 1, 0) == "G#m");
    CHECK (casal::chordLabel (table(), 0, 1, casal::chromaticDegree (6), 0, casal::Diatonic, 0, true).name.rfind ("F#", 0) == 0); // #IV in C minor
}
