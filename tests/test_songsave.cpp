#include "check.h"
#include "song_fixture.h"

#include "drummer_fixture.h"

#include "DrummerBatch.h"
#include "PatternState.h"
#include "SongLibrary.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"
#include "SongIo.h"
#include "SongMeta.h"
#include "Presets.h"

#include <random>

// Saving the current song as a song: Pattern + DrummerState -> SongFile -> JSON, and back through the batch writer.

using namespace trado;

namespace
{
const style::Style* factoryStyle (const std::string& id)
{
    const auto& s = drummer::fixture::factory (id);
    return s.id.empty() ? nullptr : &s;
}

const style::Style* onlyRock (const std::string& id) { return id == "rock" ? factoryStyle (id) : nullptr; }

songfile::SongFile parsed (const std::string& json, const songfile::StyleLookup& styles = factoryStyle)
{
    const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (json));
    CHECK (r.parsed);
    CHECK (r.report.numErrors() == 0);

    for (const auto& i : r.report.issues)
        if (i.severity == style::Severity::error)
            std::printf ("      %s: %s\n", i.path.c_str(), i.message.c_str());

    return r.value;
}

bool apply (const songfile::SongFile& t, Pattern& p, drummer::DrummerState& ds)
{
    undo::SectionStacks stacks;
    const auto result = drummer::batch::plan (t, drummer::batch::rowsOf (p));
    return result.ok() && drummer::batch::write (result, p, ds, stacks);
}

std::vector<std::uint32_t> cellsOf (const Pattern& p, int slot)
{
    std::vector<std::uint32_t> out;

    for (int r = 0; r < p.getNumRows(); ++r)
        for (int s = 0; s < kMaxSteps; ++s)
            out.push_back (p.getRawAt (slot, r, s));

    return out;
}

std::uint32_t randomCell (std::mt19937& rng)
{
    const auto pick = [&rng] (int lo, int hi) { return std::uniform_int_distribution<int> (lo, hi) (rng); };
    return cell::pack (pick (0, 1) == 1, pick (1, 127), pick (0, 100), pick (1, 4)) | (pick (0, 1) == 1 ? cell::kAccentMask : 0u)
         | (static_cast<std::uint32_t> (pick (0, condition::kCount - 1)) << cell::kConditionShift) | (pick (0, 3) == 0 ? cell::kFlamMask : 0u)
         | (pick (0, 4) == 0 ? cell::kLockMask : 0u);
}

/** A song made with the song writer (recipe parts with every field, a manual part), then hand-made cells and odd pad values on top. */
void makeSong (Pattern& p, drummer::DrummerState& ds)
{
    const auto t = parsed (R"({ "schema": 1, "type": "song", "name": "Source", "parts": [
        { "name": "Intro", "length": 16, "recipe": { "style": "rock", "x": 0.2, "y": 0.4, "pieces": ["kick", "snare", "hihat"] } },
        { "name": "Verse", "length": 32, "recipe": { "style": "rock", "x": 0.4, "seed": 5, "fill": "half", "ways": { "hihat": 0.3, "kick": -0.2 } },
          "groove": { "swing": 58, "humanize_velocity": 7, "rate": "1/8T" } },
        { "name": "Drop", "length": 64, "recipe": { "style": "house", "x": 0.7, "y": 0.8, "seed": "18446744073709551557", "fill": "bar" },
          "groove": { "accent_velocity": 110, "beat_emphasis": 9, "note_length": 70, "flam_ms": 33, "humanize_timing_ms": 6 } },
        { "name": "Stop", "length": 16, "rows": [ { "instrument": "kick", "steps": "1" } ] }
    ] })");
    CHECK (apply (t, p, ds));

    // Pad values a drag leaves (not short decimals) and a wheel inside a zone: they must come back the same.
    ds.recipe (0).complexity = 1.0 / 3.0;
    ds.recipe (0).intensity = 0.123456789012345678;
    ds.fills[1] = 0.5; // the half zone
    ds.recipe (1).setManner (style::Piece::toms, 0.0000123);

    // The manual part: random cells of every kind in every row (locks, flams, conditions, chance, repeat) and one row left empty.
    std::mt19937 rng (7);

    for (int r = 0; r < p.getNumRows(); ++r)
        for (int s = 0; s < kMaxSteps; ++s)
            p.setRawAt (3, r, s, r == 5 ? cell::kDefault : randomCell (rng));

    // The recipes the parts were written with must regenerate the cells: write them again with the new pad values.
    for (int slot = 0; slot < 3; ++slot)
    {
        const auto& st = *factoryStyle (ds.recipe (slot).style);
        const auto drum = drummer::batch::generateFor (st, ds.recipe (slot), ds.fills[static_cast<std::size_t> (slot)], p.getNumStepsAt (slot));

        for (int r = 0; r < p.getNumRows(); ++r)
            for (int s = 0; s < kMaxSteps; ++s)
            {
                const int role = p.getRole (r);
                const bool written = role != Pattern::kNoRole && s < p.getNumStepsAt (slot);
                p.setRawAt (slot, r, s, written ? drummer::cellBits (drum.rows[static_cast<std::size_t> (role)][static_cast<std::size_t> (s)]) : cell::kDefault);
            }
    }
}
} // namespace

TEST (songsave_round_trip_regenerates_the_recipe_parts_and_keeps_the_manual_cells)
{
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);

    const auto t = songio::fileFrom (source, ds, "My song");
    CHECK (t.parts.size() == 4);
    CHECK (t.parts[0].recipe.has_value() && t.parts[1].recipe.has_value() && t.parts[2].recipe.has_value());
    CHECK (t.parts[0].rows && t.parts[1].rows && t.parts[2].rows); // the recipe AND the result
    CHECK (t.parts[3].isManual());
    CHECK (t.parts[3].rows->size() == static_cast<std::size_t> (source.getNumRows() - 1)); // the empty row is left out

    const auto json = songfile::writeSong (t);
    const auto back = parsed (json);
    CHECK (back.name == "My song");

    Pattern target;
    drummer::DrummerState ts;
    target.setNumParts (7);
    target.setRawAt (6, 2, 3, cell::pack (true, 50, 100, 1));
    CHECK (apply (back, target, ts));
    CHECK (target.getNumParts() == 4);

    for (int slot = 0; slot < 4; ++slot)
    {
        CHECK (source.hasSteps (slot)); // nothing compared empty with empty
        CHECK (cellsOf (target, slot) == cellsOf (source, slot));
        CHECK (target.getNumStepsAt (slot) == source.getNumStepsAt (slot));
        CHECK (target.getPatternName (slot) == source.getPatternName (slot));
        CHECK (target.getGrooveAt (slot) == source.getGrooveAt (slot));
        CHECK (ts.recipe (slot) == ds.recipe (slot));
        CHECK (drummer::fillStepsForWheel (ts.fills[static_cast<std::size_t> (slot)]) == drummer::fillStepsForWheel (ds.fills[static_cast<std::size_t> (slot)]));
    }

    CHECK (! target.hasSteps (6));
    CHECK (ts.recipe (1).seed == 5 && ts.recipe (2).seed == 18446744073709551557ull);
    CHECK (target.getGrooveAt (1).patternRate == songfile::rateFromLabel ("1/8T"));
}

TEST (songsave_steps_placed_by_hand_over_a_recipe_part_are_saved_with_its_rows)
{
    // Saving asks nothing: a part the Drummer wrote and the user then touched carries its recipe and its rows, and loading gives exactly the edited cells.
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);
    source.setRawAt (1, 0, 1, source.getRawAt (1, 0, 1) ^ cell::kOnBit);
    source.setStepOffsetAt (1, 1, 2, -9);

    const auto t = songio::fileFrom (source, ds, "x");
    CHECK (t.parts[1].recipe && t.parts[1].rows);
    CHECK (t.parts[0].rows && t.parts[2].rows); // the untouched ones carry their rows too

    Pattern target;
    drummer::DrummerState ts;
    CHECK (apply (parsed (songfile::writeSong (t)), target, ts));
    CHECK (cellsOf (target, 1) == cellsOf (source, 1));
    CHECK (ts.recipe (1) == ds.recipe (1)); // the recipe is still there: the Drummer panel shows it
    CHECK (cell::offsetOf (target.getRawAt (1, 1, 2)) == -9);
}

TEST (songsave_drummer_locks_and_a_wheel_the_fill_name_does_not_give_back_are_saved)
{
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);
    ds.locks[0] = (1u << 2) | (1u << 5);
    ds.fills[1] = 0.37; // inside the beat zone: the name is "beat", the wheel is not at its end

    const auto t = songio::fileFrom (source, ds, "x");
    CHECK ((t.parts[0].locks == std::vector<std::string> { songfile::instrumentKeyOf (source, 2), songfile::instrumentKeyOf (source, 5) }));
    CHECK (t.parts[1].fillsWheel && *t.parts[1].fillsWheel == 0.37);
    CHECK (t.parts[2].locks.empty() && ! t.parts[2].fillsWheel);
    CHECK (t.parts[0].rows.has_value()); // part 1 has locked rows the Drummer would leave empty: they hold cells, so the rows go too

    Pattern target;
    drummer::DrummerState ts;
    CHECK (apply (parsed (songfile::writeSong (t)), target, ts));
    CHECK (ts.locks[0] == ds.locks[0] && ts.fills[1] == 0.37);
    CHECK (cellsOf (target, 0) == cellsOf (source, 0));
}

TEST (songsave_the_count_says_recipe_with_rows_and_manual_parts)
{
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);

    // Every recipe part goes as its recipe and its rows, whatever was done to it: nothing is a recipe alone any more.
    auto count = songfile::savedCount (songio::fileFrom (source, ds, "x"));
    CHECK (count.recipeParts == 0 && count.editedParts == 3 && count.manualParts == 1 && (count.editedSlots == std::vector<int> { 0, 1, 2 }));

    // A hit added by hand or a velocity changed: the same.
    source.setRawAt (1, 0, 31, source.getRawAt (1, 0, 31) ^ cell::kOnBit);
    source.setRawAt (2, 0, 0, cell::pack (true, 7, 100, 1));
    count = songfile::savedCount (songio::fileFrom (source, ds, "x"));
    CHECK (count.recipeParts == 0 && count.editedParts == 3 && count.manualParts == 1);

    // A new instance: every part manual and empty.
    Pattern fresh;
    drummer::DrummerState none;
    count = songfile::savedCount (songio::fileFrom (fresh, none, "x"));
    CHECK (count.recipeParts == 0 && count.manualParts == fresh.getNumParts() && count.editedParts == 0);
}

TEST (songsave_a_part_range_saves_only_those_parts)
{
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);

    const auto one = songio::fileFrom (source, ds, "Part", 2, 1);
    CHECK (one.parts.size() == 1 && one.parts[0].name == source.getPatternName (2) && one.parts[0].recipe && one.parts[0].rows);
    CHECK (songio::fileFrom (source, ds, "Past", 40, 1).parts.empty());
}

TEST (songsave_a_part_without_a_style_is_saved_as_rows_and_one_whose_style_cannot_be_carried_loses_its_recipe)
{
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);

    // Part 3 names a style that is neither the song's nor a factory one: it cannot be carried, so the part goes with its cells and without the recipe, and the
    // file reads back (D119.1; before, the recipe stayed in the file and loaded with a warning).
    const auto lostRecipe = ds.recipe (2);
    ds.recipe (2).style = "gone-style";
    const auto t = songio::fileFrom (source, ds, "Rock only");
    CHECK (t.parts[0].recipe.has_value() && t.parts[1].recipe.has_value() && t.parts[0].rows && t.parts[1].rows);
    CHECK (! t.parts[2].recipe && t.parts[2].rows);
    CHECK (t.parts[3].isManual());

    const auto r = songfile::parseAndValidate (songfile::writeSong (t));
    CHECK (r.parsed && r.report.ok());

    Pattern target;
    drummer::DrummerState ts;
    undo::SectionStacks stacks;
    const auto plan = drummer::batch::plan (r.value, drummer::batch::rowsOf (target));
    CHECK (plan.ok() && plan.warnings.empty());
    CHECK (drummer::batch::write (plan, target, ts, stacks));
    CHECK (cellsOf (target, 2) == cellsOf (source, 2));
    CHECK (! ts.hasRecipe (2) && lostRecipe.hasStyle());

    // A part of a new instance (no recipe, no cells) is a manual part with no rows.
    Pattern fresh;
    drummer::DrummerState none;
    const auto empty = songio::fileFrom (fresh, none, "Empty");
    CHECK (empty.parts.size() == static_cast<std::size_t> (fresh.getNumParts()));
    CHECK (empty.parts[0].isManual() && empty.parts[0].rows->empty());
    CHECK (empty.parts[0].length == kDefaultSteps);
    const auto again = parsed (songfile::writeSong (empty));
    CHECK (again.parts.size() == empty.parts.size());
}

TEST (songsave_defaults_are_left_out_of_the_json)
{
    Pattern fresh;
    drummer::DrummerState ds;
    drummer::live::chooseStyle (ds.recipe (0), *factoryStyle ("rock"));
    const auto json = songfile::writeSong (songio::fileFrom (fresh, ds, "Plain"));
    CHECK (json.find ("\"groove\"") == std::string::npos);
    CHECK (json.find ("\"fill\"") == std::string::npos);
    CHECK (json.find ("\"ways\"") == std::string::npos);
    CHECK (json.find ("\"pieces\"") != std::string::npos);
    CHECK (json.find ("\"seed\": 1") != std::string::npos);
}

TEST (songsave_numbers_are_written_to_read_back_exactly)
{
    std::mt19937_64 rng (11);
    std::uniform_real_distribution<double> unit (0.0, 1.0);
    std::vector<double> values { 0.0, 1.0, 0.5, 0.35, 1.0 / 3.0, 0.1, 1e-7, 0.000123456789012345678, -0.5, -0.0000123, 0.999999999999999889 };

    for (int i = 0; i < 2000; ++i)
        values.push_back (unit (rng));

    for (double v : values)
    {
        const auto text = songfile::exactNumber (v);
        CHECK (text.find (',') == std::string::npos);
        const auto read = juce::JSON::parse (juce::String ("[") + text + "]");
        const double back = static_cast<double> (read[0]);
        CHECK (! (back < v) && ! (v < back));
    }

    CHECK (songfile::exactNumber (0.35) == "0.35");
    CHECK (songfile::exactNumber (0.5) == "0.5");
    CHECK (songfile::exactNumber (1.0) == "1");
}

TEST (songsave_row_cells_written_and_read_are_the_same)
{
    std::mt19937 rng (3);

    for (int trial = 0; trial < 50; ++trial)
    {
        std::array<std::uint32_t, kMaxSteps> raw {}, back {};

        for (auto& c : raw)
            c = randomCell (rng);

        juce::XmlElement row ("ROW");
        state::writeRowCells (row, raw);
        CHECK (state::parseRowCells (row, back));
        CHECK (back == raw);
    }
}

TEST (songsave_the_fill_name_is_the_zone_of_the_wheel)
{
    CHECK (songfile::fillNameOf (0.0) == "none");
    CHECK (songfile::fillNameOf (0.01) == "beat");
    CHECK (songfile::fillNameOf (drummer::kFillsBeatMax) == "beat");
    CHECK (songfile::fillNameOf (0.5) == "half");
    CHECK (songfile::fillNameOf (drummer::kFillsHalfMax) == "half");
    CHECK (songfile::fillNameOf (0.7) == "bar");
    CHECK (songfile::fillNameOf (1.0) == "bar");

    for (const char* name : { "none", "beat", "half", "bar" })
    {
        songfile::Fill f {};
        CHECK (songfile::fillFromName (name, f));
        CHECK (songfile::fillNameOf (songfile::fillWheel (f)) == name);
    }
}

TEST (songsave_the_file_goes_to_the_song_folder_and_lists_as_a_user_song)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_tsave_" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);
    style::Library lib = style::loadLibrary (style::embeddedFactory(), juce::File());

    CHECK (! songfile::saveSong (source, ds, dir, "  /:  "));   // nothing usable in the name
    CHECK (! dir.exists());
    songfile::SavedCount count;
    count.recipeParts = -1;
    CHECK (! songfile::saveSong (source, ds, dir, "", &count));
    CHECK (count.recipeParts == -1); // not saved: nothing counted
    CHECK (songfile::saveSong (source, ds, dir, " My/song: 1 ", &count));
    CHECK (count.editedParts == 3 && count.manualParts == 1 && count.recipeParts == 0);
    const auto file = dir.getChildFile ("Mysong 1.tradosong");
    CHECK (file.existsAsFile());
    CHECK (songfile::songFile (dir, " My/song: 1 ") == file);
    CHECK (! dir.getChildFile ("Mysong 1.tradosong.tmp").exists());

    const auto listed = songfile::loadSongs (dir);
    bool found = false;

    for (const auto& e : listed.songs)
        if (e.fromUser && e.value.name == "Mysong 1" && e.file == file)
            found = e.value.parts.size() == 4;

    CHECK (found);
    CHECK (listed.discarded.empty());

    // Saving again under the same name replaces it.
    source.setNumParts (2);
    CHECK (songfile::saveSong (source, ds, dir, "Mysong 1"));
    const auto replaced = songfile::loadSongs (dir);

    for (const auto& e : replaced.songs)
        if (e.fromUser)
            CHECK (e.value.parts.size() == 2);

    // A long name is cut to 48 bytes without splitting a character.
    const auto longName = songfile::songNameFrom (juce::String::fromUTF8 ("ñññññññññññññññññññññññññññññññññññññ"));
    CHECK (longName.size() <= songfile::kMaxNameBytes);
    CHECK (juce::String::fromUTF8 (longName.c_str()).toStdString() == longName);
    CHECK (juce::CharPointer_UTF8::isValidString (longName.c_str(), static_cast<int> (longName.size())));
    dir.deleteRecursively();
}

TEST (songsave_the_embedded_styles_go_to_the_json_and_come_back_the_same)
{
    const std::string own = R"({ "schema": 1, "type": "style", "id": "own", "name": "Own", "tags": ["rock"], "anchor": [ { "id": "a", "x": [0, 1],
        "pattern": { "kick": "|X--- ---- X--- ----|", "snare": "|---- X--- ---- X---|" } } ] })";
    const auto a = parsed (R"({ "schema": 1, "type": "song", "name": "With own", "styles": [ )" + own + R"( ],
        "parts": [ { "length": 16, "recipe": { "style": "own" } }, { "length": 16, "recipe": { "style": "rock" } } ] })");
    CHECK (a.styles.size() == 2); // its own and the copy of the factory rock the other recipe names (testsong::withFactoryStyles)

    const auto text = songfile::writeSong (a);
    const auto b = parsed (text);
    CHECK (b.styles.size() == 2 && b.styles[0].style.id == "own" && b.styles[0].style.name == "Own" && b.styles[0].style.tags == a.styles[0].style.tags);
    CHECK (b.styles[0].json == a.styles[0].json);       // the same compact text: what a saved song keeps
    CHECK (songfile::writeSong (b) == text);            // and writing it again changes nothing

    // A song without styles writes no "styles" member.
    CHECK (songfile::writeSong (parsed (R"({ "schema": 1, "type": "song", "name": "Plain", "parts": [ { "length": 16, "rows": [] } ] })")).find ("\"styles\"") == std::string::npos);
}

TEST (songsave_a_part_and_the_whole_song_can_be_saved_to_the_folder_or_to_a_file)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_tsave2_" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    Pattern source;
    drummer::DrummerState ds;
    makeSong (source, ds);
    source.setRawAt (2, 0, 0, cell::pack (true, 7, 100, 1)); // part 3 (house) edited by hand
    style::Library lib = style::loadLibrary (style::embeddedFactory(), juce::File());

    // One part: a song of one part, with its rows and recipe, named as typed.
    songfile::SavedCount count;
    CHECK (! songfile::savePartAsSong (source, ds, 9, dir, "Nope", &count));  // not a part
    CHECK (! songfile::savePartAsSong (source, ds, 2, dir, " / ", &count));   // no name
    CHECK (! dir.exists());
    CHECK (songfile::savePartAsSong (source, ds, 2, dir, "Only the drop", &count));
    CHECK (count.recipeParts == 0 && count.editedParts == 1 && count.manualParts == 0);

    const auto listed = songfile::loadSongs (dir);
    CHECK (listed.discarded.empty() && listed.songs.size() >= 1);
    const songfile::SongEntry* mine = nullptr;

    for (const auto& e : listed.songs)
        if (e.fromUser)
            mine = &e;

    CHECK (mine != nullptr && mine->displayName == "Only the drop" && mine->value.parts.size() == 1);
    CHECK (mine != nullptr && mine->value.parts[0].recipe && mine->value.parts[0].rows && mine->value.parts[0].name == source.getPatternName (2));

    // The whole song to a file of the user's choice (named after the file), without touching the folder.
    const auto file = dir.getChildFile ("elsewhere").getChildFile ("Mine.tradosong");
    CHECK (dir.getChildFile ("elsewhere").createDirectory().wasOk());
    CHECK (! songfile::saveSongToFile (source, ds, juce::File(), &count));
    CHECK (songfile::saveSongToFile (source, ds, file, &count));
    CHECK (count.editedParts == 3 && count.manualParts == 1 && count.recipeParts == 0);
    CHECK (! file.getSiblingFile ("Mine.tradosong.tmp").exists());

    const auto back = songfile::parseAndValidate (testsong::withFactoryStyles (file.loadFileAsString().toStdString()));
    CHECK (back.parsed && back.report.numErrors() == 0 && back.value.name == "Mine" && back.value.parts.size() == 4);

    dir.deleteRecursively();
}

TEST (songmeta_makes_what_the_user_types_fit_the_grammar)
{
    // Bug 14: the metadata typed in the Save dialog always gives a song that validates.
    CHECK (songfile::tagFrom ("  Hard Rock! ") == "hard-rock");
    CHECK (songfile::tagFrom ("lo_fi  beats") == "lo-fi-beats");
    CHECK (songfile::tagFrom ("---") == "");
    CHECK (songfile::tagFrom (std::string (40, 'a')).size() == 24);

    const auto tags = songfile::tagsFrom ("Rock, , rock; Heavy Metal,dark");
    CHECK (tags == std::vector<std::string> ({ "rock", "heavy-metal", "dark" }));

    songfile::SongMeta m;
    m.description = "A song";
    m.use = "Live Show";
    m.energy = 9;
    m.bpm = 20;
    m.tags = { "Rock", "rock", "driving" };
    const auto s = songfile::sanitised (m);
    CHECK (s.use == "live-show" && s.energy == 0 && s.bpm == 0 && s.tags == std::vector<std::string> ({ "rock", "driving" }));

    // A saved song with that header parses and validates, and keeps it.
    Pattern p;
    drummer::DrummerState state;
    songfile::SongFile t = songio::fileFrom (p, state, "meta song");
    m.energy = 4;
    m.bpm = 140;
    songfile::applyMeta (t, m);
    const auto json = songfile::writeSong (t);
    const auto back = parsed (json);
    CHECK (back.description == "A song" && back.use == "live-show" && back.energy == 4 && back.bpm == 140 && back.tags == s.tags);
}

TEST (songlists_favourites_and_lists_follow_their_rules)
{
    // Bug 22: favourites and the user's lists, by song key.
    using namespace trado::songlists;
    Lists l;
    const auto rock = keyOf (true, "Rock"), mine = keyOf (false, "Mine");
    CHECK (rock == "factory/Rock" && mine == "yours/Mine");

    setFavorite (l, rock, true);
    CHECK (isFavorite (l, rock) && ! isFavorite (l, mine));

    CHECK (create (l, "  Gigs "));
    CHECK (! create (l, "gigs"));      // the same name, ignoring case
    CHECK (! create (l, "favorites")); // reserved
    CHECK (! create (l, "   "));
    CHECK (create (l, "Practice"));
    CHECK (l.lists.size() == 2 && l.lists[0].name == "Gigs");

    CHECK (add (l, "gigs", rock) && add (l, "Practice", rock) && add (l, "Practice", mine));
    CHECK (! add (l, "Nope", rock));
    CHECK (contains (l, "Gigs", rock) && ! contains (l, "Gigs", mine));
    CHECK (tagsOf (l, rock) == std::vector<std::string> ({ "Favorites", "Gigs", "Practice" }));
    CHECK (tagsOf (l, mine) == std::vector<std::string> ({ "Practice" }));

    CHECK (rename (l, "Gigs", "Live"));
    CHECK (! rename (l, "Live", "practice")); // taken by another list
    CHECK (rename (l, "Practice", "PRACTICE")); // only the case: the same list
    CHECK (! rename (l, "Missing", "X"));

    take (l, "Practice", mine);
    CHECK (tagsOf (l, mine).empty());
    CHECK (remove (l, "Live") && ! remove (l, "Live") && l.lists.size() == 1);

    // A name is cut at a character boundary.
    const std::string long26 = "\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1\xc3\xa1";
    const auto cut = cleanName (long26);
    CHECK (cut.size() <= kMaxNameBytes && cut.size() % 2 == 0 && ! cut.empty());
}

TEST (presets_the_song_lists_round_trip_and_a_bad_file_gives_none)
{
    namespace sl = trado::songlists;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado-songlists-" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    root.createDirectory();
    const auto file = presets::songListsFile (root);
    CHECK (presets::loadSongLists (file) == sl::Lists());

    sl::Lists l;
    sl::setFavorite (l, sl::keyOf (true, "Rock"), true);
    CHECK (sl::create (l, "Gigs") && sl::add (l, "Gigs", sl::keyOf (false, "Mine")) && sl::add (l, "Gigs", sl::keyOf (true, "Rock")));
    CHECK (sl::create (l, "Empty"));
    CHECK (presets::saveSongLists (file, l));
    CHECK (presets::loadSongLists (file) == l);

    file.replaceWithText ("garbage");
    CHECK (presets::loadSongLists (file) == sl::Lists());
    root.deleteRecursively();
}
