#include "check.h"
#include "CasalProcessor.h"
#include "CasalSong.h"
#include "CasalStarter.h"
#include "CasalState.h"

TEST (casal_starter_writes_pop_piano_blocks_with_valid_recipe)
{
    const auto lib = casal::factoryLibrary();
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;

    casal::PatternBank bank;
    bank.slot (0).setChannel (4);
    CHECK (casal::starter::writeStarterStyle (bank, *lib));

    const auto& pat = bank.slot (0);
    const auto& recipe = bank.recipe (0);
    CHECK (recipe.has());
    CHECK (recipe.valid());
    CHECK (recipe.style == casal::starter::kStarterStyle);
    CHECK (recipe.seed == casal::starter::kStarterSeed);
    CHECK (recipe.x == casal::starter::kStarterX);
    CHECK (recipe.y == casal::starter::kStarterY);

    CHECK (pat.hasNotes());
    CHECK (pat.getChannel() == 4);
    CHECK (pat.getRate() == casal::Rate8);
    CHECK (pat.getVoiceMode() == casal::VoiceChord);
    CHECK (pat.getPitchMode (casal::PitchA) == casal::PitchChord);
}

TEST (casal_starter_untouched_skips_warning_and_edits_mark_dirty)
{
    CasalProcessor processor;
    CHECK (processor.applyStarterStyle());
    CHECK (processor.isUntouchedStarter());
    CHECK (! processor.needsWarning());

    // Changing only the instance MIDI channel leaves the starter untouched.
    processor.getBank().slot (0).setChannel (9);
    CHECK (processor.isUntouchedStarter());
    CHECK (! processor.needsWarning());

    // Editing a note or recipe marks the starter as modified.
    processor.getBank().slot (0).setStep (casal::Gate, 0, processor.getBank().slot (0).step (casal::Gate, 0) == 0 ? 1 : 0);
    CHECK (! processor.isUntouchedStarter());
    CHECK (processor.needsWarning());
}

TEST (casal_starter_replaced_by_saved_state_or_song)
{
    CasalProcessor source;
    source.getBank().slot (0).setRoot (5);
    source.getBank().setPartName (0, "Saved part");
    juce::MemoryBlock saved;
    source.getStateInformation (saved);

    CasalProcessor processor;
    CHECK (processor.applyStarterStyle());
    CHECK (processor.isUntouchedStarter());

    // Invalid state must leave the untouched starter intact.
    const char garbage[] = "<NOTCASAL/>";
    processor.setStateInformation (garbage, sizeof (garbage) - 1);
    CHECK (processor.isUntouchedStarter());
    CHECK (! processor.needsWarning());

    // Valid saved project state replaces the starter and clears the untouched flag.
    processor.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (! processor.isUntouchedStarter());
    CHECK (processor.getBank().slot (0).getRoot() == 5);
    CHECK (processor.getBank().partName (0) == "Saved part");
    CHECK (! processor.getBank().recipe (0).has());

    // Loading a song also clears the untouched starter flag.
    CasalProcessor songProc;
    CHECK (songProc.applyStarterStyle());
    CHECK (songProc.isUntouchedStarter());
    const auto song = casal::readSongFile (R"({"format":"casal-song","version":1,
        "parts":[{"name":"Intro","bars":4}],
        "tracks":[{"name":"Keys","patterns":[{"lanes":{"gate":{"steps":[1,0,0,0]}}}]}]})");
    CHECK (song.has_value());
    if (! song)
        return;
    songProc.applySong (*song, 0, {});
    CHECK (! songProc.isUntouchedStarter());
    CHECK (! songProc.needsWarning());

    // Explicit clearStarter (used by New song) clears untouched state.
    CasalProcessor cleared;
    CHECK (cleared.applyStarterStyle());
    CHECK (cleared.isUntouchedStarter());
    cleared.clearStarter();
    CHECK (! cleared.isUntouchedStarter());
}
