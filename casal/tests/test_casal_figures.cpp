#include "check.h"

#include "CasalStyles.h"

namespace
{
juce::String error;
std::optional<casal::StyleTable> parse (const juce::String& json, juce::String* why = nullptr)
{
    return casal::parseStyles (json, casal::factorySources(), why);
}
bool bad (const juce::String& json)
{
    error = {};
    return ! parse (json, &error).has_value() && error.isNotEmpty();
}
// The pattern of a factory style (its first variant): since C57 a figure is not a table of its own.
const casal::Figure& pattern (const casal::StyleTable& t, const char* id) { return t.items[(size_t) t.names.indexOf (id)].variants.front(); }
} // namespace

TEST (casal_styles_carry_their_patterns_and_the_factory_ones_parse)
{
    juce::String why;
    const auto t = parse (casal::blocks::withIds (casal::music::embeddedText ("styles"), casal::factoryMusic(), casal::factoryQualities(), why), &error);
    CHECK (why.isEmpty() && t.has_value() && error.isEmpty());
    if (! t)
        return;
    CHECK (t->size() >= 55);

    // Every factory pattern fits a Snapshot.
    for (const auto& style : t->items)
        for (const auto& v : style.variants)
        {
            casal::Snapshot s;
            applyFigure (s, v);
            CHECK (s.valid());
        }
    CHECK (casal::factoryStyles().size() == t->size());
}

TEST (casal_apply_figure_replaces_the_lanes_and_hides_the_rest)
{
    const auto parsed = parse (R"({"schema":1,"styles":[
        {"id":"octaves","lanes":{"gate":{"length":8,"steps":[1,1,1,1,1,1,1,1]},"pitchA":{"length":4,"steps":[0,0,0,0]},"octave":{"length":2,"steps":[2,3]}}},
        {"id":"skank","voice":"chord","lanes":{"gate":{"length":4,"steps":[0,1,0,1]},"length":{"length":1,"steps":[35]}}}
    ]})");
    CHECK (parsed.has_value());
    if (! parsed)
        return;

    auto s = casal::Pattern::defaultSnapshot();
    s.chordLength = 3;
    s.root = 5;
    s.locks[casal::Gate] = 0x5;

    applyFigure (s, pattern (*parsed, "octaves")); // sets gate, pitchA and octave
    CHECK (s.laneOn[casal::Octave] && s.length[casal::Octave] == 2 && s.steps[casal::Octave][1] == 3);
    CHECK (s.length[casal::Gate] == 8 && s.steps[casal::Gate][7] == 1);
    CHECK (! s.laneOn[casal::Velocity] && s.steps[casal::PitchB][3] == 0 && s.length[casal::PitchB] == 16); // the demo's B melody is gone

    applyFigure (s, pattern (*parsed, "skank")); // a second pattern leaves nothing of the first
    CHECK (! s.laneOn[casal::Octave] && s.steps[casal::Octave][1] == casal::laneNeutral (casal::Octave));
    CHECK (s.voiceMode == casal::VoiceChord && s.laneOn[casal::Length] && s.steps[casal::Length][0] == 35);

    CHECK (s.chordLength == 3 && s.root == 5 && s.locks[casal::Gate] == 0x5); // harmony, scale and locks untouched
    CHECK (s.valid());
}

TEST (casal_style_parser_rejects_bad_patterns)
{
    const juce::String ok = R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":4,"steps":[1,0,1,0]}}}]})";
    CHECK (parse (ok).has_value());
    CHECK (bad ("junk") && bad (R"({"schema":1,"styles":[]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"pitchA":{"length":4,"steps":[0]}}}]})") && error.contains ("gate"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":33,"steps":[1]}}}]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":2,"steps":[1,0,1]}}}]})"));  // longer than length
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":2,"steps":[2]}}}]})"));      // out of range
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":2,"steps":[1]},"length":{"length":2,"steps":[0]}}}]})")); // Length min 5
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":2,"steps":[1]},"banjo":{"length":2,"steps":[1]}}}]})") && error.contains ("banjo"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","voice":"choir","lanes":{"gate":{"length":2,"steps":[1]}}}]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":[]}]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":1,"steps":[1]}}},{"id":"a","lanes":{"gate":{"length":1,"steps":[1]}}}]})"));
}

TEST (casal_a_style_has_one_pattern_or_a_list_of_variants)
{
    const juce::String lane = R"({"gate":{"length":2,"steps":[1,1]}})";
    const auto several = parse (R"({"schema":1,"styles":[{"id":"a","variants":[{"name":"one","lanes":)" + lane + R"(},{"name":"two","voice":"chord","lanes":)" + lane + R"(}]}]})", &error);
    CHECK (several.has_value());
    if (several)
    {
        const auto& a = several->items[0];
        CHECK (a.numFigures() == 2 && a.variants[0].name == "one" && a.variants[1].name == "two" && a.variants[1].voice == casal::VoiceChord && a.variants[0].voice == -1);
    }
    // Both at once, neither, an empty list and a list over the cap are all errors; so are the old ids of a separate table of figures.
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","lanes":)" + lane + R"(,"variants":[{"lanes":)" + lane + R"(}]}]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a"}]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","variants":[]}]})"));
    juce::String many;
    for (int i = 0; i < casal::kMaxStyleFigures + 1; ++i)
        many += juce::String (i == 0 ? "" : ",") + R"({"lanes":)" + lane + "}";
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","variants":[)" + many + R"(]}]})"));
    CHECK (bad (R"({"schema":1,"styles":[{"id":"a","figures":["skank"]}]})") && error.contains ("figures"));
}

TEST (casal_style_parser_reads_step_weights_and_the_kind)
{
    const auto t = parse (R"({"schema":1,"styles":[{"id":"a","kind":"bass","lanes":{"gate":{"length":4,"steps":[1,1,1,1],"weights":[100,20,60]}}},
                                            {"id":"b","lanes":{"gate":{"length":2,"steps":[1,1]}}}]})", &error);
    CHECK (t.has_value());
    if (t)
    {
        const auto& a = t->items[0];
        const auto& f = a.variants[0];
        CHECK (a.kind == 2 && f.hasWeights && f.weights[0] == 100 && f.weights[1] == 20 && f.weights[2] == 60 && f.weights[3] == 0);
        CHECK (t->items[1].kind == -1 && ! t->items[1].variants[0].hasWeights);
    }
    const juce::String head = R"({"schema":1,"styles":[{"id":"a",)";
    CHECK (bad (head + R"("kind":"harp","lanes":{"gate":{"length":2,"steps":[1]}}}]})"));
    CHECK (bad (head + R"("lanes":{"gate":{"length":2,"steps":[1],"weights":[101]}}}]})"));
    CHECK (bad (head + R"("lanes":{"gate":{"length":2,"steps":[1],"weights":[1,2,3]}}}]})"));       // longer than length
    CHECK (bad (head + R"("lanes":{"gate":{"length":2,"steps":[1]},"pitchA":{"length":2,"steps":[0],"weights":[5]}}}]})")); // only the gate has weights
    for (const auto* kind : casal::kFigureKinds)
        CHECK (parse (head + "\"kind\":\"" + kind + R"(","lanes":{"gate":{"length":2,"steps":[1]}}}]})").has_value());
    for (const auto& style : casal::factoryStyles().items)
        CHECK (style.kind >= 0); // every factory style says what it plays
}

TEST (casal_play_as_is_the_voice_and_the_mode_of_pitch_a)
{
    // one choice instead of two settings; nothing new is saved, it is read back from the voice and Pitch A.
    casal::Pattern p;
    p.setPitchMode (casal::PitchB, casal::PitchChord);

    casal::setPlayAs (p, casal::PlayArpeggio);
    CHECK (p.getVoiceMode() == casal::VoiceMono && p.getPitchMode (casal::PitchA) == casal::PitchChord);
    CHECK (casal::playAsOf (p.getVoiceMode(), p.getPitchMode (casal::PitchA)) == casal::PlayArpeggio);

    casal::setPlayAs (p, casal::PlayNotes);
    CHECK (p.getVoiceMode() == casal::VoiceMono && p.getPitchMode (casal::PitchA) == casal::PitchScale);
    CHECK (casal::playAsOf (p.getVoiceMode(), p.getPitchMode (casal::PitchA)) == casal::PlayNotes);

    casal::setPlayAs (p, casal::PlayChords);
    CHECK (p.getVoiceMode() == casal::VoiceChord && p.getPitchMode (casal::PitchA) == casal::PitchScale); // Pitch A is left as it was
    CHECK (casal::playAsOf (p.getVoiceMode(), casal::PitchChord) == casal::PlayChords);                    // with the chord voice, Pitch A does not change the answer
    CHECK (p.getPitchMode (casal::PitchB) == casal::PitchChord);                                           // Pitch B is never touched
}
