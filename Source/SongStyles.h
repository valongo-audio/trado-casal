#pragma once

// Choosing a style copies it into the song (E39, D119.1-2, docs/PLAN-SONG-PORTABLE.md §2 bis): the song carries every style a recipe uses, so it needs no
// catalogue. `DrummerState::songStyles` holds them as compact JSON; a recipe names one by the id it has THERE. Copying a style whose id the song already has:
// with the same content the copy that is there is reused; with other content the new copy goes in under a free suffixed id (`rock-2`) and every other part
// keeps the one it had. The table only grows during a session (undo, the live preview of the style window and Cancel do not remove copies); a saved song
// carries the styles it came with and the ones some part uses (SongLibrary.cpp). Needs JUCE (JSON). Message thread only.

#include "DrummerState.h"
#include "Library.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <string>

namespace trado::songstyles
{

/** The id of a style text (compact or not), empty if it has none. */
inline std::string idOf (const std::string& text)
{
    juce::var parsed;

    if (juce::JSON::parse (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())), parsed).failed())
        return {};

    return parsed.getProperty ("id", {}).toString().toStdString();
}

/** `text` with another id (compact JSON), or `text` unchanged if it cannot be read. */
inline std::string withId (const std::string& text, const std::string& id)
{
    juce::var parsed;

    if (juce::JSON::parse (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())), parsed).failed() || parsed.getDynamicObject() == nullptr)
        return text;

    parsed.getDynamicObject()->setProperty ("id", juce::String::fromUTF8 (id.c_str()));
    return juce::JSON::toString (parsed, true).toStdString();
}

/** The text in the song's table with this id, or nullptr. */
inline const std::string* find (const drummer::DrummerState& state, const std::string& id)
{
    for (const auto& text : state.songStyles)
        if (idOf (text) == id)
            return &text;

    return nullptr;
}

/** Copies the style with text `text` (any JSON form) and id `id` into the song and returns the id the song knows it by: `id` when the song has no style
    with that id or has this very one, else a suffixed one. */
inline std::string adopt (drummer::DrummerState& state, const std::string& id, const std::string& text)
{
    const auto compact = style::compactStyleText (text);

    if (const auto* have = find (state, id); have != nullptr)
    {
        if (style::compactStyleText (*have) == compact)
            return id;
    }
    else
    {
        state.songStyles.push_back (compact);
        return id;
    }

    for (int n = 2; n < 1000; ++n)
    {
        const auto candidate = id + "-" + std::to_string (n);

        if (const auto* have = find (state, candidate); have == nullptr)
        {
            state.songStyles.push_back (withId (compact, candidate));
            return candidate;
        }
        else if (style::compactStyleText (*have) == style::compactStyleText (withId (compact, candidate)))
        {
            return candidate;
        }
    }

    return id; // 1000 versions of one style: nothing sensible left to do
}

/** Copies a library entry (factory, the user's or the song's own) into the song and returns its id there. A song's own entry is already in. */
inline std::string adopt (drummer::DrummerState& state, const style::LibraryEntry& entry)
{
    if (entry.fromSong && find (state, entry.style.id) != nullptr)
        return entry.style.id;

    return adopt (state, entry.style.id, entry.text);
}

} // namespace trado::songstyles
