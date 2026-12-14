#pragma once

// Importing what a chat returns: the text of a reply, not a clean file. A model wraps the JSON in a sentence, in a ```json block,
// writes typographic quotes or leaves a trailing comma. extractJson finds the object, normalised repairs those slips, importSong reads and
// validates the result as any song. No JUCE in the text handling; importSong uses SongFileParse. Message thread only.

#include "ChatJson.h"
#include "SongFileParse.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace trado::songfile
{

using chatjson::jsonCandidates;
using chatjson::extractJson;
using chatjson::normalised;

/** Reads the song in a chat reply (or a file with prose around it) and validates it. `text` may be the bare JSON. Tries the
    object as it came, then repaired. `parsed` is false when no object could be read at all (the report says why). */
inline ParseResult importSong (const std::string& text)
{
    const auto candidates = jsonCandidates (text);

    if (candidates.empty())
    {
        ParseResult none;
        none.report.error (style::Code::badJson, "", "no JSON object found in text (was the whole reply copied?)");
        return none;
    }

    // The first object that reads as JSON: braces in the prose before it, or a block that is not the song, are skipped. If none reads as it came,
    // the same again repaired; if still none, the first one's report says what is wrong.
    ParseResult first;

    for (const auto& pass : { false, true })
        for (const auto& object : candidates)
        {
            auto result = parseAndValidate (pass ? normalised (object) : object);

            if (result.parsed)
                return result;

            if (! pass && &object == &candidates.front())
                first = std::move (result);
        }

    return first;
}

} // namespace trado::songfile
