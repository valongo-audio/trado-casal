#include "check.h"
#include "song_fixture.h"

#include "Clip.h"
#include "DrummerWrite.h"
#include "NoteMaps.h"
#include "PatternState.h"
#include "SongIo.h"
#include "Rows.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"
#include "Undo.h"

#include <memory>
#include <string>

// Time offset: the signed offset in ms of a step (cell bits 25-31, two's complement, -63..63) and of a track (common to every part),
// its saved state and its edit logic. The engine does not read it in this story.

using namespace trado;

namespace
{
juce::String stateText (const Pattern& p)
{
    juce::MemoryBlock block;
    state::write (p, block);
    return block.toString();
}

bool readText (Pattern& p, const juce::String& text) { return state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())); }

juce::String rowState (const juce::String& attributes)
{
    return "<TRADO version=\"" + juce::String (state::kVersion) + "\"><ROW id=\"36\" note=\"36\" steps=\"1\" " + attributes + "/></TRADO>";
}

juce::String songText (const juce::String& rowAttributes)
{
    return "{ \"schema\": 1, \"type\": \"song\", \"name\": \"T\", \"parts\": [ { \"length\": 16, \"rows\": [ { \"instrument\": \"kick\", \"steps\": \"1\", " + rowAttributes + " } ] } ] }";
}

drummer::DrumPlan kickPlan (bool on)
{
    drummer::DrumPlan p;
    p.length = 16;

    for (int s = 0; s < 16; ++s)
    {
        auto& c = p.rows[0][static_cast<std::size_t> (s)];
        c.on = on;
        c.velocity = on ? 90 : 0;
    }

    return p;
}

const notemap::Factory& kit (const std::string& name)
{
    for (const auto& m : notemap::factoryMaps())
        if (m.name == name)
            return m;

    static const notemap::Factory none;
    return none;
}
} // namespace

TEST (offset_encodes_every_value_from_minus_63_to_63_in_bits_25_to_31)
{
    CHECK (cell::kOffsetMask == (0x7fu << 25) && cell::kOffsetShift == 25);
    CHECK (nudge::kMinMs == -63 && nudge::kMaxMs == 63 && nudge::kDefaultMs == 0);

    for (int ms = -63; ms <= 63; ++ms)
    {
        const auto bits = cell::packOffset (ms);
        CHECK ((bits & ~cell::kOffsetMask) == 0 && cell::offsetOf (bits) == ms);
        CHECK (cell::offsetOf (cell::kDefault | bits) == ms);
    }

    CHECK (cell::packOffset (0) == 0 && cell::packOffset (-1) == cell::kOffsetMask && cell::packOffset (1) == (1u << 25));
    CHECK (cell::offsetOf (cell::kDefault) == 0 && cell::offsetOf (0xffffffffu) == -1);

    // -64 is not valid: the validator refuses it, the setter refuses it, and a stray -64 pattern in a stored cell reads as -63.
    CHECK (nudge::isValidMs (-63) && nudge::isValidMs (63) && nudge::isValidMs (0) && ! nudge::isValidMs (-64) && ! nudge::isValidMs (64));
    CHECK (cell::offsetOf (64u << 25) == -63);
}

TEST (offset_defaults_to_zero_and_leaves_the_default_cell_untouched)
{
    Pattern p;
    CHECK (cell::kDefault == cell::pack (false, cell::kDefaultVelocity, cell::kDefaultChance, cell::kDefaultRepeat) && (cell::kDefault & cell::kOffsetMask) == 0);

    for (int v = 0; v < kMaxRows; ++v)
    {
        CHECK (p.getTrackOffset (v) == 0);

        for (int s : { 0, 17, 63 })
            CHECK (p.getStepOffset (v, s) == 0 && p.getRaw (v, s) == cell::kDefault && p.getCell (v, s).offsetMs == 0);
    }

    CHECK (cell::pack (true, 127, 100, 4) == (cell::pack (true, 127, 100, 4) & ~cell::kOffsetMask)); // pack() never writes the offset bits
}

TEST (offset_of_a_step_keeps_every_other_bit_and_the_other_setters_keep_it)
{
    Pattern p;
    p.set (2, 5, true);
    p.setVelocity (2, 5, 77);
    p.setChance (2, 5, 40);
    p.setRepeat (2, 5, 3);
    p.setAccent (2, 5, true);
    p.setCondition (2, 5, condition::k2of4);
    p.setFlam (2, 5, true);
    p.setCellLocked (2, 5, true);
    const auto before = p.getRaw (2, 5);

    CHECK (p.setStepOffset (2, 5, -25));
    CHECK (p.getStepOffset (2, 5) == -25 && (p.getRaw (2, 5) & ~cell::kOffsetMask) == before && p.getCell (2, 5).offsetMs == -25);

    const auto c = p.getCell (2, 5);
    CHECK (c.on && c.velocity == 77 && c.chance == 40 && c.repeat == 3 && c.accent && c.condition == condition::k2of4 && c.flam && p.getCellLocked (2, 5));

    // The other setters keep the offset.
    p.setVelocity (2, 5, 10);
    p.setChance (2, 5, 0);
    p.setRepeat (2, 5, 1);
    p.setAccent (2, 5, false);
    p.setCondition (2, 5, condition::kAlways);
    p.setFlam (2, 5, false);
    p.setCellLocked (2, 5, false);
    p.set (2, 5, false);
    CHECK (p.setCell (2, 5, { true, 64, 50, 2 }));
    CHECK (p.getStepOffset (2, 5) == -25 && p.get (2, 5) && p.getVelocity (2, 5) == 64);

    // It also works on an off cell, and the whole range is accepted.
    CHECK (! p.get (3, 0) && p.setStepOffset (3, 0, 63) && p.getStepOffset (3, 0) == 63 && ! p.get (3, 0) && p.getVelocity (3, 0) == cell::kDefaultVelocity);
    CHECK (p.setStepOffset (3, 0, -63) && p.getStepOffset (3, 0) == -63 && p.setStepOffset (3, 0, 0) && p.getRaw (3, 0) == cell::kDefault);

    // Invalid values, steps, rows and slots change nothing.
    const auto raw = p.getRaw (2, 5);
    CHECK (! p.setStepOffset (2, 5, 64) && ! p.setStepOffset (2, 5, -64) && ! p.setStepOffset (2, 5, 1000) && p.getRaw (2, 5) == raw);
    CHECK (! p.setStepOffset (-1, 5, 3) && ! p.setStepOffset (kMaxRows, 5, 3) && ! p.setStepOffset (2, -1, 3) && ! p.setStepOffset (2, kMaxSteps, 3));
    CHECK (! p.setStepOffsetAt (kNumPatterns, 2, 5, 3) && ! p.setStepOffsetAt (-1, 2, 5, 3));
    CHECK (p.getStepOffset (-1, 0) == 0 && p.getStepOffset (0, kMaxSteps) == 0 && p.getStepOffsetAt (kNumPatterns, 2, 5) == 0);
}

TEST (offset_of_a_step_belongs_to_its_part)
{
    Pattern p;
    CHECK (p.setStepOffsetAt (0, 1, 4, 12) && p.setStepOffsetAt (7, 1, 4, -30));
    CHECK (p.getStepOffsetAt (0, 1, 4) == 12 && p.getStepOffsetAt (7, 1, 4) == -30 && p.getStepOffsetAt (3, 1, 4) == 0);

    p.setSelectedPattern (7);
    CHECK (p.getStepOffset (1, 4) == -30 && p.setStepOffset (1, 4, 5) && p.getStepOffsetAt (0, 1, 4) == 12 && p.getCellAt (7, 1, 4).offsetMs == 5);

    p.copyPattern (7, 8); // copying a part copies its offsets with the cells
    CHECK (p.getStepOffsetAt (8, 1, 4) == 5);
    p.clearPattern (7);
    CHECK (p.getStepOffsetAt (7, 1, 4) == 0 && p.getRawAt (7, 1, 4) == cell::kDefault && p.getStepOffsetAt (0, 1, 4) == 12);
}

TEST (offset_of_a_track_is_common_to_the_parts_and_validated)
{
    Pattern p;
    CHECK (p.setTrackOffset (4, -20) && p.getTrackOffset (4) == -20 && p.getTrackOffset (3) == 0 && p.getTrackOffset (5) == 0);

    for (int slot : { 0, 5, 31 })
    {
        p.setSelectedPattern (slot);
        CHECK (p.getTrackOffset (4) == -20);
    }

    for (const int ms : { -63, -1, 0, 1, 63 })
        CHECK (p.setTrackOffset (2, ms) && p.getTrackOffset (2) == ms);

    p.setTrackOffset (2, 30);

    for (const int ms : { -64, 64, 127, -1000 })
        CHECK (! p.setTrackOffset (2, ms) && p.getTrackOffset (2) == 30);

    CHECK (! p.setTrackOffset (-1, 5) && ! p.setTrackOffset (kMaxRows, 5) && p.getTrackOffset (-1) == 0 && p.getTrackOffset (kMaxRows) == 0);
    CHECK (p.setTrackOffset (kMaxRows - 1, 7) && p.getTrackOffset (kMaxRows - 1) == 7);

    // It is independent of the offset of the steps.
    p.setStepOffset (4, 0, 10);
    CHECK (p.getTrackOffset (4) == -20 && p.getStepOffset (4, 0) == 10);
}

TEST (offset_project_state_round_trips_and_zero_is_not_written)
{
    Pattern a;
    a.set (0, 0, true);
    a.setStepOffset (0, 0, -63);
    a.setStepOffset (0, 3, 17);         // an off step
    a.setStepOffsetAt (5, 2, 9, 63);    // another part, another row
    a.setStepOffsetAt (31, 13, 63, -1); // the last cell of the last row of the last part
    a.setTrackOffset (0, -40);
    a.setTrackOffset (6, 63);
    a.setTrackOffset (13, -63);
    const auto text = stateText (a);
    CHECK (text.startsWith ("<TRADO version=\"3\""));

    Pattern b;
    b.setStepOffset (9, 9, 20); // must be cleared by the load
    b.setTrackOffset (1, 11);
    CHECK (readText (b, text));
    CHECK (b.getStepOffset (0, 0) == -63 && b.getStepOffset (0, 3) == 17 && b.getStepOffsetAt (5, 2, 9) == 63 && b.getStepOffsetAt (31, 13, 63) == -1);
    CHECK (b.getStepOffset (9, 9) == 0 && b.getTrackOffset (1) == 0);
    CHECK (b.getTrackOffset (0) == -40 && b.getTrackOffset (6) == 63 && b.getTrackOffset (13) == -63);

    for (int slot = 0; slot < kNumPatterns; ++slot)
        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                CHECK (b.getRawAt (slot, v, s) == a.getRawAt (slot, v, s));

    // Only the three tracks with an offset carry "offset"; only the rows of part 1 that have a step offset carry "ofs".
    const auto xml = juce::parseXML (text);
    int tracks = 0, rowsWithSteps = 0;

    for (auto* row : xml->getChildWithTagNameIterator ("ROW"))
    {
        tracks += row->hasAttribute ("offset") ? 1 : 0;
        rowsWithSteps += row->hasAttribute ("ofs") ? 1 : 0;
    }

    CHECK (tracks == 3 && rowsWithSteps == 1);

    // A pattern that never used it does not write either attribute.
    Pattern plain;
    CHECK (! stateText (plain).contains ("ofs=") && ! stateText (plain).contains ("offset="));
}

TEST (offset_state_rejects_invalid_values_and_leaves_everything_untouched)
{
    const char* bad[] = { "offset=\"64\"",  "offset=\"-64\"", "offset=\"200\"", "offset=\"abc\"", "offset=\"\"",    "offset=\"+5\"",    "offset=\"5.5\"", "offset=\"--5\"",
                          "offset=\"-\"",  "offset=\"1 2\"", "ofs=\"64\"",     "ofs=\"-64\"",    "ofs=\"x\"",       "ofs=\"0 +3\"",     "ofs=\"0 - 3\"",  "ofs=\"1.5\"",
                          "ofs=\"0 0 99\"", "ofs=\"-\"",     "ofs=\"0 -64\"" };

    for (const char* attributes : bad)
    {
        Pattern p;
        p.set (1, 1, true);
        p.setStepOffset (1, 1, 7);
        p.setTrackOffset (1, 9);
        const auto before = stateText (p);
        CHECK (! readText (p, rowState (attributes)));
        CHECK (stateText (p) == before && p.getStepOffset (1, 1) == 7 && p.getTrackOffset (1) == 9);
    }

    // Valid ones: the whole range, short lists leave the rest at 0, spaces repeated.
    Pattern p;
    CHECK (readText (p, rowState ("offset=\"-63\" ofs=\"63  -63 0 5\"")));
    CHECK (p.getTrackOffset (0) == -63 && p.getStepOffset (0, 0) == 63 && p.getStepOffset (0, 1) == -63 && p.getStepOffset (0, 2) == 0 && p.getStepOffset (0, 3) == 5
           && p.getStepOffset (0, 4) == 0);

    CHECK (readText (p, rowState ("")) && p.getTrackOffset (0) == 0 && p.getStepOffset (0, 0) == 0); // absent = 0
    CHECK (readText (p, rowState ("offset=\"0\" ofs=\"\"")) && p.getStepOffset (0, 0) == 0); // an empty list: all 0

    // A bad offset in another part rejects the state too.
    Pattern q;
    q.setStepOffset (0, 0, 3);
    CHECK (! readText (q, "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\"/><PATTERN slot=\"1\" numSteps=\"16\"><ROW id=\"36\" ofs=\"0 64\"/></PATTERN></TRADO>")
           && q.getStepOffset (0, 0) == 3);
    CHECK (readText (q, "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\"/><PATTERN slot=\"1\" numSteps=\"16\"><ROW id=\"36\" ofs=\"0 -9\"/></PATTERN></TRADO>")
           && q.getStepOffsetAt (1, 0, 1) == -9);
}

TEST (offset_previous_versions_are_rejected_without_migration)
{
    Pattern p;
    p.setTrackOffset (0, 5);
    CHECK (! readText (p, "<TRADO version=\"9\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>") && p.getTrackOffset (0) == 5);
    CHECK (state::kVersion == 3 && state::kKitVersion == 1);
}

TEST (offset_song_round_trips_whole_and_by_part)
{
    Pattern a;
    a.setNumParts (3);
    a.setStepOffsetAt (0, 0, 0, -12);
    a.setStepOffsetAt (2, 1, 15, 44);
    a.setTrackOffset (0, 30); // the track offset changes the notes: it travels with the song, in the instruments
    drummer::DrummerState ds;
    juce::MemoryBlock song;
    songio::writeSong (a, ds, song);
    CHECK (song.toString().contains ("\"schema\": 1") && song.toString().contains ("\"ofs\": \""));

    Pattern b;
    b.setTrackOffset (0, -5);
    b.setStepOffsetAt (1, 1, 1, 9); // a part of the song that has none: emptied
    CHECK (songio::readSong (b, ds, song.getData(), static_cast<int> (song.getSize())));
    CHECK (b.getStepOffsetAt (0, 0, 0) == -12 && b.getStepOffsetAt (2, 1, 15) == 44 && b.getStepOffsetAt (1, 1, 1) == 0 && b.getTrackOffset (0) == 30); // a whole song sets the offset of the track
    CHECK (songio::songParts (song.getData(), static_cast<int> (song.getSize())) == 3);

    // One part as a song and back into another part.
    juce::MemoryBlock one;
    songio::writePartSong (a, ds, 2, one);
    Pattern c;
    c.setNumParts (4);
    CHECK (songio::readSongIntoPart (c, ds, 3, one.getData(), static_cast<int> (one.getSize())) && c.getStepOffsetAt (3, 1, 15) == 44 && c.getStepOffsetAt (0, 0, 0) == 0);

    // Invalid values reject the song and change nothing.
    for (const char* attributes : { "\"ofs\": \"64\"", "\"ofs\": \"-64\"", "\"ofs\": \"a\"", "\"ofs\": \"0 +1\"" })
    {
        Pattern d;
        d.setStepOffset (0, 0, 6);
        const auto text = songText (attributes).toStdString();
        CHECK (! songio::readSong (d, ds, text.data(), static_cast<int> (text.size())) && d.getStepOffset (0, 0) == 6);
        CHECK (songio::songParts (text.data(), static_cast<int> (text.size())) == 0);
    }

    const auto good = songText ("\"ofs\": \"-63 63\"").toStdString();
    Pattern e;
    CHECK (songio::readSong (e, ds, good.data(), static_cast<int> (good.size())) && e.getStepOffset (0, 0) == -63 && e.getStepOffset (0, 1) == 63);

    // The XML song of before D94 is refused.
    const std::string old = "<TRADOSONG version=\"8\" parts=\"1\"><PART numSteps=\"16\"><ROW id=\"36\" steps=\"1\"/></PART></TRADOSONG>";
    CHECK (! songio::readSong (b, ds, old.data(), static_cast<int> (old.size())));
}

TEST (offset_a_saved_song_carries_it_in_its_rows)
{
    Pattern p;
    drummer::DrummerState ds;
    p.set (0, 0, true);
    p.setStepOffset (0, 0, 20);
    p.setStepOffset (1, 4, -3); // an off step with only an offset: the row is not empty
    const auto t = songfile::songFromPattern (p, ds, "T");

    const songfile::RowCells* first = nullptr;
    const songfile::RowCells* second = nullptr;

    for (const auto& r : *t.parts[0].rows)
    {
        first = r.instrument == songfile::instrumentKeyOf (p, 0) ? &r : first;
        second = r.instrument == songfile::instrumentKeyOf (p, 1) ? &r : second;
    }

    CHECK (first != nullptr && second != nullptr);
    CHECK (first != nullptr && cell::offsetOf (first->raw[0]) == 20);
    CHECK (second != nullptr && cell::offsetOf (second->raw[4]) == -3);

    // ... and it reads back from the text of the file.
    const auto back = songfile::parseAndValidate (testsong::withFactoryStyles (songfile::writeSong (t)));
    CHECK (back.parsed && back.report.numErrors() == 0);
    CHECK (back.value.parts[0].rows->front().raw[0] == first->raw[0]);
}

TEST (offset_undo_and_redo_of_a_track_offset)
{
    using namespace undo;
    Pattern p;
    Snapshot snap;
    capture (p, snap);

    p.setTrackOffset (4, -17);
    p.setSwing (70); // a groove setting: not part of undo
    const auto edit = diff (snap, p);
    CHECK (edit.size() == 1 && edit[0].kind == Kind::offset && edit[0].voice == 4 && cellRows (edit) == 0);
    CHECK (static_cast<std::int32_t> (edit[0].before) == 0 && static_cast<std::int32_t> (edit[0].after) == -17);

    apply (p, edit, true);
    CHECK (p.getTrackOffset (4) == 0 && p.getSwing() == 70);
    apply (p, edit, false);
    CHECK (p.getTrackOffset (4) == -17);

    UndoStack stack;
    capture (p, snap);
    p.setTrackOffset (4, 63);
    p.setTrackOffset (9, -63);
    CHECK (stack.push (diff (snap, p)));
    apply (p, *stack.undo(), true);
    CHECK (p.getTrackOffset (4) == -17 && p.getTrackOffset (9) == 0);
    apply (p, *stack.redo(), false);
    CHECK (p.getTrackOffset (4) == 63 && p.getTrackOffset (9) == -63);
}

TEST (offset_undo_and_redo_of_a_step_offset_through_the_cell_bits)
{
    using namespace undo;
    Pattern p;
    p.set (2, 3, true);
    Snapshot snap;
    capture (p, snap);

    p.setStepOffset (2, 3, -45);
    p.setStepOffset (2, 9, 10); // an off step
    const auto edit = diff (snap, p);
    CHECK (edit.size() == 2 && edit[0].kind == Kind::cell && edit[1].kind == Kind::cell && cellRows (edit) == (1u << 2));

    apply (p, edit, true);
    CHECK (p.getStepOffset (2, 3) == 0 && p.getStepOffset (2, 9) == 0 && p.getRaw (2, 9) == cell::kDefault && p.get (2, 3));
    apply (p, edit, false);
    CHECK (p.getStepOffset (2, 3) == -45 && p.getStepOffset (2, 9) == 10);

    // Another part: the edit goes where it was made.
    Snapshot other;
    capture (p, 6, other);
    p.setStepOffsetAt (6, 0, 0, 21);
    const auto e2 = diff (other, p, 6);
    CHECK (e2.size() == 1);
    apply (p, 6, e2, true);
    CHECK (p.getStepOffsetAt (6, 0, 0) == 0 && p.getStepOffset (2, 3) == -45);
}

TEST (offset_rows_carry_the_track_offset_through_the_layout_operations)
{
    Pattern p;
    p.setTrackOffset (0, 25);
    p.setTrackOffset (2, -40);
    p.setStepOffsetAt (3, 2, 5, 11);

    auto layout = rows::capture (p);
    CHECK (layout.rows[0].offset == 25 && layout.rows[2].offset == -40 && layout.rows[1].offset == 0);

    // restore() puts them back, and a layout that differs only by an offset is a different layout.
    auto changed = layout;
    changed.rows[1].offset = 3;
    CHECK (! (changed == layout));
    p.setTrackOffset (0, 0);
    p.setTrackOffset (2, 0);
    rows::restore (p, layout);
    CHECK (p.getTrackOffset (0) == 25 && p.getTrackOffset (2) == -40 && p.getStepOffsetAt (3, 2, 5) == 11);

    // Insert and delete move the offset with its row.
    auto moved = layout;
    CHECK (rows::insertRow (moved, 1, rows::newRow (moved)));
    CHECK (moved.rows[1].offset == 0 && moved.rows[0].offset == 25 && moved.rows[3].offset == -40);
    CHECK (rows::removeRow (moved, 0));
    CHECK (moved.rows[2].offset == -40);
    rows::restore (p, moved);
    CHECK (p.getTrackOffset (2) == -40 && p.getTrackOffset (0) == 0 && p.getNumRows() == static_cast<int> (moved.rows.size()));

    // Undo of a change of rows brings them back.
    Pattern q;
    q.setTrackOffset (0, 25);
    const auto before = rows::capture (q);
    q.setTrackOffset (0, 0);
    auto after = before;
    after.rows[0].offset = 0;
    const auto edit = undo::rowsEdit (before, after);
    undo::apply (q, edit, true);
    CHECK (q.getTrackOffset (0) == 25);
    undo::apply (q, edit, false);
    CHECK (q.getTrackOffset (0) == 0);

    // Applying a note map keeps the settings (the offset included) of the rows that stay.
    Pattern r;
    r.setTrackOffset (0, 33); // the kick
    r.setStepOffset (0, 2, -8);
    notemap::apply (r, kit ("Tekno").rows);
    int found = -1;

    for (int v = 0; v < r.getNumRows(); ++v)
        if (r.getTrackOffset (v) == 33)
            found = v;

    CHECK (found >= 0 && r.getRole (found) == static_cast<int> (style::Role::kick) && r.getStepOffset (found, 2) == -8);
}

TEST (offset_a_clean_rewrite_clears_it_like_the_flam_and_a_locked_cell_keeps_it)
{
    Pattern p;
    p.set (0, 2, true);
    p.setFlam (0, 2, true);
    p.setStepOffset (0, 2, 14);
    p.setStepOffset (0, 6, -9); // an off step
    p.set (0, 4, true);
    p.setStepOffset (0, 4, 30);
    p.setCellLocked (0, 4, true); // a hit made by hand
    p.setTrackOffset (0, 12);

    // The Drummer writes the cell from scratch (no flam, no accent...): the offset goes with the flam; the locked cell is untouched.
    drummer::writePlan (p, kickPlan (true));
    CHECK (p.get (0, 2) && ! p.getFlam (0, 2) && p.getStepOffset (0, 2) == 0 && p.getStepOffset (0, 6) == 0);
    CHECK (p.getStepOffset (0, 4) == 30 && p.getCellLocked (0, 4) && p.getTrackOffset (0) == 12); // the track's offset is not a cell

    drummer::writePlan (p, kickPlan (false));
    CHECK (! p.get (0, 2) && p.getRaw (0, 2) == cell::kDefault && p.getStepOffset (0, 4) == 30 && p.getTrackOffset (0) == 12);

    // Clear (range and whole track) resets the cell: offset included.
    Pattern q;
    q.setStepOffset (1, 1, 5);
    q.setStepOffset (1, 8, 6);
    q.setTrackOffset (1, -2);
    clip::clear (q, 1, { 0, 3 });
    CHECK (q.getStepOffset (1, 1) == 0 && q.getStepOffset (1, 8) == 6);
    clip::clearTrack (q, 1);
    CHECK (q.getStepOffset (1, 8) == 0 && q.getTrackOffset (1) == -2);

    // Paste writes on / velocity / chance / repeat only: the destination keeps its offset, the clip carries none.
    Pattern r;
    r.set (2, 0, true);
    r.setStepOffset (2, 0, 22);
    r.setStepOffset (2, 4, -11);
    const auto clipped = clip::capture (r, 2, { 0, 0 });
    clip::paste (r, 2, 4, clipped);
    CHECK (r.get (2, 4) && r.getStepOffset (2, 4) == -11 && r.getStepOffset (2, 0) == 22);

    // Clearing a part empties its offsets; the track offsets stay.
    r.setTrackOffset (2, 7);
    r.clear();
    CHECK (r.getStepOffset (2, 0) == 0 && r.getTrackOffset (2) == 7);
}
