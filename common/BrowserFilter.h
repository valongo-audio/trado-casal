#pragma once

// The logic of a browser window over a list of things with a name, a group and tags (Casal's progressions, figures, styles and songs): the
// search text, the origin chips, the ticked tags and the order of the table. Pure (no JUCE), so it is tested without a window. The same
// rules as the style window of Trado (Source/StyleFilter.h): ticked tags of one group are alternatives (any of them), ticked tags of
// different groups all have to match; a search is every word of it somewhere in the entry. Trado's own filter stays where it is: it
// knows its library and its fixed tag groups; this one is for lists whose tags come from the data.
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace browser
{
enum class Origin { factory, yours, song }; // song: carried by the song that is loaded

// One more group of tags besides Category and Tags (a song's Use, Tempo, Energy, Parts...): the entry says which of its tags it has.
struct Facet
{
    std::string name;
    std::vector<std::string> tags;
};

struct Entry
{
    std::string id, name;
    std::string group;               // the folder / category: one group of tags ("Category")
    std::vector<std::string> tags;   // the other group ("Tags")
    std::string text;                // everything else a search looks at (songs, artists, a description)
    std::vector<Facet> facets;       // extra tag groups (the window offers each as a column of tags)
    std::vector<std::string> cells;  // the text of the extra table columns, in the order the window gave them (a number sorts as a number)
    Origin origin = Origin::factory;
    bool fitsKey = true;             // every chord falls in the key of the song (the "Fits the key" filter)
    bool forPart = false;            // an alternative the song proposes for the current part ("For this part")
    bool favorite = false;           // starred by the user
};

struct Filter
{
    std::string search;
    bool favorites = false;                  // only the starred ones
    bool factory = false, yours = false, song = false; // origin chips: none lit = all
    bool fitsKey = false;                    // keep only the entries that fit the key
    bool forPartOnly = false;                // keep only the alternatives of this part
    std::set<std::string> groups, tags;      // ticked tags: of the category group and of the tags group
    std::map<std::string, std::set<std::string>> facets; // ticked tags of the extra groups, by group name
    int sortColumn = 0;                      // 0 = the data's own order (the "For this part" ones first), 1 = name, 2 = group, 3 + i = extra column i
    bool forward = true;
};

inline std::string lower (std::string s)
{
    std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    return s;
}

inline bool containsAllWords (const std::string& haystack, const std::string& search)
{
    std::istringstream in (lower (search));
    std::string word;
    while (in >> word)
        if (haystack.find (word) == std::string::npos)
            return false;
    return true;
}

inline std::string searchable (const Entry& e)
{
    std::string s = e.name + " " + e.id + " " + e.group + " " + e.text;
    for (const auto& t : e.tags)
        s += " " + t;
    for (const auto& facet : e.facets)
        for (const auto& tag : facet.tags)
            s += " " + tag;
    return lower (s);
}

// Everything but the tags: what the counts of the tag column are made on.
inline bool matchesBase (const Entry& e, const Filter& f)
{
    if ((f.factory || f.yours || f.song) && ! (e.origin == Origin::factory ? f.factory : e.origin == Origin::song ? f.song : f.yours))
        return false;
    if (f.favorites && ! e.favorite)
        return false;
    if (f.fitsKey && ! e.fitsKey)
        return false;
    if (f.forPartOnly && ! e.forPart)
        return false;
    return containsAllWords (searchable (e), f.search);
}

inline bool matchesTags (const Entry& e, const Filter& f)
{
    if (! f.groups.empty() && f.groups.count (e.group) == 0)
        return false;
    if (! f.tags.empty())
    {
        bool any = false;
        for (const auto& t : e.tags)
            any = any || f.tags.count (t) > 0;
        if (! any)
            return false;
    }
    for (const auto& [name, ticked] : f.facets)
    {
        if (ticked.empty())
            continue;
        bool any = false;
        for (const auto& facet : e.facets)
            if (facet.name == name)
                for (const auto& t : facet.tags)
                    any = any || ticked.count (t) > 0;
        if (! any)
            return false;
    }
    return true;
}

inline bool isNumber (const std::string& s)
{
    return ! s.empty() && std::all_of (s.begin(), s.end(), [] (unsigned char c) { return std::isdigit (c) != 0; });
}

// The order of two entries in an extra column: numbers as numbers, text without case; an empty cell goes last in either direction.
inline int compareCells (const Entry& x, const Entry& y, std::size_t column, bool forward)
{
    const std::string a = column < x.cells.size() ? x.cells[column] : std::string();
    const std::string b = column < y.cells.size() ? y.cells[column] : std::string();
    if (a.empty() != b.empty())
        return a.empty() ? 1 : -1;
    const int c = isNumber (a) && isNumber (b) ? (std::atoi (a.c_str()) < std::atoi (b.c_str()) ? -1 : std::atoi (a.c_str()) > std::atoi (b.c_str()) ? 1 : 0)
                                               : lower (a).compare (lower (b));
    return forward ? c : -c;
}

// The indices of the entries that pass, in the order of the table.
inline std::vector<std::size_t> apply (const std::vector<Entry>& entries, const Filter& f)
{
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (matchesBase (entries[i], f) && matchesTags (entries[i], f))
            out.push_back (i);
    std::stable_sort (out.begin(), out.end(), [&] (std::size_t a, std::size_t b)
    {
        const auto& x = entries[a];
        const auto& y = entries[b];
        if (f.sortColumn == 0)
            return x.forPart && ! y.forPart; // the part's alternatives first, then the data's order
        if (f.sortColumn >= 3)
            return compareCells (x, y, (std::size_t) (f.sortColumn - 3), f.forward) < 0;
        const int c = f.sortColumn == 1 ? lower (x.name).compare (lower (y.name)) : lower (x.group).compare (lower (y.group));
        return f.forward ? c < 0 : c > 0;
    });
    return out;
}

struct TagCount
{
    bool isGroup = false;   // a tag of the category group (true) or of the tags group (false)
    std::string facet;      // the name of the extra group the tag belongs to (then isGroup is false); empty = Category or Tags
    std::string tag;
    int count = 0;          // the entries that would remain if this tag were ticked (with the others as they are)
    bool ticked = false;
};

// The column of tags: first the categories, then each extra group, then the tags, each with how many entries it would leave; the ticked ones
// stay even at 0. `order` fixes the groups and the tags the window always offers, in the order given (Tempo: Slow, Mid, Fast, Very fast), even
// at 0; a group not in it is listed after them with the tags found (alphabetical).
inline std::vector<TagCount> tagColumn (const std::vector<Entry>& entries, const Filter& f, const std::vector<Facet>& order = {})
{
    std::set<std::string> groups, tags;
    std::vector<Facet> facets = order;
    for (const auto& e : entries)
    {
        if (! e.group.empty())
            groups.insert (e.group);
        tags.insert (e.tags.begin(), e.tags.end());
        for (const auto& facet : e.facets)
        {
            auto at = std::find_if (facets.begin(), facets.end(), [&] (const Facet& x) { return x.name == facet.name; });
            if (at == facets.end())
                at = facets.insert (facets.end(), { facet.name, {} });
            for (const auto& t : facet.tags)
                if (std::find (at->tags.begin(), at->tags.end(), t) == at->tags.end())
                    at->tags.push_back (t);
        }
    }
    for (std::size_t i = 0; i < facets.size(); ++i)
        if (i >= order.size() || order[i].tags.empty()) // a group the window gave with its tags keeps their order; one found in the entries is alphabetical
            std::sort (facets[i].tags.begin(), facets[i].tags.end());
    std::vector<TagCount> out;
    const auto count = [&] (const std::string& facet, bool group, const std::string& tag)
    {
        Filter g = f;
        if (! facet.empty())
            g.facets[facet] = { tag };
        else
            (group ? g.groups : g.tags) = { tag }; // alternatives inside the group: the count of the tag alone
        int n = 0;
        for (const auto& e : entries)
            n += matchesBase (e, g) && matchesTags (e, g);
        return n;
    };
    for (const auto& t : groups)
        out.push_back ({ true, {}, t, count ({}, true, t), f.groups.count (t) > 0 });
    for (const auto& facet : facets)
    {
        const auto ticked = f.facets.find (facet.name);
        for (const auto& t : facet.tags)
            out.push_back ({ false, facet.name, t, count (facet.name, false, t), ticked != f.facets.end() && ticked->second.count (t) > 0 });
    }
    for (const auto& t : tags)
        out.push_back ({ false, {}, t, count ({}, false, t), f.tags.count (t) > 0 });
    return out;
}

// Ticks or unticks a tag of the category group (`group` true) or of the tags group.
inline void toggle (Filter& f, bool group, const std::string& tag)
{
    auto& set = group ? f.groups : f.tags;
    if (! set.erase (tag))
        set.insert (tag);
}

// Ticks or unticks a tag of an extra group.
inline void toggleFacet (Filter& f, const std::string& facet, const std::string& tag)
{
    auto& set = f.facets[facet];
    if (! set.erase (tag))
        set.insert (tag);
}

// The next / previous entry in the filtered list from `current` (an index into `entries`; -1 = none), wrapping; -1 if the list is empty.
inline int step (const std::vector<Entry>& entries, const Filter& f, int current, int direction)
{
    const auto list = apply (entries, f);
    if (list.empty())
        return -1;
    const auto at = std::find (list.begin(), list.end(), (std::size_t) std::max (current, 0));
    int pos = current < 0 || at == list.end() ? (direction > 0 ? -1 : 0) : (int) (at - list.begin());
    pos = ((pos + direction) % (int) list.size() + (int) list.size()) % (int) list.size();
    return (int) list[(size_t) pos];
}
} // namespace browser
