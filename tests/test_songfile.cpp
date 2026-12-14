#include "check.h"
#include "song_fixture.h"

#include "drummer_fixture.h"

#include "PatternState.h"
#include "SongFileParse.h"
#include "SongFileWrite.h"

#include <fstream>
#include <sstream>

using namespace trado;
using trado::style::Code;
using trado::style::Severity;

namespace
{
/** The factory styles by id (parsed once, drummer_fixture.h). */
const style::Style* factoryStyle (const std::string& id)
{
    const auto& s = drummer::fixture::factory (id);
    return s.id.empty() ? nullptr : &s;
}

/** A valid style with this id and a kick and a snare only. */
std::string ownStyle (const std::string& id, const std::string& extra = "")
{
    return R"({ "schema": 1, "type": "style", "id": ")" + id + R"(", "name": "Own )" + id + R"(", )" + extra + R"("anchor": [ { "id": "a", "x": [0, 1],
        "pattern": { "kick": "|X--- ---- X--- ----|", "snare": "|---- X--- ---- X---|" } } ] })";
}

std::string withStyles (const std::string& styles, const std::string& parts)
{
    return R"({ "schema": 1, "type": "song", "name": "T", "styles": [ )" + styles + R"( ], "parts": [ )" + parts + " ] }";
}

songfile::ParseResult check (const std::string& json)
{
    return songfile::parseAndValidate (testsong::withFactoryStyles (json));
}

/** A whole song with these parts (the text of the "parts" list). */
std::string withParts (const std::string& parts)
{
    return R"({ "schema": 1, "type": "song", "name": "T", "parts": [ )" + parts + " ] }";
}

bool hasAt (const style::Report& r, Code code, const std::string& path)
{
    for (const auto& i : r.issues)
        if (i.code == code && i.path == path)
            return true;

    return false;
}

std::string readText (const std::string& path)
{
    std::ifstream in (path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
} // namespace

TEST (songfile_the_example_is_valid_and_reads_every_field)
{
    const auto r = check (readText (TRADO_TEST_DATA_DIR "/rock-example.json"));
    CHECK (r.parsed);
    CHECK (r.report.numErrors() == 0);
    CHECK (r.report.numWarnings() == 0);

    const auto& t = r.value;
    CHECK (t.name == "Rock example" && t.tags == std::vector<std::string> { "rock" });
    CHECK (t.parts.size() == 5);
    CHECK (t.parts[0].length == 16 && t.parts[0].recipe && t.parts[0].recipe->style == "rock");
    CHECK (t.parts[0].recipe->pieces && t.parts[0].recipe->pieces->size() == 3);
    CHECK (t.parts[1].recipe->seed == 11 && t.parts[1].recipe->fill == "half");
    CHECK (t.parts[2].recipe->ways.size() == 2 && t.parts[2].groove.beatEmphasis == 6);
    CHECK (t.parts[3].isManual() && t.parts[3].rows->size() == 3);
    CHECK (t.parts[4].length == 64 && t.parts[4].recipe->seed == 18446744073709551557ull);
}

TEST (songfile_absent_values_take_the_defaults)
{
    const auto r = check (withParts (R"({ "length": 32, "recipe": { "style": "rock" } })"));
    CHECK (r.report.ok());

    const auto& p = r.value.parts[0];
    CHECK (p.name.empty());
    CHECK (! p.recipe->x && ! p.recipe->y && ! p.recipe->pieces && p.recipe->ways.empty());
    CHECK (p.recipe->seed == drummer::DrummerLimits::kDefaultSeed);
    CHECK (p.recipe->fill == "none");
    CHECK (songfile::settingsOf (p.groove) == groove::Settings {});
}

TEST (songfile_another_schema_or_type_is_rejected_and_nothing_else_is_checked)
{
    auto r = check (R"({ "schema": 2, "type": "template", "name": "T", "parts": [] })"); // the previous schema (song): no migration
    CHECK (r.report.has (Code::unsupportedSchema) && r.report.numErrors() == 1);

    r = check (R"({ "schema": 8, "type": "song", "name": "T", "parts": [] })"); // a future one
    CHECK (r.report.has (Code::unsupportedSchema) && r.report.numErrors() == 1);

    r = check (R"({ "schema": 6, "type": "song", "name": "T", "parts": [] })"); // the previous one (D94, rows by id): no migration
    CHECK (r.report.has (Code::unsupportedSchema) && r.report.numErrors() == 1);

    r = check (R"({ "type": "song", "name": "T", "parts": [] })");
    CHECK (r.report.has (Code::unsupportedSchema));

    r = check (R"({ "schema": 1, "type": "template", "name": "T", "parts": [] })"); // the retired type
    CHECK (r.report.has (Code::unsupportedType) && r.report.numErrors() == 1);

    r = check (R"({ "schema": 1, "type": "style", "name": "T", "parts": [] })");
    CHECK (r.report.has (Code::unsupportedType) && r.report.numErrors() == 1);

    r = check ("not json");
    CHECK (! r.parsed && r.report.has (Code::badJson));
}

TEST (songfile_a_style_the_library_does_not_have_is_rejected_with_its_path)
{
    const auto r = check (withParts (R"({ "length": 16, "recipe": { "style": "rock" } }, { "length": 16, "recipe": { "style": "no-such-style" } })"));
    CHECK (! r.report.ok());
    CHECK (hasAt (r.report, Code::unknownStyle, "parts[1].recipe.style"));
    CHECK (r.report.count (Code::unknownStyle) == 1);

    CHECK (hasAt (check (withParts (R"({ "length": 16, "recipe": { } })")).report, Code::missingId, "parts[0].recipe.style"));
    CHECK (hasAt (check (withParts (R"({ "length": 16, "recipe": { "style": "Bad Id" } })")).report, Code::badId, "parts[0].recipe.style"));
}

TEST (songfile_needs_one_to_thirty_two_parts)
{
    CHECK (check (withParts ("")).report.has (Code::badPartCount));

    auto many = [] (int n)
    {
        std::string parts;

        for (int i = 0; i < n; ++i)
            parts += std::string (i > 0 ? ", " : "") + R"({ "length": 16, "recipe": { "style": "rock" } })";

        return parts;
    };

    CHECK (check (withParts (many (33))).report.has (Code::badPartCount));
    CHECK (check (withParts (many (32))).report.ok());
    CHECK (check (withParts (many (1))).report.ok());
    CHECK (check (R"({ "schema": 1, "type": "song", "name": "T" })").report.has (Code::missingField));
}

TEST (songfile_a_part_length_is_1_to_64_and_required)
{
    for (int n : { 16, 32, 64 })
        CHECK (check (withParts (R"({ "length": )" + std::to_string (n) + R"(, "recipe": { "style": "rock" } })")).report.ok());

    // Rows of any length; a recipe needs a bar of 4/4: the Drummer's styles are 16 steps a bar.
    for (int n : { 1, 7, 12, 14, 20, 28, 48 })
    {
        CHECK (check (withParts (R"({ "length": )" + std::to_string (n) + R"(, "rows": [] })")).report.ok());
        CHECK (hasAt (check (withParts (R"({ "length": )" + std::to_string (n) + R"(, "recipe": { "style": "rock" } })")).report,
                      Code::badPartLength, "parts[0].length"));
    }

    for (int n : { 0, 65, 128 })
        CHECK (hasAt (check (withParts (R"({ "length": )" + std::to_string (n) + R"(, "recipe": { "style": "rock" } })")).report,
                      Code::badPartLength, "parts[0].length"));

    CHECK (hasAt (check (withParts (R"({ "recipe": { "style": "rock" } })")).report, Code::missingField, "parts[0].length"));
    CHECK (hasAt (check (withParts (R"({ "length": 16.5, "recipe": { "style": "rock" } })")).report, Code::wrongType, "parts[0].length"));
}

TEST (songfile_a_part_has_a_recipe_rows_or_both_and_never_neither)
{
    CHECK (hasAt (check (withParts (R"({ "length": 16 })")).report, Code::badPart, "parts[0]"));
    CHECK (check (withParts (R"({ "length": 16, "recipe": { "style": "rock" } })")).report.ok());  // the Drummer writes it on load
    CHECK (check (withParts (R"({ "length": 16, "rows": [] })")).report.ok());                      // an empty manual part
    CHECK (check (withParts (R"({ "length": 16, "recipe": { "style": "rock" }, "rows": [] })")).report.ok()); // the steps as they are, the recipe kept
}

TEST (songfile_locks_and_the_fills_wheel_are_optional_and_checked)
{
    auto r = check (withParts (R"({ "length": 32, "recipe": { "style": "rock", "fill": "half" }, "locks": ["kick", "name:Cowbell"], "fillsWheel": 0.5 })"));
    CHECK (r.report.ok() && r.value.parts[0].locks == std::vector<std::string> ({ "kick", "name:Cowbell" }) && r.value.parts[0].fillsWheel && *r.value.parts[0].fillsWheel == 0.5);

    r = check (withParts (R"({ "length": 16, "rows": [] })"));
    CHECK (r.value.parts[0].locks.empty() && ! r.value.parts[0].fillsWheel);

    r = check (withParts (R"({ "length": 32, "rows": [], "locks": ["nothing", "kick", "kick", "name:"], "fillsWheel": 1.5 })"));
    CHECK (hasAt (r.report, Code::badRowId, "parts[0].locks[0]") && hasAt (r.report, Code::badRowId, "parts[0].locks[2]") && hasAt (r.report, Code::badRowId, "parts[0].locks[3]"));
    CHECK (hasAt (r.report, Code::badRange, "parts[0].fillsWheel"));

    CHECK (hasAt (check (withParts (R"({ "length": 16, "rows": [], "locks": "1" })")).report, Code::wrongType, "parts[0].locks"));
    CHECK (hasAt (check (withParts (R"({ "length": 16, "rows": [], "fillsWheel": "x" })")).report, Code::wrongType, "parts[0].fillsWheel"));

    // A wheel in another zone than recipe.fill is not an error: the wheel wins, with a warning.
    r = check (withParts (R"({ "length": 32, "recipe": { "style": "rock", "fill": "none" }, "fillsWheel": 1 })"));
    CHECK (r.report.ok() && hasAt (r.report, Code::fillIgnored, "parts[0].fillsWheel"));
}

TEST (songfile_a_song_writes_and_reads_back_whole_recipe_rows_both_locks_wheel_and_time_offsets)
{
    const auto json = withParts (R"({ "name": "A", "length": 16, "recipe": { "style": "rock", "x": 0.25, "seed": 7, "fill": "beat" } },
        { "name": "B", "length": 32, "rows": [ { "instrument": "name:Cowbell", "steps": "1000000010000000", "ofs": "-5 0 0 0 0 0 0 0 0 0 0 0 0 0 0 63", "clk": "1000000000000000" }, { "instrument": "snare" } ] },
        { "name": "C", "length": 16, "recipe": { "style": "rock" }, "rows": [ { "instrument": "snare", "steps": "0010" } ], "locks": ["snare", "name:Cowbell"], "fillsWheel": 0.375,
          "groove": { "swing": 60, "rate": "1/8" } })");
    const auto first = check (json);
    CHECK (first.report.ok());
    CHECK (first.value.parts[1].rows->front().raw[0] != cell::kDefault && cell::offsetOf (first.value.parts[1].rows->front().raw[0]) == -5);
    CHECK (cell::offsetOf (first.value.parts[1].rows->front().raw[15]) == 63);

    const auto text = songfile::writeSong (first.value);
    const auto second = check (text);
    CHECK (second.report.ok());
    CHECK (songfile::writeSong (second.value) == text); // text -> model -> text is the same text

    CHECK (second.value.parts[0].recipe && ! second.value.parts[0].rows);
    CHECK (! second.value.parts[1].recipe && second.value.parts[1].rows && second.value.parts[1].rows->size() == 2);
    const auto& c = second.value.parts[2];
    CHECK (c.recipe && c.rows && c.locks == std::vector<std::string> ({ "snare", "name:Cowbell" }) && c.fillsWheel && *c.fillsWheel == 0.375);
    CHECK (c.rows->front().instrument == "snare" && (c.rows->front().raw[2] & cell::kOnBit) != 0);
    CHECK (cell::offsetOf (second.value.parts[1].rows->front().raw[0]) == -5 && (second.value.parts[1].rows->front().raw[0] & cell::kLockMask) != 0);
}

TEST (songfile_bpm_is_optional_in_range_and_written_back)
{
    const std::string parts = R"("parts": [ { "length": 16, "rows": [] } ] })";
    auto r = check (R"({ "schema": 1, "type": "song", "name": "T", "bpm": 126, )" + parts);
    CHECK (r.report.numErrors() == 0 && r.value.bpm == 126);
    CHECK (songfile::writeSong (r.value).find ("\"bpm\": 126") != std::string::npos);
    CHECK (check (R"({ "schema": 1, "type": "song", "name": "T", )" + parts).value.bpm == 0);
    CHECK (songfile::writeSong (check (R"({ "schema": 1, "type": "song", "name": "T", )" + parts).value).find ("bpm") == std::string::npos);
    CHECK (hasAt (check (R"({ "schema": 1, "type": "song", "name": "T", "bpm": 29, )" + parts).report, Code::badRange, "bpm"));
    CHECK (hasAt (check (R"({ "schema": 1, "type": "song", "name": "T", "bpm": 301, )" + parts).report, Code::badRange, "bpm"));
}

TEST (songfile_use_and_energy_are_optional_checked_and_written_back)
{
    const std::string parts = R"("parts": [ { "length": 16, "rows": [] } ] })";
    auto r = check (R"({ "schema": 1, "type": "song", "name": "T", "use": "live", "energy": 4, )" + parts);
    CHECK (r.report.numErrors() == 0 && r.value.use == "live" && r.value.energy == 4);
    const auto text = songfile::writeSong (r.value);
    CHECK (text.find ("\"use\": \"live\"") != std::string::npos && text.find ("\"energy\": 4") != std::string::npos);
    CHECK (songfile::writeSong (check (R"({ "schema": 1, "type": "song", "name": "T", )" + parts).value).find ("energy") == std::string::npos);
    CHECK (hasAt (check (R"({ "schema": 1, "type": "song", "name": "T", "use": "Live Show", )" + parts).report, Code::badTag, "use"));
    CHECK (hasAt (check (R"({ "schema": 1, "type": "song", "name": "T", "energy": 6, )" + parts).report, Code::badRange, "energy"));
    CHECK (hasAt (check (R"({ "schema": 1, "type": "song", "name": "T", "energy": 0, "use": "", "bpm": 0, )" + parts).report, Code::badRange, "energy") == false);
}

TEST (songfile_values_out_of_range_are_errors_with_their_path)
{
    const auto r = check (withParts (R"({ "length": 32, "recipe": { "style": "rock", "x": 1.5, "y": -0.1, "ways": { "hihat": 0.7, "snare": -0.5 }, "fill": "huge" },
        "groove": { "swing": 80, "humanize_velocity": 31, "humanize_timing_ms": 21, "accent_velocity": 0, "beat_emphasis": 21, "note_length": 9,
                    "flam_ms": 51, "rate": "1/5" } })"));
    CHECK (hasAt (r.report, Code::badRange, "parts[0].recipe.x"));
    CHECK (hasAt (r.report, Code::badRange, "parts[0].recipe.y"));
    CHECK (hasAt (r.report, Code::badRange, "parts[0].recipe.ways.hihat"));
    CHECK (! hasAt (r.report, Code::badRange, "parts[0].recipe.ways.snare"));
    CHECK (hasAt (r.report, Code::badFill, "parts[0].recipe.fill"));

    for (const char* key : { "swing", "humanize_velocity", "humanize_timing_ms", "accent_velocity", "beat_emphasis", "note_length", "flam_ms", "rate" })
        CHECK (hasAt (r.report, Code::badGrooveSetting, std::string ("parts[0].groove.") + key));

    CHECK (r.report.numErrors() == 12);
}

TEST (songfile_the_groove_reads_every_value_and_the_rate_label)
{
    const auto r = check (withParts (R"({ "length": 16, "rows": [], "groove": { "swing": 62, "humanize_velocity": 5, "humanize_timing_ms": 3,
        "accent_velocity": 110, "beat_emphasis": 4, "note_length": 80, "flam_ms": 12, "rate": "1/8T" } })"));
    CHECK (r.report.ok());

    const auto g = songfile::settingsOf (r.value.parts[0].groove);
    CHECK (g.swing == 62 && g.humanizeVelocity == 5 && g.humanizeTiming == 3 && g.accentVelocity == 110 && g.beatEmphasis == 4
           && g.noteLength == 80 && g.flamTime == 12 && g.patternRate == 4);
    CHECK (groove::isValid (g));
}

TEST (songfile_pieces_must_exist_and_a_piece_without_material_is_a_warning)
{
    auto r = check (withStyles (ownStyle ("ks"), R"({ "length": 16, "recipe": { "style": "ks", "pieces": ["kick", "ride", "drum", "kick"], "ways": { "bell": 0.1 } } })"));
    CHECK (hasAt (r.report, Code::unknownPiece, "parts[0].recipe.pieces[2]"));
    CHECK (hasAt (r.report, Code::unknownPiece, "parts[0].recipe.pieces[3]")); // repeated
    CHECK (hasAt (r.report, Code::unknownPiece, "parts[0].recipe.ways.bell"));
    CHECK (hasAt (r.report, Code::pieceWithoutMaterial, "parts[0].recipe.pieces[1]"));
    CHECK (r.report.numErrors() == 3);

    r = check (withStyles (ownStyle ("ks"), R"({ "length": 16, "recipe": { "style": "ks", "pieces": ["ride"] } })"));
    CHECK (r.report.ok() && r.report.has (Code::noPieces));

    r = check (withStyles (ownStyle ("ks"), R"({ "length": 16, "recipe": { "style": "ks", "pieces": [] } })"));
    CHECK (r.report.ok() && r.report.has (Code::noPieces));
}

TEST (songfile_a_fill_on_16_steps_is_a_warning)
{
    auto r = check (withParts (R"({ "length": 16, "recipe": { "style": "rock", "fill": "bar" } })"));
    CHECK (r.report.ok() && hasAt (r.report, Code::fillIgnored, "parts[0].recipe.fill"));

    r = check (withParts (R"({ "length": 32, "recipe": { "style": "rock", "fill": "beat" } })"));
    CHECK (r.report.ok() && r.report.issues.empty());

    songfile::Fill f {};
    CHECK (songfile::fillFromName ("half", f) && f == songfile::Fill::half && ! songfile::fillFromName ("Half", f));
    CHECK (drummer::fillStepsForWheel (songfile::fillWheel (songfile::Fill::none)) == 0);
    CHECK (drummer::fillStepsForWheel (songfile::fillWheel (songfile::Fill::beat)) == 4);
    CHECK (drummer::fillStepsForWheel (songfile::fillWheel (songfile::Fill::half)) == 8);
    CHECK (drummer::fillStepsForWheel (songfile::fillWheel (songfile::Fill::bar)) == 16);
}

TEST (songfile_the_seed_is_an_exact_integer_or_a_text_of_digits)
{
    auto seedOf = [] (const std::string& seed)
    {
        return check (withParts (R"({ "length": 16, "recipe": { "style": "rock", "seed": )" + seed + " } }"));
    };

    CHECK (seedOf ("0").value.parts[0].recipe->seed == 0);
    CHECK (seedOf ("9007199254740991").value.parts[0].recipe->seed == 9007199254740991ull);
    CHECK (seedOf ("\"18446744073709551615\"").value.parts[0].recipe->seed == 18446744073709551615ull);
    CHECK (seedOf ("\"42\"").value.parts[0].recipe->seed == 42);

    for (const char* bad : { "9007199254740992", "-1", "1.5", "\"18446744073709551616\"", "\"12a\"", "\"\"", "\"-3\"" })
        CHECK (hasAt (seedOf (bad).report, Code::badSeed, "parts[0].recipe.seed"));

    CHECK (hasAt (seedOf ("true").report, Code::wrongType, "parts[0].recipe.seed"));
}

TEST (songfile_a_manual_row_reads_like_a_row_of_a_song)
{
    const auto r = check (withParts (R"({ "length": 16, "rows": [ { "instrument": "kick", "steps": "1001", "vel": "90 100 100 64", "chance": "100 100 100 50",
        "rep": "2", "acc": "0001", "flam": "1", "cond": "0 0 0 3", "clk": "1" } ] })"));
    CHECK (r.report.ok());

    const auto& row = (*r.value.parts[0].rows)[0];
    CHECK (row.instrument == "kick");
    CHECK (row.raw[0] == (cell::pack (true, 90, 100, 2) | cell::kFlamMask | cell::kLockMask));
    CHECK (row.raw[1] == cell::kDefault);
    CHECK (row.raw[3] == (cell::pack (true, 64, 50, 1) | cell::kAccentMask | (3u << cell::kConditionShift)));
    CHECK (row.raw[4] == cell::kDefault && row.raw[63] == cell::kDefault);

    // The same text through the reader of songs gives the same cells.
    juce::XmlElement song ("ROW");
    for (auto [k, v] : { std::pair<const char*, const char*> { "steps", "1001" }, { "vel", "90 100 100 64" }, { "chance", "100 100 100 50" }, { "rep", "2" },
                         { "acc", "0001" }, { "flam", "1" }, { "cond", "0 0 0 3" }, { "clk", "1" } })
        song.setAttribute (k, v);

    std::array<std::uint32_t, kMaxSteps> fromSong {};
    CHECK (state::parseRowCells (song, fromSong) && fromSong == row.raw);
}

TEST (songfile_bad_cells_are_errors_with_the_attribute_path)
{
    const auto r = check (withParts (R"({ "length": 16, "rows": [ { "instrument": "kick", "steps": "10x1", "vel": "200", "chance": "101", "rep": "5", "cond": "12",
        "acc": "2" }, { "instrument": "kick" }, { "instrument": "nothing" }, { "steps": "1" }, { "instrument": "snare", "vel": 100 } ] })"));
    CHECK (hasAt (r.report, Code::badCells, "parts[0].rows[0].steps"));
    CHECK (hasAt (r.report, Code::badCells, "parts[0].rows[0].vel"));
    CHECK (hasAt (r.report, Code::badCells, "parts[0].rows[0].chance"));
    CHECK (hasAt (r.report, Code::badCells, "parts[0].rows[0].rep"));
    CHECK (hasAt (r.report, Code::badCells, "parts[0].rows[0].cond"));
    CHECK (hasAt (r.report, Code::badCells, "parts[0].rows[0].acc"));
    CHECK (hasAt (r.report, Code::badRowId, "parts[0].rows[1].instrument"));      // repeated
    CHECK (hasAt (r.report, Code::badRowId, "parts[0].rows[2].instrument"));      // "nothing" is no instrument
    CHECK (hasAt (r.report, Code::missingField, "parts[0].rows[3].instrument"));
    CHECK (hasAt (r.report, Code::wrongType, "parts[0].rows[4].vel"));

    std::string longSteps (65, '1');
    CHECK (hasAt (check (withParts (R"({ "length": 16, "rows": [ { "instrument": "kick", "steps": ")" + longSteps + R"(" } ] })")).report, Code::badCells,
                  "parts[0].rows[0].steps"));
}

TEST (songfile_names_tags_and_unknown_fields)
{
    auto r = check (R"({ "schema": 1, "type": "song", "name": "", "tags": ["rock", "Rock", "rock"], "extra": 1,
        "parts": [ { "name": "a name that is longer than 24", "length": 16, "rows": [], "colour": "red" } ] })");
    CHECK (hasAt (r.report, Code::missingName, "name"));
    CHECK (hasAt (r.report, Code::badTag, "tags[1]"));
    CHECK (hasAt (r.report, Code::badTag, "tags[2]"));
    CHECK (hasAt (r.report, Code::badName, "parts[0].name"));
    CHECK (hasAt (r.report, Code::unknownField, "extra"));
    CHECK (hasAt (r.report, Code::unknownField, "parts[0].colour"));

    for (const auto& i : r.report.issues) // the song format is exact: a key it does not have is an error, with its path
        if (i.code == Code::unknownField)
            CHECK (i.severity == Severity::error);

    r = check (withParts (R"({ "name": "Twenty four bytes long!!", "length": 16, "rows": [] })"));
    CHECK (r.value.parts[0].name.size() == 24 && r.report.ok());
}

TEST (songfile_the_broken_example_has_errors)
{
    const auto r = check (readText (TRADO_TEST_DATA_DIR "/broken_song.json"));
    CHECK (r.parsed && ! r.report.ok());
    CHECK (r.report.has (Code::unknownStyle) && r.report.has (Code::badPartLength) && r.report.has (Code::badPart) && r.report.has (Code::badCells));
}

// --- Styles of the song itself  ----------------------------------------------------------------------------------------

namespace
{
const std::string kOwnPart = R"({ "length": 16, "recipe": { "style": "own" } })";
} // namespace

TEST (songfile_embedded_styles_are_read_and_a_recipe_can_name_them)
{
    const auto r = check (withStyles (ownStyle ("own"), kOwnPart));
    CHECK (r.parsed && r.report.ok() && r.report.numWarnings() == 0);
    CHECK (r.value.styles.size() == 1 && r.value.styles[0].style.id == "own" && ! r.value.styles[0].json.empty());

    // Without it the same recipe names a style nobody has.
    CHECK (hasAt (check (withParts (kOwnPart)).report, Code::unknownStyle, "parts[0].recipe.style"));

    // No styles key = no styles; the key is optional (a recipe then names nothing, D119).
    CHECK (songfile::parseAndValidate (withParts (R"({ "length": 16, "rows": [] })")).value.styles.empty());
    CHECK (hasAt (songfile::parseAndValidate (withParts (R"({ "length": 16, "recipe": { "style": "rock" } })")).report, Code::unknownStyle, "parts[0].recipe.style"));
}

TEST (songfile_embedded_styles_follow_the_rules_of_a_factory_style_with_the_path_under_styles)
{
    // A style without its anchor, one with a bad pattern character and a style with the wrong type.
    auto r = check (withStyles (R"({ "schema": 1, "type": "style", "id": "no-anchor", "name": "N" },
        { "schema": 1, "type": "style", "id": "bad-char", "name": "B", "anchor": [ { "id": "a", "x": [0, 1],
          "pattern": { "kick": "|X--- ---Q X--- ----|", "snare": "|---- X--- ---- X---|" } } ] },
        { "schema": 2, "type": "style", "id": "old", "name": "O" })", kOwnPart));
    CHECK (hasAt (r.report, Code::noAnchor, "styles[0].anchor"));
    CHECK (hasAt (r.report, Code::badChar, "styles[1].anchor[0].pattern.kick"));
    CHECK (hasAt (r.report, Code::unsupportedSchema, "styles[2].schema"));

    // Not an object, not a list.
    r = check (withStyles ("3", kOwnPart));
    CHECK (hasAt (r.report, Code::wrongType, "styles[0]"));
    r = check (R"({ "schema": 1, "type": "song", "name": "T", "styles": "own", "parts": [ )" + kOwnPart + " ] }");
    CHECK (hasAt (r.report, Code::wrongType, "styles"));

    // An unknown field inside a style is the warning a style file gets, under its path.
    r = check (withStyles (ownStyle ("own", R"("colour": "red", )"), kOwnPart));
    CHECK (r.report.ok() && hasAt (r.report, Code::unknownField, "styles[0].colour"));
}

TEST (songfile_an_embedded_id_may_be_a_factory_one_and_then_wins_inside_the_song_but_twice_is_an_error)
{
    // The song's "rock" is its own, whatever the factory has: the recipe resolves to it (a kick and a snare only).
    const auto r = check (withStyles (ownStyle ("rock"), R"({ "length": 16, "recipe": { "style": "rock", "pieces": ["hihat"] } })"));
    CHECK (r.report.ok());
    CHECK (hasAt (r.report, Code::pieceWithoutMaterial, "parts[0].recipe.pieces[0]")); // the embedded rock has no hi-hat: the factory one has

    const auto lookup = songfile::embeddedLookup (r.value);
    CHECK (lookup ("rock") == &r.value.styles[0].style);
    CHECK (lookup ("pop") == nullptr && lookup ("nothing-like-it") == nullptr); // nothing but the song's own styles

    // The same id twice among the song's own styles is the error.
    const auto twice = check (withStyles (ownStyle ("own") + "," + ownStyle ("own"), kOwnPart));
    CHECK (hasAt (twice.report, Code::duplicateId, "styles[1].id") && twice.report.numErrors() == 1);
}
