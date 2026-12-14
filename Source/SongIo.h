#pragma once

// A whole song as text, and back: Pattern + DrummerState <-> the one song format (.tradosong, JSON, docs/SONGS.md), in memory. The editor goes
// through the song library (SongLibrary.h) and the batch writer (DrummerBatch.h); this is the same path without files, for the tests and the pilot tool.
// A song carries every style its recipes use: reading resolves a recipe against the song's own styles only, and writing embeds the factory styles too.
// Needs JUCE (the parser, the factory library). Message thread only: it allocates.

#include "DrummerBatch.h"
#include "DrummerState.h"
#include "Library.h"
#include "Pattern.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"
#include "Undo.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <string>

namespace trado::songio
{

/** The text of parts `first` .. `first + num - 1` as a song called "song" (all the parts when `num` < 0). The song's own styles go with it: all of them for
    the whole song, only the ones a saved recipe uses for a range of parts. */
inline songfile::SongFile fileFrom (const Pattern& pattern, const drummer::DrummerState& state, const std::string& name = "song", int first = 0, int num = -1)
{
    std::vector<songfile::EmbeddedStyle> own;
    const int last = num < 0 ? pattern.getNumParts() : std::min (pattern.getNumParts(), first + num);

    for (const auto& text : state.songStyles)
    {
        auto parsed = style::parseStyle (text);
        bool used = num < 0 && std::find (state.keptStyles.begin(), state.keptStyles.end(), parsed.style.id) != state.keptStyles.end(); // came with the song

        for (int slot = first; slot < last && ! used; ++slot)
            used = parsed.parsed && state.recipe (slot).style == parsed.style.id;

        if (used)
            own.push_back ({ text, std::move (parsed.style) });
    }

    for (int slot = first; slot < last; ++slot) // a factory style a saved recipe uses travels in the song too
    {
        const auto& id = state.recipe (slot).style;

        if (id.empty() || std::any_of (own.begin(), own.end(), [&id] (const songfile::EmbeddedStyle& e) { return e.style.id == id; }))
            continue;

        const auto text = style::factoryStyleText (id);
        auto parsed = text.empty() ? style::ParseResult {} : style::parseStyle (text);

        if (parsed.parsed)
            own.push_back ({ text, std::move (parsed.style) });
    }

    return songfile::songFromPattern (pattern, state, name, std::move (own), first, num);
}

inline std::string toText (const Pattern& pattern, const drummer::DrummerState& state, int first = 0, int num = -1)
{
    return songfile::writeSong (fileFrom (pattern, state, "song", first, num));
}

/** Replaces the contents of `dest` with every part of the song. */
inline void writeSong (const Pattern& pattern, const drummer::DrummerState& state, juce::MemoryBlock& dest)
{
    const auto text = toText (pattern, state, 0, -1);
    dest.replaceAll (text.data(), text.size());
}

/** Replaces the contents of `dest` with part `slot` alone, a song of 1 part. */
inline void writePartSong (const Pattern& pattern, const drummer::DrummerState& state, int slot, juce::MemoryBlock& dest)
{
    const auto text = toText (pattern, state, isValidPatternSlot (slot) ? slot : 0, 1);
    dest.replaceAll (text.data(), text.size());
}

/** The song in `data` if it is valid (no errors); its parts are left in `out`. */
inline bool parse (const void* data, int size, songfile::SongFile& out)
{
    if (data == nullptr || size <= 0)
        return false;

    auto r = songfile::parseAndValidate (std::string (static_cast<const char*> (data), static_cast<std::size_t> (size)));

    if (! r.parsed || r.report.numErrors() > 0)
        return false;

    out = std::move (r.value);
    return true;
}

/** The number of parts of a valid song, 0 if it is not one. Changes nothing. */
inline int songParts (const void* data, int size)
{
    songfile::SongFile t;
    return parse (data, size, t) ? static_cast<int> (t.parts.size()) : 0;
}

/** Loads a song over every part and the Drummer state (the batch writer, as "Load" does). False, leaving everything untouched, if it is not valid. */
inline bool readSong (Pattern& pattern, drummer::DrummerState& state, const void* data, int size)
{
    songfile::SongFile t;

    if (! parse (data, size, t))
        return false;

    const auto plan = drummer::batch::plan (t, drummer::batch::rowsOf (pattern));
    const auto stacks = std::make_unique<undo::SectionStacks>();
    return plan.ok() && drummer::batch::write (plan, pattern, state, *stacks);
}

/** Loads a song of exactly ONE part into part `slot` ("Replace part N"). False, leaving everything untouched, if it is not valid, has other than one part
    or `slot` is not a part. */
inline bool readSongIntoPart (Pattern& pattern, drummer::DrummerState& state, int slot, const void* data, int size)
{
    songfile::SongFile t;

    if (! parse (data, size, t) || t.parts.size() != 1)
        return false;

    const auto plan = drummer::batch::plan (t, drummer::batch::rowsOf (pattern));
    return plan.ok() && drummer::batch::writeIntoPart (plan, pattern, state, slot);
}

} // namespace trado::songio
