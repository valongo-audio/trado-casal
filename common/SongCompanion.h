#pragma once

// The second file of New song: "Also make the drum song in Trado" (from Casal) and "Also make the Casal song" (from Trado). Each product
// writes the other's song as a skeleton with the same parts, in the same order (`Link` pairs the parts by number): the names, the key and the tags, and nothing
// the other product has to generate (a Trado style or a Casal chord lane live in that product's library). It is written as text from the formats'
// public contract, so neither product includes the other's code (C4). Message thread only.
#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace songcompanion
{
struct Info
{
    std::string name, genre, use;
    int bpm = 0, energy = 0;
};

inline juce::var tagsOf (const Info& i)
{
    juce::Array<juce::var> tags;
    if (! i.genre.empty())
        tags.add (juce::String::fromUTF8 (i.genre.c_str()));
    return tags;
}

inline void addInfo (juce::DynamicObject& o, const Info& i)
{
    o.setProperty ("name", juce::String::fromUTF8 (i.name.c_str()));
    if (! i.use.empty())
        o.setProperty ("use", juce::String::fromUTF8 (i.use.c_str()));
    if (i.energy >= 1 && i.energy <= 5)
        o.setProperty ("energy", i.energy);
    if (i.bpm >= 30 && i.bpm <= 300)
        o.setProperty ("bpm", i.bpm);
    if (const auto tags = tagsOf (i); tags.size() > 0)
        o.setProperty ("tags", tags);
}

/** A `.tradosong` (schema 1) of `partNames` parts, each an empty part of one bar (16 steps) with no rows: the Drummer fills them once a style is chosen. */
inline juce::String tradoSongText (const Info& info, const std::vector<std::string>& partNames)
{
    auto* root = new juce::DynamicObject();
    juce::var rootVar (root);
    root->setProperty ("schema", 1);
    root->setProperty ("type", "song");
    addInfo (*root, info);
    juce::Array<juce::var> parts;
    for (const auto& n : partNames)
    {
        auto* part = new juce::DynamicObject();
        part->setProperty ("name", juce::String::fromUTF8 (n.c_str()));
        part->setProperty ("length", 16);
        part->setProperty ("rows", juce::Array<juce::var>());
        parts.add (juce::var (part));
    }
    root->setProperty ("parts", parts);
    return juce::JSON::toString (rootVar, false);
}

/** A `.casalsong` (casal-song, version 1) with `partNames` parts in the key `rootName` `scaleName` ("C", "Natural minor") and one empty track, "Chords". */
inline juce::String casalSongText (const Info& info, const std::vector<std::string>& partNames, const std::string& rootName, const std::string& scaleName)
{
    auto* root = new juce::DynamicObject();
    juce::var rootVar (root);
    root->setProperty ("format", "casal-song");
    root->setProperty ("version", 1);
    addInfo (*root, info);
    auto* key = new juce::DynamicObject();
    key->setProperty ("root", juce::String::fromUTF8 (rootName.c_str()));
    key->setProperty ("scale", juce::String::fromUTF8 (scaleName.c_str()));
    root->setProperty ("key", juce::var (key));
    juce::Array<juce::var> parts;
    for (const auto& n : partNames)
    {
        auto* part = new juce::DynamicObject();
        part->setProperty ("name", juce::String::fromUTF8 (n.c_str()));
        parts.add (juce::var (part));
    }
    root->setProperty ("parts", parts);
    auto* track = new juce::DynamicObject();
    track->setProperty ("name", "Chords");
    juce::Array<juce::var> patterns;
    patterns.add (juce::var (new juce::DynamicObject())); // the reader wants one pattern at least: an empty one
    track->setProperty ("patterns", patterns);
    juce::Array<juce::var> tracks;
    tracks.add (juce::var (track));
    root->setProperty ("tracks", tracks);
    return juce::JSON::toString (rootVar, false);
}

/** A file name from a song name: letters, digits, spaces and dashes; never empty. */
inline juce::String fileNameOf (const std::string& name)
{
    auto s = juce::String::fromUTF8 (name.c_str()).retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_").trim();
    return s.isEmpty() ? juce::String ("New song") : s;
}

/** `dir/<name><extension>`, or with " 2", " 3"... when the file exists: a New song never overwrites a song of the user. */
inline juce::File freeFile (const juce::File& dir, const juce::String& name, const juce::String& extension)
{
    auto f = dir.getChildFile (name + extension);
    for (int n = 2; f.exists() && n < 1000; ++n)
        f = dir.getChildFile (name + " " + juce::String (n) + extension);
    return f;
}
} // namespace songcompanion
