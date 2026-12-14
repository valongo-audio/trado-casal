#include "check.h"

#include "CasalProgressions.h"

namespace
{
juce::String error;
bool bad (const juce::String& json)
{
    error = {};
    return ! casal::parseProgressions (json, casal::factoryQualities(), &error).has_value() && error.isNotEmpty();
}
} // namespace

TEST (casal_progressions_factory_table_parses)
{
    const auto t = casal::parseProgressions (casal::music::embeddedText ("progressions"), casal::factoryQualities(), &error);
    CHECK (t.has_value() && error.isEmpty());
    if (! t)
        return;
    CHECK (t->size() >= 10);

    // Pop: I V vi IV, all Auto, one chord per 16-step bar.
    const auto& pop = t->items[(size_t) t->names.indexOf ("pop")];
    CHECK (pop.length == 4 && pop.stepsPerChord == 16 && pop.scale == 0);
    CHECK (pop.degree[0] == 0 && pop.degree[1] == 4 && pop.degree[2] == 5 && pop.degree[3] == 3 && pop.quality[1] == 0);

    // Andalusian: the V is forced major in a minor scale (the one non-diatonic chord).
    const auto& andalusian = t->items[(size_t) t->names.indexOf ("andalusian")];
    CHECK (andalusian.degree[3] == 4 && andalusian.quality[3] == 1 + casal::factoryQualities().indexOf ("maj"));
    CHECK (andalusian.scale == 1);

    // Twelve-bar blues: 12 dominant sevenths.
    const auto& blues = t->items[(size_t) t->names.indexOf ("blues12")];
    CHECK (blues.length == 12 && blues.quality[0] == 1 + casal::factoryQualities().indexOf ("7") && blues.degree[8] == 4);

    // Every cell is inside the lane's ranges, so a progression always fits a Snapshot.
    for (int i = 0; i < t->size(); ++i)
    {
        const auto& p = t->items[(size_t) i];
        CHECK (p.length >= 1 && p.length <= casal::kMaxChords && p.stepsPerChord >= 1 && p.stepsPerChord <= casal::kMaxStepsPerChord);
        for (int c = 0; c < p.length; ++c)
            CHECK (p.degree[(size_t) c] <= casal::kMaxChordDegree && p.quality[(size_t) c] <= casal::factoryQualities().size);
    }
    CHECK (casal::factoryProgressions().size() == t->size());
}

TEST (casal_progression_parser_rejects_bad_tables)
{
    CHECK (casal::parseProgressions (R"({"schema":1,"progressions":[{"id":"a","chords":[{"degree":0}]}]})", casal::factoryQualities()).has_value());
    CHECK (bad ("junk") && bad (R"({"schema":2,"progressions":[]})") && bad (R"({"schema":1,"progressions":[]})"));
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"","chords":[{"degree":0}]}]})"));
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","chords":[{"degree":0}]},{"id":"a","chords":[{"degree":0}]}]})") && error.contains ("repeated"));
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","chords":[]}]})"));
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","chords":[{"degree":12}]}]})"));          // degree out of range
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","chords":[{"degree":1.5}]}]})"));         // not whole
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","chords":[{"degree":0,"quality":"nope"}]}]})") && error.contains ("nope"));
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","stepsPerChord":0,"chords":[{"degree":0}]}]})"));
    CHECK (bad (R"({"schema":1,"progressions":[{"id":"a","scale":"Klingon","chords":[{"degree":0}]}]})"));
    juce::String tooMany = R"({"schema":1,"progressions":[{"id":"a","chords":[)";
    for (int i = 0; i < casal::kMaxChords + 1; ++i)
        tooMany += juce::String (i ? "," : "") + R"({"degree":0})";
    CHECK (bad (tooMany + "]}]}"));
}
