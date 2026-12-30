#pragma once

// The song file with tracks: parts common to every instance and one track per instance.
//   { "format": "casal-song", "version": 1, "qualities": [...], "progressions": [...],   (no "data": the blocks are written inside whoever uses them, C87)
//     "key":    { "root": "C", "scale": "Major" },                      (optional: the key of every part that does not say its own)
//     "parts":  [ { "name": "Verse", "bars": 8, "key": { "root": "G", "scale": "Major" }, "chord": { ...as in a pattern... } }, ... up to 32 ],
//     "tracks": [ { "name": "Bass", "ownHarmony": false, "active": 1, "settings": { "advance", "slide" }, "voiceLock": { "pitchA", "voice" } (optional, C101), "styles": [...], "patterns": [ {...a pattern... },... up to 32 ] },... up to 16 ] }
// A part's `bars` (1-64, optional; E61.7, C120) is how long it lasts in Song mode; without it, its natural length (the chord lane). The part
// names, the key and the chord lanes of the parts are common to the tracks, the key to all of them and the chords to those that do not
// keep their own harmony (`ownHarmony`). A part's `key` is a modulation: the part changes key. Without `key` anywhere the patterns keep
// the `root` and `scale` they wrote. A file with a
// top-level `patterns` and no `tracks` is a song of one track called "Track 1" (the shorthand a chat or a hand-written file may use).
// Every instance of Casal is one track: Save re-reads the file, rewrites only its own track and the common part it changed, and writes the
// file atomically (the last instance to save wins). Message thread only (allocates).
#include "CasalPreset.h"

#include <functional>
#include <map>
#include <set>

namespace casal
{
inline constexpr int kMaxTracks = 16;
inline constexpr int kMaxSongUse = 24; // the length of the `use` tag of a song

struct SongKey
{
    int root = 0, mode = 0;
    bool operator== (const SongKey& o) const { return root == o.root && mode == o.mode; }
};

struct SongTrack
{
    std::string name;
    bool ownHarmony = false;
    bool hasSettings = false; // the track says how it is played (`settings`); when it does, loading it sets those on the instance too
    BankSnapshot bank; // the patterns as the track wrote them (the chord lanes of the parts are NOT applied here: see instanceBank)
};

struct LoadedSong
{
    std::vector<SongTrack> tracks;
    std::array<std::string, kPatterns> partNames;
    // kPatterns entries, on the heap: 32 Snapshots are 120 KB, too much for a LoadedSong on a Windows thread's stack.
    std::vector<std::optional<Snapshot>> partChords = std::vector<std::optional<Snapshot>> ((size_t) kPatterns); // only the chord fields count
    std::array<std::vector<std::string>, kPatterns> partAlternatives; // ids of progressions the song proposes for each part
    std::array<std::optional<SongKey>, kPatterns> partKeys;    // the key of each part: its own, else the song's; none = the patterns' own
    std::array<int, kPatterns> partBars {};                    // the bars of each part in Song mode, 0 = its natural length
    int bpm = 0, energy = 0;                                   // information the song says about itself (0 = not given): never changes the host's tempo
    std::string use;                                           // what it is for ("live", "dance"...), empty = not given
    std::shared_ptr<const Library> library;
    juce::var root;                                            // the file as read: the base of the next save of a song that has no file yet

    int trackIndex (const std::string& name) const
    {
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].name == name)
                return (int) i;
        return -1;
    }
    // The track an instance takes when it loads this song: the one named like the track it plays, else the first.
    int trackFor (const std::string& name) const { return std::max (0, trackIndex (name)); }
};

// What identifies the chord lane of a pattern (harmonization, shape, steps per chord, length and every cell), to see whether it changed.
inline std::string chordKey (const Snapshot& s)
{
    std::string k = std::to_string (s.harmonize) + "," + std::to_string (s.shape) + "," + std::to_string (s.stepsPerChord) + "," + std::to_string (s.chordLength);
    for (int i = 0; i < kMaxChords; ++i)
        k += "," + std::to_string (s.chordDegree[(size_t) i]) + "." + std::to_string (s.chordQuality[(size_t) i]) + "." + std::to_string (s.chordSteps[(size_t) i]);
    return k;
}

// The key of a pattern as a string, to see whether it changed.
inline std::string keyKey (const Snapshot& s) { return std::to_string (s.root) + "," + std::to_string (s.mode); }

inline void copyChord (Snapshot& to, const Snapshot& from)
{
    to.harmonize = from.harmonize;
    to.shape = from.shape;
    to.stepsPerChord = from.stepsPerChord;
    to.chordLength = from.chordLength;
    to.chordDegree = from.chordDegree;
    to.chordQuality = from.chordQuality;
    to.chordSteps = from.chordSteps;
}

// *Clear* of a part: everything goes but, in an instance of a song, the part's key and, without Own harmony, its chords: they are
// the song's, and with the Link emptying them would empty them in every track.
inline Snapshot clearedPart (const Snapshot& had, const SongLink& link)
{
    auto s = Pattern::emptySnapshot();
    if (! link.track.empty())
    {
        s.root = had.root;
        s.mode = had.mode;
        if (! link.ownHarmony)
            copyChord (s, had);
    }
    return s;
}

// What one instance plays: the track's patterns with the common chord lanes of the parts (unless the track keeps its own) and the part names.
inline BankSnapshot instanceBank (const LoadedSong& song, int track)
{
    auto b = song.tracks[(size_t) std::clamp (track, 0, (int) song.tracks.size() - 1)].bank;
    const bool own = song.tracks[(size_t) std::clamp (track, 0, (int) song.tracks.size() - 1)].ownHarmony;
    for (int i = 0; i < kPatterns; ++i)
    {
        if (! own && song.partChords[(size_t) i])
            copyChord (b.patterns[(size_t) i], *song.partChords[(size_t) i]);
        if (song.partKeys[(size_t) i])
        {
            b.patterns[(size_t) i].root = song.partKeys[(size_t) i]->root;
            b.patterns[(size_t) i].mode = song.partKeys[(size_t) i]->mode;
        }
        if (! song.partNames[(size_t) i].empty())
            b.names[(size_t) i] = song.partNames[(size_t) i];
        b.bars[(size_t) i] = song.partBars[(size_t) i]; // the song's, common to every track
    }
    return b;
}

// What a song says about itself for the Presets window: the same fields as Trado's song dialog. The genre is the first tag.
struct SongInfo
{
    std::string name, description, use;
    std::vector<std::string> tags;
    int bpm = 0, energy = 0;
};

inline SongInfo songInfoOf (const juce::var& root)
{
    SongInfo i;
    if (! preset::isJsonObject (root))
        return i;
    i.name = root["name"].toString().toStdString();
    i.description = root["description"].toString().toStdString();
    i.use = root["use"].toString().toStdString();
    i.bpm = (int) root["bpm"];
    i.energy = (int) root["energy"];
    if (const auto* tags = root["tags"].getArray())
        for (const auto& t : *tags)
            i.tags.push_back (t.toString().toStdString());
    return i;
}

// What a song says about itself besides its name, as the project keeps it (SongLink::header): "" if it says nothing, or too much.
inline const char* const kSongHeaderKeys[] = { "description", "use", "bpm", "energy", "tags", "key" };
inline std::string songHeaderOf (const juce::var& root)
{
    if (! preset::isJsonObject (root))
        return {};
    juce::var header (new juce::DynamicObject());
    for (const auto* k : kSongHeaderKeys)
        if (root.hasProperty (k))
            header.getDynamicObject()->setProperty (k, root[k]);
    if (header.getDynamicObject()->getProperties().isEmpty())
        return {};
    auto text = juce::JSON::toString (header, true).toStdString();
    return text.size() <= (size_t) kMaxSongHeader ? text : std::string();
}

// The root of a song of which only what the project kept is left (a project reopened with a song that has no file): what the writer
// starts from. It has no tracks and no parts.
inline juce::var songRootNamed (const std::string& name, const std::string& header = {})
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", kPresetFormat);
    o->setProperty ("version", kPresetVersion);
    if (! name.empty())
        o->setProperty ("name", juce::String::fromUTF8 (name.c_str()));
    const auto kept = juce::JSON::parse (juce::String::fromUTF8 (header.c_str()));
    for (const auto* k : kSongHeaderKeys)
        if (kept.hasProperty (k))
            o->setProperty (k, kept[k]);
    return juce::var (o);
}

// "" if the fields are what readSongFile accepts, else why not.
inline juce::String validateSongInfo (const SongInfo& i)
{
    if (i.bpm != 0 && (i.bpm < 30 || i.bpm > 300))
        return "The tempo must be from 30 to 300 bpm (or empty).";
    if ((int) i.use.size() > kMaxSongUse)
        return "The use must be one word of up to " + juce::String (kMaxSongUse) + " characters.";
    if (i.energy < 0 || i.energy > 5)
        return "The energy goes from 1 to 5.";
    return {};
}

// Writes the fields into the root of a song (an empty one is removed, so the file stays as small as it was). `root` must be a JSON object.
inline void applySongInfo (juce::var& root, const SongInfo& i)
{
    auto* o = root.getDynamicObject();
    if (o == nullptr)
        return;
    const auto set = [&] (const char* key, const juce::var& v, bool keep) { if (keep) o->setProperty (key, v); else o->removeProperty (key); };
    set ("name", juce::String::fromUTF8 (i.name.c_str()), ! i.name.empty());
    set ("description", juce::String::fromUTF8 (i.description.c_str()), ! i.description.empty());
    set ("use", juce::String::fromUTF8 (i.use.c_str()), ! i.use.empty());
    set ("bpm", i.bpm, i.bpm > 0);
    set ("energy", i.energy, i.energy > 0);
    juce::Array<juce::var> tags;
    for (const auto& t : i.tags)
        tags.add (juce::String::fromUTF8 (t.c_str()));
    set ("tags", tags, ! tags.isEmpty());
}

// What changes the MIDI a track generates, besides its patterns: the advance mode and how Slide glides (pitch bend with its range, or
// portamento with its time). A song carries them so that it loads and generates the same MIDI. Nothing about the instrument or the
// performance: not the Sync, the Track offset, the MIDI input nor the recall of parts. Names are the ones of the Settings window.
inline const char* const kAdvanceNames[kNumAdvModes] = { "clock", "midi-notes", "reset-notes" };
inline const char* const kSlideNames[2] = { "pitch-bend", "portamento" };

inline juce::var settingsToVar (const BankSnapshot& b)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("advance", kAdvanceNames[b.advMode]);
    auto* slide = new juce::DynamicObject();
    slide->setProperty ("mode", kSlideNames[b.slideMode]);
    slide->setProperty ("bendRange", b.bendRange);
    slide->setProperty ("portamento", b.portaTime);
    o->setProperty ("slide", juce::var (slide));
    return juce::var (o);
}

// Reads `settings` into the bank (what is absent keeps its default); false with the reason in `r.error`.
inline bool readSettings (preset::Reader& r, const juce::var& v, BankSnapshot& b, const juce::String& where)
{
    if (! preset::isJsonObject (v))
        return r.fail (where + ": 'settings' must be an object");
    if (! r.onlyKeys (v, preset::keys::settings, where + " settings"))
        return false;
    if (! r.nameProp (v, "advance", kAdvanceNames, kNumAdvModes, b.advMode, where + " settings"))
        return false;
    if (v.hasProperty ("slide"))
    {
        int mode = b.slideMode;
        if (! preset::isJsonObject (v["slide"]) || ! r.onlyKeys (v["slide"], preset::keys::slide, where + " slide") || ! r.nameProp (v["slide"], "mode", kSlideNames, 2, mode, where + " slide")
            || ! r.intProp (v["slide"], "bendRange", 1, 24, b.bendRange, where + " slide") || ! r.intProp (v["slide"], "portamento", 0, 127, b.portaTime, where + " slide"))
            return r.fail (r.error.isEmpty() ? where + ": 'slide' must be an object" : r.error);
        b.slideMode = mode;
    }
    return true;
}

inline std::optional<LoadedSong> readSongFile (const juce::String& text, juce::String* error = nullptr)
{
    const auto fileRoot = juce::JSON::parse (text); // what the next save merges into
    const auto reject = [&] (const juce::String& why) -> std::optional<LoadedSong> { if (error != nullptr) *error = why; return std::nullopt; };
    if (! preset::isJsonObject (fileRoot))
        return reject ("This is not a JSON object");
    if (! hasSongFileHeader (fileRoot))
        return reject (juce::String ("Not a ") + kPresetFormat + " file of version " + juce::String (kPresetVersion));

    // The file carries what it uses: the library is the factory one plus the blocks, styles, qualities and progressions of the file, and the reader works on the
    // file with ids (a recipe names one of ITS TRACK's styles and nothing else).
    juce::String why;
    const auto prepared = blocks::prepare (fileRoot);
    if (prepared.library == nullptr)
        return reject (prepared.error);
    const auto lib = prepared.library;
    const auto& root = prepared.root; // the reader reads this one

    const auto sources = lib->sources(); // the reader keeps a pointer to it
    preset::Reader r { lib->qualities, lib->music, {}, &lib->styles, &sources };
    if (! r.onlyKeys (fileRoot, preset::keys::song, "The song"))
        return reject (r.error);
    LoadedSong song;
    song.library = lib;
    song.root = fileRoot;
    if (! r.intProp (root, "bpm", 30, 300, song.bpm, "The song") || ! r.intProp (root, "energy", 1, 5, song.energy, "The song"))
        return reject (r.error);
    if (root.hasProperty ("use"))
    {
        song.use = root["use"].toString().toStdString();
        if (! root["use"].isString() || song.use.empty() || (int) root["use"].toString().length() > kMaxSongUse)
            return reject ("The song: 'use' must be text of 1 to " + juce::String (kMaxSongUse) + " characters");
    }

    const bool hasTracks = root.hasProperty ("tracks");
    if (hasTracks == root.hasProperty ("patterns"))
        return reject (hasTracks ? "A song has either 'tracks' or 'patterns', not both" : "A song needs 'tracks' (or 'patterns' for a song of one track)");

    if (! hasTracks)
    {
        // A bank is 40 KB: on the heap (see newBankSnapshot), and straight into the song's track.
        const std::unique_ptr<std::optional<BankSnapshot>> bank (new std::optional<BankSnapshot> (
            readPresetVar (root, lib->qualities, &why, lib->music, lib->styles, lib->sources())));
        if (! *bank)
            return reject (why);
        auto& only = song.tracks.emplace_back();
        only.name = "Track 1";
        only.bank = **bank;
    }
    else
    {
        const auto* tracks = root["tracks"].getArray();
        if (tracks == nullptr || tracks->isEmpty() || tracks->size() > kMaxTracks)
            return reject ("'tracks' must be a list of 1 to " + juce::String (kMaxTracks) + " tracks");
        for (int t = 0; t < tracks->size(); ++t)
        {
            const auto& v = (*tracks)[t];
            const auto where = "Track " + juce::String (t + 1);
            if (! preset::isJsonObject (v))
                return reject (where + " must be an object");
            if (! r.onlyKeys (v, preset::keys::track, where))
                return reject (r.error);
            const auto trackOwner = std::make_unique<SongTrack>();
            SongTrack& track = *trackOwner;
            track.name = v["name"].toString().toStdString();
            if (! v["name"].isString() || track.name.empty() || ! validPartName (track.name))
                return reject (where + ": 'name' must be text of 1 to " + juce::String (kMaxPartName) + " characters");
            if (song.trackIndex (track.name) >= 0)
                return reject (where + ": the name '" + v["name"].toString() + "' is used twice");
            if (v.hasProperty ("ownHarmony"))
            {
                if (! v["ownHarmony"].isBool())
                    return reject (where + ": 'ownHarmony' must be true or false");
                track.ownHarmony = (bool) v["ownHarmony"];
            }
            int active = 1;
            if (! r.intProp (v, "active", 1, kPatterns, active, where))
                return reject (r.error);
            track.bank.active = active - 1;
            if (v.hasProperty ("settings"))
            {
                if (! readSettings (r, v["settings"], track.bank, where))
                    return reject (r.error);
                track.hasSettings = true;
            }
            if (! readPatternList (r, v["patterns"], track.bank, where + " pattern "))
                return reject (r.error);
            if (v.hasProperty ("voiceLock"))
            {
                // Written as the two things of a pattern it holds, so it is read (and checked) like one.
                const auto lock = v["voiceLock"];
                const auto at = where + " voiceLock";
                if (! preset::isJsonObject (lock) || ! lock.hasProperty ("pitchA") || ! lock.hasProperty ("voice"))
                    return reject (at + " must be an object with 'pitchA' and 'voice'");
                if (! r.onlyKeys (lock, preset::keys::voiceLock, at))
                    return reject (r.error);
                auto held = Pattern::emptySnapshot();
                if (! r.pattern (lock, held, at))
                    return reject (r.error);
                track.bank.voiceLock = VoiceLock::of (held);
                track.bank.voiceLock.on = true;
            }
            if (! track.bank.valid())
                return reject (where + " does not make a valid bank");
            song.tracks.push_back (std::move (track));
        }
    }

    const auto readKey = [&] (const juce::var& v, const juce::String& where, std::optional<SongKey>& out) -> bool
    {
        if (! preset::isJsonObject (v))
            return r.fail (where + ": 'key' must be an object with 'root' and 'scale'");
        if (! r.onlyKeys (v, preset::keys::songKey, where + " key"))
            return false;
        SongKey k;
        if (! r.nameProp (v, "root", preset::kRoots, 12, k.root, where + " key") || ! r.nameProp (v, "scale", preset::kScales().data(), kNumModes, k.mode, where + " key"))
            return false;
        if (! v.hasProperty ("root") || ! v.hasProperty ("scale"))
            return r.fail (where + ": 'key' needs both 'root' and 'scale'");
        out = k;
        return true;
    };
    std::optional<SongKey> songKey;
    if (root.hasProperty ("key") && ! readKey (root["key"], "Song", songKey))
        return reject (r.error);
    for (auto& k : song.partKeys)
        k = songKey;

    if (root.hasProperty ("parts"))
    {
        const auto* parts = root["parts"].getArray();
        if (parts == nullptr || parts->size() > kPatterns)
            return reject ("'parts' must be a list of up to " + juce::String (kPatterns) + " parts");
        for (int i = 0; i < parts->size(); ++i)
        {
            const auto& v = (*parts)[i];
            const auto where = "Part " + juce::String (i + 1);
            if (! preset::isJsonObject (v))
                return reject (where + " must be an object");
            if (! r.onlyKeys (v, preset::keys::part, where))
                return reject (r.error);
            if (v.hasProperty ("name"))
            {
                const auto name = v["name"].toString().toStdString();
                if (! v["name"].isString() || ! validPartName (name))
                    return reject (where + ": 'name' must be text of up to " + juce::String (kMaxPartName) + " characters");
                song.partNames[(size_t) i] = name;
            }
            if (! r.intProp (v, "bars", 1, 64, song.partBars[(size_t) i], where))
                return reject (r.error);
            if (v.hasProperty ("alternatives"))
            {
                const auto* alt = v["alternatives"].getArray();
                if (alt == nullptr || alt->size() > music::kMaxTags)
                    return reject (where + ": 'alternatives' must be a list of up to " + juce::String (music::kMaxTags) + " progression ids");
                for (const auto& a : *alt)
                {
                    if (! a.isString() || a.toString().isEmpty())
                        return reject (where + ": every alternative must be a progression id");
                    if (lib->progressions.names.indexOf (a.toString().toStdString()) < 0)
                        return reject (where + ": unknown progression '" + a.toString() + "' in 'alternatives'");
                    song.partAlternatives[(size_t) i].push_back (a.toString().toStdString());
                }
            }
            if (v.hasProperty ("key") && ! readKey (v["key"], where, song.partKeys[(size_t) i]))
                return reject (r.error);
            if (v.hasProperty ("chord"))
            {
                auto* holder = new juce::DynamicObject();
                holder->setProperty ("chord", v["chord"]);
                auto s = Pattern::emptySnapshot();
                if (! r.pattern (juce::var (holder), s, where))
                    return reject (r.error);
                song.partChords[(size_t) i] = s;
            }
        }
    }
    // The names a track wrote on its own patterns (the shorthand) count when the parts say nothing.
    for (int i = 0; i < kPatterns; ++i)
        if (song.partNames[(size_t) i].empty())
            for (const auto& t : song.tracks)
                if (song.partNames[(size_t) i].empty())
                    song.partNames[(size_t) i] = t.bank.names[(size_t) i];
    return song;
}

// The file with this instance's track saved into it. `base` is the file as it is now on disk (or, for a song that has no file yet, the one
// that was imported; void = a new song). Only this track is rewritten (the other tracks, the `data` of the library apart, stay as they
// are), the part names this instance has are written, and the chord lane of a part is written when this instance changed it since it
// last synced (`synced`: the chordKey of each part then) or the file has none; with `ownHarmony` the chords stay in the track's patterns. The key
// of a part (`syncedKeys`: the keyKey then) follows the same rule, and only parts in use (named or with a note) get common data written.
// `renameFrom`: the track had this name in the file and takes `trackName` now (its entry is replaced, not duplicated).
inline juce::String writeSongFile (const juce::var& base, const std::string& trackName, bool ownHarmony, const BankSnapshot& bank, const Library& lib,
                                   const std::array<std::string, kPatterns>& synced, const std::array<std::string, kPatterns>& syncedKeys,
                                   const std::string& renameFrom = {})
{
    juce::var root = preset::isJsonObject (base) && base["format"].toString() == kPresetFormat ? juce::JSON::parse (juce::JSON::toString (base, true)) : juce::var();
    if (! preset::isJsonObject (root))
    {
        auto* o = new juce::DynamicObject();
        root = juce::var (o);
    }
    auto* obj = root.getDynamicObject();
    obj->setProperty ("format", kPresetFormat);
    obj->setProperty ("version", kPresetVersion);
    obj->removeProperty ("active");
    // A base without tracks (a new song, or only the header a project kept) has no parts that follow its key: each part writes its own.
    const bool songHasKey = root.hasProperty ("key") && (root.hasProperty ("tracks") || root.hasProperty ("patterns"));

    // A song of one track written as `patterns` becomes a list of tracks (its names move to the parts).
    juce::Array<juce::var> tracks;
    juce::Array<juce::var> parts;
    if (const auto* old = root["parts"].getArray())
        for (const auto& p : *old)
            parts.add (preset::isJsonObject (p) ? p : juce::var (new juce::DynamicObject()));
    if (const auto* old = root["tracks"].getArray())
        tracks = *old;
    else if (const auto* patterns = root["patterns"].getArray())
    {
        auto* t = new juce::DynamicObject();
        t->setProperty ("name", "Track 1");
        juce::Array<juce::var> copy;
        for (int i = 0; i < patterns->size(); ++i)
        {
            auto p = (*patterns)[i];
            if (preset::isJsonObject (p) && p.hasProperty ("name"))
            {
                while (parts.size() <= i)
                    parts.add (juce::var (new juce::DynamicObject()));
                if (! parts[i].hasProperty ("name"))
                    parts.getReference (i).getDynamicObject()->setProperty ("name", p["name"]);
                p.getDynamicObject()->removeProperty ("name");
            }
            copy.add (p);
        }
        t->setProperty ("patterns", copy);
        tracks.add (juce::var (t));
        obj->removeProperty ("patterns");
    }

    // Part names, keys and common chords. A part that is not in use (no name, no note) gets nothing written.
    const auto hasNote = [&] (int i)
    {
        const auto& s = bank.patterns[(size_t) i];
        for (int k = 0; k < kMaxSteps; ++k)
            if (s.steps[Gate][(size_t) k] != 0)
                return true;
        return false;
    };
    for (int i = 0; i < kPatterns; ++i)
    {
        const bool named = ! bank.names[(size_t) i].empty();
        const bool used = named || hasNote (i);
        const auto patternVar = preset::patternToVar (bank.patterns[(size_t) i], lib.qualities, lib.music);
        while (parts.size() <= i)
            parts.add (juce::var (new juce::DynamicObject()));
        auto* part = parts.getReference (i).getDynamicObject();
        if (named)
            part->setProperty ("name", juce::String::fromUTF8 (bank.names[(size_t) i].c_str()));
        if (bank.bars[(size_t) i] >= 1 && bank.bars[(size_t) i] <= 64) // the bars in Song mode; none = the natural length
            part->setProperty ("bars", bank.bars[(size_t) i]);
        else
            part->removeProperty ("bars");
        if (! used)
            continue;
        if (! ownHarmony && (! part->hasProperty ("chord") || chordKey (bank.patterns[(size_t) i]) != synced[(size_t) i]))
            part->setProperty ("chord", patternVar["chord"]);
        if ((! part->hasProperty ("key") && ! songHasKey) || keyKey (bank.patterns[(size_t) i]) != syncedKeys[(size_t) i])
        {
            auto* key = new juce::DynamicObject();
            key->setProperty ("root", preset::kRoots[bank.patterns[(size_t) i].root]);
            key->setProperty ("scale", scaleDef (bank.patterns[(size_t) i].mode).name);
            part->setProperty ("key", juce::var (key));
        }
    }
    while (! parts.isEmpty() && parts.getLast().getDynamicObject()->getProperties().isEmpty())
        parts.removeLast(); // no empty tail
    obj->setProperty ("parts", parts);

    // This instance's track.
    auto* mine = new juce::DynamicObject();
    mine->setProperty ("name", juce::String::fromUTF8 (trackName.c_str()));
    if (ownHarmony)
        mine->setProperty ("ownHarmony", true);
    mine->setProperty ("active", bank.active + 1);
    mine->setProperty ("settings", settingsToVar (bank));
    // The song is portable: the styles this track's recipes name are written with the track (the ones the file already had for it stay as they are, under the id the
    // file gave them; the others are copied from the library), the custom chord qualities its chords use go to the root, and every voicing, strum and passing chord is written
    // inside the voice that uses it.
    std::map<std::string, std::string> inverse; // the id a style has in the library -> the id the file gave it
    if (const auto before = blocks::prepare (root); before.library != nullptr)
        if (const auto found = before.styleIds.find (trackName); found != before.styleIds.end())
            for (const auto& [fileId, libraryId] : found->second)
                inverse[libraryId] = fileId;
    juce::Array<juce::var> trackStyles;
    std::set<std::string> haveStyles;
    for (int t = 0; t < tracks.size(); ++t)
        if (tracks[t]["name"].toString().toStdString() == (renameFrom.empty() ? trackName : renameFrom) || tracks[t]["name"].toString().toStdString() == trackName)
            if (const auto* kept = tracks[t]["styles"].getArray())
                for (const auto& style : *kept)
                {
                    trackStyles.add (style);
                    haveStyles.insert (style["id"].toString().toStdString());
                }
    std::set<std::string> usedQualities;
    const auto useQuality = [&] (const juce::String& id) { if (id.isNotEmpty() && id != "auto") usedQualities.insert (id.toStdString()); };
    juce::Array<juce::var> patterns;
    for (int i = 0; i < kPatterns; ++i)
    {
        auto p = preset::patternToVar (bank.patterns[(size_t) i], lib.qualities, lib.music, {}, bank.recipes[(size_t) i]);
        if (bank.recipes[(size_t) i].has())
        {
            const auto& libraryId = bank.recipes[(size_t) i].style;
            const auto fileId = inverse.count (libraryId) > 0 ? inverse[libraryId] : libraryId;
            p["recipe"].getDynamicObject()->setProperty ("style", juce::String::fromUTF8 (fileId.c_str()));
            if (haveStyles.insert (fileId).second)
                if (const auto style = blocks::styleForFile (lib, juce::String::fromUTF8 (libraryId.c_str()), juce::String::fromUTF8 (fileId.c_str())); ! style.isVoid())
                    trackStyles.add (style);
        }
        if (! ownHarmony)
            p.getDynamicObject()->removeProperty ("chord"); // the part's lane is the common one
        useQuality (p["chord"]["shape"].toString());
        if (const auto* cells = p["chord"]["cells"].getArray())
            for (const auto& c : *cells)
                useQuality (c["quality"].toString());
        if (p["voice"]["passing"].isString() && p["voice"]["passing"].toString() != "none")
            if (const int at = lib.music.passing.indexOf (p["voice"]["passing"].toString().toStdString()); at >= 0 && lib.music.passingShapes.quality[(size_t) at] > 0)
                useQuality (juce::String (lib.qualities.items[(size_t) (lib.music.passingShapes.quality[(size_t) at] - 1)].id));
        patterns.add (p);
    }
    if (const auto* own = parts.size() > 0 ? &parts : nullptr) // the part chord lanes name qualities too
        for (const auto& part : *own)
        {
            useQuality (part["chord"]["shape"].toString());
            if (const auto* cells = part["chord"]["cells"].getArray())
                for (const auto& c : *cells)
                    useQuality (c["quality"].toString());
        }
    if (bank.voiceLock.on)
    {
        auto held = Pattern::emptySnapshot();
        bank.voiceLock.applyTo (held);
        const auto asPattern = preset::patternToVar (held, lib.qualities, lib.music);
        auto* lock = new juce::DynamicObject();
        lock->setProperty ("pitchA", asPattern["pitchA"]);
        lock->setProperty ("voice", asPattern["voice"]);
        juce::var lockVar (lock);
        if (const int q = held.passing > 0 ? lib.music.passingShapes.quality[(size_t) (held.passing - 1)] : 0; q > 0)
            useQuality (juce::String (lib.qualities.items[(size_t) (q - 1)].id));
        blocks::inlineVoice (lockVar, lib);
        mine->setProperty ("voiceLock", lockVar);
    }
    inlineBlocksOf (patterns, lib);
    mine->setProperty ("patterns", patterns);
    if (! trackStyles.isEmpty())
        mine->setProperty ("styles", trackStyles);

    juce::Array<juce::var> rootQualities;
    if (const auto* old = root["qualities"].getArray())
        rootQualities = *old;
    std::set<std::string> haveQualities;
    for (const auto& q : rootQualities)
        haveQualities.insert (q["id"].toString().toStdString());
    for (const auto& id : usedQualities)
        if (haveQualities.count (id) == 0)
            if (const auto entry = blocks::customEntry (lib, "qualities", juce::String::fromUTF8 (id.c_str())); ! entry.isVoid())
                rootQualities.add (entry);
    if (! rootQualities.isEmpty())
        obj->setProperty ("qualities", rootQualities);

    const auto indexOf = [&] (const std::string& name)
    {
        for (int t = 0; t < tracks.size(); ++t)
            if (tracks[t]["name"].toString().toStdString() == name)
                return t;
        return -1;
    };
    int at = indexOf (trackName);
    if (! renameFrom.empty() && renameFrom != trackName)
        if (const int old = indexOf (renameFrom); old >= 0)
        {
            if (at >= 0)
                tracks.remove (at), at = -1; // the new name was taken by another entry: this track takes its place
            at = indexOf (renameFrom);
        }
    if (at >= 0)
        tracks.set (at, juce::var (mine));
    else if (tracks.size() < kMaxTracks)
        tracks.add (juce::var (mine));
    obj->setProperty ("tracks", tracks);

    obj->removeProperty ("data"); // gone: the song carries what it uses, per track and in the root
    return juce::JSON::toString (root, false);
}

// Transposes the whole song of this instance by `semitones` (the one control of the song, C39): the root of every part moves, the scales and
// the degrees stay, so every note moves by the same interval. Returns the new roots in the bank; the live Transpose by MIDI is a different thing.
inline void transposeSong (BankSnapshot& bank, int semitones)
{
    for (auto& p : bank.patterns)
        p.root = (((p.root + semitones) % 12) + 12) % 12;
}

// A track name that is not taken: `wanted`, or `wanted 2`, `wanted 3`...
inline std::string freeTrackName (const std::vector<std::string>& taken, const std::string& wanted)
{
    const auto used = [&] (const std::string& n) { return std::find (taken.begin(), taken.end(), n) != taken.end(); };
    if (! used (wanted))
        return wanted;
    for (int i = 2; i < 100; ++i)
        if (const auto n = wanted + " " + std::to_string (i); ! used (n) && n.size() <= (size_t) kMaxPartName)
            return n;
    return wanted;
}

// Pure track-list operations on a song JSON object.
// Each function clones `base`, upgrades single-track `patterns` shorthand into `tracks` when needed, validates bounds
// (1 <= tracks <= kMaxTracks, valid unique track names), and returns the updated JSON text or std::nullopt on rejection.
namespace detail
{
inline juce::var cloneWithTracks (const juce::var& base)
{
    if (! preset::isJsonObject (base) || base["format"].toString() != kPresetFormat)
        return {};
    auto root = juce::JSON::parse (juce::JSON::toString (base, true));
    auto* obj = root.getDynamicObject();
    if (obj == nullptr)
        return {};
    if (root["tracks"].isArray())
        return root["tracks"].getArray()->isEmpty() ? juce::var() : root;
    const auto* patterns = root["patterns"].getArray();
    if (patterns == nullptr || patterns->isEmpty())
        return {};
    juce::Array<juce::var> parts;
    if (const auto* old = root["parts"].getArray())
        for (const auto& p : *old)
            parts.add (preset::isJsonObject (p) ? p : juce::var (new juce::DynamicObject()));
    auto* track = new juce::DynamicObject();
    track->setProperty ("name", "Track 1");
    juce::Array<juce::var> copy;
    for (int i = 0; i < patterns->size(); ++i)
    {
        auto p = (*patterns)[i];
        if (preset::isJsonObject (p) && p.hasProperty ("name"))
        {
            while (parts.size() <= i)
                parts.add (juce::var (new juce::DynamicObject()));
            if (! parts[i].hasProperty ("name"))
                parts.getReference (i).getDynamicObject()->setProperty ("name", p["name"]);
            p.getDynamicObject()->removeProperty ("name");
        }
        copy.add (p);
    }
    track->setProperty ("patterns", copy);
    juce::Array<juce::var> tracks;
    tracks.add (juce::var (track));
    obj->setProperty ("tracks", tracks);
    if (! parts.isEmpty())
        obj->setProperty ("parts", parts);
    obj->removeProperty ("patterns");
    return root;
}

inline int findTrack (const juce::Array<juce::var>& tracks, const std::string& name)
{
    for (int i = 0; i < tracks.size(); ++i)
        if (tracks[i]["name"].toString().toStdString() == name)
            return i;
    return -1;
}
} // namespace detail

inline std::optional<juce::String> addTrack (const juce::var& base, const std::string& name)
{
    if (name.empty() || ! validPartName (name))
        return std::nullopt;
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    auto tracks = *root["tracks"].getArray();
    if (tracks.size() >= kMaxTracks || detail::findTrack (tracks, name) >= 0)
        return std::nullopt;
    auto* t = new juce::DynamicObject();
    t->setProperty ("name", juce::String::fromUTF8 (name.c_str()));
    t->setProperty ("active", 1);
    juce::Array<juce::var> emptyPatterns;
    emptyPatterns.add (juce::var (new juce::DynamicObject()));
    t->setProperty ("patterns", emptyPatterns);
    tracks.add (juce::var (t));
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> duplicateTrack (const juce::var& base, const std::string& sourceName, const std::string& newName)
{
    if (newName.empty() || ! validPartName (newName))
        return std::nullopt;
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    auto tracks = *root["tracks"].getArray();
    const int src = detail::findTrack (tracks, sourceName);
    if (src < 0 || tracks.size() >= kMaxTracks || detail::findTrack (tracks, newName) >= 0)
        return std::nullopt;
    auto copy = juce::JSON::parse (juce::JSON::toString (tracks[src], true));
    if (! preset::isJsonObject (copy))
        return std::nullopt;
    copy.getDynamicObject()->setProperty ("name", juce::String::fromUTF8 (newName.c_str()));
    tracks.insert (src + 1, copy);
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> renameTrack (const juce::var& base, const std::string& oldName, const std::string& newName)
{
    if (newName.empty() || ! validPartName (newName) || oldName == newName)
        return std::nullopt;
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    auto tracks = *root["tracks"].getArray();
    const int idx = detail::findTrack (tracks, oldName);
    if (idx < 0 || detail::findTrack (tracks, newName) >= 0)
        return std::nullopt;
    auto copy = juce::JSON::parse (juce::JSON::toString (tracks[idx], true));
    if (! preset::isJsonObject (copy))
        return std::nullopt;
    copy.getDynamicObject()->setProperty ("name", juce::String::fromUTF8 (newName.c_str()));
    tracks.set (idx, copy);
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> deleteTrack (const juce::var& base, const std::string& name)
{
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    auto tracks = *root["tracks"].getArray();
    if (tracks.size() <= 1)
        return std::nullopt;
    const int idx = detail::findTrack (tracks, name);
    if (idx < 0)
        return std::nullopt;
    tracks.remove (idx);
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> moveTrack (const juce::var& base, const std::string& name, int direction)
{
    if (direction != -1 && direction != 1)
        return std::nullopt;
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    auto tracks = *root["tracks"].getArray();
    const int idx = detail::findTrack (tracks, name);
    const int dst = idx + direction;
    if (idx < 0 || dst < 0 || dst >= tracks.size())
        return std::nullopt;
    tracks.swap (idx, dst);
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

// Multi-track part count and inspection helpers.
inline int songPartCount (const LoadedSong& song)
{
    int count = 1;
    for (int i = 0; i < kPatterns; ++i)
    {
        if (! song.partNames[(size_t) i].empty())
            count = std::max (count, i + 1);
    }
    for (const auto& t : song.tracks)
        count = std::max (count, usedPartCount (t.bank));
    return std::clamp (count, 1, kPatterns);
}

inline std::vector<std::string> tracksWithNotesInPart (const LoadedSong& song, int slot)
{
    std::vector<std::string> out;
    if (slot < 0 || slot >= kPatterns)
        return out;
    for (const auto& t : song.tracks)
        if (snapshotHasNotes (t.bank.patterns[(size_t) slot]))
            out.push_back (t.name);
    return out;
}

namespace detail
{
inline int countSongPartsVar (const juce::var& root)
{
    int count = 1;
    if (const auto* parts = root["parts"].getArray())
        for (int i = 0; i < parts->size() && i < kPatterns; ++i)
            if (preset::isJsonObject ((*parts)[i]) && ! (*parts)[i].getDynamicObject()->getProperties().isEmpty())
                count = std::max (count, i + 1);
    if (const auto* tracks = root["tracks"].getArray())
        for (const auto& t : *tracks)
        {
            if (t.hasProperty ("active"))
                count = std::max (count, std::clamp ((int) t["active"], 1, kPatterns));
            if (const auto* pats = t["patterns"].getArray())
                for (int i = 0; i < pats->size() && i < kPatterns; ++i)
                {
                    const auto& p = (*pats)[i];
                    if (p.hasProperty ("name") && p["name"].toString().isNotEmpty())
                        count = std::max (count, i + 1);
                    else if (const auto* gate = p["gate"]["steps"].getArray())
                    {
                        for (const auto& v : *gate)
                            if ((int) v != 0)
                            {
                                count = std::max (count, i + 1);
                                break;
                            }
                    }
                    else if (p["gate"].isString() && p["gate"].toString().containsAnyOf ("xX123456789"))
                        count = std::max (count, i + 1);
                }
        }
    return std::clamp (count, 1, kPatterns);
}

inline void trimEmptyTail (juce::Array<juce::var>& arr)
{
    while (! arr.isEmpty() && preset::isJsonObject (arr.getLast()) && arr.getLast().getDynamicObject()->getProperties().isEmpty())
        arr.removeLast();
}
} // namespace detail

// Pure multi-track part operations on a song JSON object.
// Every operation applies the exact same slot insert/duplicate/remove/swap to `parts[]` and every track's `patterns[]` and `active`.
inline std::optional<juce::String> addSongPart (const juce::var& base, int afterSlot, int countHint = -1)
{
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    const int count = std::clamp (std::max (countHint, detail::countSongPartsVar (root)), 1, kPatterns);
    if (count >= kPatterns || afterSlot < 0 || afterSlot >= count)
        return std::nullopt;
    const int at = afterSlot + 1;

    juce::Array<juce::var> parts;
    if (const auto* old = root["parts"].getArray())
        parts = *old;
    if (parts.size() > afterSlot || parts.size() > at)
    {
        while (parts.size() < at)
            parts.add (juce::var (new juce::DynamicObject()));
        auto* added = new juce::DynamicObject();
        if (afterSlot < parts.size() && preset::isJsonObject (parts[afterSlot]) && parts[afterSlot].hasProperty ("key"))
            added->setProperty ("key", juce::JSON::parse (juce::JSON::toString (parts[afterSlot]["key"], true)));
        parts.insert (at, juce::var (added));
        while (parts.size() > kPatterns)
            parts.removeLast();
        detail::trimEmptyTail (parts);
        root.getDynamicObject()->setProperty ("parts", parts);
    }

    auto tracks = *root["tracks"].getArray();
    for (int t = 0; t < tracks.size(); ++t)
    {
        auto tr = juce::JSON::parse (juce::JSON::toString (tracks[t], true));
        auto* to = tr.getDynamicObject();
        if (to == nullptr)
            continue;
        juce::Array<juce::var> pats;
        if (const auto* old = tr["patterns"].getArray())
            pats = *old;
        while (pats.size() < at)
            pats.add (juce::var (new juce::DynamicObject()));
        pats.insert (at, juce::var (new juce::DynamicObject()));
        while (pats.size() > kPatterns)
            pats.removeLast();
        to->setProperty ("patterns", pats);
        if (tr.hasProperty ("active"))
        {
            const int act = (int) tr["active"];
            if (act - 1 >= at && act < kPatterns)
                to->setProperty ("active", act + 1);
        }
        tracks.set (t, tr);
    }
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> duplicateSongPart (const juce::var& base, int slot, int countHint = -1)
{
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    const int count = std::clamp (std::max (countHint, detail::countSongPartsVar (root)), 1, kPatterns);
    if (count >= kPatterns || slot < 0 || slot >= count)
        return std::nullopt;
    const int at = slot + 1;

    juce::Array<juce::var> parts;
    if (const auto* old = root["parts"].getArray())
        parts = *old;
    if (slot < parts.size() || parts.size() > at)
    {
        while (parts.size() <= slot)
            parts.add (juce::var (new juce::DynamicObject()));
        auto copy = juce::JSON::parse (juce::JSON::toString (parts[slot], true));
        parts.insert (at, preset::isJsonObject (copy) ? copy : juce::var (new juce::DynamicObject()));
        while (parts.size() > kPatterns)
            parts.removeLast();
        detail::trimEmptyTail (parts);
        root.getDynamicObject()->setProperty ("parts", parts);
    }

    auto tracks = *root["tracks"].getArray();
    for (int t = 0; t < tracks.size(); ++t)
    {
        auto tr = juce::JSON::parse (juce::JSON::toString (tracks[t], true));
        auto* to = tr.getDynamicObject();
        if (to == nullptr)
            continue;
        juce::Array<juce::var> pats;
        if (const auto* old = tr["patterns"].getArray())
            pats = *old;
        while (pats.size() <= slot)
            pats.add (juce::var (new juce::DynamicObject()));
        auto copy = juce::JSON::parse (juce::JSON::toString (pats[slot], true));
        pats.insert (at, preset::isJsonObject (copy) ? copy : juce::var (new juce::DynamicObject()));
        while (pats.size() > kPatterns)
            pats.removeLast();
        to->setProperty ("patterns", pats);
        if (tr.hasProperty ("active"))
        {
            const int act = (int) tr["active"];
            if (act - 1 >= at && act < kPatterns)
                to->setProperty ("active", act + 1);
        }
        tracks.set (t, tr);
    }
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> deleteSongPart (const juce::var& base, int slot, int countHint = -1)
{
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    const int count = std::clamp (std::max (countHint, detail::countSongPartsVar (root)), 1, kPatterns);
    if (count <= 1 || slot < 0 || slot >= count)
        return std::nullopt;

    if (const auto* old = root["parts"].getArray())
    {
        juce::Array<juce::var> parts = *old;
        if (slot < parts.size())
            parts.remove (slot);
        detail::trimEmptyTail (parts);
        root.getDynamicObject()->setProperty ("parts", parts);
    }

    auto tracks = *root["tracks"].getArray();
    for (int t = 0; t < tracks.size(); ++t)
    {
        auto tr = juce::JSON::parse (juce::JSON::toString (tracks[t], true));
        auto* to = tr.getDynamicObject();
        if (to == nullptr)
            continue;
        juce::Array<juce::var> pats;
        if (const auto* old = tr["patterns"].getArray())
            pats = *old;
        if (slot < pats.size())
            pats.remove (slot);
        if (pats.isEmpty())
            pats.add (juce::var (new juce::DynamicObject()));
        to->setProperty ("patterns", pats);
        if (tr.hasProperty ("active"))
        {
            int act = (int) tr["active"] - 1;
            if (act > slot)
                --act;
            else if (act >= count - 1)
                act = std::max (0, count - 2);
            to->setProperty ("active", act + 1);
        }
        tracks.set (t, tr);
    }
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}

inline std::optional<juce::String> moveSongPart (const juce::var& base, int slot, int direction, int countHint = -1)
{
    if (direction != -1 && direction != 1)
        return std::nullopt;
    auto root = detail::cloneWithTracks (base);
    if (root.isVoid())
        return std::nullopt;
    const int count = std::clamp (std::max (countHint, detail::countSongPartsVar (root)), 1, kPatterns);
    const int dst = slot + direction;
    if (slot < 0 || slot >= count || dst < 0 || dst >= count)
        return std::nullopt;

    if (const auto* old = root["parts"].getArray(); old != nullptr && ! old->isEmpty())
    {
        juce::Array<juce::var> parts = *old;
        while (parts.size() <= std::max (slot, dst))
            parts.add (juce::var (new juce::DynamicObject()));
        parts.swap (slot, dst);
        detail::trimEmptyTail (parts);
        root.getDynamicObject()->setProperty ("parts", parts);
    }

    auto tracks = *root["tracks"].getArray();
    for (int t = 0; t < tracks.size(); ++t)
    {
        auto tr = juce::JSON::parse (juce::JSON::toString (tracks[t], true));
        auto* to = tr.getDynamicObject();
        if (to == nullptr)
            continue;
        juce::Array<juce::var> pats;
        if (const auto* old = tr["patterns"].getArray())
            pats = *old;
        while (pats.size() <= std::max (slot, dst))
            pats.add (juce::var (new juce::DynamicObject()));
        pats.swap (slot, dst);
        to->setProperty ("patterns", pats);
        if (tr.hasProperty ("active"))
        {
            const int act = (int) tr["active"] - 1;
            if (act == slot)
                to->setProperty ("active", dst + 1);
            else if (act == dst)
                to->setProperty ("active", slot + 1);
        }
        tracks.set (t, tr);
    }
    root.getDynamicObject()->setProperty ("tracks", tracks);
    return juce::JSON::toString (root, false);
}
// A cell (one part of one track) of the song edited without loading the track: the expanded song view writes the cells of the
// tracks other instances play here, so this instance keeps its own track. `edit` gets the part as that track plays it (the common chords and key
// applied) with its recipe and the song's library (the styles the file brought included); it changes them and says whether it did. Only that
// track's pattern changes: the other tracks, the common chords, keys and names stay as they are, and a track that said nothing about how it is
// played (`settings`) still says nothing. Returns the new text of the song, or nothing if the track or the slot does not exist or `edit` said no.
inline std::optional<juce::String> editTrackCell (const juce::String& songText, const std::string& trackName, int slot,
                                                  const std::function<bool (Snapshot&, Recipe&, const Library&)>& edit)
{
    if (slot < 0 || slot >= kPatterns)
        return std::nullopt;
    const auto song = readSongFile (songText);
    if (! song)
        return std::nullopt;
    const int t = song->trackIndex (trackName);
    if (t < 0)
        return std::nullopt;

    auto bank = instanceBank (*song, t);
    if (! edit (bank.patterns[(size_t) slot], bank.recipes[(size_t) slot], *song->library))
        return std::nullopt;

    // What the common data of every part already is: nothing but the cell is written as a change.
    std::array<std::string, kPatterns> synced, syncedKeys;
    for (int i = 0; i < kPatterns; ++i)
    {
        synced[(size_t) i] = chordKey (bank.patterns[(size_t) i]);
        syncedKeys[(size_t) i] = keyKey (bank.patterns[(size_t) i]);
    }
    const auto text = writeSongFile (song->root, trackName, song->tracks[(size_t) t].ownHarmony, bank, *song->library, synced, syncedKeys);

    // writeSongFile always writes `settings`; a track that had none keeps none (loading it would set the other instance's settings).
    bool hadSettings = false;
    if (const auto* old = song->root["tracks"].getArray())
        for (const auto& tr : *old)
            if (tr["name"].toString().toStdString() == trackName)
                hadSettings = tr.hasProperty ("settings");
    if (hadSettings)
        return text;
    auto root = juce::JSON::parse (text);
    if (auto* tracks = root["tracks"].getArray())
        for (auto& tr : *tracks)
            if (tr["name"].toString().toStdString() == trackName)
                if (auto* o = tr.getDynamicObject())
                    o->removeProperty ("settings");
    return juce::JSON::toString (root, false);
}
} // namespace casal
