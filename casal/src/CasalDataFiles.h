#pragma once

// Casal's musical data as individual files (docs/CASAL.md §4 bis, C30), like Trado's songs/factory: casal/data/<table>/<category>/<id>.json,
// one entry per file. The build embeds them (casal_data.h, path = "<table>/<category>/<id>.json"); this reads them on the message thread
// (allocates) and assembles each table in the text form the parsers read: { "schema": 1, "<table>": [ entries ] }.
// The folder is the category (menus group by it). Order inside a table: the entry's optional `rank` number, then category, then id;
// so a table whose order matters (chord qualities, whose index 0 is the default shape) says so in the file.
#include "casal_data.h" // generated from casal/data/**/*.json

#include <juce_core/juce_core.h>

#include <algorithm>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace casal::datafiles
{
// The tables, in dependency order (a style names voicings, strums and passing chords; progressions name qualities).
inline constexpr const char* kTables[] = { "qualities", "voicings", "strums", "passing", "progressions", "styles" };

inline juce::String categoryOf (const juce::var& entry) { return entry.getProperty ("category", "other").toString(); }

/** Sorts by (rank, category, id): stable and independent of how the files were listed. */
inline void sortEntries (juce::Array<juce::var>& entries)
{
    const auto key = [] (const juce::var& v)
    {
        return std::make_tuple ((int) v.getProperty ("rank", 1000), categoryOf (v).toStdString(), v.getProperty ("id", {}).toString().toStdString());
    };
    std::vector<juce::var> sorted (entries.begin(), entries.end());
    std::stable_sort (sorted.begin(), sorted.end(), [&] (const juce::var& a, const juce::var& b) { return key (a) < key (b); });
    entries.clearQuick();
    for (const auto& v : sorted)
        entries.add (v);
}

/** The embedded files of one table, parsed, with `category` set from the folder. An unreadable file is skipped (the tests check none is).
    The embedded text never changes, so each table is parsed once; every call gets its own deep copy (callers edit the entries they get). */
inline juce::Array<juce::var> factoryEntries (const juce::String& table)
{
    static std::map<juce::String, juce::Array<juce::var>> parsed; // message thread only, like everything that reads the data
    auto found = parsed.find (table);
    if (found == parsed.end())
    {
        juce::Array<juce::var> list;
        const auto prefix = table + "/";
        for (const auto* f = data::kEmbedded; f->path != nullptr; ++f)
        {
            const juce::String path (f->path);
            if (! path.startsWith (prefix))
                continue;
            auto entry = juce::JSON::parse (juce::String::fromUTF8 (f->text));
            if (auto* object = entry.getDynamicObject())
            {
                const auto parts = juce::StringArray::fromTokens (path.fromFirstOccurrenceOf (prefix, false, false), "/", "");
                object->setProperty ("category", parts.size() >= 2 ? parts[0] : juce::String ("other"));
                list.add (entry);
            }
        }
        sortEntries (list);
        found = parsed.emplace (table, std::move (list)).first;
    }
    juce::Array<juce::var> out;
    out.ensureStorageAllocated (found->second.size());
    for (const auto& v : found->second)
        out.add (v.clone());
    return out;
}

/** The text of a whole table file for the parsers. */
inline juce::String tableText (const juce::String& table, const juce::Array<juce::var>& entries)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("schema", 1);
    root->setProperty (juce::Identifier (table), entries);
    return juce::JSON::toString (juce::var (root), true);
}

/** The text of a factory table, built once per table (the strings are immutable, so sharing them is safe). */
inline const juce::String& factoryTableText (const juce::String& table)
{
    static std::map<juce::String, juce::String> texts;
    auto found = texts.find (table);
    if (found == texts.end())
        found = texts.emplace (table, tableText (table, factoryEntries (table))).first;
    return found->second;
}
} // namespace casal::datafiles
