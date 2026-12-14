#include "check.h"

#include "CasalStyles.h"
#include <set>

namespace
{
juce::String error;
const casal::StyleSources sources { casal::factoryProgressions(), casal::factoryMusic() };
bool bad (const juce::String& json)
{
    error = {};
    return ! casal::parseStyles (json, sources, &error).has_value() && error.isNotEmpty();
}
const juce::String head = R"({"schema":1,"styles":[{"id":"a",)";
} // namespace

TEST (casal_styles_factory_table_parses_and_resolves_every_id)
{
    // The data files write each voicing, strum and passing chord inside the style: the library turns each into the id of the factory entry that says the same.
    juce::String why;
    const auto withIds = casal::blocks::withIds (casal::music::embeddedText ("styles"), sources.music, casal::factoryQualities(), why);
    CHECK (why.isEmpty() && withIds.isNotEmpty());
    const auto t = casal::parseStyles (withIds, sources, &error);
    CHECK (t.has_value() && error.isEmpty());
    if (! t)
        return;
    CHECK (t->size() >= 6);

    const auto& trance = t->items[(size_t) t->names.indexOf ("epic-trance")];
    CHECK (trance.rate == casal::Rate16 && trance.numFigures() == 4);
    CHECK (trance.passing == sources.music.passing.indexOf ("dominant-pickup") && trance.passingFrom == 60);
    CHECK (trance.variants[3].length[casal::Gate] == 7 && trance.variants[3].length[casal::PitchA] == 8); // seven against eight, written inside the style

    const auto& dub = t->items[(size_t) t->names.indexOf ("dub-chords")];
    CHECK (dub.voicing == sources.music.voicings.indexOf ("drop2") && dub.strum == sources.music.strums.indexOf ("slow-down") && dub.voiceLeading == 1);

    CHECK (casal::factoryStyles().size() == t->size());
}

TEST (casal_style_parser_rejects_bad_tables)
{
    const juce::String fig = R"("lanes":{"gate":{"length":2,"steps":[1,0]}})";
    CHECK (casal::parseStyles (head + fig + "}]}", sources).has_value());
    CHECK (bad ("junk") && bad (R"({"schema":1,"styles":[]})"));
    CHECK (bad (head + R"("variants":[{"lanes":{"gate":{"length":2,"steps":[1]},"pitchA":{"length":2,"steps":[99]}}}]}]})"));
    CHECK (bad (head + R"("variants":[]}]})"));
    // The old forms are rejected: progressions and a scale in the style, and the ids of the table of figures that no longer exists.
    CHECK (bad (head + R"("figures":["arp-up"]}]})") && error.contains ("figures"));
    CHECK (bad (head + R"("progressions":["pop"],)" + fig + "}]}") && error.contains ("progressions"));
    CHECK (bad (head + fig + R"(,"scale":"Dorian"}]})") && error.contains ("scale"));
    CHECK (bad (head + fig + R"(,"voicing":"nope"}]})") && error.contains ("voicing"));
    CHECK (bad (head + fig + R"(,"rate":"1/3"}]})"));
    CHECK (bad (head + fig + R"(,"passingFrom":101}]})") && bad (head + fig + R"(,"probB":[50,10]}]})"));
}

TEST (casal_styles_say_their_energy_and_description_and_the_factory_ones_all_do)
{
    // `energy` (1-5) and `description` (up to 300 characters) are what the style browser shows.
    const juce::String head2 = R"({"schema":1,"styles":[{"id":"a","lanes":{"gate":{"length":2,"steps":[1,0]}},)";
    const auto ok = casal::parseStyles (head2 + R"("energy":4,"description":"Hello"}]})", sources, &error);
    CHECK (ok.has_value() && ok->items[0].energy == 4 && ok->items[0].description == "Hello");
    CHECK (bad (head2 + R"("energy":0}]})") && bad (head2 + R"("energy":6}]})") && bad (head2 + R"("energy":"high"}]})"));
    CHECK (bad (head2 + R"("description":42}]})"));
    CHECK (bad (head2 + "\"description\":\"" + juce::String::repeatedString ("x", 301) + "\"}]}"));

    // The factory styles are a catalogue: each has an energy, a description, a role, and a genre (the folder).
    const auto& t = casal::factoryStyles();
    CHECK (t.size() >= 55);
    std::set<std::string> genres;
    for (int i = 0; i < t.size(); ++i)
    {
        const auto& s = t.items[(size_t) i];
        CHECK (s.energy >= 1 && s.energy <= 5 && ! s.description.empty() && s.kind >= 0 && ! s.variants.empty());
        genres.insert (t.names.category[(size_t) i]);
    }
    CHECK (genres.size() >= 12);
}
