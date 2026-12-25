#include "check.h"
#include "drummer_fixture.h"
#include "song_fixture.h"

#include "DrummerBatch.h"
#include "DrummerLive.h"
#include "DrummerNotices.h"
#include "DrummerPreview.h"
#include "DrummerWrite.h"
#include "MidiImport.h"
#include "NoteMaps.h"
#include "PatternState.h"
#include "RowRoleText.h"
#include "Rows.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongIo.h"
#include "SongLibrary.h"
#include "Undo.h"

#include <algorithm>
#include <array>
#include <memory>

// Several roles on one row: the list, the kit and project formats, the Drummer, the songs and the note maps.

using namespace trado;
using style::Role;
using style::RoleList;

namespace
{
constexpr int id (Role r) { return static_cast<int> (r); }

RoleList list (std::initializer_list<Role> roles)
{
    RoleList l;

    for (const auto r : roles)
        CHECK (l.add (id (r)));

    return l;
}

std::uint32_t on (int velocity) { return cell::pack (true, velocity, cell::kDefaultChance, cell::kDefaultRepeat); }

/** The toms of Trado's kit in three rows, as F23.4a's Reza kit groups them, with a kick, a hat and a row without a role. */
std::vector<KitRow> groupedKit()
{
    return { { 36, "Kick", IconId::kick, id (Role::kick) },
             { 42, "Hat", IconId::hatClosed, id (Role::hat) },
             { 45, "Low Tom", IconId::tomLow, list ({ Role::tom6, Role::tom5 }) },
             { 47, "Mid Tom", IconId::tomLowMid, list ({ Role::tom3, Role::tom4 }) },
             { 48, "High Tom", IconId::tomHigh, list ({ Role::tom2, Role::tom1 }) },
             { 56, "Cowbell", IconId::rimshot, {} } };
}

constexpr int kLow = 2, kMid = 3, kHigh = 4;

std::unique_ptr<Pattern> groupedPattern()
{
    auto p = std::make_unique<Pattern>();
    CHECK (notemap::apply (*p, groupedKit()));
    return p;
}

bool parseKit (const std::string& text, state::Kit& kit) { return state::parseKit (text.data(), static_cast<int> (text.size()), kit); }

std::string oneRowKit (const std::string& role) { return "<TRADOKIT version=\"1\" name=\"X\"><ROW out=\"45\" role=\"" + role + "\"/></TRADOKIT>"; }

songfile::SongFile songOf (const std::string& body)
{
    const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T", )" + body + " }"));
    CHECK (r.parsed && r.report.ok());
    return r.value;
}

drummer::batch::BatchResult planFor (const songfile::SongFile& t, const Pattern& p) { return drummer::batch::plan (t, drummer::batch::rowsOf (p)); }

const notemap::Factory* factoryNamed (const std::string& name)
{
    for (const auto& map : notemap::factoryMaps())
        if (map.name == name)
            return &map;

    return nullptr;
}
} // namespace

TEST (rowroles_a_list_keeps_its_order_and_each_role_once)
{
    RoleList l = id (Role::tom6);
    CHECK (l.size() == 1 && l.primary() == id (Role::tom6) && l == id (Role::tom6));
    CHECK (l.add (id (Role::tom5)) && ! l.add (id (Role::tom5)) && ! l.add (-1) && ! l.add (style::kNumRoles) && l.size() == 2);
    CHECK (l.indexOf (id (Role::tom5)) == 1 && l.contains (id (Role::tom6)) && ! l.contains (id (Role::tom1)) && l.indexOf (RoleList::kNone) == -1);
    CHECK (l.mask() == (style::roleBit (Role::tom6) | style::roleBit (Role::tom5)));
    CHECK (l != list ({ Role::tom5, Role::tom6 })); // the order is part of it: the first one is the main role

    l.remove (id (Role::kick));
    CHECK (l.size() == 2);
    l.remove (id (Role::tom6));
    CHECK (l == id (Role::tom5) && l.primary() == id (Role::tom5));
    l.remove (id (Role::tom5));
    CHECK (l.empty() && l.primary() == RoleList::kNone && l == RoleList (-1) && RoleList (style::kNumRoles).empty());

    RoleList all; // every role fits in one row

    for (int r = 0; r < style::kNumRoles; ++r)
        CHECK (all.add (r));

    CHECK (all.size() == style::kNumRoles && all.mask() == (1u << style::kNumRoles) - 1u);
}

TEST (rowroles_the_names_of_a_list_are_separated_by_one_space_and_anything_else_is_rejected)
{
    RoleList l;
    CHECK (style::rolesFromNames ("kick", l) && l == id (Role::kick) && style::roleNames (l) == "kick");
    CHECK (style::rolesFromNames ("tom6 tom5", l) && l == list ({ Role::tom6, Role::tom5 }) && style::roleNames (l) == "tom6 tom5");
    CHECK (style::roleNames (RoleList()).empty());

    for (const char* bad : { "", " ", " tom6", "tom6 ", "tom6  tom5", "tom6 tom6", "tom6,tom5", "tom6\ttom5", "tom6 maracas", "Tom6", "tom6 tom5 tom6" })
        CHECK (! style::rolesFromNames (bad, l));
}

TEST (rowroles_of_two_cells_the_louder_one_that_is_on_stays_whole)
{
    const auto soft = on (40), loud = on (100) | cell::kFlamMask | cell::packOffset (-7), off = cell::kDefault;
    CHECK (cell::stronger (soft, loud) == loud && cell::stronger (loud, soft) == loud);
    CHECK (cell::stronger (off, soft) == soft && cell::stronger (soft, off) == soft && cell::stronger (off, off) == off);

    const auto other = on (100) | cell::packOffset (9);
    CHECK (cell::stronger (loud, other) == loud && cell::stronger (other, loud) == other); // a tie: the first one
    CHECK (cell::stronger (on (90) | cell::kAccentMask, on (91)) == on (91));              // the accent does not count

    const auto offLoud = cell::pack (false, 127, 50, 2);
    CHECK (cell::stronger (offLoud, on (1)) == on (1) && cell::stronger (on (1), offLoud) == on (1)); // an off cell never beats an on one
    CHECK (cell::stronger (off, offLoud) == offLoud && cell::stronger (offLoud, off) == offLoud);     // nor a blank one a cell that holds something
}

TEST (rowroles_a_pattern_finds_the_row_of_any_of_its_roles_and_choosing_one_leaves_only_that)
{
    auto p = groupedPattern();
    CHECK (p->getRole (kLow) == id (Role::tom6) && p->getRoles (kLow) == list ({ Role::tom6, Role::tom5 }));
    CHECK (p->getRowOfRole (Role::tom6) == kLow && p->getRowOfRole (Role::tom5) == kLow && p->getRowOfRole (Role::tom1) == kHigh && p->getRowOfRole (Role::snare) == -1);
    CHECK (p->getRoleRows() == 0x1fu && p->getRoles (-1).empty() && p->getRoles (kMaxRows).empty() && p->getRoles (5).empty());

    // A role taken by another row leaves the rest; the next one becomes the main role.
    CHECK (p->setRole (5, id (Role::tom6)));
    CHECK (p->getRole (kLow) == id (Role::tom5) && p->getRoles (kLow).size() == 1 && p->getRowOfRole (Role::tom6) == 5);

    CHECK (p->setRole (kMid, id (Role::tom4)) && p->getRoles (kMid) == id (Role::tom4) && p->getRowOfRole (Role::tom3) == -1); // this one only
    CHECK (p->setRole (kHigh, Pattern::kNoRole) && p->getRoles (kHigh).empty());
    CHECK (! p->setRoles (kMaxRows, {}) && ! p->setRoles (-1, {}));
    CHECK (p->setRoles (0, p->getRoles (kLow)) && p->getRole (0) == id (Role::tom5) && p->getRoles (kLow).empty()); // a list of the pattern itself
}

TEST (rowroles_a_kit_reads_and_writes_lists_and_rejects_a_bad_one_whole)
{
    state::Kit kit;
    CHECK (parseKit (oneRowKit ("tom6 tom5"), kit) && kit.rows[0].roles == list ({ Role::tom6, Role::tom5 }));
    CHECK (kit.rows[0].name == style::roleDefaults (Role::tom6).label && kit.rows[0].icon == style::roleDefaults (Role::tom6).icon); // the main role's

    for (const char* bad : { "", " tom6", "tom6 ", "tom6  tom5", "tom6 tom6", "tom6 maracas", "tom6,tom5" })
        CHECK (! parseKit (oneRowKit (bad), kit));

    const auto two = [] (const char* a, const char* b)
    {
        return "<TRADOKIT version=\"1\"><ROW out=\"45\" role=\"" + std::string (a) + "\"/><ROW out=\"47\" role=\"" + b + "\"/></TRADOKIT>";
    };
    CHECK (parseKit (two ("tom6 tom5", "tom4 tom3"), kit) && ! parseKit (two ("tom6 tom5", "tom5"), kit) && ! parseKit (two ("tom5", "tom6 tom5"), kit));
    CHECK (! parseKit ("<TRADOKIT version=\"5\"><ROW out=\"45\" role=\"tom6\"/></TRADOKIT>", kit)); // the version before: no migration
    CHECK (! parseKit ("<TRADOKIT version=\"7\"><ROW out=\"45\" role=\"tom6\"/></TRADOKIT>", kit));

    const auto p = groupedPattern(); // a saved kit keeps the lists
    juce::MemoryBlock block;
    state::writeKit (*p, block);
    CHECK (block.toString().contains ("role=\"tom6 tom5\"") && block.toString().contains ("role=\"kick\""));
    Pattern q;
    CHECK (state::readKit (q, block.getData(), static_cast<int> (block.getSize())) && q.getNumRows() == 6);

    for (int r = 0; r < 6; ++r)
        CHECK (q.getRoles (r) == p->getRoles (r) && q.getRowName (r) == p->getRowName (r));

    auto rows = groupedKit();
    CHECK (notemap::isValid (rows));
    rows[0].roles.add (id (Role::tom1)); // High Tom has it
    CHECK (! notemap::isValid (rows) && ! notemap::apply (q, rows));
}

TEST (rowroles_every_factory_kit_is_in_the_current_version_and_a_role_is_on_one_row)
{
    CHECK (notemap::factoryMaps().size() == 10); // General MIDI and the 9 of kits/

    for (const auto& map : notemap::factoryMaps())
        CHECK (notemap::isValid (map.rows));
}

TEST (rowroles_a_project_keeps_the_lists_and_rejects_a_bad_one_whole)
{
    const auto p = groupedPattern();
    drummer::DrummerState ds;
    juce::MemoryBlock block;
    state::write (*p, ds, block);
    CHECK (block.toString().startsWith ("<TRADO version=\"1\"") && block.toString().contains ("role=\"tom3 tom4\""));

    Pattern q;
    drummer::DrummerState qs;
    CHECK (state::read (q, qs, block.getData(), static_cast<int> (block.getSize())));

    for (int r = 0; r < p->getNumRows(); ++r)
        CHECK (q.getRoles (r) == p->getRoles (r));

    const auto rejected = [&] (const std::string& version, const std::string& a, const std::string& b)
    {
        const auto text = "<TRADO version=\"" + version + "\"><ROW id=\"36\" note=\"36\" steps=\"1\" role=\"" + a + "\"/><ROW id=\"38\" note=\"38\" steps=\"1\" role=\"" + b + "\"/></TRADO>";
        const bool read = state::read (q, qs, text.data(), static_cast<int> (text.size()));
        return ! read && q.getNumRows() == 6 && q.getRoles (kLow) == p->getRoles (kLow);
    };
    CHECK (rejected ("4", "kick", "snare")); // unsupported (future) version
    CHECK (rejected ("1", "kick snare", "snare") && rejected ("1", "kick", "snare snare") && rejected ("1", "kick ", "snare") && rejected ("1", "", "snare"));
    CHECK (! rejected ("1", "tom6 tom5", "tom4 tom3") && q.getRoles (1) == list ({ Role::tom4, Role::tom3 }));
}

TEST (rowroles_the_drummer_writes_the_louder_of_the_roles_of_a_row)
{
    auto p = groupedPattern();
    drummer::DrumPlan plan;
    plan.length = 16;

    const auto hit = [&plan] (Role r, int step, int velocity, bool flam = false)
    {
        auto& c = plan.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (step)];
        c.on = true;
        c.velocity = static_cast<std::uint8_t> (velocity);
        c.flam = flam;
        c.offsetMs = flam ? 5 : 0;
    };
    hit (Role::tom6, 0, 90);
    hit (Role::tom5, 1, 80);
    hit (Role::tom6, 2, 60);
    hit (Role::tom5, 2, 110, true); // the louder one, whole
    hit (Role::tom6, 3, 70);
    hit (Role::tom5, 3, 70, true);  // a tie: the first of the list
    hit (Role::kick, 0, 100);
    hit (Role::snare, 0, 100);      // no row has it

    p->set (5, 0, true);            // the row without a role is never touched
    p->setRawAt (0, kLow, 5, on (33));
    p->setRawAt (0, kLow, 6, on (34) | cell::kLockMask);

    drummer::writePlan (*p, plan);
    CHECK (p->getRawAt (0, kLow, 0) == on (90) && p->getRawAt (0, kLow, 1) == on (80));
    CHECK (p->getRawAt (0, kLow, 2) == (on (110) | cell::kFlamMask | cell::packOffset (5)) && p->getRawAt (0, kLow, 3) == on (70));
    CHECK (p->getRawAt (0, kLow, 5) == cell::kDefault && p->getRawAt (0, kLow, 6) == (on (34) | cell::kLockMask)); // erased; a locked cell stays
    CHECK (p->getRawAt (0, 0, 0) == on (100) && p->get (5, 0));
    CHECK (drummer::writePlan (*p, plan) == 0); // the same plan again writes nothing

    p->setRawAt (0, kLow, 0, on (12));
    drummer::writePlan (*p, plan, 1u << kLow); // a protected row protects all its roles
    CHECK (p->getRawAt (0, kLow, 0) == on (12));
}

TEST (rowroles_a_protected_row_guides_with_its_main_role_and_silences_the_others)
{
    auto p = groupedPattern();
    p->setRawAt (0, kLow, 4, on (77));
    drummer::DrummerState ds;
    ds.setLocked (0, kLow, true);

    const auto rows = drummer::live::protectedRows (*p, 0, ds);
    const auto g = drummer::live::guidesFrom (*p, 0, rows);
    CHECK (rows == (1u << kLow) && g.protectedRoles == (style::roleBit (Role::tom6) | style::roleBit (Role::tom5)));
    CHECK (g.velocity[static_cast<std::size_t> (Role::tom6)][4] == 77 && g.isGuide (Role::tom6, 16) && ! g.isGuide (Role::tom5, 16));

    const auto plan = drummer::locks::planRows (*p, 0, ds);
    CHECK (plan.guides == (1u << kLow) && plan.silences == 0 && (plan.rewritten & (1u << kMid)) != 0);
}

TEST (rowroles_the_panel_knows_every_role_of_a_row)
{
    auto p = groupedPattern();
    drummer::DrummerState ds;
    const auto& rock = drummer::fixture::factory ("rock");
    drummer::live::chooseStyle (ds.recipe (0), rock);
    const auto in = drummer::notices::inputFrom (*p, 0, ds, &rock);
    CHECK (in.roleRows[static_cast<std::size_t> (Role::tom5)] == kLow && (in.rolesWithoutRow & (style::roleBit (Role::tom1) | style::roleBit (Role::tom5))) == 0);
    CHECK ((in.rolesWithoutRow & style::roleBit (Role::snare)) != 0);

    CHECK (drummer::preview::rowsOfPiece (*p, style::Piece::toms) == ((1u << kLow) | (1u << kMid) | (1u << kHigh)));
    CHECK (drummer::preview::rolesOfRows (*p, 1u << kHigh) == (style::roleBit (Role::tom2) | style::roleBit (Role::tom1)));
    CHECK (midiimport::rowForNote (*p, 43) == kLow); // the General MIDI note of tom5

    // A hat and an open hat on the same row cut each other: nothing to warn about.
    p->setRoles (1, list ({ Role::hat, Role::hatOpen }));
    p->setChoke (1, 0);
    CHECK (drummer::live::contextFrom (*p).chokeShared);
}

TEST (rowroles_a_style_gives_a_row_the_choke_group_of_the_first_role_it_names)
{
    auto p = groupedPattern();
    p->setRoles (1, list ({ Role::hat, Role::crash }));
    p->setRoles (5, id (Role::hatOpen));
    p->setRoles (kLow, id (Role::ride));
    auto st = drummer::fixture::factory ("rock");
    st.choke = { { "hat", "hat_open" }, { "crash", "ride" } };
    drummer::live::applyStyleChoke (*p, st);
    CHECK (p->getChoke (1) != 0 && p->getChoke (1) == p->getChoke (5) && p->getChoke (kLow) != 0 && p->getChoke (kLow) != p->getChoke (1));

    st.choke = { { "crash", "ride" }, { "hat", "hat_open" } }; // whatever the order of the groups
    drummer::live::applyStyleChoke (*p, st);
    CHECK (p->getChoke (1) == p->getChoke (5) && p->getChoke (kLow) != p->getChoke (1));
}

TEST (rowroles_the_rows_of_a_song_meet_in_the_row_that_carries_them)
{
    const auto p = groupedPattern();
    const char* tom6 = R"({ "instrument": "tom6", "steps": "1011", "vel": "90 100 60 70", "flam": "0001" })";
    const char* tom5 = R"({ "instrument": "tom5", "steps": "0111", "vel": "100 80 110 70", "ofs": "0 0 12 0" })";
    const char* rest = R"(, { "instrument": "clap_room", "steps": "1" })";

    const auto planOf = [&] (const std::string& rows)
    {
        return planFor (songOf (R"("parts": [ { "length": 16, "locks": ["tom5", "clap_room"], "rows": [ )" + rows + " ] } ]"), *p);
    };
    const auto a = planOf (std::string (tom6) + "," + tom5 + rest), b = planOf (std::string (tom5) + "," + tom6 + rest);
    CHECK (a.ok() && b.ok() && a.parts[0].cells == b.parts[0].cells); // the order of the file does not matter
    const auto& low = a.parts[0].cells[kLow];
    CHECK (low[0] == on (90) && low[1] == on (80) && low[2] == (on (110) | cell::packOffset (12)) && low[3] == (on (70) | cell::kFlamMask));
    CHECK (a.parts[0].locks == (1u << kLow)); // a lock on any of them locks the row
    CHECK (a.unmapped.size() == 1 && a.unmapped[0].key == "clap_room" && a.unmapped[0].lockedParts == 1u);

    // What a song saves: the cells as they met, under the main role, the lock too; and the instruments without a row, again.
    auto written = groupedPattern();
    drummer::DrummerState ds;
    undo::SectionStacks stacks;
    CHECK (drummer::batch::write (a, *written, ds, stacks));
    const auto saved = songfile::songFromPattern (*written, ds, "T");
    CHECK (saved.parts.size() == 1 && saved.parts[0].rows && saved.parts[0].rows->size() == 2);
    CHECK ((*saved.parts[0].rows)[0].instrument == "tom6" && (*saved.parts[0].rows)[0].raw == low && (*saved.parts[0].rows)[1].instrument == "clap_room");
    CHECK (saved.parts[0].locks == std::vector<std::string> ({ "tom6", "clap_room" }));

    // On another kit only the main role sounds.
    const auto gm = std::make_unique<Pattern>();
    const auto other = planFor (saved, *gm);
    const auto tom5Row = static_cast<std::size_t> (gm->getRowOfRole (Role::tom5)), tom6Row = static_cast<std::size_t> (gm->getRowOfRole (Role::tom6));
    CHECK (other.ok() && other.parts[0].cells[tom6Row] == low && other.parts[0].cells[tom5Row] == drummer::batch::emptyCells()[0]);
}

TEST (rowroles_the_track_settings_are_those_of_the_first_role_the_song_names)
{
    const auto p = groupedPattern();
    const auto settingsOf = [&] (const std::string& instruments, int row)
    {
        const auto r = planFor (songOf (R"("instruments": [ )" + instruments + R"( ], "parts": [ { "length": 16, "rows": [] } ])"), *p);
        CHECK (r.ok());
        return r.settings[static_cast<std::size_t> (row)];
    };
    const std::string tom6 = R"({ "instrument": "tom6", "level": 60 })", tom5 = R"({ "instrument": "tom5", "level": 80 })", tom1 = R"({ "instrument": "tom1", "level": 70 })";
    CHECK (settingsOf (tom6 + "," + tom5, kLow).level == 60 && settingsOf (tom5 + "," + tom6, kLow).level == 60);
    CHECK (settingsOf (tom5, kLow).level == 80 && settingsOf (tom1, kHigh).level == 70 && settingsOf (tom1, kLow) == TrackSettings {});
}

TEST (rowroles_a_recipe_gives_a_row_the_louder_of_its_roles_and_regenerating_gives_the_same_cells)
{
    const auto p = groupedPattern();
    const auto gm = std::make_unique<Pattern>();
    const auto song = songOf (R"("parts": [ { "length": 64, "recipe": { "style": "rock", "x": 0.9, "y": 0.9, "seed": 7, "fill": "bar" } } ])");
    const auto grouped = planFor (song, *p), single = planFor (song, *gm);
    CHECK (grouped.ok() && single.ok());
    int hits = 0;

    for (int r = 0; r < p->getNumRows(); ++r)
        for (int s = 0; s < kMaxSteps; ++s)
        {
            std::uint32_t expected = cell::kDefault;

            for (const int role : p->getRoles (r))
                expected = cell::stronger (expected, single.parts[0].cells[static_cast<std::size_t> (gm->getRowOfRole (role))][static_cast<std::size_t> (s)]);

            CHECK (grouped.parts[0].cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)] == expected);
            hits += r >= kLow && r <= kHigh && (expected & cell::kOnBit) != 0 ? 1 : 0;
        }

    CHECK (hits > 0);

    auto written = groupedPattern();
    drummer::DrummerState ds;
    undo::SectionStacks stacks;
    CHECK (drummer::batch::write (grouped, *written, ds, stacks));
    drummer::live::LiveGesture gesture;
    gesture.begin (*written);
    gesture.update (*written, &drummer::fixture::factory ("rock"), ds, 0.0);

    for (int r = 0; r < written->getNumRows(); ++r)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (written->getRawAt (0, r, s) == grouped.parts[0].cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)]);
}

TEST (rowroles_the_factory_songs_on_the_reza_kit_lose_only_the_hits_that_coincide_in_a_row)
{
    // Against a kit of one role per row (the 21 roles, one row each): the same song on the 16-row Reza kit. Reza's V37 and SPEC 8.3.8 count
    // 1951 tom hits and 13 steps where two toms of a row meet: 11 in Mid Tom and 2 in High Tom. Since D136 the clap layers fold into the Clap row (212 of the 221 steps where a layer hits are also a clap step) and every role has a row: nothing is unmapped.
    const auto* reza = factoryNamed ("Reza");
    CHECK (reza != nullptr);

    if (reza == nullptr)
        return;

    std::vector<KitRow> everyRole;

    for (int role = 0; role < style::kNumRoles; ++role)
        everyRole.push_back ({ 30 + role, "Role", IconId::tomLow, role });

    const auto one = std::make_unique<Pattern>(), several = std::make_unique<Pattern>();
    CHECK (notemap::apply (*one, everyRole) && notemap::apply (*several, reza->rows) && one->getNumRows() == 21 && several->getNumRows() == 16);

    const int lowRow = several->getRowOfRole (Role::tom6), midRow = several->getRowOfRole (Role::tom3), highRow = several->getRowOfRole (Role::tom2);
    CHECK (lowRow >= 0 && midRow >= 0 && highRow >= 0 && several->getRowOfRole (Role::tom5) == lowRow && several->getRowOfRole (Role::tom4) == midRow
           && several->getRowOfRole (Role::tom1) == highRow);

    int songs = 0, toms = 0, others = 0, clapLayers = 0, clapLayersWithClap = 0;
    std::array<int, 3> metIn { 0, 0, 0 }; // low, mid, high

    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        ++songs;
        const bool legacySong = e.value.name != "Synth-Pop · Neon Horizon (115)";
        const auto a = planFor (e.value, *one), b = planFor (e.value, *several);
        CHECK (a.ok() && b.ok() && a.unmapped.empty() && a.parts.size() == b.parts.size());

        CHECK (b.unmapped.empty()); // the 21 roles all have a row in Reza

        for (std::size_t part = 0; part < a.parts.size(); ++part)
        {
            // The clap layers fold into the Clap row: a step where a layer hits and the clap too is one hit there.
            for (int s = 0; s < kMaxSteps; ++s)
            {
                const auto on = [&] (Role role) { return (a.parts[part].cells[static_cast<std::size_t> (one->getRowOfRole (role))][static_cast<std::size_t> (s)] & cell::kOnBit) != 0; };
                const bool room = on (Role::clapRoom), click = on (Role::clapClick), clap = on (Role::clap);
                clapLayers += legacySong && (room || click) ? 1 : 0;
                clapLayersWithClap += legacySong && (room || click) && clap ? 1 : 0;
            }

            for (int r = 0; r < several->getNumRows(); ++r)
                for (int s = 0; s < kMaxSteps; ++s)
                {
                    const auto got = b.parts[part].cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];
                    std::uint32_t expected = cell::kDefault;
                    int hits = 0;

                    for (const int role : several->getRoles (r))
                    {
                        const auto bits = a.parts[part].cells[static_cast<std::size_t> (one->getRowOfRole (role))][static_cast<std::size_t> (s)];
                        expected = cell::stronger (expected, bits);
                        hits += (bits & cell::kOnBit) != 0 ? 1 : 0;
                    }

                    if (! several->getRoles (r).empty())
                        CHECK (got == expected); // every other hit arrives in its row, whole

                    if (r == lowRow || r == midRow || r == highRow)
                    {
                        toms += legacySong ? hits : 0;
                        metIn[static_cast<std::size_t> (r == lowRow ? 0 : r == midRow ? 1 : 2)] += hits > 1 ? 1 : 0;
                    }
                    else
                        others += hits;
                }
        }
    }

    CHECK (songs == 34 && toms == 843 && others > 0 && clapLayers == 259 && clapLayersWithClap == 250);
    CHECK (metIn[0] == 0 && metIn[1] == 0 && metIn[2] == 0); // zero tom-pair coincidences across the 33 clean factory songs
}

TEST (rowroles_changing_to_the_reza_kit_from_general_midi_merges_the_toms_into_three_rows_and_back)
{
    // A factory song with the six toms written on General MIDI, then the Reza kit: no row with steps is asked about, the six toms fall in
    // three rows and undo gives the six back; back to General MIDI the steps stay in the three rows of the main roles.
    const auto* reza = factoryNamed ("Reza");
    CHECK (reza != nullptr);

    if (reza == nullptr)
        return;

    const std::array<Role, 6> toms { Role::tom1, Role::tom2, Role::tom3, Role::tom4, Role::tom5, Role::tom6 };
    auto gm = std::make_unique<Pattern>();
    drummer::DrummerState ds;
    undo::SectionStacks stacks;
    bool wrote = false;

    for (const auto& e : songfile::loadSongs (juce::File()).songs)
    {
        const auto plan = planFor (e.value, *gm);
        int tomRowsWithSteps = 0;

        for (const auto role : toms)
        {
            bool any = false;

            for (const auto& part : plan.parts)
                for (int s = 0; s < kMaxSteps; ++s)
                    any = any || (part.cells[static_cast<std::size_t> (gm->getRowOfRole (role))][static_cast<std::size_t> (s)] & cell::kOnBit) != 0;

            tomRowsWithSteps += any ? 1 : 0;
        }

        if (plan.ok() && tomRowsWithSteps == 6)
        {
            wrote = drummer::batch::write (plan, *gm, ds, stacks);
            break;
        }
    }

    CHECK (wrote); // a song of the library with the six toms

    std::array<int, 6> before {};

    for (std::size_t i = 0; i < toms.size(); ++i)
        for (int part = 0; part < kNumPatterns; ++part)
            for (int s = 0; s < kMaxSteps; ++s)
                before[i] += (gm->getRawAt (part, gm->getRowOfRole (toms[i]), s) & cell::kOnBit) != 0 ? 1 : 0;

    for (const auto n : before)
        CHECK (n > 0);

    const auto sixToms = rows::capture (*gm, &ds);
    const auto plan = rows::planKit (*gm, reza->rows, &ds);
    CHECK (plan.dropped.empty()); // nothing is asked: every row with steps has a row in the kit
    CHECK (plan.merged.size() == 3);
    rows::restore (*gm, plan.layout, &ds);
    CHECK (gm->getNumRows() == 16);

    int lowSteps = 0, midSteps = 0, highSteps = 0;

    for (int part = 0; part < kNumPatterns; ++part)
        for (int s = 0; s < kMaxSteps; ++s)
        {
            lowSteps += (gm->getRawAt (part, gm->getRowOfRole (Role::tom6), s) & cell::kOnBit) != 0 ? 1 : 0;
            midSteps += (gm->getRawAt (part, gm->getRowOfRole (Role::tom3), s) & cell::kOnBit) != 0 ? 1 : 0;
            highSteps += (gm->getRawAt (part, gm->getRowOfRole (Role::tom2), s) & cell::kOnBit) != 0 ? 1 : 0;
        }

    CHECK (lowSteps > 0 && midSteps > 0 && highSteps > 0);
    const auto threeToms = rows::capture (*gm, &ds);
    rows::restore (*gm, sixToms, &ds); // the undo of the change: the six toms are back, each with its steps
    CHECK (rows::capture (*gm, &ds) == sixToms && gm->getNumRows() == kDefaultRows);
    rows::restore (*gm, threeToms, &ds);
    CHECK (lowSteps <= before[5] + before[4] && lowSteps >= std::max (before[5], before[4])); // the steps of tom6 and tom5, merged
    CHECK (midSteps <= before[2] + before[3] && midSteps >= std::max (before[2], before[3]));
    CHECK (highSteps <= before[1] + before[0] && highSteps >= std::max (before[1], before[0]));

    // Back to General MIDI: the merged steps are in the rows of tom6, tom3 and tom2; the other three have none.
    const auto back = rows::planKit (*gm, notemap::generalMidi(), &ds);
    CHECK (back.dropped.empty() && back.merged.empty());
    rows::restore (*gm, back.layout, &ds);
    CHECK (gm->getNumRows() == kDefaultRows);

    for (const auto role : toms)
    {
        const int row = gm->getRowOfRole (role);
        int steps = 0;

        for (int part = 0; part < kNumPatterns; ++part)
            for (int s = 0; s < kMaxSteps; ++s)
                steps += (gm->getRawAt (part, row, s) & cell::kOnBit) != 0 ? 1 : 0;

        const bool main = role == Role::tom6 || role == Role::tom3 || role == Role::tom2;
        CHECK (main ? steps > 0 : steps == 0);
    }

}

TEST (rowroles_a_map_that_groups_rows_merges_their_steps_and_loses_none)
{
    Pattern p; // General MIDI: one row per tom
    drummer::DrummerState ds;
    const int t6 = p.getRowOfRole (Role::tom6), t5 = p.getRowOfRole (Role::tom5), t2 = p.getRowOfRole (Role::tom2), t1 = p.getRowOfRole (Role::tom1);
    p.setRawAt (0, t6, 0, on (90));
    p.setRawAt (0, t5, 0, on (110) | cell::kFlamMask);
    p.setRawAt (0, t5, 1, on (50));
    p.setRawAt (3, t5, 2, on (51)); // another part too
    p.setRawAt (0, t1, 4, on (70));
    p.setRawAt (0, t2, 4, on (70) | cell::packOffset (3)); // a tie: tom2, the main one
    p.setLevel (t6, 55);
    p.setLevel (t5, 77);
    ds.setLocked (0, t5, true); // the lock of the row that goes away
    ds.setLocked (1, t6, true);

    const auto plan = rows::planKit (p, groupedKit(), &ds);
    CHECK (plan.dropped.empty()); // no row with steps is lost: the toms merge
    CHECK (plan.merged.size() == 3);
    const auto& low = plan.layout.rows[kLow];
    CHECK (low.cells[0] == (on (110) | cell::kFlamMask) && low.cells[1] == on (50) && low.cells[static_cast<std::size_t> (3 * kMaxSteps + 2)] == on (51));
    CHECK (low.level == 55 && low.id == 41 && low.name == "Low Tom" && low.note == 45 && low.roles == list ({ Role::tom6, Role::tom5 })); // the settings are tom6's
    CHECK (plan.layout.rows[kHigh].cells[4] == (on (70) | cell::packOffset (3)));
    CHECK (plan.layout.drummerLocks[0] == 0 && plan.layout.drummerLocks[1] == (1u << kLow));

    // Back to one row per tom: the merged steps stay with the main role, whatever the order of the kit.
    rows::restore (p, plan.layout, &ds);
    auto gm = notemap::generalMidi();

    for (int pass = 0; pass < 2; ++pass)
    {
        const auto back = rows::planKit (p, gm, &ds);
        CHECK (back.dropped.empty() && back.merged.empty());

        for (std::size_t i = 0; i < gm.size(); ++i)
        {
            if (gm[i].roles == id (Role::tom6))
                CHECK (back.layout.rows[i].cells == low.cells && back.layout.rows[i].id == 41);

            if (gm[i].roles == id (Role::tom5))
                CHECK (! back.layout.rows[i].hasSteps() && back.layout.rows[i].id == style::roleDefaults (Role::tom5).id);
        }

        std::reverse (gm.begin(), gm.end());
    }
}

TEST (rowroles_a_row_of_a_map_takes_the_row_of_its_other_roles_when_the_main_one_has_none)
{
    auto p = groupedPattern();
    p->setRoles (kLow, id (Role::tom5)); // only the second role exists
    p->setRawAt (0, kLow, 3, on (44));
    p->setLevel (kLow, 66);
    const auto a = rows::planKit (*p, groupedKit());
    CHECK (a.layout.rows[kLow].cells[3] == on (44) && a.layout.rows[kLow].level == 66 && a.layout.rows[kLow].roles.primary() == id (Role::tom6) && a.dropped.empty());

    // A kit with only the second role of a row takes that row too.
    auto q = groupedPattern();
    q->setRawAt (0, kLow, 3, on (45));
    const auto b = rows::planKit (*q, { { 60, "Tom", IconId::tomLow, id (Role::tom5) } });
    CHECK (b.layout.rows[0].cells[3] == on (45) && b.layout.rows[0].roles == id (Role::tom5));

    // A new row of several roles: the id and the choke group of the main one.
    Pattern fresh;
    const auto c = rows::planKit (fresh, { { 60, "Both", IconId::hatOpen, list ({ Role::shaker, Role::perc }) }, { 61, "Kick", IconId::kick, id (Role::kick) } });
    CHECK (c.layout.rows[0].id == style::roleDefaults (Role::shaker).id && c.layout.rows[0].choke == style::roleDefaults (Role::shaker).choke && c.layout.rows[1].id == 36);
}

TEST (rowroles_undo_and_the_row_of_a_song_instrument_keep_the_lists)
{
    auto p = groupedPattern();
    undo::UndoStack stack;
    const auto before = std::vector<undo::RowInfo> { undo::rowInfoOf (*p, kLow), undo::rowInfoOf (*p, 5) };
    p->setRole (5, id (Role::tom6)); // the main role moves to the cowbell row
    const auto after = std::vector<undo::RowInfo> { undo::rowInfoOf (*p, kLow), undo::rowInfoOf (*p, 5) };
    CHECK (stack.push (undo::rowInfoEdit (before, after)));
    undo::apply (*p, *stack.undo(), true);
    CHECK (p->getRoles (kLow) == list ({ Role::tom6, Role::tom5 }) && p->getRoles (5).empty());
    undo::apply (*p, *stack.redo(), false);
    CHECK (p->getRoles (kLow) == id (Role::tom5) && p->getRoles (5) == id (Role::tom6));

    auto layout = rows::capture (*groupedPattern());
    auto row = rows::newRow (layout);
    row.roles = id (Role::tom6);
    CHECK (rows::insertRow (layout, 0, row) && layout.rows[0].roles == id (Role::tom6) && layout.rows[kLow + 1].roles == id (Role::tom5)); // it leaves the list it was in
}

TEST (rowroles_the_strip_lists_every_piece_and_a_single_one_reads_as_before)
{
    CHECK (style::rolesStripText ({}).empty()); // no pieces: the strip says "no piece" itself
    CHECK (style::rolesStripText (id (Role::tom6)) == "tom 6" && style::rolesStripText (id (Role::hatOpen)) == "hat open"); // one piece: its label, as before
    CHECK (style::rolesStripText (list ({ Role::tom6, Role::tom5 })) == "tom 6, 5"); // the word is said once
    CHECK (style::rolesStripText (list ({ Role::tom3, Role::tom4 })) == "tom 3, 4" && style::rolesStripText (list ({ Role::tom2, Role::tom1 })) == "tom 2, 1");
    CHECK (style::rolesStripText (list ({ Role::tom6, Role::tom5, Role::tom4, Role::tom3, Role::tom2, Role::tom1 })) == "tom 6, 5, 4, 3, 2, 1");
    CHECK (style::rolesStripText (list ({ Role::tom4, Role::kick, Role::tom1 })) == "tom 4, kick, tom 1"); // another piece in between: the word comes back
    CHECK (style::rolesStripText (list ({ Role::hat, Role::hatOpen })) == "hat, hat open" && style::rolesStripText (list ({ Role::kick, Role::kickSub })) == "kick, kick sub");

    // Every label of every list is listed, whatever the order (the main one first): nothing is lost.
    RoleList all;

    for (int r = style::kNumRoles - 1; r >= 0; --r)
        CHECK (all.add (r));

    const auto text = style::rolesStripText (all);
    CHECK (text.rfind ("cowbell, perc, shaker", 0) == 0 && text.find ("tom 6, 5, 4, 3, 2, 1") != std::string::npos);
}

TEST (rowroles_the_piece_menu_warns_and_names_the_main_piece_only_for_several)
{
    CHECK (style::rolesMenuWarning ({}).empty() && style::rolesMenuWarning (id (Role::tom6)).empty()); // fewer than two: the list is as it was
    CHECK (style::rolesMenuWarning (list ({ Role::tom6, Role::tom5 })) == "Plays 2 pieces: choosing one leaves only it");
    CHECK (style::rolesMenuWarning (list ({ Role::tom6, Role::tom5, Role::tom4 })) == "Plays 3 pieces: choosing one leaves only it"); // the real count

    const auto two = list ({ Role::tom6, Role::tom5 });
    CHECK (std::string (style::roleMenuMark (two, id (Role::tom6))) == "main" && std::string (style::roleMenuMark (two, id (Role::tom5))).empty());
    CHECK (std::string (style::roleMenuMark (two, id (Role::kick))).empty()); // a piece the row does not carry
    CHECK (std::string (style::roleMenuMark (id (Role::tom6), id (Role::tom6))).empty() && std::string (style::roleMenuMark ({}, id (Role::tom6))).empty()); // one piece: no "main"
}

TEST (rowroles_choosing_a_piece_of_a_row_with_several_leaves_only_that_one)
{
    auto p = groupedPattern();
    CHECK (p->getRoles (kLow) == list ({ Role::tom6, Role::tom5 }));
    CHECK (p->setRole (kLow, id (Role::tom5))); // what an item of the Piece submenu does
    CHECK (p->getRoles (kLow) == id (Role::tom5) && p->getRole (kLow) == id (Role::tom5) && p->getRowOfRole (id (Role::tom6)) == -1);
    CHECK (style::rolesMenuWarning (p->getRoles (kLow)).empty()); // and the menu is the plain list again
}

TEST (rowroles_a_song_saved_after_the_map_changed_loads_back_bug23)
{
    // A song with an instrument the kit has no row for (clap_room) keeps it apart; then the map changes to one that has the row, and steps are written there.
    auto p = groupedPattern();
    const auto plan = planFor (songOf (R"("instruments": [ { "instrument": "clap_room", "level": 70 } ], "parts": [ { "length": 16, "locks": ["clap_room"], "rows": [ { "instrument": "clap_room", "steps": "1011", "vel": "90 100 60 70" }, { "instrument": "kick", "steps": "1" } ] } ])"), *p);
    drummer::DrummerState ds;
    undo::SectionStacks stacks;
    CHECK (plan.ok() && drummer::batch::write (plan, *p, ds, stacks));
    CHECK (ds.unmapped.size() == 1 && ds.unmapped[0].key == "clap_room");

    auto kit = groupedKit();
    kit.push_back ({ 58, "Room", IconId::clap, id (Role::clapRoom) });
    CHECK (notemap::apply (*p, kit, &ds));
    const int room = p->getRowOfRole (Role::clapRoom);
    CHECK (room >= 0);
    p->setRawAt (0, room, 6, on (100));

    // What is saved loads back on the same kit: the steps of the song and the new one are in the row, nothing is kept apart, and the lock is the row's.
    const auto text = songio::toText (*p, ds);
    auto back = groupedPattern();
    CHECK (notemap::apply (*back, kit));
    drummer::DrummerState backState;
    CHECK (songio::readSong (*back, backState, text.data(), static_cast<int> (text.size())));
    const int backRoom = back->getRowOfRole (Role::clapRoom);
    CHECK (backRoom >= 0 && backState.unmapped.empty() && backState.isLocked (0, backRoom));
    CHECK (back->getRawAt (0, backRoom, 0) == on (90) && back->getRawAt (0, backRoom, 2) == on (60) && back->getRawAt (0, backRoom, 3) == on (70) && back->getRawAt (0, backRoom, 6) == on (100));
    CHECK (back->getLevel (backRoom) == 70); // the level of the instrument went to the row it folded into
    CHECK (back->getRawAt (0, back->getRowOfRole (Role::kick), 0) == p->getRawAt (0, p->getRowOfRole (Role::kick), 0));

    // On a kit without the row the instrument is still kept apart, as before.
    auto other = groupedPattern();
    drummer::DrummerState otherState;
    CHECK (songio::readSong (*other, otherState, text.data(), static_cast<int> (text.size())) && otherState.unmapped.size() == 1 && otherState.unmapped[0].key == "clap_room");
}
