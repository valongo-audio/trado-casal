#include "check.h"

#include "StyleFilter.h"

using namespace trado::style;

namespace
{
LibraryEntry entry (const std::string& id, const std::string& name, std::vector<std::string> tags, bool fromUser,
                    const std::string& description = {})
{
    LibraryEntry e;
    e.style.id = id;
    e.style.name = name;
    e.style.description = description;
    e.style.tags = std::move (tags);
    e.fromUser = fromUser;
    return e;
}

// In the library's order (by name), as loadLibrary leaves it.
Library sample()
{
    Library lib;
    lib.styles.push_back (entry ("house", "House", { "house", "fast", "ride" }, false, "Four on the floor"));
    lib.styles.push_back (entry ("md-rock-cali", "MD Rock · Cali (96)", { "rock", "mid", "ride", "modo" }, true));
    lib.styles.push_back (entry ("md-rock-lenny", "MD Rock · Lenny (91)", { "rock", "mid", "ride", "modo" }, true));
    lib.styles.push_back (entry ("md-rock-blind", "MD Rock · Blind (91)", { "rock", "mid", "modo" }, true));
    lib.styles.push_back (entry ("rock", "Rock", { "rock", "mid", "ride" }, false));
    return lib;
}

std::vector<std::string> ids (const Library& lib, const StyleFilter& f)
{
    std::vector<std::string> out;

    for (const auto i : filtered (lib, f))
        out.push_back (lib.styles[i].style.id);

    return out;
}
} // namespace

TEST (stylefilter_every_ticked_tag_and_the_source_and_the_search)
{
    const auto lib = sample();
    StyleFilter f;
    CHECK (! f.isActive() && filtered (lib, f).size() == 5);

    f.tags = { "rock", "ride" };
    CHECK (f.isActive());
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-cali", "md-rock-lenny", "rock" }));

    f.sources.factory = true;
    CHECK (ids (lib, f) == (std::vector<std::string> { "rock" }));

    f.sources = {};
    f.sources.yours = true;
    f.search = "  LENNY ";
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-lenny" }));

    // The search also finds the description and the tags.
    f = {};
    f.search = "floor";
    CHECK (ids (lib, f) == (std::vector<std::string> { "house" }));
    f.search = "modo";
    CHECK (filtered (lib, f).size() == 3);

    f = {};
    f.search = "   ";
    CHECK (! f.isActive());

}

TEST (stylefilter_tags_of_one_group_are_alternatives_and_groups_all_apply)
{
    auto lib = sample();
    lib.styles[0].style.tags = { "house", "fast", "four-on-the-floor" };
    lib.styles[1].style.tags = { "rock", "mid", "swing", "ride" };
    lib.styles[2].style.tags = { "funk", "mid", "swing" };
    lib.styles[3].style.tags = { "funk", "slow" };
    lib.styles[4].style.tags = { "rock", "fast" };

    StyleFilter f;
    f.tags = { "rock", "funk" }; // two genres: either
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-cali", "md-rock-lenny", "md-rock-blind", "rock" }));

    f.tags.push_back ("mid"); // another group: both
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-cali", "md-rock-lenny" }));

    f.tags.push_back ("slow"); // two tempos: either
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-cali", "md-rock-lenny", "md-rock-blind" }));

    // A tag the table does not know is its own group.
    f = {};
    f.tags = { "ride" };
    CHECK (groupOf ("ride") == TagGroup::other && groupOf ("hip-hop") == TagGroup::genre && groupOf ("half-time") == TagGroup::feel
           && groupOf ("laid-back") == TagGroup::feel && groupOf ("pushed") == TagGroup::feel);
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-cali" }));
}

TEST (stylefilter_explore_character_tags_are_alternatives_across_legacy_groups)
{
    auto lib = sample();
    lib.styles[0].style.tags = { "house", "swing" };
    lib.styles[1].style.tags = { "house", "ride" };
    lib.styles[2].style.tags = { "rock", "ride" };
    StyleFilter filter;
    filter.tags = { "house" };
    filter.character = { "swing", "ride" };
    CHECK (ids (lib, filter) == (std::vector<std::string> { "house", "md-rock-cali" }));
    filter.character = { "ride" };
    CHECK (ids (lib, filter) == (std::vector<std::string> { "md-rock-cali" }));
    filter.character = { "missing" };
    dropMissingTags (filter, lib);
    CHECK (filter.character.empty());
}

TEST (stylefilter_explore_finds_styles_by_piece)
{
    auto lib = sample();
    AnchorLevel kick, snare;
    kick.pattern.push_back ({ "kick", "|x---------------|" });
    snare.pattern.push_back ({ "snare", "|----x-----------|" });
    lib.styles[0].style.anchor.push_back (kick);
    lib.styles[1].style.anchor.push_back (snare);
    StyleFilter filter;
    filter.pieces = 1u << static_cast<int> (Piece::kick);
    CHECK (ids (lib, filter) == (std::vector<std::string> { "house" }));
    filter.pieces |= 1u << static_cast<int> (Piece::snare);
    CHECK (ids (lib, filter).empty()); // ticked pieces are ANDed: no style has both
    lib.styles[0].style.anchor.push_back (snare);
    CHECK (ids (lib, filter) == (std::vector<std::string> { "house" }));
    filter = {};
    filter.search = "snare";
    CHECK (ids (lib, filter) == (std::vector<std::string> { "house", "md-rock-cali" }));
}

TEST (stylefilter_counts_say_what_a_tag_would_give)
{
    auto lib = sample();
    lib.styles[0].style.tags = { "house", "fast" };
    lib.styles[1].style.tags = { "rock", "mid" };
    lib.styles[2].style.tags = { "rock", "slow" };
    lib.styles[3].style.tags = { "funk", "mid" };
    lib.styles[4].style.tags = { "rock", "mid" };

    StyleFilter f;
    CHECK (countWithTag (lib, f, "rock") == 3 && countWithTag (lib, f, "mid") == 3 && countWithTag (lib, f, "techno") == 0);

    // With rock ticked, another genre is counted on its own (it would replace nothing: it is an alternative), the tempos only among rocks.
    f.tags = { "rock" };
    CHECK (countWithTag (lib, f, "funk") == 1);
    CHECK (countWithTag (lib, f, "mid") == 2 && countWithTag (lib, f, "slow") == 1 && countWithTag (lib, f, "fast") == 0);

    f.sources.yours = true;
    CHECK (countWithTag (lib, f, "rock") == 2);

    CHECK (tagsOfGroup (lib, TagGroup::genre) == (std::vector<std::string> { "funk", "house", "rock" }));
    CHECK (tagsOfGroup (lib, TagGroup::tempo) == (std::vector<std::string> { "slow", "mid", "fast" }));
    CHECK (tagsOfStyle (lib.styles[0].style, TagGroup::tempo) == "fast" && tagsOfStyle (lib.styles[0].style, TagGroup::feel).empty());
}

TEST (stylefilter_sorts_by_the_column_and_keeps_the_library_order_on_ties)
{
    auto lib = sample(); // house, cali, lenny, blind, rock
    lib.styles[0].style.tags = { "house", "fast" };
    lib.styles[1].style.tags = { "rock", "mid" };
    lib.styles[2].style.tags = { "funk", "mid" };
    lib.styles[3].style.tags = { "rock", "slow" };
    lib.styles[4].style.tags = { "pop", "mid" };
    lib.styles[1].style.suggested.swing = 62;
    lib.styles[3].style.suggested.swing = 55;

    StyleFilter f;
    f.sortKey = SortKey::genre;
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-lenny", "house", "rock", "md-rock-cali", "md-rock-blind" }));

    f.ascending = false;
    CHECK (ids (lib, f) == (std::vector<std::string> { "md-rock-cali", "md-rock-blind", "rock", "house", "md-rock-lenny" }));

    f.sortKey = SortKey::tempo;
    f.ascending = true;
    CHECK (ids (lib, f) == (std::vector<std::string> { "house", "md-rock-cali", "md-rock-lenny", "rock", "md-rock-blind" }));

    f.sortKey = SortKey::swing; // 50 when the style gives none
    CHECK (ids (lib, f) == (std::vector<std::string> { "house", "md-rock-lenny", "rock", "md-rock-blind", "md-rock-cali" }));

    f.sortKey = SortKey::name;
    f.ascending = false;
    CHECK (ids (lib, f) == (std::vector<std::string> { "rock", "md-rock-blind", "md-rock-lenny", "md-rock-cali", "house" }));

    // The walk of the previous / next buttons follows the table's order.
    f.ascending = true;
    f.sortKey = SortKey::swing;
    CHECK (neighbour (lib, f, "house", 1) == "md-rock-lenny" && neighbour (lib, f, "md-rock-cali", 1) == "house");
}

TEST (stylefilter_neighbour_walks_the_filtered_list_and_wraps)
{
    const auto lib = sample();
    StyleFilter f;
    f.tags = { "rock", "ride" }; // md-rock-cali, md-rock-lenny, rock

    CHECK (positionOf (lib, f, "md-rock-lenny") == 2 && positionOf (lib, f, "house") == 0);
    CHECK (neighbour (lib, f, "md-rock-cali", 1) == "md-rock-lenny");
    CHECK (neighbour (lib, f, "md-rock-lenny", -1) == "md-rock-cali");
    CHECK (neighbour (lib, f, "rock", 1) == "md-rock-cali");   // past the end: the first
    CHECK (neighbour (lib, f, "md-rock-cali", -1) == "rock");  // before the first: the last

    // From a style the list does not hold (or none): forward is the first, back the last.
    CHECK (neighbour (lib, f, "house", 1) == "md-rock-cali");
    CHECK (neighbour (lib, f, "", -1) == "rock");

    f.tags = { "techno" };
    CHECK (neighbour (lib, f, "rock", 1).empty());

    // A list of one: the step lands on the style in use.
    f.tags = { "house" };
    CHECK (neighbour (lib, f, "house", 1) == "house");
}

TEST (stylefilter_reload_drops_the_tags_no_style_has)
{
    const auto lib = sample();
    StyleFilter f;
    f.tags = { "rock", "gone", "ride" };
    dropMissingTags (f, lib);
    CHECK (f.tags == (std::vector<std::string> { "rock", "ride" }));
}

TEST (stylefilter_the_origin_chips_combine_and_none_lit_is_all)
{
    auto lib = sample();                              // three of the user's, two factory
    lib.styles[1].fromSong = true;                    // one of the song's own (not from the user's folder)
    lib.styles[1].fromUser = false;

    StyleFilter f;
    const auto all = filtered (lib, f).size();
    CHECK (all == lib.styles.size() && ! f.isActive() && ! f.sources.any());

    f.sources.song = true;
    CHECK (f.isActive() && filtered (lib, f).size() == 1);

    f.sources.factory = true;                         // Song + Factory at once
    std::size_t factory = 0;
    for (const auto& e : lib.styles)
        factory += originOf (e) == Origin::factory ? 1 : 0;
    CHECK (filtered (lib, f).size() == factory + 1);

    f.sources.yours = true;                           // all three lit shows everything, but the chips are still on
    CHECK (filtered (lib, f).size() == all && f.isActive());

    f.sources = {};
    f.sources.yours = true;
    for (const auto i : filtered (lib, f))
        CHECK (originOf (lib.styles[i]) == Origin::yours);
}
