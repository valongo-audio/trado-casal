#pragma once

// The user's own musical data: the tables of casal/data in ~/Library/Application Support/Valongo Audio/Casal/<Table>/<category>/<id>.json (Styles also as <id>.style;
// `folderOf` gives the folder of a table).
// A file with the id of a factory entry replaces it; any other adds an entry. A style carries what it uses, as a song does: a voicing, strum or passing chord it
// writes inside and no table has is added with it. Every file is checked on its own, against the factory tables and
// the files accepted before it: a file that does not pass is **discarded with its reason** and the rest load (a preset, in contrast, is rejected
// whole). The accepted files become the `custom` text of the library (the same form as a preset's `data`, C26), so the instance's state keeps
// them and the indices stay stable even if the folder changes later. Read when an instance is created (message thread; I/O and allocation);
// the editor's style and progression browsers append the files that are new when they open (`usersave::libraryWithNewFiles`).
#include "CasalBlockSig.h"
#include "CasalBlocks.h"
#include "CasalLibrary.h"

#include <algorithm>
#include <set>

namespace casal::userdata
{
inline constexpr int kMaxFileBytes = 256 * 1024;

struct Discard
{
    juce::String file;   // relative to the data folder
    juce::String reason;
};

struct Loaded
{
    juce::String custom; // "" = nothing accepted
    std::vector<Discard> discarded;
    int accepted = 0;
};

inline juce::File defaultDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support").getChildFile ("Valongo Audio").getChildFile ("Casal");
}

/** The folder of a table inside the data folder: its name capitalized ("styles" -> "Styles"), like Songs and like Trado's folders. */
inline juce::String folderOf (const juce::String& table) { return table.substring (0, 1).toUpperCase() + table.substring (1); }

/** The file pattern of a table's folder: every table is `*.json`; styles, the files people and Pazo write to share, are also `*.style`. */
inline juce::String filePattern (const juce::String& table) { return table == "styles" ? juce::String ("*.json;*.style") : juce::String ("*.json"); }

namespace detail
{
// One entry on its own against the tables already built. Empty string = valid.
inline juce::String check (int table, const juce::var& entry, const Library& lib)
{
    juce::String why;
    const auto text = datafiles::tableText (library::kTables[table].key, { entry });
    bool ok = false;
    switch (table)
    {
        case 0: ok = parseQualities (text, &why).has_value(); break;
        case 1: ok = parseVoicings (text, &why).has_value(); break;
        case 2: ok = parseStrums (text, &why).has_value(); break;
        case 3: ok = parsePassing (text, lib.qualities, &why).has_value(); break;
        case 4: ok = parseProgressions (text, lib.qualities, &why).has_value(); break;
        default: ok = parseStyles (text, lib.sources(), &why).has_value(); break;
    }
    return ok ? juce::String() : (why.isEmpty() ? juce::String ("invalid") : why);
}

// The tables the audio reads have a fixed cap: how many entries the table can still take.
inline int capOf (int table)
{
    switch (table)
    {
        case 0: return kMaxQualities;
        case 1: return kMaxVoicings;
        case 2: return kMaxStrums;
        case 3: return kMaxPassing;
        default: return music::kUnlimited;
    }
}
inline int sizeOf (int table, const Library& lib)
{
    switch (table)
    {
        case 0: return lib.qualities.size;
        case 1: return lib.music.voicings.size;
        case 2: return lib.music.strums.size;
        case 3: return lib.music.passing.size;
        default: return 0;
    }
}
} // namespace detail

/** The check every entry passes, whether `load` reads it from a file or a save is about to write it: a style written for sharing has its voicing, strum and
    passing chord inside (E39): each becomes the id of the entry of the library that says the same (`entry` comes back like that); then the parser of its table.
    Empty = valid, otherwise why not. `entry` must carry its `category`. */
inline juce::String checkEntry (int table, juce::var& entry, const Library& lib)
{
    if (table == 5)
    {
        juce::Array<juce::var> one;
        one.add (entry);
        juce::String blockError;
        const auto translated = blocks::withIds (datafiles::tableText ("styles", one), lib.music, lib.qualities, blockError);
        if (translated.isEmpty())
            return blockError.isEmpty() ? juce::String ("invalid") : blockError;
        entry = (*juce::JSON::parse (translated)["styles"].getArray())[0];
    }
    return detail::check (table, entry, lib);
}

/** A style file carries what it uses. `grown` is left null when every block `style` writes inside is already in `lib`; otherwise it is `lib` plus the
    missing ones (at the end of their tables, so no index moves). False, with `why`, when a block is not valid or its table is full. */
inline bool withBlocksOf (const juce::var& style, const Library& lib, std::shared_ptr<const Library>& grown, juce::String& why)
{
    grown.reset();
    blocks::Importer im;
    im.category = "custom";
    im.current = std::shared_ptr<const Library> (std::shared_ptr<const Library>(), &lib); // not owned: `lib` outlives the importer
    if (lib.custom.isNotEmpty())
    {
        im.dataVar = juce::JSON::parse (lib.custom);
        im.data = im.dataVar.getDynamicObject();
        if (im.data == nullptr)
            return why = "the library cannot be read", false;
    }

    auto copy = juce::JSON::parse (juce::JSON::toString (style, true)); // only the blocks are wanted; `style` is not touched
    for (const auto& [kind, key] : { std::pair<blocks::Kind, const char*> { blocks::VoicingKind, "voicing" }, { blocks::StrumKind, "strum" }, { blocks::PassingKind, "passing" } })
        if (const auto block = copy.getProperty (key, {}); block.isObject() && ! blocks::resolveBlock (im, kind, key, copy, style.getProperty ("id", {}).toString()))
            return why = im.error, false;

    if (! im.refresh())
        return why = im.error, false;
    if (im.current.get() != &lib)
        grown = im.current;
    return true;
}

/** Reads `dir` (it may not exist: then nothing is loaded and nothing is discarded). */
inline Loaded load (const juce::File& dir)
{
    Loaded out;
    if (! dir.isDirectory())
        return out;

    auto* data = new juce::DynamicObject();
    juce::var dataVar (data);
    auto lib = factoryLibrary();
    constexpr int numTables = (int) (sizeof (library::kTables) / sizeof (library::kTables[0]));

    for (int t = 0; t < numTables; ++t)
    {
        const juce::String key (library::kTables[t].key);
        const auto tableDir = dir.getChildFile (folderOf (key));
        auto files = tableDir.findChildFiles (juce::File::findFiles, true, filePattern (key));
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFullPathName() < b.getFullPathName(); });

        std::set<juce::String> factoryIds;
        for (const auto& v : datafiles::factoryEntries (key))
            factoryIds.insert (v.getProperty ("id", {}).toString());
        juce::Array<juce::var> accepted;
        std::set<juce::String> seen;
        int added = 0; // ids that are not in the factory table: the ones that grow it
        for (const auto& file : files)
        {
            const auto name = file.getRelativePathFrom (dir);
            const auto discard = [&] (const juce::String& reason) { out.discarded.push_back ({ name, reason }); };

            if (file.getSize() > kMaxFileBytes)
            {
                discard ("the file is bigger than " + juce::String (kMaxFileBytes / 1024) + " KB");
                continue;
            }
            auto entry = juce::JSON::parse (file);
            auto* object = entry.getDynamicObject();
            if (object == nullptr)
            {
                discard ("not a JSON object (one entry per file)");
                continue;
            }
            const auto id = entry.getProperty ("id", {}).toString();
            if (id.isEmpty())
            {
                discard ("the entry has no id");
                continue;
            }
            if (seen.count (id) > 0)
            {
                discard ("the id '" + id + "' is already defined by another file");
                continue;
            }
            const auto parent = file.getParentDirectory();
            object->setProperty ("category", parent == tableDir ? juce::String ("custom") : parent.getFileName());

            std::shared_ptr<const Library> grown;
            if (juce::String why; t == 5 && ! withBlocksOf (entry, *lib, grown, why))
            {
                discard (why);
                continue;
            }

            if (const auto why = checkEntry (t, entry, grown != nullptr ? *grown : *lib); why.isNotEmpty())
            {
                discard (why);
                continue;
            }
            const bool isNew = factoryIds.count (id) == 0;
            if (isNew && detail::sizeOf (t, *lib) + added + 1 > detail::capOf (t))
            {
                discard ("the " + key + " table is full (" + juce::String (detail::capOf (t)) + " entries)");
                continue;
            }
            added += isNew ? 1 : 0;
            if (grown != nullptr) // the style passed: its blocks stay
            {
                const auto with = juce::JSON::parse (grown->custom);
                for (const char* blockTable : { "voicings", "strums", "passing" })
                    if (with.hasProperty (blockTable))
                        data->setProperty (blockTable, with[juce::Identifier (blockTable)]);
                lib = grown;
            }
            seen.insert (id);
            accepted.add (entry);
            ++out.accepted;
        }
        if (! accepted.isEmpty())
        {
            data->setProperty (juce::Identifier (key), accepted);
            if (auto built = buildLibrary (juce::JSON::toString (dataVar, true))) // later tables are checked against these
                lib = built;
        }
    }

    if (out.accepted > 0)
    {
        out.custom = juce::JSON::toString (dataVar, true);
        if (! buildLibrary (out.custom)) // cannot happen if every file passed on its own; if it does, nothing is loaded
        {
            out.discarded.push_back ({ "(all)", "the files do not build together" });
            out.custom.clear();
            out.accepted = 0;
        }
    }
    return out;
}
} // namespace casal::userdata
