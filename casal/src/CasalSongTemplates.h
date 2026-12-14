#pragma once

// The template songs: complete songs written as data, casal/data/songs/<category>/<id>.json, embedded like the
// other tables. Each file is a casal-song (CasalSong.h: parts with names, key and chord lanes, and one track per instrument) plus an `id`, a
// `name`, `tags`, a `description`, a `bpm`, a `use` and an `energy` (1-5) for the browser. They hold structures (chords, keys, rhythms from the factory styles), no melodies. The
// Song browser lists them; choosing one gives this instance its first track and keeps the others for the other instances. Message thread only.
#include "CasalDataFiles.h"
#include "CasalSong.h"
#include "CasalUserData.h"

namespace casal
{
struct SongTemplate
{
    std::string id, name, category, description, use;
    int bpm = 0, energy = 0;                    // what the song says about itself (0 = not given), to show and to filter by
    std::vector<std::string> tags;
    std::vector<std::string> partNames, trackNames; // the named parts and the tracks, for the browser: read from the JSON, so listing the songs does not load them
    juce::String text; // the JSON as readSongFile takes it
    juce::File file;   // a song of the user's folder: its file (none for a factory song)
    bool yours = false;
};

// The names of the parts and of the tracks of a song file, without loading it (the browser lists every song each time it opens).
inline void readSongNames (const juce::var& root, SongTemplate& t)
{
    if (const auto* parts = root["parts"].getArray())
        for (const auto& p : *parts)
            if (p.hasProperty ("name") && p["name"].isString())
                t.partNames.push_back (p["name"].toString().toStdString());
    if (const auto* tracks = root["tracks"].getArray())
        for (const auto& tr : *tracks)
            t.trackNames.push_back (tr["name"].toString().toStdString());
}

inline const std::vector<SongTemplate>& factorySongTemplates()
{
    static const std::vector<SongTemplate> all = []
    {
        std::vector<SongTemplate> out;
        for (const auto& v : datafiles::factoryEntries ("songs"))
        {
            SongTemplate t;
            t.id = v["id"].toString().toStdString();
            t.name = v.getProperty ("name", t.id.c_str()).toString().toStdString();
            t.category = v["category"].toString().toStdString();
            t.description = v["description"].toString().toStdString();
            t.use = v["use"].toString().toStdString();
            t.bpm = (int) v["bpm"];
            t.energy = (int) v["energy"];
            if (const auto* tags = v["tags"].getArray())
                for (const auto& tag : *tags)
                    t.tags.push_back (tag.toString().toStdString());
            auto file = juce::JSON::parse (juce::JSON::toString (v, true));
            readSongNames (file, t);
            file.getDynamicObject()->removeProperty ("category"); // the folder, set by the loader: not a key of the song format
            t.text = juce::JSON::toString (file, true);
            out.push_back (std::move (t));
        }
        return out;
    }();
    return all;
}

// The songs the user keeps: the `.casalsong` files of `~/Library/Application Support/Valongo Audio/Casal/songs`, next to the data folder. The Presets
// window lists them after the factory ones as "Yours". A file that cannot be read is left out (Load file... says why). The genre is the first tag,
// as in Trado. Read each time the window opens, so a song saved a moment ago is there.
inline juce::File userSongsDirectory() { return userdata::defaultDirectory().getParentDirectory().getChildFile ("songs"); }

inline std::vector<SongTemplate> userSongTemplates (const juce::File& dir = userSongsDirectory())
{
    std::vector<SongTemplate> out;
    auto files = dir.findChildFiles (juce::File::findFiles, false, juce::String ("*") + kPresetExtension);
    files.sort();
    for (const auto& f : files)
    {
        if (f.getSize() > 4 * 1024 * 1024)
            continue;
        SongTemplate t;
        t.text = f.loadFileAsString();
        const auto song = readSongFile (t.text);
        if (! song)
            continue;
        t.file = f;
        t.yours = true;
        t.id = f.getFileNameWithoutExtension().toStdString();
        t.name = song->root.getProperty ("name", f.getFileNameWithoutExtension()).toString().toStdString();
        t.description = song->root["description"].toString().toStdString();
        if (const auto* tags = song->root["tags"].getArray())
            for (const auto& tag : *tags)
                t.tags.push_back (tag.toString().toStdString());
        t.category = t.tags.empty() ? "yours" : t.tags.front();
        for (const auto& n : song->partNames)
            if (! n.empty())
                t.partNames.push_back (n);
        for (const auto& tr : song->tracks)
            t.trackNames.push_back (tr.name);
        t.use = song->use;
        t.bpm = song->bpm;
        t.energy = song->energy;
        out.push_back (std::move (t));
    }
    return out;
}

// What the Presets window lists: the factory songs, then the user's.
inline std::vector<SongTemplate> allSongTemplates()
{
    auto all = factorySongTemplates();
    for (auto& t : userSongTemplates())
        all.push_back (std::move (t));
    return all;
}
} // namespace casal
