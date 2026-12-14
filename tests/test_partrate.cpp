#include "check.h"

#include "Parts.h"
#include "PatternState.h"
#include "SongIo.h"

#include <juce_core/juce_core.h>

#include <string>

// The pattern rate per part: every part has its own rate, stored with its groove (groove::Settings::patternRate); the
// tracks that follow the part (rate "Part") play at the rate of the part of each step, the ones with a rate of their own keep it everywhere.
// This file covers the model, the files and Parts.h; the scheduler's two grids are in test_partrateplay.cpp.

using namespace trado;

namespace
{
constexpr int kR4 = 0, kR8 = 1, kR16 = 2, kR32 = 3, kR8T = 4, kR16T = 5, kR32T = 6;

bool readState (Pattern& p, const juce::String& text) { return state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())); }

const juce::String kRow = "<ROW id=\"36\" note=\"36\" steps=\"1\"/>";
} // namespace

TEST (partrate_every_part_keeps_its_own_pattern_rate)
{
    Pattern p;

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (p.getPatternRateAt (slot) == rate::kDefault); // a new instance: 1/16 in every part

    p.setSelectedPattern (2);
    CHECK (p.setPatternRate (kR8T)); // without "At": the selected part (the Rate box of the top bar)
    CHECK (p.getPatternRateAt (2) == kR8T && p.getPatternRate() == kR8T);
    CHECK (p.getPatternRateAt (0) == rate::kDefault && p.getPatternRateAt (3) == rate::kDefault);
    CHECK (p.getGrooveAt (2).patternRate == kR8T && p.getGrooveAt (2).swing == groove::kDefaultSwing); // the rate is part of the groove

    p.setSelectedPattern (0);
    CHECK (p.getPatternRate() == rate::kDefault);

    // Invalid values and slots change nothing; an invalid slot reads the default.
    CHECK (! p.setPatternRateAt (2, rate::kCount) && ! p.setPatternRateAt (2, rate::kFollowPattern) && p.getPatternRateAt (2) == kR8T);
    CHECK (! p.setPatternRateAt (kNumPatterns, kR8) && ! p.setPatternRateAt (-1, kR8));
    CHECK (p.getPatternRateAt (-1) == rate::kDefault && p.getPatternRateAt (kNumPatterns) == rate::kDefault);

    // A groove with an invalid rate is refused whole.
    groove::Settings g;
    g.swing = 60;
    g.patternRate = 7;
    CHECK (! p.setGrooveAt (4, g) && p.getSwingAt (4) == groove::kDefaultSwing);
    g.patternRate = kR32;
    CHECK (p.setGrooveAt (4, g) && p.getPatternRateAt (4) == kR32 && p.getSwingAt (4) == 60);

    // A track with its own rate keeps it in every part; one that follows ("Part") takes each part's.
    p.setTrackRate (1, kR8);
    CHECK (p.getEffectiveRateAt (2, 1) == kR8 && p.getEffectiveRateAt (4, 1) == kR8 && p.getEffectiveRateAt (0, 1) == kR8);
    CHECK (p.getEffectiveRateAt (2, 0) == kR8T && p.getEffectiveRateAt (4, 0) == kR32 && p.getEffectiveRateAt (0, 0) == rate::kDefault);
    CHECK (p.getEffectiveRate (0) == rate::kDefault); // the selected part (0)
}

TEST (partrate_the_state_round_trips_a_rate_per_part)
{
    Pattern a;
    a.setNumParts (kNumPatterns);

    for (int slot = 1; slot < kNumPatterns; ++slot) // part 0 keeps 1/16 and the default groove: it writes no GROOVE
        CHECK (a.setPatternRateAt (slot, slot % rate::kCount == rate::kDefault ? kR4 : slot % rate::kCount));

    a.setTrackRate (3, kR32T); // a track rate stays on its ROW

    juce::MemoryBlock block;
    state::write (a, block);
    const auto text = block.toString();
    CHECK (text.startsWith ("<TRADO version=\"3\"") && ! text.contains ("<GROOVE slot=\"0\""));
    CHECK (text.contains ("<GROOVE slot=\"5\"") && text.contains ("rate=\"1/16T\"") && text.contains ("rate=\"1/32T\""));
    CHECK (! text.upToFirstOccurrenceOf (">", false, false).contains ("rate=")); // no pattern rate on the root any more

    Pattern b;
    b.setPatternRateAt (0, kR8); // part 0 of the target: overwritten by the default
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getPatternRateAt (0) == rate::kDefault && b.getTrackRate (3) == kR32T);

    for (int slot = 1; slot < kNumPatterns; ++slot)
        CHECK (b.getPatternRateAt (slot) == a.getPatternRateAt (slot));

    juce::MemoryBlock again;
    state::write (b, again);
    CHECK (again == block);
}

TEST (partrate_a_part_whose_only_change_is_its_rate_writes_a_groove)
{
    Pattern a;
    a.setNumParts (3);
    a.setPatternRateAt (2, kR8);

    juce::MemoryBlock block;
    state::write (a, block);
    CHECK (block.toString().contains ("<GROOVE slot=\"2\"") && block.toString().contains ("rate=\"1/8\""));

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())) && b.getPatternRateAt (2) == kR8 && b.getGrooveAt (1) == groove::Settings {});
}

TEST (partrate_an_invalid_rate_in_any_part_rejects_the_whole_state)
{
    for (const char* bad : { "<GROOVE slot=\"31\" rate=\"1/64\"/>", "<GROOVE slot=\"2\" rate=\"\"/>", "<GROOVE slot=\"2\" rate=\"2\"/>",
                             "<GROOVE slot=\"2\" rate=\"1/16t\"/>", "<GROOVE slot=\"2\" rate=\"Part\"/>", "<GROOVE slot=\"0\" rate=\"1/8\"/><GROOVE slot=\"1\" rate=\"1/9\"/>" })
    {
        Pattern p;
        p.set (2, 2, true);
        p.setPatternRateAt (5, kR16T);
        CHECK (! readState (p, "<TRADO version=\"1\">" + juce::String (bad) + kRow + "</TRADO>"));
        CHECK (p.get (2, 2) && p.getPatternRateAt (5) == kR16T && p.getPatternRateAt (0) == rate::kDefault);
    }

    Pattern p;
    CHECK (readState (p, "<TRADO version=\"1\"><GROOVE slot=\"4\" rate=\"1/32T\"/>" + kRow + "</TRADO>")); // the absent attributes: their defaults
    CHECK (p.getPatternRateAt (4) == kR32T && p.getSwingAt (4) == groove::kDefaultSwing && p.getPatternRateAt (3) == rate::kDefault);

    // The previous version (one pattern rate on the root) is refused: no migration, and nothing changes.
    CHECK (! readState (p, "<TRADO version=\"7\" rate=\"1/8\">" + kRow + "</TRADO>") && p.getPatternRateAt (4) == kR32T && p.getPatternRateAt (0) == rate::kDefault);
}

TEST (partrate_the_song_of_one_part_carries_its_rate)
{
    Pattern a;
    a.set (0, 0, true);
    a.setPatternRateAt (2, kR8T);
    drummer::DrummerState d;
    juce::MemoryBlock block;
    songio::writePartSong (a, d, 2, block);
    CHECK (block.toString().contains ("\"rate\": \"1/8T\"") && songio::songParts (block.getData(), static_cast<int> (block.getSize())) == 1);

    Pattern b;
    b.setNumParts (8);
    b.setPatternRateAt (1, kR32);
    CHECK (songio::readSongIntoPart (b, d, 5, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getPatternRateAt (5) == kR8T && b.getPatternRateAt (1) == kR32 && b.getPatternRateAt (0) == rate::kDefault); // only the part it was loaded into

    // Without the rate: 1/16. An invalid one rejects the song and leaves the part as it was.
    const std::string plain = R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 16, "rows": [ { "instrument": "kick", "steps": "1" } ], "groove": { "swing": 60 } } ] })";
    CHECK (songio::readSongIntoPart (b, d, 5, plain.data(), static_cast<int> (plain.size())) && b.getPatternRateAt (5) == rate::kDefault);
    b.setPatternRateAt (5, kR4);
    const std::string invalid = R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 16, "rows": [ { "instrument": "kick", "steps": "11" } ], "groove": { "rate": "1/5" } } ] })";
    CHECK (! songio::readSongIntoPart (b, d, 5, invalid.data(), static_cast<int> (invalid.size())) && b.getPatternRateAt (5) == kR4);

    // The XML song of before is refused.
    const std::string old = "<TRADOSONG version=\"8\" parts=\"1\"><PART numSteps=\"16\"><ROW id=\"36\" steps=\"1\"/></PART></TRADOSONG>";
    CHECK (! songio::readSongIntoPart (b, d, 5, old.data(), static_cast<int> (old.size())) && b.getPatternRateAt (5) == kR4);
}

TEST (partrate_the_song_round_trips_the_rate_of_its_parts)
{
    Pattern a;
    a.setNumParts (3);
    a.setPatternRateAt (0, kR8);
    a.setPatternRateAt (2, kR32T);

    juce::MemoryBlock block;
    songio::writeSong (a, drummer::DrummerState {}, block);
    CHECK (block.toString().contains ("\"rate\": \"1/32T\""));

    Pattern b;
    drummer::DrummerState d;
    b.setNumParts (6);
    b.setPatternRateAt (1, kR4);
    b.setPatternRateAt (5, kR4);
    CHECK (songio::readSong (b, d, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getPatternRateAt (0) == kR8 && b.getPatternRateAt (1) == rate::kDefault && b.getPatternRateAt (2) == kR32T);
    CHECK (b.getPatternRateAt (5) == rate::kDefault); // a part past the song is emptied, rate included

    // An invalid rate rejects the song and leaves everything as it was.
    auto text = block.toString().replace ("\"rate\": \"1/32T\"", "\"rate\": \"1/33\"");
    Pattern c;
    c.setPatternRateAt (0, kR16T);
    CHECK (! songio::readSong (c, d, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())) && c.getPatternRateAt (0) == kR16T);
}

TEST (partrate_parts_move_the_rate_with_their_part)
{
    Pattern p;
    drummer::DrummerState d;
    undo::SectionStacks stacks;
    p.setNumParts (3);
    p.setPatternRateAt (0, kR8);
    p.setPatternRateAt (1, kR32);
    p.setPatternRateAt (2, kR16T);

    // Swap / move: the rate goes with its part.
    CHECK (parts::move (p, d, stacks, 0, 1) == 1);
    CHECK (p.getPatternRateAt (0) == kR32 && p.getPatternRateAt (1) == kR8 && p.getPatternRateAt (2) == kR16T);

    // Insert: the new part takes the groove of the one before it, rate included; duplicate copies it; delete shifts and frees.
    CHECK (parts::insertBlankAfter (p, d, stacks, 0) == 1);
    CHECK (p.getPatternRateAt (1) == kR32 && p.getPatternRateAt (2) == kR8 && p.getPatternRateAt (3) == kR16T);
    CHECK (parts::duplicate (p, d, stacks, 3) == 4 && p.getPatternRateAt (4) == kR16T);
    CHECK (parts::remove (p, d, stacks, 0));
    CHECK (p.getPatternRateAt (0) == kR32 && p.getPatternRateAt (1) == kR8 && p.getPatternRateAt (2) == kR16T && p.getPatternRateAt (3) == kR16T);
    CHECK (p.getPatternRateAt (4) == rate::kDefault); // the freed slot goes back to the default

    // Copy part: everything of the part, rate included.
    parts::copyPart (p, d, stacks, 1, 3);
    CHECK (p.getPatternRateAt (3) == kR8);
}

TEST (partrate_apply_to_all_parts_includes_the_rate)
{
    Pattern p;
    p.setNumParts (3);
    p.setPatternRateAt (1, kR8T); // the only difference between the parts

    CHECK (parts::grooveDiffers (p, 1) && parts::grooveDiffers (p, 0));
    CHECK (parts::applyGrooveToAll (p, 1) == 2);
    CHECK (p.getPatternRateAt (0) == kR8T && p.getPatternRateAt (2) == kR8T && p.getPatternRateAt (3) == rate::kDefault); // a slot that is not a part keeps 1/16
    CHECK (! parts::grooveDiffers (p, 0)); // the button goes off: nothing left to apply
}
