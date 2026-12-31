#pragma once

// The lists the selectors of the Harmony block and the Voice row open in the browser: the keys (tonic and scale), the length and the type of the
// chords (the lane's defaults, or those of one chord), the spreads (voicings), the strums and the passing chords, as `browser::Entry` rows with a category (the data's folder, or a
// grouping made here when the data has none) for the filter. The entry index is always the id of the hidden model minus one, so the editor writes
// the choice with `setSelectedId (index + 1)`. Pure: no window, no editor. Message thread only.
#include "BrowserFilter.h"
#include "CasalChords.h"
#include "CasalMusicData.h"
#include "CasalPattern.h"
#include "CasalScale.h"
#include "CasalSpelling.h"

#include <string>
#include <vector>

namespace casal::fieldlist
{
enum class Field { Key, Length, Shape, Voicing, Strum, Passing, ChordType, ChordLength, kCount };

/** The kind the favourites use for each field. The type and the length of one chord are the lists of the defaults: they share the stars. */
inline constexpr const char* kFieldNames[(int) Field::kCount] = { "key", "length", "shape", "voicing", "strum", "passing", "shape", "length" };

/** The field whose saved view (the search and the filters it was left with) a field uses. */
inline constexpr Field viewOf (Field f) { return f == Field::ChordType ? Field::Shape : f == Field::ChordLength ? Field::Length : f; }

inline std::string middleDot() { return " \xc2\xb7 "; }

inline std::string scaleId (std::string name)
{
    for (auto& c : name)
        c = c == ' ' ? '-' : (char) std::tolower ((unsigned char) c);
    return name;
}

/** The tag of a tonic for the filter: both spellings of a black key, since each scale spells it its own way ("C#/Db"). F# has one: the filters
    the user left are saved by tag. */
inline std::string tonicTag (int t)
{
    const std::string sharp = pitchClassName (t, false), flat = tonicName (t);
    return sharp == flat ? sharp : sharp + "/" + flat;
}

/** 12 tonics x 34 scales, index = tonic * kNumModes + scale. A tonic is spelled as its scale spells it ("Bb Major", "A# Locrian" as the key does). */
inline std::vector<browser::Entry> keyEntries()
{
    std::vector<browser::Entry> out;
    for (int t = 0; t < 12; ++t)
        for (int m = 0; m < kNumModes; ++m)
        {
            browser::Entry e;
            e.id = std::to_string (t) + "/" + scaleId (scaleDef (m).name);
            e.name = std::string (tonicName (t, m)) + middleDot() + scaleDef (m).name;
            e.group = scaleDef (m).name;
            e.facets.push_back ({ "Tonic", { tonicTag (t) } });
            out.push_back (std::move (e));
        }
    return out;
}

/** The three ways a chord length meets the 16-step lanes: it divides or repeats them, it is a triplet length, or the harmony drifts against them. */
inline const char* lengthCategory (int steps)
{
    if (16 % steps == 0 || steps % 16 == 0)
        return "Fits 16";
    if (12 % steps == 0 || steps % 12 == 0)
        return "Triplet";
    return "Drifts";
}

/** A leading entry that is not one of the table: "In key", "Auto", "Default". */
inline browser::Entry leadingEntry (const char* id, const std::string& name, const char* group)
{
    browser::Entry e;
    e.id = id;
    e.name = name;
    e.group = group;
    return e;
}

/** 1..kMaxStepsPerChord steps, index = steps - 1. With `byDefault` (the text of "Default", for one chord) that one leads: index = steps. */
inline std::vector<browser::Entry> lengthEntries (const std::string& byDefault = {})
{
    std::vector<browser::Entry> out;
    if (! byDefault.empty())
        out.push_back (leadingEntry ("default", byDefault, "Default"));
    for (int n = 1; n <= kMaxStepsPerChord; ++n)
    {
        browser::Entry e;
        e.id = std::to_string (n);
        e.name = std::to_string (n) + (n == 1 ? " step" : " steps");
        e.group = lengthCategory (n);
        out.push_back (std::move (e));
    }
    return out;
}

/** A named table of the library (voicings, strums, passing chords): its folder is the category, and what the song brought (not in the factory
    table) is marked as such. `none` is a leading entry ("No strum") for the tables that have the choice of nothing. */
inline std::vector<browser::Entry> namedEntries (const DataNames& names, const DataNames& factory, const char* none = nullptr)
{
    std::vector<browser::Entry> out;
    if (none != nullptr)
    {
        browser::Entry e;
        e.id = "none";
        e.name = none;
        e.group = "None";
        out.push_back (std::move (e));
    }
    for (int i = 0; i < names.size; ++i)
    {
        browser::Entry e;
        e.id = names.id[(size_t) i];
        e.name = names.name[(size_t) i];
        e.group = names.category[(size_t) i];
        if (! e.group.empty())
            e.group[0] = (char) std::toupper ((unsigned char) e.group[0]); // the folder is lower case: the groups read as the other windows' do
        e.origin = factory.indexOf (e.id) >= 0 ? browser::Origin::factory : browser::Origin::song;
        out.push_back (std::move (e));
    }
    return out;
}

/** The chord types: the table has no folders, so they are grouped by how many notes they have. The first entry is the natural chord of each
    degree ("In key" for the lane's default, "Auto" for one chord), so index = 0 for it and the type of the table plus one for the others. */
inline std::vector<browser::Entry> shapeEntries (const QualityTable& table, const QualityTable& factory, const char* natural)
{
    const auto known = [&factory] (const std::string& id)
    {
        for (int i = 0; i < factory.size; ++i)
            if (factory.items[(size_t) i].id == id)
                return true;
        return false;
    };
    std::vector<browser::Entry> out;
    out.push_back (leadingEntry ("in-key", natural, natural));
    for (int q = 0; q < table.size; ++q)
    {
        const auto& item = table.items[(size_t) q];
        browser::Entry e;
        e.id = item.id;
        e.name = item.name;
        e.group = item.count <= 3 ? "Three notes" : item.count == 4 ? "Four notes" : "Five or more notes";
        e.origin = known (item.id) ? browser::Origin::factory : browser::Origin::song;
        out.push_back (std::move (e));
    }
    return out;
}

/** How many steps of the 16-step lane a chord of `steps` takes before both start together again, in chords: lcm (steps, 16) / steps. */
inline int chordsToRealign (int steps)
{
    int a = steps, b = 16;
    while (b != 0)
    {
        const int t = a % b;
        a = b;
        b = t;
    }
    return 16 / a;
}
} // namespace casal::fieldlist
