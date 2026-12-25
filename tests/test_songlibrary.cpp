#include "check.h"
#include "song_fixture.h"

#include "DrummerBatch.h"
#include "FactorySongs.h"
#include "NoteMaps.h"
#include "Rows.h"
#include "SongLibrary.h"
#include "SongFileParse.h"

#include "drummer_fixture.h"

#include <algorithm>
#include <memory>
#include <set>

// The songs the Presets panel lists: the embedded factory ones and the user's.tradosong files.

using namespace trado;

namespace
{
const style::Style* factoryStyle (const std::string& id)
{
    const auto& s = drummer::fixture::factory (id);
    return s.id.empty() ? nullptr : &s;
}

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("trado_templib_" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    ~TempDir() { dir.deleteRecursively(); }
    void make() { dir.createDirectory(); }
    void write (const juce::String& file, const std::string& text) { dir.getChildFile (file).replaceWithText (juce::String::fromUTF8 (text.c_str())); }
};

std::string songJson (const std::string& name, const std::string& style = "rock")
{
    return testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": ")" + name + R"(", "parts": [ { "length": 16, "recipe": { "style": ")" + style + R"(" } } ] })");
}

/** The factory note map with this name (an empty one if there is none). */
const notemap::Factory& kit (const std::string& name)
{
    for (const auto& m : notemap::factoryMaps())
        if (m.name == name)
            return m;

    static const notemap::Factory none;
    return none;
}

std::vector<std::string> names (const songfile::SongLibrary& lib)
{
    std::vector<std::string> v;

    for (const auto& e : lib.songs)
        v.push_back (e.displayName);

    return v;
}
} // namespace

TEST (songlib_embedded_header_exposes_a_terminated_array)
{
    int n = 0;

    while (songfile::factory::kEmbedded[n].fileName != nullptr)
        ++n;

    CHECK (n >= 1);
    CHECK (songfile::embeddedFactory().size() == static_cast<std::size_t> (n));
}

TEST (songlib_every_factory_song_is_valid_against_the_factory_styles)
{
    // The plugin embeds songs/factory/*.json: every one must load (a broken one would be left out of the list without a word to the user).
    for (const auto& s : songfile::embeddedFactory())
    {
        const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (s.text));
        CHECK (r.parsed);
        CHECK (r.report.numErrors() == 0);
        CHECK (! r.value.name.empty());
    }

    const auto lib = songfile::loadSongs (juce::File());
    CHECK (lib.discarded.empty());
    CHECK (lib.songs.size() == songfile::embeddedFactory().size());

    for (const auto& e : lib.songs)
    {
        CHECK (! e.fromUser);
        CHECK (e.file == juce::File());
    }
}

TEST (songlib_the_factory_list_is_the_same_every_time_it_is_asked)
{
    const auto a = songfile::loadSongs (juce::File());
    const auto b = songfile::loadSongs (juce::File());
    CHECK (names (a) == names (b));
}

TEST (songlib_user_files_join_the_factory_sorted_by_name_and_the_folder_is_not_created)
{
    TempDir t;
    const std::vector<style::SourceText> factory { { "b.json", songJson ("Beta") } };

    const auto none = songfile::loadSongs (factory, t.dir);
    CHECK (names (none) == (std::vector<std::string> { "Beta" }));
    CHECK (! t.dir.exists());

    t.make();
    t.write ("zeta.tradosong", songJson ("alpha"));
    t.write ("beta.tradosong", songJson ("Beta"));
    t.write ("old.tradosong", "<TRADOSONG version=\"8\"/>");  // the XML song of before discarded with its reason
    t.write ("other.json", songJson ("Other"));       // only .tradosong counts
    t.write (".hidden.tradosong", songJson ("Hidden"));

    const auto lib = songfile::loadSongs (factory, t.dir);
    // A user song is listed by its file name (the "name" inside is only that of a factory one).
    CHECK (names (lib) == (std::vector<std::string> { "Beta", "beta", "zeta" }));
    CHECK (! lib.songs[0].fromUser); // a tie: the factory one first
    CHECK (lib.songs[1].fromUser);
    CHECK (lib.songs[1].file == t.dir.getChildFile ("beta.tradosong"));
    CHECK (lib.discarded.size() == 1 && lib.discarded[0].fileName == "old.tradosong" && lib.discarded[0].reason.find ("XML") != std::string::npos);
}

TEST (songlib_an_invalid_song_is_discarded_with_its_reason)
{
    TempDir t;
    t.make();
    t.write ("bad json.tradosong", "{ not json");
    t.write ("no style.tradosong", songJson ("Ghost", "no-such-style"));
    t.write ("good.tradosong", songJson ("Good"));

    const std::vector<style::SourceText> factory { { "broken.json", R"({ "schema": 1, "type": "song", "name": "X", "parts": [] })" } };
    const auto lib = songfile::loadSongs (factory, t.dir);
    CHECK (names (lib) == (std::vector<std::string> { "good" }));
    CHECK (lib.discarded.size() == 3);

    bool factoryOne = false, styleOne = false;

    for (const auto& d : lib.discarded)
    {
        CHECK (! d.reason.empty());
        factoryOne = factoryOne || (d.fileName == "broken.json" && ! d.fromUser);
        styleOne = styleOne || (d.fileName == "no style.tradosong" && d.fromUser && d.file.existsAsFile()
                                && d.reason.find ("parts[0].recipe.style") != std::string::npos);
    }

    CHECK (factoryOne);
    CHECK (styleOne);
}

TEST (songlib_every_factory_song_applies_to_a_new_instance)
{
    // What a double-click in the Presets list does: plan with the library, then write; every part replaced, part 1 selected, nothing to undo.
    const auto lib = songfile::loadSongs (juce::File());

    for (const auto& e : lib.songs)
    {
        Pattern pattern;
        drummer::DrummerState state;
        undo::SectionStacks stacks;
        pattern.setNumParts (3);
        pattern.setSelectedPattern (2);
        pattern.setRawAt (2, 0, 0, cell::pack (true, 90, 100, 1));

        const auto result = drummer::batch::plan (e.value, drummer::batch::rowsOf (pattern));
        CHECK (result.ok());
        CHECK (drummer::batch::write (result, pattern, state, stacks));
        CHECK (pattern.getNumParts() == static_cast<int> (e.value.parts.size()));
        CHECK (pattern.getSelectedPattern() == 0);

        int sounding = 0;

        for (int slot = 0; slot < pattern.getNumParts(); ++slot)
        {
            CHECK (pattern.getNumStepsAt (slot) == e.value.parts[static_cast<std::size_t> (slot)].length);
            CHECK (pattern.getPatternName (slot) == e.value.parts[static_cast<std::size_t> (slot)].name);
            CHECK (state.hasRecipe (slot) == ! e.value.parts[static_cast<std::size_t> (slot)].isManual());
            sounding += pattern.hasSteps (slot) ? 1 : 0;
        }

        CHECK (sounding > 0);
    }
}

// --- The factory songs themselves: 34 clean original songs across all 20 genres ----------------------------------------------

TEST (songlib_the_factory_songs_are_the_thirty_clean_genre_songs)
{
    // Each with its genre tag (the filter) and a description that says its structure; the names are unique.
    const auto lib = songfile::loadSongs (juce::File());
    const std::vector<std::pair<std::string, std::string>> expected {
        { "Ballad · Cinema Pulse (86)", "ballad" },
        { "Blues · Back Porch (100)", "blues" },
        { "Breakbeat · Warehouse Set (126)", "breakbeat" },
        { "Country · Dirt Road (108)", "country" },
        { "Disco · Rooftop Floor (118)", "disco" },
        { "EDM · Big Room Lift (126)", "edm" },
        { "Electro · Neon Drive (110)", "electro" },
        { "Funk · Sunday Groove (100)", "funk" },
        { "Grunge · Loud-Quiet (115)", "rock" },
        { "Hardcore · Two-Step Pit (180)", "punk" },
        { "Hip-Hop · Concrete Boom-Bap (88)", "hip-hop" },
        { "House · Terrace Lift (126)", "house" },
        { "House · Warm Club (124)", "house" },
        { "Jazz · Quiet Trio (112)", "jazz" },
        { "Latin · Bell Over Four (108)", "latin" },
        { "Latin · Calle de Noche (96)", "latin" },
        { "Lo-Fi · Rainy Window (76)", "hip-hop" },
        { "Metal · Chug & Djent (136)", "metal" },
        { "Metal · Doom & Heavy (82)", "metal" },
        { "Metal · Iron Gallop (160)", "metal" },
        { "Metal · Thrash Odd Bridge (196)", "metal" },
        { "Pop · Clean Groove (105)", "pop" },
        { "Pop · Dance Night (120)", "pop" },
        { "Pop · Sunny Verse (118)", "pop" },
        { "Punk · Basement Opener (175)", "punk" },
        { "R&B · Velvet Room (74)", "rnb" },
        { "Reggae · Slow Island (76)", "reggae" },
        { "Rock · Live Band (120)", "rock" },
        { "Rock · Odd Time 7/4 (120)", "rock" },
        { "Rock · Slow Burn (76)", "rock" },
        { "Soul · Motown Stomp (108)", "soul" },
        { "Synth-Pop · Neon Horizon (115)", "electro" },
        { "Techno · Phase Room (132)", "techno" },
        { "Techno · Warehouse 909 (132)", "techno" } };
    CHECK (lib.songs.size() == expected.size());

    for (const auto& [name, tag] : expected)
    {
        int found = 0;

        for (const auto& e : lib.songs)
            if (e.value.name == name)
            {
                ++found;
                CHECK (! e.value.tags.empty() && e.value.tags.front() == tag); // the genre first; some songs add kit tags (layers...)
                CHECK (! e.value.description.empty());
            }

        CHECK (found == 1); // the names are unique
    }
}

TEST (songlib_factory_songs_have_no_duplicated_manual_transitions)
{
    // zero duplicated manual transition patterns across the 34 factory songs.
    std::set<std::string> seen;
    int manualParts = 0;

    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        for (const auto& part : e.value.parts)
        {
            if (! part.isManual())
                continue;

            ++manualParts;
            std::vector<std::string> rows;

            for (const auto& row : *part.rows)
            {
                std::string steps;
                steps.reserve (static_cast<std::size_t> (part.length));
                bool any = false;

                for (int s = 0; s < part.length; ++s)
                {
                    const bool on = (row.raw[static_cast<std::size_t> (s)] & cell::kOnBit) != 0;
                    steps.push_back (on ? '1' : '0');
                    any = any || on;
                }

                if (any)
                    rows.push_back (row.instrument + ":" + steps);
            }

            std::sort (rows.begin(), rows.end());
            std::string sig = std::to_string (part.length);

            for (const auto& r : rows)
                sig += "|" + r;

            CHECK (seen.insert (sig).second);
        }
    }

    CHECK (manualParts > 0);
}

TEST (songlib_every_factory_song_has_5_to_11_named_parts_on_factory_styles_that_are_not_songs)
{
    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        CHECK (e.value.parts.size() >= 5 && e.value.parts.size() <= 11);
        int recipes = 0;

        for (const auto& part : e.value.parts)
        {
            CHECK (! part.name.empty());

            if (! part.recipe)
                continue;

            ++recipes;
            const auto* entry = style::factoryLibrary().find (part.recipe->style);
            const bool own = std::any_of (e.value.styles.begin(), e.value.styles.end(), [&] (const auto& s) { return s.style.id == part.recipe->style; });
            CHECK (entry != nullptr || own); // a factory style, or one the song carries itself

            // Originals (rule 6 of STYLE-AUTHORING.md): never a style of a recognisable song.
            if (entry != nullptr)
                CHECK (std::find (entry->style.tags.begin(), entry->style.tags.end(), "song") == entry->style.tags.end());
        }

        CHECK (recipes >= 4); // mostly Drummer parts; the manual ones are the odd stop or build
    }
}

TEST (songlib_every_part_of_every_factory_song_sounds_and_is_not_saturated_on_the_default_rows)
{
    // On the 14 rows of a new instance: no part comes out empty (a recipe whose pieces have no material, a manual part on rows that are
    // not there), and none is a wall of hits (between 3 and 40 hits a bar).
    const auto fresh = std::make_unique<Pattern>();
    const auto rows = drummer::batch::rowsOf (*fresh);

    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        const auto planned = drummer::batch::plan (e.value, rows);
        CHECK (planned.ok());

        for (const auto& part : planned.parts)
        {
            const int bars = part.length / 16;
            CHECK (part.hits() >= 3 * bars);
            CHECK (part.hits() <= 40 * bars);
        }
    }
}

TEST (songlib_reza_kit_leaves_nothing_unmapped_in_every_factory_song)
{
    // The 16-row Reza kit: since D136 every instrument of the 34 factory songs has a row (the clap layers fold into the Clap row).
    const auto* reza = [] () -> const notemap::Factory*
    {
        for (const auto& map : notemap::factoryMaps())
            if (map.name == "Reza")
                return &map;
        return nullptr;
    }();
    CHECK (reza != nullptr);
    if (reza == nullptr)
        return;

    auto pattern = std::make_unique<Pattern>();
    CHECK (notemap::apply (*pattern, reza->rows));
    CHECK (pattern->getNumRows() == 16);
    const auto rows = drummer::batch::rowsOf (*pattern);
    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        const auto planned = drummer::batch::plan (e.value, rows);
        CHECK (planned.ok());

        CHECK (planned.unmapped.empty()); // the clap layers fold into the Clap row and the cowbell has its own
    }
}

TEST (songlib_a_factory_song_writes_the_same_cells_every_time)
{
    const auto fresh = std::make_unique<Pattern>();
    const auto rows = drummer::batch::rowsOf (*fresh);

    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        const auto a = drummer::batch::plan (e.value, rows);
        const auto b = drummer::batch::plan (e.value, rows);
        CHECK (a.ok() && b.ok() && a.parts.size() == b.parts.size());

        for (std::size_t i = 0; i < a.parts.size() && i < b.parts.size(); ++i)
            CHECK (a.parts[i].cells == b.parts[i].cells);
    }
}

TEST (songlib_every_factory_song_applies_to_the_18_rows_of_tekno)
{
    // A kit with more rows than a new instance, not General MIDI: the recipe parts write on the rows that carry a piece, the manual parts on
    // the rows with their ids (the role rows keep the General MIDI ids, Rows.h planKit), and no part is left empty.
    const auto& tekno = kit ("Tekno");
    CHECK (tekno.rows.size() == 18);

    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        Pattern pattern;
        drummer::DrummerState state;
        undo::SectionStacks stacks;
        rows::restore (pattern, rows::planKit (pattern, tekno.rows, &state).layout, &state);
        CHECK (pattern.getNumRows() == 18);

        const auto result = drummer::batch::plan (e.value, drummer::batch::rowsOf (pattern));
        CHECK (result.ok());

        for (const auto& part : result.parts)
            CHECK (part.hits() > 0);

        CHECK (drummer::batch::write (result, pattern, state, stacks));
        CHECK (pattern.getNumParts() == static_cast<int> (e.value.parts.size()));

        for (int slot = 0; slot < pattern.getNumParts(); ++slot)
            CHECK (pattern.hasSteps (slot));
    }
}
