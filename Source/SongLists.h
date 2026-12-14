#pragma once

// The user's favourites and lists of songs (bug 22). Pure data and rules, no JUCE; message thread only. A song is named by a key, "factory/<name>" or
// "yours/<name>" (the name the Presets list shows), so the lists also work with the factory songs and never touch a .tradosong. Persistence is
// presets::saveSongLists / loadSongLists (SongLists.xml in the song folder). A song may be in any number of lists and may be a favourite.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace trado::songlists
{

inline constexpr const char* kFavorites = "Favorites"; // the reserved name of the favourites as a filter tag
inline constexpr std::size_t kMaxLists = 32, kMaxNameBytes = 24, kMaxSongsPerList = 2000;

struct List
{
    std::string name;
    std::set<std::string> songs; // keys
};

struct Lists
{
    std::set<std::string> favorites; // keys
    std::vector<List> lists;         // in the order they were made

    bool operator== (const Lists& o) const
    {
        if (favorites != o.favorites || lists.size() != o.lists.size())
            return false;

        for (std::size_t i = 0; i < lists.size(); ++i)
            if (lists[i].name != o.lists[i].name || lists[i].songs != o.lists[i].songs)
                return false;

        return true;
    }
};

inline std::string keyOf (bool factory, const std::string& name) { return (factory ? "factory/" : "yours/") + name; }

inline bool sameName (const std::string& a, const std::string& b)
{
    return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (unsigned char x, unsigned char y) { return std::tolower (x) == std::tolower (y); });
}

/** A list name as it is kept: edges trimmed, at most kMaxNameBytes bytes (never in the middle of a UTF-8 character), "" when nothing is left or it is the
    reserved "Favorites". */
inline std::string cleanName (const std::string& typed)
{
    const auto first = typed.find_first_not_of (" \t\r\n");

    if (first == std::string::npos)
        return {};

    auto name = typed.substr (first, typed.find_last_not_of (" \t\r\n") - first + 1);

    if (name.size() > kMaxNameBytes)
    {
        auto cut = kMaxNameBytes;

        while (cut > 0 && (static_cast<unsigned char> (name[cut]) & 0xC0) == 0x80) // not inside a multi-byte character
            --cut;

        name = name.substr (0, cut);
    }

    return sameName (name, kFavorites) ? std::string() : name;
}

inline List* find (Lists& l, const std::string& name)
{
    for (auto& x : l.lists)
        if (sameName (x.name, name))
            return &x;

    return nullptr;
}

inline const List* find (const Lists& l, const std::string& name)
{
    for (const auto& x : l.lists)
        if (sameName (x.name, name))
            return &x;

    return nullptr;
}

inline bool isFavorite (const Lists& l, const std::string& key) { return l.favorites.count (key) != 0; }

inline void setFavorite (Lists& l, const std::string& key, bool on)
{
    if (on)
        l.favorites.insert (key);
    else
        l.favorites.erase (key);
}

/** A new empty list. False for an unusable or repeated name (ignoring case) or when there are kMaxLists already. */
inline bool create (Lists& l, const std::string& typed)
{
    const auto name = cleanName (typed);

    if (name.empty() || find (l, name) != nullptr || l.lists.size() >= kMaxLists)
        return false;

    l.lists.push_back ({ name, {} });
    return true;
}

/** Another name for a list. False when `from` does not exist or `to` is unusable or taken by another list. */
inline bool rename (Lists& l, const std::string& from, const std::string& typed)
{
    const auto name = cleanName (typed);
    auto* list = find (l, from);

    if (list == nullptr || name.empty())
        return false;

    if (const auto* other = find (l, name); other != nullptr && other != list)
        return false;

    list->name = name;
    return true;
}

inline bool remove (Lists& l, const std::string& name)
{
    const auto it = std::find_if (l.lists.begin(), l.lists.end(), [&name] (const List& x) { return sameName (x.name, name); });

    if (it == l.lists.end())
        return false;

    l.lists.erase (it);
    return true;
}

inline bool contains (const Lists& l, const std::string& name, const std::string& key)
{
    const auto* list = find (l, name);
    return list != nullptr && list->songs.count (key) != 0;
}

/** Puts the song in the list (False when the list does not exist or is full). */
inline bool add (Lists& l, const std::string& name, const std::string& key)
{
    auto* list = find (l, name);

    if (list == nullptr || (list->songs.size() >= kMaxSongsPerList && list->songs.count (key) == 0))
        return false;

    list->songs.insert (key);
    return true;
}

inline void take (Lists& l, const std::string& name, const std::string& key)
{
    if (auto* list = find (l, name))
        list->songs.erase (key);
}

/** The names a song is filed under, for the filter: "Favorites" first when it is a favourite, then its lists in order. */
inline std::vector<std::string> tagsOf (const Lists& l, const std::string& key)
{
    std::vector<std::string> out;

    if (isFavorite (l, key))
        out.emplace_back (kFavorites);

    for (const auto& x : l.lists)
        if (x.songs.count (key) != 0)
            out.push_back (x.name);

    return out;
}

} // namespace trado::songlists
