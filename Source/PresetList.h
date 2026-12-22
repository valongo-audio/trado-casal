#pragma once

// The rows of the Presets window: the songs, factory and yours, in one list. What a row says, whether it can
// be deleted, what the search box and the tags (genre, tempo, feel, number of parts, source) let through, and the order of the table. Only juce_core: the tests
// use it without the UI.

#include <juce_core/juce_core.h>

#include "SongFacets.h"

#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <vector>

namespace trado::presetlist
{

/** One part of a song as the detail column lists it: its name, its length and what it holds ("rock", "sequencer"). */
struct PartLine
{
    juce::String name;
    int steps = 0;
    juce::String what;
};

struct Entry
{
    juce::String name;      // a factory song: its "name"; yours: its file name without the extension
    int parts = 0;          // 1..32; 0 = it does not load (an older format or a file with errors)
    bool factory = false;   // an embedded song: it cannot be deleted
    int index = -1;         // a valid song: its place in the list the editor loaded (SongLibrary::songs)
    juce::File file;        // the file on disk (none for a factory song)
    juce::String reason;    // why it does not load, when known
    juce::String description;       // what the song says about itself (may be empty)
    juce::String genre;             // the song's genre tag (may be empty)
    juce::String use;               // what it is for (background, live, dance…), may be empty
    int energy = 0;                 // 1 calm … 5 intense, 0 = not given
    int bpm = 0;                    // the tempo it was made for, 0 = not given
    std::vector<std::string> feel;  // the feel and groove tags of its styles (laid-back, pushed, swing...), without the genre and the tempo words
    std::vector<juce::String> styles; // the names of the styles its parts use, once each, in order of first use
    std::vector<PartLine> partLines; // its parts, in order (empty when it does not load)
    bool favorite = false;          // the user marked it (bug 22)
    std::vector<std::string> lists; // "Favorites" when it is one, then the user's lists it is in (bug 22)
};

/** The tag drawn on the right of a row: "N parts" (yours), "factory · N", or "not loadable". */
inline juce::String tagOf (const Entry& e)
{
    if (e.parts <= 0)
        return "not loadable";

    if (e.factory)
        return "factory " + juce::String::fromUTF8 ("\xc2\xb7") + " " + juce::String (e.parts);

    return juce::String (e.parts) + (e.parts == 1 ? " part" : " parts");
}

/** A factory song is part of the plugin: Delete does nothing on it. */
inline bool canDelete (const Entry& e) noexcept { return ! e.factory; }

/** The search box: every word has to be somewhere in the name, genre, use, description, feel tags, style names or part names, ignoring case. Empty matches every row. */
inline bool matchesSearch (const Entry& e, const juce::String& needle)
{
    const auto n = needle.trim();

    if (n.isEmpty())
        return true;

    juce::String hay = e.name + " " + e.genre + " " + e.use + " " + e.description;

    for (const auto& f : e.feel)
        hay += " " + juce::String::fromUTF8 (f.c_str());

    for (const auto& s : e.styles)
        hay += " " + s;

    for (const auto& p : e.partLines)
        hay += " " + p.name;

    juce::StringArray words;
    words.addTokens (n, " ", "");
    words.removeEmptyStrings();

    for (const auto& w : words)
        if (! hay.containsIgnoreCase (w))
            return false;

    return true;
}

/** The rows of `all` that the search lets through, in their order. */
inline std::vector<Entry> filter (const std::vector<Entry>& all, const juce::String& needle)
{
    std::vector<Entry> out;

    for (const auto& e : all)
        if (matchesSearch (e, needle))
            out.push_back (e);

    return out;
}

// --- Tags: what the tag column of the window filters by  ---------------------------------------------------------------

/** The tag groups. Within a group the ticked tags add up (a song of rock or of pop); between the groups they narrow (and). */
enum class Group { genre, use, tempo, energy, feel, parts, source, lists };

inline constexpr int kNumGroups = 8;
inline constexpr const char* kFavoritesTag = "Favorites"; // the first tag of the Lists group (songlists::kFavorites)

inline const char* groupName (Group g) noexcept
{
    constexpr const char* names[kNumGroups] = { "Genre", "Use", "Tempo", "Energy", "Feel", "Parts", "Source", "Lists" };
    return names[static_cast<int> (g)];
}

using songfacets::tempoBand;   // the bands and labels are shared with Casal's Songs window (common/SongFacets.h)
using songfacets::energyLabel;
using songfacets::partsBand;

/** The tags a song has in a group (none, one or several). */
inline std::vector<std::string> tagsOf (const Entry& e, Group g)
{
    switch (g)
    {
        case Group::genre:  return e.genre.isEmpty() ? std::vector<std::string>() : std::vector<std::string> { e.genre.toStdString() };
        case Group::use:    return e.use.isEmpty() ? std::vector<std::string>() : std::vector<std::string> { e.use.toStdString() };
        case Group::energy: return e.energy <= 0 ? std::vector<std::string>() : std::vector<std::string> { energyLabel (e.energy) };
        case Group::tempo:  return e.bpm <= 0 ? std::vector<std::string>() : std::vector<std::string> { tempoBand (e.bpm) };
        case Group::feel:   return e.feel;
        case Group::parts:  return e.parts <= 0 ? std::vector<std::string>() : std::vector<std::string> { partsBand (e.parts) };
        case Group::source: return { e.factory ? "factory" : "yours" };
        case Group::lists:  return e.lists;
    }

    return {};
}

/** The tags a group offers for this list: the bands in their order for Tempo, Parts and Source; the tags found (alphabetical) for Genre, Use and Feel.
    A feel tag that is also a genre or a use of some song is left out of Feel, so a tag name belongs to one group. */
inline std::vector<std::string> availableTags (const std::vector<Entry>& all, Group g)
{
    switch (g)
    {
        case Group::tempo:  return { "Slow", "Mid", "Fast", "Very fast" };
        case Group::energy: return { "1 calm", "2 easy", "3 medium", "4 driving", "5 intense" };
        case Group::parts:  return { "1 part", "2 to 4 parts", "5 to 8 parts", "9 or more parts" };
        case Group::source: return { "factory", "yours" };
        default: break;
    }

    std::set<std::string> genres, found;

    for (const auto& e : all)
    {
        for (const auto& t : tagsOf (e, Group::genre))
            genres.insert (t);

        for (const auto& t : tagsOf (e, Group::use))
            genres.insert (t);
    }

    for (const auto& e : all)
        for (const auto& t : tagsOf (e, g))
            if (g == Group::genre || g == Group::use || g == Group::lists || genres.count (t) == 0) // a name that is a genre or a use is not a feel
                found.insert (t);

    std::vector<std::string> out { found.begin(), found.end() };

    if (g == Group::lists) // the favourites first, then the user's lists
        std::stable_partition (out.begin(), out.end(), [] (const std::string& t) { return t == "Favorites"; });

    return out;
}

inline bool hasTag (const Entry& e, Group g, const std::string& tag)
{
    const auto tags = tagsOf (e, g);
    return std::find (tags.begin(), tags.end(), tag) != tags.end();
}

/** What the window lets through: the search box and the ticked tags (none ticked in a group = that group does not filter). */
struct Filter
{
    juce::String search;
    std::array<std::set<std::string>, kNumGroups> ticked;

    bool isTicked (Group g, const std::string& tag) const { return ticked[static_cast<std::size_t> (g)].count (tag) != 0; }

    void toggle (Group g, const std::string& tag)
    {
        auto& set = ticked[static_cast<std::size_t> (g)];

        if (set.erase (tag) == 0)
            set.insert (tag);
    }

    void clearTags() { for (auto& set : ticked) set.clear(); }

    bool anyTags() const { return std::any_of (ticked.begin(), ticked.end(), [] (const auto& s) { return ! s.empty(); }); }
    bool any() const { return search.trim().isNotEmpty() || anyTags(); }
};

inline bool matches (const Entry& e, const Filter& f)
{
    if (! matchesSearch (e, f.search))
        return false;

    for (int i = 0; i < kNumGroups; ++i)
    {
        const auto g = static_cast<Group> (i);
        const auto& set = f.ticked[static_cast<std::size_t> (i)];

        if (set.empty())
            continue;

        const auto mine = tagsOf (e, g);

        if (std::none_of (mine.begin(), mine.end(), [&set] (const std::string& t) { return set.count (t) != 0; }))
            return false;
    }

    return true;
}

inline std::vector<Entry> filter (const std::vector<Entry>& all, const Filter& f)
{
    std::vector<Entry> out;

    for (const auto& e : all)
        if (matches (e, f))
            out.push_back (e);

    return out;
}

/** The number a tag shows: how many songs the list would keep with that tag ticked as well (a tag that would empty the list shows 0). */
inline int countWith (const std::vector<Entry>& all, Filter f, Group g, const std::string& tag)
{
    f.ticked[static_cast<std::size_t> (g)].insert (tag);
    return static_cast<int> (filter (all, f).size());
}

// --- The order of the table -----------------------------------------------------------------------------------------------------------

enum class SortKey { name, genre, use, bpm, energy, parts, source };

/** Sorts by a column: the name ignoring case; the genre; the use; the energy and the bpm (a song without one last when ascending); the number of parts; the source (factory
    first). The name breaks every tie, so the order is stable. */
/** What the window remembers between openings and sessions (bug 21): the search, the ticked tags, the column it is sorted by and the direction. */
struct View
{
    Filter filter;
    SortKey key = SortKey::name;
    bool ascending = true;

    bool operator== (const View& o) const
    {
        return filter.search == o.filter.search && filter.ticked == o.filter.ticked && key == o.key && ascending == o.ascending;
    }
};

inline void sortBy (std::vector<Entry>& rows, SortKey key, bool ascending)
{
    std::stable_sort (rows.begin(), rows.end(), [key, ascending] (const Entry& a, const Entry& b)
    {
        int c = 0;

        if (key == SortKey::parts)
            c = a.parts - b.parts;
        else if (key == SortKey::source)
            c = (a.factory ? 0 : 1) - (b.factory ? 0 : 1);
        else if (key == SortKey::genre)
            c = a.genre.compareIgnoreCase (b.genre);
        else if (key == SortKey::use)
            c = a.use.compareIgnoreCase (b.use);
        else if (key == SortKey::energy)
            c = (a.energy > 0 ? a.energy : 100) - (b.energy > 0 ? b.energy : 100);
        else if (key == SortKey::bpm)
            c = (a.bpm > 0 ? a.bpm : 100000) - (b.bpm > 0 ? b.bpm : 100000);

        if (c == 0)
            return ascending ? a.name.compareIgnoreCase (b.name) < 0 : a.name.compareIgnoreCase (b.name) > 0;

        return ascending ? c < 0 : c > 0;
    });
}

/** The song the < and > arrows go to: the next one (direction > 0) or the previous one in the list as the Presets window shows it (its
    search, ticked tags and order), wrapping, and skipping the songs that do not load. From a song that is not in that list (or from none),
    forwards goes to the first and backwards to the last. Returns an index into `all`, or -1 when there is nowhere to go: an empty list, or one
    whose only song is the current one. */
inline int stepFrom (const std::vector<Entry>& all, const View& view, const juce::String& currentName, bool currentFactory, int direction)
{
    auto rows = filter (all, view.filter);
    sortBy (rows, view.key, view.ascending);
    rows.erase (std::remove_if (rows.begin(), rows.end(), [] (const Entry& e) { return e.parts <= 0; }), rows.end());

    const int n = static_cast<int> (rows.size());

    if (n == 0 || direction == 0)
        return -1;

    int at = -1;

    for (int i = 0; i < n; ++i)
        if (rows[static_cast<std::size_t> (i)].name == currentName && rows[static_cast<std::size_t> (i)].factory == currentFactory)
            at = i;

    if (at >= 0 && n == 1)
        return -1;

    const int next = at < 0 ? (direction > 0 ? 0 : n - 1) : (at + (direction > 0 ? 1 : n - 1)) % n;
    const auto& target = rows[static_cast<std::size_t> (next)];

    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].name == target.name && all[i].factory == target.factory)
            return static_cast<int> (i);

    return -1;
}

/** The rows by name, ignoring case; on a tie the factory song first. */
inline std::vector<Entry> sorted (std::vector<Entry> all)
{
    std::stable_sort (all.begin(), all.end(), [] (const Entry& a, const Entry& b)
    {
        if (const int c = a.name.compareIgnoreCase (b.name); c != 0)
            return c < 0;

        return a.factory && ! b.factory;
    });
    return all;
}

} // namespace trado::presetlist
