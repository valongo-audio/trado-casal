#include "check.h"

#include "Pattern.h"
#include "PatternState.h"
#include "SongIo.h"

#include <string>

// Patterns A/B/C/D: the cells and the length belong to the pattern, everything else is shared.

using namespace trado;

TEST (patterns_start_empty_with_16_steps_and_A_selected)
{
    Pattern p;
    CHECK (p.getSelectedPattern() == 0 && p.getSwitchMode() == patswitch::kBar);

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        CHECK (p.getNumStepsAt (slot) == 16 && p.getPatternName (slot).empty());

        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                CHECK (p.getRawAt (slot, v, s) == cell::kDefault);
    }
}

TEST (patterns_the_plain_accessors_work_on_the_selected_pattern)
{
    Pattern p;
    p.set (2, 3, true);
    p.setVelocity (2, 3, 77);
    CHECK (p.getRawAt (0, 2, 3) != cell::kDefault && p.getRawAt (1, 2, 3) == cell::kDefault);

    CHECK (p.setSelectedPattern (2));
    CHECK (! p.get (2, 3) && p.getVelocity (2, 3) == cell::kDefaultVelocity); // C is empty
    p.set (2, 4, true);
    p.setCondition (2, 4, condition::k2of4);
    p.setAccent (2, 4, true);
    p.setFlam (2, 4, true);
    CHECK (p.getRawAt (2, 2, 4) != cell::kDefault && p.getCell (2, 4).on && p.getCell (2, 4).condition == condition::k2of4);
    CHECK (p.getCellAt (2, 2, 4).accent && p.getCellAt (2, 2, 4).flam && ! p.getCellAt (0, 2, 4).on);

    p.setSelectedPattern (0);
    CHECK (p.get (2, 3) && p.getVelocity (2, 3) == 77 && ! p.get (2, 4));
}

TEST (patterns_invalid_slots_are_rejected_and_read_as_empty)
{
    Pattern p;
    CHECK (! p.setSelectedPattern (-1) && ! p.setSelectedPattern (kNumPatterns) && p.getSelectedPattern() == 0);
    p.setRawAt (kNumPatterns, 0, 0, 0xffffffffu);
    p.setRawAt (-1, 0, 0, 0xffffffffu);
    CHECK (p.getRawAt (kNumPatterns, 0, 0) == cell::kDefault && p.getRawAt (-1, 0, 0) == cell::kDefault && p.getRawAt (0, 0, 0) == cell::kDefault);
    CHECK (! p.setNumStepsAt (kNumPatterns, 32) && ! p.setNumStepsAt (0, 65) && p.getNumStepsAt (0) == 16);
    CHECK (p.getNumStepsAt (kNumPatterns + 5) == kDefaultSteps && ! p.getCellAt (-3, 0, 0).on);
    CHECK (! p.setSwitchMode (3) && ! p.setSwitchMode (-1) && p.getSwitchMode() == patswitch::kBar);
    p.copyPattern (0, 7);
    p.copyPattern (-2, 1);
    p.clearPattern (12);
}

TEST (patterns_each_pattern_has_its_own_length)
{
    Pattern p;
    CHECK (p.setNumStepsAt (1, 32) && p.setNumStepsAt (3, 64));
    CHECK (p.getNumStepsAt (0) == 16 && p.getNumStepsAt (1) == 32 && p.getNumStepsAt (2) == 16 && p.getNumStepsAt (3) == 64);
    p.setSelectedPattern (1);
    CHECK (p.getNumSteps() == 32 && p.getEffectiveLength (0) == 32 && p.getGridSteps() == 32);
    CHECK (p.setNumSteps (64) && p.getNumStepsAt (1) == 64 && p.getNumStepsAt (0) == 16);
    p.setTrackLength (5, 7); // a track length is the track's, in every pattern
    CHECK (p.getEffectiveLengthAt (0, 5) == 7 && p.getEffectiveLengthAt (3, 5) == 7 && p.getEffectiveLengthAt (0, 4) == 16 && p.getEffectiveLengthAt (3, 4) == 64);
}

TEST (patterns_track_settings_are_shared_by_the_four)
{
    Pattern p;
    p.setNote (1, 60);
    p.setMute (2, true);
    p.setTrackRate (3, 1);
    p.setDirection (4, direction::kBackward);
    p.setRotation (5, 3);
    p.setLevel (6, 80);
    p.setSwing (60); // the groove is the part's: part 3 keeps its own
    p.setSelectedPattern (3);
    CHECK (p.getNote (1) == 60 && p.getMute (2) && p.getTrackRate (3) == 1 && p.getDirection (4) == direction::kBackward);
    CHECK (p.getRotation (5) == 3 && p.getLevel (6) == 80 && p.getSwing() == groove::kDefaultSwing && p.getSwingAt (0) == 60);
}

TEST (patterns_copy_takes_cells_and_length_but_keeps_the_target_name)
{
    Pattern p;
    p.set (0, 0, true);
    p.setVelocity (0, 0, 50);
    p.setAccent (0, 0, true);
    p.set (13, 63, true);
    p.setNumSteps (32);
    p.setPatternName (0, "Intro");
    p.setPatternName (1, "Verse");
    p.setSelectedPattern (1);
    p.set (7, 7, true); // will be overwritten
    p.setSelectedPattern (0);

    p.copyPattern (0, 1);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getRawAt (1, v, s) == p.getRawAt (0, v, s));

    CHECK (p.getNumStepsAt (1) == 32 && p.getPatternName (1) == "Verse" && p.getPatternName (0) == "Intro");
    CHECK (p.getRawAt (2, 0, 0) == cell::kDefault); // others untouched

    // The copy is independent.
    p.set (0, 0, false);
    CHECK (p.getCellAt (1, 0, 0).on);
    p.copyPattern (0, 0); // no-op
    CHECK (! p.get (0, 0));
}

TEST (patterns_clear_empties_only_the_selected_one_and_keeps_its_length)
{
    Pattern p;
    p.set (1, 1, true);
    p.setSelectedPattern (2);
    p.set (1, 1, true);
    p.setNumSteps (64);
    p.clear();
    CHECK (! p.get (1, 1) && p.getNumSteps() == 64);
    p.setSelectedPattern (0);
    CHECK (p.get (1, 1));
    p.clearPattern (0);
    CHECK (! p.get (1, 1));
}

TEST (patterns_names_are_trimmed_cleaned_and_cut_on_a_character_boundary)
{
    Pattern p;
    p.setPatternName (0, "Line\nbreak\t");
    CHECK (p.getPatternName (0) == "Linebreak");
    p.setPatternName (1, std::string (100, 'x'));
    CHECK (p.getPatternName (1).size() == kMaxPatternNameBytes);

    std::string accents; // 2-byte characters: 23 bytes would split one, so the cut falls back one byte
    for (int i = 0; i < 20; ++i)
        accents += "\xc3\xa9";

    p.setPatternName (2, accents);
    CHECK (p.getPatternName (2).size() == kMaxPatternNameBytes);
    p.setPatternName (2, accents + "\xc3\xa9");
    CHECK (p.getPatternName (2).size() % 2 == 0);

    std::string odd = "a" + accents; // 'a' shifts the boundary: the cut must not leave half a character
    p.setPatternName (3, odd);
    CHECK (p.getPatternName (3).size() == 23 && p.getPatternName (3).size() % 2 == 1); // "a" + whole characters

    p.setPatternName (kNumPatterns + 5, "ignored");
    CHECK (p.getPatternName (kNumPatterns + 5).empty());
}

TEST (patterns_switch_mode_is_stored)
{
    Pattern p;
    CHECK (p.setSwitchMode (patswitch::kPatternEnd) && p.getSwitchMode() == patswitch::kPatternEnd);
    CHECK (p.setSwitchMode (patswitch::kImmediate) && p.getSwitchMode() == patswitch::kImmediate);
}

// --- State (format version 2, optional PATTERN elements) -------------------------------------------------------

namespace
{
std::string toText (const Pattern& p)
{
    juce::MemoryBlock block;
    state::write (p, block);
    return std::string (static_cast<const char*> (block.getData()), block.getSize());
}

bool load (Pattern& p, const std::string& text) { return state::read (p, text.data(), static_cast<int> (text.size())); }

bool sameSlot (const Pattern& a, const Pattern& b, int slot)
{
    if (a.getNumStepsAt (slot) != b.getNumStepsAt (slot) || a.getPatternName (slot) != b.getPatternName (slot))
        return false;

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            if (a.getRawAt (slot, v, s) != b.getRawAt (slot, v, s))
                return false;

    return true;
}

/** Four different patterns: every cell field is exercised, lengths and names differ. */
void fillFour (Pattern& p) // the first four parts, each different
{
    for (int slot = 0; slot < 4; ++slot)
    {
        p.setSelectedPattern (slot);
        p.setNumSteps (slot == 1 ? 32 : slot == 3 ? 64 : 16);
        p.set (slot, slot * 3 + 1, true);
        p.setVelocity (slot, slot * 3 + 1, 20 + slot);
        p.setChance (slot, slot * 3 + 1, 90 - slot);
        p.setRepeat (slot, slot * 3 + 1, 1 + slot);
        p.setAccent (slot, slot * 3 + 1, slot % 2 == 1);
        p.setFlam (slot, slot * 3 + 1, slot >= 2);
        p.setCondition (slot, slot * 3 + 1, condition::kNotFirst);
        p.set (13, 63 - slot, true);
        p.setPatternName (slot, std::string ("Pat ") + static_cast<char> ('A' + slot));
    }
}
} // namespace

TEST (state_four_patterns_round_trip_with_selection_and_switch_mode)
{
    Pattern a;
    fillFour (a);
    a.setSelectedPattern (2);
    a.setSwitchMode (patswitch::kImmediate);
    a.setNote (3, 70); // shared settings still travel

    Pattern b;
    CHECK (load (b, toText (a)));

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (sameSlot (a, b, slot));

    CHECK (b.getSelectedPattern() == 2 && b.getSwitchMode() == patswitch::kImmediate && b.getNote (3) == 70);
    CHECK (b.getNumStepsAt (1) == 32 && b.getNumStepsAt (3) == 64 && b.getPatternName (3) == "Pat D");
    CHECK (toText (b) == toText (a)); // stable
}

TEST (state_parts_of_any_length_round_trip)
{
    // a part of 12 steps (3/4 or 6/8 at 1/16), 20 (5/4), 7 (7/8 at 1/8) and 1 keeps its length and its cells.
    Pattern a;
    const int lengths[] = { 12, 20, 7, 1 };

    for (int slot = 0; slot < 4; ++slot)
    {
        a.setNumStepsAt (slot, lengths[slot]);
        a.setSelectedPattern (slot);
        a.set (0, lengths[slot] - 1, true);
    }

    Pattern b;
    CHECK (load (b, toText (a)));

    for (int slot = 0; slot < 4; ++slot)
        CHECK (b.getNumStepsAt (slot) == lengths[slot] && sameSlot (a, b, slot));

    CHECK (toText (b) == toText (a));
}

TEST (state_old_projects_load_into_A_and_leave_the_others_empty)
{
    // Exactly what versions before F11 wrote: no PATTERN, active, switch or name.
    Pattern a;
    a.set (0, 0, true);
    a.setVelocity (0, 0, 33);
    a.setNumSteps (32);
    std::string text = toText (a);

    for (const char* gone : { " active=\"0\"", " switch=\"0\"" })
    {
        const auto at = text.find (gone);
        CHECK (at != std::string::npos);
        text.erase (at, std::string (gone).size());
    }

    CHECK (text.find ("<PATTERN") == std::string::npos && text.find ("<TRADO name=") == std::string::npos); // no extra parts, no part name

    Pattern b;
    fillFour (b);
    b.setSelectedPattern (3);
    CHECK (load (b, text));
    CHECK (b.getSelectedPattern() == 0 && b.getSwitchMode() == patswitch::kBar);
    CHECK (b.getCellAt (0, 0, 0).on && b.getCellAt (0, 0, 0).velocity == 33 && b.getNumStepsAt (0) == 32 && b.getPatternName (0).empty());

    for (int slot = 1; slot < kNumPatterns; ++slot)
    {
        CHECK (b.getNumStepsAt (slot) == 16 && b.getPatternName (slot).empty());

        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                CHECK (b.getRawAt (slot, v, s) == cell::kDefault);
    }
}

TEST (state_pristine_patterns_are_not_written)
{
    Pattern a;
    CHECK (toText (a).find ("<PATTERN") == std::string::npos);
    a.setSelectedPattern (2);
    a.set (0, 0, true);
    const auto text = toText (a);
    CHECK (text.find ("<PATTERN slot=\"2\"") != std::string::npos && text.find ("<PATTERN slot=\"1\"") == std::string::npos
           && text.find ("<PATTERN slot=\"3\"") == std::string::npos);

    a.setPatternName (3, "Only a name");
    CHECK (toText (a).find ("<PATTERN slot=\"3\"") != std::string::npos);
}

TEST (state_a_loaded_state_replaces_all_four_patterns)
{
    Pattern a;
    a.set (1, 1, true); // only A

    Pattern b;
    fillFour (b);
    CHECK (load (b, toText (a)));
    CHECK (sameSlot (a, b, 0));

    for (int slot = 1; slot < kNumPatterns; ++slot)
        CHECK (sameSlot (a, b, slot) && b.getNumStepsAt (slot) == 16 && b.getPatternName (slot).empty());
}

TEST (state_invalid_patterns_are_rejected_and_everything_stays_intact)
{
    Pattern source;
    fillFour(source);
    const auto good = toText (source);

    auto replaced = [&] (const std::string& from, const std::string& to)
    {
        auto text = good;
        const auto at = text.find (from);
        CHECK (at != std::string::npos);
        text.replace (at, from.size(), to);
        return text;
    };

    const std::string bad[] = {
        replaced ("<PATTERN slot=\"1\"", "<PATTERN slot=\"32\""),               // out of range
        replaced ("<PATTERN slot=\"1\"", "<PATTERN slot=\"0\""),                // slot 0 is the root
        replaced ("<PATTERN slot=\"1\"", "<PATTERN slot=\"2\""),                // duplicate of the next one
        replaced ("<PATTERN slot=\"1\"", "<PATTERN"),                             // no slot
        replaced ("numSteps=\"32\"", "numSteps=\"65\""),                        // PATTERN B length
        replaced ("active=\"3\"", "active=\"32\""),
        replaced ("switch=\"0\"", "switch=\"3\""),
        replaced ("active=\"3\"", "active=\"x\""),
    };

    for (const auto& text : bad)
    {
        Pattern p;
        fillFour (p);
        p.setSelectedPattern (1);
        const auto before = toText (p);
        CHECK (! load (p, text));
        CHECK (toText (p) == before); // untouched, selection included
    }

    // A bad value inside an extra pattern's cells rejects the state, too.
    auto text = good;
    const auto vel = text.find ("vel=\"", text.find ("<PATTERN slot=\"1\""));
    CHECK (vel != std::string::npos);
    text.replace (vel, 5, "vel=\"0 ");

    Pattern p;
    fillFour (p);
    const auto before = toText (p);
    CHECK (! load (p, text) && toText (p) == before);
}

TEST (state_unknown_notes_inside_extra_patterns_are_ignored)
{
    Pattern a;
    fillFour (a);
    auto text = toText (a);
    const auto at = text.find ("<ROW id=\"36\"", text.find ("<PATTERN slot=\"1\""));
    CHECK (at != std::string::npos);
    text.replace (at, 12, "<ROW id=\"9999\"");

    Pattern b;
    CHECK (load (b, text));
    CHECK (sameSlot (a, b, 0) && sameSlot (a, b, 2) && b.getRawAt (1, 0, 0) == cell::kDefault); // BD of B lost, the rest kept
    CHECK (b.getCellAt (1, 1, 4).on);
}

// --- Songs of 1 part (they took the place of the preset of one part) ------------------------------------------------------

TEST (part_song_round_trips_the_cells_and_the_length_of_one_pattern)
{
    Pattern a;
    fillFour (a);
    drummer::DrummerState da;

    juce::MemoryBlock block;
    songio::writePartSong (a, da, 3, block);
    CHECK (songio::songParts (block.getData(), static_cast<int> (block.getSize())) == 1);

    Pattern b;
    drummer::DrummerState db;
    b.setNote (2, 99);
    b.setSelectedPattern (1);
    b.setPatternName (1, "keep me");
    CHECK (songio::readSongIntoPart (b, db, 1, block.getData(), static_cast<int> (block.getSize())));

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (b.getRawAt (1, v, s) == a.getRawAt (3, v, s));

    CHECK (b.getNumStepsAt (1) == 64 && b.getPatternName (1) == "keep me" && b.getNote (2) == 99 && b.getSelectedPattern() == 1);
    CHECK (b.getRawAt (0, 3, 4) == cell::kDefault && b.getNumStepsAt (0) == 16 && b.getNumParts() == kDefaultParts); // other patterns untouched
}

TEST (part_song_carries_the_track_settings_that_change_the_notes_and_not_the_destination)
{
    Pattern a;
    a.setNote (0, 60);
    a.setMute (1, true);
    a.setTrackLength (2, 5);
    a.setTrackSwing (3, 70); // the track's own swing is a track setting; the part's groove travels with the song (D84, test_partgroove)
    drummer::DrummerState d;
    juce::MemoryBlock block;
    songio::writePartSong (a, d, 0, block);
    const std::string text (static_cast<const char*> (block.getData()), block.getSize());
    // The note, the mute and the channel are the destination and the montage: not in the song. The track length and the track swing change the notes: they are.
    CHECK (text.find ("\"out\"") == std::string::npos && text.find ("\"note\"") == std::string::npos && text.find ("mute") == std::string::npos
           && text.find ("\"tracklen\": 5") != std::string::npos && text.find ("\"swing\": 70") != std::string::npos && text.find ("\"schema\": 1") != std::string::npos);

    // A part song put into a part does not touch the settings (they are common to every part) ...
    Pattern b;
    CHECK (songio::readSongIntoPart (b, d, 0, text.data(), static_cast<int> (text.size())));
    CHECK (b.getNote (0) == 36 && ! b.getMute (1) && b.getTrackLength (2) == 0 && b.getTrackSwing (3) == groove::kFollowGlobalSwing);

    // ... a whole song loaded does apply them, on the row that carries each instrument, and leaves the note alone.
    Pattern c;
    c.setNote (0, 77);
    CHECK (songio::readSong (c, d, text.data(), static_cast<int> (text.size())));
    CHECK (c.getNote (0) == 77 && c.getTrackLength (2) == 5 && c.getTrackSwing (3) == 70 && c.getTrackSwing (0) == groove::kFollowGlobalSwing);
}

TEST (part_song_rejects_garbage_and_old_presets_and_leaves_the_pattern_untouched)
{
    Pattern a;
    a.set (0, 0, true);
    drummer::DrummerState d;
    juce::MemoryBlock block;
    songio::writePartSong (a, d, 0, block);
    const std::string good (static_cast<const char*> (block.getData()), block.getSize());

    Pattern p;
    fillFour (p);
    p.setSelectedPattern (0);
    const auto before = toText (p);

    auto bad = [&] (const std::string& text, int slot = 0) { return ! songio::readSongIntoPart (p, d, slot, text.data(), static_cast<int> (text.size())); };
    auto replaced = [&] (const std::string& from, const std::string& to) { auto t = good; t.replace (t.find (from), from.size(), to); return t; };

    CHECK (bad ("") && bad ("not xml") && bad ("<TRADO version=\"2\"><ROW id=\"36\" note=\"36\"/></TRADO>"));
    // The retired preset of one part, of any version, is refused: no migration.
    CHECK (bad ("<TRADOPRESET version=\"5\" numSteps=\"16\"><ROW id=\"36\" steps=\"1\"/></TRADOPRESET>") && bad ("<TRADOPRESET version=\"2\"><VOICE note=\"36\"/></TRADOPRESET>"));
    CHECK (bad ("<TRADOSONG version=\"8\" parts=\"1\"><PART numSteps=\"16\"/></TRADOSONG>")); // the XML song of before D94
    CHECK (bad (R"({ "schema": 1, "type": "song", "name": "T", "parts": [] })") && bad (replaced ("\"schema\": 1", "\"schema\": 2"))); // no part; the previous schema
    CHECK (bad (replaced ("\"length\": 16", "\"length\": 100")) && bad (replaced ("\"vel\": \"100", "\"vel\": \"0")) && bad (replaced ("\"acc\": \"0", "\"acc\": \"2")));
    CHECK (bad (good, kNumPatterns) && bad (good, -1) && bad (good, kDefaultParts)); // not a part of the pattern
    CHECK (! songio::readSongIntoPart (p, d, 0, nullptr, 10) && ! songio::readSongIntoPart (p, d, 0, "x", 0));
    const std::string oldPreset = "<TRADOPRESET version=\"5\"><ROW id=\"36\"/></TRADOPRESET>";
    CHECK (songio::songParts (oldPreset.data(), static_cast<int> (oldPreset.size())) == 0 && songio::songParts (good.data(), static_cast<int> (good.size())) == 1);
    CHECK (toText (p) == before && d.isDefault());
}

TEST (patterns_has_steps_looks_at_the_on_flag_of_that_pattern_only)
{
    Pattern p;

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (! p.hasSteps (slot));

    p.setSelectedPattern (2);
    p.set (13, 63, true);
    CHECK (p.hasSteps (2) && ! p.hasSteps (0) && ! p.hasSteps (1) && ! p.hasSteps (3) && ! p.hasSteps (4) && ! p.hasSteps (-1));
    p.setVelocity (5, 5, 10); // values on an off step are not steps
    p.setSelectedPattern (3);
    p.setVelocity (5, 5, 10);
    CHECK (! p.hasSteps (3));
    p.set (13, 63, false);
    p.setSelectedPattern (2);
    p.set (13, 63, false);
    CHECK (! p.hasSteps (2));
}

TEST (state_all_32_parts_round_trip_and_only_the_edited_ones_are_written)
{
    Pattern a;
    a.set (0, 0, true);

    for (int slot : { 5, 17, 31 })
    {
        a.setSelectedPattern (slot);
        a.set (slot % kDefaultRows, slot % 16, true);
        a.setVelocity (slot % kDefaultRows, slot % 16, 40 + slot);
    }

    a.setPatternName (24, "Estribillo");
    a.setNumStepsAt (31, 32);
    a.setSelectedPattern (31);

    const auto text = toText (a);
    int elements = 0;

    for (std::size_t at = text.find ("<PATTERN "); at != std::string::npos; at = text.find ("<PATTERN ", at + 1))
        ++elements;

    CHECK (elements == 4); // parts 5, 17, 24 (name only) and 31

    Pattern b;
    CHECK (load (b, text));
    CHECK (b.getSelectedPattern() == 31 && b.getPatternName (24) == "Estribillo" && b.getNumStepsAt (31) == 32);

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (sameSlot (a, b, slot));
}
