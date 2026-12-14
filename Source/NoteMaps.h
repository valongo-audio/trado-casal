#pragma once

// Note maps: the rows a map defines, each with the note it plays, its name, its icon and its role. General MIDI comes from the
// voice table; the other factory maps are the kits in kits/*.xml, embedded at build time (NoteMaps.cpp); user kits  are files (Presets.h).
// Applying a map rearranges the rows of the pattern (Rows.h planKit). No JUCE in this header. Message thread only (it writes atomics the audio
// thread reads).

#include "DrumMap.h"
#include "KitRow.h"
#include "Pattern.h"
#include "Rows.h"

#include <string>
#include <vector>

namespace trado::notemap
{

struct Factory
{
    std::string name;
    std::vector<KitRow> rows;
};

/** The notes of `rows`, in order. A row with a channel of its own  counts as note + 128 * channel, so that a map that routes the rows to
    channels is not taken for one that plays the same notes on a single channel (`current` does the same). */
inline std::vector<int> notesOf (const std::vector<KitRow>& rows)
{
    std::vector<int> notes;

    for (const auto& r : rows)
        notes.push_back (r.out + 128 * r.channel);

    return notes;
}

/** The rows of a new instance: the 14 voices of the voice table with their General MIDI notes (GM drum map: kick 36, snare 38, ...). */
inline std::vector<KitRow> generalMidi()
{
    std::vector<KitRow> rows;

    for (int v = 0; v < kDefaultRows; ++v)
        rows.push_back ({ kVoices[static_cast<std::size_t> (v)].note, kVoices[static_cast<std::size_t> (v)].label, kVoices[static_cast<std::size_t> (v)].icon,
                          static_cast<int> (style::roleOfRow (v)) });

    return rows;
}

/** `count` notes on consecutive notes from `first` (clamped to 0..127): what Impact XT (pad 1 = C1 = 36) and Ableton's Drum Rack (bottom-left pad =
    C1 = 36) expect, so a kit loaded there plays row by row. */
inline std::vector<int> linearFrom (int first, int count = kDefaultRows)
{
    std::vector<int> notes;

    for (int v = 0; v < count; ++v)
        notes.push_back (std::min (127, std::max (0, first + v)));

    return notes;
}

/** A factory kit from the text of its file: a valid kit (state::parseKit) with a name and no channel (a factory map leaves the channel alone).
    Returns false (`out` unspecified) otherwise. */
bool parseFactory (const char* text, Factory& out);

/** The factory maps: General MIDI first, then the kits embedded from the .xml files in kits/, by name. A kit that parseFactory rejects is left
    out (a test checks that none is). Built on the first call. */
const std::vector<Factory>& factoryMaps();

/** Is `rows` a map that can be applied (1..kMaxRows rows, every note 0..127, a role on one row at most)? */
inline bool isValid (const std::vector<KitRow>& rows) noexcept
{
    if (rows.empty() || static_cast<int> (rows.size()) > kMaxRows)
        return false;

    std::uint32_t seen = 0; // bit = style::Role

    for (const auto& r : rows)
    {
        if (r.out < 0 || r.out > 127 || (r.roles.mask() & seen) != 0)
            return false;

        seen |= r.roles.mask();
    }

    return true;
}

/** Rearranges the rows of the pattern to `rows` without asking: the pattern's rows that the map has no place for go away with their steps
    (rows::planKit lists them beforehand, for a caller that asks). Returns false (nothing changed) if the map is not valid. */
inline bool apply (Pattern& pattern, const std::vector<KitRow>& rows, drummer::DrummerState* state = nullptr)
{
    if (! isValid (rows))
        return false;

    rows::restore (pattern, rows::planKit (pattern, rows, state).layout, state);
    return true;
}

/** The name of the map the rows follow: `preferred` if a map of that name has exactly the current notes (two maps can share them:
    the Drumazon 2 / TR-909 map plays General MIDI's), else the first that has them, else empty (notes of your own). */
inline std::string matchingName (const std::vector<int>& now, const std::vector<Factory>& maps, const std::string& preferred)
{
    const Factory* first = nullptr;

    for (const auto& map : maps)
        if (notesOf (map.rows) == now)
        {
            if (map.name == preferred)
                return map.name;

            if (first == nullptr)
                first = &map;
        }

    return first != nullptr ? first->name : std::string();
}

/** The notes the active rows play now (with their own channels, see notesOf). */
inline std::vector<int> current (const Pattern& pattern)
{
    std::vector<int> notes;

    for (int v = 0, n = pattern.getNumRows(); v < n; ++v)
        notes.push_back (pattern.getNote (v) + 128 * pattern.getTrackChannel (v));

    return notes;
}

} // namespace trado::notemap
