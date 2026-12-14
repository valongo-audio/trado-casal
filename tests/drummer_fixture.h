#pragma once

// Shared helper of the Drummer tests: the factory styles (parsed once).

#include "Drummer.h"
#include "DrummerState.h"
#include "Library.h"
#include "StyleParse.h"
#include "StyleValidate.h"

#include <map>
#include <string>

namespace trado::drummer::fixture
{
using namespace trado::style;

/** The embedded factory style with this id, parsed and validated once (an empty Style if it is missing or invalid). */
inline const Style& factory (const std::string& id)
{
    static std::map<std::string, Style> cache;

    if (auto it = cache.find (id); it != cache.end())
        return it->second;

    Style found;

    for (const auto& s : embeddedFactory())
    {
        auto r = parseAndValidate (s.text);

        if (r.parsed && r.report.numErrors() == 0 && r.style.id == id)
            found = r.style;
    }

    return cache.emplace (id, found).first->second;
}

/** The song's own copy of every factory style a recipe of `d` names, as choosing it in the plugin makes: a project whose recipes name styles the
    song does not carry cannot be read. */
inline void own (DrummerState& d)
{
    for (const auto& r : d.recipes)
    {
        if (! r.hasStyle())
            continue;

        bool have = false;

        for (const auto& text : d.songStyles)
            have = have || parseStyle (text).style.id == r.style;

        if (have)
            continue;

        // A factory style, or for an id the factory does not have a minimal valid style of that id.
        auto text = factoryStyleText (r.style);

        if (text.empty())
            text = R"({ "schema": 1, "type": "style", "id": ")" + r.style + R"(", "name": "T", "anchor": [ { "id": "a", "x": [0, 1], "pattern": { "kick": "|X--- ---- X--- ----|", "snare": "|---- X--- ---- X---|" } } ] })";

        {
            d.songStyles.push_back (text);
            d.keptStyles.push_back (r.style); // what a song file brings is kept, so it is what a round trip gives back
        }
    }
}

/** A style with an id and nothing else. */
inline Style emptyStyle (const char* id = "test")
{
    Style s;
    s.schema = kSchema;
    s.type = "style";
    s.id = id;
    s.name = id;
    return s;
}
} // namespace trado::drummer::fixture
