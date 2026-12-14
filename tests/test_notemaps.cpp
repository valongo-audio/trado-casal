#include "check.h"

#include "FactoryKits.h"
#include "KitFixtures.h"
#include "NoteMaps.h"
#include "PatternState.h"
#include "Presets.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <vector>

// Note maps and kits.

using namespace trado;

namespace
{
const notemap::Factory* factoryNamed (const std::string& name)
{
    for (const auto& map : notemap::factoryMaps())
        if (map.name == name)
            return &map;

    return nullptr;
}

std::vector<int> notesOf (const std::string& name)
{
    const auto* map = factoryNamed (name);
    return map != nullptr ? notemap::notesOf (map->rows) : std::vector<int>();
}

/** The role of every row of a map as a list of names ("" = none), to read a kit at a glance. */
std::string rolesOf (const std::vector<KitRow>& rows)
{
    std::string out;

    for (const auto& r : rows)
        out += (r.roles.empty() ? std::string ("-") : style::roleNames (r.roles)) + " ";

    return out;
}
} // namespace

TEST (notemaps_general_midi_is_the_voice_table_and_linear_runs_from_36)
{
    const auto gm = notemap::generalMidi();
    const auto lin = notemap::linearFrom (36);
    CHECK (static_cast<int> (gm.size()) == kDefaultRows && static_cast<int> (lin.size()) == kDefaultRows);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        const auto& row = gm[static_cast<std::size_t> (v)];
        CHECK (row.out == kVoices[static_cast<std::size_t> (v)].note && row.name == kVoices[static_cast<std::size_t> (v)].label);
        CHECK (row.icon == kVoices[static_cast<std::size_t> (v)].icon && row.roles == static_cast<int> (style::roleOfRow (v)));
        CHECK (lin[static_cast<std::size_t> (v)] == 36 + v);
    }

    CHECK (notemap::linearFrom (120)[kDefaultRows - 1] == 127 && notemap::linearFrom (-5)[0] == 0 && notemap::linearFrom (36, 18).size() == 18);

    // General MIDI first.
    const auto& maps = notemap::factoryMaps();
    CHECK (maps[0].name == "General MIDI" && maps[0].rows == gm);
}

TEST (notemaps_every_factory_kit_file_is_valid)
{
    // Every kits/*.xml loads (a name, 1..32 rows with a note each, no channel, a role on one row at most), so none is left out of the menu.
    std::size_t files = 0;

    for (const auto* e = notemap::factory::kEmbedded; e->text != nullptr; ++e, ++files)
    {
        notemap::Factory map;
        const bool valid = notemap::parseFactory (e->text, map) && notemap::isValid (map.rows);
        CHECK (valid);

        if (! valid)
            std::printf ("    invalid factory kit: %s\n", e->fileName);
    }

    CHECK (files >= 1 && notemap::factoryMaps().size() == files + 1);

    // What makes a factory kit invalid even when a user's kit with the same text would load: no name, a channel.
    notemap::Factory map;
    const std::string rows = "<ROW out=\"60\" name=\"A\" role=\"kick\"/><ROW out=\"61\"/>";
    CHECK (notemap::parseFactory (("<TRADOKIT version=\"1\" name=\"X\">" + rows + "</TRADOKIT>").c_str(), map) && map.name == "X" && map.rows.size() == 2);
    CHECK (map.rows[0].name == "A" && map.rows[0].roles == static_cast<int> (style::Role::kick) && map.rows[0].icon == IconId::kick); // the icon of the role
    CHECK (map.rows[1].name == "Row 2" && map.rows[1].roles.empty() && map.rows[1].icon == IconId::tomLow);                              // nothing given: the place
    CHECK (! notemap::parseFactory (("<TRADOKIT version=\"1\">" + rows + "</TRADOKIT>").c_str(), map));
    CHECK (! notemap::parseFactory (("<TRADOKIT version=\"1\" name=\"X\" channel=\"10\">" + rows + "</TRADOKIT>").c_str(), map));
    CHECK (! notemap::parseFactory ("<TRADOKIT version=\"1\" name=\"X\"/>", map)); // no rows
    CHECK (! notemap::parseFactory ("<TRADOKIT version=\"3\" name=\"X\"><VOICE note=\"36\" out=\"36\"/></TRADOKIT>", map)); // the old format: no migration
    CHECK (! notemap::parseFactory (nullptr, map));
}

TEST (notemaps_drumazon_and_tr_909_are_one_map_with_general_midis_notes)
{
    // kits/drumazon-2-tr-909.xml: Drumazon 2's Drum Map and Roland's TR-909 table are both General MIDI (BD 35 36,
    // SD 38 40, LT 41 43, MT 45 47, HT 48 50, RS 37, CP 39, CH 42 44, OH 46, CR 49, RD 51), so the one map has the voice table's notes and pieces.
    const auto* kit = factoryNamed ("Drumazon 2 / TR-909");
    CHECK (kit != nullptr);

    if (kit == nullptr)
        return;

    CHECK (notesOf ("Drumazon 2 / TR-909") == notemap::notesOf (notemap::generalMidi()));
    // The same pieces as General MIDI, plus the two clap layers folded into the CP row.
    CHECK (rolesOf (kit->rows) == "kick snare rim snare_alt clap clap_room clap_click hat shaker hat_open tom6 tom5 tom4 tom3 tom2 tom1 perc crash ride ");
    CHECK (factoryNamed ("Drumazon 2") == nullptr && factoryNamed ("TR-909") == nullptr); // one entry, not two
}

TEST (notemaps_modo_drum_adapts_gm_and_covers_all_21_roles)
{
    // kits/modo-drum.xml: 18 rows adapted to Trado's 21 Drummer roles: the 14 GM core rows plus Kick Buried (35),
    // Rimshot (40), Tambourine (54) and Cowbell (56). Every one of the 21 roles has a row, so no factory song leaves a role unmapped.
    const auto* kit = factoryNamed ("MODO DRUM");
    CHECK (kit != nullptr);

    if (kit == nullptr)
        return;

    const std::vector<int> expected { 36, 35, 38, 40, 42, 46, 41, 43, 45, 47, 48, 50, 39, 37, 54, 56, 51, 49 };
    CHECK (notemap::notesOf (kit->rows) == expected);
    CHECK (rolesOf (kit->rows) == "kick kick_sub snare snare_alt hat hat_open tom6 tom5 tom4 tom3 tom2 tom1 clap clap_room clap_click rim perc shaker cowbell ride crash ");

    const auto* tekno = factoryNamed ("Tekno");
    CHECK (tekno != nullptr);
    if (tekno == nullptr)
        return;

    Pattern p;
    CHECK (notemap::apply (p, tekno->rows));
    p.set (1, 0, true); // Kick B
    p.set (3, 3, true); // Snare B
    p.set (5, 6, true); // Hat B
    CHECK (notemap::apply (p, kit->rows));
    CHECK (notemap::current (p) == expected);
    CHECK (p.get (1, 0) && p.get (3, 3) && p.get (14, 6));

    int covered = 0;

    for (int role = 0; role < style::kNumRoles; ++role)
    {
        int rowsWith = 0;

        for (const auto& row : kit->rows)
            rowsWith += row.roles.contains (role) ? 1 : 0;

        CHECK (rowsWith == 1);
        covered += rowsWith;
    }

    CHECK (covered == style::kNumRoles && covered == 21);
}

TEST (notemaps_tr_808_is_the_909_with_a_cowbell_on_51)
{
    // kits/tr-808.xml, from Roland's note table: the same notes as General MIDI, but the 51 is a cowbell: the last row carries the role cowbell.
    const auto* tr808 = factoryNamed ("TR-808");
    CHECK (tr808 != nullptr);

    if (tr808 == nullptr)
        return;

    CHECK (notesOf ("TR-808") == notemap::notesOf (notemap::generalMidi()));
    CHECK (rolesOf (tr808->rows) == "kick snare rim snare_alt clap clap_room clap_click hat shaker hat_open ride tom6 tom5 tom4 tom3 tom2 tom1 crash cowbell perc ");
    CHECK (tr808->rows[13].name == "Cowbell" && tr808->rows[13].out == 51);
}

TEST (notemaps_the_factory_maps_come_in_this_order)
{
    // General MIDI first, then the kits by name (ignoring case).
    const char* expected[] = { "General MIDI", "BFD (BFD Player)", "Drumazon 2 / TR-909", "Groove Agent", "Logic Drum Kit Designer", "MODO DRUM", "MY DRUM CORE", "Reza", "Tekno", "TR-808" };
    const auto& maps = notemap::factoryMaps();
    CHECK (maps.size() == std::size (expected));

    for (std::size_t i = 0; i < maps.size() && i < std::size (expected); ++i)
        CHECK (maps[i].name == expected[i]);
}

TEST (notemaps_groove_agent_follows_steinbergs_official_mapping)
{
    // kits/groove-agent.xml, from Steinberg's Groove Agent SE / Groove Agent 6.0.0 manuals: 24 rows, instruments and articulations grouped by family (Kick 2, Snare Rimshot, Hihat Pedal, China, Ride Bell,
    // Tambourine, Splash, Cowbell, Crash B, Ride Edge).
    const auto* kit = factoryNamed ("Groove Agent");
    CHECK (kit != nullptr);

    if (kit == nullptr)
        return;

    const std::vector<int> expected { 36, 35, 38, 40, 37, 39, 42, 44, 46, 41, 43, 45, 47, 48, 50, 54, 56, 51, 53, 59, 49, 57, 52, 55 };
    CHECK (notemap::notesOf (kit->rows) == expected);
    CHECK (rolesOf (kit->rows) == "kick kick_sub snare snare_alt rim clap clap_room clap_click hat - hat_open tom6 tom5 tom4 tom3 tom2 tom1 perc shaker cowbell ride - - crash - - - ");
    CHECK (kit->rows[4].name == "Sidestick" && kit->rows[3].name == "Snare Rimshot" && kit->rows[16].name == "Cowbell");
}

TEST (notemaps_logic_drum_kit_designer_is_general_midi_with_the_toms_on_their_centres)
{
    // kits/logic-drum-kit-designer.xml, from Apple's "Drum Kit Designer mappings" (GM Standard figure): General MIDI, except that GM's 43, 47
    // and 50 are tom edges (rims) there, so its three toms are the centres 41, 45 and 48, one row each.
    const std::vector<int> expected { 36, 38, 37, 39, 42, 46, 41, 45, 48, 49, 51 };
    CHECK (notesOf ("Logic Drum Kit Designer") == expected);
    CHECK (rolesOf (factoryNamed ("Logic Drum Kit Designer")->rows) == "kick snare rim snare_alt clap clap_room clap_click hat shaker hat_open tom6 tom5 tom4 tom3 tom2 tom1 perc crash ride ");
}

TEST (notemaps_my_drum_core_keeps_only_the_notes_that_carry_a_role)
{
    // kits/my-drum-core.xml, from MY_DRUM_CORE_Default.ffmidimap (39 entries): 13 rows, every one with a role, the four toms folded into six roles.
    const auto* kit = factoryNamed ("MY DRUM CORE");
    CHECK (kit != nullptr);

    if (kit == nullptr)
        return;

    const std::vector<int> expected { 36, 38, 40, 37, 51, 53, 47, 45, 43, 42, 78, 67, 60 };
    CHECK (notemap::notesOf (kit->rows) == expected);
    CHECK (rolesOf (kit->rows) == "kick snare snare_alt rim clap clap_room clap_click hat shaker hat_open tom6 tom5 tom3 tom4 tom2 tom1 perc ride crash ");
    CHECK (notemap::isValid (kit->rows));

    for (const auto& r : kit->rows)
        CHECK (! r.roles.empty());
}

TEST (notemaps_no_factory_kit_repeats_a_note)
{
    for (const auto& map : notemap::factoryMaps())
    {
        // Two rows may share a note only on different channels: the pair channel + note is what must not repeat.
        std::vector<int> pairs;

        for (const auto& r : map.rows)
            pairs.push_back (r.channel * 128 + r.out);

        std::sort (pairs.begin(), pairs.end());
        CHECK (std::adjacent_find (pairs.begin(), pairs.end()) == pairs.end());
    }
}

TEST (notemaps_tekno_has_its_eighteen_voices_grouped_by_family)
{
    // kits/tekno.xml, from Tekno's "Default MIDI Configuration" (C1 = 36 kick a... F2 = 53 crash): its 18 voices, one row each. Not General MIDI
    // (Tekno's 42 is the open hi-hat). The pieces of the Drummer sit where Tekno has them; the two toms carry the two tom pieces most used.
    const auto* tekno = factoryNamed ("Tekno");
    CHECK (tekno != nullptr);

    if (tekno == nullptr)
        return;

    CHECK (tekno->rows.size() == 18);

    auto notes = notemap::notesOf (tekno->rows);
    std::sort (notes.begin(), notes.end());
    for (std::size_t i = 0; i < notes.size(); ++i)
        CHECK (notes[i] == 36 + static_cast<int> (i));

    CHECK (rolesOf (tekno->rows) == "kick kick_sub snare snare_alt hat shaker hat_open tom6 tom5 tom4 tom3 tom2 tom1 clap clap_room clap_click rim - perc - cowbell - ride crash ");
    CHECK (tekno->rows[0].name == "Kick A" && tekno->rows[11].name == "Conga L" && tekno->rows[17].name == "Crash");
    CHECK (tekno->rows[7].out == 43 && tekno->rows[8].out == 44); // tom l, tom h
}

TEST (notemaps_reza_is_sixteen_rows_one_per_slot_with_the_toms_in_three)
{
    // kits/reza.xml (F23.4a of Reza, V37): 16 rows, one per drum slot, no channel. The six GM toms fall in Low (45), Mid (47) and High (48),
    // the first role of a list is the main one; every one of the 21 roles has a row: the clap layers fold into the Clap row and Cowbell (56) has the role cowbell.
    const auto* reza = factoryNamed ("Reza");
    CHECK (reza != nullptr);

    if (reza == nullptr)
        return;

    const std::vector<int> expected { 36, 35, 38, 40, 37, 39, 42, 46, 70, 45, 47, 48, 63, 56, 49, 51 };
    CHECK (notemap::notesOf (reza->rows) == expected);
    CHECK (rolesOf (reza->rows) == "kick kick_sub snare snare_alt rim clap clap_room clap_click hat hat_open shaker tom6 tom5 tom3 tom4 tom2 tom1 perc cowbell crash ride ");

    const std::vector<std::string> names { "Kick A", "Kick B", "Snare A", "Snare B", "Rimshot", "Clap", "Closed Hat", "Open Hat",
                                           "Shaker", "Low Tom", "Mid Tom", "High Tom", "Conga", "Cowbell", "Crash", "Ride" };
    CHECK (reza->rows.size() == names.size());

    for (std::size_t i = 0; i < reza->rows.size() && i < names.size(); ++i)
        CHECK (reza->rows[i].name == names[i] && reza->rows[i].channel == 0);

    const auto id = [] (style::Role r) { return static_cast<int> (r); };
    const auto& low = reza->rows[9].roles;
    const auto& mid = reza->rows[10].roles;
    const auto& high = reza->rows[11].roles;
    CHECK (low.size() == 2 && low.primary() == id (style::Role::tom6) && low.indexOf (id (style::Role::tom5)) == 1);
    CHECK (mid.size() == 2 && mid.primary() == id (style::Role::tom3) && mid.indexOf (id (style::Role::tom4)) == 1);
    CHECK (high.size() == 2 && high.primary() == id (style::Role::tom2) && high.indexOf (id (style::Role::tom1)) == 1);

    // The Clap row carries clap first and the two clap layers after it; the Cowbell row, the cowbell.
    const auto& clapRow = reza->rows[5].roles;
    CHECK (clapRow.size() == 3 && clapRow.primary() == id (style::Role::clap) && clapRow.indexOf (id (style::Role::clapRoom)) == 1 && clapRow.indexOf (id (style::Role::clapClick)) == 2);
    CHECK (reza->rows[13].name == "Cowbell" && reza->rows[13].roles.size() == 1 && reza->rows[13].roles.primary() == id (style::Role::cowbell));

    // All 21 roles have a row, each on one row.
    int covered = 0;
    std::string missing;

    for (int role = 0; role < style::kNumRoles; ++role)
    {
        int rowsWith = 0;

        for (const auto& row : reza->rows)
            rowsWith += row.roles.contains (role) ? 1 : 0;

        CHECK (rowsWith <= 1);
        covered += rowsWith;

        if (rowsWith == 0)
            missing += std::string (style::roleName (static_cast<style::Role> (role))) + " ";
    }

    CHECK (covered == style::kNumRoles && covered == 21 && missing.empty());
}

TEST (notemaps_apply_rearranges_the_rows_and_keeps_what_has_a_place)
{
    Pattern p;
    p.set (2, 3, true);          // RS (role rim)
    p.setMute (4, true);         // CH
    p.set (13, 7, true);         // Ride
    CHECK (notemap::apply (p, notemap::generalMidi()));
    CHECK (p.getNumRows() == 14 && p.get (2, 3) && p.getMute (4));

    const auto grid = kitfixture::load ("expanded-grid.xml");
    CHECK (notemap::apply (p, grid.rows));
    CHECK (p.getNumRows() == 18);
    CHECK (p.getRowLabel (0) == "Pad 1" && p.getNote (17) == 77);
    const int rim = p.getRowOfRole (style::Role::rim), ride = p.getRowOfRole (style::Role::ride), hat = p.getRowOfRole (style::Role::hat);
    CHECK (rim == 10 && ride == 13 && hat == 4);
    CHECK (p.get (rim, 3) && p.get (ride, 7) && p.getMute (hat)); // the steps and settings followed their roles

    auto bad = notemap::generalMidi();
    bad[5].out = 128;
    CHECK (! notemap::apply (p, bad) && p.getNumRows() == 18); // nothing changed
    CHECK (! notemap::apply (p, {}) && ! notemap::isValid (std::vector<KitRow> (33, KitRow {})));
}

TEST (kits_round_trip_the_rows_and_the_channel_and_reject_garbage)
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_kit_test");
    dir.deleteRecursively();

    Pattern a;
    CHECK (notemap::apply (a, kitfixture::load ("expanded-grid.xml").rows));
    a.setNote (3, 90);
    a.setRowName (3, "Mine");
    a.setMidiChannel (10);
    CHECK (presets::saveKit (a, dir, "My kit"));

    Pattern b;
    b.set (1, 1, true);
    b.setMute (2, true);
    CHECK (presets::loadKit (b, dir, "My kit"));
    CHECK (notemap::current (b) == notemap::current (a) && b.getMidiChannel() == 10 && b.getNumRows() == 18 && b.getRowName (3) == "Mine");
    CHECK (b.getRoles (3) == a.getRoles (3) && b.getRoles (6) == a.getRoles (6) && b.getRowIcon (11) == IconId::ride);
    CHECK (b.get (b.getRowOfRole (style::Role::snare), 1) && b.getMute (b.getRowOfRole (style::Role::rim))); // steps and the rest stay with their roles

    auto bad = [] (const std::string& s)
    {
        Pattern q;
        const auto before = notemap::current (q);
        return ! state::readKit (q, s.data(), static_cast<int> (s.size())) && notemap::current (q) == before && q.getMidiChannel() == 1;
    };

    CHECK (bad ("") && bad ("junk") && bad ("<TRADOKIT version=\"3\"/>") && bad ("<TRADO version=\"1\"/>")); // a project state, not a kit; the old kit: no migration
    CHECK (bad ("<TRADOKIT version=\"1\" channel=\"17\"><ROW out=\"36\"/></TRADOKIT>"));
    CHECK (bad ("<TRADOKIT version=\"1\"><ROW out=\"128\"/></TRADOKIT>"));
    CHECK (bad ("<TRADOKIT version=\"1\"><ROW out=\"x\"/></TRADOKIT>"));
    CHECK (bad ("<TRADOKIT version=\"1\"><ROW/></TRADOKIT>"));                                         // "out" is required
    CHECK (bad ("<TRADOKIT version=\"1\"><ROW out=\"36\" role=\"maracas\"/></TRADOKIT>"));            // not a role
    CHECK (bad ("<TRADOKIT version=\"1\"><ROW out=\"36\" icon=\"tuba\"/></TRADOKIT>"));               // not an icon
    CHECK (bad ("<TRADOKIT version=\"1\"><ROW out=\"36\" role=\"kick\"/><ROW out=\"37\" role=\"kick\"/></TRADOKIT>")); // a role on one row at most
    CHECK (bad ("<TRADOKIT version=\"1\"/>"));                                                        // no rows
    CHECK (! presets::loadKit (b, dir, "nope") && presets::defaultKitDirectory().getFileName() == "Kits");
    dir.deleteRecursively();
}

TEST (kits_carry_an_optional_name_and_without_a_channel_keep_it)
{
    auto parse = [] (const std::string& s, state::Kit& kit) { return state::parseKit (s.data(), static_cast<int> (s.size()), kit); };

    // A name and two rows; the channel 0 (not given).
    state::Kit kit;
    CHECK (parse ("<TRADOKIT version=\"1\" name=\" Engine X \"><ROW out=\"40\" name=\"Pad A\"/><ROW out=\"41\" role=\"snare\"/></TRADOKIT>", kit));
    CHECK (kit.name == "Engine X" && kit.channel == 0 && kit.rows.size() == 2 && kit.rows[0].out == 40 && kit.rows[1].out == 41);
    CHECK (kit.rows[0].name == "Pad A" && kit.rows[1].name == "SD" && kit.rows[1].icon == IconId::snare); // a role names and draws a row that says nothing

    // Applied, it leaves the channel alone and gives the pattern its rows.
    Pattern p;
    p.setMidiChannel (10);
    const std::string text = "<TRADOKIT version=\"1\"><ROW out=\"40\" role=\"kick\"/></TRADOKIT>";
    CHECK (state::readKit (p, text.data(), static_cast<int> (text.size())));
    CHECK (p.getMidiChannel() == 10 && p.getNumRows() == 1 && p.getNote (0) == 40 && p.getRole (0) == static_cast<int> (style::Role::kick));

    // An empty or over-long name rejects the kit; a user's kit is written without one.
    const std::string one = "><ROW out=\"36\"/></TRADOKIT>";
    CHECK (! parse ("<TRADOKIT version=\"1\" name=\" \"" + one, kit));
    CHECK (! parse ("<TRADOKIT version=\"1\" name=\"" + std::string (static_cast<std::size_t> (state::kMaxKitNameLength) + 1, 'a') + "\"" + one, kit));
    CHECK (parse ("<TRADOKIT version=\"1\" name=\"" + std::string (static_cast<std::size_t> (state::kMaxKitNameLength), 'a') + "\"" + one, kit));

    juce::MemoryBlock block;
    state::writeKit (p, block);
    CHECK (block.toString().startsWith ("<TRADOKIT version=\"1\"") && ! block.toString().contains (" name=\"" "Kit"));
}

// --- The map the tracks follow and the last one chosen  -----------------------------------------------------------------

namespace
{
juce::File freshFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado-test-" + juce::Uuid().toString());
}

} // namespace

TEST (notemaps_matching_name_prefers_the_last_choice_on_a_tie_and_is_empty_for_custom_notes)
{
    const auto gmRows = notemap::generalMidi();
    const auto gm = notemap::notesOf (gmRows);
    const auto other = kitfixture::load ("expanded-grid.xml");
    CHECK (other.rows.size() == 18);
    const std::vector<notemap::Factory> maps { { "General MIDI", gmRows }, { "Same notes", gmRows }, other };

    CHECK (notemap::matchingName (gm, maps, "Same notes") == "Same notes");
    CHECK (notemap::matchingName (gm, maps, "") == "General MIDI");
    CHECK (notemap::matchingName (gm, maps, other.name) == "General MIDI");

    auto custom = gm;
    custom[0] = 35;
    CHECK (notemap::matchingName (custom, maps, "General MIDI").empty());
}

TEST (notemaps_user_maps_lists_the_complete_kits_of_a_folder)
{
    const auto root = freshFolder();
    const auto dir = root.getChildFile ("Kits");
    Pattern p;
    {
        auto rows = notemap::generalMidi();

        for (std::size_t i = 0; i < rows.size(); ++i)
            rows[i].out = 40 + static_cast<int> (i);

        notemap::apply (p, rows);
    }
    CHECK (presets::saveKit (p, dir, "Mine"));
    dir.getChildFile ("Broken.xml").replaceWithText ("not a kit");
    dir.getChildFile ("Old.xml").replaceWithText ("<TRADOKIT version=\"3\"><VOICE note=\"36\" out=\"40\"/></TRADOKIT>"); // the old format

    const auto maps = presets::userMaps (dir);
    CHECK (maps.size() == 1 && maps[0].name == "Mine" && notemap::notesOf (maps[0].rows) == notemap::linearFrom (40));
    CHECK (presets::userMaps (root.getChildFile ("none")).empty());
    root.deleteRecursively();
}

TEST (presets_the_zoom_round_trips_and_only_100_125_150_are_accepted)
{
    const auto root = freshFolder();
    const auto file = root.getChildFile ("Zoom.xml");

    CHECK (presets::loadZoom (file) == 0); // nothing chosen yet
    CHECK (presets::saveZoom (file, 150));
    CHECK (presets::loadZoom (file) == 150);
    CHECK (presets::saveZoom (file, 100));
    CHECK (presets::loadZoom (file) == 100);
    CHECK (presets::saveZoom (file, 137));
    CHECK (presets::loadZoom (file) == 0); // not one of the three: ignored
    root.deleteRecursively();
}

TEST (presets_the_presets_view_round_trips_and_a_bad_file_gives_the_default)
{
    // Bug 21: the Presets window remembers its search, ticked tags and sort between sessions.
    namespace pl = presetlist;
    const auto root = freshFolder();
    const auto file = root.getChildFile ("PresetsView.xml");

    CHECK (presets::loadPresetsView (file) == pl::View()); // nothing saved yet

    pl::View view;
    view.filter.search = "metal";
    view.filter.ticked[static_cast<std::size_t> (pl::Group::genre)] = { "rock", "metal" };
    view.filter.ticked[static_cast<std::size_t> (pl::Group::tempo)] = { "Fast" };
    view.key = pl::SortKey::energy;
    view.ascending = false;
    CHECK (presets::savePresetsView (file, view));
    CHECK (presets::loadPresetsView (file) == view);

    file.replaceWithText ("<TRADOPRESETSVIEW version=\"1\" sort=\"99\"/>"); // a sort this build does not have
    CHECK (presets::loadPresetsView (file) == pl::View());
    file.replaceWithText ("not xml");
    CHECK (presets::loadPresetsView (file) == pl::View());
    root.deleteRecursively();
}

TEST (notemaps_the_last_map_round_trips_and_applies_to_a_new_pattern)
{
    const auto root = freshFolder();
    const auto file = root.getChildFile ("LastNoteMap.xml");
    const auto kits = root.getChildFile ("Kits");

    CHECK (presets::loadLastNoteMap (file).name.isEmpty()); // nothing chosen yet

    // A factory map restores its notes and leaves the instance channel alone.
    CHECK (presets::saveLastNoteMap (file, { false, "General MIDI" }));
    const auto last = presets::loadLastNoteMap (file);
    CHECK (! last.user && last.name == "General MIDI");

    Pattern a;
    a.setMidiChannel (5);
    a.setNote (0, 60);
    CHECK (presets::applyLastNoteMap (a, last, kits));
    CHECK (notemap::current (a) == notemap::notesOf (notemap::generalMidi()) && a.getMidiChannel() == 5);

    // A kit of yours: its notes and its channel.
    Pattern mine;
    {
        auto rows = notemap::generalMidi();

        for (std::size_t i = 0; i < rows.size(); ++i)
            rows[i].out = 48 + static_cast<int> (i);

        notemap::apply (mine, rows);
    }
    mine.setMidiChannel (10);
    CHECK (presets::saveKit (mine, kits, "Mine"));
    CHECK (presets::saveLastNoteMap (file, { true, "Mine" }));

    Pattern b;
    CHECK (presets::applyLastNoteMap (b, presets::loadLastNoteMap (file), kits));
    CHECK (notemap::current (b) == notemap::linearFrom (48) && b.getMidiChannel() == 10);

    // Gone (a deleted kit, a renamed factory map) or never chosen: nothing changes.
    Pattern c;
    CHECK (! presets::applyLastNoteMap (c, { true, "Deleted" }, kits));
    CHECK (! presets::applyLastNoteMap (c, { false, "No such map" }, kits));
    CHECK (! presets::applyLastNoteMap (c, {}, kits));
    CHECK (notemap::current (c) == notemap::notesOf (notemap::generalMidi()));

    // A file that is not ours reads as nothing chosen.
    for (const char* bad : { "junk", "<OTHER/>", "<TRADOLASTMAP version=\"2\" kind=\"factory\" name=\"Tekno\"/>",
                             "<TRADOLASTMAP version=\"1\" kind=\"other\" name=\"Tekno\"/>" })
    {
        file.replaceWithText (bad);
        CHECK (presets::loadLastNoteMap (file).name.isEmpty());
    }

    root.deleteRecursively();
}

TEST (window_size_is_kept_for_the_next_instance)
{
    const auto file = juce::File::createTempFile (".xml");
    CHECK (presets::loadWindowSize (file).width == 0); // nothing saved yet
    CHECK (presets::saveWindowSize (file, { 1320, 800 }));
    const auto size = presets::loadWindowSize (file);
    CHECK (size.width == 1320 && size.height == 800);
    file.replaceWithText ("<TRADOWINDOW version=\"1\" width=\"-5\" height=\"800\"/>");
    CHECK (presets::loadWindowSize (file).width == 0 && presets::loadWindowSize (file).height == 0);
    file.deleteFile();
}
