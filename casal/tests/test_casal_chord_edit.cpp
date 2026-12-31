#include "check.h"

#include "CasalChordEdit.h"
#include "CasalLibrary.h"

using namespace casal;

namespace
{
Snapshot cMinor()
{
    auto s = Pattern::newSongSnapshot();
    s.root = 0;
    s.mode = 1;
    s.harmonize = Diatonic;
    s.chordLength = 4;
    const int degrees[] = { 0, 5, 1, 6 }; // Cm Ab D dim Bb
    for (int i = 0; i < 4; ++i)
    {
        s.chordDegree[(size_t) i] = (uint8_t) degrees[i];
        s.chordQuality[(size_t) i] = 0;
        s.chordSteps[(size_t) i] = (uint8_t) i;
    }
    return s;
}

std::string typesOf (const Snapshot& s, int cell)
{
    std::string out;
    for (const int value : chordedit::commonTypes (s, cell, factoryQualities()))
        out += (out.empty() ? "" : " ") + chordedit::shortName (factoryQualities().items[(size_t) (value - 1)]);
    return out;
}
} // namespace

TEST (casal_chord_edit_offers_the_types_of_the_family_of_the_chord)
{
    auto s = cMinor();
    CHECK (typesOf (s, 0) == "min m7 m9 madd9 sus4");
    CHECK (typesOf (s, 1) == "maj maj7 7 add9 sus4");
    CHECK (typesOf (s, 2) == "dim m7b5 dim7 min");
    CHECK (chordedit::commonTypes (s, 4, factoryQualities()).empty());

    // Its own type joins the row when it is another; the family stays the one of its degree when the type has no third.
    const auto own = [&] (const char* id) { s.chordQuality[0] = (uint8_t) (factoryQualities().indexOf (id) + 1); return typesOf (s, 0); };
    CHECK (own ("m7") == "min m7 m9 madd9 sus4");
    CHECK (own ("sus4") == "min m7 m9 madd9 sus4");
    CHECK (own ("m11") == "min m7 m9 madd9 sus4 m11");
    CHECK (own ("power") == "min m7 m9 madd9 sus4 power");
    CHECK (own ("maj") == "maj maj7 7 add9 sus4"); // Cm made C: the types of a major chord
}

TEST (casal_chord_edit_names_every_factory_type_its_own_way)
{
    const auto& table = factoryQualities();
    for (int i = 0; i < table.size; ++i)
        for (int j = i + 1; j < table.size; ++j)
            CHECK (chordedit::shortName (table.items[(size_t) i]) != chordedit::shortName (table.items[(size_t) j]));
    Quality brought;
    brought.id = "quartal";
    CHECK (chordedit::shortName (brought) == "quartal");
    brought.suffix = "q4";
    CHECK (chordedit::shortName (brought) == "q4");
}

TEST (casal_chord_edit_default_type_is_one_list_with_in_key_first)
{
    auto s = cMinor();
    s.shape = 7;
    CHECK (chordedit::defaultType (s) == 0);
    chordedit::setDefaultType (s, 3);
    CHECK (s.harmonize == FixedShape && s.shape == 2 && chordedit::defaultType (s) == 3);
    chordedit::setDefaultType (s, 0);
    CHECK (s.harmonize == Diatonic && s.shape == 2 && chordedit::defaultType (s) == 0); // In key writes nothing else

    const int size = factoryQualities().size;
    CHECK (chordedit::steppedDefaultType (0, size, 1) == 1 && chordedit::steppedDefaultType (0, size, -1) == size);
    CHECK (chordedit::steppedDefaultType (size, size, 1) == 0);
}

TEST (casal_chord_edit_rotates_type_and_length_with_the_chord)
{
    const auto start = cMinor();
    auto s = start;
    s.chordQuality[3] = 5;
    CHECK (chordedit::rotateChords (s, 1));
    CHECK (s.chordDegree[0] == 6 && s.chordQuality[0] == 5 && s.chordSteps[0] == 3);
    CHECK (s.chordDegree[1] == 0 && s.chordDegree[3] == 1 && s.chordLength == 4);
    CHECK (chordedit::rotateChords (s, -1));
    s.chordQuality[3] = 0;
    CHECK (s == start);
    s.chordLength = 1;
    CHECK (! chordedit::rotateChords (s, 1));
}
