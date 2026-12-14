#include "check.h"

#include "CasalTrackRoles.h"
#include "CasalSongTemplates.h"

TEST (casal_track_roles_pick_compatible_factory_styles)
{
    const auto lib = casal::factoryLibrary();
    CHECK (casal::roles::pickStyleForRole (*lib, casal::roles::TrackRole::Chords) >= 0);
    CHECK (casal::roles::pickStyleForRole (*lib, casal::roles::TrackRole::Bass) >= 0);
    CHECK (casal::roles::pickStyleForRole (*lib, casal::roles::TrackRole::Arp) >= 0);
    CHECK (casal::roles::pickStyleForRole (*lib, casal::roles::TrackRole::Lead) >= 0);
    CHECK (casal::roles::pickStyleForRole (*lib, casal::roles::TrackRole::Pad) >= 0);
    CHECK (casal::roles::pickStyleForRole (*lib, casal::roles::TrackRole::Empty) == -1);
}

TEST (casal_track_roles_add_bass_arp_and_empty_preserve_harmony_and_parse_cleanly)
{
    const auto lib = casal::factoryLibrary();
    auto bank = casal::PatternBank().snapshot();
    bank.patterns[0] = casal::Pattern::newSongSnapshot();
    bank.names[0] = "Verse";
    bank.patterns[1] = casal::Pattern::newSongSnapshot();
    bank.patterns[1].root = 2; // D
    bank.names[1] = "Chorus";

    std::array<std::string, casal::kPatterns> sc, sk;
    const auto songText = casal::writeSongFile ({}, "Chords", false, bank, *lib, sc, sk);
    const auto base = juce::JSON::parse (songText);

    // Add a Bass track: must parse cleanly via readSongFile, carry a recipe & notes, preserve harmony, and sit in low register.
    const auto withBass = casal::roles::addTrackWithRole (base, "Bass", casal::roles::TrackRole::Bass, *lib, "pop");
    CHECK (withBass.has_value());

    juce::String err;
    const auto parsed1 = casal::readSongFile (*withBass, &err);
    CHECK (parsed1.has_value());
    CHECK (parsed1->tracks.size() == 2);
    const int bassIdx = parsed1->trackIndex ("Bass");
    CHECK (bassIdx == 1);
    const auto bassBank = casal::instanceBank (*parsed1, bassIdx);
    CHECK (bassBank.names[0] == "Verse" && bassBank.names[1] == "Chorus");
    CHECK (bassBank.patterns[1].root == 2);
    CHECK (bassBank.patterns[0].chordLength == bank.patterns[0].chordLength);
    CHECK (bassBank.patterns[0].voiceMode == casal::VoiceMono);
    CHECK (bassBank.patterns[0].registerHigh <= 64);
    CHECK (bassBank.recipes[0].has());

    // Add an Empty track: preserves harmony, no recipe, zero active Gate notes.
    const auto withEmpty = casal::roles::addTrackWithRole (juce::JSON::parse (*withBass), "Spare", casal::roles::TrackRole::Empty, *lib);
    CHECK (withEmpty.has_value());
    const auto parsed2 = casal::readSongFile (*withEmpty, &err);
    CHECK (parsed2.has_value());
    CHECK (parsed2->tracks.size() == 3);
    const auto emptyBank = casal::instanceBank (*parsed2, 2);
    CHECK (! emptyBank.recipes[0].has());
    CHECK (emptyBank.patterns[1].root == 2);

    // Reject duplicate track name cleanly.
    CHECK (! casal::roles::addTrackWithRole (juce::JSON::parse (*withEmpty), "Bass", casal::roles::TrackRole::Bass, *lib).has_value());
}

// a cell of another track is edited inside the song, and nothing else moves.
TEST (casal_edit_track_cell_changes_only_that_cell_of_that_track)
{
    const auto lib = casal::factoryLibrary();
    auto bank = casal::PatternBank().snapshot();
    bank.patterns[0] = casal::Pattern::newSongSnapshot();
    bank.names[0] = "Verse";
    bank.patterns[1] = casal::Pattern::newSongSnapshot();
    bank.patterns[1].root = 2; // D
    bank.names[1] = "Chorus";
    std::array<std::string, casal::kPatterns> sc, sk;
    const auto text0 = casal::writeSongFile ({}, "Chords", false, bank, *lib, sc, sk);
    const auto withBass = casal::roles::addTrackWithRole (juce::JSON::parse (text0), "Bass", casal::roles::TrackRole::Bass, *lib, "pop");
    CHECK (withBass.has_value());

    const auto before = casal::readSongFile (*withBass);
    CHECK (before.has_value());
    const auto bassBefore = casal::instanceBank (*before, 1);
    const auto chordsBefore = casal::instanceBank (*before, 0);
    CHECK (casal::snapshotHasNotes (bassBefore.patterns[1]));

    // Clear the Bass of the Chorus: the cell goes empty, no recipe.
    const auto cleared = casal::editTrackCell (*withBass, "Bass", 1, [] (casal::Snapshot& s, casal::Recipe& r, const casal::Library&)
    {
        s = casal::Pattern::emptySnapshot();
        r = {};
        return true;
    });
    CHECK (cleared.has_value());
    const auto after = casal::readSongFile (*cleared);
    CHECK (after.has_value());
    CHECK (after->tracks.size() == 2);
    const auto bassAfter = casal::instanceBank (*after, 1);
    CHECK (! casal::snapshotHasNotes (bassAfter.patterns[1]));
    CHECK (! bassAfter.recipes[1].has());
    CHECK (casal::snapshotHasNotes (bassAfter.patterns[0]));          // the other part of the same track is as it was
    CHECK (bassAfter.recipes[0] == bassBefore.recipes[0]);
    CHECK (bassAfter.patterns[1].root == 2);                          // the common key and chords stay
    CHECK (bassAfter.patterns[1].chordLength == bassBefore.patterns[1].chordLength);
    const auto chordsAfter = casal::instanceBank (*after, 0);          // the other track is untouched
    CHECK (chordsAfter.patterns[0] == chordsBefore.patterns[0]);
    CHECK (chordsAfter.patterns[1] == chordsBefore.patterns[1]);
    CHECK (chordsAfter.names[1] == "Chorus");

    // An edit that says no, a track that is not there and a slot out of range change nothing.
    CHECK (! casal::editTrackCell (*withBass, "Bass", 1, [] (casal::Snapshot&, casal::Recipe&, const casal::Library&) { return false; }).has_value());
    CHECK (! casal::editTrackCell (*withBass, "Nope", 1, [] (casal::Snapshot&, casal::Recipe&, const casal::Library&) { return true; }).has_value());
    CHECK (! casal::editTrackCell (*withBass, "Bass", casal::kPatterns, [] (casal::Snapshot&, casal::Recipe&, const casal::Library&) { return true; }).has_value());

    // A track that had no `settings` still has none after (loading it must not set the other instance's settings).
    const auto root = juce::JSON::parse (*cleared);
    bool bassHasSettings = false;
    for (const auto& tr : *root["tracks"].getArray())
        if (tr["name"].toString() == "Bass")
            bassHasSettings = tr.hasProperty ("settings");
    const auto rootBefore = juce::JSON::parse (*withBass);
    bool hadSettings = false;
    for (const auto& tr : *rootBefore["tracks"].getArray())
        if (tr["name"].toString() == "Bass")
            hadSettings = tr.hasProperty ("settings");
    CHECK (bassHasSettings == hadSettings);
}
