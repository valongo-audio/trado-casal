#include "check.h"

#include "BrowserFilter.h"
#include "CasalExplore.h"

namespace
{
using browser::Entry;

std::vector<Entry> sample()
{
    Entry a, b, c, d;
    a.id = "canon"; a.name = "Canon"; a.group = "pop"; a.tags = { "calm", "loop" }; a.text = "Canon in D (Pachelbel)";
    b.id = "andalusian"; b.name = "Andalusian"; b.group = "rock"; b.tags = { "dark", "loop" }; b.text = "Hit the Road Jack (Ray Charles)";
    c.id = "autumn"; c.name = "Autumn Leaves"; c.group = "jazz"; c.tags = { "calm" }; c.fitsKey = false;
    d.id = "mine"; d.name = "My own"; d.group = "pop"; d.origin = browser::Origin::yours; d.forPart = true;
    return { a, b, c, d };
}
} // namespace

TEST (casal_browser_search_origin_and_fits_the_key)
{
    const auto e = sample();
    browser::Filter f;
    CHECK (browser::apply (e, f).size() == 4);

    f.search = "pachelbel";                                   // the text of an entry (a song, an artist)
    CHECK (browser::apply (e, f) == std::vector<std::size_t> { 0 });
    f.search = "ROAD  charles";                               // every word, any case, anywhere
    CHECK (browser::apply (e, f) == std::vector<std::size_t> { 1 });
    f.search = "jazz leaves";                                 // name and group
    CHECK (browser::apply (e, f) == std::vector<std::size_t> { 2 });
    f.search = "nothing here";
    CHECK (browser::apply (e, f).empty());

    f = {};
    f.yours = true;
    CHECK (browser::apply (e, f) == std::vector<std::size_t> { 3 });
    f.factory = true;                                          // chips combine
    CHECK (browser::apply (e, f).size() == 4);
    f = {};
    f.fitsKey = true;
    CHECK (browser::apply (e, f).size() == 3 && browser::apply (e, f)[2] != 2);
    f = {};
    f.forPartOnly = true;
    CHECK (browser::apply (e, f) == std::vector<std::size_t> { 3 });
}

TEST (casal_browser_search_finds_facet_values)
{
    auto entries = sample();
    entries[0].facets = { { "Type", { "Arpeggio" } }, { "Character", { "Warm" } } };
    browser::Filter filter;
    filter.search = "arpeggio WARM pop";
    CHECK (browser::apply (entries, filter) == std::vector<std::size_t> { 0 });
    filter.search = "arpeggio cold";
    CHECK (browser::apply (entries, filter).empty());
}

TEST (casal_explore_character_aliases_and_triplet_rate)
{
    casal::Style style;
    style.tags = { "fingerpicking", "warm", "other" };
    style.rate = 4;
    const auto tags = casal::explore::character (style);
    const auto has = [&] (const char* tag) { return std::find (tags.begin(), tags.end(), tag) != tags.end(); };
    CHECK (has ("Picked"));
    CHECK (has ("Warm"));
    CHECK (has ("Triplets"));
    CHECK (! has ("Dark"));
}

// The Character vocabulary is closed (E71.3d, docs/DATA-AUTHORING.md): what a style shows under Character is always one of the labels of the table,
// and no factory style is left without any, because it would not be found under Character.
TEST (casal_explore_character_vocabulary_is_closed_and_covers_the_factory_styles)
{
    const auto vocabulary = casal::explore::characterVocabulary();
    CHECK (vocabulary.size() == 24);
    for (std::size_t i = 0; i < vocabulary.size(); ++i)
        for (std::size_t j = i + 1; j < vocabulary.size(); ++j)
            CHECK (vocabulary[i] != vocabulary[j]);
    for (const auto& pair : casal::explore::characterAliases())
    {
        std::istringstream words (pair.second);
        std::vector<std::string> seen;
        std::string word;
        while (words >> word)
        {
            CHECK (std::find (seen.begin(), seen.end(), word) == seen.end()); // a word twice in one label
            seen.push_back (word);
        }
        CHECK (! seen.empty());
    }
    const auto& styles = casal::factoryStyles();
    for (int i = 0; i < styles.size(); ++i)
    {
        const auto labels = casal::explore::character (styles.items[(size_t) i]);
        if (labels.empty())
            std::fprintf (stderr, "style %s has no Character label: add one of its tags to the table of aliases\n", styles.names.id[(size_t) i].c_str());
        CHECK (! labels.empty());
        for (std::size_t a = 0; a < labels.size(); ++a)
        {
            CHECK (std::find (vocabulary.begin(), vocabulary.end(), labels[a]) != vocabulary.end());
            for (std::size_t b = a + 1; b < labels.size(); ++b)
                CHECK (labels[a] != labels[b]);
        }
    }
}

TEST (casal_browser_tags_are_alternatives_inside_a_group_and_all_across_groups)
{
    const auto e = sample();
    browser::Filter f;
    browser::toggle (f, false, "calm");
    CHECK (browser::apply (e, f).size() == 2);                 // canon and autumn
    browser::toggle (f, false, "dark");                        // calm OR dark
    CHECK (browser::apply (e, f).size() == 3);
    browser::toggle (f, true, "pop");                          // AND pop
    CHECK (browser::apply (e, f) == std::vector<std::size_t> { 0 });
    browser::toggle (f, true, "pop");                          // unticked again
    CHECK (browser::apply (e, f).size() == 3);

    // The column: every category and tag with the entries it would leave; ticked ones are marked.
    browser::Filter g;
    browser::toggle (g, false, "loop");
    const auto column = browser::tagColumn (e, g);
    const auto find = [&] (bool group, const char* tag) { for (const auto& t : column) if (t.isGroup == group && t.tag == tag) return t; return browser::TagCount {}; };
    CHECK (find (true, "pop").count == 1 && find (true, "jazz").count == 0 && find (false, "loop").ticked && find (false, "loop").count == 2);
    CHECK (find (false, "calm").count == 2 && ! find (false, "calm").ticked);   // calm alone (tags of one group are alternatives: the count is of the tag alone)
}

TEST (casal_browser_order_and_stepping)
{
    const auto e = sample();
    browser::Filter f;
    CHECK (browser::apply (e, f)[0] == 3);                      // the part's alternatives first
    f.sortColumn = 1;
    CHECK (browser::apply (e, f) == (std::vector<std::size_t> { 1, 2, 0, 3 }));  // Andalusian, Autumn, Canon, My own
    f.forward = false;
    CHECK (browser::apply (e, f) == (std::vector<std::size_t> { 3, 0, 2, 1 }));
    f.sortColumn = 2;
    f.forward = true;
    CHECK (e[browser::apply (e, f)[0]].group == "jazz");

    f = {};
    f.sortColumn = 1;
    CHECK (browser::step (e, f, 1, 1) == 2 && browser::step (e, f, 3, 1) == 1 && browser::step (e, f, 1, -1) == 3);   // wraps both ways
    CHECK (browser::step (e, f, -1, 1) == 1 && browser::step (e, f, -1, -1) == 3);
    f.search = "zzz";
    CHECK (browser::step (e, f, 0, 1) == -1);
}

TEST (casal_browser_extra_groups_and_columns_work_like_trados_presets_window)
{
    // Songs with a Tempo and an Energy group (facets) and the BPM column (cells), as Trado's Presets window.
    const auto song = [] (const char* id, const char* genre, int bpm, const char* tempo, const char* energy)
    {
        Entry e;
        e.id = e.name = id;
        e.group = genre;
        if (bpm > 0)                                                            // an entry that does not say it has no tag of the group
            e.facets = { { "Tempo", { tempo } }, { "Energy", { energy } } };
        e.cells = { bpm > 0 ? std::to_string (bpm) : std::string() };
        return e;
    };
    const std::vector<Entry> all { song ("a", "pop", 72, "Slow", "2 easy"), song ("b", "rock", 118, "Mid", "4 driving"), song ("c", "rock", 138, "Fast", "5 intense"),
                                   song ("d", "pop", 0, "", "") };
    const std::vector<browser::Facet> order { { "Tempo", { "Slow", "Mid", "Fast", "Very fast" } } };

    // Alternatives inside a group, all across groups; an entry without the facet never passes a ticked group.
    browser::Filter f;
    browser::toggleFacet (f, "Tempo", "Mid");
    browser::toggleFacet (f, "Tempo", "Fast");
    CHECK (browser::apply (all, f) == (std::vector<std::size_t> { 1, 2 }));
    browser::toggleFacet (f, "Energy", "5 intense");
    CHECK (browser::apply (all, f) == (std::vector<std::size_t> { 2 }));
    browser::toggle (f, true, "pop");
    CHECK (browser::apply (all, f).empty());

    // The column: the groups the window fixes come in its order with every tag (even at 0), between Category and Tags.
    browser::Filter g;
    const auto column = browser::tagColumn (all, g, order);
    std::vector<std::string> seen;
    for (const auto& t : column)
        if (t.facet == "Tempo")
            seen.push_back (t.tag + ":" + std::to_string (t.count));
    CHECK (seen == (std::vector<std::string> { "Slow:1", "Mid:1", "Fast:1", "Very fast:0" }));
    CHECK (column.front().isGroup && column.back().facet == "Energy");          // categories first; a group found in the entries after the fixed ones, alphabetical
    browser::toggleFacet (g, "Tempo", "Slow");
    for (const auto& t : browser::tagColumn (all, g, order))
        if (t.facet == "Tempo" && t.tag == "Slow")
            CHECK (t.ticked);

    // The extra column sorts numbers as numbers and leaves the empty ones last in both directions.
    browser::Filter s;
    s.sortColumn = 3;
    CHECK (browser::apply (all, s) == (std::vector<std::size_t> { 0, 1, 2, 3 }));
    s.forward = false;
    CHECK (browser::apply (all, s) == (std::vector<std::size_t> { 2, 1, 0, 3 }));
}
