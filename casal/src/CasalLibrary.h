#pragma once

// The library (docs/CASAL.md §4 bis, C26): the musical data an instance works with = the factory tables + the custom data a preset brought
// (the `data` section of a .casalpreset), merged by id: an entry with the id of a factory one replaces it in place, any other is appended.
// Indices therefore never move: factory entries keep theirs, and a pattern that stores "voicing 3" means the same thing after a reload as
// long as the same custom text is rebuilt (the state keeps that text, C26). Built on the message thread (allocates); the audio thread only
// reads `shapes`. Like Trado's songs, which embed the styles they use: a preset is self-contained.
#include "CasalBlockSig.h"
#include "CasalStyles.h"

#include <memory>

namespace casal
{
inline constexpr int kMaxCustomBytes = 8 * 1024 * 1024; // the custom data of a preset or of the user folder, as JSON text

struct Library
{
    QualityTable qualities;
    MusicData music;
    ProgressionTable progressions;
    StyleTable styles;
    ChordShapes shapes;   // the numbers the audio thread reads
    juce::String custom;  // the custom data as JSON text, "" = the factory tables alone

    StyleSources sources() const { return { progressions, music, qualities }; }
};

namespace library
{
// The tables that can carry custom entries: the key in `data`, which is also the folder under casal/data.
struct Table { const char* key; };
inline constexpr Table kTables[] = { { "qualities" }, { "voicings" }, { "strums" }, { "passing" }, { "progressions" }, { "styles" } };

// Factory entries + custom entries of one table as the text of a whole table file, or "" with `error` set.
inline juce::String merged (const Table& table, const juce::var& data, juce::String& error)
{
    if (! data.hasProperty (table.key))
        return datafiles::factoryTableText (table.key); // nothing custom here: the text built once
    juce::Array<juce::var> list = datafiles::factoryEntries (table.key);
    {
        const auto* custom = data[juce::Identifier (table.key)].getArray();
        if (custom == nullptr)
            return error = juce::String ("data.") + table.key + " must be a list", juce::String();
        for (const auto& entry : *custom)
        {
            const auto id = entry.getProperty ("id", {}).toString();
            if (! music::isObj (entry) || id.isEmpty())
                return error = juce::String ("every entry of data.") + table.key + " needs an id", juce::String();
            int at = -1;
            for (int i = 0; i < list.size(); ++i)
                if (list[i].getProperty ("id", {}).toString() == id)
                    at = i;
            if (at >= 0)
                list.set (at, entry); // the custom entry wins and keeps the index of the one it replaces
            else
                list.add (entry);
        }
    }
    return datafiles::tableText (table.key, list);
}
} // namespace library

// factory + `custom` (the JSON text of a preset's `data` object, or empty). Returns null and says why if anything is invalid: a custom
// entry that breaks its table rejects the whole library, and nothing is changed (the same rule as the state and the preset).
inline std::shared_ptr<const Library> buildLibrary (const juce::String& custom, juce::String* error = nullptr)
{
    juce::String why;
    const auto fail = [&] (const juce::String& message) -> std::shared_ptr<const Library>
    {
        if (error != nullptr)
            *error = message;
        return nullptr;
    };

    juce::var data;
    if (custom.isNotEmpty())
    {
        if (custom.getNumBytesAsUTF8() > (size_t) kMaxCustomBytes)
            return fail ("The custom data is too big (more than " + juce::String (kMaxCustomBytes / 1024) + " KB)");
        data = juce::JSON::parse (custom);
        if (! music::isObj (data))
            return fail ("'data' must be an object");
        for (const auto& property : data.getDynamicObject()->getProperties())
        {
            bool known = false;
            for (const auto& t : library::kTables)
                known = known || property.name.toString() == t.key;
            if (! known)
                return fail ("'data' has an unknown table '" + property.name.toString() + "'");
        }
    }

    const auto text = [&] (int index) { return library::merged (library::kTables[index], data, why); };
    const auto failWith = [&] (const char* table) { return fail (juce::String (table) + ": " + why); };

    auto lib = std::make_shared<Library>();
    lib->custom = custom;

    auto q = parseQualities (text (0), &why);
    if (! q)
        return failWith ("qualities");
    lib->qualities = *q;

    const auto v = parseVoicings (text (1), &why);
    if (! v)
        return failWith ("voicings");
    lib->music.voicings = v->voicings;
    lib->music.voicingShapes = v->voicingShapes;

    const auto s = parseStrums (text (2), &why);
    if (! s)
        return failWith ("strums");
    lib->music.strums = s->strums;
    lib->music.strumShapes = s->strumShapes;

    const auto p = parsePassing (text (3), lib->qualities, &why);
    if (! p)
        return failWith ("passing");
    lib->music.passing = p->passing;
    lib->music.passingShapes = p->passingShapes;

    auto progressions = parseProgressions (text (4), lib->qualities, &why);
    if (! progressions)
        return failWith ("progressions");
    lib->progressions = *progressions;

    // A style written for a file has its voicing, strum and passing chord inside: each becomes the id of the table entry that says the same.
    // The factory styles name the FACTORY entries (the ones whose content they carry), then the merged tables answer by id: an entry of the same id that replaced the factory one
    // plays in its place, as before.
    const auto styleText = blocks::withIds (text (5), factoryMusic(), factoryQualities(), why);
    if (styleText.isEmpty())
        return failWith ("styles");
    auto styles = parseStyles (styleText, lib->sources(), &why);
    if (! styles)
        return failWith ("styles");
    lib->styles = *styles;

    lib->shapes = lib->qualities.shapes();
    lib->shapes.voicings = lib->music.voicingShapes;
    lib->shapes.strums = lib->music.strumShapes;
    lib->shapes.passing = lib->music.passingShapes;
    return lib;
}

// The factory library, built once (message thread). Never null: if the embedded files were broken it is empty, like the factory tables.
inline std::shared_ptr<const Library> factoryLibrary()
{
    static const std::shared_ptr<const Library> lib = [] { auto l = buildLibrary ({}); return l ? l : std::make_shared<const Library>(); }();
    return lib;
}
} // namespace casal
