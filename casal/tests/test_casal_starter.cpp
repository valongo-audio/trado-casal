#include "check.h"
#include "CasalProcessor.h"
#include "CasalSong.h"
#include "CasalStarter.h"
#include "CasalState.h"
#include "CasalSynthProfiles.h"

TEST (casal_starter_writes_horizon_style_with_valid_recipe)
{
    const auto lib = casal::factoryLibrary();
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;

    casal::PatternBank bank;
    bank.slot (0).setChannel (4);
    CHECK (casal::starter::writeStarterStyle (bank, *lib));
    CHECK (! bank.getSongMode());
    CHECK (bank.getActive() == 0);
    CHECK (bank.getSongLink().factory.empty());
    CHECK (bank.getSongLink().name.empty());
    CHECK (bank.slot (0).hasNotes());
    CHECK (bank.slot (0).getChannel() == 4);
    CHECK (bank.recipe (0).valid());
    CHECK (bank.recipe (0).style == casal::starter::kStarterStyle);
    CHECK (bank.recipe (0).seed == casal::starter::kStarterSeed);
    CHECK (bank.recipe (0).x == casal::starter::kStarterX);
    CHECK (bank.recipe (0).y == casal::starter::kStarterY);
    CHECK (! bank.slot (0).laneOn (casal::Cc1)); // a CC lane sends nothing until the user switches it on
    CHECK (! bank.slot (0).laneOn (casal::Cc2));
    CHECK (! bank.slot (0).laneOn (casal::Cc3));
    CHECK (bank.slot (0).ccNumber (casal::Cc1) == 1);
    CHECK (bank.slot (0).ccNumber (casal::Cc2) == 74);
    CHECK (! bank.recipe (1).has());
}

TEST (casal_style_never_switches_a_cc_lane_on_and_keeps_the_users_switch)
{
    const auto lib = casal::factoryLibrary();
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;
    const int index = lib->styles.names.indexOf (casal::starter::kStarterStyle); // draws cc1 and cc2
    CHECK (index >= 0);
    if (index < 0)
        return;
    const auto& style = lib->styles.items[(size_t) index];
    const auto fresh = casal::Pattern::newSongSnapshot();
    const auto off = casal::generate (fresh, style, lib->sources(), 1, 55, 60);
    for (int l = casal::Cc1; l <= casal::Cc3; ++l)
        CHECK (! off.laneOn[(size_t) l]);

    auto mine = off;
    mine.laneOn[(size_t) casal::Cc1] = true;
    const auto again = casal::generate (mine, style, lib->sources(), 2, 55, 60);
    CHECK (again.laneOn[(size_t) casal::Cc1]);
    CHECK (! again.laneOn[(size_t) casal::Cc2]);
    CHECK (again.steps[(size_t) casal::Cc1] == casal::generate (fresh, style, lib->sources(), 2, 55, 60).steps[(size_t) casal::Cc1]); // the shape is there
}

TEST (casal_picking_a_synth_profile_switches_no_cc_lane_on)
{
    const auto lib = casal::factoryLibrary();
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;
    const auto table = casal::synth::factoryTable();
    CHECK (table.profiles.size() >= 3);
    casal::PatternBank bank;
    CHECK (casal::starter::writeStarterStyle (bank, *lib));
    std::vector<std::string> ids { std::string() }; // Generic
    for (const auto& p : table.profiles)
        ids.push_back (p.id);
    for (const auto& id : ids)
    {
        CHECK (casal::synth::choose (bank, table, id));
        for (int l = casal::Cc1; l <= casal::Cc3; ++l)
            CHECK (! bank.slot (0).laneOn (l));
    }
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

TEST (casal_replacement_warns_for_unlinked_edits_without_notes)
{
    CasalProcessor processor;
    processor.clearStarter();
    processor.getBank().slot (0).setRoot (5);
    CHECK (processor.needsWarning());
}

TEST (casal_strum_editor_notifies_host_for_factory_and_custom_values)
{
    CasalProcessor processor;
    juce::AudioProcessorParameter* strum = nullptr;
    for (auto* p : processor.getParameters())
        if (auto* id = dynamic_cast<juce::AudioProcessorParameterWithID*> (p); id != nullptr && id->paramID == "strum")
            strum = p;
    CHECK (strum != nullptr);
    if (strum == nullptr) return;
    struct Listener : juce::AudioProcessorParameter::Listener
    {
        int changes = 0, begins = 0, ends = 0;
        void parameterValueChanged (int, float) override { ++changes; }
        void parameterGestureChanged (int, bool starting) override { starting ? ++begins : ++ends; }
    } listener;
    strum->addListener (&listener);
    processor.setStrumFromEditor (1);
    CHECK (processor.getBank().current().getStrum() == 1);
    processor.setStrumFromEditor (casal::kMaxStrums);
    CHECK (processor.getBank().current().getStrum() == casal::kMaxStrums);
    processor.setStrumFromEditor (0);
    CHECK (processor.getBank().current().getStrum() == 0);
    CHECK (listener.changes == 3 && listener.begins == 3 && listener.ends == 3);
    strum->removeListener (&listener);
}
