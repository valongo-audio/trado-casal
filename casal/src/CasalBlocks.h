#pragma once

// The song is portable: in a FILE a voicing, a strum and a passing chord are written inside whoever uses them (the style, the
// `voice` of a pattern), never by id; each track carries its own `styles`; the song carries the custom `qualities` and the `progressions` its parts name. Inside the
// plugin the library still works by id and table index (the engine and the editor read tables). This is the layer between the two:
//   - prepare(): a song file -> the library it needs (the factory one plus the blocks, styles, qualities and progressions the file brings) and the same file with the
//     ids the reader works with (every inline block replaced by the id of the equal table entry, adding it when there is none; every `recipe.style` resolved against the
//     TRACK's own styles and nothing else; a style whose id is taken by another one with other content gets a suffixed id (`arp-up-2`), and so do progressions);
//   - the export functions: the other way round, for writing.
// The library tables only grow while a song is loaded (nothing is removed): a block is added once, however many parts use it. Message thread only (allocates).
#include "CasalBlockSig.h"
#include "CasalLibrary.h"

#include <juce_core/juce_core.h>

#include <map>
#include <set>

namespace casal::blocks
{
// --- Reading: a song file -> its library and the file with ids ----------------------------------------------------------------------------------------------

struct Prepared
{
    juce::var root;                           // the file with the ids the reader works with; `qualities`, `progressions` and the tracks' `styles` taken out
    std::shared_ptr<const Library> library;   // the factory library with what the file brings (the factory one if it brings nothing)
    std::map<std::string, std::map<std::string, std::string>> styleIds; // track name -> the id a style has in the file -> its id in the library
    std::map<std::string, std::string> progressionIds;                  // the same for the progressions
    juce::String error;
};

// What the file brings, as the legacy `data` object the library is built from.
struct Importer
{
    juce::DynamicObject* data = nullptr;
    juce::var dataVar;
    std::shared_ptr<const Library> current = factoryLibrary();
    juce::String error;
    juce::String category = "song";        // of the blocks added (the menus group by it)
    std::map<juce::String, juce::String> addedContent[3]; // per kind: content of the blocks added -> their id
    std::set<juce::String> takenIds[3];
    bool dirty = false;

    Importer()
    {
        data = new juce::DynamicObject();
        dataVar = juce::var (data);
    }

    void add (const char* table, const juce::var& entry)
    {
        auto list = data->getProperty (table);
        if (list.getArray() == nullptr)
            list = juce::var (juce::Array<juce::var>());
        list.getArray()->add (entry);
        data->setProperty (table, list);
        dirty = true;
    }

    // The library with everything added so far (rebuilt only when something was added).
    bool refresh()
    {
        if (! dirty)
            return true;
        juce::String why;
        auto lib = buildLibrary (juce::JSON::toString (dataVar, true), &why);
        if (lib == nullptr)
            return error = why, false;
        current = lib;
        dirty = false;
        return true;
    }

    // The id of the table entry for `block` (a voicing, a strum or a passing chord written inline), adding one when no entry says the same. "" and `error` when it is invalid.
    juce::String blockId (Kind kind, const juce::var& block, const juce::String& where)
    {
        if (! refresh())
            return {};
        if (const auto why = checkBlock (kind, block, current->qualities); why.isNotEmpty())
            return error = where + ": " + why, juce::String();
        if (const auto id = idOfContent (kind, current->music, current->qualities, block); id.isNotEmpty())
            return id;
        const auto& names = namesOf (kind, current->music);
        std::set<juce::String> taken;
        for (int i = 0; i < names.size; ++i)
            taken.insert (juce::String (names.id[(size_t) i]));
        const auto id = freshId (block["name"].toString(), taken);
        auto entry = juce::JSON::parse (juce::JSON::toString (block, true));
        entry.getDynamicObject()->setProperty ("id", id);
        entry.getDynamicObject()->setProperty ("category", category);
        if (names.size + 1 > (kind == VoicingKind ? kMaxVoicings : kind == StrumKind ? kMaxStrums : kMaxPassing))
            return error = where + ": the song brings more different " + juce::String (kKindKeys[kind]) + " than a library can hold", juce::String();
        add (kKindKeys[kind], entry);
        return id;
    }
};

// The inline block of a style or a voice, as the id of its table entry: `holder[key]`.
inline bool resolveBlock (Importer& im, Kind kind, const char* key, juce::var& holder, const juce::String& where)
{
    auto* object = holder.getDynamicObject();
    if (object == nullptr || ! holder.hasProperty (key))
        return true;
    const auto value = holder[juce::Identifier (key)];
    if (value.isString())
    {
        if (kind != VoicingKind && value.toString() == "none")
            return true;
        return im.error = where + ": '" + key + "' is written inside, as an object with its name and content (not by id)", false;
    }
    const auto id = im.blockId (kind, value, where + " " + key);
    if (id.isEmpty())
        return false;
    object->setProperty (juce::Identifier (key), id);
    return true;
}

// A style written for a file (its blocks inline) as an entry of the library (the blocks by id): adds what it needs. `id` is its id in the library.
inline bool styleEntry (Importer& im, juce::var& style, const juce::String& id, const juce::String& where)
{
    auto* object = style.getDynamicObject();
    if (object == nullptr)
        return im.error = where + " must be an object", false;
    object->setProperty ("id", id);
    if (! resolveBlock (im, VoicingKind, "voicing", style, where) || ! resolveBlock (im, StrumKind, "strum", style, where) || ! resolveBlock (im, PassingKind, "passing", style, where))
        return false;
    return true;
}

// The content of the factory style `id` as a file writes it (blocks inline), or "" if there is none.
inline juce::String factoryStyleContent (const juce::String& id)
{
    static const std::map<juce::String, juce::String> content = []
    {
        std::map<juce::String, juce::String> m;
        for (const auto& entry : datafiles::factoryEntries ("styles"))
            m[entry["id"].toString()] = contentOf (entry, true);
        return m;
    }();
    const auto it = content.find (id);
    return it != content.end() ? it->second : juce::String();
}

inline juce::String factoryEntryContent (const char* table, const juce::String& id)
{
    for (const auto& entry : datafiles::factoryEntries (table))
        if (entry["id"].toString() == id)
            return contentOf (entry, true);
    return {};
}

// Adds the custom entries of a list of the file (`qualities` or `progressions`): the same id with the same content is the factory one; the same id with other content is an error for
// a quality and a suffixed copy for a progression (`ids` takes the renames). `list` may be absent.
inline bool importTable (Importer& im, const char* table, const juce::var& list, std::map<std::string, std::string>* ids, const juce::String& where, bool renameOnClash)
{
    if (list.isVoid())
        return true;
    const auto* array = list.getArray();
    if (array == nullptr)
        return im.error = where + ": '" + table + "' must be a list", false;
    std::set<juce::String> seen;
    juce::Array<juce::var> factory = datafiles::factoryEntries (table);
    std::set<juce::String> taken;
    for (const auto& f : factory)
        taken.insert (f["id"].toString());
    for (int i = 0; i < array->size(); ++i)
    {
        auto entry = juce::JSON::parse (juce::JSON::toString ((*array)[i], true));
        const auto at = where + ": " + table + " " + juce::String (i + 1);
        if (! music::isObj (entry) || entry["id"].toString().isEmpty() || ! entry["id"].isString())
            return im.error = at + " needs an 'id'", false;
        const auto id = entry["id"].toString();
        if (! seen.insert (id).second)
            return im.error = at + ": the id '" + id + "' is used twice", false;
        juce::String final = id;
        if (taken.count (id) > 0)
        {
            const auto same = factoryEntryContent (table, id) == contentOf (entry, true);
            if (same)
            {
                if (ids != nullptr)
                    (*ids)[id.toStdString()] = id.toStdString();
                continue; // the factory entry says the same: the song needs no copy
            }
            if (! renameOnClash)
                return im.error = at + ": '" + id + "' is a factory " + juce::String (table).dropLastCharacters (1) + " with other content; give yours another id", false;
            final = freshId (id, taken);
            entry.getDynamicObject()->setProperty ("id", final);
        }
        taken.insert (final);
        if (ids != nullptr)
            (*ids)[id.toStdString()] = final.toStdString();
        entry.getDynamicObject()->setProperty ("category", "song");
        im.add (table, entry);
    }
    return true;
}

// The ids the reader needs, and the library, from a song file written in the portable form.
inline Prepared prepare (const juce::var& file)
{
    Prepared out;
    const auto reject = [&] (const juce::String& why) { out.error = why; return out; };
    if (! music::isObj (file))
        return reject ("This is not a JSON object");
    if (file.hasProperty ("data"))
        return reject ("'data' is gone: a song carries each track's own 'styles', the 'qualities' and the 'progressions' it uses, and every voicing, strum and passing chord written inside its voice (E39)");

    out.root = juce::JSON::parse (juce::JSON::toString (file, true));
    auto* root = out.root.getDynamicObject();
    Importer im;

    // 1. The custom chord qualities (the passing chords and the progressions may name them).
    if (! importTable (im, "qualities", root->getProperty ("qualities"), nullptr, "The song", false))
        return reject (im.error);
    // 2. The progressions the parts propose.
    if (! importTable (im, "progressions", root->getProperty ("progressions"), &out.progressionIds, "The song", true))
        return reject (im.error);
    root->removeProperty ("qualities");
    root->removeProperty ("progressions");

    // 3. The blocks of every voice, and the styles of every track.
    const auto visitPatterns = [&] (juce::var& patterns, const juce::String& who, std::map<std::string, std::string>& styleIds) -> bool
    {
        auto* list = patterns.getArray();
        if (list == nullptr)
            return true; // the reader says what is wrong with it
        for (int i = 0; i < list->size(); ++i)
        {
            auto pattern = (*list)[i];
            const auto where = who + " pattern " + juce::String (i + 1);
            if (! music::isObj (pattern))
                continue;
            if (pattern.hasProperty ("voice") && music::isObj (pattern["voice"]))
            {
                auto voice = pattern["voice"];
                for (const auto& [kind, key] : { std::pair<Kind, const char*> { VoicingKind, "voicing" }, { StrumKind, "strum" }, { PassingKind, "passing" } })
                    if (! resolveBlock (im, kind, key, voice, where + " voice"))
                        return false;
            }
            if (pattern.hasProperty ("recipe") && music::isObj (pattern["recipe"]) && pattern["recipe"]["style"].isString())
            {
                const auto id = pattern["recipe"]["style"].toString().toStdString();
                const auto found = styleIds.find (id);
                if (found == styleIds.end())
                    return im.error = where + ": the recipe's style '" + juce::String (id) + "' is not one of this track's 'styles' (a song carries the styles it uses)", false;
                pattern["recipe"].getDynamicObject()->setProperty ("style", juce::String (found->second));
            }
        }
        return true;
    };

    const auto visitVoiceLock = [&] (const juce::var& track, const juce::String& who) -> bool
    {
        const auto lock = track["voiceLock"];
        if (! music::isObj (lock) || ! music::isObj (lock["voice"]))
            return true; // the reader says what is wrong with it
        auto voice = lock["voice"];
        for (const auto& [kind, key] : { std::pair<Kind, const char*> { VoicingKind, "voicing" }, { StrumKind, "strum" }, { PassingKind, "passing" } })
            if (! resolveBlock (im, kind, key, voice, who + " voiceLock voice"))
                return false;
        return true;
    };

    std::set<juce::String> styleTaken;
    for (const auto& entry : datafiles::factoryEntries ("styles"))
        styleTaken.insert (entry["id"].toString());
    std::map<juce::String, juce::String> styleContent; // content -> id of the style added, so two tracks that carry the same style share it

    const auto importStyles = [&] (const juce::var& list, const juce::String& who, std::map<std::string, std::string>& styleIds) -> bool
    {
        if (list.isVoid())
            return true;
        const auto* array = list.getArray();
        if (array == nullptr)
            return im.error = who + ": 'styles' must be a list", false;
        std::set<juce::String> seen;
        for (int i = 0; i < array->size(); ++i)
        {
            auto style = juce::JSON::parse (juce::JSON::toString ((*array)[i], true));
            const auto where = who + " style " + juce::String (i + 1);
            if (! music::isObj (style) || ! style["id"].isString() || style["id"].toString().isEmpty())
                return im.error = where + " needs an 'id'", false;
            const auto id = style["id"].toString();
            if (! seen.insert (id).second)
                return im.error = where + ": the id '" + id + "' is used twice in this track", false;
            const auto content = contentOf (style, true);
            juce::String final = id;
            if (factoryStyleContent (id) == content)
            {
                styleIds[id.toStdString()] = id.toStdString(); // the factory style itself
                continue;
            }
            if (const auto same = styleContent.find (id + "|" + content); same != styleContent.end())
            {
                styleIds[id.toStdString()] = same->second.toStdString(); // another track carries the same one
                continue;
            }
            if (styleTaken.count (id) > 0)
                final = freshId (id, styleTaken);
            if (! styleEntry (im, style, final, where))
                return false;
            style.getDynamicObject()->setProperty ("category", "song");
            im.add ("styles", style);
            styleTaken.insert (final);
            styleContent[id + "|" + content] = final;
            styleIds[id.toStdString()] = final.toStdString();
        }
        return true;
    };

    if (root->hasProperty ("tracks"))
    {
        if (root->hasProperty ("styles"))
            return reject ("In a song with tracks, each track carries its own 'styles'");
        const auto tracksVar = root->getProperty ("tracks"); // the array is a copy, its objects are the file's
        const auto* tracks = tracksVar.getArray();
        if (tracks != nullptr)
            for (int t = 0; t < tracks->size(); ++t)
            {
                auto track = (*tracks)[t];
                if (! music::isObj (track))
                    continue;
                const auto who = "Track " + juce::String (t + 1);
                auto& ids = out.styleIds[track["name"].toString().toStdString()];
                if (! importStyles (track["styles"], who, ids))
                    return reject (im.error);
                track.getDynamicObject()->removeProperty ("styles");
                auto patterns = track["patterns"];
                if (! visitPatterns (patterns, who, ids) || ! visitVoiceLock (track, who))
                    return reject (im.error);
            }
    }
    else
    {
        auto& ids = out.styleIds["Track 1"];
        if (! importStyles (root->getProperty ("styles"), "The song", ids))
            return reject (im.error);
        root->removeProperty ("styles");
        auto patterns = root->getProperty ("patterns");
        if (! visitPatterns (patterns, "The song", ids))
            return reject (im.error);
    }

    // 4. The progressions the parts propose must be among the ones the song carries, with the id the library gave them.
    const auto partsVar = root->getProperty ("parts");
    if (const auto* parts = partsVar.getArray())
        for (int i = 0; i < parts->size(); ++i)
        {
            auto part = (*parts)[i];
            const auto alternativesVar = music::isObj (part) ? part["alternatives"] : juce::var();
            const auto* alternatives = alternativesVar.getArray();
            if (alternatives == nullptr)
                continue;
            juce::Array<juce::var> fixed;
            for (int a = 0; a < alternatives->size(); ++a)
            {
                const auto id = (*alternatives)[a].toString().toStdString();
                const auto found = out.progressionIds.find (id);
                if (! (*alternatives)[a].isString() || found == out.progressionIds.end())
                    return reject ("Part " + juce::String (i + 1) + ": the alternative '" + juce::String (id) + "' is not one of the song's 'progressions' (a song carries the progressions it proposes)");
                fixed.add (juce::String (found->second));
            }
            part.getDynamicObject()->setProperty ("alternatives", fixed);
        }

    if (! im.refresh())
        return reject (im.error);
    out.library = im.current;
    return out;
}

// --- Writing: ids -> blocks inside ------------------------------------------------------------------------------------------------------------------------------

// The `voice` of a pattern written with its ids, with the blocks inside (the voicing always; the strum and the passing chord unless "none").
inline void inlineVoice (juce::var& pattern, const Library& lib)
{
    if (! music::isObj (pattern) || ! music::isObj (pattern["voice"]))
        return;
    auto voice = pattern["voice"];
    auto* object = voice.getDynamicObject();
    for (const auto& [kind, key] : { std::pair<Kind, const char*> { VoicingKind, "voicing" }, { StrumKind, "strum" }, { PassingKind, "passing" } })
    {
        if (! voice.hasProperty (key) || ! voice[juce::Identifier (key)].isString())
            continue;
        const auto id = voice[juce::Identifier (key)].toString().toStdString();
        const auto index = namesOf (kind, lib.music).indexOf (id);
        if (index >= 0)
            object->setProperty (juce::Identifier (key), blockOf (kind, lib.music, lib.qualities, index));
    }
}

// A library style (an entry of the factory data, or a custom one by ids) as a file writes it: blocks inline, no `category` or `rank`; `id` as given.
inline juce::var styleForFile (const Library& lib, const juce::String& id, const juce::String& asId)
{
    juce::var entry;
    for (const auto& e : datafiles::factoryEntries ("styles"))
        if (e["id"].toString() == id)
            entry = e;
    if (entry.isVoid() && lib.custom.isNotEmpty())
    {
        const auto custom = juce::JSON::parse (lib.custom); // the arrays are copies: keep the owner alive while we walk them
        const auto styles = custom["styles"];
        if (const auto* list = styles.getArray())
            for (const auto& e : *list)
                if (e["id"].toString() == id)
                    entry = e;
    }
    if (! music::isObj (entry))
        return {};
    auto copy = juce::JSON::parse (juce::JSON::toString (entry, true));
    auto* object = copy.getDynamicObject();
    object->removeProperty ("category");
    object->removeProperty ("rank");
    object->setProperty ("id", asId);
    for (const auto& [kind, key] : { std::pair<Kind, const char*> { VoicingKind, "voicing" }, { StrumKind, "strum" }, { PassingKind, "passing" } })
        if (copy.hasProperty (key) && copy[juce::Identifier (key)].isString())
        {
            const auto index = namesOf (kind, lib.music).indexOf (copy[juce::Identifier (key)].toString().toStdString());
            if (index >= 0)
                object->setProperty (juce::Identifier (key), blockOf (kind, lib.music, lib.qualities, index));
        }
    return copy;
}

// A custom quality or progression of the library (by id), as a file writes it, or void if the library has none with that id.
inline juce::var customEntry (const Library& lib, const char* table, const juce::String& id)
{
    if (lib.custom.isEmpty())
        return {};
    const auto custom = juce::JSON::parse (lib.custom);
    const auto entries = custom[juce::Identifier (table)];
    if (const auto* list = entries.getArray())
        for (const auto& e : *list)
            if (e["id"].toString() == id)
            {
                auto copy = juce::JSON::parse (juce::JSON::toString (e, true));
                copy.getDynamicObject()->removeProperty ("category");
                copy.getDynamicObject()->removeProperty ("rank");
                return copy;
            }
    return {};
}
} // namespace casal::blocks
