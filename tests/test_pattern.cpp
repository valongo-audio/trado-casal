#include "check.h"

#include "DrumMap.h"
#include "Pattern.h"
#include "PatternState.h"

#include <array>
#include <cstring>
#include <set>
#include <string>

using namespace trado;

namespace
{
bool isSamePattern (const Pattern& a, const Pattern& b)
{
    if (a.getNumSteps() != b.getNumSteps() || a.getMidiChannel() != b.getMidiChannel())
        return false;

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            if (a.get (v, s) != b.get (v, s) || a.getVelocity (v, s) != b.getVelocity (v, s)
                || a.getChance (v, s) != b.getChance (v, s) || a.getRepeat (v, s) != b.getRepeat (v, s))
                return false;

    return true;
}

int countOn (const Pattern& p)
{
    int n = 0;

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            n += p.get (v, s) ? 1 : 0;

    return n;
}

void fillSample (Pattern& p)
{
    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            p.set (v, s, (v * 7 + s * 3) % 5 == 0);
}

juce::MemoryBlock toBlock (const char* text)
{
    return juce::MemoryBlock (text, std::strlen (text));
}
} // namespace

// --- Voice table ---------------------------------------------------------------------------

TEST (voice_table_matches_the_gm_map)
{
    CHECK (kMidiChannel == 1);
    CHECK (kDefaultRows == 14);

    CHECK (voiceIndexForNote (36) == 0);   // BD first row
    CHECK (kVoices[1].note == 38);         // SD
    CHECK (kVoices[2].note == 37);         // RS
    CHECK (kVoices[3].note == 39);         // CP
    CHECK (kVoices[4].note == 42);         // CH
    CHECK (kVoices[5].note == 46);         // OH
    CHECK (voiceIndexForNote (49) >= 0);   // crash
    CHECK (voiceIndexForNote (51) >= 0);   // ride

    for (int tom : { 41, 43, 45, 47, 48, 50 })
        CHECK (voiceIndexForNote (tom) >= 0);

    CHECK (voiceIndexForNote (40) == -1);
    CHECK (voiceIndexForNote (-1) == -1);
}

TEST (voice_notes_are_unique_and_valid_midi)
{
    std::set<int> seen;

    for (const auto& v : kVoices)
    {
        CHECK (v.note >= 0 && v.note <= 127);
        CHECK (v.label != nullptr && v.label[0] != '\0');
        CHECK (seen.insert (v.note).second);
    }
}

TEST (num_steps_validation)
{
    // Any length of 1 to 64: 12 = 3/4 or 6/8, 14 = 7/8, 20 = 5/4 at 1/16.
    for (int n : { 1, 7, 12, 14, 16, 20, 28, 32, 48, 64 })
        CHECK (isValidNumSteps (n));

    for (int n : { -16, 0, 65, 128 })
        CHECK (! isValidNumSteps (n));

    // The Drummer writes only bars of 4/4.
    for (int n : { 16, 32, 64 })
        CHECK (isDrummerLength (n));

    for (int n : { 0, 1, 8, 12, 20, 48, 65 })
        CHECK (! isDrummerLength (n));
}

// --- Pattern cell ---------------------------------------------------------------------------

TEST (cell_defaults_and_packing)
{
    CHECK (cell::kDefault == cell::pack (false, 100, 100, 1));
    CHECK ((cell::kDefault & cell::kOnBit) == 0);
    CHECK (cell::isValidVelocity (1) && cell::isValidVelocity (127));
    CHECK (! cell::isValidVelocity (0) && ! cell::isValidVelocity (128) && ! cell::isValidVelocity (-1));
    // The packed fields must not overlap.
    CHECK (cell::pack (true, 127, 100, 4) == (1u | (127u << 1) | (100u << 8) | (4u << 15)));
}

TEST (cell_velocity_defaults_to_100_and_validates)
{
    Pattern p;
    CHECK (p.getVelocity (2, 5) == 100);
    CHECK (p.setVelocity (2, 5, 1));
    CHECK (p.getVelocity (2, 5) == 1);
    CHECK (p.setVelocity (2, 5, 127));
    CHECK (p.getVelocity (2, 5) == 127);
    CHECK (! p.setVelocity (2, 5, 0));
    CHECK (! p.setVelocity (2, 5, 128));
    CHECK (! p.setVelocity (kMaxRows, 0, 64));
    CHECK (! p.setVelocity (0, kMaxSteps, 64));
    CHECK (p.getVelocity (2, 5) == 127);
    CHECK (p.getVelocity (-1, 0) == 100);
}

TEST (cell_on_flag_and_velocity_are_independent)
{
    Pattern p;
    p.setVelocity (1, 3, 40);
    CHECK (! p.get (1, 3));
    p.set (1, 3, true);
    CHECK (p.get (1, 3) && p.getVelocity (1, 3) == 40);

    const auto c = p.getCell (1, 3);
    CHECK (c.on && c.velocity == 40);

    p.set (1, 3, false); // switching off keeps the velocity
    CHECK (! p.get (1, 3) && p.getVelocity (1, 3) == 40);
    p.set (1, 3, true);
    CHECK (p.getVelocity (1, 3) == 40);

    CHECK (! p.getCell (kMaxRows, 0).on);
}

TEST (cell_clear_restores_default_velocity)
{
    Pattern p;
    p.set (0, 0, true);
    p.setVelocity (0, 0, 10);
    p.clear();
    CHECK (! p.get (0, 0) && p.getVelocity (0, 0) == 100);
}

// --- Pattern -------------------------------------------------------------------------------

TEST (pattern_starts_empty_with_16_steps)
{
    Pattern p;
    CHECK (p.getNumSteps() == 16);
    CHECK (countOn (p) == 0);
}

TEST (pattern_set_get_and_clear)
{
    Pattern p;
    p.set (0, 0, true);
    p.set (kDefaultRows - 1, kMaxSteps - 1, true);
    p.set (3, 7, true);

    CHECK (p.get (0, 0));
    CHECK (p.get (kDefaultRows - 1, kMaxSteps - 1));
    CHECK (p.get (3, 7));
    CHECK (! p.get (3, 8));
    CHECK (countOn (p) == 3);

    p.set (3, 7, false);
    CHECK (! p.get (3, 7));

    p.clear();
    CHECK (countOn (p) == 0);
}

TEST (pattern_ignores_out_of_range_access)
{
    Pattern p;
    p.set (-1, 0, true);
    p.set (kMaxRows, 0, true);
    p.set (0, -1, true);
    p.set (0, kMaxSteps, true);

    CHECK (countOn (p) == 0);
    CHECK (! p.get (-1, 0));
    CHECK (! p.get (kMaxRows, 0));
    CHECK (! p.get (0, -1));
    CHECK (! p.get (0, kMaxSteps));
}

TEST (pattern_cells_do_not_alias)
{
    // Voice-major layout: the last step of one voice must not be the first step of the next.
    Pattern p;
    p.set (0, kMaxSteps - 1, true);
    CHECK (! p.get (1, 0));
    CHECK (countOn (p) == 1);
}

TEST (pattern_set_num_steps_only_accepts_valid_values)
{
    Pattern p;

    CHECK (p.setNumSteps (32));
    CHECK (p.getNumSteps() == 32);
    CHECK (p.setNumSteps (64));
    CHECK (p.getNumSteps() == 64);

    CHECK (p.setNumSteps (17) && p.setNumSteps (12) && p.getNumSteps() == 12); // any 1..64
    CHECK (p.setNumSteps (64));
    CHECK (! p.setNumSteps (0));
    CHECK (! p.setNumSteps (65));
    CHECK (! p.setNumSteps (128));
    CHECK (p.getNumSteps() == 64);

    p.clear();
    CHECK (p.getNumSteps() == 64); // clear() does not touch the length
}

// --- State (needs juce_core) ---------------------------------------------------------------

TEST (state_round_trip)
{
    Pattern a;
    fillSample (a);
    a.setNumSteps (32);

    juce::MemoryBlock block;
    state::write (a, block);
    CHECK (block.getSize() > 0);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (isSamePattern (a, b));
    CHECK (countOn (b) == countOn (a));
}

TEST (state_round_trip_of_an_empty_pattern)
{
    Pattern a, b;
    fillSample (b); // make sure read() really overwrites
    b.setNumSteps (64);

    juce::MemoryBlock block;
    state::write (a, block);
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (isSamePattern (a, b));
}

TEST (state_output_is_deterministic)
{
    Pattern a;
    fillSample (a);

    juce::MemoryBlock one, two;
    state::write (a, one);
    state::write (a, two);
    CHECK (one == two);

    // write() replaces the previous contents instead of appending.
    state::write (a, one);
    CHECK (one == two);
}

TEST (state_rejects_garbage_and_leaves_the_pattern_untouched)
{
    Pattern p;
    fillSample (p);
    p.setNumSteps (64);

    Pattern reference;
    fillSample (reference);
    reference.setNumSteps (64);

    const char* bad[] = {
        "",
        "not xml at all",
        "<OTHER version=\"2\" numSteps=\"16\"/>",
        "<TRADO numSteps=\"16\"/>",                 // no version
        "<TRADO version=\"16\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // future version
        "<TRADO version=\"13\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // the previous version (D122, the song not in the project): no migration
        "<TRADO version=\"12\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // the previous version (D119, one role per row): no migration
        "<TRADO version=\"11\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // the previous version (D111, recipes named catalogue styles): no migration
        "<TRADO version=\"10\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // the previous version (D91, 14 roles and 8 pieces): no migration
        "<TRADO version=\"9\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // the previous version (D90, no song styles): no migration
        "<TRADO version=\"8\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // an older version (D85, no time offset): no migration
        "<TRADO version=\"7\" numSteps=\"16\" rate=\"1/8\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // an older version (D84, one pattern rate): no migration
        "<TRADO version=\"6\" numSteps=\"16\" swing=\"60\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // an older version (D82, one groove): no migration
        "<TRADO version=\"5\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>", // an older version: no migration
        "<TRADO version=\"4\" numSteps=\"16\"><VOICE note=\"36\" steps=\"1\"/></TRADO>",           // an older version: no migration
        "<TRADO version=\"1\" numSteps=\"17\"/>",   // invalid length
        "<TRADO version=\"1\" numSteps=\"16\"",     // cut off inside the root tag (JUCE's parser accepts it)
        "<TRADO version=\"1\" numSteps=\"16\"/>",   // no ROW elements: write() never produces this
        "<TRADO version=\"1\" numSteps=\"16\">",    // unterminated
    };

    for (const char* text : bad)
    {
        const auto block = toBlock (text);
        CHECK (! state::read (p, block.getData(), static_cast<int> (block.getSize())));
        CHECK (isSamePattern (p, reference));
    }

    CHECK (! state::read (p, nullptr, 10));
    CHECK (! state::read (p, "x", 0));
    CHECK (! state::read (p, "x", -1));
    CHECK (isSamePattern (p, reference));
}

TEST (state_names_rows_by_id_in_order_and_ignores_ids_it_does_not_have)
{
    // The rows are the ROW elements, in order: two here. The BD string is shorter than 64 (the rest is off). Part 2 names id 99 (the second row) and
    // id 98 (no such row: ignored).
    const auto block = toBlock ("<TRADO version=\"1\" numSteps=\"32\">"
                                "<ROW id=\"36\" note=\"36\" steps=\"1001\"/>"
                                "<ROW id=\"99\" note=\"40\" name=\"Extra\" steps=\"1111\"/>"
                                "<PATTERN slot=\"1\"><ROW id=\"98\" steps=\"1\"/><ROW id=\"99\" steps=\"0011\"/></PATTERN>"
                                "</TRADO>");

    Pattern p;
    fillSample (p); // must be overwritten, not merged

    CHECK (state::read (p, block.getData(), static_cast<int> (block.getSize())));
    CHECK (p.getNumSteps() == 32 && p.getNumRows() == 2 && p.getNumParts() >= 2);
    CHECK (p.getRowId (0) == 36 && p.getRowId (1) == 99 && p.getNote (1) == 40 && p.getRowName (1) == "Extra" && p.getRowId (2) == kNoRowId);

    CHECK (p.get (0, 0) && ! p.get (0, 1) && ! p.get (0, 2) && p.get (0, 3));
    CHECK (p.get (1, 0) && p.get (1, 1) && p.get (1, 2) && p.get (1, 3));
    CHECK (countOn (p) == 6); // 2 on the first row, 4 on the second
    p.setSelectedPattern (1);
    CHECK (! p.get (1, 0) && p.get (1, 2) && p.get (1, 3) && ! p.get (0, 0));
}

TEST (state_ignores_extra_characters_and_survives_non_binary_steps)
{
    // Anything other than '1' counts as off; steps beyond kMaxSteps are dropped.
    std::string steps (kMaxSteps + 10, '1');
    steps[5] = 'x';

    const std::string text = "<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"" + steps + "\"/></TRADO>";
    const auto block = toBlock (text.c_str());

    Pattern p;
    CHECK (state::read (p, block.getData(), static_cast<int> (block.getSize())));
    CHECK (! p.get (0, 5));
    CHECK (p.get (0, 4));
    CHECK (p.get (0, kMaxSteps - 1));
    CHECK (countOn (p) == kMaxSteps - 1);
}

TEST (midi_channel_default_and_validation)
{
    Pattern p;
    CHECK (p.getMidiChannel() == 1);
    CHECK (p.setMidiChannel (1));
    CHECK (p.setMidiChannel (16));
    CHECK (! p.setMidiChannel (0));
    CHECK (! p.setMidiChannel (17));
    CHECK (p.getMidiChannel() == 16);
}

TEST (midi_channel_round_trips_through_state)
{
    Pattern a;
    a.setMidiChannel (3);
    a.set (0, 0, true);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getMidiChannel() == 3);
    CHECK (isSamePattern (a, b));
}

TEST (midi_channel_missing_loads_default_and_invalid_is_rejected)
{
    std::string text = "<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>";
    Pattern p;
    p.setMidiChannel (5);
    CHECK (state::read (p, text.data(), static_cast<int> (text.size())));
    CHECK (p.getMidiChannel() == 1);

    text = "<TRADO version=\"1\" numSteps=\"16\" channel=\"17\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>";
    p.setMidiChannel (5);
    CHECK (! state::read (p, text.data(), static_cast<int> (text.size())));
    CHECK (p.getMidiChannel() == 5);
}

TEST (voice_notes_default_to_the_voice_table_and_validate)
{
    Pattern p;

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (p.getNote (v) == kVoices[static_cast<std::size_t> (v)].note);

    CHECK (p.setNote (0, 0));
    CHECK (p.setNote (0, 127));
    CHECK (! p.setNote (0, -1));
    CHECK (! p.setNote (0, 128));
    CHECK (! p.setNote (kMaxRows, 40));
    CHECK (p.getNote (0) == 127);
    CHECK (p.getNote (-1) == -1);
}

TEST (mute_solo_audibility)
{
    Pattern p;
    CHECK (! p.anySolo());
    CHECK (p.isAudible (0, false) && p.isAudible (1, false));

    p.setMute (0, true);
    CHECK (! p.isAudible (0, false) && p.isAudible (1, false));

    p.setSolo (1, true);
    CHECK (p.anySolo());
    CHECK (! p.isAudible (0, true) && p.isAudible (1, true) && ! p.isAudible (2, true));
}

TEST (notes_mute_solo_round_trip_through_state)
{
    Pattern a;
    a.set (0, 3, true);
    a.setNote (0, 60);
    a.setNote (5, 1);
    a.setMute (2, true);
    a.setSolo (4, true);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getNote (0) == 60 && b.getNote (5) == 1);
    CHECK (b.getMute (2) && ! b.getMute (3));
    CHECK (b.getSolo (4) && ! b.getSolo (0));
    CHECK (b.get (0, 3));
}

TEST (old_state_without_out_mute_solo_loads_defaults)
{
    std::string text = "<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>";
    Pattern p;
    p.setNote (0, 90);
    p.setMute (0, true);
    CHECK (state::read (p, text.data(), static_cast<int> (text.size())));
    CHECK (p.getNote (0) == 36 && ! p.getMute (0));

    text = "<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"200\" steps=\"1\"/></TRADO>";
    p.setNote (0, 90);
    CHECK (! state::read (p, text.data(), static_cast<int> (text.size())));
    CHECK (p.getNote (0) == 90);
}

TEST (cell_chance_defaults_to_100_and_validates)
{
    Pattern p;
    CHECK (p.getChance (2, 5) == 100);
    CHECK (cell::isValidChance (0) && cell::isValidChance (100));
    CHECK (! cell::isValidChance (-1) && ! cell::isValidChance (101));
    CHECK (p.setChance (2, 5, 0));
    CHECK (p.getChance (2, 5) == 0);
    CHECK (p.setChance (2, 5, 100));
    CHECK (p.getChance (2, 5) == 100);
    CHECK (p.setChance (2, 5, 37));
    CHECK (! p.setChance (2, 5, -1));
    CHECK (! p.setChance (2, 5, 101));
    CHECK (! p.setChance (kMaxRows, 0, 50));
    CHECK (! p.setChance (0, kMaxSteps, 50));
    CHECK (p.getChance (2, 5) == 37);
    CHECK (p.getChance (-1, 0) == 100);
}

TEST (cell_chance_is_independent_of_on_and_velocity)
{
    Pattern p;
    p.set (1, 3, true);
    p.setVelocity (1, 3, 40);
    p.setChance (1, 3, 25);
    CHECK (p.get (1, 3) && p.getVelocity (1, 3) == 40 && p.getChance (1, 3) == 25);

    const auto c = p.getCell (1, 3);
    CHECK (c.on && c.velocity == 40 && c.chance == 25);

    p.setVelocity (1, 3, 99); // changing one value never loses another
    CHECK (p.getChance (1, 3) == 25 && p.get (1, 3));

    p.set (1, 3, false); // switching off keeps the chance
    CHECK (! p.get (1, 3) && p.getChance (1, 3) == 25 && p.getVelocity (1, 3) == 99);
    p.set (1, 3, true);
    CHECK (p.getChance (1, 3) == 25);
}

TEST (cell_clear_restores_default_chance)
{
    Pattern p;
    p.setChance (0, 0, 10);
    p.clear();
    CHECK (p.getChance (0, 0) == 100);
    CHECK (p.getCell (0, 0).chance == 100);
    CHECK (p.getCell (-1, 0).chance == 100);
}

TEST (cell_repeat_defaults_to_1_and_validates)
{
    Pattern p;
    CHECK (p.getRepeat (2, 5) == 1);
    CHECK (cell::isValidRepeat (1) && cell::isValidRepeat (4));
    CHECK (! cell::isValidRepeat (0) && ! cell::isValidRepeat (5));
    for (int r = 1; r <= 4; ++r)
    {
        CHECK (p.setRepeat (2, 5, r));
        CHECK (p.getRepeat (2, 5) == r);
    }
    CHECK (! p.setRepeat (2, 5, 0));
    CHECK (! p.setRepeat (2, 5, 5));
    CHECK (! p.setRepeat (2, 5, -1));
    CHECK (! p.setRepeat (kMaxRows, 0, 2));
    CHECK (! p.setRepeat (0, kMaxSteps, 2));
    CHECK (p.getRepeat (2, 5) == 4);
    CHECK (p.getRepeat (-1, 0) == 1);
}

TEST (cell_repeat_is_independent_of_the_other_values_and_kept_when_off)
{
    Pattern p;
    p.set (1, 3, true);
    p.setVelocity (1, 3, 40);
    p.setChance (1, 3, 25);
    p.setRepeat (1, 3, 3);

    const auto c = p.getCell (1, 3);
    CHECK (c.on && c.velocity == 40 && c.chance == 25 && c.repeat == 3);

    p.setVelocity (1, 3, 127);
    p.setChance (1, 3, 0);
    CHECK (p.getRepeat (1, 3) == 3 && p.get (1, 3));

    p.setRepeat (1, 3, 2); // changing repeat never loses the others
    CHECK (p.getVelocity (1, 3) == 127 && p.getChance (1, 3) == 0 && p.get (1, 3));

    p.set (1, 3, false);
    CHECK (p.getRepeat (1, 3) == 2);
    p.set (1, 3, true);
    CHECK (p.getRepeat (1, 3) == 2);
}

TEST (cell_clear_restores_default_repeat)
{
    Pattern p;
    p.setRepeat (0, 0, 4);
    p.clear();
    CHECK (p.getRepeat (0, 0) == 1);
    CHECK (p.getCell (0, 0).repeat == 1);
    CHECK (p.getCell (-1, 0).repeat == 1);
}

// --- Velocity in the saved state ------------------------------------------------------------

TEST (state_round_trips_velocities_including_off_steps)
{
    Pattern a;
    a.set (0, 0, true);
    a.setVelocity (0, 0, 7);
    a.setVelocity (0, 63, 127); // off step keeps its value
    a.set (kDefaultRows - 1, 5, true);
    a.setVelocity (kDefaultRows - 1, 5, 1);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (isSamePattern (a, b));
    CHECK (b.getVelocity (0, 0) == 7 && b.getVelocity (0, 63) == 127 && b.getVelocity (kDefaultRows - 1, 5) == 1);
}

TEST (state_without_vel_loads_velocity_100_for_old_projects)
{
    const auto old = toBlock ("<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1000000000000000\"/></TRADO>");

    Pattern p;
    p.setVelocity (0, 0, 20); // must be overwritten, not kept
    CHECK (state::read (p, old.getData(), static_cast<int> (old.getSize())));
    CHECK (p.get (0, 0));

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getVelocity (v, s) == 100);
}

TEST (state_short_vel_list_fills_the_rest_with_100_and_extras_are_ignored)
{
    const auto shortList = toBlock ("<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" vel=\"5 6  7\"/></TRADO>");
    Pattern p;
    CHECK (state::read (p, shortList.getData(), static_cast<int> (shortList.getSize())));
    CHECK (p.getVelocity (0, 0) == 5 && p.getVelocity (0, 1) == 6 && p.getVelocity (0, 2) == 7 && p.getVelocity (0, 3) == 100);

    juce::String longList = "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" vel=\"";
    for (int i = 0; i < 70; ++i)
        longList += "9 ";
    longList += "\"/></TRADO>";

    Pattern q;
    CHECK (state::read (q, longList.toRawUTF8(), static_cast<int> (longList.getNumBytesAsUTF8())));
    CHECK (q.getVelocity (0, 63) == 9);
}

TEST (state_with_an_invalid_velocity_is_rejected_and_leaves_the_pattern_untouched)
{
    Pattern reference;
    reference.set (2, 2, true);
    reference.setVelocity (2, 2, 33);

    for (const char* bad : { "0", "128", "-5", "abc", "10x", "1000", "5.5" })
    {
        juce::String text = "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" vel=\"100 ";
        text += bad;
        text += "\"/></TRADO>";

        Pattern p;
        p.set (2, 2, true);
        p.setVelocity (2, 2, 33);

        CHECK (! state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())));
        CHECK (isSamePattern (p, reference));
    }
}

// --- Chance in the saved state --------------------------------------------------------------

TEST (state_round_trips_chances_including_off_steps_and_zero)
{
    Pattern a;
    a.set (0, 0, true);
    a.setChance (0, 0, 0);
    a.setChance (0, 63, 37); // off step keeps its value
    a.set (kDefaultRows - 1, 5, true);
    a.setChance (kDefaultRows - 1, 5, 100);
    a.setVelocity (kDefaultRows - 1, 5, 12);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (isSamePattern (a, b));
    CHECK (b.getChance (0, 0) == 0 && b.getChance (0, 63) == 37 && b.getChance (kDefaultRows - 1, 5) == 100);
    CHECK (b.getVelocity (kDefaultRows - 1, 5) == 12);
}

TEST (state_without_chance_loads_100_for_old_projects)
{
    const auto old = toBlock ("<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1000000000000000\" vel=\"50\"/></TRADO>");

    Pattern p;
    p.setChance (0, 0, 20); // must be overwritten, not kept
    CHECK (state::read (p, old.getData(), static_cast<int> (old.getSize())));
    CHECK (p.get (0, 0) && p.getVelocity (0, 0) == 50);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getChance (v, s) == 100);
}

TEST (state_short_chance_list_fills_the_rest_with_100_and_extras_are_ignored)
{
    const auto shortList = toBlock ("<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" chance=\"0 6  70\"/></TRADO>");
    Pattern p;
    CHECK (state::read (p, shortList.getData(), static_cast<int> (shortList.getSize())));
    CHECK (p.getChance (0, 0) == 0 && p.getChance (0, 1) == 6 && p.getChance (0, 2) == 70 && p.getChance (0, 3) == 100);

    juce::String longList = "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" chance=\"";
    for (int i = 0; i < 70; ++i)
        longList += "9 ";
    longList += "\"/></TRADO>";

    Pattern q;
    CHECK (state::read (q, longList.toRawUTF8(), static_cast<int> (longList.getNumBytesAsUTF8())));
    CHECK (q.getChance (0, 63) == 9);
}

TEST (state_with_an_invalid_chance_is_rejected_and_leaves_the_pattern_untouched)
{
    Pattern reference;
    reference.set (2, 2, true);
    reference.setChance (2, 2, 33);

    for (const char* bad : { "101", "-5", "abc", "10x", "1000", "5.5" })
    {
        juce::String text = "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" chance=\"100 ";
        text += bad;
        text += "\"/></TRADO>";

        Pattern p;
        p.set (2, 2, true);
        p.setChance (2, 2, 33);

        CHECK (! state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())));
        CHECK (isSamePattern (p, reference));
    }
}

// --- Repeat in the saved state --------------------------------------------------------------

TEST (state_round_trips_repeats_including_off_steps)
{
    Pattern a;
    a.set (0, 0, true);
    a.setRepeat (0, 0, 4);
    a.setRepeat (0, 63, 3); // off step keeps its value
    a.set (kDefaultRows - 1, 5, true);
    a.setRepeat (kDefaultRows - 1, 5, 2);
    a.setChance (kDefaultRows - 1, 5, 40);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (isSamePattern (a, b));
    CHECK (b.getRepeat (0, 0) == 4 && b.getRepeat (0, 63) == 3 && b.getRepeat (kDefaultRows - 1, 5) == 2);
    CHECK (b.getChance (kDefaultRows - 1, 5) == 40);
}

TEST (state_without_rep_loads_1_for_old_projects)
{
    const auto old = toBlock ("<TRADO version=\"1\" numSteps=\"16\"><ROW id=\"36\" note=\"36\" steps=\"1000000000000000\" vel=\"50\" chance=\"60\"/></TRADO>");

    Pattern p;
    p.setRepeat (0, 0, 3); // must be overwritten, not kept
    CHECK (state::read (p, old.getData(), static_cast<int> (old.getSize())));
    CHECK (p.get (0, 0) && p.getVelocity (0, 0) == 50 && p.getChance (0, 0) == 60);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getRepeat (v, s) == 1);
}

TEST (state_short_rep_list_fills_the_rest_with_1_and_extras_are_ignored)
{
    const auto shortList = toBlock ("<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" rep=\"4 2  3\"/></TRADO>");
    Pattern p;
    CHECK (state::read (p, shortList.getData(), static_cast<int> (shortList.getSize())));
    CHECK (p.getRepeat (0, 0) == 4 && p.getRepeat (0, 1) == 2 && p.getRepeat (0, 2) == 3 && p.getRepeat (0, 3) == 1);

    juce::String longList = "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" rep=\"";
    for (int i = 0; i < 70; ++i)
        longList += "2 ";
    longList += "\"/></TRADO>";

    Pattern q;
    CHECK (state::read (q, longList.toRawUTF8(), static_cast<int> (longList.getNumBytesAsUTF8())));
    CHECK (q.getRepeat (0, 63) == 2);
}

TEST (state_with_an_invalid_rep_is_rejected_and_leaves_the_pattern_untouched)
{
    Pattern reference;
    reference.set (2, 2, true);
    reference.setRepeat (2, 2, 3);

    for (const char* bad : { "0", "5", "-1", "abc", "2x", "1000", "1.5" })
    {
        juce::String text = "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\" rep=\"1 ";
        text += bad;
        text += "\"/></TRADO>";

        Pattern p;
        p.set (2, 2, true);
        p.setRepeat (2, 2, 3);

        CHECK (! state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())));
        CHECK (isSamePattern (p, reference));
    }
}

TEST (cell_reserves_bits_18_to_22_for_accent_and_condition)
{
    CHECK (cell::kAccentMask == (1u << 18));
    CHECK (cell::kConditionMask == (0xfu << 19));
    CHECK ((cell::kReservedMask & (cell::kOnBit | cell::kVelocityMask | cell::kChanceMask | cell::kRepeatMask)) == 0);

    // pack() with every legal value never sets a reserved bit, and a fresh/cleared cell has them at 0.
    for (int vel : { 1, 64, 127 })
        for (int chance : { 0, 50, 100 })
            for (int rep : { 1, 2, 3, 4 })
                CHECK ((cell::pack (true, vel, chance, rep) & cell::kReservedMask) == 0);

    CHECK ((cell::kDefault & cell::kReservedMask) == 0);

    // The setters work with read-modify-write masks, so they leave reserved bits alone.
    Pattern p;
    p.setVelocity (0, 0, 127);
    p.setChance (0, 0, 100);
    p.setRepeat (0, 0, 4);
    p.set (0, 0, true);
    CHECK (p.getCell (0, 0).velocity == 127 && p.getCell (0, 0).repeat == 4 && p.getCell (0, 0).chance == 100);
}

TEST (state_round_trips_32_and_64_steps_with_per_cell_values_on_every_page)
{
    for (int len : { 32, 64 })
    {
        Pattern a;
        a.setNumSteps (len);

        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
            {
                a.set (v, s, (v + s) % 3 == 0);
                a.setVelocity (v, s, 1 + (v * 11 + s * 5) % 127);
                a.setChance (v, s, (v * 7 + s * 3) % 101);
                a.setRepeat (v, s, 1 + (v + s) % 4);
            }

        juce::MemoryBlock block;
        state::write (a, block);

        Pattern b;
        CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
        CHECK (b.getNumSteps() == len);
        CHECK (isSamePattern (a, b));

        // Spot-check pages 2 to 4 explicitly.
        for (int s : { 16, 31, 32, 47, 48, 63 })
        {
            CHECK (b.getVelocity (2, s) == a.getVelocity (2, s));
            CHECK (b.getChance (5, s) == a.getChance (5, s));
            CHECK (b.getRepeat (9, s) == a.getRepeat (9, s));
            CHECK (b.get (0, s) == a.get (0, s));
        }
    }
}

// --- Per-track rate, direction, rotation and hidden  ----------------------------------------

namespace
{
juce::String voiceState (const char* attributes, const char* rootAttributes = "")
{
    juce::String text = "<TRADO version=\"1\" ";
    text += rootAttributes;
    text += "><ROW id=\"36\" note=\"36\" steps=\"1\" ";
    text += attributes;
    text += "/></TRADO>";
    return text;
}

/** A state whose part 1 has a GROOVE element with `grooveAttributes` (the groove is per part, no longer on the root). */
juce::String grooveState (const char* rowAttributes, const char* grooveAttributes)
{
    juce::String text = "<TRADO version=\"1\"><GROOVE slot=\"0\" ";
    text += grooveAttributes;
    text += "/><ROW id=\"36\" note=\"36\" steps=\"1\" ";
    text += rowAttributes;
    text += "/></TRADO>";
    return text;
}

bool readText (Pattern& p, const juce::String& text)
{
    return state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8()));
}
} // namespace

TEST (state_round_trips_rate_direction_rotation_and_hidden)
{
    Pattern a;
    fillSample (a);
    a.setPatternRate (3);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        a.setTrackRate (v, v % 3 == 0 ? rate::kFollowPattern : v % rate::kCount);
        a.setDirection (v, v % direction::kCount);
        a.setRotation (v, v * 5);
        a.setHidden (v, v % 2 == 1);
    }

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getPatternRate() == 3);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (b.getTrackRate (v) == a.getTrackRate (v));
        CHECK (b.getDirection (v) == a.getDirection (v));
        CHECK (b.getRotation (v) == a.getRotation (v));
        CHECK (b.getHidden (v) == a.getHidden (v));
    }

    CHECK (isSamePattern (a, b));

    // Writing the loaded state again gives the same bytes.
    juce::MemoryBlock again;
    state::write (b, again);
    CHECK (again == block);
}

TEST (state_without_the_f5_attributes_loads_defaults_for_old_projects)
{
    Pattern p;
    p.setPatternRate (0);
    p.setTrackRate (0, 5);
    p.setDirection (0, 2);
    p.setRotation (0, 9);
    p.setHidden (0, true);

    CHECK (readText (p, voiceState ("")));
    CHECK (p.getPatternRate() == rate::kDefault);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (p.getTrackRate (v) == rate::kFollowPattern);
        CHECK (p.getDirection (v) == direction::kForward);
        CHECK (p.getRotation (v) == 0);
        CHECK (! p.getHidden (v));
    }
}

TEST (state_reads_the_f5_attributes_one_by_one)
{
    Pattern p;
    CHECK (readText (p, grooveState ("rate=\"1/32T\" dir=\"3\" rot=\"63\" hidden=\"1\"", "rate=\"1/4\""))); // the pattern rate: in the part's GROOVE
    CHECK (p.getPatternRate() == 0);
    CHECK (p.getTrackRate (0) == 6 && p.getDirection (0) == 3 && p.getRotation (0) == 63 && p.getHidden (0));
    CHECK (p.getTrackRate (1) == rate::kFollowPattern); // other voices keep defaults
}

TEST (state_with_an_invalid_f5_attribute_is_rejected_and_leaves_the_pattern_untouched)
{
    const char* badVoice[] = { "rate=\"1/64\"", "rate=\"\"", "rate=\"1/16t\"", "rate=\"pattern\"", "dir=\"4\"", "dir=\"-1\"", "dir=\"x\"", "dir=\"\"",
                               "dir=\"1.5\"", "rot=\"64\"", "rot=\"-1\"", "rot=\"abc\"", "hidden=\"2\"", "hidden=\"true\"", "hidden=\"\"" };

    for (const char* bad : badVoice)
    {
        Pattern p;
        p.set (2, 2, true);
        p.setTrackRate (4, 1);
        p.setDirection (4, 2);
        p.setRotation (4, 7);
        p.setHidden (4, true);
        p.setPatternRate (5);

        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.get (2, 2) && p.getTrackRate (4) == 1 && p.getDirection (4) == 2 && p.getRotation (4) == 7 && p.getHidden (4)
               && p.getPatternRate() == 5);
    }

    for (const char* bad : { "rate=\"1/64\"", "rate=\"\"", "rate=\"1/16T \"", "rate=\"0\"" })
    {
        Pattern p;
        p.setPatternRate (5);
        CHECK (! readText (p, grooveState ("", bad))); // the pattern rate of part 1
        CHECK (p.getPatternRate() == 5);
    }
}

// --- groove settings and accent in the state ----------------------------------------------------------------------------

TEST (state_round_trips_groove_settings_and_accents)
{
    Pattern a;
    a.setSwing (66);
    a.setHumanizeVelocity (12);
    a.setHumanizeTiming (7);
    a.setAccentVelocity (111);
    a.set (0, 0, true);
    a.setAccent (0, 0, true);
    a.setAccent (0, 63, true); // an off step keeps its accent
    a.setAccent (kDefaultRows - 1, 9, true);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getSwing() == 66 && b.getHumanizeVelocity() == 12 && b.getHumanizeTiming() == 7 && b.getAccentVelocity() == 111);
    CHECK (b.getAccent (0, 0) && b.getAccent (0, 63) && b.getAccent (kDefaultRows - 1, 9));
    CHECK (! b.getAccent (0, 1) && ! b.getAccent (1, 0));

    // Deterministic, and a second round trip is identical.
    juce::MemoryBlock again;
    state::write (b, again);
    CHECK (again == block);
}

TEST (state_without_the_groove_attributes_loads_defaults_for_old_projects)
{
    Pattern p;
    p.setSwing (70);
    p.setHumanizeVelocity (5);
    p.setHumanizeTiming (5);
    p.setAccentVelocity (50);
    p.setAccent (0, 3, true);

    CHECK (readText (p, voiceState ("")));
    CHECK (p.getSwing() == 50 && p.getHumanizeVelocity() == 0 && p.getHumanizeTiming() == 0 && p.getAccentVelocity() == 127);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (! p.getAccent (v, s)); // must be overwritten, not kept
}

TEST (state_reads_the_groove_attributes_one_by_one_and_short_acc_fills_with_zero)
{
    Pattern p;
    CHECK (readText (p, grooveState ("acc=\"0101\"", "swing=\"75\" humvel=\"30\" humtime=\"20\" accvel=\"1\"")));
    CHECK (p.getSwing() == 75 && p.getHumanizeVelocity() == 30 && p.getHumanizeTiming() == 20 && p.getAccentVelocity() == 1);
    CHECK (! p.getAccent (0, 0) && p.getAccent (0, 1) && ! p.getAccent (0, 2) && p.getAccent (0, 3) && ! p.getAccent (0, 4));
    CHECK (! p.getAccent (1, 1)); // other voices default

    Pattern q;
    CHECK (readText (q, grooveState ("", "swing=\"50\" humvel=\"0\" humtime=\"0\" accvel=\"127\"")));
    CHECK (q.getSwing() == 50);
}

TEST (state_with_an_invalid_groove_attribute_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "swing=\"49\"", "swing=\"76\"", "swing=\"abc\"", "swing=\"\"", "swing=\"66.5\"", "humvel=\"31\"", "humvel=\"-1\"",
                             "humtime=\"21\"", "humtime=\"x\"", "accvel=\"0\"", "accvel=\"128\"", "accvel=\"\"" })
    {
        Pattern p;
        p.set (2, 2, true);
        p.setSwing (60);
        p.setAccentVelocity (90);
        p.setAccent (3, 3, true);

        CHECK (! readText (p, grooveState ("", bad)));
        CHECK (p.get (2, 2) && p.getSwing() == 60 && p.getAccentVelocity() == 90 && p.getAccent (3, 3));
    }

    for (const char* bad : { "acc=\"0102\"", "acc=\"x\"", "acc=\"1 0\"", "acc=\"true\"" })
    {
        Pattern p;
        p.setAccent (3, 3, true);
        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.getAccent (3, 3));
    }
}

// --- step conditions and track lock in the state ------------------------------------------------------------------------

TEST (state_round_trips_conditions_and_locks)
{
    Pattern a;
    a.set (0, 0, true);
    a.setCondition (0, 0, condition::k3of4);
    a.setCondition (0, 63, condition::k2of4); // an off step keeps its condition
    a.setCondition (kDefaultRows - 1, 9, condition::kFirst);
    a.setLocked (2, true);
    a.setLocked (kDefaultRows - 1, true);

    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getCondition (0, 0) == condition::k3of4 && b.getCondition (0, 63) == condition::k2of4
           && b.getCondition (kDefaultRows - 1, 9) == condition::kFirst);
    CHECK (b.getCondition (0, 1) == condition::kAlways && b.getCondition (1, 0) == condition::kAlways);
    CHECK (b.getLocked (2) && b.getLocked (kDefaultRows - 1) && ! b.getLocked (0) && ! b.getLocked (3));

    juce::MemoryBlock again;
    state::write (b, again);
    CHECK (again == block);
}

TEST (state_without_cond_and_lock_loads_no_conditions_and_unlocked_for_old_projects)
{
    Pattern p;
    p.setCondition (0, 3, condition::k2of2);
    p.setLocked (1, true);

    CHECK (readText (p, voiceState ("")));

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (! p.getLocked (v)); // must be overwritten, not kept

        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (p.getCondition (v, s) == condition::kAlways);
    }
}

TEST (state_reads_cond_and_lock_and_short_cond_fills_with_zero)
{
    Pattern p;
    CHECK (readText (p, voiceState ("cond=\"0 1  11 9\" lock=\"1\"")));
    CHECK (p.getCondition (0, 0) == 0 && p.getCondition (0, 1) == 1 && p.getCondition (0, 2) == 11 && p.getCondition (0, 3) == 9
           && p.getCondition (0, 4) == 0);
    CHECK (p.getLocked (0) && ! p.getLocked (1));
    CHECK (p.getCondition (1, 1) == 0);
}

TEST (state_with_an_invalid_cond_or_lock_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "cond=\"12\"", "cond=\"13\"", "cond=\"14\"", "cond=\"-1\"", "cond=\"x\"", "cond=\"1.5\"", "cond=\"100\"", "lock=\"2\"", "lock=\"x\"", "lock=\"\"", "lock=\"-1\"" })
    {
        Pattern p;
        p.set (2, 2, true);
        p.setCondition (3, 3, condition::kFirst);
        p.setLocked (4, true);

        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.get (2, 2) && p.getCondition (3, 3) == condition::kFirst && p.getLocked (4));
    }
}

TEST (choke_defaults_come_from_the_voice_table_and_ranges_are_checked)
{
    Pattern p;
    const int ch = voiceIndexForNote (42), oh = voiceIndexForNote (46);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (p.getChoke (v) == ((v == ch || v == oh) ? 1 : 0));

    CHECK (p.setChoke (0, 8) && p.getChoke (0) == 8);
    CHECK (p.setChoke (0, 0) && p.getChoke (0) == 0);
    CHECK (! p.setChoke (0, 9) && ! p.setChoke (0, -1) && p.getChoke (0) == 0);
    CHECK (! p.setChoke (kMaxRows, 1) && p.getChoke (kMaxRows) == 0);
}

TEST (state_choke_round_trips_including_none_and_keeps_old_projects_on_the_defaults)
{
    Pattern a;
    a.setChoke (voiceIndexForNote (42), 0); // CH removed from its group
    a.setChoke (voiceIndexForNote (36), 8);
    a.setChoke (voiceIndexForNote (46), 3);

    juce::MemoryBlock block;
    state::write (a, block);
    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (a.getChoke (v) == b.getChoke (v));

    // A row with no attribute is in no group: whatever the pattern had before, and the rows the state does not have go back to none.
    Pattern c;
    c.setChoke (0, 5);
    c.setChoke (voiceIndexForNote (42), 1);
    CHECK (readText (c, voiceState ("")));

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (c.getChoke (v) == 0);
}

TEST (state_with_an_invalid_choke_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "choke=\"9\"", "choke=\"-1\"", "choke=\"x\"", "choke=\"\"", "choke=\"1.5\"" })
    {
        Pattern p;
        p.setChoke (0, 4);
        p.set (2, 2, true);
        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.getChoke (0) == 4 && p.get (2, 2));
    }
}

TEST (note_length_defaults_and_ranges_are_checked)
{
    Pattern p;
    CHECK (p.getNoteLength() == 50);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (p.getTrackNoteLength (v) == notelen::kFollowGlobal && p.getEffectiveNoteLength (v) == 50);

    CHECK (p.setNoteLength (10) && p.getNoteLength() == 10 && p.setNoteLength (100) && p.getNoteLength() == 100);
    CHECK (! p.setNoteLength (9) && ! p.setNoteLength (101) && ! p.setNoteLength (0) && p.getNoteLength() == 100);

    CHECK (p.setTrackNoteLength (2, 25) && p.getEffectiveNoteLength (2) == 25 && p.getEffectiveNoteLength (3) == 100);
    CHECK (p.setTrackNoteLength (2, notelen::kFollowGlobal) && p.getEffectiveNoteLength (2) == 100);
    CHECK (! p.setTrackNoteLength (2, 9) && ! p.setTrackNoteLength (2, 101) && ! p.setTrackNoteLength (2, -1) && p.getTrackNoteLength (2) == 0);
    CHECK (! p.setTrackNoteLength (kMaxRows, 30) && p.getTrackNoteLength (kMaxRows) == notelen::kFollowGlobal);
}

TEST (state_note_length_round_trips_and_old_projects_keep_the_half_part_default)
{
    Pattern a;
    a.setNoteLength (80);
    a.setTrackNoteLength (1, 10);
    a.setTrackNoteLength (5, 100);

    juce::MemoryBlock block;
    state::write (a, block);
    Pattern b;
    b.setTrackNoteLength (9, 40); // must be reset by the load
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getNoteLength() == 80);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (a.getTrackNoteLength (v) == b.getTrackNoteLength (v));

    // A project saved before F18 has neither attribute: 50 % and every track follows.
    Pattern c;
    c.setNoteLength (90);
    c.setTrackNoteLength (0, 20);
    CHECK (readText (c, voiceState ("")));
    CHECK (c.getNoteLength() == 50);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (c.getTrackNoteLength (v) == notelen::kFollowGlobal);

    // len="0" is the explicit "follow".
    CHECK (readText (c, voiceState ("len=\"0\"")) && c.getTrackNoteLength (0) == notelen::kFollowGlobal);
}

TEST (state_with_an_invalid_note_length_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "len=\"9\"", "len=\"101\"", "len=\"-1\"", "len=\"x\"", "len=\"\"", "len=\"50.5\"" })
    {
        Pattern p;
        p.setTrackNoteLength (0, 70);
        p.set (2, 2, true);
        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.getTrackNoteLength (0) == 70 && p.get (2, 2));
    }

    for (const char* bad : { "notelen=\"9\"", "notelen=\"0\"", "notelen=\"101\"", "notelen=\"x\"", "notelen=\"\"" })
    {
        Pattern p;
        p.setNoteLength (70);
        p.set (2, 2, true);
        CHECK (! readText (p, grooveState ("", bad)));
        CHECK (p.getNoteLength() == 70 && p.get (2, 2));
    }
}

TEST (state_level_flam_and_flam_time_round_trip_and_old_projects_keep_the_defaults)
{
    Pattern a;
    a.setFlamTime(35);
    a.setLevel (0, 0);
    a.setLevel (3, 150);
    a.setLevel (7, 73);
    a.set (2, 0, true);
    a.setFlam (2, 0, true);
    a.setFlam (2, kMaxSteps - 1, true); // also an off step
    a.setFlam (kDefaultRows - 1, 17, true);

    juce::MemoryBlock block;
    state::write (a, block);
    Pattern b;
    b.setFlam (5, 5, true); // must be cleared by the load
    b.setLevel (9, 20);
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getFlamTime() == 35);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (a.getLevel (v) == b.getLevel (v));

        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (a.getFlam (v, s) == b.getFlam (v, s));
    }

    CHECK (b.getFlam (2, 0) && b.getFlam (2, kMaxSteps - 1) && b.getFlam (kDefaultRows - 1, 17) && ! b.getFlam (5, 5));

    // A project saved before F19 has none of them: 100 % everywhere, no flams, 20 ms.
    Pattern c;
    c.setFlamTime (50);
    c.setLevel (0, 10);
    c.setFlam (0, 0, true);
    CHECK (readText (c, voiceState ("")));
    CHECK (c.getFlamTime() == 20 && c.getLevel (0) == 100 && ! c.getFlam (0, 0));

    // A level of exactly 100 is not written; a short flam string leaves the rest clear.
    CHECK (readText (c, voiceState ("flam=\"01\" level=\"0\"")) && c.getFlam (0, 1) && ! c.getFlam (0, 0) && c.getLevel (0) == 0);
}

TEST (state_with_an_invalid_level_flam_or_flam_time_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "level=\"151\"", "level=\"-1\"", "level=\"x\"", "level=\"\"", "level=\"99.5\"", "flam=\"0x1\"", "flam=\"2\"", "flam=\"1 0\"" })
    {
        Pattern p;
        p.setLevel (0, 70);
        p.setFlam (1, 1, true);
        p.set (2, 2, true);
        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.getLevel (0) == 70 && p.getFlam (1, 1) && p.get (2, 2));
    }

    for (const char* bad : { "flamtime=\"4\"", "flamtime=\"51\"", "flamtime=\"0\"", "flamtime=\"x\"", "flamtime=\"\"" })
    {
        Pattern p;
        p.setFlamTime (33);
        p.set (2, 2, true);
        CHECK (! readText (p, grooveState ("", bad)));
        CHECK (p.getFlamTime() == 33 && p.get (2, 2));
    }
}

TEST (state_track_length_round_trips_and_old_projects_follow_the_pattern)
{
    Pattern a;
    a.setTrackLength (0, 3);
    a.setTrackLength (4, 5);
    a.setTrackLength (9, 64);
    a.setTrackNoteLength (4, 70); // "len" (note length) and "tracklen" must not be mixed up

    juce::MemoryBlock block;
    state::write (a, block);
    const auto text = juce::String::fromUTF8 (static_cast<const char*> (block.getData()), static_cast<int> (block.getSize()));
    CHECK (text.contains ("tracklen=\"3\"") && text.contains ("tracklen=\"64\"") && text.contains ("len=\"70\""));

    Pattern b;
    b.setTrackLength (2, 11); // must be reset by the load
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));

    for (int v = 0; v < kDefaultRows; ++v)
    {
        CHECK (a.getTrackLength (v) == b.getTrackLength (v));
        CHECK (a.getTrackNoteLength (v) == b.getTrackNoteLength (v));
    }

    CHECK (b.getTrackLength (4) == 5 && b.getTrackNoteLength (4) == 70 && b.getTrackLength (2) == 0);

    // A project saved before F10 has no attribute: every track follows the pattern.
    Pattern c;
    c.setTrackLength (0, 7);
    CHECK (readText (c, voiceState ("")));

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (c.getTrackLength (v) == tracklen::kFollowPattern);

    // tracklen="0" is the explicit "follow"; a track that follows is not written at all.
    CHECK (readText (c, voiceState ("tracklen=\"0\"")) && c.getTrackLength (0) == 0);
    CHECK (readText (c, voiceState ("tracklen=\"12\"")) && c.getTrackLength (0) == 12 && c.getTrackNoteLength (0) == notelen::kFollowGlobal);

    Pattern d;
    juce::MemoryBlock plain;
    state::write (d, plain);
    CHECK (! juce::String::fromUTF8 (static_cast<const char*> (plain.getData()), static_cast<int> (plain.getSize())).contains ("tracklen"));
}

TEST (state_with_an_invalid_track_length_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "tracklen=\"65\"", "tracklen=\"100\"", "tracklen=\"-1\"", "tracklen=\"x\"", "tracklen=\"\"", "tracklen=\"8.5\"" })
    {
        Pattern p;
        p.setTrackLength (0, 9);
        p.set (2, 2, true);
        CHECK (! readText (p, voiceState (bad)));
        CHECK (p.getTrackLength (0) == 9 && p.get (2, 2));
    }
}

TEST (state_midi_input_settings_round_trip_and_old_projects_keep_the_defaults)
{
    Pattern a;
    a.setInputEnabled (false);
    a.setInputChannel (7);
    a.setInputBase (midiin::kMaxBase);
    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (! b.getInputEnabled() && b.getInputChannel() == 7 && b.getInputBase() == midiin::kMaxBase);

    // Omni (0) and the lowest base are valid values too.
    Pattern c;
    c.setInputChannel (3);
    c.setInputBase (60);
    CHECK (readText (c, voiceState ("", "inchannel=\"0\" inbase=\"0\" inenabled=\"1\"")));
    CHECK (c.getInputEnabled() && c.getInputChannel() == 0 && c.getInputBase() == 0);

    // A state without them: enabled, omni, the default base.
    Pattern d;
    d.setInputEnabled (false);
    d.setInputChannel (9);
    d.setInputBase (36);
    CHECK (readText (d, voiceState ("")));
    CHECK (d.getInputEnabled() && d.getInputChannel() == midiin::kOmni && d.getInputBase() == midiin::kDefaultBase);
}

TEST (state_host_sync_round_trips_and_defaults_to_on)
{
    CHECK (Pattern().getHostSync());

    Pattern a;
    a.setHostSync (false);
    juce::MemoryBlock block;
    state::write (a, block);

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (! b.getHostSync());

    // Absent: on.
    Pattern c;
    c.setHostSync (false);
    CHECK (readText (c, voiceState ("")));
    CHECK (c.getHostSync());

    for (const char* bad : { "sync=\"2\"", "sync=\"-1\"", "sync=\"on\"", "sync=\"\"" })
    {
        Pattern p;
        p.setHostSync (false);
        p.set (2, 2, true);
        CHECK (! readText (p, voiceState ("", bad)));
        CHECK (! p.getHostSync() && p.get (2, 2));
    }
}

TEST (state_with_an_invalid_midi_input_setting_is_rejected_and_leaves_the_pattern_untouched)
{
    for (const char* bad : { "inchannel=\"17\"", "inchannel=\"-1\"", "inchannel=\"x\"", "inchannel=\"\"", "inbase=\"109\"", "inbase=\"-1\"", "inbase=\"60.5\"",
                             "inbase=\"\"", "inenabled=\"2\"", "inenabled=\"yes\"", "inenabled=\"\"" })
    {
        Pattern p;
        p.setInputChannel (4);
        p.setInputBase (24);
        p.set (2, 2, true);
        CHECK (! readText (p, voiceState ("", bad)));
        CHECK (p.getInputChannel() == 4 && p.getInputBase() == 24 && p.getInputEnabled() && p.get (2, 2));
    }
}

TEST (state_v1_clean_baseline_and_forward_migration_contract)
{
    CHECK (state::kMinVersion == 1 && state::kVersion == 3 && state::kKitVersion == 1);

    // 1. Clean v2 round-trip preserves pattern, groove, gendensity, CC lanes, and Drummer state (and E61.7's Song mode and bars, below).
    Pattern a;
    a.set (0, 0, true);
    a.setGenerateDensity (72);
    a.setCcLaneConfig (0, { true, 74, 0, cc::Mode::latch, 16 });
    a.setCcValueAt (0, 0, 3, 99);
    drummer::DrummerState da;
    da.song.name = "V1 Song";
    juce::MemoryBlock block;
    state::write (a, da, block);
    const auto text = block.toString();
    CHECK (text.startsWith ("<TRADO version=\"3\""));

    Pattern b;
    drummer::DrummerState db;
    CHECK (state::read (b, db, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.get (0, 0) && b.getGenerateDensity() == 72 && b.getCcLaneConfig (0).enabled && b.getCcValueAt (0, 0, 3) == 99 && db.song.name == "V1 Song");

    // 2. Rejects v0, negative, missing, and future versions without touching live state.
    for (const char* badVer : { "<TRADO version=\"0\"><ROW id=\"36\" note=\"36\"/></TRADO>",
                                "<TRADO version=\"-1\"><ROW id=\"36\" note=\"36\"/></TRADO>",
                                "<TRADO><ROW id=\"36\" note=\"36\"/></TRADO>",
                                "<TRADO version=\"4\"><ROW id=\"36\" note=\"36\"/></TRADO>",
                                "<TRADO version=\"15\"><ROW id=\"36\" note=\"36\"/></TRADO>" })
    {
        CHECK (! readText (b, badVer));
        CHECK (b.get (0, 0) && b.getGenerateDensity() == 72);
    }

    // 3. Forward-migration pipeline contract: runs step-by-step (v1 -> v2 -> v3), rejects future or failing steps.
    auto xml = juce::parseXML (text);
    CHECK (xml != nullptr);
    if (xml == nullptr)
        return;

    // The built-in steps run forward from v1: v1 -> v2  writes `songMode` 0, v2 -> v3  writes `linkSend` 1; at the target it is a no-op.
    xml->setAttribute ("version", 1);
    xml->removeAttribute ("songMode");
    xml->removeAttribute ("linkSend");
    CHECK (state::migrateStateXml (*xml));
    CHECK (xml->getIntAttribute ("version") == 3 && xml->getStringAttribute ("songMode") == "0" && xml->getStringAttribute ("linkSend") == "1");
    CHECK (state::migrateStateXml (*xml, 3));
    xml->setAttribute ("version", 1);

    // Simulated future migration v1 -> v2 -> v3 runs each step in strict ascending order.
    auto stepFn = [] (juce::XmlElement& doc, int fromVersion) -> bool
    {
        if (fromVersion == 1)
        {
            doc.setAttribute ("migrated1to2", 1);
            return true;
        }
        if (fromVersion == 2)
        {
            doc.setAttribute ("migrated2to3", 1);
            return true;
        }
        return false;
    };
    CHECK (state::migrateStateXml (*xml, 3, stepFn));
    CHECK (xml->getIntAttribute ("version") == 3);
    CHECK (xml->getIntAttribute ("migrated1to2") == 1 && xml->getIntAttribute ("migrated2to3") == 1);

    // A document newer than targetVersion is always rejected.
    CHECK (! state::migrateStateXml (*xml, 2, stepFn));

    // A failing step aborts migration cleanly.
    auto failAt2 = [] (juce::XmlElement& doc, int fromVersion) -> bool
    {
        if (fromVersion == 1)
        {
            doc.setAttribute ("step1", 1);
            return true;
        }
        return false;
    };
    auto xml2 = juce::parseXML (text);
    if (xml2 != nullptr)
        xml2->setAttribute ("version", 1);
    CHECK (xml2 != nullptr && ! state::migrateStateXml (*xml2, 3, failAt2));
}
