#include "check.h"
#include "CasalComposeState.h"
#include "CasalBrowserViews.h"

TEST (casal_compose_chord_status_counts_pitch_b_and_the_played_voice)
{
    auto bank = std::make_unique<casal::PatternBank>();
    auto& p = bank->current();
    p.setVoiceMode (casal::VoiceMono);
    p.setPitchMode (casal::PitchA, casal::PitchScale);
    p.setPitchMode (casal::PitchB, casal::PitchScale);
    CHECK (! casal::ui::chordsAreHeard (p.playedSnapshot()));
    p.setPitchMode (casal::PitchB, casal::PitchChord);
    CHECK (casal::ui::chordsAreHeard (p.playedSnapshot()));
    p.setPitchMode (casal::PitchB, casal::PitchScale);
    auto voice = p.playedVoice();
    voice.on = true;
    voice.voiceMode = casal::VoiceChord;
    bank->setPinnedVoice (voice);
    CHECK (casal::ui::chordsAreHeard (p.playedSnapshot()));
    CHECK (! casal::ui::chordsAreHeard (p.snapshot())); // own data is still Notes
}

TEST (casal_compose_loop_cut_uses_rate_and_individual_chord_lengths)
{
    auto s = casal::Pattern::defaultSnapshot();
    s.chordSteps[0] = 8;
    s.chordSteps[1] = 4;
    auto cut = casal::ui::loopCut (s, 2.0);
    CHECK (cut.cell == 1 && cut.step == 8); // first unreachable step is the next chord's start
    cut = casal::ui::loopCut (s, 2.75);
    CHECK (cut.cell == 1 && cut.step == 11); // loop ends inside that chord
    cut = casal::ui::loopCut (s, 3.0);
    CHECK (cut.cell == 2 && cut.step == 12);
    cut = casal::ui::loopCut (s, casal::chordCycleBeats (s) + 2.0);
    CHECK (cut.cell == 1 && cut.step == casal::chordCycleSteps (s) + 8);
    s.rate = casal::Rate8;
    cut = casal::ui::loopCut (s, 4.0);
    CHECK (cut.cell == 1 && cut.step == 8);
}

TEST (casal_compose_voice_scope_can_select_each_state_directly_without_changing_parts)
{
    auto bank = std::make_unique<casal::PatternBank>();
    bank->slot (0).setVoiceMode (casal::VoiceChord);
    bank->slot (1).setVoiceMode (casal::VoiceMono);
    const auto own0 = bank->slot (0).snapshot(), own1 = bank->slot (1).snapshot();
    using Scope = casal::PatternBank::LockState;
    casal::ui::setVoiceScope (*bank, Scope::Pinned);
    bank->setActive (1);
    CHECK (bank->current().getVoiceMode() == casal::VoiceChord);
    casal::ui::setVoiceScope (*bank, Scope::InSong);
    CHECK (bank->lockState() == Scope::InSong && ! bank->pinnedVoice().on);
    CHECK (bank->current().getVoiceMode() == casal::VoiceChord);
    casal::ui::setVoiceScope (*bank, Scope::Open);
    CHECK (bank->current().getVoiceMode() == casal::VoiceMono);
    casal::ui::setVoiceScope (*bank, Scope::InSong);
    bank->setActive (0);
    CHECK (bank->current().getVoiceMode() == casal::VoiceMono);
    casal::ui::setVoiceScope (*bank, Scope::Pinned);
    CHECK (bank->lockState() == Scope::Pinned);
    casal::ui::setVoiceScope (*bank, Scope::Open);
    CHECK (bank->slot (0).snapshot() == own0 && bank->slot (1).snapshot() == own1);
}

TEST (casal_compose_discards_saved_role_but_preserves_the_visible_type_filter)
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("casal-compose-views", ".json");
    casal::browserviews::Views views;
    auto& filter = views[casal::browserviews::styles];
    filter.facets["Role"] = { "bass" };
    filter.facets["Type"] = { "Arpeggio" };
    filter.search = "warm";
    CHECK (casal::browserviews::save (views, file));
    const auto loaded = casal::browserviews::load (file);
    file.deleteFile();
    const auto& result = loaded[casal::browserviews::styles];
    CHECK (result.facets.count ("Role") == 0);
    CHECK (result.facets.at ("Type") == std::set<std::string> { "Arpeggio" });
    CHECK (result.search == "warm");
}

TEST (casal_lanes_auto_smooth_uses_the_played_voice_and_keeps_all_lane_data)
{
    auto bank = std::make_unique<casal::PatternBank>();
    auto& p = bank->current();
    p.setVoiceMode (casal::VoiceMono);
    p.setPitchMode (casal::PitchA, casal::PitchScale);
    p.setPitchMode (casal::PitchB, casal::PitchChord);
    p.setStep (casal::PitchA, 3, 9);
    p.setStep (casal::PitchB, 4, 12);
    p.setStep (casal::ProbAB, 3, 65);
    p.setLocked (casal::PitchB, 4, true);
    const auto own = p.snapshot();
    auto voice = p.playedVoice();
    voice.on = true;
    voice.voiceMode = casal::VoiceChord;
    voice.voiceLeading = true;
    bank->setPinnedVoice (voice);
    for (int lane = 0; lane < casal::kLanes; ++lane)
        CHECK (casal::ui::laneIsAutomatic (p.playedSnapshot(), lane) == (lane == casal::PitchA || lane == casal::ProbAB || lane == casal::PitchB));
    voice.voiceLeading = false;
    bank->setPinnedVoice (voice);
    for (int lane = 0; lane < casal::kLanes; ++lane) CHECK (! casal::ui::laneIsAutomatic (p.playedSnapshot(), lane));
    voice.voiceMode = casal::VoiceMono;
    voice.voiceLeading = true;
    bank->setPinnedVoice (voice);
    for (int lane = 0; lane < casal::kLanes; ++lane) CHECK (! casal::ui::laneIsAutomatic (p.playedSnapshot(), lane));
    bank->setPinnedVoice ({});
    CHECK (p.snapshot() == own);
}
