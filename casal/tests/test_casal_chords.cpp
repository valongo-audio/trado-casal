#include "check.h"

#include "CasalMusicData.h"

TEST (casal_chords_embedded_table_parses_and_has_the_basics)
{
    juce::String error;
    const auto t = casal::parseQualities (casal::music::embeddedText ("qualities"), &error);
    CHECK (t.has_value());
    if (! t)
        return;
    const int maj = t->indexOf ("maj"), min = t->indexOf ("min"), m7 = t->indexOf ("m7");
    CHECK (maj >= 0 && min >= 0 && m7 >= 0);
    CHECK (t->items[(size_t) maj].count == 3 && t->items[(size_t) maj].intervals[1] == 4);
    CHECK (t->items[(size_t) m7].count == 4 && t->items[(size_t) m7].intervals[3] == 10);
    CHECK (t->indexOf ("nope") == -1);
}

TEST (casal_chords_parser_rejects_bad_tables)
{
    using casal::parseQualities;
    const juce::String ok = R"({"schema":1,"qualities":[{"id":"a","intervals":[0,4,7]}]})";
    CHECK (parseQualities (ok).has_value());
    CHECK (! parseQualities ("junk").has_value());
    CHECK (! parseQualities (R"({"schema":2,"qualities":[{"id":"a","intervals":[0,4,7]}]})").has_value());
    CHECK (! parseQualities (R"({"schema":1,"qualities":[]})").has_value());
    CHECK (! parseQualities (R"({"schema":1,"qualities":[{"id":"a","intervals":[0,4,7]},{"id":"a","intervals":[0,3,7]}]})").has_value()); // repeated id
    CHECK (! parseQualities (R"({"schema":1,"qualities":[{"id":"a","intervals":[0]}]})").has_value());        // one note
    CHECK (! parseQualities (R"({"schema":1,"qualities":[{"id":"a","intervals":[1,4,7]}]})").has_value());    // does not start at 0
    CHECK (! parseQualities (R"({"schema":1,"qualities":[{"id":"a","intervals":[0,7,4]}]})").has_value());    // not ascending
    CHECK (! parseQualities (R"({"schema":1,"qualities":[{"id":"a","intervals":[0,4.5,7]}]})").has_value()); // not an integer
}

TEST (casal_chord_labels_name_the_chord_as_played)
{
    const auto& t = casal::factoryQualities();
    const auto label = [&] (int degree, int quality, int harmonize = casal::Diatonic, int shape = 0)
    {
        return casal::chordLabel (t, 0, 0, degree, quality, harmonize, shape); // C major
    };
    CHECK (label (0, 0).roman == "I" && label (0, 0).name == "C");
    CHECK (label (1, 0).roman == "ii" && label (1, 0).name == "Dm");
    CHECK (label (6, 0).roman == "vii\xC2\xB0" && label (6, 0).name == "B\xC2\xB0");
    CHECK (label (4, 1 + t.indexOf ("7")).roman == "V7" && label (4, 1 + t.indexOf ("7")).name == "G7");
    CHECK (label (5, 1 + t.indexOf ("m7")).name == "Am7");
    CHECK (label (3, 1 + t.indexOf ("maj7")).name == "Fmaj7");
    // Fixed shape: Auto cells take the pattern's shape (minor) in parallel.
    CHECK (label (4, 0, casal::FixedShape, t.indexOf ("min")).name == "Gm");
}
