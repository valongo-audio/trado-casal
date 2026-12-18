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

    // Every cell is inside the lane's ranges, so a progression always fits a Snapshot.
    for (int i = 0; i < t->size(); ++i)
    {
        const auto& p = t->items[(size_t) i];
        CHECK (p.length >= 1 && p.length <= casal::kMaxChords && p.stepsPerChord >= 1 && p.stepsPerChord <= casal::kMaxStepsPerChord);
        CHECK (! p.tags.empty());
        for (int c = 0; c < p.length; ++c)
            CHECK (p.degree[(size_t) c] <= casal::kMaxChordDegree && p.quality[(size_t) c] <= casal::factoryQualities().size && p.steps[(size_t) c] <= casal::kMaxStepsPerChord);
    }
    CHECK (casal::factoryProgressions().size() == t->size());

    // Dominant seventh on tonic fits Mixolydian (mode 7) but not Major (mode 0).
    const auto dominant = casal::parseProgressions (R"({"schema":1,"progressions":[{"id":"d","chords":[{"degree":0,"quality":"7"}]}]})", casal::factoryQualities());
    CHECK (dominant && casal::progressionFitsKey (dominant->items[0], casal::factoryQualities(), 7) && ! casal::progressionFitsKey (dominant->items[0], casal::factoryQualities(), 0));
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
