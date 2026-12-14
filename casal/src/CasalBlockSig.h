#pragma once

// A voicing, a strum and a passing chord as a block written inside whoever uses them (E39, C87; see CasalBlocks.h): what one says as text to compare, the block of a table
// entry, the id of the entry that says the same, and the check of a block written by hand. Message thread only (allocates).
#include "CasalProgressions.h"

#include <juce_core/juce_core.h>

#include <set>

namespace casal::blocks
{
enum Kind { VoicingKind = 0, StrumKind, PassingKind };

inline const char* const kKindKeys[3] = { "voicings", "strums", "passing" };

// --- Canonical text, to compare content ----------------------------------------------------------------------------------------------------------------------------

// A JSON value as text with the keys of every object in order: two entries with the same content give the same text.
inline juce::String canonical (const juce::var& v)
{
    if (const auto* object = v.getDynamicObject())
    {
        juce::StringArray names;
        for (const auto& p : object->getProperties())
            names.add (p.name.toString());
        names.sort (false);
        juce::String out = "{";
        for (const auto& n : names)
            out += juce::JSON::toString (n) + ":" + canonical (object->getProperty (juce::Identifier (n))) + ",";
        return out + "}";
    }
    if (const auto* array = v.getArray())
    {
        juce::String out = "[";
        for (const auto& item : *array)
            out += canonical (item) + ",";
        return out + "]";
    }
    return juce::JSON::toString (v, true);
}

// The content of an entry of a data table: what it is, without its names (`id`, `rank`, `category`), and, for a block, without its `name` either.
inline juce::String contentOf (const juce::var& entry, bool withName)
{
    auto copy = juce::JSON::parse (juce::JSON::toString (entry, true));
    if (auto* object = copy.getDynamicObject())
    {
        for (const char* gone : { "id", "rank", "category" })
            object->removeProperty (gone);
        if (! withName)
            object->removeProperty ("name");
    }
    return canonical (copy);
}

// --- The three kinds of block -------------------------------------------------------------------------------------------------------------------------------------

inline std::initializer_list<const char*> blockKeys (Kind k)
{
    static const std::initializer_list<const char*> voicing { "name", "indices" };
    static const std::initializer_list<const char*> strum { "name", "order", "offsetsMs", "velocity" };
    static const std::initializer_list<const char*> passing { "name", "steps", "degrees", "semitones", "quality", "chance" };
    return k == VoicingKind ? voicing : k == StrumKind ? strum : passing;
}

// A list of numbers padded with zeros to `size` (the lists of a strum may be shorter than 8).
inline juce::String paddedList (const juce::var& v, int size)
{
    juce::String out;
    const auto* a = v.getArray();
    for (int i = 0; i < size; ++i)
        out += juce::String (a != nullptr && i < a->size() ? (int) (*a)[i] : 0) + ",";
    return out;
}

// What a block says, as text to compare: for a block written inline (`block`, an object) or for an entry of the library.
inline juce::String signature (Kind kind, const juce::var& block)
{
    switch (kind)
    {
        case VoicingKind: return "v:" + canonical (block["indices"]);
        case StrumKind: return "s:" + block["order"].toString() + "|" + paddedList (block["offsetsMs"], kMaxVoices) + "|" + paddedList (block["velocity"], kMaxVoices);
        case PassingKind:
            return "p:" + juce::String (block.hasProperty ("steps") ? (int) block["steps"] : 1) + "|" + (block.hasProperty ("degrees") ? "d" + juce::String ((int) block["degrees"]) : "s" + juce::String ((int) block["semitones"]))
                   + "|" + block.getProperty ("quality", "auto").toString() + "|" + juce::String (block.hasProperty ("chance") ? (int) block["chance"] : 100);
    }
    return {};
}

// The entry of the library as a block written inline: `name` and the content, no id.
inline juce::var blockOf (Kind kind, const MusicData& music, const QualityTable& qualities, int index)
{
    auto* o = new juce::DynamicObject();
    switch (kind)
    {
        case VoicingKind:
        {
            o->setProperty ("name", juce::String::fromUTF8 (music.voicings.name[(size_t) index].c_str()));
            juce::Array<juce::var> indices;
            for (int i = 0; i < music.voicingShapes.count[(size_t) index]; ++i)
                indices.add ((int) music.voicingShapes.index[(size_t) index][(size_t) i]);
            o->setProperty ("indices", indices);
            break;
        }
        case StrumKind:
        {
            static const char* const orders[kNumStrumOrders] = { "up", "down", "alternate", "random" };
            o->setProperty ("name", juce::String::fromUTF8 (music.strums.name[(size_t) index].c_str()));
            o->setProperty ("order", orders[music.strumShapes.order[(size_t) index]]);
            juce::Array<juce::var> offsets, velocity;
            for (int i = 0; i < kMaxVoices; ++i)
            {
                offsets.add ((int) music.strumShapes.offsetMs[(size_t) index][(size_t) i]);
                velocity.add ((int) music.strumShapes.velocity[(size_t) index][(size_t) i]);
            }
            o->setProperty ("offsetsMs", offsets);
            o->setProperty ("velocity", velocity);
            break;
        }
        case PassingKind:
        {
            const auto& p = music.passingShapes;
            o->setProperty ("name", juce::String::fromUTF8 (music.passing.name[(size_t) index].c_str()));
            o->setProperty ("steps", p.steps[(size_t) index]);
            o->setProperty (p.mode[(size_t) index] == PassDegrees ? "degrees" : "semitones", p.amount[(size_t) index]);
            const int q = p.quality[(size_t) index];
            o->setProperty ("quality", q < 0 ? juce::String ("same") : q == 0 ? juce::String ("auto") : juce::String (qualities.items[(size_t) (q - 1)].id));
            o->setProperty ("chance", p.chance[(size_t) index]);
            break;
        }
    }
    return juce::var (o);
}

inline const DataNames& namesOf (Kind kind, const MusicData& music) { return kind == VoicingKind ? music.voicings : kind == StrumKind ? music.strums : music.passing; }

// The id of the table entry that says what `block` says, or "" if there is none.
inline juce::String idOfContent (Kind kind, const MusicData& music, const QualityTable& qualities, const juce::var& block)
{
    const auto wanted = signature (kind, block);
    const auto& names = namesOf (kind, music);
    for (int i = 0; i < names.size; ++i)
        if (signature (kind, blockOf (kind, music, qualities, i)) == wanted)
            return juce::String (names.id[(size_t) i]);
    return {};
}

// The block must be an object with only the keys its kind has, and say something valid; "" = fine, else why not.
inline juce::String checkBlock (Kind kind, const juce::var& block, const QualityTable& qualities)
{
    if (! music::isObj (block))
        return "it must be an object";
    for (const auto& p : block.getDynamicObject()->getProperties())
    {
        bool known = false;
        for (const char* k : blockKeys (kind))
            known = known || p.name.toString() == k;
        if (! known)
            return "unknown key '" + p.name.toString() + "'";
    }
    if (! block.hasProperty ("name") || ! block["name"].isString() || block["name"].toString().isEmpty())
        return "it needs a 'name'";
    auto entry = juce::JSON::parse (juce::JSON::toString (block, true));
    entry.getDynamicObject()->setProperty ("id", "block");
    juce::Array<juce::var> list;
    list.add (entry);
    const auto text = datafiles::tableText (kKindKeys[kind], list);
    juce::String why;
    const bool ok = kind == VoicingKind ? parseVoicings (text, &why).has_value() : kind == StrumKind ? parseStrums (text, &why).has_value()
                                                                                                    : parsePassing (text, qualities, &why).has_value();
    return ok ? juce::String() : (why.isEmpty() ? juce::String ("it is not valid") : why.fromFirstOccurrenceOf (": ", false, false));
}

// An id made of the block's name that nobody has: `name`, `name-2`...
inline juce::String freshId (const juce::String& name, const std::set<juce::String>& taken)
{
    juce::String slug;
    for (auto c : name.toLowerCase())
        slug += (juce::CharacterFunctions::isLetterOrDigit (c) && c < 128) ? juce::String::charToString (c) : juce::String ("-");
    while (slug.contains ("--"))
        slug = slug.replace ("--", "-");
    slug = slug.trimCharactersAtStart ("-").trimCharactersAtEnd ("-").substring (0, 40);
    if (slug.isEmpty())
        slug = "block";
    if (taken.count (slug) == 0)
        return slug;
    for (int n = 2; n < 1000; ++n)
        if (taken.count (slug + "-" + juce::String (n)) == 0)
            return slug + "-" + juce::String (n);
    return slug;
}


// A style entry of a table text whose voicing, strum or passing chord are written inside (the form of the data files and of the song files) as the entry the tables read:
// each block replaced by the id of the table entry that says the same. A block no entry says is an error (the factory styles are written from the factory tables).
inline juce::String withIds (const juce::String& tableText, const MusicData& music, const QualityTable& qualities, juce::String& error)
{
    auto root = juce::JSON::parse (tableText);
    auto listVar = root["styles"];
    auto* list = listVar.getArray();
    if (list == nullptr)
        return tableText;
    for (int i = 0; i < list->size(); ++i)
    {
        auto entry = (*list)[i];
        if (! music::isObj (entry))
            continue;
        for (const auto& [kind, key] : { std::pair<Kind, const char*> { VoicingKind, "voicing" }, { StrumKind, "strum" }, { PassingKind, "passing" } })
        {
            if (! entry.hasProperty (key) || ! music::isObj (entry[juce::Identifier (key)]))
                continue;
            const auto id = idOfContent (kind, music, qualities, entry[juce::Identifier (key)]);
            if (id.isEmpty())
                return error = entry["id"].toString() + ": its " + key + " is not one of the library's", juce::String();
            entry.getDynamicObject()->setProperty (juce::Identifier (key), id);
        }
    }
    root.getDynamicObject()->setProperty ("styles", listVar);
    return juce::JSON::toString (root, true);
}
} // namespace casal::blocks
