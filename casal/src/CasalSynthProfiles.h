#pragma once

// Synth profiles as data (E76.1, C134, docs/CASAL.md §7 bis): casal/data/synths/<id>.json, one flat file per synth, embedded by the build
// (casal_data.h, path "synths/<id>.json") plus the user's own in ~/Library/Application Support/Valongo Audio/Casal/Synths/ (a user file with
// the id of a factory one replaces it). There is no code for any particular synth: a profile says which pitch bend range the synth expects, how Slide
// glides and what up to three CC numbers mean in it. Every file is checked on its own; one that fails is discarded with its reason.
// Message thread only (allocates, I/O). The audio never sees a profile: `apply` just sets the atomics the engine already reads (`bendRange`, `slideMode`).
#include "CasalPattern.h"
#include "CasalSong.h" // kSlideNames: one reader of the slide names, the song's
#include "casal_data.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace casal::synth
{
inline constexpr int kMaxName = 32, kMaxCcName = 24, kMaxProfileCcs = 3, kDefaultRank = 1000;
inline constexpr int kMaxFileBytes = 64 * 1024;
inline constexpr int kProfileSchema = 1;

struct CcInfo
{
    int cc = 0;           // controller number, 0..127
    std::string name;     // what it is called in the CC lanes, 1..24 characters
    int neutral = 0;      // the resting value of the controller in this synth, 0..127
    bool operator== (const CcInfo& o) const { return cc == o.cc && name == o.name && neutral == o.neutral; }
};

struct Profile
{
    std::string id, name;
    int bendRange = 2;    // semitones, 1..24 (as Pitch bend range, C61)
    int slideMode = 0;    // 0 pitch bend, 1 portamento (as Slide mode, C70)
    std::vector<CcInfo> cc;
    int rank = kDefaultRank;
    bool user = false;    // from the user's folder (set by the loader, not part of the file)
};

struct Discard
{
    juce::String file; // the file name
    juce::String reason;
};

struct Table
{
    std::vector<Profile> profiles; // sorted: factory first, then the user's; each by rank, name and id
    std::vector<Discard> discarded;

    const Profile* find (const std::string& id) const
    {
        for (const auto& p : profiles)
            if (p.id == id)
                return &p;
        return nullptr;
    }
};

namespace detail
{
inline bool validText (const juce::String& text, int maxChars)
{
    if (text.isEmpty() || text.length() > maxChars)
        return false;
    for (auto c : text)
        if (c < 0x20 || c == 0x7f)
            return false;
    return true;
}

inline bool readInteger (const juce::var& value, int lo, int hi, int& out)
{
    if (! (value.isInt() || value.isInt64() || value.isDouble()))
        return false;
    const auto number = (double) value;
    if (! (number >= lo && number <= hi) || std::trunc (number) != number)
        return false;
    out = static_cast<int> (number);
    return true;
}

inline bool fail (juce::String* why, const juce::String& text)
{
    if (why != nullptr)
        *why = text;
    return false;
}

inline bool onlyKeys (const juce::var& v, std::initializer_list<const char*> allowed, const juce::String& where, juce::String* why)
{
    auto* object = v.getDynamicObject();
    if (object == nullptr)
        return fail (why, where + " is not an object");
    const auto& props = object->getProperties();
    for (int i = 0; i < props.size(); ++i)
    {
        bool known = false;
        for (const char* key : allowed)
            known = known || props.getName (i).toString() == key;
        if (! known)
            return fail (why, where + ": unknown key '" + props.getName (i).toString() + "'");
    }
    return true;
}
} // namespace detail

/** One profile from its parsed JSON. `fileId` = the file name without `.json`; the `id` must match it. nullopt = reject, with the reason in `why`. */
inline std::optional<Profile> parseProfile (const juce::var& v, const juce::String& fileId, juce::String* why = nullptr)
{
    using detail::fail;
    using detail::readInteger;
    if (! detail::onlyKeys (v, { "schema", "id", "name", "bendRange", "slideMode", "defaultCc", "rank" }, "profile", why))
        return std::nullopt;

    // Profiles authored before the version field describe the same data as schema 1.
    int schema = kProfileSchema;
    if (! readInteger (v.getProperty ("schema", kProfileSchema), kProfileSchema, kProfileSchema, schema))
        return fail (why, "'schema' must be " + juce::String (kProfileSchema)), std::nullopt;

    Profile p;

    const auto id = v["id"];
    if (! id.isString() || ! validSynthProfileId (id.toString().toStdString(), false))
        return fail (why, "'id' must be 1 to " + juce::String (kMaxSynthProfileId) + " characters of a-z, 0-9 and -"), std::nullopt;
    p.id = id.toString().toStdString();
    if (id.toString() != fileId)
        return fail (why, "the id '" + id.toString() + "' must be the file name (" + fileId + ".json)"), std::nullopt;

    if (! v["name"].isString() || ! detail::validText (v["name"].toString(), kMaxName))
        return fail (why, "'name' must be 1 to " + juce::String (kMaxName) + " characters of text"), std::nullopt;
    p.name = v["name"].toString().toStdString();

    if (! readInteger (v["bendRange"], 1, 24, p.bendRange))
        return fail (why, "'bendRange' must be a whole number from 1 to 24"), std::nullopt;

    const auto slide = v["slideMode"];
    p.slideMode = -1;
    for (int i = 0; i < 2 && slide.isString(); ++i)
        if (slide.toString() == kSlideNames[i])
            p.slideMode = i;
    if (p.slideMode < 0)
        return fail (why, "'slideMode' must be \"pitch-bend\" or \"portamento\""), std::nullopt;

    const auto* ccs = v["defaultCc"].getArray();
    if (ccs == nullptr || (int) ccs->size() > kMaxProfileCcs)
        return fail (why, "'defaultCc' must be a list of up to " + juce::String (kMaxProfileCcs) + " controllers"), std::nullopt;
    for (const auto& item : *ccs)
    {
        if (! detail::onlyKeys (item, { "cc", "name", "neutral" }, "defaultCc item", why))
            return std::nullopt;
        CcInfo c;
        if (! readInteger (item["cc"], 0, 127, c.cc))
            return fail (why, "'cc' must be a whole number from 0 to 127"), std::nullopt;
        if (! item["name"].isString() || ! detail::validText (item["name"].toString(), kMaxCcName))
            return fail (why, "a controller 'name' must be 1 to " + juce::String (kMaxCcName) + " characters of text"), std::nullopt;
        if (! readInteger (item["neutral"], 0, 127, c.neutral))
            return fail (why, "'neutral' must be a whole number from 0 to 127"), std::nullopt;
        c.name = item["name"].toString().toStdString();
        for (const auto& other : p.cc)
            if (other.cc == c.cc)
                return fail (why, "CC " + juce::String (c.cc) + " is listed twice"), std::nullopt;
        p.cc.push_back (std::move (c));
    }

    if (v.hasProperty ("rank") && ! readInteger (v["rank"], std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), p.rank))
        return fail (why, "'rank' must be a signed 32-bit integer"), std::nullopt;
    return p;
}

/** The embedded factory profiles (`synths/<id>.json`). One that does not parse is discarded with its reason (the tests check none is). */
inline Table factoryTable()
{
    Table t;
    for (const auto* f = data::kEmbedded; f->path != nullptr; ++f)
    {
        const juce::String path (f->path);
        if (! path.startsWith ("synths/"))
            continue;
        const auto name = path.fromFirstOccurrenceOf ("synths/", false, false);
        juce::var entry;
        juce::String why;
        if (const auto r = juce::JSON::parse (juce::String::fromUTF8 (f->text), entry); r.failed())
            t.discarded.push_back ({ name, "not valid JSON: " + r.getErrorMessage() });
        else if (auto p = parseProfile (entry, name.upToLastOccurrenceOf (".json", false, false), &why))
            t.profiles.push_back (std::move (*p));
        else
            t.discarded.push_back ({ name, why });
    }
    return t;
}

inline juce::File defaultDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support").getChildFile ("Valongo Audio").getChildFile ("Casal").getChildFile ("Synths");
}

/** The factory profiles plus the `*.json` files of `userDir` (it may not exist: then only the factory ones). A user profile with the id of a factory one
    replaces it; a file that does not pass is discarded with its reason and the rest load. */
inline Table loadTable (const juce::File& userDir)
{
    auto t = factoryTable();
    if (userDir.isDirectory())
    {
        auto files = userDir.findChildFiles (juce::File::findFiles, false, "*.json");
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() < b.getFileName(); });
        std::vector<juce::String> seen;
        for (const auto& file : files)
        {
            const auto name = file.getFileName();
            const auto discard = [&] (const juce::String& reason) { t.discarded.push_back ({ name, reason }); };
            if (file.getSize() > kMaxFileBytes)
            {
                discard ("the file is bigger than " + juce::String (kMaxFileBytes / 1024) + " KB");
                continue;
            }
            juce::var entry;
            if (const auto r = juce::JSON::parse (file.loadFileAsString(), entry); r.failed())
            {
                discard ("not valid JSON: " + r.getErrorMessage());
                continue;
            }
            juce::String why;
            auto p = parseProfile (entry, file.getFileNameWithoutExtension(), &why);
            if (! p)
            {
                discard (why);
                continue;
            }
            if (std::find (seen.begin(), seen.end(), juce::String (p->id)) != seen.end())
            {
                discard ("the id '" + juce::String (p->id) + "' is already defined by another file");
                continue;
            }
            seen.push_back (juce::String (p->id));
            p->user = true;
            t.profiles.erase (std::remove_if (t.profiles.begin(), t.profiles.end(), [&] (const Profile& f) { return f.id == p->id; }), t.profiles.end());
            t.profiles.push_back (std::move (*p));
        }
    }
    std::stable_sort (t.profiles.begin(), t.profiles.end(), [] (const Profile& a, const Profile& b)
    {
        return std::make_tuple (a.user, a.rank, a.name, a.id) < std::make_tuple (b.user, b.rank, b.name, b.id);
    });
    return t;
}

/** The controller of the profile with that number, or nullptr: what the CC lane menu names  and the neutral it sets on an undrawn lane. */
inline const CcInfo* findCc (const Profile& p, int cc)
{
    for (const auto& c : p.cc)
        if (c.cc == cc)
            return &c;
    return nullptr;
}

/** Picks a profile for the instance, as the Synth profile menu does (message thread). "" = Generic: only the id is cleared, nothing else is touched.
    A profile sets Pitch bend range and Slide mode exactly as if the user changed them, and only now (loading a song or a project never reapplies it).
    It assigns no CC lane (C83). An id that is not in the table is refused (false) and nothing changes. */
inline bool choose (PatternBank& bank, const Table& table, const std::string& id)
{
    if (id.empty())
    {
        bank.setSynthProfile ({});
        return true;
    }
    const auto* p = table.find (id);
    if (p == nullptr)
        return false;
    bank.setBendRange (p->bendRange);
    bank.setSlideMode (p->slideMode);
    bank.setSynthProfile (p->id);
    return true;
}

/** The last profile picked in any instance, which a new plugin instance starts with (a project's state still wins: it loads afterwards). */
inline juce::File lastChoiceFile() { return defaultDirectory().getSiblingFile ("LastSynthProfile.txt"); }

inline bool saveLastChoice (const juce::File& file, const std::string& id)
{
    return file.getParentDirectory().createDirectory() && file.replaceWithText (juce::String::fromUTF8 (id.c_str()));
}

/** Picks the saved profile as the menu would. No file, Generic, or an id the table no longer has: nothing changes. */
inline void applyLastChoice (PatternBank& bank, const Table& table, const juce::File& file)
{
    const auto id = file.loadFileAsString().trim().toStdString();
    if (! id.empty())
        choose (bank, table, id);
}

/** The profile the instance points at, or nullptr for Generic and for an id the table no longer has ("(missing)" in the selector). */
inline const Profile* active (const PatternBank& bank, const Table& table) { return table.find (bank.getSynthProfile()); }
} // namespace casal::synth
