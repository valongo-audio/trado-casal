#include "check.h"

#include "PresetList.h"

// The rows of the Presets list: the songs in one list, their tags, Delete and the search box.

using namespace trado::presetlist;

namespace
{
Entry song (const char* name, int parts, bool factory = false)
{
    Entry e;
    e.name = juce::String::fromUTF8 (name);
    e.parts = parts;
    e.factory = factory;
    return e;
}

std::vector<juce::String> namesOf (const std::vector<Entry>& v)
{
    std::vector<juce::String> out;

    for (const auto& e : v)
        out.push_back (e.name + (e.factory ? "/f" : "/u"));

    return out;
}
} // namespace

TEST (presetlist_tags_say_the_origin_and_the_number_of_parts)
{
    const auto dot = juce::String::fromUTF8 ("\xc2\xb7");
    CHECK (tagOf (song ("A", 1)) == "1 part");
    CHECK (tagOf (song ("A", 12)) == "12 parts");
    CHECK (tagOf (song ("T", 5, true)) == "factory " + dot + " 5");
    CHECK (tagOf (song ("A", 0)) == "not loadable");
    CHECK (tagOf (song ("T", 0, true)) == "not loadable");
}

TEST (presetlist_the_songs_sort_by_name_ignoring_case_and_a_factory_one_goes_first_on_a_tie)
{
    const auto sortedList = sorted ({ song ("Verse", 1), song ("anthem", 4), song ("Rock", 5), song ("Rock", 7, true), song ("Ballad", 3, true) });
    CHECK (namesOf (sortedList) == (std::vector<juce::String> { "anthem/u", "Ballad/f", "Rock/f", "Rock/u", "Verse/u" }));
    CHECK (sorted ({}).empty());
}

TEST (presetlist_a_factory_song_cannot_be_deleted)
{
    CHECK (canDelete (song ("A", 1)));
    CHECK (canDelete (song ("A", 0)));
    CHECK (! canDelete (song ("T", 3, true)));
}

TEST (presetlist_the_search_finds_a_part_of_the_name)
{
    CHECK (matchesSearch (song ("Funk groove", 1), "GROOVE"));
    CHECK (matchesSearch (song ("Rock", 7, true), "rock"));
    CHECK (matchesSearch (song ("Rock", 7, true), "  "));
    CHECK (matchesSearch (song ("x", 1), ""));
    CHECK (! matchesSearch (song ("Funk", 1), "rock"));
    CHECK (matchesSearch (song ("Canción", 2), juce::String::fromUTF8 ("CANCIÓN").substring (0, 3)) && matchesSearch (song ("Canción", 2), juce::String::fromUTF8 ("ción")));
}

TEST (presetlist_the_filter_keeps_the_rows_the_search_lets_through_in_order)
{
    const std::vector<Entry> all { song ("Rock song", 4), song ("Rock", 7, true), song ("Funk", 1), song ("Funk kit", 2) };
    const auto namesFor = [&all] (const char* needle)
    {
        std::vector<juce::String> v;

        for (const auto& e : filter (all, needle))
            v.push_back (e.name);

        return v;
    };

    CHECK (namesFor ("") == (std::vector<juce::String> { "Rock song", "Rock", "Funk", "Funk kit" }));
    CHECK (namesFor ("rock") == (std::vector<juce::String> { "Rock song", "Rock" }));
    CHECK (namesFor ("FUNK") == (std::vector<juce::String> { "Funk", "Funk kit" }));
    CHECK (namesFor ("nothing").empty());
    CHECK (filter ({}, "x").empty());
}

namespace
{
Entry described (const char* name, int parts, bool factory, const char* genre, int bpm, std::vector<std::string> feel = {})
{
    auto e = song (name, parts, factory);
    e.genre = genre;
    e.bpm = bpm;
    e.feel = std::move (feel);
    return e;
}

std::vector<juce::String> namesIn (const std::vector<Entry>& all, const Filter& f)
{
    std::vector<juce::String> v;

    for (const auto& e : filter (all, f))
        v.push_back (e.name);

    return v;
}

const std::vector<Entry>& library()
{
    static const std::vector<Entry> all {
        described ("Solo", 1, false, "", 0),
        described ("Rock", 9, true, "rock", 125, { "laid-back", "pushed" }),
        described ("Pop", 3, true, "pop", 100, { "pushed" }),
        described ("Funk", 4, false, "funk", 95, { "swing" }),
        described ("Jam", 12, false, "rock", 150, { "laid-back" }) };
    return all;
}
} // namespace

TEST (presetlist_a_tag_group_adds_up_and_the_groups_narrow)
{
    const auto& all = library();
    Filter f;
    CHECK (namesIn (all, f).size() == 5 && ! f.any());

    f.toggle (Group::genre, "rock");
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Rock", "Jam" }));

    f.toggle (Group::genre, "pop"); // rock OR pop
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Rock", "Pop", "Jam" }));

    f.toggle (Group::feel, "laid-back"); // ... AND laid-back
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Rock", "Jam" }));

    f.toggle (Group::tempo, "Fast"); // 120-149
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Rock" }));
    f.toggle (Group::tempo, "Fast");
    f.toggle (Group::tempo, "Very fast"); // from 150
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Jam" }));

    f.clearTags();
    f.toggle (Group::source, "yours");
    f.toggle (Group::parts, "1 part");
    f.toggle (Group::parts, "2 to 4 parts");
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Solo", "Funk" }));
    f.toggle (Group::parts, "1 part");
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Funk" }));
    f.search = "fun";
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "Funk" }) && f.any() && f.anyTags());

    // A song without a bpm or a genre is in no tempo band and no genre: ticking one leaves it out.
    Filter g;
    g.toggle (Group::tempo, "Slow");
    CHECK (namesIn (all, g).empty());
}

TEST (presetlist_the_bands_cut_where_the_names_say)
{
    CHECK (std::string (tempoBand (0)).empty() && std::string (tempoBand (89)) == "Slow" && std::string (tempoBand (90)) == "Mid"
           && std::string (tempoBand (119)) == "Mid" && std::string (tempoBand (120)) == "Fast" && std::string (tempoBand (149)) == "Fast"
           && std::string (tempoBand (150)) == "Very fast");
    CHECK (std::string (partsBand (1)) == "1 part" && std::string (partsBand (4)) == "2 to 4 parts" && std::string (partsBand (5)) == "5 to 8 parts"
           && std::string (partsBand (8)) == "5 to 8 parts" && std::string (partsBand (9)) == "9 or more parts" && std::string (partsBand (0)).empty());
}

TEST (presetlist_use_and_energy_are_groups_too)
{
    auto a = described ("A", 5, true, "rock", 120);
    a.use = "live";
    a.energy = 5;
    auto b = described ("B", 5, true, "pop", 100);
    b.use = "background";
    b.energy = 2;
    const std::vector<Entry> all { a, b, described ("C", 5, false, "pop", 0) };

    Filter f;
    f.toggle (Group::use, "live");
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "A" }));
    f.toggle (Group::use, "background");
    f.toggle (Group::energy, "2 easy");
    CHECK (namesIn (all, f) == (std::vector<juce::String> { "B" }));

    CHECK (availableTags (all, Group::use) == (std::vector<std::string> { "background", "live" }));
    CHECK (availableTags (all, Group::energy).size() == 5 && std::string (energyLabel (3)) == "3 medium" && std::string (energyLabel (0)).empty());
    CHECK (matchesSearch (a, "live") && ! matchesSearch (b, "live"));

    // A feel tag that is also a use is not offered as a feel.
    auto c = described ("D", 5, true, "pop", 100, { "live", "swing" });
    CHECK (availableTags ({ a, c }, Group::feel) == (std::vector<std::string> { "swing" }));

    std::vector<Entry> v { a, b, described ("C", 5, false, "pop", 0) };
    sortBy (v, SortKey::energy, true);
    CHECK (namesOf (v) == (std::vector<juce::String> { "B/u", "A/f", "C/u" }) || namesOf (v) == (std::vector<juce::String> { "B/f", "A/f", "C/u" }));
    sortBy (v, SortKey::use, true);
    CHECK (v.front().use.isEmpty()); // an empty use sorts first
}

TEST (presetlist_a_group_offers_its_bands_or_the_tags_the_list_has)
{
    const auto& all = library();
    CHECK (availableTags (all, Group::genre) == (std::vector<std::string> { "funk", "pop", "rock" }));
    CHECK (availableTags (all, Group::feel) == (std::vector<std::string> { "laid-back", "pushed", "swing" }));
    CHECK (availableTags (all, Group::tempo).size() == 4 && availableTags (all, Group::parts).size() == 4 && availableTags (all, Group::source).size() == 2);

    // A feel tag that is a genre of some song belongs to Genre only.
    auto more = all;
    more.push_back (described ("X", 2, true, "metal", 140, { "rock", "double-kick" }));
    CHECK (availableTags (more, Group::feel) == (std::vector<std::string> { "double-kick", "laid-back", "pushed", "swing" }));
}

TEST (presetlist_a_tag_shows_what_the_list_would_keep_with_it_ticked_too)
{
    const auto& all = library();
    Filter f;
    CHECK (countWith (all, f, Group::genre, "rock") == 2 && countWith (all, f, Group::feel, "pushed") == 2 && countWith (all, f, Group::tempo, "Mid") == 2);
    CHECK (countWith (all, f, Group::source, "factory") == 2 && countWith (all, f, Group::source, "yours") == 3);

    f.toggle (Group::source, "yours");
    CHECK (countWith (all, f, Group::genre, "rock") == 1);       // Jam
    CHECK (countWith (all, f, Group::source, "factory") == 5);   // the group adds up
    f.toggle (Group::genre, "funk");
    CHECK (countWith (all, f, Group::genre, "rock") == 2);       // funk or rock, yours: Funk, Jam
}

TEST (presetlist_the_search_looks_in_genre_description_feel_styles_and_parts_and_every_word_must_match)
{
    auto e = described ("Beach Bar at Dusk", 9, true, "reggae", 78, { "laid-back" });
    e.description = "A slow one-drop for the evening.";
    e.styles = { "Reggae · Beach Bar" };
    PartLine p;
    p.name = "Dub break";
    e.partLines.push_back (p);

    CHECK (matchesSearch (e, "reggae") && matchesSearch (e, "one-drop") && matchesSearch (e, "laid") && matchesSearch (e, "dub") && matchesSearch (e, "beach bar"));
    CHECK (matchesSearch (e, "REGGAE laid-back") && ! matchesSearch (e, "reggae metal") && ! matchesSearch (e, "zzz"));
}

TEST (presetlist_the_table_sorts_by_a_column_and_the_name_breaks_the_ties)
{
    std::vector<Entry> v { song ("b", 3), song ("A", 3, true), song ("c", 1), song ("D", 7, true) };

    sortBy (v, SortKey::name, true);
    CHECK (namesOf (v) == (std::vector<juce::String> { "A/f", "b/u", "c/u", "D/f" }));
    sortBy (v, SortKey::name, false);
    CHECK (namesOf (v) == (std::vector<juce::String> { "D/f", "c/u", "b/u", "A/f" }));
    sortBy (v, SortKey::parts, true);
    CHECK (namesOf (v) == (std::vector<juce::String> { "c/u", "A/f", "b/u", "D/f" }));
    sortBy (v, SortKey::parts, false);
    CHECK (namesOf (v) == (std::vector<juce::String> { "D/f", "b/u", "A/f", "c/u" }));
    sortBy (v, SortKey::source, true);
    CHECK (namesOf (v) == (std::vector<juce::String> { "A/f", "D/f", "b/u", "c/u" }));
}

TEST (presetlist_the_table_sorts_by_genre_and_by_bpm_with_the_songs_without_one_last)
{
    std::vector<Entry> v { described ("b", 3, false, "rock", 0), described ("A", 3, true, "pop", 120), described ("c", 1, false, "funk", 90), described ("D", 7, true, "rock", 120) };

    sortBy (v, SortKey::genre, true);
    CHECK (namesOf (v) == (std::vector<juce::String> { "c/u", "A/f", "b/u", "D/f" }));
    sortBy (v, SortKey::bpm, true);
    CHECK (namesOf (v) == (std::vector<juce::String> { "c/u", "A/f", "D/f", "b/u" }));
    sortBy (v, SortKey::bpm, false);
    CHECK (namesOf (v) == (std::vector<juce::String> { "b/u", "D/f", "A/f", "c/u" }));
}

TEST (presetlist_arrows_walk_the_shown_list_wrap_and_skip_what_does_not_load)
{
    // As listPresets gives them: by name. "Broken" does not load.
    const auto all = sorted ({ song ("Alpha", 2, true), song ("Beta", 4), song ("Broken", 0), song ("Gamma", 1, true) });
    const auto nameAt = [&all] (int i) { return i < 0 ? juce::String ("-") : all[static_cast<std::size_t> (i)].name; };
    View view;

    CHECK (nameAt (stepFrom (all, view, "Alpha", true, 1)) == "Beta");
    CHECK (nameAt (stepFrom (all, view, "Beta", false, 1)) == "Gamma");   // "Broken" is skipped
    CHECK (nameAt (stepFrom (all, view, "Gamma", true, 1)) == "Alpha");   // wraps
    CHECK (nameAt (stepFrom (all, view, "Alpha", true, -1)) == "Gamma");
    CHECK (nameAt (stepFrom (all, view, {}, false, 1)) == "Alpha");       // no song yet
    CHECK (nameAt (stepFrom (all, view, {}, false, -1)) == "Gamma");
    CHECK (nameAt (stepFrom (all, view, "Alpha", false, 1)) == "Alpha");  // a song of yours with that name is not in the list

    view.ascending = false; // the order of the table is the order of the arrows
    CHECK (nameAt (stepFrom (all, view, "Gamma", true, 1)) == "Beta");

    view = {};
    view.filter.toggle (Group::source, "factory"); // so are the ticked tags
    CHECK (nameAt (stepFrom (all, view, "Alpha", true, 1)) == "Gamma");
    CHECK (nameAt (stepFrom (all, view, "Beta", false, 1)) == "Alpha");   // filtered out: forwards goes to the first

    view.filter.search = "alpha";
    CHECK (stepFrom (all, view, "Alpha", true, 1) == -1);                 // the only one is the current one
    view.filter.search = "zzz";
    CHECK (stepFrom (all, view, "Alpha", true, 1) == -1);
    CHECK (stepFrom ({}, View(), {}, false, 1) == -1);
}
