#pragma once

// The style window's filter: where the styles come from, the search text, the ticked tags and the order of the table. The
// processor's EditorMemory keeps one for the whole session (not saved with the project), so it survives closing the window or the editor,
// and the Drummer panel's previous / next buttons walk the very list the window shows, in its order. Message thread only.
//
// Tags come in groups (a table here, not part of the style schema): genre, tempo, feel and flavor; a tag the table does not know (one a
// user put in a style of their own) goes to "other". Ticked tags of one group are alternatives (any of them); ticked tags of different
// groups all have to match: "hip-hop or funk" and "slow".

#include "Library.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace trado::style
{

/** Where a style comes from: the factory catalogue, the user's folder or the loaded song's own styles. */
enum class Origin { factory, yours, song };

inline Origin originOf (const LibraryEntry& e) noexcept { return e.fromSong ? Origin::song : e.fromUser ? Origin::yours : Origin::factory; }

/** The origin chips: each one is lit or not and they combine (Song + Factory at once). None lit is "All". */
struct Sources
{
    bool factory = false, yours = false, song = false;

    bool any() const noexcept { return factory || yours || song; }

    bool allows (Origin o) const noexcept
    {
        return ! any() || (o == Origin::factory ? factory : o == Origin::yours ? yours : song);
    }
};

enum class TagGroup { genre, tempo, feel, flavor, other };

inline constexpr int kNumTagGroups = 5;

/** The column the table is sorted by. */
enum class SortKey { name, genre, tempo, feel, swing, pieces };

inline const char* groupName (TagGroup g)
{
    switch (g)
    {
        case TagGroup::genre:  return "Genre";
        case TagGroup::tempo:  return "Tempo";
        case TagGroup::feel:   return "Feel";
        case TagGroup::flavor: return "Flavor";
        case TagGroup::other:  return "Other";
    }

    return "";
}

/** The group of a tag: the factory catalogue's genres, tempos, feels and flavors; anything else is "other". */
inline TagGroup groupOf (const std::string& tag)
{
    static const char* const genres[] = { "pop", "rock", "hip-hop", "rnb", "ballad", "house", "electro", "soul", "funk", "reggae", "breakbeat",
                                          "latin", "metal", "country", "edm", "punk", "techno", "disco", "jazz", "blues" };
    static const char* const tempos[] = { "slow", "mid", "fast" };
    static const char* const feels[] = { "swing", "straight", "syncopated", "half-time", "four-on-the-floor", "double-kick", "laid-back", "pushed" };
    static const char* const flavors[] = { "electronic", "song" };

    auto in = [&] (const auto& list) { return std::any_of (std::begin (list), std::end (list), [&] (const char* t) { return tag == t; }); };

    if (in (genres))  return TagGroup::genre;
    if (in (tempos))  return TagGroup::tempo;
    if (in (feels))   return TagGroup::feel;
    if (in (flavors)) return TagGroup::flavor;
    return TagGroup::other;
}

struct StyleFilter
{
    Sources sources;               // none lit = every origin
    std::string search;            // UTF-8; matched without case against the name, the description and the tags
    std::vector<std::string> tags; // per group a style must have one of the ticked ones, and that for every group with a ticked tag
    std::vector<std::string> character; // Explore: alternatives across the character tags
    std::uint32_t pieces = 0;           // Explore: styles with every selected piece
    SortKey sortKey = SortKey::name;
    bool ascending = true;

    bool isActive() const { return sources.any() || ! juce::String::fromUTF8 (search.c_str()).trim().isEmpty() || ! tags.empty() || ! character.empty() || pieces != 0; }
};

inline bool hasTagIn (const std::vector<std::string>& tags, const std::string& tag)
{
    return std::find (tags.begin(), tags.end(), tag) != tags.end();
}

inline bool hasTag (const Style& st, const std::string& tag)
{
    return hasTagIn (st.tags, tag);
}

/** Does the style satisfy the ticked tags of every group but `skip`? (`skip` = nothing: of every group.) */
inline bool passesTags (const Style& st, const StyleFilter& f, const TagGroup* skip = nullptr)
{
    for (int g = 0; g < kNumTagGroups; ++g)
    {
        const auto group = static_cast<TagGroup> (g);

        if (skip != nullptr && *skip == group)
            continue;

        bool any = false, satisfied = false;

        for (const auto& t : f.tags)
            if (groupOf (t) == group)
            {
                any = true;
                satisfied = satisfied || hasTag (st, t);
            }

        if (any && ! satisfied)
            return false;
    }

    return true;
}

/** Whether `e` passes the source, the search and the ticked tags. With `skip`, the ticked tags of that group are left out (what the
    window counts to say how many styles a tag of that group would give). */
inline bool passes (const LibraryEntry& e, const StyleFilter& f, const TagGroup* skip = nullptr)
{
    if (! f.sources.allows (originOf (e)))
        return false;

    const auto needle = juce::String::fromUTF8 (f.search.c_str()).trim();
    auto contains = [&] (const std::string& text) { return juce::String::fromUTF8 (text.c_str()).containsIgnoreCase (needle); };

    const auto material = f.pieces != 0 || needle.isNotEmpty() ? piecesWithMaterial (e.style) : 0u;
    bool pieceMatches = false;
    if (needle.isNotEmpty())
        for (int i = 0; i < kNumPieces; ++i)
            if ((material & (1u << i)) != 0 && contains (pieceName (static_cast<Piece> (i)))) pieceMatches = true;
    if (needle.isNotEmpty() && ! contains (e.style.name.empty() ? e.style.id : e.style.name) && ! contains (e.style.description)
        && std::none_of (e.style.tags.begin(), e.style.tags.end(), contains) && ! pieceMatches)
        return false;

    if (f.pieces != 0 && (material & f.pieces) != f.pieces) return false; // every ticked piece (AND)
    if (! f.character.empty() && std::none_of (f.character.begin(), f.character.end(), [&] (const std::string& tag) { return hasTag (e.style, tag); }))
        return false;
    return passesTags (e.style, f, skip);
}

/** How many styles the list would keep if `tag` were ticked (and the other ticked tags of its group too, as alternatives of it): the
    number the window prints on the tag. Zero greys it out. */
inline int countWithTag (const Library& lib, const StyleFilter& f, const std::string& tag)
{
    const auto group = groupOf (tag);
    int n = 0;

    for (const auto& e : lib.styles)
        n += passes (e, f, &group) && hasTag (e.style, tag) ? 1 : 0;

    return n;
}

/** The tags the library has in group `g`: in alphabetical order, the tempos as slow, mid, fast (then the rest). */
inline std::vector<std::string> tagsOfGroup (const Library& lib, TagGroup g)
{
    std::vector<std::string> out;

    for (const auto& e : lib.styles)
        for (const auto& t : e.style.tags)
            if (groupOf (t) == g && ! hasTagIn (out, t))
                out.push_back (t);

    std::sort (out.begin(), out.end());

    if (g == TagGroup::tempo)
    {
        auto rank = [] (const std::string& t) { return t == "slow" ? 0 : t == "mid" ? 1 : t == "fast" ? 2 : 3; };
        std::stable_sort (out.begin(), out.end(), [&] (const std::string& a, const std::string& b) { return rank (a) < rank (b); });
    }

    return out;
}

/** The tags of a style that belong to group `g`, joined with ", " ("" = none): what the Genre, Tempo and Feel columns show. */
inline std::string tagsOfStyle (const Style& st, TagGroup g)
{
    std::string out;

    for (const auto& t : st.tags)
        if (groupOf (t) == g)
            out += (out.empty() ? "" : ", ") + t;

    return out;
}

/** The swing a style suggests, 50 (straight) when it gives none. */
inline int swingOf (const Style& st)
{
    return st.suggested.swing ? *st.suggested.swing : 50;
}

/** How many of the kit's pieces the style has material for. */
inline int piecesOf (const Style& st)
{
    int n = 0;

    for (auto v = piecesWithMaterial (st); v != 0; v &= v - 1)
        ++n;

    return n;
}

/** Indices into lib.styles of the styles that pass, in the order of the table: by the sort column (ties keep the library's order,
    which is by name), ascending or not. */
inline std::vector<std::size_t> filtered (const Library& lib, const StyleFilter& f)
{
    std::vector<std::size_t> out;

    for (std::size_t i = 0; i < lib.styles.size(); ++i)
        if (passes (lib.styles[i], f))
            out.push_back (i);

    auto text = [&] (const Style& st) -> std::string
    {
        switch (f.sortKey)
        {
            case SortKey::genre: return tagsOfStyle (st, TagGroup::genre);
            case SortKey::tempo: return tagsOfStyle (st, TagGroup::tempo);
            case SortKey::feel:  return tagsOfStyle (st, TagGroup::feel);
            case SortKey::name:
            case SortKey::swing:
            case SortKey::pieces: return {};
        }

        return {};
    };

    auto less = [&] (std::size_t a, std::size_t b)
    {
        const auto& x = lib.styles[a].style;
        const auto& y = lib.styles[b].style;

        switch (f.sortKey)
        {
            case SortKey::swing:  return swingOf (x) < swingOf (y);
            case SortKey::pieces: return piecesOf (x) < piecesOf (y);
            case SortKey::name:   return false; // the library's order
            case SortKey::genre:
            case SortKey::tempo:
            case SortKey::feel:
                return juce::String::fromUTF8 (text (x).c_str()).compareIgnoreCase (juce::String::fromUTF8 (text (y).c_str())) < 0;
        }

        return false;
    };

    std::stable_sort (out.begin(), out.end(), [&] (std::size_t a, std::size_t b) { return f.ascending ? less (a, b) : less (b, a); });

    if (f.sortKey == SortKey::name && ! f.ascending)
        std::reverse (out.begin(), out.end());

    return out;
}

/** 1-based place of `id` in the filtered list; 0 if it is not there. */
inline int positionOf (const Library& lib, const StyleFilter& f, const std::string& id)
{
    const auto list = filtered (lib, f);

    for (std::size_t i = 0; i < list.size(); ++i)
        if (lib.styles[list[i]].style.id == id)
            return static_cast<int> (i) + 1;

    return 0;
}

/** The style `step` places away from `id` in the filtered list, wrapping round at the ends. From a style that is not in the list,
    a step forward gives the first and a step back the last. "" when the list is empty. */
inline std::string neighbour (const Library& lib, const StyleFilter& f, const std::string& id, int step)
{
    const auto list = filtered (lib, f);

    if (list.empty())
        return {};

    const int n = static_cast<int> (list.size());
    const int at = positionOf (lib, f, id) - 1;
    const int next = at < 0 ? (step > 0 ? 0 : n - 1) : ((at + step) % n + n) % n;
    return lib.styles[list[static_cast<std::size_t> (next)]].style.id;
}

/** After the library is read again: a ticked tag that no style has any more would hide everything. */
inline void dropMissingTags (StyleFilter& f, const Library& lib)
{
    f.tags.erase (std::remove_if (f.tags.begin(), f.tags.end(), [&] (const std::string& t)
                                  {
                                      return std::none_of (lib.styles.begin(), lib.styles.end(),
                                                           [&] (const LibraryEntry& e) { return hasTag (e.style, t); });
                                  }),
                  f.tags.end());
    f.character.erase (std::remove_if (f.character.begin(), f.character.end(), [&] (const std::string& t)
                                      { return std::none_of (lib.styles.begin(), lib.styles.end(), [&] (const LibraryEntry& e) { return hasTag (e.style, t); }); }),
                       f.character.end());
}

} // namespace trado::style
