#include "check.h"

#include "MidiImport.h"
#include "NoteMaps.h"
#include "OfflineRender.h"
#include "PatternState.h"
#include "SongIo.h"
#include "Rows.h"
#include "Undo.h"

#include <string>

// Rows as data: id, name, icon and role of a row; the state, the presets and the kits that carry them; applying a kit.

using namespace trado;

namespace
{
const notemap::Factory& kit (const std::string& name)
{
    for (const auto& m : notemap::factoryMaps())
        if (m.name == name)
            return m;

    static const notemap::Factory none;
    return none;
}

std::string stateText (const Pattern& p, const drummer::DrummerState& d = {})
{
    juce::MemoryBlock block;
    state::write (p, d, block);
    return block.toString().toStdString();
}

bool load (Pattern& p, const std::string& text, drummer::DrummerState* d = nullptr)
{
    drummer::DrummerState local;
    return state::read (p, d != nullptr ? *d : local, text.data(), static_cast<int> (text.size()));
}

// Tekno's rows with the two toms of the old map (tom6 and tom5 only): a kit with no row for tom4, to see what a change of kit drops.
std::vector<KitRow> teknoWithTwoToms()
{
    auto rows = kit ("Tekno").rows;
    style::rolesFromNames ("tom6", rows[7].roles);
    style::rolesFromNames ("tom5", rows[8].roles);
    return rows;
}

constexpr int kKick = static_cast<int> (style::Role::kick);
constexpr int kSnare = static_cast<int> (style::Role::snare);
constexpr int kKickSub = static_cast<int> (style::Role::kickSub);
constexpr int kTom6 = static_cast<int> (style::Role::tom6);
} // namespace

TEST (rowdata_a_new_pattern_names_its_rows_by_the_voice_table_and_ids_are_unique)
{
    Pattern p;

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (p.getRowId (v) == kVoices[static_cast<std::size_t> (v)].note && p.getRowName (v) == kVoices[static_cast<std::size_t> (v)].label);
        CHECK (p.getRowIcon (v) == kVoices[static_cast<std::size_t> (v)].icon && p.findRowById (p.getRowId (v)) == v);
    }

    CHECK (p.getRowId (kDefaultRows) == kNoRowId && p.getRowName (kDefaultRows).empty() && p.getRowLabel (kDefaultRows) == "Row 15");
    CHECK (p.findRowById (kNoRowId) == -1 && p.findRowById (36 + 1000) == -1);

    // An id is on one row at most; 0 frees it; the range is 1..kMaxRowId.
    CHECK (! p.setRowId (3, 36) && p.getRowId (3) == 39);
    CHECK (p.setRowId (3, 5000) && p.findRowById (5000) == 3 && p.setRowId (3, kNoRowId) && p.findRowById (5000) == -1);
    CHECK (! p.setRowId (3, -1) && ! p.setRowId (3, kMaxRowId + 1) && ! p.setRowId (kMaxRows, 7) && p.setRowId (3, 39));

    // The first free id from kFirstFreeRowId.
    CHECK (p.freeRowId() == kFirstFreeRowId);
    p.setRowId (14, kFirstFreeRowId);
    CHECK (p.freeRowId() == kFirstFreeRowId + 1);

    // Names lose control characters and are cut at a character boundary; the icon must be a row icon.
    p.setRowName (0, std::string ("A\tB\n") + std::string (40, 'x'));
    CHECK (p.getRowName (0).size() == kMaxRowNameBytes && p.getRowName (0).substr (0, 2) == "AB");
    p.setRowName (0, "caf\xc3\xa9" "caf\xc3\xa9" "caf\xc3\xa9" "caf\xc3\xa9" "caf\xc3\xa9"); // 6 bytes... x5 = 25: cut before a split 'é'
    CHECK (p.getRowName (0).size() <= kMaxRowNameBytes && (static_cast<unsigned char> (p.getRowName (0).back()) & 0xc0) != 0x80);
    CHECK (p.setRowIcon (0, IconId::ride) && p.getRowIcon (0) == IconId::ride && ! p.setRowIcon (0, IconId::panic) && p.getRowIcon (0) == IconId::ride);
}

TEST (rowdata_the_state_round_trips_rows_with_their_names_icons_roles_and_cells)
{
    Pattern a;
    notemap::apply (a, kit ("Tekno").rows);
    CHECK (a.getNumRows() == 18);
    a.setRowName (1, "Kick B2");
    a.setRowIcon (1, IconId::tomHigh);
    a.set (0, 3, true);
    a.set (17, 9, true);
    a.setLevel (17, 80);
    a.setMute (12, true);
    a.setSelectedPattern (2);
    a.setNumParts (3);
    a.set (5, 4, true); // part 3 (slot 2)
    a.setChoke (4, 2);

    drummer::DrummerState ds;
    ds.setLocked (0, 17, true);
    ds.setLocked (2, 31, true);

    Pattern b;
    drummer::DrummerState loaded;
    CHECK (load (b, stateText (a, ds), &loaded));
    CHECK (b.getNumRows() == 18 && loaded.isLocked (0, 17) && loaded.isLocked (2, 31));

    for (int v = 0; v < 18; ++v)
        CHECK (b.getRowId (v) == a.getRowId (v) && b.getRowName (v) == a.getRowName (v) && b.getRowIcon (v) == a.getRowIcon (v) && b.getRole (v) == a.getRole (v)
               && b.getNote (v) == a.getNote (v) && b.getLevel (v) == a.getLevel (v) && b.getMute (v) == a.getMute (v) && b.getChoke (v) == a.getChoke (v));

    CHECK (b.getRowName (1) == "Kick B2" && b.getRowIcon (1) == IconId::tomHigh && b.getRole (1) == kKickSub && b.getRole (0) == kKick); // Kick B carries the layer role

    // The cells of every part come back on their rows, and nothing else is on.
    CHECK (b.getSelectedPattern() == 2 && b.get (5, 4) && b.getNumParts() == 3);
    b.setSelectedPattern (0);
    CHECK (b.get (0, 3) && b.get (17, 9) && ! b.get (5, 4));

    // A state with fewer rows replaces them all: the rows past it go back to blank, whatever they held.
    Pattern c;
    notemap::apply (c, kit ("Tekno").rows);
    c.set (16, 2, true);
    c.setMute (16, true);
    CHECK (load (c, stateText (Pattern {})) && c.getNumRows() == kDefaultRows);
    CHECK (! c.get (16, 2) && ! c.getMute (16) && c.getRowId (16) == kNoRowId && c.getRowName (16).empty() && c.getRole (16) == Pattern::kNoRole);
}

TEST (rowdata_a_state_with_a_bad_row_is_rejected_and_leaves_the_pattern_untouched)
{
    Pattern original;
    original.set (2, 2, true);
    const auto before = stateText (original);

    const std::string head = "<TRADO version=\"1\">";
    std::string thirtyThree;

    for (int i = 0; i < 33; ++i)
        thirtyThree += "<ROW id=\"" + std::to_string (100 + i) + "\" note=\"36\"/>";

    for (const std::string& bad : {
             head + "<ROW note=\"36\"/></TRADO>",                                           // no id
             head + "<ROW id=\"36\"/></TRADO>",                                             // no note
             head + "<ROW id=\"0\" note=\"36\"/></TRADO>",                                  // ids start at 1
             head + "<ROW id=\"10000\" note=\"36\"/></TRADO>",                              // ... and end at 9999
             head + "<ROW id=\"36\" note=\"36\"/><ROW id=\"36\" note=\"37\"/></TRADO>",     // an id on one row at most
             head + "<ROW id=\"36\" note=\"128\"/></TRADO>",
             head + "<ROW id=\"36\" note=\"36\" role=\"maracas\"/></TRADO>",
             head + "<ROW id=\"36\" note=\"36\" role=\"kick\"/><ROW id=\"37\" note=\"37\" role=\"kick\"/></TRADO>", // a role on one row at most
             head + "<ROW id=\"36\" note=\"36\" icon=\"panic\"/></TRADO>",                  // not a row icon
             head + "<ROW id=\"36\" note=\"36\" choke=\"9\"/></TRADO>",
             head + thirtyThree + "</TRADO>",                                               // 33 rows
             head + "<ROW id=\"36\" note=\"36\"/><DRUMMER locks0=\"4294967296\"/></TRADO>" })
    {
        Pattern p;
        p.set (2, 2, true);
        CHECK (! load (p, bad) && stateText (p) == before);
    }

    // 32 rows are fine.
    Pattern many;
    CHECK (load (many, head + thirtyThree.substr (0, thirtyThree.rfind ("<ROW")) + "</TRADO>") && many.getNumRows() == 32);
}

TEST (rowdata_presets_follow_the_row_ids_not_the_places)
{
    // A preset made on a Tekno pattern (the kick is on row 0, the snare on row 2), loaded on a General MIDI one (kick on row 0, snare on row 1).
    Pattern tekno;
    notemap::apply (tekno, kit ("Tekno").rows);
    tekno.set (0, 0, true);
    tekno.set (2, 4, true);
    tekno.set (11, 6, true); // Conga L: an id (a free one) the other pattern does not have
    tekno.setNumSteps (32);

    juce::MemoryBlock block;
    drummer::DrummerState none;
    songio::writePartSong (tekno, none, 0, block); // a song of 1 part
    CHECK (block.toString().contains ("\"schema\": 1") && block.toString().contains ("\"instrument\": \"kick\""));

    Pattern gm;
    gm.set (3, 8, true);  // a row the preset does not mention (CP carries no cells of the preset): emptied
    gm.set (0, 15, true); // the kick: replaced by the preset's
    CHECK (songio::readSongIntoPart (gm, none, 0, block.getData(), static_cast<int> (block.getSize())));
    CHECK (gm.getNumSteps() == 32 && gm.get (0, 0) && ! gm.get (0, 15) && gm.get (1, 4) && ! gm.get (3, 8));

    // An instrument the pattern has no row for does not sound, but the song keeps it: it is in the Drummer state, and it comes back to a pattern that has the
    // row (here Tekno's "Conga L", matched by name).
    CHECK (none.unmapped.size() == 1 && none.unmapped[0].key == "name:Conga L");
    int on = 0;

    for (int v = 0; v < kMaxRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            on += gm.get (v, s) ? 1 : 0;

    CHECK (on == 2);

    Pattern back;
    notemap::apply (back, kit ("Tekno").rows);
    juce::MemoryBlock gmBlock;
    songio::writePartSong (gm, none, 0, gmBlock);
    CHECK (songio::readSongIntoPart (back, none, 0, gmBlock.getData(), static_cast<int> (gmBlock.getSize())) && back.get (0, 0) && back.get (2, 4) && back.get (11, 6));

    // A song preset names the rows the same way.
    Pattern songSource;
    notemap::apply (songSource, kit ("Tekno").rows);
    songSource.set (0, 1, true);
    songSource.set (14 - 1, 2, true);
    drummer::DrummerState ds;
    juce::MemoryBlock song;
    songio::writeSong (songSource, ds, song);
    CHECK (song.toString().contains ("\"schema\": 1"));

    Pattern target;
    CHECK (songio::readSong (target, ds, song.getData(), static_cast<int> (song.getSize())) && target.get (0, 1));
}

TEST (rowdata_planKit_matches_rows_by_role_and_lists_what_it_would_lose)
{
    Pattern p; // the 14 rows of a new instance
    p.set (0, 1, true);               // BD: kick
    p.set (1, 2, true);               // SD: snare
    p.set (6, 3, true);               // Tom LF: tom6
    p.set (8, 4, true);               // Tom L: tom4 -- the kit used here has no row for it
    p.setLevel (1, 70);
    p.setSelectedPattern (1);
    p.set (13, 9, true);              // Ride, part 2
    p.setSelectedPattern (0);

    drummer::DrummerState ds;
    ds.setLocked (0, 1, true);
    ds.setLocked (0, 8, true);

    const auto plan = rows::planKit (p, teknoWithTwoToms(), &ds);
    CHECK (plan.layout.rows.size() == 18);
    CHECK (plan.dropped == std::vector<int> ({ 8 }));       // Tom L has steps and goes away; the other three empty toms go without asking
    CHECK (plan.removedEmpty == 3);

    const auto& L = plan.layout.rows;
    CHECK (L[0].roles == kKick && L[0].cells[1] == p.getRawAt (0, 0, 1) && L[0].id == 36);                       // Kick A: BD's steps and id
    CHECK (L[2].roles == kSnare && L[2].level == 70 && L[2].id == 38 && L[2].name == "Snare A" && L[2].note == 38); // the settings stay, the kit renames
    CHECK (L[7].roles == kTom6 && L[7].note == 43 && L[7].cells[3] == p.getRawAt (0, 6, 3));                      // Tom L (tekno): Tom LF's steps
    CHECK (L[16].cells[static_cast<std::size_t> (kMaxSteps + 9)] == p.getRawAt (1, 13, 9));                      // Ride follows its role to row 16 in part 2
    CHECK (L[1].roles == kKickSub && L[1].cells[1] == cell::kDefault);                                              // Kick B: the layer role kick_sub, new and empty
    CHECK (plan.layout.drummerLocks[0] == (1u << 2));                                                             // the lock of SD followed it to row 2; Tom L's went with its row

    // No two rows share an id.
    for (std::size_t i = 0; i < L.size(); ++i)
        for (std::size_t j = i + 1; j < L.size(); ++j)
            CHECK (L[i].id != L[j].id);

    // Nothing has steps: nothing to ask.
    Pattern empty;
    CHECK (rows::planKit (empty, kit ("Tekno").rows).dropped.empty());

    // The same kit twice changes nothing.
    Pattern twice;
    notemap::apply (twice, kit ("Tekno").rows);
    twice.set (7, 7, true);
    const auto first = rows::capture (twice);
    notemap::apply (twice, kit ("Tekno").rows);
    CHECK (rows::capture (twice) == first && rows::planKit (twice, kit ("Tekno").rows).dropped.empty());
}

TEST (rowdata_a_layout_restores_exactly_and_blanks_the_rows_past_it)
{
    Pattern p;
    notemap::apply (p, kit ("Tekno").rows);
    p.set (3, 3, true);
    p.setRotation (3, 5);
    p.setTrackSwing (3, 60);
    p.setHidden (9, true);
    p.setLocked (4, true);
    drummer::DrummerState ds;
    ds.setLocked (1, 3, true);

    const auto layout = rows::capture (p, &ds);
    CHECK (layout.rows.size() == 18 && layout.rows[3].rotation == 5);

    Pattern q;
    drummer::DrummerState dq;
    rows::restore (q, layout, &dq);
    CHECK (rows::capture (q, &dq) == layout && dq.isLocked (1, 3) && q.getNumRows() == 18);

    // Back to the 14 default rows: what was on the rows 14-17 is gone.
    rows::restore (q, rows::capture (Pattern {}), &dq);
    CHECK (q.getNumRows() == kDefaultRows && q.getRowId (17) == kNoRowId && q.getNote (17) == kUnassignedNote);
    CHECK (rows::capture (q) == rows::capture (Pattern {}));
}

TEST (rowdata_undoing_a_change_of_rows_restores_every_part_and_empties_the_other_histories)
{
    Pattern p;
    drummer::DrummerState ds;
    p.set (0, 1, true);
    p.set (8, 4, true);          // Tom L: has no row in that kit
    p.setSelectedPattern (2);
    p.set (13, 9, true);
    ds.setLocked (1, 8, true);

    undo::SectionStacks stacks;
    stacks[0].push ({ { undo::Kind::cell, 0, 0, cell::kDefault, cell::pack (true, 80, 100, 1) } }); // an old edit of another part
    stacks[2].push ({ { undo::Kind::cell, 13, 8, cell::kDefault, cell::pack (true, 80, 100, 1) } });

    const auto before = rows::capture (p, &ds);
    rows::restore (p, rows::planKit (p, teknoWithTwoToms(), &ds).layout, &ds);
    const auto after = rows::capture (p, &ds);
    CHECK (p.getNumRows() == 18 && ! (before == after));
    stacks[2].push (undo::rowsEdit (before, after));
    CHECK (undo::changesRows (*stacks[2].undo()) && stacks[2].canRedo());
    stacks[2].redo(); // put the cursor back: the helpers below do the undo themselves

    CHECK (undo::undoSection (p, stacks, 2, &ds));
    CHECK (rows::capture (p, &ds) == before && p.getNumRows() == kDefaultRows && ds.isLocked (1, 8));
    CHECK (stacks[0].size() == 0 && stacks[2].size() == 2); // the other part's history is gone; this one keeps its own order

    CHECK (undo::redoSection (p, stacks, 2, &ds) && rows::capture (p, &ds) == after && p.getNumRows() == 18);

    // The same edit still undoes after another one on top of it.
    CHECK (undo::undoSection (p, stacks, 2, &ds) && rows::capture (p, &ds) == before);
    CHECK (undo::undoSection (p, stacks, 2, &ds) && ! undo::undoSection (p, stacks, 2, &ds));
}

TEST (rowdata_import_and_export_work_on_any_number_of_rows)
{
    // Import: a note goes to the first row that plays it, else to the row that carries the piece of that General MIDI note, else nowhere.
    // An 8-slot map: kick, second kick, snare, clap, closed hat, open hat, a tom and the crash on 36-43.
    notemap::Factory slots;
    CHECK (notemap::parseFactory ("<TRADOKIT version=\"1\" name=\"Slots\"><ROW out=\"36\" role=\"kick\"/><ROW out=\"37\" role=\"kick_sub\"/><ROW out=\"38\" role=\"snare\"/>"
                                  "<ROW out=\"39\" role=\"clap\"/><ROW out=\"40\" role=\"hat\"/><ROW out=\"41\" role=\"hat_open\"/><ROW out=\"42\" role=\"tom6\"/>"
                                  "<ROW out=\"43\" role=\"crash\"/></TRADOKIT>", slots));
    Pattern xo;
    notemap::apply (xo, slots.rows);
    CHECK (xo.getNumRows() == 8);
    CHECK (midiimport::rowForNote (xo, 36) == 0 && midiimport::rowForNote (xo, 43) == 7); // by what the row plays
    CHECK (midiimport::rowForNote (xo, 49) == 7);                                          // GM crash: no row plays 49, the crash is on slot 8
    CHECK (midiimport::rowForNote (xo, 51) == -1);                                         // GM ride: the map has no ride piece
    CHECK (midiimport::rowForNote (xo, 100) == -1);

    const std::vector<midiimport::Note> notes { { 0.0, 36, 100 }, { 1.0, 43, 90 }, { 2.0, 51, 80 } };
    const auto grid = midiimport::quantise (xo, notes, 4.0);
    CHECK (grid.hits == 2 && grid.unmapped == 1);
    CHECK (midiimport::write (xo, grid, 0) == 2 && xo.get (0, 0) && xo.get (7, 4));

    // Export: the scheduler plays every active row, so the file has the notes of the rows past the 14th.
    Pattern tekno;
    notemap::apply (tekno, kit ("Tekno").rows);
    tekno.set (17, 0, true);  // Crash, the 18th row: note 53
    tekno.set (11, 4, true);  // Conga L: note 47
    const auto rendered = offline::render (tekno, offline::Options {});
    int crash = 0, conga = 0;

    for (const auto& n : rendered.notes)
    {
        crash += n.note == 53 ? 1 : 0;
        conga += n.note == 47 ? 1 : 0;
    }

    CHECK (crash >= 1 && conga >= 1);
}

TEST (rowdata_inserting_and_removing_rows_moves_the_steps_and_the_drummer_locks_with_them)
{
    Pattern p;
    p.set (0, 1, true);   // BD
    p.set (5, 2, true);   // OH
    drummer::DrummerState ds;
    ds.setLocked (0, 0, true);
    ds.setLocked (0, 5, true);
    ds.setLocked (3, 13, true);

    auto layout = rows::capture (p, &ds);
    auto fresh = rows::newRow (layout);
    CHECK (fresh.id == kFirstFreeRowId && fresh.note == 52 && fresh.name.empty() && fresh.roles.empty()); // after the highest note (Ride, 51)

    // Insert at place 2: the rows from there on move down, with their locks; the new row has none.
    CHECK (rows::insertRow (layout, 2, fresh) && layout.rows.size() == 15);
    CHECK (layout.rows[2].id == kFirstFreeRowId && layout.rows[0].id == 36 && layout.rows[3].id == 37);
    CHECK (layout.drummerLocks[0] == ((1u << 0) | (1u << 6)) && layout.drummerLocks[3] == (1u << 14));

    rows::restore (p, layout, &ds);
    CHECK (p.getNumRows() == 15 && p.get (0, 1) && p.get (6, 2) && ! p.get (5, 2) && p.getRowId (2) == kFirstFreeRowId && ds.isLocked (0, 6) && ! ds.isLocked (0, 5));

    // Remove it again: back to the 14 rows, locks and steps as they were.
    auto back = rows::capture (p, &ds);
    CHECK (rows::removeRow (back, 2));
    CHECK (back.rows.size() == 14 && back.rows[5].cells[2] != cell::kDefault && back.drummerLocks[0] == ((1u << 0) | (1u << 5)) && back.drummerLocks[3] == (1u << 13));

    // The limits: 32 rows at most, one at least, an id on one row at most, a piece on one row at most.
    auto full = rows::capture (Pattern {});

    while (static_cast<int> (full.rows.size()) < kMaxRows)
        CHECK (rows::insertRow (full, static_cast<int> (full.rows.size()), rows::newRow (full)));

    CHECK (! rows::insertRow (full, 0, rows::newRow (full)) && full.rows.size() == 32);
    auto single = rows::capture (Pattern {});
    single.rows.resize (1);
    CHECK (! rows::removeRow (single, 0) && ! rows::removeRow (single, 1) && ! rows::removeRow (single, -1));

    auto dup = rows::capture (Pattern {});
    auto same = rows::newRow (dup);
    same.id = 36;
    CHECK (! rows::insertRow (dup, 0, same) && dup.rows.size() == 14);

    auto taken = rows::newRow (dup);
    taken.roles = kKick;
    CHECK (rows::insertRow (dup, 0, taken) && dup.rows[0].roles == kKick && dup.rows[1].roles.empty()); // the piece moved to the new row
}

TEST (rowdata_the_name_icon_and_piece_of_rows_undo_as_one_edit_and_a_moved_piece_comes_back)
{
    Pattern p;
    undo::UndoStack stack;

    const auto before = std::vector<undo::RowInfo> { undo::rowInfoOf (p, 3), undo::rowInfoOf (p, 0) };
    p.setRole (3, kKick); // the kick moves from row 0 to row 3
    p.setRowName (3, "Thump");
    p.setRowIcon (3, IconId::ride);
    const auto after = std::vector<undo::RowInfo> { undo::rowInfoOf (p, 3), undo::rowInfoOf (p, 0) };
    CHECK (p.getRole (0) == Pattern::kNoRole && p.getRowOfRole (kKick) == 3);
    CHECK (stack.push (undo::rowInfoEdit (before, after)));

    undo::apply (p, *stack.undo(), true);
    CHECK (p.getRole (3) == static_cast<int> (style::roleOfRow (3)) && p.getRole (0) == kKick && p.getRowName (3) == "CP" && p.getRowIcon (3) == IconId::clap);
    undo::apply (p, *stack.redo(), false);
    CHECK (p.getRole (3) == kKick && p.getRole (0) == Pattern::kNoRole && p.getRowName (3) == "Thump" && p.getRowIcon (3) == IconId::ride);
    CHECK (! undo::changesRows (*stack.undo())); // a name is not a change of which rows exist
}
