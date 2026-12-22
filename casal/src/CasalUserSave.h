#pragma once

// Saving from the UI what only a JSON file could give before: the Chord lane of the active part as a progression and the part as a style.
// One file per entry in <user data folder>/<Table>/user/<id>.json, in the schema of casal/data/progressions and casal/data/styles. The file passes the same
// check as a file read by `userdata::load` (`userdata::checkEntry`) BEFORE it is written; a factory id is never overwritten and an id of the user's own
// asks first. Everything here runs on the message thread (I/O, allocation); the audio thread never sees a file, a name or a library being built.
#include "CasalNames.h"
#include "CasalScale.h"
#include "CasalUserData.h"

#include <algorithm>
#include <set>

namespace casal::usersave
{
inline constexpr int kMaxIdChars = 64;

/** "My Dm7 loop!" -> "my-dm7-loop": lower case letters and digits, one hyphen between words. "" if nothing is left. */
inline juce::String slugOf (const juce::String& name)
{
    juce::String slug;
    for (auto ch : name.toLowerCase())
        slug << ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ? juce::String::charToString (ch) : juce::String ("-"));
    while (slug.contains ("--"))
        slug = slug.replace ("--", "-");
    return slug.trimCharactersAtStart ("-").trimCharactersAtEnd ("-");
}

/** An id the files accept: a-z, 0-9 and single hyphens inside, 1 to kMaxIdChars characters. */
inline bool isLegalId (const juce::String& id)
{
    if (id.isEmpty() || id.length() > kMaxIdChars || id.startsWithChar ('-') || id.endsWithChar ('-') || id.contains ("--"))
        return false;
    for (auto ch : id)
        if (! ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-'))
            return false;
    return true;
}

/** The ids of the factory entries of a table: they are never overwritten. */
inline std::set<juce::String> factoryIds (const juce::String& table)
{
    std::set<juce::String> ids;
    for (const auto& v : datafiles::factoryEntries (table))
        ids.insert (v.getProperty ("id", {}).toString());
    return ids;
}

/** "user-" + the slug of the name (`fallback` if the name has no letters or digits), made different from every id in `taken` with -2, -3... Always legal. */
inline juce::String makeId (const juce::String& name, const juce::String& fallback, const std::set<juce::String>& taken)
{
    auto slug = slugOf (name).substring (0, 40).trimCharactersAtEnd ("-");
    if (slug.isEmpty())
        slug = fallback;
    const auto base = "user-" + slug;
    auto id = base;
    for (int n = 2; taken.count (id) > 0; ++n)
        id = base + "-" + juce::String (n);
    return id;
}

// ---- The entries -------------------------------------------------------------------------------------------------------------------------------

/** The Gate weights a saved style gets: 0 where the part has no hit; the others by their place in the bar, so X shapes the density when the style is reused. */
inline std::array<int, kMaxSteps> gateWeights (const Snapshot& s)
{
    std::array<int, kMaxSteps> w {};
    const int len = std::clamp (s.length[Gate], 1, kMaxSteps);
    for (int i = 0; i < len; ++i)
        w[(size_t) i] = s.steps[Gate][(size_t) i] == 0 ? 0 : (i % 4 == 0 ? 100 : (i % 2 == 0 ? 70 : 45));
    return w;
}

/** The Chord lane of a snapshot as a progression entry (id and name given; the rest as the files write it). */
inline juce::var progressionEntry (const Snapshot& snap, const QualityTable& qualities, const juce::String& id, const juce::String& name)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("id", id);
    obj->setProperty ("name", name);
    juce::Array<juce::var> tags;
    tags.add ("yours");
    obj->setProperty ("tags", tags);
    obj->setProperty ("scale", juce::String (scaleDef (snap.mode).name));
    obj->setProperty ("stepsPerChord", snap.stepsPerChord);

    juce::Array<juce::var> chords;
    for (int i = 0; i < snap.chordLength; ++i)
    {
        auto* c = new juce::DynamicObject();
        const int degree = snap.chordDegree[(size_t) i];
        if (isChromaticDegree (degree))
            c->setProperty ("chromatic", chromaticSemitones (degree));
        else
            c->setProperty ("degree", degree);
        const int q = snap.chordQuality[(size_t) i];
        c->setProperty ("quality", q > 0 && q <= qualities.size ? juce::String::fromUTF8 (qualities.items[(size_t) (q - 1)].id.c_str()) : juce::String ("auto"));
        if (snap.chordSteps[(size_t) i] > 0)
            c->setProperty ("steps", (int) snap.chordSteps[(size_t) i]);
        chords.add (juce::var (c));
    }
    obj->setProperty ("chords", chords);
    return juce::var (obj);
}

/** The part as a style entry: one variant with the visible lanes (the Gate with its weights), the way each lane walks, the voice and the rate. `snap` is what the part
    plays. The voicing, strum and passing chord are not written (a style that names none leaves the player's own). */
inline juce::var styleEntry (const Snapshot& snap, const juce::String& id, const juce::String& name, int partNumber)
{
    const int playAs = playAsOf (snap.voiceMode, snap.pitchMode[0]);
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("id", id);
    obj->setProperty ("name", name);
    obj->setProperty ("kind", juce::String (playAs == PlayChords ? "chords" : (playAs == PlayNotes ? "melody" : "arpeggio")));
    obj->setProperty ("energy", 3);
    obj->setProperty ("rate", juce::String (preset::kRates[std::clamp (snap.rate, 0, kNumRates - 1)]));
    obj->setProperty ("description", "Saved from part " + juce::String (partNumber));
    juce::Array<juce::var> tags;
    tags.add ("yours");
    obj->setProperty ("tags", tags);

    auto* variant = new juce::DynamicObject();
    variant->setProperty ("name", name);
    variant->setProperty ("voice", juce::String (preset::kVoices[std::clamp (snap.voiceMode, 0, kNumVoiceModes - 1)]));
    variant->setProperty ("pitchA", juce::String (preset::kPitchModes[std::clamp (snap.pitchMode[0], 0, kNumPitchModes - 1)]));
    variant->setProperty ("pitchB", juce::String (preset::kPitchModes[std::clamp (snap.pitchMode[1], 0, kNumPitchModes - 1)]));

    auto* lanes = new juce::DynamicObject();
    for (int l = 0; l < kLanes; ++l)
    {
        if (! isFixedLane (l) && ! snap.laneOn[(size_t) l])
            continue;
        const auto i = (size_t) l;
        auto* lane = new juce::DynamicObject();
        const int len = std::clamp (snap.length[i], 1, kMaxSteps);
        lane->setProperty ("length", len);
        juce::Array<juce::var> steps;
        for (int s = 0; s < len; ++s)
            steps.add ((int) snap.steps[i][(size_t) s]);
        lane->setProperty ("steps", steps);
        if (l == Gate)
        {
            const auto w = gateWeights (snap);
            juce::Array<juce::var> weights;
            for (int s = 0; s < len; ++s)
                weights.add (w[(size_t) s]);
            lane->setProperty ("weights", weights);
        }
        if (snap.direction[i] > 0 && snap.direction[i] < kNumDirections)
            lane->setProperty ("direction", juce::String (preset::kDirections[snap.direction[i]]));
        if (snap.rotation[i] != 0)
            lane->setProperty ("rotate", snap.rotation[i]);
        if (snap.rateShift[i] != 0 && canRateLane (l) && std::abs (snap.rateShift[i]) <= 2)
            lane->setProperty ("rate", juce::String (preset::kLaneRates[snap.rateShift[i] + 2]));
        lanes->setProperty (preset::kLaneKeys[l], juce::var (lane));
    }
    variant->setProperty ("lanes", juce::var (lanes));
    juce::Array<juce::var> variants;
    variants.add (juce::var (variant));
    obj->setProperty ("variants", variants);
    obj->setProperty ("voiceLeading", snap.voiceLeading);
    return juce::var (obj);
}

// ---- The file ----------------------------------------------------------------------------------------------------------------------------------

struct SaveResult
{
    enum class Status
    {
        saved,     // written
        exists,    // the id is already in the user's folder: ask, then call again with replace = true
        factoryId, // the id belongs to a factory entry: never overwritten
        invalid,   // it does not pass the check of the user data: not written, `reason` says why
        failed     // the folder or the file could not be written
    };
    Status status = Status::invalid;
    bool replaced = false;  // saved over a file of the user's own
    juce::File file;        // where it was written, or the file that already has the id
    juce::String reason;
    juce::var entry;        // as written, with `category` (the folder name, as `load` sets it)
};

/** The file of the user's folder that defines `id` in `table`, wherever it is under the table's folder; a missing file if none. */
inline juce::File findUserFile (const juce::File& dir, const juce::String& table, const juce::String& id)
{
    auto files = dir.getChildFile (userdata::folderOf (table)).findChildFiles (juce::File::findFiles, true, userdata::filePattern (table));
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFullPathName() < b.getFullPathName(); });
    for (const auto& f : files)
        if (f.getSize() <= userdata::kMaxFileBytes && juce::JSON::parse (f).getProperty ("id", {}).toString() == id)
            return f;
    return {};
}

/** The library a new instance would have from `dir` (factory + the accepted files). */
inline std::shared_ptr<const Library> libraryOf (const juce::File& dir)
{
    const auto user = userdata::load (dir);
    const auto lib = user.custom.isEmpty() ? nullptr : buildLibrary (user.custom);
    return lib != nullptr ? lib : factoryLibrary();
}

/** Writes `entry` to <dir>/<Table>/user/<id>.json after the check of the user data. Never overwrites a factory id; an id that is already in the folder is only
    replaced with `replace` (then the file that has it is the one rewritten, wherever it is). Nothing is written unless the entry passes. */
inline SaveResult saveEntry (const juce::File& dir, const juce::String& table, juce::var entry, bool replace)
{
    SaveResult r;
    int t = -1;
    for (int i = 0; i < (int) (sizeof (library::kTables) / sizeof (library::kTables[0])); ++i)
        if (table == library::kTables[i].key)
            t = i;
    const auto id = entry.getProperty ("id", {}).toString();
    if (t < 0 || entry.getDynamicObject() == nullptr)
        return r.reason = "not an entry of a data table", r;
    if (! isLegalId (id))
        return r.reason = "'" + id + "' is not a legal id (a-z, 0-9 and single hyphens, up to " + juce::String (kMaxIdChars) + " characters)", r;
    if (factoryIds (table).count (id) > 0)
    {
        r.status = SaveResult::Status::factoryId;
        return r.reason = "'" + id + "' is a factory entry: factory entries are never overwritten, pick another name", r;
    }

    const auto existing = findUserFile (dir, table, id);
    if (existing.existsAsFile())
    {
        r.file = existing;
        if (! replace)
        {
            r.status = SaveResult::Status::exists;
            return r.reason = "'" + id + "' is already in your data folder", r;
        }
    }
    r.replaced = existing.existsAsFile();
    r.file = r.replaced ? existing : dir.getChildFile (userdata::folderOf (table)).getChildFile ("user").getChildFile (id + ".json");

    // The check of `load`: the entry as the file will have it (with the folder as its category), against the factory tables and the user's accepted files.
    entry = entry.clone();
    entry.getDynamicObject()->setProperty ("category", r.file.getParentDirectory().getFileName());
    juce::var checked = entry.clone();
    const auto lib = libraryOf (dir);
    std::shared_ptr<const Library> grown;
    if (juce::String why; table == "styles" && ! userdata::withBlocksOf (checked, *lib, grown, why))
        return r.status = SaveResult::Status::invalid, r.reason = why, r;
    if (const auto why = userdata::checkEntry (t, checked, grown != nullptr ? *grown : *lib); why.isNotEmpty())
        return r.status = SaveResult::Status::invalid, r.reason = why, r;

    auto written = entry.clone();
    written.getDynamicObject()->removeProperty ("category"); // the folder says it; `load` sets it again
    const auto text = juce::JSON::toString (written, false);
    if (text.getNumBytesAsUTF8() > (size_t) userdata::kMaxFileBytes)
        return r.status = SaveResult::Status::invalid, r.reason = "the file would be bigger than " + juce::String (userdata::kMaxFileBytes / 1024) + " KB", r;
    if (! r.file.getParentDirectory().createDirectory() || ! r.file.replaceWithText (text))
        return r.status = SaveResult::Status::failed, r.reason = "the file could not be written: " + r.file.getFullPathName(), r;

    r.status = SaveResult::Status::saved;
    r.entry = entry;
    return r;
}

/** The instance's library with the saved entry in it, or null if that cannot be done without risk (`why` says so). It is `current` plus the entry: every index the
    state already uses stays (a new entry goes to the end of its table; one that replaces a file of the user's takes the place of the old one), the parts are not
    touched. Null when the instance already carries that id from somewhere else (a song brought it) and the save did not replace a file of the user's, and when the
    tables do not build together. The caller swaps it in (`CasalProcessor::setLibrary`) on the message thread. */
inline std::shared_ptr<const Library> libraryAfterSave (const Library& current, const juce::String& table, const SaveResult& saved, juce::String* why = nullptr)
{
    const auto fail = [&] (const juce::String& message) -> std::shared_ptr<const Library> { if (why != nullptr) *why = message; return nullptr; };
    if (saved.status != SaveResult::Status::saved || saved.entry.getDynamicObject() == nullptr)
        return fail ("nothing was saved");

    // A style brings the blocks no table of the instance has, and names them all by id from here on.
    auto entry = saved.entry.clone();
    std::shared_ptr<const Library> grown;
    if (table == "styles")
    {
        juce::String reason;
        if (! userdata::withBlocksOf (entry, current, grown, reason))
            return fail (reason);
        if (const auto bad = userdata::checkEntry (5, entry, grown != nullptr ? *grown : current); bad.isNotEmpty())
            return fail (bad);
    }
    const Library& base = grown != nullptr ? *grown : current;

    juce::var data (new juce::DynamicObject());
    if (base.custom.isNotEmpty())
    {
        data = juce::JSON::parse (base.custom);
        if (data.getDynamicObject() == nullptr)
            return fail ("the library of this instance cannot be read");
    }
    juce::Array<juce::var> list;
    if (const auto* have = data.getProperty (juce::Identifier (table), {}).getArray())
        list = *have;

    const auto id = saved.entry.getProperty ("id", {}).toString();
    int at = -1;
    for (int i = 0; i < list.size(); ++i)
        if (list[i].getProperty ("id", {}).toString() == id)
            at = i;
    if (at >= 0 && ! saved.replaced)
        return fail ("this instance already carries another '" + id + "' (it came with a song)");
    if (at >= 0)
        list.set (at, entry);
    else
        list.add (entry);
    data.getDynamicObject()->setProperty (juce::Identifier (table), list);

    juce::String error;
    const auto lib = buildLibrary (juce::JSON::toString (data, true), &error);
    return lib != nullptr ? lib : fail (error);
}

/** `current` plus the entries of `table` ("styles" or "progressions") that are in the user's folder and not in it yet: files saved since the instance was
    created, or since the project was. Null when there is nothing to add. An id the instance already has keeps its entry, so nothing that plays changes, and the
    new ones go to the end of their table, so no index moves. A file that does not pass the check of the user data is left out. Message thread only. */
inline std::shared_ptr<const Library> libraryWithNewFiles (const Library& current, const juce::File& dir, const juce::String& table)
{
    const bool styles = table == "styles";
    if (! styles && table != "progressions")
        return nullptr;
    const int t = styles ? 5 : 4;
    const auto tableDir = dir.getChildFile (userdata::folderOf (table));
    if (! tableDir.isDirectory())
        return nullptr;
    auto files = tableDir.findChildFiles (juce::File::findFiles, true, userdata::filePattern (table));
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFullPathName() < b.getFullPathName(); });

    const Library* base = &current;
    std::shared_ptr<const Library> grown; // `current` plus the blocks of the styles accepted so far
    std::set<juce::String> seen;
    juce::Array<juce::var> added;
    for (const auto& file : files)
    {
        if (file.getSize() > userdata::kMaxFileBytes)
            continue;
        auto entry = juce::JSON::parse (file);
        const auto id = entry.getProperty ("id", {}).toString();
        const auto& names = styles ? current.styles.names : current.progressions.names;
        if (entry.getDynamicObject() == nullptr || id.isEmpty() || seen.count (id) > 0 || names.indexOf (id.toStdString()) >= 0)
            continue;
        const auto parent = file.getParentDirectory();
        entry.getDynamicObject()->setProperty ("category", parent == tableDir ? juce::String ("custom") : parent.getFileName());

        std::shared_ptr<const Library> withBlocks;
        if (juce::String why; styles && ! userdata::withBlocksOf (entry, *base, withBlocks, why))
            continue;
        if (userdata::checkEntry (t, entry, withBlocks != nullptr ? *withBlocks : *base).isNotEmpty())
            continue;
        if (withBlocks != nullptr)
        {
            grown = withBlocks;
            base = grown.get();
        }
        seen.insert (id);
        added.add (entry);
    }
    if (added.isEmpty())
        return nullptr;

    juce::var data (new juce::DynamicObject());
    if (base->custom.isNotEmpty())
        data = juce::JSON::parse (base->custom);
    if (data.getDynamicObject() == nullptr)
        return nullptr;
    juce::Array<juce::var> list;
    if (const auto* have = data.getProperty (juce::Identifier (table), {}).getArray())
        list = *have;
    list.addArray (added);
    data.getDynamicObject()->setProperty (juce::Identifier (table), list);
    return buildLibrary (juce::JSON::toString (data, true));
}
} // namespace casal::usersave
