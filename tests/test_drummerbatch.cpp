#include "check.h"
#include "song_fixture.h"

#include "drummer_fixture.h"

#include "DrummerBatch.h"
#include "SongIo.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"

#include <fstream>
#include <memory>
#include <sstream>

// The batch writer of songs: song + library + rows -> every part, deterministic; write() applies it.

using namespace trado;
using drummer::batch::BatchResult;
using drummer::batch::Rows;

namespace
{
const style::Style* factoryStyle (const std::string& id)
{
    const auto& s = drummer::fixture::factory (id);
    return s.id.empty() ? nullptr : &s;
}

/** A song that must validate: its parts are the text given. */
songfile::SongFile songOf (const std::string& parts)
{
    const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T", "parts": [ )" + parts + " ] }"));
    CHECK (r.parsed && r.report.ok());
    return r.value;
}

BatchResult planFor (const songfile::SongFile& t, const Pattern& p) { return drummer::batch::plan (t, drummer::batch::rowsOf (p)); }

/** Every cell of part `slot` in rows 0..numRows-1, for comparisons. */
std::vector<std::uint32_t> cellsOf (const Pattern& p, int slot)
{
    std::vector<std::uint32_t> out;

    for (int r = 0; r < p.getNumRows(); ++r)
        for (int s = 0; s < kMaxSteps; ++s)
            out.push_back (p.getRawAt (slot, r, s));

    return out;
}

std::string readText (const std::string& path)
{
    std::ifstream in (path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

const char* kSong = R"(
    { "name": "Intro", "length": 16, "recipe": { "style": "rock", "x": 0.2, "y": 0.4 } },
    { "name": "Verse", "length": 32, "recipe": { "style": "rock", "x": 0.4, "seed": 5, "fill": "half" }, "groove": { "swing": 58, "rate": "1/8" } },
    { "name": "Drop", "length": 64, "recipe": { "style": "house", "x": 0.7, "y": 0.8, "seed": "18446744073709551557", "fill": "bar", "ways": { "hihat": 0.3 } } },
    { "name": "Stop", "length": 16, "rows": [ { "instrument": "kick", "steps": "1000000010000001", "vel": "120 1 1 1 1 1 1 1 90", "clk": "1" },
                                              { "instrument": "snare", "steps": "0000100000001000", "acc": "00001", "chance": "100 100 100 100 60" },
                                              { "instrument": "name:Nowhere", "steps": "1111" } ] }
)";
} // namespace

TEST (batch_the_same_song_gives_the_same_cells_bit_for_bit)
{
    const auto t = songOf (kSong);
    Pattern a, b;
    const auto first = planFor (t, a), second = planFor (t, b);
    CHECK (first.ok() && second.ok());
    CHECK (first.parts.size() == 4 && second.parts.size() == 4);

    for (std::size_t i = 0; i < first.parts.size(); ++i)
    {
        CHECK (first.parts[i].cells == second.parts[i].cells);
        CHECK (first.parts[i].recipe == second.parts[i].recipe);
        CHECK (first.parts[i].groove == second.parts[i].groove);
    }

    // Written into two instances, the parts are identical cell by cell.
    drummer::DrummerState sa, sb;
    auto stacksA = std::make_unique<undo::SectionStacks>(), stacksB = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (first, a, sa, *stacksA) && drummer::batch::write (second, b, sb, *stacksB));

    for (int slot = 0; slot < 4; ++slot)
        CHECK (cellsOf (a, slot) == cellsOf (b, slot));

    CHECK (sa == sb);
}

TEST (batch_the_seed_of_a_part_is_its_only_randomness)
{
    Pattern p;
    const auto one = planFor (songOf (R"({ "length": 64, "recipe": { "style": "rock", "x": 0.8, "y": 0.7, "seed": 1, "fill": "bar" } })"), p);
    const auto same = planFor (songOf (R"({ "length": 64, "recipe": { "style": "rock", "x": 0.8, "y": 0.7, "seed": 1, "fill": "bar" } })"), p);
    CHECK (one.parts[0].cells == same.parts[0].cells);

    bool anyDiffers = false;

    for (int seed = 2; seed < 12 && ! anyDiffers; ++seed)
    {
        const auto other = planFor (songOf (R"({ "length": 64, "recipe": { "style": "rock", "x": 0.8, "y": 0.7, "seed": )" + std::to_string (seed)
                                                + R"(, "fill": "bar" } })"), p);
        anyDiffers = other.parts[0].cells != one.parts[0].cells;
    }

    CHECK (anyDiffers);
}

TEST (batch_lengths_16_32_and_64_and_nothing_past_the_length)
{
    Pattern p;
    const auto r = planFor (songOf (R"({ "length": 16, "recipe": { "style": "rock" } }, { "length": 32, "recipe": { "style": "rock" } },
                                           { "length": 64, "recipe": { "style": "rock" } })"), p);
    CHECK (r.ok());

    for (std::size_t i = 0; i < 3; ++i)
    {
        const auto& part = r.parts[i];
        CHECK (part.length == (16 << i));
        CHECK (part.hits() > 0);

        for (int row = 0; row < kMaxRows; ++row)
            for (int s = part.length; s < kMaxSteps; ++s)
                CHECK (part.cells[static_cast<std::size_t> (row)][static_cast<std::size_t> (s)] == cell::kDefault);
    }

    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, st, *stacks));
    CHECK (p.getNumParts() == 3 && p.getNumStepsAt (0) == 16 && p.getNumStepsAt (1) == 32 && p.getNumStepsAt (2) == 64);
}

TEST (batch_a_manual_part_is_copied_intact_by_row_id)
{
    const auto t = songOf (kSong);
    Pattern p;
    const auto r = planFor (t, p);
    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, st, *stacks));

    const auto& rows = *t.parts[3].rows;
    const int kick = p.findRowById (36), snare = p.findRowById (38);
    CHECK (kick >= 0 && snare >= 0);

    for (int s = 0; s < kMaxSteps; ++s)
    {
        CHECK (p.getRawAt (3, kick, s) == rows[0].raw[static_cast<std::size_t> (s)]);
        CHECK (p.getRawAt (3, snare, s) == rows[1].raw[static_cast<std::size_t> (s)]);
    }

    CHECK (p.getCellLockedAt (3, kick, 0));               // cell locks travel with the cells
    CHECK (p.getCellAt (3, snare, 4).accent && p.getCellAt (3, snare, 4).chance == 60);
    CHECK (! st.hasRecipe (3));                            // and the part stays manual
    CHECK (st.fills[3] == 0.0);

    // The row 9999 does not exist here: left out; every other row of the part is empty.
    for (int row = 0; row < p.getNumRows(); ++row)
        if (row != kick && row != snare)
            for (int s = 0; s < kMaxSteps; ++s)
                CHECK (p.getRawAt (3, row, s) == cell::kDefault);
}

TEST (batch_rows_without_a_role_are_never_written_by_a_recipe)
{
    Pattern p;
    const int hat = p.getRowOfRole (style::Role::hat);
    CHECK (hat >= 0 && p.setRole (hat, Pattern::kNoRole));

    const auto withRole = [] { Pattern q; return planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.5 } })"), q); }();
    CHECK (withRole.parts[0].hits() > 0);
    bool hatPlays = false;

    for (auto bits : withRole.parts[0].cells[static_cast<std::size_t> (hat)])
        hatPlays = hatPlays || (bits & cell::kOnBit) != 0;

    CHECK (hatPlays); // the style plays the hat ...

    const auto r = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.5 } },
                                           { "length": 16, "rows": [ { "instrument": "hat", "steps": "1010" } ] })"), p);

    for (auto bits : r.parts[0].cells[static_cast<std::size_t> (hat)])
        CHECK (bits == cell::kDefault); // ... but not into a row without a role

    // Every other row is what the Drummer writes with the role in place.
    for (int row = 0; row < p.getNumRows(); ++row)
        if (row != hat)
            CHECK (r.parts[0].cells[static_cast<std::size_t> (row)] == withRole.parts[0].cells[static_cast<std::size_t> (row)]);

    // A manual part reaches that row by its name (it has no role, D119.4): "CH".
    const auto byName = planFor (songOf (R"({ "length": 16, "rows": [ { "instrument": "name:CH", "steps": "1010" } ] })"), p);
    CHECK ((byName.parts[0].cells[static_cast<std::size_t> (hat)][0] & cell::kOnBit) != 0);
    CHECK (r.unmapped.size() == 1 && r.unmapped[0].key == "hat"); // and a song row for the role "hat" has no row here: kept apart
}

TEST (batch_a_kit_with_fewer_rows_gets_only_the_roles_it_carries)
{
    Pattern p;
    CHECK (p.setNumRows (8)); // the first eight rows of a new instance: kick, snare, rim, clap, hat, hat open, tom 6, tom 5
    const auto r = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.9, "y": 0.9, "fill": "bar" } })"), p);
    CHECK (r.ok() && r.rows.count == 8);

    for (int row = 8; row < kMaxRows; ++row)
        for (auto bits : r.parts[0].cells[static_cast<std::size_t> (row)])
            CHECK (bits == cell::kDefault);

    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, st, *stacks));
}

TEST (batch_a_song_of_32_parts_fills_every_slot)
{
    std::string parts;

    for (int i = 0; i < 32; ++i)
        parts += std::string (i > 0 ? ", " : "") + R"({ "name": "P)" + std::to_string (i + 1) + R"(", "length": )" + std::to_string (i % 3 == 0 ? 16 : i % 3 == 1 ? 32 : 64)
               + R"(, "recipe": { "style": ")" + (i % 2 == 0 ? "rock" : "house") + R"(", "x": )" + std::to_string ((i % 10) / 10.0) + R"(, "seed": )"
               + std::to_string (i) + R"(, "fill": "beat" } })";

    Pattern p;
    const auto r = planFor (songOf (parts), p);
    CHECK (r.ok() && r.parts.size() == 32);

    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, st, *stacks));
    CHECK (p.getNumParts() == 32);

    for (int slot = 0; slot < 32; ++slot)
    {
        CHECK (p.getPatternName (slot) == "P" + std::to_string (slot + 1));
        CHECK (st.hasRecipe (slot) && st.recipe (slot).seed == static_cast<std::uint64_t> (slot));
        CHECK (st.recipe (slot).style == (slot % 2 == 0 ? "rock" : "house"));
        CHECK (p.hasSteps (slot));
    }
}

TEST (batch_a_style_that_is_not_in_the_library_is_rejected_and_nothing_is_written)
{
    const auto parsed = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T",
        "parts": [ { "length": 16, "recipe": { "style": "rock" } }, { "length": 16, "recipe": { "style": "gone" } } ] })"));
    CHECK (parsed.report.has (style::Code::unknownStyle));

    Pattern p;
    p.set (0, 0, true);
    p.setPatternName (0, "Mine");
    const auto before = cellsOf (p, 0);
    const auto r = planFor (parsed.value, p); // even if a caller skipped the validator
    CHECK (! r.ok() && r.parts.empty() && r.error.find ("gone") != std::string::npos);

    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (! drummer::batch::write (r, p, st, *stacks));
    CHECK (cellsOf (p, 0) == before && p.getPatternName (0) == "Mine" && p.getNumParts() == kDefaultParts);
}

TEST (batch_the_saved_recipe_is_the_songs_and_regenerating_it_gives_the_same_cells)
{
    const auto t = songOf (kSong);
    Pattern p;
    const auto r = planFor (t, p);
    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, st, *stacks));

    // Part 3 (Drop): house, X 0.7, Y 0.8, the seed as a text, the hat's way, a bar fill; every piece the style has material for.
    const auto& drop = st.recipe (2);
    const auto& house = *factoryStyle ("house");
    CHECK (drop.style == "house" && drop.complexity == 0.7 && drop.intensity == 0.8);
    CHECK (drop.seed == 18446744073709551557ull);
    CHECK (drop.getManner (style::Piece::hihat) == 0.3 && drop.getManner (style::Piece::kick) == 0.0);
    CHECK (drop.pieces == style::piecesWithMaterial (house));
    CHECK (st.fills[2] == 1.0 && st.fills[1] == drummer::kFillsHalfMax && st.fills[0] == 0.0);
    CHECK (drop == drummer::batch::recipeOf (*t.parts[2].recipe, house));

    // Part 1 (Intro): what choosing rock gives, with the song's pad; the default seed.
    drummer::Recipe chosen;
    drummer::live::chooseStyle (chosen, *factoryStyle ("rock"));
    chosen.complexity = 0.2;
    chosen.intensity = 0.4;
    CHECK (st.recipe (0) == chosen);

    // A Drummer gesture on each recipe part, with the recipe it saved, writes nothing: the cells are already the recipe's.
    for (int slot : { 0, 1, 2 })
    {
        p.setSelectedPattern (slot);
        drummer::live::LiveGesture g;
        drummer::live::oneShot (g, p, factoryStyle (st.recipe (slot).style), st, *stacks);
        CHECK (g.lastStatus() == drummer::live::WriteStatus::ok);
        CHECK (g.lastWritten() == 0);
        CHECK (g.lastPlan().hits() > 0);
    }
}

TEST (batch_write_replaces_every_part_and_starts_locks_and_histories_from_zero)
{
    Pattern p;
    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    st.advanced = true;

    // A song of six parts with names, cells, a Drummer lock and a Generate lock, a custom groove and an undo history.
    p.setNumParts (6);

    for (int slot = 0; slot < 6; ++slot)
    {
        p.setPatternName (slot, "Old " + std::to_string (slot));
        p.setNumStepsAt (slot, 64);
        p.setRawAt (slot, 0, 63, cell::pack (true, 80, 100, 1));
        st.locks[static_cast<std::size_t> (slot)] = 0b11;
    }

    p.setLocked (1, true); // the Generate lock of the snare row
    drummer::live::chooseStyle (st.recipe (0), *factoryStyle ("rock"));
    p.setSelectedPattern (0);
    drummer::live::LiveGesture g;
    drummer::live::oneShot (g, p, factoryStyle ("rock"), st, *stacks);
    CHECK ((*stacks)[0].size() > 0);
    p.setSelectedPattern (4);

    const auto r = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.5 } }, { "name": "B", "length": 16, "rows": [] })"), p);
    CHECK (drummer::batch::write (r, p, st, *stacks));

    CHECK (p.getNumParts() == 2 && p.getSelectedPattern() == 0);
    CHECK (p.getPatternName (0).empty() && p.getPatternName (1) == "B");
    CHECK (! p.hasSteps (1) && p.getGrooveAt (1) == groove::Settings {});

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        CHECK (st.locks[static_cast<std::size_t> (slot)] == 0);
        CHECK ((*stacks)[static_cast<std::size_t> (slot)].size() == 0);

        if (slot >= 2)
            CHECK (! p.hasSteps (slot) && p.getNumStepsAt (slot) == kDefaultSteps && p.getPatternName (slot).empty() && ! st.hasRecipe (slot));
    }

    // The Generate lock did not guide nor protect the snare row: it is what the Drummer writes without it.
    Pattern fresh;
    const auto unlocked = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.5 } })"), fresh);
    CHECK (cellsOf (p, 0) == [&] { drummer::DrummerState s2; auto st2 = std::make_unique<undo::SectionStacks>(); drummer::batch::write (unlocked, fresh, s2, *st2); return cellsOf (fresh, 0); }());

    CHECK (st.advanced);   // the fold of the panel is the instance's, not the song's
    CHECK (! p.getLocked (1)); // a whole song sets the track settings: the song does not lock that track
}

TEST (batch_write_refuses_a_result_planned_for_other_rows)
{
    Pattern p;
    const auto r = planFor (songOf (R"({ "length": 16, "recipe": { "style": "rock" } })"), p);
    CHECK (p.setRole (0, Pattern::kNoRole)); // the kick row loses its role after planning

    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (! drummer::batch::write (r, p, st, *stacks));
    CHECK (! p.hasSteps (0));
}

TEST (batch_the_example_song_plans_and_writes)
{
    const auto parsed = songfile::parseAndValidate (testsong::withFactoryStyles (readText (TRADO_TEST_DATA_DIR "/rock-example.json")));
    CHECK (parsed.report.ok());

    Pattern p;
    const auto r = planFor (parsed.value, p);
    CHECK (r.ok() && r.parts.size() == 5);

    for (const auto& part : r.parts)
        CHECK (part.hits() > 0);

    CHECK (r.parts[3].isManual() && r.parts[3].hits() == 6);

    drummer::DrummerState st;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, st, *stacks));
    CHECK (p.getNumParts() == 5 && p.getPatternName (2) == "Chorus" && p.getNumStepsAt (4) == 64);
    CHECK (p.getGrooveAt (2).beatEmphasis == 6 && p.getGrooveAt (2).humanizeVelocity == 8);
}

TEST (batch_a_recipe_finds_the_song_own_style_first_and_a_factory_one_it_hides_is_not_used)
{
    // The song's own "rock" is a kick on 1 and 3 and a snare on 2 and 4 and nothing else: it must write exactly that, not the factory rock.
    const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T", "styles": [ { "schema": 1, "type": "style", "id": "rock", "name": "Own rock",
        "anchor": [ { "id": "a", "x": [0, 1], "pattern": { "kick": "|X--- ---- X--- ----|", "snare": "|---- X--- ---- X---|" } } ] } ],
        "parts": [ { "length": 16, "recipe": { "style": "rock", "x": 0.5, "y": 0.5 } } ] })"));
    CHECK (r.parsed && r.report.ok());

    Pattern p;
    const auto own = planFor (r.value, p);
    CHECK (own.ok());

    // The same song carrying a copy of the factory rock plans with the factory rock: different cells.
    const auto plain = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T",
        "parts": [ { "length": 16, "recipe": { "style": "rock", "x": 0.5, "y": 0.5 } } ] })"));
    const auto factory = planFor (plain.value, p);
    CHECK (factory.ok() && own.parts[0].cells != factory.parts[0].cells);

    // Only the rows with a kick or a snare hit, and exactly twice each in 16 steps.
    int kickRow = -1, snareRow = -1;

    for (int row = 0; row < p.getNumRows(); ++row)
    {
        if (p.getRole (row) == static_cast<int> (style::Role::kick)) kickRow = row;
        if (p.getRole (row) == static_cast<int> (style::Role::snare)) snareRow = row;
    }

    CHECK (kickRow >= 0 && snareRow >= 0);
    CHECK (own.parts[0].hits() == 4);
    CHECK ((own.parts[0].cells[static_cast<std::size_t> (kickRow)][0] & cell::kOnBit) != 0 && (own.parts[0].cells[static_cast<std::size_t> (snareRow)][4] & cell::kOnBit) != 0);

    // Planning is the same every time, and an unknown id is still an error when the song does not carry it.
    CHECK (planFor (r.value, p).parts[0].cells == own.parts[0].cells);
    auto missing = r.value;
    missing.parts[0].recipe->style = "no-such-style";
    CHECK (! planFor (missing, p).ok());
}

// --- Songs with rows and a recipe, locks and the Fills wheel  ------------------------------------------------------------

TEST (batch_rows_with_a_recipe_load_the_rows_as_they_are_and_keep_the_recipe)
{
    Pattern p;
    const auto t = songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.2, "seed": 9, "fill": "half" },
        "rows": [ { "instrument": "kick", "steps": "1000100010001000", "ofs": "-7 0 0 0 0 0 0 0 0 0 0 0 0 0 0 63", "clk": "1" }, { "instrument": "name:Nowhere", "steps": "1111" } ] })");
    const auto r = planFor (t, p);
    CHECK (r.ok() && r.warnings.empty() && r.parts.size() == 1);

    const auto& part = r.parts[0];
    const int kick = drummer::batch::rowsOf (p).rowOfId (36);
    CHECK (kick >= 0);
    CHECK (part.cells[static_cast<std::size_t> (kick)] == (*t.parts[0].rows)[0].raw);
    CHECK (cell::offsetOf (part.cells[static_cast<std::size_t> (kick)][0]) == -7 && cell::offsetOf (part.cells[static_cast<std::size_t> (kick)][15]) == 63);

    for (int row = 0; row < p.getNumRows(); ++row) // the rows it does not mention are empty: the Drummer wrote nothing
        if (row != kick)
            for (const auto c : part.cells[static_cast<std::size_t> (row)])
                CHECK (c == cell::kDefault);

    // The recipe is the one a recipe-only part would get (kept, not written) and the wheel is the recipe's fill.
    const auto alone = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.2, "seed": 9, "fill": "half" } })"), p);
    CHECK (part.recipe == alone.parts[0].recipe && part.recipe.seed == 9 && part.fills == alone.parts[0].fills && part.locks == 0);

    drummer::DrummerState state;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (r, p, state, *stacks));
    CHECK (state.recipe (0) == part.recipe && state.fills[0] == part.fills);
    CHECK (p.getRawAt (0, kick, 0) == (*t.parts[0].rows)[0].raw[0]);
}

TEST (batch_a_recipe_whose_style_the_song_does_not_carry_is_rejected_with_or_without_rows)
{
    // a recipe resolves against the song's own styles only; there is no warning path any more.
    Pattern p;
    const auto text = [] (const char* extra)
    {
        return std::string (R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 16, "recipe": { "style": "my-own-style", "x": 0.3, "y": 0.6, "seed": 4,
            "pieces": ["kick", "snare"], "ways": { "snare": 0.25 } })") + extra + " } ] }";
    };

    auto parsed = songfile::parseSong (text (R"(, "rows": [ { "instrument": "snare", "steps": "0000100000001000" } ])")); // no validation: planning must refuse it too
    const auto withRows = drummer::batch::plan (parsed.value, drummer::batch::rowsOf (p));
    CHECK (! withRows.ok() && withRows.parts.empty() && withRows.error.find ("my-own-style") != std::string::npos);

    parsed = songfile::parseSong (text (""));
    const auto none = drummer::batch::plan (parsed.value, drummer::batch::rowsOf (p));
    CHECK (! none.ok() && none.parts.empty() && none.warnings.empty());

    CHECK (songfile::parseAndValidate (text (R"(, "rows": [ { "instrument": "snare", "steps": "0000100000001000" } ])")).report.has (style::Code::unknownStyle));
}

TEST (batch_the_drummer_locks_and_the_fills_wheel_of_a_part_are_the_songs)
{
    Pattern p;
    const auto rows = drummer::batch::rowsOf (p);
    const auto plain = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "fill": "beat" } })"), p);
    const auto locked = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "fill": "beat" }, "locks": ["kick", "hat", "name:Nowhere"], "fillsWheel": 0.8 })"), p);
    CHECK (plain.ok() && locked.ok());

    const int kick = rows.rowOfId (36), hat = rows.rowOfId (42);
    CHECK (kick >= 0 && hat >= 0 && locked.parts[0].locks == ((1u << kick) | (1u << hat))); // 9999 is not a row: left out
    CHECK (plain.parts[0].fills == songfile::fillWheel (songfile::Fill::beat) && locked.parts[0].fills == 0.8);

    // In a recipe-only part the Drummer does not write a locked row (the others depend on the wheel, which differs here).
    bool kickWasWritten = false;

    for (int row = 0; row < rows.count; ++row)
        for (int step = 0; step < 32; ++step)
        {
            const auto a = plain.parts[0].cells[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];
            const auto b = locked.parts[0].cells[static_cast<std::size_t> (row)][static_cast<std::size_t> (step)];

            if (row == kick || row == hat)
            {
                CHECK (b == cell::kDefault);
                kickWasWritten = kickWasWritten || (row == kick && (a & cell::kOnBit) != 0);
            }
        }

    CHECK (kickWasWritten);

    // write() puts the mask in the state; a part with no locks clears the previous song's.
    drummer::DrummerState state;
    state.locks[0] = 0xff;
    state.locks[5] = 0xff;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (locked, p, state, *stacks));
    CHECK (state.locks[0] == locked.parts[0].locks && state.fills[0] == 0.8 && state.locks[5] == 0);
}

TEST (batch_a_saved_song_loads_back_the_very_same_parts_and_drummer_state)
{
    // A song of recipe parts the Drummer wrote, one edited by hand (time offset, cell lock), a manual part, grooves, names, locks and wheels.
    Pattern source;
    drummer::DrummerState sourceState;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (planFor (songOf (kSong), source), source, sourceState, *stacks));

    source.setRawAt (1, 0, 3, cell::pack (true, 77, 100, 1) | cell::kLockMask);
    source.setStepOffsetAt (1, 0, 3, -12);
    source.setRawAt (3, 2, 9, cell::pack (true, 99, 60, 2));
    source.setStepOffsetAt (3, 2, 9, 41);
    source.setPatternName (2, "Big drop");
    sourceState.locks[1] = (1u << 0) | (1u << 3);
    sourceState.fills[0] = 0.37;

    // The song as a file would hold it, built by hand here: every part with all its rows; a part with a recipe also with its recipe, locks and wheel.
    songfile::SongFile t;
    t.schema = songfile::kSchema;
    t.type = songfile::kType;
    t.name = "Equivalence";

    for (int slot = 0; slot < source.getNumParts(); ++slot)
    {
        songfile::PartSpec part;
        part.name = source.getPatternName (slot);
        part.length = source.getNumStepsAt (slot);
        part.hasLength = true;
        part.groove = songfile::grooveSpecOf (source.getGrooveAt (slot));

        std::vector<songfile::RowCells> rows;

        for (int r = 0; r < source.getNumRows(); ++r)
        {
            songfile::RowCells row;
            row.instrument = songfile::instrumentKeyOf (source, r);
            row.hasInstrument = true;

            for (int s = 0; s < kMaxSteps; ++s)
                row.raw[static_cast<std::size_t> (s)] = source.getRawAt (slot, r, s);

            rows.push_back (row);

            if (sourceState.isLocked (slot, r))
                part.locks.push_back (row.instrument);
        }

        for (const auto& u : sourceState.unmapped) // the instruments the instance has no row for are in the file too
        {
            for (const auto& c : u.parts)
                if (c.slot == slot)
                {
                    songfile::RowCells row;
                    row.instrument = u.key;
                    row.hasInstrument = true;
                    row.raw = c.raw;
                    rows.push_back (row);
                }

            if ((u.lockedParts >> slot) & 1u)
                part.locks.push_back (u.key);
        }

        part.rows = std::move (rows);

        if (sourceState.recipe (slot).hasStyle())
            part.recipe = songfile::recipeSpecOf (sourceState.recipe (slot), sourceState.fills[static_cast<std::size_t> (slot)]);

        part.fillsWheel = sourceState.fills[static_cast<std::size_t> (slot)];
        t.parts.push_back (std::move (part));
    }

    // Through the text too: what a saved song file holds is what is applied.
    const auto reread = songfile::parseAndValidate (testsong::withFactoryStyles (songfile::writeSong (t)));
    CHECK (reread.parsed && reread.report.ok());

    Pattern viaJson;
    drummer::DrummerState jsonState;
    const auto plan = planFor (reread.value, viaJson);
    CHECK (plan.ok() && plan.warnings.empty());
    CHECK (drummer::batch::write (plan, viaJson, jsonState, *stacks));

    CHECK (viaJson.getNumParts() == source.getNumParts() && viaJson.getSelectedPattern() == 0);

    for (int slot = 0; slot < source.getNumParts(); ++slot)
    {
        CHECK (cellsOf (viaJson, slot) == cellsOf (source, slot));
        CHECK (viaJson.getNumStepsAt (slot) == source.getNumStepsAt (slot) && viaJson.getPatternName (slot) == source.getPatternName (slot));
        CHECK (viaJson.getGrooveAt (slot) == source.getGrooveAt (slot));
    }

    CHECK (jsonState == sourceState);
    CHECK (cell::offsetOf (viaJson.getRawAt (1, 0, 3)) == -12 && cell::offsetOf (viaJson.getRawAt (3, 2, 9)) == 41);

    // The same through the saver: what songFromPattern writes is what loads back (SongIo.h), without writing the rows of an untouched recipe part.
    Pattern viaSaver;
    drummer::DrummerState saverState;
    const auto text = songio::toText (source, sourceState);
    CHECK (songio::readSong (viaSaver, saverState, text.data(), static_cast<int> (text.size())));
    CHECK (saverState == sourceState);

    for (int slot = 0; slot < source.getNumParts(); ++slot)
        CHECK (cellsOf (viaSaver, slot) == cellsOf (source, slot));
}

TEST (batch_link_contract_a_new_recipe_regenerates_only_a_part_that_comes_without_rows)
{
    // What Pazo's live edit relies on: the patch of a Link push is planned by this very function.
    Pattern p;
    const auto before = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.37, "y": 0.5, "seed": 3 } })"), p);
    const auto after = planFor (songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.9, "y": 0.5, "seed": 3 } })"), p);
    CHECK (before.ok() && after.ok());
    CHECK (before.parts[0].recipe.complexity != after.parts[0].recipe.complexity);
    CHECK (before.parts[0].cells != after.parts[0].cells); // no rows: the generator ran again

    // The snapshot of a Pull carries the recipe and its rows. With the new recipe and the old rows the steps do not move: only the recipe changes.
    drummer::DrummerState state;
    auto stacks = std::make_unique<undo::SectionStacks>();
    CHECK (drummer::batch::write (before, p, state, *stacks));
    std::vector<songfile::EmbeddedStyle> own; // the styles the song carries, as the snapshot of a Pull does: a recipe is written only for a style it carries
    for (const auto& text : state.songStyles)
        own.push_back ({ text, style::parseStyle (text).style });
    CHECK (own.size() == 1);
    const auto pulled = songfile::songFromPattern (p, state, "T", own);
    CHECK (pulled.parts.size() == 1 && pulled.parts[0].rows && pulled.parts[0].recipe);

    auto stale = pulled;
    stale.parts[0].recipe->x = 0.9;
    const auto placebo = planFor (stale, p);
    CHECK (placebo.ok() && placebo.parts[0].recipe.complexity == after.parts[0].recipe.complexity);
    CHECK (placebo.parts[0].cells == before.parts[0].cells && placebo.parts[0].cells != after.parts[0].cells);

    // Dropping `rows` from that part (what a client has to do when it changes the recipe) regenerates exactly what a recipe-only part gets.
    auto regenerated = stale;
    regenerated.parts[0].rows.reset();
    const auto fresh = planFor (regenerated, p);
    CHECK (fresh.ok() && fresh.parts[0].cells == after.parts[0].cells && fresh.parts[0].recipe == after.parts[0].recipe);
}

TEST (batch_link_contract_locked_rows_survive_only_as_rows_so_a_client_regenerates_around_them)
{
    Pattern p;
    const auto rows = drummer::batch::rowsOf (p);
    const int kick = rows.rowOfId (36);
    CHECK (kick >= 0);

    // A part written with its kick locked and then pulled: the pull carries every row of the part and the lock.
    const auto song = songOf (R"({ "length": 32, "recipe": { "style": "rock", "x": 0.3, "seed": 8 }, "locks": ["kick"],
        "rows": [ { "instrument": "kick", "steps": "10001000100010001000100010001000" } ] })");
    const auto kept = planFor (song, p);
    CHECK (kept.ok() && (kept.parts[0].locks & (1u << kick)) != 0);
    const auto kickCells = kept.parts[0].cells[static_cast<std::size_t> (kick)];
    CHECK ((kickCells[0] & cell::kOnBit) != 0 && (kickCells[4] & cell::kOnBit) != 0);

    // Without `rows` the batch has nothing of the lock to keep: the locked row is left empty, not regenerated and not carried over from the instance.
    auto recipeOnly = song;
    recipeOnly.parts[0].rows.reset();
    const auto lost = planFor (recipeOnly, p);
    CHECK (lost.ok() && lost.parts[0].locks == kept.parts[0].locks);
    for (const auto c : lost.parts[0].cells[static_cast<std::size_t> (kick)])
        CHECK (c == cell::kDefault);

    // A new recipe with the locked row sent as the song's own row and the unlocked rows regenerated by the client: the lock, the row and the new recipe all arrive.
    auto moved = song;
    moved.parts[0].recipe->x = 0.8;
    const auto applied = planFor (moved, p);
    CHECK (applied.ok() && applied.parts[0].recipe.complexity == 0.8 && applied.parts[0].locks == kept.parts[0].locks);
    CHECK (applied.parts[0].cells[static_cast<std::size_t> (kick)] == kickCells);
}
