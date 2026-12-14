#pragma once

// Importing what a chat returns (C27, as Trado's importSong, E34.7): the text of a reply, not a clean file. A model wraps the JSON in a
// sentence or a ```json block, writes typographic quotes or leaves a trailing comma. The finding and repairing is common/ChatJson.h; this
// reads each object as a song (readSongFile: tracks, parts and its `data`). Errors reject everything and say why. Message thread only.
#include "CasalSong.h"

#include "ChatJson.h"

namespace casal
{
// The first object of `text` that reads as a song: as it came, then repaired (so a name with a typographic quote survives). If none does,
// the reason of the first one that says it is a casal-song, or else of the first object, or that there is none.
inline std::optional<LoadedSong> importSong (const juce::String& text, juce::String* error = nullptr)
{
    const auto candidates = chatjson::jsonCandidates (text.toStdString());
    const auto fail = [&] (const juce::String& why) -> std::optional<LoadedSong> { if (error != nullptr) *error = why; return std::nullopt; };
    if (candidates.empty())
        return fail ("There is no JSON object in the text (was the whole reply copied?)");

    juce::String ofPreset, ofFirst;
    for (const bool repaired : { false, true })
        for (const auto& object : candidates)
        {
            const auto json = juce::String::fromUTF8 ((repaired ? chatjson::normalised (object) : object).c_str());
            juce::String why;
            if (auto loaded = readSongFile (json, &why))
                return loaded;

            const auto parsed = juce::JSON::parse (json);
            if (preset::isJsonObject (parsed) && parsed["format"].toString() == kPresetFormat)
            {
                if (ofPreset.isEmpty())
                    ofPreset = why;
            }
            else if (ofFirst.isEmpty() && ! repaired && &object == &candidates.front())
                ofFirst = why;
        }
    return fail (ofPreset.isNotEmpty() ? ofPreset : ofFirst);
}
} // namespace casal
