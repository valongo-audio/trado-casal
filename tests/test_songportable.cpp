#include "check.h"
#include "drummer_fixture.h"
#include "song_fixture.h"

#include "DrummerBatch.h"
#include "Parts.h"
#include "PatternState.h"
#include "Rows.h"
#include "SongIo.h"
#include "SongLibrary.h"
#include "SongStyles.h"
#include "SongFileWrite.h"

// The song is portable: it carries the styles its recipes use, and nothing resolves against a catalogue.

using namespace trado;

namespace
{
std::string styleText (const std::string& id, const std::string& name)
{
    return R"({"schema":1,"type":"style","id":")" + id + R"(","name":")" + name + R"(","anchor":[{"id":"a","x":[0,1],)"
           R"("pattern":{"kick":"|X--- ---- X--- ----|","snare":"|---- X--- ---- X---|"}}]})";
}
} // namespace

TEST (portable_a_factory_style_text_reads_back_as_the_same_style)
{
    const auto text = style::factoryStyleText ("rock");
    CHECK (! text.empty() && style::factoryStyleText ("no-such-style").empty());
    const auto parsed = style::parseAndValidate (text);
    CHECK (parsed.parsed && parsed.report.numErrors() == 0 && parsed.style.id == "rock");
    CHECK (style::compactStyleText (text) == text);                                     // compact already: a copy changes nothing
    CHECK (songstyles::idOf (text) == "rock" && songstyles::withId (text, "rock-2") != text && songstyles::idOf (songstyles::withId (text, "rock-2")) == "rock-2");

    // Every embedded text of the factory library came into its entry.
    for (const auto& e : style::factoryLibrary().styles)
        CHECK (! e.text.empty());
}

TEST (portable_copying_a_style_reuses_an_equal_copy_and_suffixes_one_with_other_content)
{
    drummer::DrummerState d;
    const auto a = styleText ("arp", "Arp");

    CHECK (songstyles::adopt (d, "arp", a) == "arp" && d.songStyles.size() == 1);
    CHECK (songstyles::adopt (d, "arp", a) == "arp" && d.songStyles.size() == 1);                         // the same content: reused
    CHECK (songstyles::adopt (d, "arp", styleText ("arp", "Arp changed")) == "arp-2" && d.songStyles.size() == 2);
    CHECK (songstyles::idOf (d.songStyles[1]) == "arp-2" && d.songStyles[1].find ("Arp changed") != std::string::npos);
    CHECK (songstyles::adopt (d, "arp", styleText ("arp", "Arp changed")) == "arp-2" && d.songStyles.size() == 2); // the suffixed copy is found again
    CHECK (songstyles::adopt (d, "arp", styleText ("arp", "A third")) == "arp-3" && d.songStyles.size() == 3);
    CHECK (songstyles::find (d, "arp-3") != nullptr && songstyles::find (d, "arp-4") == nullptr);

    // A library entry (factory, the user's or the song's own) is copied through its text.
    const auto* rock = style::factoryLibrary().find ("rock");
    CHECK (rock != nullptr && songstyles::adopt (d, *rock) == "rock" && songstyles::find (d, "rock") != nullptr);
}

TEST (portable_every_factory_song_carries_every_style_its_recipes_use)
{
    const auto lib = songfile::loadSongs (juce::File()); // nothing but the songs: no style of the catalogue takes part in reading them
    CHECK (lib.discarded.empty() && lib.songs.size() == songfile::embeddedFactory().size());

    for (const auto& e : lib.songs)
    {
        for (const auto& part : e.value.parts)
        {
            if (! part.recipe)
                continue;

            const bool carried = std::any_of (e.value.styles.begin(), e.value.styles.end(), [&part] (const songfile::EmbeddedStyle& s) { return s.style.id == part.recipe->style; });
            CHECK (carried);

            if (! carried)
                std::fprintf (stderr, "song %s: part \"%s\" names the style %s, which the song does not carry\n", e.displayName.c_str(), part.name.c_str(), part.recipe->style.c_str());
        }
    }
}

TEST (portable_a_saved_song_opens_with_nothing_else_and_gives_back_its_parts)
{
    Pattern p;
    p.setNumParts (2);
    drummer::DrummerState d;
    d.recipe (0).style = "rock";
    d.recipe (1).style = "house";
    drummer::fixture::own (d);
    d.songStyles.push_back (styleText ("kept-one", "Kept")); // came with a song file, used by no part
    d.keptStyles.push_back ("kept-one");
    d.songStyles.push_back (styleText ("session-copy", "Session")); // a copy made while browsing: no part uses it
    d.recipe (0).complexity = 0.7;

    const auto file = songio::fileFrom (p, d, "Portable");
    std::vector<std::string> ids;

    for (const auto& s : file.styles)
        ids.push_back (s.style.id);

    // The styles a recipe uses and the one that came with a file are saved; the idle copy of the session is not (PLAN §3.5).
    CHECK (ids.size() == 3 && std::find (ids.begin(), ids.end(), "rock") != ids.end() && std::find (ids.begin(), ids.end(), "house") != ids.end()
           && std::find (ids.begin(), ids.end(), "kept-one") != ids.end());

    const auto reread = songfile::parseAndValidate (songfile::writeSong (file)); // no catalogue involved at all
    CHECK (reread.parsed && reread.report.ok());

    Pattern q;
    drummer::DrummerState dq;
    juce::MemoryBlock block;
    songio::writeSong (p, d, block);
    CHECK (songio::readSong (q, dq, block.getData(), static_cast<int> (block.getSize())));
    CHECK (dq.recipe (0).style == "rock" && dq.recipe (1).style == "house" && dq.recipe (0).complexity == 0.7);
    CHECK (dq.songStyles.size() == 3 && songstyles::find (dq, "session-copy") == nullptr && songstyles::find (dq, "kept-one") != nullptr);
}

// --- Instruments: the song does not carry the kit  -----------------------------------------------------------------------------------------

namespace
{
constexpr const char* kCowbellSong = R"({ "schema": 1, "type": "song", "name": "T",
    "instruments": [ { "instrument": "kick", "level": 80, "rate": "1/8", "lock": 1 }, { "instrument": "hat_open", "dir": 3, "offset": -7 }, { "instrument": "name:Cowbell", "swing": 62 } ],
    "parts": [ { "name": "A", "length": 16, "rows": [ { "instrument": "kick", "steps": "1000" }, { "instrument": "hat_open", "steps": "0010" }, { "instrument": "name:Cowbell", "steps": "0101" } ],
                 "locks": ["kick", "name:Cowbell"] },
               { "name": "B", "length": 16, "rows": [ { "instrument": "name:cowbell", "steps": "1" } ] } ] })";
}

TEST (portable_the_21_roles_are_frozen_because_songs_name_them)
{
    const std::array<const char*, 21> frozen { "kick", "snare", "rim", "clap", "hat", "hat_open", "ride", "crash", "tom1", "tom2", "tom3", "tom4", "tom5", "tom6",
                                               "kick_sub", "snare_alt", "clap_room", "clap_click", "shaker", "perc", "cowbell" };
    CHECK (style::kNumRoles == 21);

    for (int r = 0; r < 21; ++r)
        CHECK (std::string (style::roleName (static_cast<style::Role> (r))) == frozen[static_cast<std::size_t> (r)]); // only new ones, at the end

    CHECK (isInstrumentKey ("kick") && isInstrumentKey ("perc") && isInstrumentKey ("cowbell") && isInstrumentKey ("name:Cowbell") && ! isInstrumentKey ("name:") && ! isInstrumentKey ("Cowbell")
           && ! isInstrumentKey ("name:a name that is far too long"));
}

TEST (portable_the_reader_rejects_a_key_the_format_does_not_have_with_its_path)
{
    const auto r = songfile::parseAndValidate (R"({ "schema": 1, "type": "song", "name": "T", "colour": 1, "instruments": [ { "instrument": "kick", "volume": 3 } ],
        "parts": [ { "length": 16, "rows": [ { "instrument": "kick", "step": "1" } ], "groove": { "swingy": 1 } } ] })");
    int unknown = 0;

    for (const auto& i : r.report.issues)
        if (i.code == style::Code::unknownField && i.severity == style::Severity::error)
        {
            ++unknown;
            CHECK (i.path == "colour" || i.path == "instruments[0].volume" || i.path == "parts[0].rows[0].step" || i.path == "parts[0].groove.swingy");
        }

    CHECK (unknown == 4 && ! r.report.ok());
}

TEST (portable_each_instrument_goes_to_the_row_with_its_role_or_name_and_the_others_are_kept)
{
    const auto r = songfile::parseAndValidate (kCowbellSong);
    CHECK (r.parsed && r.report.ok());

    // A new instance: 14 rows, with roles. "hat_open" has its row; the cowbell has none.
    Pattern p;
    drummer::DrummerState d;
    undo::SectionStacks stacks;
    const auto plan = drummer::batch::plan (r.value, drummer::batch::rowsOf (p));
    CHECK (plan.ok() && plan.unmapped.size() == 1 && plan.unmapped[0].key == "name:Cowbell");
    CHECK (drummer::batch::write (plan, p, d, stacks));
    const int kick = p.getRowOfRole (style::Role::kick), open = p.getRowOfRole (style::Role::hatOpen);
    CHECK (p.get (kick, 0) && p.get (open, 2) && ! p.get (kick, 1));

    // The cowbell does not sound and is kept with its cells in BOTH parts (the second names it in lower case) and its settings and lock.
    CHECK (d.unmapped.size() == 1 && d.unmapped[0].parts.size() == 2 && d.unmapped[0].settings.swing == 62 && (d.unmapped[0].lockedParts & 1u) != 0);

    // The track settings of the song went to the rows; a row the song does not list is a new track's. The note is the destination: it stays.
    CHECK (p.getLevel (kick) == 80 && p.getTrackRate (kick) == 1 && p.getLocked (kick) && p.getNote (kick) == 36);
    CHECK (p.getDirection (open) == 3 && p.getTrackOffset (open) == -7 && p.getLevel (open) == level::kDefault);
    CHECK (p.getChoke (open) == style::roleDefaults (style::Role::hatOpen).choke);          // absent choke: the group of the role
    CHECK (p.getLevel (p.getRowOfRole (style::Role::snare)) == level::kDefault && ! p.getLocked (p.getRowOfRole (style::Role::snare)));

    // Saving writes everything back: the cowbell included, with its settings, lock and both parts.
    const auto again = songio::fileFrom (p, d, "T");
    int cowbellRows = 0;

    for (const auto& part : again.parts)
        for (const auto& row : *part.rows)
            cowbellRows += row.instrument == "name:Cowbell" ? 1 : 0;

    CHECK (cowbellRows == 2);
    const auto text = songfile::writeSong (again);
    CHECK (text.find ("\"instrument\": \"name:Cowbell\", \"swing\": 62") != std::string::npos && text.find ("\"locks\": [\"kick\", \"name:Cowbell\"]") != std::string::npos);

    // ... and a kit that has a row called Cowbell plays it.
    Pattern big;
    rows::Layout layout = rows::capture (big);
    rows::RowData cow;
    cow.id = 300;
    cow.note = 56;
    cow.name = "Cowbell";
    layout.rows.push_back (cow);
    rows::restore (big, layout);
    drummer::DrummerState bigState;
    juce::MemoryBlock block;
    songio::writeSong (p, d, block);
    CHECK (songio::readSong (big, bigState, block.getData(), static_cast<int> (block.getSize())));
    CHECK (bigState.unmapped.empty() && big.get (14, 1) && big.get (14, 3) && big.getTrackSwing (14) == 62);
}

TEST (portable_a_part_song_does_not_touch_the_settings_and_keeps_what_has_no_row)
{
    // A song of one part put into a part (Replace part N): its settings are not applied (they are common to every part); its unmapped instrument is kept.
    Pattern q;
    q.setLevel (q.getRowOfRole (style::Role::kick), 55);
    drummer::DrummerState d;
    const auto part = songfile::parseAndValidate (R"({ "schema": 1, "type": "song", "name": "T", "instruments": [ { "instrument": "kick", "level": 80 } ],
        "parts": [ { "length": 16, "rows": [ { "instrument": "kick", "steps": "1" }, { "instrument": "name:Cowbell", "steps": "11" } ] } ] })");
    CHECK (part.report.ok());
    CHECK (drummer::batch::writeIntoPart (drummer::batch::plan (part.value, drummer::batch::rowsOf (q)), q, d, 0));
    CHECK (q.getLevel (q.getRowOfRole (style::Role::kick)) == 55 && q.get (q.getRowOfRole (style::Role::kick), 0));
    CHECK (d.unmapped.size() == 1 && d.unmapped[0].key == "name:Cowbell" && d.unmapped[0].parts.size() == 1 && d.unmapped[0].parts[0].slot == 0);
}

TEST (portable_the_unmapped_instruments_move_with_their_part_and_survive_the_project_state)
{
    Pattern p;
    p.setNumParts (3);
    drummer::DrummerState d;
    UnmappedInstrument cow;
    cow.key = "name:Cowbell";
    cow.settings.level = 90;
    cow.lockedParts = 1u << 1;
    UnmappedInstrument::PartCells c0, c1;
    c0.slot = 0;
    c0.raw.fill (cell::kDefault);
    c0.raw[2] = cell::pack (true, 99, 100, 1);
    c1 = c0;
    c1.slot = 1;
    c1.raw[3] = cell::pack (true, 50, 100, 1);
    cow.parts = { c0, c1 };
    d.unmapped.push_back (cow);

    // The project state keeps them.
    juce::MemoryBlock block;
    state::write (p, d, block);
    Pattern back;
    drummer::DrummerState loaded;
    CHECK (state::read (back, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (loaded == d && loaded.unmapped.size() == 1 && loaded.unmapped[0].lockedParts == (1u << 1));

    // A part operation moves what they hold: duplicate part 1 (the copy is slot 2), swap, blank.
    undo::SectionStacks stacks;
    const int copy = parts::duplicate (p, d, stacks, 1);
    CHECK (copy == 2 && d.unmapped[0].parts.size() == 3 && d.unmapped[0].parts[2].slot == 2 && d.unmapped[0].parts[2].raw[3] == c1.raw[3] && (d.unmapped[0].lockedParts & (1u << 2)) != 0);
    CHECK (parts::swap (p, d, stacks, 0, 2));
    CHECK (d.unmapped[0].parts[0].raw[3] == c1.raw[3] && d.unmapped[0].parts[2].raw[3] == cell::kDefault);
    parts::blankPart (p, d, stacks, 1);
    CHECK (d.unmapped[0].parts.size() == 2 && (d.unmapped[0].lockedParts & (1u << 1)) == 0);

    // A state with a bad unmapped instrument is rejected whole.
    auto text = juce::String::fromUTF8 (static_cast<const char*> (block.getData()), static_cast<int> (block.getSize()));
    const auto bad = text.replace ("instrument=\"name:Cowbell\"", "instrument=\"Cowbell\"");
    Pattern untouched;
    drummer::DrummerState keep;
    CHECK (! state::read (untouched, keep, bad.toRawUTF8(), static_cast<int> (bad.getNumBytesAsUTF8())));
}

TEST (portable_the_row_of_an_unmapped_instrument_takes_its_steps_settings_and_locks)
{
    const auto r = songfile::parseAndValidate (kCowbellSong);
    Pattern p;
    drummer::DrummerState d;
    undo::SectionStacks stacks;
    CHECK (drummer::batch::write (drummer::batch::plan (r.value, drummer::batch::rowsOf (p)), p, d, stacks) && d.unmapped.size() == 1);

    auto layout = rows::capture (p, &d);
    const int at = p.getNumRows();
    CHECK (rows::insertRow (layout, at, rows::rowForUnmapped (layout, d.unmapped[0])));
    rows::restore (p, layout, &d);

    CHECK (p.getNumRows() == at + 1 && p.getRowName (at) == "Cowbell" && p.getRole (at) == Pattern::kNoRole);
    CHECK (p.getTrackSwing (at) == 62 && p.get (at, 1) && p.get (at, 3) && p.getRowId (at) != kNoRowId);

    // Saving the song now writes it as a row of the pattern, by name, and no longer as an unmapped one.
    d.unmapped.clear();
    const auto text = songfile::writeSong (songio::fileFrom (p, d, "T"));
    CHECK (text.find ("\"instrument\": \"name:Cowbell\"") != std::string::npos);
}

#include "DrummerNotices.h"

TEST (portable_the_panel_says_which_instruments_the_kit_has_no_row_for)
{
    drummer::notices::Input in;
    in.styleId = "x";
    in.styleFound = true;
    in.rolesWithoutRow = (1u << static_cast<int> (style::Role::kickSub)) | (1u << static_cast<int> (style::Role::shaker));
    in.unmappedNames = "hat_open";
    const auto list = drummer::notices::collect (in);
    bool row = false, unmapped = false;

    for (const auto& n : list)
    {
        row = row || (n.kind == drummer::notices::Kind::noRow && n.detail == "kick_sub, shaker" && ! n.isWarning());
        unmapped = unmapped || (n.kind == drummer::notices::Kind::unmappedInstruments && n.detail == "hat_open" && ! n.isWarning());
    }

    CHECK (row && unmapped);
    CHECK (drummer::notices::text ({ drummer::notices::Kind::noRow, {}, "kick_sub", 0 }).find ("no row for kick_sub") != std::string::npos);
}
