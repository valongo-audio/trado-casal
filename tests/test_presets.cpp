#include "check.h"
#include "drummer_fixture.h"

#include "Pattern.h"
#include "PatternState.h"
#include "Presets.h"
#include "SongIo.h"
#include "SongLibrary.h"

// Songs (the only preset, of 1 to 32 parts, one.tradosong JSON each): the file naming, what a whole song and a song of one part keep and
// the rejection of what is not a song, in memory (SongIo.h) and through a temporary file.

using namespace trado;

namespace
{
/** A fresh folder in the system temp directory, deleted with the object. */
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado-test-" + juce::Uuid().toString()).getChildFile ("Songs");
    ~TempDir() { dir.getParentDirectory().deleteRecursively(); }
};

/** Saves the whole song as `name` in `dir`, as "Save song" does. */
bool saveSong (const Pattern& p, const drummer::DrummerState& d, const juce::File& dir, const juce::String& name)
{
    return songfile::saveSong (p, d, dir, name);
}

/** Loads song `name` of `dir` over every part, as a double-click does. */
bool loadSong (Pattern& p, drummer::DrummerState& d, const juce::File& dir, const juce::String& name)
{
    const auto text = songfile::songFile (dir, name).loadFileAsString().toStdString();
    return songio::readSong (p, d, text.data(), static_cast<int> (text.size()));
}
} // namespace

TEST (presets_sanitise_keeps_names_safe)
{
    CHECK (presets::sanitiseName ("Funky 1") == "Funky 1");
    CHECK (presets::sanitiseName ("  trim me  ") == "trim me");
    CHECK (presets::sanitiseName ("../../etc/passwd") == "etcpasswd");
    CHECK (presets::sanitiseName ("a/b\\c:d*e?f\"g<h>i|j") == "abcdefghij");
    CHECK (presets::sanitiseName (".hidden") == "hidden" && presets::sanitiseName ("..") == "" && presets::sanitiseName (". . x") == "x");
    CHECK (presets::sanitiseName ("tab\there\nnl") == "tabherenl");
    CHECK (presets::sanitiseName ("") == "" && presets::sanitiseName ("///") == "" && presets::sanitiseName ("   ") == "");
    CHECK (presets::sanitiseName (juce::String::repeatedString ("x", 200)).length() == presets::kMaxNameLength);
    CHECK (presets::sanitiseName (juce::String::fromUTF8 ("Bater\xc3\xad" "a")) == juce::String::fromUTF8 ("Bater\xc3\xad" "a"));
}

TEST (presets_default_directory_is_under_application_support)
{
    const auto path = presets::baseDirectory().getFullPathName();
    CHECK (path.endsWith ("Valongo Audio/Trado") || path.endsWith ("Valongo Audio\\Trado"));
    CHECK (presets::defaultSongDirectory() == presets::baseDirectory().getChildFile ("Songs") && presets::defaultKitDirectory() == presets::baseDirectory().getChildFile ("Kits"));
    CHECK (songfile::songFile (presets::defaultSongDirectory(), "Verse").getFileName() == "Verse.tradosong" && songfile::songFile (presets::defaultSongDirectory(), "..") == juce::File());
}

TEST (presets_the_files_of_the_retired_formats_are_counted_and_never_read)
{
    // The presets of one part (.xml, D87) in the song folder and in the old "Presets" folder beside it are not listed: only counted, so the panel can say so.
    TempDir t;
    t.dir.createDirectory();
    t.dir.getChildFile ("Old song.xml").replaceWithText ("<TRADOSONG version=\"8\" parts=\"1\"><PART/></TRADOSONG>");
    t.dir.getSiblingFile ("Presets").createDirectory();
    t.dir.getSiblingFile ("Presets").getChildFile ("Verse.xml").replaceWithText ("<TRADOPRESET version=\"5\"/>");
    t.dir.getSiblingFile ("Presets").getChildFile ("Chorus.xml").replaceWithText ("<TRADOPRESET version=\"5\"/>");
    CHECK (presets::countRetiredPresets (t.dir) == 3);

    // A.tradosong that is XML (the format before D94) is in the list as a file that does not load, with its reason.
    t.dir.getChildFile ("xml.tradosong").replaceWithText ("<TRADOSONG version=\"8\" parts=\"1\"><PART numSteps=\"16\"/></TRADOSONG>");
    t.dir.getChildFile ("garbage.tradosong").replaceWithText ("this is not json");
    t.dir.getChildFile ("empty.tradosong").replaceWithText ("");
    const auto lib = songfile::loadSongs (t.dir);
    int discarded = 0;

    for (const auto& d : lib.discarded)
        discarded += d.fromUser ? 1 : 0;

    CHECK (discarded == 3);
}

TEST (presets_a_big_file_is_not_a_song)
{
    TempDir t;
    t.dir.createDirectory();
    juce::MemoryBlock big (static_cast<std::size_t> (songfile::kMaxSongFileBytes) + 1, true);
    t.dir.getChildFile ("big.tradosong").replaceWithData (big.getData(), big.getSize());
    const auto lib = songfile::loadSongs (t.dir);

    for (const auto& e : lib.songs)
        CHECK (! e.fromUser);

    bool found = false;

    for (const auto& d : lib.discarded)
        found = found || (d.fromUser && d.fileName == "big.tradosong");

    CHECK (found);
}

// --- Songs of several parts  ---------------------------------------------------------------------------------------------------

namespace
{
void buildSong (Pattern& p, drummer::DrummerState& d)
{
    p.setNumParts (3);

    for (int slot = 0; slot < 3; ++slot)
    {
        p.setSelectedPattern (slot);
        p.set (slot, slot * 2, true);
        p.setVelocity (slot, slot * 2, 40 + slot);
        p.setCellLocked (slot, slot * 2, slot == 1);
        p.setNumSteps (slot == 2 ? 32 : 16);
        p.setPatternName (slot, std::string ("Part ") + static_cast<char> ('A' + slot));
        d.locks[static_cast<std::size_t> (slot)] = 1u << slot;
        d.fills[static_cast<std::size_t> (slot)] = 0.25 * slot;
    }

    d.recipe (0).style = "rock";
    d.recipe (0).complexity = 0.75;
    drummer::fixture::own (d); // the song carries the styles its recipes name
    p.setSelectedPattern (1);
}
} // namespace

TEST (song_round_trips_every_part_with_cells_locks_names_and_the_drummer_state)
{
    TempDir t;
    Pattern a;
    drummer::DrummerState da;
    buildSong (a, da);
    CHECK (saveSong (a, da, t.dir, "My song"));

    Pattern b;
    drummer::DrummerState db;
    b.setNumParts (kNumPatterns);
    b.setSelectedPattern (9);
    b.setPatternName (9, "will go");
    b.set (5, 5, true); // a part past the song: it is emptied
    CHECK (loadSong (b, db, t.dir, "My song"));

    CHECK (b.getNumParts() == 3 && b.getSelectedPattern() == 0 && b.getPatternName (9).empty() && ! b.hasSteps (9));

    for (int slot = 0; slot < 3; ++slot)
    {
        CHECK (b.getNumStepsAt (slot) == (slot == 2 ? 32 : 16) && b.getPatternName (slot) == std::string ("Part ") + static_cast<char> ('A' + slot));

        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                CHECK (b.getRawAt (slot, v, s) == a.getRawAt (slot, v, s));
    }

    CHECK (b.getCellLockedAt (1, 1, 2) && ! b.getCellLockedAt (0, 0, 0));
    CHECK (db == da);
}

TEST (song_round_trips_32_parts_each_with_its_own_recipe)
{
    Pattern a;
    drummer::DrummerState da;
    a.setNumParts (kNumPatterns);

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        a.setRawAt (slot, slot % kDefaultRows, slot, cell::pack (true, 1 + slot * 3, 100, 1));
        a.setPatternName (slot, "P" + std::to_string (slot + 1));

        if (slot % 4 == 3)
            continue; // a manual part

        auto& r = da.recipe (slot);
        r.style = slot % 2 == 0 ? "rock" : "house";
        r.complexity = slot / 32.0;
        r.intensity = 0.5 + slot / 128.0;
        r.seed = 1000u + static_cast<std::uint64_t> (slot);
        r.pieces = 0xFFu >> (slot % 8);
        r.manners[2] = slot % 2 == 0 ? 0.125 : -0.375;
    }

    juce::MemoryBlock block;
    drummer::fixture::own (da);
    songio::writeSong (a, da, block);
    CHECK (block.toString().contains ("\"schema\": 1") && songio::songParts (block.getData(), static_cast<int> (block.getSize())) == 32);

    Pattern b;
    drummer::DrummerState db;
    CHECK (songio::readSong (b, db, block.getData(), static_cast<int> (block.getSize())));
    CHECK (db == da && b.getNumParts() == kNumPatterns);

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (db.hasRecipe (slot) == (slot % 4 != 3) && b.getRawAt (slot, slot % kDefaultRows, slot) == a.getRawAt (slot, slot % kDefaultRows, slot));

    // A bad recipe in the last part rejects the whole song: the target keeps its parts and its Drummer state.
    std::string text = block.toString().toStdString();
    const auto last = text.rfind ("\"style\": \"rock\"");
    CHECK (last != std::string::npos);
    text.replace (last, 15, "\"style\": \"ROCK\"");
    Pattern c;
    c.set (1, 1, true);
    drummer::DrummerState dc;
    dc.recipe (0).style = "keep";
    CHECK (! songio::readSong (c, dc, text.data(), static_cast<int> (text.size())));
    CHECK (c.get (1, 1) && dc.recipe (0).style == "keep" && c.getNumParts() == kDefaultParts && ! dc.hasRecipe (1));

    // A song of the previous schema is refused: no migration.
    text = block.toString().toStdString();
    text.replace (text.find ("\"schema\": 1"), 12, "\"schema\": 2");
    CHECK (! songio::readSong (c, dc, text.data(), static_cast<int> (text.size())) && c.get (1, 1));
}

TEST (song_rejects_garbage_and_leaves_everything_untouched)
{
    TempDir t;
    Pattern p;
    drummer::DrummerState d;
    buildSong (p, d);
    juce::MemoryBlock good;
    drummer::fixture::own (d);
    songio::writeSong (p, d, good);
    const std::string text (static_cast<const char*> (good.getData()), good.getSize());

    auto bad = [&] (const std::string& s)
    {
        Pattern q;
        q.set (3, 3, true);
        drummer::DrummerState dq;
        dq.recipe (0).style = "keep";
        const bool rejected = ! songio::readSong (q, dq, s.data(), static_cast<int> (s.size()));
        return rejected && q.get (3, 3) && dq.recipe (0).style == "keep" && q.getNumParts() == kDefaultParts;
    };

    CHECK (bad ("") && bad ("not json") && bad ("<TRADO version=\"2\"/>") && bad ("{}") && bad ("[]"));
    // The XML song of every version before D94 (3 to 8) is refused: no migration.
    for (int version = 3; version <= 8; ++version)
        CHECK (bad ("<TRADOSONG version=\"" + std::to_string (version) + "\" parts=\"1\"><PART numSteps=\"16\"/></TRADOSONG>"));

    CHECK (bad (R"({ "schema": 2, "type": "template", "name": "T", "parts": [ { "length": 16, "rows": [] } ] })")); // the song of before: no migration
    auto replaced = [&] (const std::string& from, const std::string& to) { auto s = text; s.replace (s.find (from), from.size(), to); return s; };
    CHECK (bad (replaced ("\"length\": 32", "\"length\": 100")));
    CHECK (bad (replaced ("\"vel\": \"40", "\"vel\": \"0")));

    CHECK (! loadSong (p, d, t.dir, "nope") && ! saveSong (p, d, t.dir, ".."));
    CHECK (presets::defaultSongDirectory().getFileName() == "Songs");
}

TEST (presets_song_file_round_trips_through_any_temporary_file)
{
    // Save file... / Load file...: the whole song to a file of your choice, in a folder that does not exist yet, and back.
    TempDir t;
    const auto file = t.dir.getSiblingFile ("Elsewhere").getChildFile ("deeper").getChildFile ("My song.tradosong");
    Pattern a;
    drummer::DrummerState da;
    buildSong (a, da);
    const auto lib = style::loadLibrary (style::embeddedFactory(), juce::File());
    CHECK (songfile::saveSongToFile (a, da, file) && file.existsAsFile() && ! file.getSiblingFile ("My song.tradosong.tmp").exists());
    const auto text = file.loadFileAsString().toStdString();
    CHECK (songio::songParts (text.data(), static_cast<int> (text.size())) == 3);

    Pattern b;
    drummer::DrummerState db;
    CHECK (songio::readSong (b, db, text.data(), static_cast<int> (text.size())));
    CHECK (b.getNumParts() == 3 && db == da && b.getPatternName (2) == "Part C" && b.getRawAt (2, 2, 4) == a.getRawAt (2, 2, 4));

    // The extension is added when the chooser gives another one or none; a name that is not usable writes nothing.
    CHECK (presets::withSongExtension (t.dir.getChildFile ("x")).getFileName() == "x.tradosong");
    CHECK (presets::withSongExtension (t.dir.getChildFile ("x.xml")).getFileName() == "x.tradosong");
    CHECK (presets::withSongExtension (file) == file && presets::withSongExtension (juce::File()) == juce::File());
    CHECK (! songfile::saveSongToFile (a, da, juce::File()));
}

TEST (presets_a_dropped_file_is_a_song_by_its_extension)
{
    // Dropping a file on the window: a.tradosong loads as a song, whatever its case; a.mid is imported; anything else is left alone.
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
    CHECK (presets::isSongFile (dir.getChildFile ("Verse.tradosong")) && presets::isSongFile (dir.getChildFile ("LOUD.TRADOSONG")));
    CHECK (! presets::isSongFile (dir.getChildFile ("Verse.xml")) && ! presets::isSongFile (dir.getChildFile ("groove.mid")) && ! presets::isSongFile (dir.getChildFile ("tradosong")));
    CHECK (! presets::isSongFile (juce::File()) && ! presets::isSongFile (dir.getChildFile ("Verse.tradosong.tmp")));
}

// --- Songs of 1 part: the chosen part or the whole song  ----------------------------------------------------------------

TEST (song_of_one_part_round_trips_everything_of_its_part)
{
    Pattern a;
    drummer::DrummerState da;
    buildSong (a, da);
    CHECK (a.setGrooveAt (2, { 64, 3, 2, 110, 4, 70, 25 }));
    a.setPatternRateAt (2, 4);
    da.recipe (2).style = "house";
    da.recipe (2).seed = 77;

    juce::MemoryBlock block;
    drummer::fixture::own (da);
    songio::writePartSong (a, da, 2, block);
    const auto text = block.toString();
    CHECK (songio::songParts (block.getData(), static_cast<int> (block.getSize())) == 1 && text.contains ("\"name\": \"Part C\"") && text.contains ("\"length\": 32")
           && text.contains ("\"swing\": 64") && text.contains ("\"style\": \"house\"") && text.contains ("\"locks\": [") && text.contains ("\"fillsWheel\": 0.5")
           && ! text.contains ("rock"));

    // As the whole song: one part, with every attribute of part 3 as those of part 1.
    Pattern b;
    drummer::DrummerState db;
    b.setNumParts (6);
    b.setSelectedPattern (4);
    CHECK (songio::readSong (b, db, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getNumParts() == 1 && b.getSelectedPattern() == 0 && b.getNumStepsAt (0) == 32 && b.getPatternName (0) == "Part C");
    CHECK (b.getGrooveAt (0) == a.getGrooveAt (2) && b.getPatternRateAt (0) == 4 && db.recipe (0) == da.recipe (2) && db.locks[0] == da.locks[2] && db.fills[0] == da.fills[2]);
    CHECK (! db.hasRecipe (1) && db.locks[1] == 0 && b.getGrooveAt (1) == groove::Settings {} && ! b.hasSteps (1) && b.getNumStepsAt (2) == 16);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (b.getRawAt (0, v, s) == a.getRawAt (2, v, s));

    CHECK (b.getCellLockedAt (0, 4, 4) == a.getCellLockedAt (2, 4, 4));
}

TEST (song_of_one_part_into_the_chosen_part_leaves_the_others_alone)
{
    Pattern a;
    drummer::DrummerState da;
    buildSong (a, da);
    a.setPatternRateAt (0, 2);
    juce::MemoryBlock block;
    drummer::fixture::own (da);
    songio::writePartSong (a, da, 0, block); // part 1: the rock recipe, lock 1, wheel 0

    Pattern b;
    drummer::DrummerState db;
    buildSong (b, db);
    b.setNumParts (5);
    b.setPatternName (3, "Bridge");
    b.setSelectedPattern (1);
    db.advanced = true;
    const auto otherBefore = db;
    juce::MemoryBlock before;
    drummer::fixture::own (db);
    state::write (b, db, before);

    CHECK (songio::readSongIntoPart (b, db, 3, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getNumParts() == 5 && b.getSelectedPattern() == 1 && b.getPatternName (3) == "Bridge"); // the count, the selection and the name stay
    CHECK (b.getPatternRateAt (3) == 2 && b.getNumStepsAt (3) == 16 && db.recipe (3) == da.recipe (0) && db.locks[3] == da.locks[0] && db.advanced);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
            CHECK (b.getRawAt (3, v, s) == a.getRawAt (0, v, s));

    // Every other part is exactly as it was: write the state with part 4 put back and compare.
    Pattern c;
    drummer::DrummerState dc;
    CHECK (state::read (c, dc, before.getData(), static_cast<int> (before.getSize())));

    for (int slot : { 0, 1, 2, 4 })
    {
        CHECK (b.getNumStepsAt (slot) == c.getNumStepsAt (slot) && b.getPatternName (slot) == c.getPatternName (slot) && b.getGrooveAt (slot) == c.getGrooveAt (slot));
        CHECK (db.recipe (slot) == otherBefore.recipe (slot) && db.locks[static_cast<std::size_t> (slot)] == otherBefore.locks[static_cast<std::size_t> (slot)]
               && db.fills[static_cast<std::size_t> (slot)] == otherBefore.fills[static_cast<std::size_t> (slot)]);

        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                CHECK (b.getRawAt (slot, v, s) == c.getRawAt (slot, v, s));
    }

    // A song of several parts never goes into one part: nothing changes.
    juce::MemoryBlock whole;
    drummer::fixture::own (da);
    songio::writeSong (a, da, whole);
    juce::MemoryBlock after;
    drummer::fixture::own (db);
    state::write (b, db, after);
    CHECK (! songio::readSongIntoPart (b, db, 3, whole.getData(), static_cast<int> (whole.getSize())));
    juce::MemoryBlock again;
    drummer::fixture::own (db);
    state::write (b, db, again);
    CHECK (again == after);
}
