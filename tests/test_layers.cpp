#include "check.h"

#include "KitFixtures.h"
#include "drummer_fixture.h"
#include "song_fixture.h"

#include "DrummerWrite.h"
#include "Library.h"
#include "NoteMaps.h"
#include "PatternState.h"
#include "SongFileParse.h"
#include "StyleParse.h"
#include "StyleValidate.h"

#include <cstring>
#include <string>

// The six layer roles of the Drummer: a style draws them like any role, the Drummer writes them only in a row that carries them.

using namespace trado;
using style::Role;

namespace
{
std::string houseText()
{
    for (const auto& s : style::embeddedFactory())
        if (s.fileName == "house.json")
            return s.text;

    return {};
}

/** The house style with layers added after its `"roles": {`. */
style::ParseResult houseWithLayers()
{
    auto text = houseText();
    const std::string key = "\"roles\": {\n    \"hat\": [";
    const auto at = text.find (key);

    if (at == std::string::npos)
        return {};

    const std::string layers = "\"roles\": {\n"
                               "    \"kick_sub\": [{\"x\": [0, 1], \"pattern\": \"|O--- O--- O--- O---|\"}],\n"
                               "    \"snare_alt\": [{\"x\": [0, 1], \"y\": [0.5, 1], \"pattern\": \"|---g ---- ---g ----|\"}],\n"
                               "    \"clap_room\": [{\"x\": [0, 1], \"pattern\": \"|---- O--- ---- O---|\"}],\n"
                               "    \"shaker\": [{\"x\": [0, 1], \"pattern\": \"|x-x- x-x- x-x- x-x-|\"}],\n"
                               "    \"perc\": [{\"x\": [0, 1], \"euclid\": {\"hits\": 5, \"steps\": 16, \"rotation\": 2}, \"hit\": \"normal\"}],\n"
                               "    \"hat\": [";
    text.replace (at, key.size(), layers);
    return style::parseAndValidate (text);
}

bool rowHasAny (const drummer::DrumPlan& p, Role r) { return p.hits (r) > 0; }

drummer::DrumPlan plan (const style::Style& st, const drummer::Controls& c, std::uint64_t seed = 1, int length = 16)
{
    return drummer::generate (st, c, seed, length);
}

drummer::Controls allOn()
{
    drummer::Controls c;

    for (auto& p : c.pieces)
        p.on = true;

    return c;
}
} // namespace

TEST (layers_a_style_can_draw_them_and_says_which_pieces_have_material)
{
    const auto r = houseWithLayers();
    CHECK (r.parsed && r.report.numErrors() == 0);
    CHECK ((style::rolesWithMaterial (r.style) & style::roleBit (Role::kickSub)) != 0);
    CHECK ((style::rolesWithMaterial (r.style) & style::roleBit (Role::perc)) != 0);
    CHECK ((style::piecesWithMaterial (r.style) & (1u << static_cast<int> (style::Piece::perc))) != 0);

    const auto plain = style::parseAndValidate (houseText());
    CHECK (plain.parsed && (style::rolesWithMaterial (plain.style) >> style::kNumDrumRoles) == 0);
    CHECK ((style::piecesWithMaterial (plain.style) & (1u << static_cast<int> (style::Piece::perc))) == 0);
}

TEST (layers_the_drum_roles_play_the_same_with_and_without_them_and_a_style_without_them_writes_none)
{
    const auto with = houseWithLayers();
    const auto plain = style::parseAndValidate (houseText());
    CHECK (with.parsed && plain.parsed);

    for (std::uint64_t seed : { 1ull, 2ull, 3ull })
    {
        const auto a = plan (with.style, allOn(), seed, 32), b = plan (plain.style, allOn(), seed, 32);

        for (int r = 0; r < style::kNumDrumRoles; ++r)
            for (int s = 0; s < 32; ++s)
                CHECK (a.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)] == b.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)]);

        for (int r = style::kNumDrumRoles; r < style::kNumRoles; ++r)
            CHECK (b.hits (static_cast<Role> (r)) == 0);
    }
}

TEST (layers_the_pieces_switch_them_on_and_off)
{
    const auto with = houseWithLayers();
    auto c = allOn();
    c.intensity = 0.9;
    const auto on = plan (with.style, c);
    CHECK (rowHasAny (on, Role::kickSub) && rowHasAny (on, Role::snareAlt) && rowHasAny (on, Role::clapRoom) && rowHasAny (on, Role::shaker) && rowHasAny (on, Role::perc));

    c.piece (style::Piece::kick).on = false; // kick_sub goes with the kick piece
    c.piece (style::Piece::perc).on = false;
    c.piece (style::Piece::hihat).on = false; // and the shaker with the hat
    const auto off = plan (with.style, c);
    CHECK (! rowHasAny (off, Role::kick) && ! rowHasAny (off, Role::kickSub) && ! rowHasAny (off, Role::perc) && ! rowHasAny (off, Role::shaker));
    CHECK (rowHasAny (off, Role::clapRoom));
}

TEST (layers_are_written_in_the_row_that_carries_them_and_nowhere_else)
{
    const auto with = houseWithLayers();
    auto c = allOn();
    c.intensity = 0.9;
    const auto p = plan (with.style, c);
    CHECK (p.hits (Role::kickSub) > 0 && p.hits (Role::perc) > 0);

    // A new instance has no row for them: the 14 rows are written as always.
    Pattern plain;
    drummer::writePlan (plain, p);
    int total = 0;

    for (int row = 0; row < plain.getNumRows(); ++row)
        for (int s = 0; s < 16; ++s)
            total += plain.get (row, s) ? 1 : 0;

    int expected = 0;

    for (int r = 0; r < style::kNumDrumRoles; ++r)
        expected += p.hits (static_cast<Role> (r));

    CHECK (total == expected);

    // The synthetic routing kit has the six rows: each layer lands in its own row.
    Pattern kit;
    CHECK (notemap::apply (kit, kitfixture::load ("layer-routing.xml").rows));
    drummer::writePlan (kit, p);

    for (int r = 0; r < style::kNumRoles; ++r)
    {
        const int row = kit.getRowOfRole (r);

        if (row < 0) // the kit has no row for rim, tom 2, tom 4 and tom 6: those hits go nowhere
            continue;

        int hits = 0;

        for (int s = 0; s < 16; ++s)
            hits += kit.get (row, s) ? 1 : 0;

        CHECK (hits == p.hits (static_cast<Role> (r)));
    }

    // Take the role off a layer row: the Drummer leaves it alone.
    const int kickSubRow = kit.getRowOfRole (Role::kickSub);
    kit.setRole (kickSubRow, Pattern::kNoRole);
    kit.set (kickSubRow, 3, true);
    kit.set (kickSubRow, 4, false);
    drummer::writePlan (kit, p);
    CHECK (kit.get (kickSubRow, 3) && ! kit.get (kickSubRow, 4)); // the plan has a kick_sub hit on step 4
}

TEST (layers_a_row_accepts_a_layer_role_and_nothing_past_it)
{
    Pattern p;
    CHECK (p.setRole (0, style::kNumRoles - 1) && p.getRole (0) == static_cast<int> (Role::cowbell));
    CHECK (! p.setRole (1, style::kNumRoles) && ! p.setRole (1, -2));
    CHECK (p.getDefaultChoke (0) == 0);
}

TEST (layers_the_project_state_keeps_a_layer_role_and_the_perc_piece)
{
    Pattern p;
    p.setRole (0, static_cast<int> (Role::perc));
    p.setRole (1, static_cast<int> (Role::kickSub));
    drummer::DrummerState d;
    d.recipe (2).setPieceOn (style::Piece::perc, true);
    d.recipe (2).style = "techno-poly-euclid-132";

    juce::MemoryBlock block;
    drummer::fixture::own (d);
    state::write (p, d, block);

    Pattern q;
    drummer::DrummerState e;
    CHECK (state::read (q, e, block.getData(), static_cast<int> (block.getSize())));
    CHECK (q.getRole (0) == static_cast<int> (Role::perc) && q.getRole (1) == static_cast<int> (Role::kickSub));
    CHECK (e.recipe (2).isPieceOn (style::Piece::perc) && e == d);
}

TEST (layers_a_project_of_the_previous_version_or_with_a_role_past_the_last_is_rejected_untouched)
{
    Pattern p;
    p.setRole (0, static_cast<int> (Role::shaker));
    drummer::DrummerState d;
    const auto attempt = [&p, &d] (const char* xml)
    {
        const bool ok = state::read (p, d, xml, static_cast<int> (std::strlen (xml)));
        return ok || p.getRole (0) != static_cast<int> (Role::shaker); // true = it was accepted or it changed something
    };

    CHECK (! attempt ("<TRADO version=\"12\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>"));
    CHECK (! attempt ("<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\" role=\"maracas\"/></TRADO>"));
    CHECK (state::kVersion == 3 && state::kKitVersion == 1);
}

TEST (layers_a_song_part_can_ask_for_the_perc_piece_of_a_style_that_draws_it)
{
    const auto& lib = style::factoryLibrary();
    const std::string song = R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 32, "recipe": { "style": "techno-poly-euclid-132", )"
                             R"("pieces": ["kick", "clap", "hihat", "perc"] } } ] })";
    const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (song));
    CHECK (r.parsed && r.report.ok() && r.report.issues.empty());

    const std::string silent = R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 32, "recipe": { "style": "house", "pieces": ["kick", "perc"] } } ] })";
    const auto w = songfile::parseAndValidate (testsong::withFactoryStyles (silent));
    CHECK (w.parsed && w.report.ok() && ! w.report.issues.empty()); // a warning: house has no material for perc
}
