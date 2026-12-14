#include "check.h"

#include "Style.h"
#include "StyleParse.h"
#include "StyleValidate.h"
#include "Library.h"

#include <algorithm>
#include <array>
#include <unordered_set>

using namespace trado::style;

namespace
{
std::string styleJson (const std::string& id)
{
    for (const auto& source : embeddedFactory())
        if (source.fileName == id + ".json")
            return source.text;
    CHECK (false);
    return {};
}

Style load (const std::string& id)
{
    const auto r = parseAndValidate (styleJson (id));

    if (! r.report.issues.empty())
        for (const auto& i : r.report.issues)
            std::printf ("    %s: %s\n", i.path.c_str(), i.message.c_str());

    CHECK (r.report.issues.empty());
    return r.style;
}

Style house() { return load ("house"); }

bool rejects (const Style& s, Code code)
{
    const auto r = validate (s);
    return ! r.ok() && r.has (code);
}

bool rejectsText (const std::string& json, Code code)
{
    const auto r = parseAndValidate (json);
    return r.parsed && ! r.report.ok() && r.report.has (code);
}
} // namespace

// --- Patterns ---------------------------------------------------------------------------------------------------------

TEST (style_factory_catalogue_has_unique_ids_and_one_genre)
{
    const auto sources = embeddedFactory();
    CHECK (sources.size() == 80);
    const std::array<std::string, 20> genres {
        "rock", "pop", "metal", "punk", "ballad", "funk", "soul", "rnb", "country", "blues",
        "jazz", "latin", "reggae", "hip-hop", "house", "techno", "electro", "breakbeat", "disco", "edm"
    };
    std::unordered_set<std::string> ids;
    for (const auto& source : sources)
    {
        const auto r = parseAndValidate (source.text);
        CHECK (r.parsed && r.report.ok());
        CHECK (ids.insert (r.style.id).second);
        CHECK (source.fileName == r.style.id + ".json");
        CHECK (std::count_if (r.style.tags.begin(), r.style.tags.end(), [&] (const std::string& tag)
               { return std::find (genres.begin(), genres.end(), tag) != genres.end(); }) == 1);
    }
}

TEST (style_decode_a_bar)
{
    const auto r = decodePattern ("|O---o---g---X---|");
    CHECK (r.ok() && r.value.bars == 1 && r.value.steps.size() == 16);
    CHECK (r.value.steps[0] == Hit::accent && r.value.steps[4] == Hit::normal && r.value.steps[8] == Hit::ghost);
    CHECK (r.value.steps[12] == Hit::accent && r.value.steps[1] == Hit::none);
}

TEST (style_decode_groups_of_four_and_two_bars)
{
    const auto r = decodePattern ("|O--- ---- ---- ----|x--- ---- ---- ----|");
    CHECK (r.ok() && r.value.bars == 2 && r.value.steps.size() == 32);
    CHECK (r.value.steps[16] == Hit::normal);
    CHECK (decodePattern ("|O---o---g---X---|").value.steps == decodePattern ("|O--- o--- g--- X---|").value.steps);
}

TEST (style_decode_fill_lengths)
{
    CHECK (decodePattern ("|O-oo|", 4).ok());
    CHECK (decodePattern ("|O-oo|", 16).problem == PatternProblem::badBarLength);
    CHECK (decodePattern ("|O--- O---|", 8).ok());
}

TEST (style_decode_problems)
{
    CHECK (decodePattern ("O---O---O---O---").problem == PatternProblem::noDelimiters);
    CHECK (decodePattern ("|O---O---O---O---").problem == PatternProblem::noDelimiters);
    CHECK (decodePattern ("").problem == PatternProblem::noDelimiters);
    CHECK (decodePattern ("||").problem == PatternProblem::emptyBar);

    const auto bad = decodePattern ("|O---O---O---O---|O---O-.-O---O---|");
    CHECK (bad.problem == PatternProblem::badChar && bad.badChar == '.' && bad.bar == 1);

    const auto len = decodePattern ("|O---O---O---O--|");
    CHECK (len.problem == PatternProblem::badBarLength && len.found == 15 && len.bar == 0);
}

TEST (style_euclid_expands_and_repeats)
{
    const auto d = expandEuclid ({ 3, 8, 0 }, Hit::ghost, 1);
    CHECK (d.bars == 1 && d.steps.size() == 16);
    CHECK (d.steps[0] == Hit::ghost && d.steps[8] == Hit::ghost);
    int hits = 0;

    for (auto h : d.steps)
        hits += h != Hit::none ? 1 : 0;

    CHECK (hits == 6);
    CHECK (hitOfName ("accent") == Hit::accent && hitOfName ("ghost") == Hit::ghost && hitOfName ("other") == Hit::normal);
}

// --- Ranges and selection ---------------------------------------------------------------------------------------------

TEST (style_spans_are_half_open_and_the_last_one_reaches_one)
{
    const Span low { 0.0, 0.7 }, high { 0.7, 1.0 };
    CHECK (low.contains (0.0) && low.contains (0.69) && ! low.contains (0.7));
    CHECK (high.contains (0.7) && high.contains (1.0) && ! high.contains (0.69));
    CHECK (! (Span { 0.0, 0.5 }).contains (1.0));
}

TEST (style_eligible_picks_the_highest_min_that_contains_the_point)
{
    std::vector<RoleLevel> levels (3);
    levels[0].x = { 0.0, 1.0 };
    levels[1].x = { 0.4, 1.0 };
    levels[2].x = { 0.4, 1.0 };
    levels[2].y = Span { 0.5, 1.0 };

    CHECK (eligibleLevels (levels, 0.2, 0.0) == std::vector<int> { 0 });
    CHECK (eligibleLevels (levels, 0.5, 0.0) == std::vector<int> { 1 });
    CHECK (eligibleLevels (levels, 0.5, 0.6) == (std::vector<int> { 1, 2 }));
    CHECK (eligibleLevels (levels, 1.0, 1.0) == (std::vector<int> { 1, 2 }));
}

TEST (style_eligible_is_empty_where_no_level_contains_the_point)
{
    std::vector<RoleLevel> levels (1);
    levels[0].x = { 0.2, 0.6 };
    levels[0].y = Span { 0.0, 0.7 };

    CHECK (eligibleLevels (levels, 0.1, 0.0).empty());
    CHECK (eligibleLevels (levels, 0.6, 0.0).empty());
    CHECK (eligibleLevels (levels, 0.3, 0.7).empty());
    CHECK (eligibleLevels (levels, 0.3, 0.69).size() == 1);
}

TEST (style_fills_are_chosen_by_x_and_y)
{
    std::vector<FillOption> fills (2);
    fills[0].x = { 0.0, 1.0 };
    fills[0].y = Span { 0.0, 0.7 };
    fills[1].x = { 0.0, 1.0 };
    fills[1].y = Span { 0.7, 1.0 };

    CHECK (eligibleFills (fills, 0.5, 0.2) == std::vector<int> { 0 });
    CHECK (eligibleFills (fills, 0.5, 0.7) == std::vector<int> { 1 });
}

// --- The factory styles -----------------------------------------------------------------------------------------------

TEST (style_the_factory_styles_validate_clean)
{
    for (const char* id : { "rock", "house", "breakbeat", "pop", "metal", "techno" })
    {
        const auto s = load (id);
        CHECK (s.schema == 1 && s.id == id);
        CHECK (s.anchor.size() >= 2 && ! s.fills.beat.empty() && ! s.fills.half.empty() && ! s.fills.bar.empty());

        // Each shows a level of two bars (32 steps) somewhere in its anchor.
        bool twoBars = false;

        for (const auto& a : s.anchor)
        {
            const auto d = decodePattern (a.pattern[0].text);
            twoBars = twoBars || d.value.bars == 2;
        }

        CHECK (twoBars);
    }
}

TEST (style_parses_the_house_example)
{
    const auto s = house();

    CHECK (s.schema == 1 && s.type == "style" && s.id == "house");
    CHECK (s.start.x == 0.3 && s.start.y == 0.5 && s.start.pieces && s.start.pieces->size() == 3);
    CHECK (s.suggested.swing == 56 && s.suggested.humanizeVelocity == 3 && s.suggested.humanizeTiming == 1);
    CHECK (s.choke.size() == 1 && s.choke[0] == (std::vector<std::string> { "hat", "hat_open" }));

    CHECK (s.dynamics.yScaleLow == 0.75 && s.dynamics.yScaleHigh == 1.0);
    CHECK (s.dynamics.byDefault.strong && s.dynamics.byDefault.strong->min == 106);
    CHECK (s.dynamics.roles.size() == 5 && s.dynamics.roles[0].first == "kick");

    CHECK (s.anchor.size() == 2 && s.anchor[1].id == "jack" && s.anchor[1].x.min == 0.7);
    CHECK (s.anchor[0].pattern.size() == 2 && s.anchor[0].pattern[0].role == "kick");

    CHECK (s.roles.size() == 7 && s.roles[0].role == "hat" && s.roles[0].levels.size() == 3);
    CHECK (s.roles[0].levels[0].y && s.roles[0].levels[0].y->max == 0.7);
    CHECK (s.roles[2].role == "hat_open" && ! s.roles[2].levels[0].y);
    CHECK (s.roles[4].role == "rim" && s.roles[4].levels[0].euclid && s.roles[4].levels[0].euclid->hits == 5);

    CHECK (s.fills.beat.size() == 2 && s.fills.half.size() == 2 && s.fills.bar.size() == 4);
    CHECK (s.fills.bar[0].y && s.fills.bar[0].y->max == 0.7 && s.fills.bar[1].y && s.fills.bar[1].y->min == 0.7);
}

TEST (style_the_house_example_derived_data)
{
    const auto s = house();
    using trado::style::roleBit;

    const auto material = rolesWithMaterial (s);
    CHECK ((material & roleBit (Role::kick)) != 0 && (material & roleBit (Role::tom2)) != 0);
    CHECK ((material & roleBit (Role::tom1)) != 0);  // only in a fill, still material
    CHECK ((material & roleBit (Role::ride)) != 0 && (material & roleBit (Role::snare)) != 0);

    const auto start = startPieces (s);
    CHECK (start == ((1u << static_cast<int> (Piece::kick)) | (1u << static_cast<int> (Piece::clap)) | (1u << static_cast<int> (Piece::hihat))));
    CHECK (piecesWithMaterial (s) == 0xFFu);
}

TEST (style_the_pad_has_no_ride_below_and_no_hat_above_the_relevo)
{
    const auto s = house();
    const auto& hat = s.roles[0].levels;
    const auto& ride = s.roles[1].levels;

    CHECK (! eligibleLevels (hat, 0.5, 0.69).empty() && eligibleLevels (ride, 0.5, 0.69).empty());
    CHECK (eligibleLevels (hat, 0.5, 0.7).empty() && ! eligibleLevels (ride, 0.5, 0.7).empty());
    CHECK (eligibleAnchor (s.anchor, 0.69) == std::vector<int> { 0 } && eligibleAnchor (s.anchor, 0.7) == std::vector<int> { 1 });
    CHECK (eligibleAnchor (s.anchor, 1.0) == std::vector<int> { 1 });
}

TEST (style_velocity_resolves_role_then_default_then_general)
{
    const auto s = house();
    CHECK (resolveVelocity (s, "kick", 'X').min == 114);
    CHECK (resolveVelocity (s, "tom1", 'X').min == 106);       // the style's default
    CHECK (resolveVelocity (s, "hat_open", 'o').min == 60);    // the role has no ghost: the default one
    CHECK (resolveVelocity (Style {}, "kick", 'o').min == 25);  // the general one
}

// --- Rejections (the style is changed in memory, then validated) -------------------------------------------------------------

TEST (style_rejects_other_schemas_and_types)
{
    auto s = house();
    s.schema = 0;
    CHECK (rejects (s, Code::unsupportedSchema));
    s.schema = 2;
    CHECK (rejects (s, Code::unsupportedSchema));
    s = house();
    s.type = "profile";
    CHECK (rejects (s, Code::reservedType));
    s.type = "kit";
    CHECK (rejects (s, Code::unsupportedType));
}

TEST (style_rejects_bad_patterns)
{
    auto s = house();
    s.anchor[0].pattern[0].text = "|O---O---O---O--.|";
    CHECK (rejects (s, Code::badChar));

    s = house();
    s.roles[0].levels[0].pattern = "|---x---x---x---x";
    CHECK (rejects (s, Code::badPattern));

    s = house();
    s.roles[0].levels[0].pattern = "|---x---x---x--x|";
    CHECK (rejects (s, Code::badLength));

    s = house();
    s.roles[2].levels[0].pattern = "|--x---x---x---x-|--x---x---x---x-|--x---x---x---x-|";
    CHECK (rejects (s, Code::badLength));
}

TEST (style_rejects_a_fill_of_the_wrong_length_or_y)
{
    auto s = house();
    s.fills.beat[0].pattern[0].text = "|O--|";
    CHECK (rejects (s, Code::badLength));

    s = house();
    s.fills.bar[0].y = Span { 0.7, 0.7 };
    CHECK (rejects (s, Code::badRange));
}

TEST (style_rejects_an_anchor_with_mixed_bars_or_a_gap)
{
    auto s = house();
    s.anchor[1].pattern[0].text = "|O--- O--- O--- O---|";  // kick one bar, clap two bars
    CHECK (rejects (s, Code::barCountMismatch));

    s = house();
    s.anchor[1].x = { 0.8, 1.0 };
    CHECK (rejects (s, Code::coverageGap));

    s = house();
    s.anchor[0].x = { 0.0, 0.6 };
    CHECK (rejects (s, Code::coverageGap));

    s = house();
    s.anchor[1].x = { 0.7, 0.9 };
    CHECK (rejects (s, Code::coverageGap));
}

TEST (style_rejects_a_role_in_the_anchor_and_in_roles)
{
    auto s = house();
    s.roles[3].role = "clap";  // snare -> clap, which the anchor already has
    CHECK (rejects (s, Code::anchorRole));

    s = house();
    s.anchor[0].pattern[1].role = "hat";
    CHECK (rejects (s, Code::anchorRole));
}

TEST (style_rejects_bad_ranges_and_levels)
{
    auto s = house();
    s.roles[1].levels[0].y = Span { 0.7, 0.7 };
    CHECK (rejects (s, Code::badRange));

    s = house();
    s.roles[0].levels[0].x = { 0.15, 1.5 };
    CHECK (rejects (s, Code::badRange));

    s = house();
    s.roles[4].levels[0].pattern = "|x---------------|";  // both a pattern and euclid
    CHECK (rejects (s, Code::badLevel));

    s = house();
    s.roles[4].levels[0].euclid.reset();  // neither
    CHECK (rejects (s, Code::badLevel));

    s = house();
    s.roles[4].levels[0].euclid->hits = 20;
    CHECK (rejects (s, Code::badEuclid));

    s = house();
    s.roles[4].levels[0].euclid->rotation = 16;
    CHECK (rejects (s, Code::badEuclid));

    s = house();
    s.roles[4].levels[0].hit = "loud";
    CHECK (rejects (s, Code::badLevel));
}

TEST (style_rejects_bad_roles_and_choke)
{
    auto s = house();
    s.choke = { { "hat", "maracas" } };
    CHECK (rejects (s, Code::unknownRole));
    s.choke = { { "hat" } };
    CHECK (rejects (s, Code::badChoke));
    s.choke = { { "hat", "hat" } };
    CHECK (rejects (s, Code::badChoke));
    s.choke = { { "hat", "hat_open" }, { "hat", "ride" } };
    CHECK (rejects (s, Code::badChoke));

    s = house();
    s.roles[1].role = "maracas";
    CHECK (rejects (s, Code::unknownRole));
}

TEST (style_rejects_two_roles_of_a_choke_group_in_one_step)
{
    auto s = house();
    s.roles[2].levels[0].pattern = "|x-x---x---x---x-|";  // the open hat now hits step 0, where the hat hits too
    CHECK (rejects (s, Code::chokeConflict));

    s.choke.clear();
    CHECK (! rejects (s, Code::chokeConflict));
}

TEST (style_rejects_bad_dynamics_and_settings)
{
    auto s = house();
    s.dynamics.yScaleLow = 0.0;
    CHECK (rejects (s, Code::badRule));

    s = house();
    s.dynamics.byDefault.strong = VelSpan { 106, 140 };
    CHECK (rejects (s, Code::badVelocity));

    s = house();
    s.suggested.swing = 90;
    CHECK (rejects (s, Code::badGrooveSetting));

    s = house();
    s.start.x = 1.3;
    CHECK (rejects (s, Code::badStart));

    s = house();
    s.start.pieces = std::vector<std::string> { "kick", "cowbell" };
    CHECK (rejects (s, Code::unknownPiece));

    s = house();
    s.id = "Bad Id";
    CHECK (rejects (s, Code::badId));

    s = house();
    s.name.clear();
    CHECK (rejects (s, Code::missingName));
}

TEST (style_needs_an_anchor_with_kick_and_backbeat)
{
    auto s = house();
    s.anchor.clear();
    CHECK (rejects (s, Code::noAnchor));

    s = house();
    s.anchor[0].pattern.erase (s.anchor[0].pattern.begin());
    CHECK (rejects (s, Code::missingKick));

    s = house();
    s.anchor[0].pattern.pop_back();
    CHECK (rejects (s, Code::missingBackbeat));
}

TEST (style_reading_problems_and_unknown_fields)
{
    const auto bad = parseAndValidate ("{ not json");
    CHECK (! bad.parsed && bad.report.has (Code::badJson));
    CHECK (! parseStyle ("[1, 2]").parsed);

    auto replaced = [] (const std::string& from, const std::string& to)
    {
        auto text = styleJson ("house");
        const auto pos = text.find (from);
        CHECK (pos != std::string::npos);

        if (pos != std::string::npos)
            text.replace (pos, from.size(), to);

        return text;
    };

    CHECK (parseStyle (replaced ("\"type\": \"style\"", "\"type\": 3")).report.has (Code::wrongType));
    CHECK (parseStyle (replaced ("\"x\": [0, 0.7]", "\"x\": [0]")).report.has (Code::wrongType));
    CHECK (parseStyle (replaced ("\"y_scale\": [0.75, 1.0]", "\"y_scale\": \"high\"")).report.has (Code::wrongType));

    auto r = parseStyle (replaced ("\"description\":", "\"extra\": 1, \"description\":"));
    CHECK (r.report.ok() && r.report.has (Code::unknownField) && r.report.numWarnings() == 1);

    // The attributes schema 2 no longer has are unknown fields, not behaviour.
    r = parseStyle (replaced ("\"description\":", "\"kit\": \"acoustic\", \"rules\": {}, \"description\":"));
    CHECK (r.report.numWarnings() == 2);

    CHECK (rejectsText (replaced ("\"schema\": 1", "\"schema\": 2"), Code::unsupportedSchema));
}

TEST (style_defaults_when_the_optional_sections_are_absent)
{
    const auto r = parseStyle (R"({ "schema": 1, "type": "style", "id": "t", "name": "T" })");
    CHECK (r.parsed && r.report.issues.empty());
    CHECK (r.style.choke.empty() && r.style.anchor.empty() && r.style.roles.empty() && r.style.tags.empty());
    CHECK (r.style.dynamics.yScaleLow == 0.75 && r.style.dynamics.yScaleHigh == 1.0);
    CHECK (validate (r.style).has (Code::noAnchor));
}

TEST (style_tags_are_read_and_checked)
{
    auto r = parseAndValidate (R"({ "schema": 1, "type": "style", "id": "t", "name": "T", "tags": ["rock", "half-time", "90s"] })");
    CHECK (r.parsed && r.style.tags == (std::vector<std::string> { "rock", "half-time", "90s" }));
    CHECK (! r.report.has (Code::unknownField) && ! r.report.has (Code::badTag));

    CHECK (parseStyle (R"({ "schema": 1, "type": "style", "id": "t", "name": "T", "tags": "rock" })").report.has (Code::wrongType));
    CHECK (parseStyle (R"({ "schema": 1, "type": "style", "id": "t", "name": "T", "tags": ["rock", 3] })").report.has (Code::wrongType));

    auto s = house();
    CHECK (! s.tags.empty());

    for (const auto* bad : { "Rock", "half time", "", "four_on_the_floor", "a-very-long-tag-of-25-chr" })
    {
        s = house();
        s.tags.push_back (bad);
        CHECK (rejects (s, Code::badTag));
    }

    s = house();
    s.tags.push_back (s.tags.front());
    CHECK (rejects (s, Code::badTag));

    s = house();
    s.tags.clear();

    for (std::size_t i = 0; i <= kMaxTags; ++i)
        s.tags.push_back ("t" + std::to_string (i));

    CHECK (rejects (s, Code::badTag));
    s.tags.pop_back();
    CHECK (validate (s).ok());
}
