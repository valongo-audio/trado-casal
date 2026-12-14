#include "check.h"

#include "CasalMusicData.h"

namespace
{
juce::String embedded (const char* table) { return casal::music::embeddedText (table); }
juce::String error;
} // namespace

TEST (casal_voicings_strums_and_passing_factory_tables_parse)
{
    const auto v = casal::parseVoicings (embedded ("voicings"), &error);
    CHECK (v.has_value() && error.isEmpty());
    const auto s = casal::parseStrums (embedded ("strums"), &error);
    CHECK (s.has_value() && error.isEmpty());
    const auto p = casal::parsePassing (embedded ("passing"), casal::factoryQualities(), &error);
    CHECK (p.has_value() && error.isEmpty());
    if (! v || ! s || ! p)
        return;

    // Voicings: drop 2 of a four-note chord = [-2, 0, 1, 3] (the second note from the top an octave down).
    const int drop2 = v->voicings.indexOf ("drop2"), closed = v->voicings.indexOf ("closed");
    CHECK (drop2 >= 0 && closed >= 0 && v->voicings.size >= 8);
    CHECK (v->voicingShapes.count[(size_t) drop2] == 4 && v->voicingShapes.index[(size_t) drop2][0] == -2 && v->voicingShapes.index[(size_t) drop2][3] == 3);
    CHECK (v->voicingShapes.count[(size_t) closed] == 4 && v->voicingShapes.index[(size_t) closed][2] == 2);

    // Strums: down order and growing delays; the alternate and random orders exist.
    const int slow = s->strums.indexOf ("slow-down");
    CHECK (slow >= 0 && s->strumShapes.order[(size_t) slow] == casal::StrumDown && s->strumShapes.offsetMs[(size_t) slow][1] == 30);
    CHECK (s->strumShapes.order[(size_t) s->strums.indexOf ("alternate")] == casal::StrumAlternate);
    CHECK (s->strumShapes.order[(size_t) s->strums.indexOf ("human")] == casal::StrumRandom);
    for (int i = 0; i < s->strums.size; ++i) // nothing exceeds the longest delay the engine looks back for
        for (int n = 0; n < casal::kMaxVoices; ++n)
            CHECK (s->strumShapes.offsetMs[(size_t) i][(size_t) n] <= casal::kMaxStrumMs);

    // Passing chords: secondary dominant = +7 semitones, quality "7"; chromatic ones keep the target's quality.
    const int sec = p->passing.indexOf ("secondary-dominant"), chroma = p->passing.indexOf ("chromatic-above"), dia = p->passing.indexOf ("diatonic-below");
    CHECK (sec >= 0 && chroma >= 0 && dia >= 0);
    CHECK (p->passingShapes.mode[(size_t) sec] == casal::PassSemitones && p->passingShapes.amount[(size_t) sec] == 7);
    CHECK (p->passingShapes.quality[(size_t) sec] == 1 + casal::factoryQualities().indexOf ("7"));
    CHECK (p->passingShapes.quality[(size_t) chroma] == -1 && p->passingShapes.quality[(size_t) dia] == 0);
    CHECK (p->passingShapes.mode[(size_t) dia] == casal::PassDegrees && p->passingShapes.amount[(size_t) dia] == -1);

    // The merged numbers the audio thread reads.
    const auto& sh = casal::factoryShapes();
    CHECK (sh.size >= 22 && sh.voicings.size == v->voicings.size && sh.strums.size == s->strums.size && sh.passing.size == p->passing.size);
}

TEST (casal_voicing_parser_rejects_bad_tables)
{
    using casal::parseVoicings;
    const auto bad = [&] (const juce::String& json) { error = {}; return ! parseVoicings (json, &error).has_value() && error.isNotEmpty(); };
    CHECK (parseVoicings (R"({"schema":1,"voicings":[{"id":"a","indices":[0,1,2]}]})").has_value());
    CHECK (bad ("junk") && bad (R"({"schema":2,"voicings":[{"id":"a","indices":[0]}]})") && bad (R"([])"));
    CHECK (bad (R"({"schema":1,"voicings":[]})"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"","indices":[0]}]})"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[0]},{"id":"a","indices":[1]}]})") && error.contains ("repeated"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[]}]})"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[0,1,2,3,4,5,6,7,8]}]})"));  // nine notes
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[0,0]}]})") && error.contains ("repeat"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[25]}]})"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[-13]}]})"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":[0.5]}]})"));
    CHECK (bad (R"({"schema":1,"voicings":[{"id":"a","indices":"0,1"}]})"));
}

TEST (casal_strum_parser_rejects_bad_tables)
{
    using casal::parseStrums;
    const auto bad = [&] (const juce::String& json) { error = {}; return ! parseStrums (json, &error).has_value() && error.isNotEmpty(); };
    CHECK (parseStrums (R"({"schema":1,"strums":[{"id":"a","order":"up","offsetsMs":[0,10],"velocity":[]}]})").has_value());
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"sideways","offsetsMs":[0],"velocity":[]}]})") && error.contains ("order"));
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"up","offsetsMs":[251],"velocity":[]}]})"));
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"up","offsetsMs":[-1],"velocity":[]}]})"));
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"up","offsetsMs":[0],"velocity":[65]}]})"));
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"up","offsetsMs":[0,1,2,3,4,5,6,7,8],"velocity":[]}]})"));
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"up","velocity":[]}]})")); // offsets are required
    CHECK (bad (R"({"schema":1,"strums":[{"id":"a","order":"up","offsetsMs":[0]},{"id":"a","order":"up","offsetsMs":[0],"velocity":[]}]})"));
}

TEST (casal_passing_parser_rejects_bad_tables)
{
    using casal::parsePassing;
    const auto& q = casal::factoryQualities();
    const auto bad = [&] (const juce::String& json) { error = {}; return ! parsePassing (json, q, &error).has_value() && error.isNotEmpty(); };
    CHECK (parsePassing (R"({"schema":1,"passing":[{"id":"a","steps":2,"degrees":-1}]})", q).has_value()); // defaults: auto, 100 %
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a","steps":0,"degrees":-1}]})"));
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a","steps":9,"degrees":-1}]})"));
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a","chance":0,"degrees":-1}]})"));
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a"}]})") && error.contains ("exactly one"));
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a","degrees":1,"semitones":1}]})") && error.contains ("exactly one"));
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a","degrees":13}]})"));
    CHECK (bad (R"({"schema":1,"passing":[{"id":"a","semitones":1,"quality":"nope"}]})") && error.contains ("nope"));
}
