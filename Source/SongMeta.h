#pragma once

// The metadata a song is saved with from the UI (bug 14): description, use, energy, bpm and tags (the first one is the genre, the rest the feel). No JUCE.
// sanitised() makes whatever the user typed fit the grammar the validator enforces (SongFileValidate.h: a-z, 0-9 and -, 1 to 24 characters per tag,
// at most Style.h kMaxTags tags, energy 1..5, bpm 30..300), so a saved song always loads.

#include "SongFile.h"
#include "SongMetaFields.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <vector>

namespace trado::songfile
{

/** A tag as the grammar wants it: lower case, spaces and underscores as "-", only a-z, 0-9 and "-", cut to 24 characters (a trailing "-" of the cut goes too). "" when nothing is left. */
inline std::string tagFrom (const std::string& typed)
{
    std::string out;
    bool separator = false; // a space, underscore or dash was seen since the last letter: it becomes one "-" before the next one

    for (const unsigned char c : typed)
    {
        if (c < 128 && std::isalnum (c))
        {
            if (separator && ! out.empty())
                out += '-';

            separator = false;
            out += static_cast<char> (std::tolower (c));
        }
        else if (c == ' ' || c == '_' || c == '-')
            separator = true;
    }

    out = out.substr (0, 24);

    while (! out.empty() && out.back() == '-')
        out.pop_back();

    return out;
}

/** `typed` split at commas and made into tags: each through tagFrom, empty and repeated ones dropped, at most kMaxTags. */
inline std::vector<std::string> tagsFrom (const std::string& typed)
{
    std::vector<std::string> out;
    std::set<std::string> seen;
    std::string current;

    const auto flush = [&]
    {
        const auto tag = tagFrom (current);
        current.clear();

        if (! tag.empty() && seen.insert (tag).second && out.size() < style::kMaxTags)
            out.push_back (tag);
    };

    for (const char c : typed)
        if (c == ',' || c == ';')
            flush();
        else
            current += c;

    flush();
    return out;
}

/** `meta` with every field made valid: tags and use through tagFrom (repeats and the use among the tags dropped), energy and bpm 0 when out of range. */
inline SongMeta sanitised (SongMeta meta)
{
    SongMeta out;
    out.description = meta.description;
    out.use = tagFrom (meta.use);
    out.energy = meta.energy >= kMinEnergy && meta.energy <= kMaxEnergy ? meta.energy : 0;
    out.bpm = meta.bpm >= kMinBpm && meta.bpm <= kMaxBpm ? meta.bpm : 0;
    std::set<std::string> seen;

    for (const auto& t : meta.tags)
    {
        const auto tag = tagFrom (t);

        if (! tag.empty() && seen.insert (tag).second && out.tags.size() < style::kMaxTags)
            out.tags.push_back (tag);
    }

    return out;
}

/** Puts `meta` (made valid) into the header of `song`. */
inline void applyMeta (SongFile& song, const SongMeta& meta)
{
    const auto m = sanitised (meta);
    song.description = m.description;
    song.use = m.use;
    song.energy = m.energy;
    song.bpm = m.bpm;
    song.tags = m.tags;
}

/** The metadata a song carries now. */
inline SongMeta metaOf (const SongFile& song)
{
    SongMeta m;
    m.description = song.description;
    m.use = song.use;
    m.energy = song.energy;
    m.bpm = song.bpm;
    m.tags = song.tags;
    return m;
}

/** `base` with every field that `top` fills taken from it: what a song's file says, under what the instance holds for it. */
inline SongMeta over (SongMeta base, const SongMeta& top)
{
    if (! top.description.empty())
        base.description = top.description;

    if (! top.use.empty())
        base.use = top.use;

    if (top.energy != 0)
        base.energy = top.energy;

    if (top.bpm != 0)
        base.bpm = top.bpm;

    if (! top.tags.empty())
        base.tags = top.tags;

    return base;
}

} // namespace trado::songfile
