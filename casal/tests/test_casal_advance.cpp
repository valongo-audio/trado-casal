#include "check.h"

#include "CasalEngine.h"
#include "CasalMusicData.h"
#include "CasalState.h"

#include <algorithm>
#include <map>
#include <random>
#include <vector>

// Advance modes: Reset counts the pattern from a step that a note chooses; MIDI plays one step per note (tests of that part follow it).

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;
constexpr double kBpm = 120.0;
constexpr double kStepSamples = 6000.0; // 1/16 at 120 bpm: a quarter note is 24000 samples

struct Played { long long sample; casal::Event e; };

// Plays `beats` beats through processBlockWithRecall. `resetAtPpq` (>= 0) sends a Reset note at that position, as the processor does for the
// block that contains it.
std::vector<Played> playWithReset (casal::PatternBank& bank, double beats, double resetAtPpq = -1.0, casal::RecallState* keep = nullptr)
{
    casal::Engine engine;
    casal::RecallState local;
    auto& r = keep != nullptr ? *keep : local;
    std::vector<Played> all;
    casal::Event scratch[casal::Engine::kMaxEvents];
    const double ppqPerBlock = kBlock * kBpm / 60.0 / kSampleRate;
    long long base = 0;
    bool sent = false;
    for (double ppq = 0.0; ppq < beats; ppq += ppqPerBlock, base += kBlock)
    {
        if (resetAtPpq >= 0.0 && ! sent && resetAtPpq < ppq + ppqPerBlock)
        {
            casal::resetRequest (bank, r, true, resetAtPpq);
            sent = true;
        }
        casal::processBlockWithRecall (engine, bank, r, casal::factoryShapes(), { true, ppq, kBpm }, kSampleRate, kBlock, scratch,
                                       [&] (const casal::Event& e, int sample) { all.push_back ({ base + sample, e }); });
    }
    return all;
}

// One note on every fourth step: [1, 0, 0, 0] with a length of 4.
void everyFourth (casal::PatternBank& bank)
{
    auto s = casal::Pattern::emptySnapshot();
    s.length[casal::Gate] = 4;
    s.steps[casal::Gate][0] = 1;
    bank.slot (0).load (s);
}

// The steps (of 1/16 at 120 bpm) where a note starts, below `limit` (the last block of a run can reach a step past the end).
std::vector<long long> noteOnSteps (const std::vector<Played>& played, long long limit = 16)
{
    std::vector<long long> steps;
    for (const auto& p : played)
        if (p.e.on && ! p.e.cc && std::llround ((double) p.sample / kStepSamples) < limit)
            steps.push_back (std::llround ((double) p.sample / kStepSamples));
    return steps;
}
} // namespace

TEST (casal_reset_counts_the_pattern_from_the_step_after_the_note)
{
    casal::PatternBank bank;
    everyFourth (bank);

    // Without a reset the hits are on steps 0, 4, 8, 12.
    CHECK ((noteOnSteps (playWithReset (bank, 4.0)) == std::vector<long long> { 0, 4, 8, 12 }));

    // A Reset note at step 6.4 (beat 1.6): the next step that starts, 7, becomes step 0 of the pattern. 0 and 4 played; 8 does not; then 7, 11, 15.
    casal::RecallState r;
    const auto played = playWithReset (bank, 4.0, 1.6, &r);
    CHECK ((noteOnSteps (played) == std::vector<long long> { 0, 4, 7, 11, 15 }));
    CHECK (r.origin == 7 && r.resetStep == -1);

    // Every noteOn is paired.
    int on = 0, off = 0;
    for (const auto& p : played)
        (p.e.on ? on : off)++;
    CHECK (on == off);

    // A note exactly on a step takes that step (beat 1.5 is step 6).
    CHECK ((noteOnSteps (playWithReset (bank, 4.0, 1.5)) == std::vector<long long> { 0, 4, 6, 10, 14 }));
}

TEST (casal_reset_restarts_the_dice_swing_and_lanes_like_a_fresh_start)
{
    casal::PatternBank bank;
    auto s = casal::Pattern::emptySnapshot();
    s.length[casal::Gate] = 8;
    s.steps[casal::Gate].fill (1);
    s.laneOn[casal::Chance] = true;
    s.length[casal::Chance] = 8;
    s.steps[casal::Chance].fill (50);
    s.seed = 77;
    s.swing = 62;
    bank.slot (0).load (s);

    // Steps that sound with a fresh start; after a reset at step 7, every step k sounds exactly when step k - 7 did.
    const auto fresh = noteOnSteps (playWithReset (bank, 4.0), 16);
    const auto after = playWithReset (bank, 6.0, 1.6);
    const auto afterSteps = noteOnSteps (after, 24);
    CHECK (fresh.size() > 4);
    const auto has = [] (const std::vector<long long>& v, long long step) { return std::find (v.begin(), v.end(), step) != v.end(); };
    bool restarted = true;
    for (long long k = 7; k < 23; ++k)
        restarted = restarted && has (afterSteps, k) == has (fresh, k - 7 < 16 ? k - 7 : -1000);
    // (steps 7..22 of the run map to 0..15 of the fresh one)
    CHECK (restarted);
    for (long long k = 0; k < 7; ++k) // and until the reset it is the host clock as ever
        CHECK (has (afterSteps, k) == has (fresh, k));

    // Swing follows the step of the pattern, not of the host: step 7 (step 0 of the pattern) is straight, step 8 (step 1) is late.
    long long at7 = -1, at8 = -1;
    for (const auto& p : after)
        if (p.e.on && ! p.e.cc && p.sample >= 7 * 6000 && p.sample < 9 * 6000)
        {
            if (p.sample < 8 * 6000 && at7 < 0) at7 = p.sample;
            if (p.sample >= 8 * 6000 && at8 < 0) at8 = p.sample;
        }
    if (at7 >= 0)
        CHECK (std::abs (at7 - 7 * 6000) <= 1);
    if (at8 >= 0)
        CHECK (std::abs (at8 - (8 * 6000 + 1440)) <= 1); // (62 - 50) / 50 of a 6000-sample step; the engine floors the sample
}

TEST (casal_reset_is_ignored_when_stopped_and_forgotten_on_stop)
{
    casal::PatternBank bank;
    everyFourth (bank);
    casal::RecallState r;
    casal::resetRequest (bank, r, false, 1.6);
    CHECK (r.resetStep == -1 && r.origin == 0);

    casal::resetRequest (bank, r, true, 1.6);
    CHECK (r.resetStep == 7);
    casal::Engine engine;
    casal::Event scratch[casal::Engine::kMaxEvents];
    casal::processBlockWithRecall (engine, bank, r, casal::factoryShapes(), { false, 0.0, kBpm }, kSampleRate, kBlock, scratch, [] (const casal::Event&, int) {});
    CHECK (r.resetStep == -1 && r.origin == 0); // a stopped transport clears a pending reset and the origin
}

TEST (casal_advance_notes_are_the_ones_recall_and_transpose_do_not_use)
{
    // Everything is free with recall and transpose off.
    CHECK (casal::isAdvanceNote (24, false, 24, false, 36, 60) && casal::isAdvanceNote (48, false, 24, false, 36, 60));
    // Recall on: the 32 notes from 0 (0..31) are parts. Transpose or follow on: 36..60 transposes. The rest advance.
    CHECK (! casal::isAdvanceNote (0, true, 0, false, 36, 60) && ! casal::isAdvanceNote (31, true, 0, false, 36, 60));
    CHECK (casal::isAdvanceNote (32, true, 0, false, 36, 60) && casal::isAdvanceNote (0, false, 0, true, 36, 60));
    CHECK (! casal::isAdvanceNote (36, false, 0, true, 36, 60) && ! casal::isAdvanceNote (60, true, 0, true, 36, 60));
    CHECK (casal::isAdvanceNote (61, true, 0, true, 36, 60) && casal::isAdvanceNote (35, true, 0, true, 36, 60));
}

TEST (casal_state_carries_the_advance_mode)
{
    casal::PatternBank bank;
    bank.setAdvMode (casal::AdvReset);
    const auto xml = casal::writeState (bank.snapshot());
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value() && back->advMode == casal::AdvReset);
    casal::PatternBank other;
    other.load (*back);
    CHECK (other.getAdvMode() == casal::AdvReset);

    auto bad = casal::writeState (bank.snapshot());
    bad->setAttribute ("advMode", 3);
    CHECK (! casal::readState (bad.get()).has_value());
    bad->removeAttribute ("advMode");
    CHECK (! casal::readState (bad.get()).has_value());
}

#include "CasalAdvance.h"

namespace
{
struct Out { long long sample; casal::Event e; };

// A MIDI-advance rig: triggers at absolute samples, blocks of 512 at 120 bpm / 48 kHz (a 1/16 step is 6000 samples), everything collected.
struct Rig
{
    casal::Engine engine;
    casal::MidiAdvance advance;
    casal::Event scratch[casal::Engine::kMaxEvents] {};
    std::vector<Out> out;
    long long blockStart = 0;

    void block (const casal::Pattern& p, const std::vector<int>& triggersInBlock = {})
    {
        casal::Transport t { true, 0.0, kBpm };
        for (int s : triggersInBlock)
            advance.trigger (engine, p, casal::factoryShapes(), t, kSampleRate, s, scratch);
        advance.flush (kBlock, [&] (const casal::Event& e, int sample) { out.push_back ({ blockStart + sample, e }); });
        blockStart += kBlock;
    }

    // Plays blocks until `sample` has passed, with a trigger at each absolute sample of `at` (ascending).
    void runTo (const casal::Pattern& p, long long sample, std::vector<long long> at = {})
    {
        size_t next = 0;
        while (blockStart < sample)
        {
            std::vector<int> here;
            while (next < at.size() && at[next] < blockStart + kBlock)
                here.push_back ((int) (at[next++] - blockStart));
            block (p, here);
        }
    }

    void stop()
    {
        advance.stopAll ([&] (const casal::Event& e, int sample) { out.push_back ({ blockStart + sample, e }); });
    }

    std::vector<Out> ons() const { std::vector<Out> v; for (const auto& o : out) if (o.e.on && ! o.e.cc) v.push_back (o); return v; }
    std::vector<Out> offs() const { std::vector<Out> v; for (const auto& o : out) if (! o.e.on && ! o.e.cc) v.push_back (o); return v; }
};

// Every step sounds; Pitch A walks degrees 0, 2, 4, 5 of C major: the notes 48, 52, 55, 57 (C3 = 48 is degree 0).
void walk (casal::Pattern& p)
{
    auto s = casal::Pattern::emptySnapshot();
    s.mode = 0;
    s.length[casal::Gate] = 4;
    s.steps[casal::Gate].fill (1);
    s.length[casal::PitchA] = 4;
    const int degrees[4] = { 0, 2, 4, 5 };
    for (int i = 0; i < 4; ++i)
        s.steps[casal::PitchA][(size_t) i] = (uint8_t) degrees[i];
    p.load (s);
}
} // namespace

TEST (casal_midi_advance_plays_the_next_step_when_the_note_arrives)
{
    casal::Pattern p;
    walk (p);
    Rig rig;
    rig.runTo (p, 40000, { 100, 20000, 31000 });
    const auto ons = rig.ons(), offs = rig.offs();
    CHECK (ons.size() == 3 && offs.size() == 3);
    // Each note starts at its trigger, with the next degree of the pattern: 48, 52, 55.
    CHECK (ons[0].sample == 100 && ons[1].sample == 20000 && ons[2].sample == 31000);
    CHECK (ons[0].e.note == 48 && ons[1].e.note == 52 && ons[2].e.note == 55);
    // The gate is the pattern's 80 % of a step: 4800 samples (the engine floors the sample).
    CHECK (std::abs (offs[0].sample - (100 + 4800)) <= 1 && std::abs (offs[1].sample - (20000 + 4800)) <= 1);
}

TEST (casal_midi_advance_cuts_the_previous_step_and_wraps_round_the_pattern)
{
    casal::Pattern p;
    walk (p);
    Rig rig;
    // Five triggers 1000 samples apart: each cuts the one before (its gate would last 4800), and the fifth plays step 0 again.
    rig.runTo (p, 12000, { 100, 1100, 2100, 3100, 4100 });
    const auto ons = rig.ons(), offs = rig.offs();
    CHECK (ons.size() == 5 && offs.size() == 5);
    CHECK (ons[4].e.note == ons[0].e.note);                                   // step 4 is step 0 of a pattern of 4
    for (size_t i = 0; i + 1 < ons.size(); ++i)
        CHECK (offs[i].sample == ons[i + 1].sample && offs[i].e.note == ons[i].e.note); // ended where the next began
    // At the same sample the off comes before the on.
    bool offFirst = true;
    for (size_t i = 0; i < rig.out.size(); ++i)
        for (size_t j = i + 1; j < rig.out.size(); ++j)
            if (rig.out[i].sample == rig.out[j].sample && rig.out[i].e.on && ! rig.out[j].e.on)
                offFirst = false;
    CHECK (offFirst);
}

TEST (casal_midi_advance_ignores_swing_and_hold_and_keeps_ratchet)
{
    auto s = casal::Pattern::emptySnapshot();
    s.length[casal::Gate] = 4;
    s.steps[casal::Gate].fill (1);
    s.swing = 70;
    s.laneOn[casal::Hold] = true;
    s.length[casal::Hold] = 4;
    s.steps[casal::Hold].fill (1);
    s.laneOn[casal::Ratchet] = true;
    s.length[casal::Ratchet] = 4;
    s.steps[casal::Ratchet][1] = 2; // step 1 repeats twice
    casal::Pattern p;
    p.load (s);

    Rig rig;
    rig.runTo (p, 30000, { 1000, 9000 });
    const auto ons = rig.ons(), offs = rig.offs();
    // Step 0: one note at the trigger. Step 1 (an odd step, swung in Clock mode): at the trigger, and a second repeat half a step later.
    CHECK (ons.size() == 3 && ons[0].sample == 1000 && ons[1].sample == 9000);
    CHECK (std::abs (ons[2].sample - (9000 + 3000)) <= 1);
    // Tied in Clock mode, here every note ends: three offs.
    CHECK (offs.size() == 3);
}

TEST (casal_midi_advance_chords_with_strum_never_leave_a_note_open)
{
    auto s = casal::Pattern::emptySnapshot();
    s.length[casal::Gate] = 1;
    s.steps[casal::Gate][0] = 1;
    s.voiceMode = casal::VoiceChord;
    s.voicing = casal::factoryMusic().voicings.indexOf ("closed");
    s.strum = 1 + casal::factoryMusic().strums.indexOf ("slow-down");
    s.chordQuality[0] = (uint8_t) (1 + casal::factoryQualities().indexOf ("7"));
    casal::Pattern p;
    p.load (s);

    Rig rig;
    rig.runTo (p, 30000, { 500, 18000 });
    auto ons = rig.ons(), offs = rig.offs();
    CHECK (ons.size() == 8 && offs.size() == 8);          // two chords of four notes
    CHECK (ons[0].sample == 500 && ons[3].sample > ons[0].sample + 80 * 48 / 2); // the strum spreads the notes (30 ms steps)

    // A new trigger arrives while a strum is still spreading: the notes that have not started never do, and nothing stays open.
    Rig rig2;
    rig2.runTo (p, 30000, { 500, 700 });
    int on = 0, off = 0;
    for (const auto& o : rig2.out)
        (o.e.on ? on : off)++;
    CHECK (on == off);
    rig2.stop();
}

TEST (casal_midi_advance_stop_closes_notes_and_starts_over)
{
    casal::Pattern p;
    walk (p);
    Rig rig;
    rig.runTo (p, 3000, { 100, 1100 }); // two steps played, the second still sounding
    CHECK (rig.advance.nextStep() == 2 && rig.advance.lastStep() == 1);
    rig.stop();
    const auto ons = rig.ons(), offs = rig.offs();
    CHECK (ons.size() == 2 && offs.size() == 2 && offs.back().e.note == ons.back().e.note);
    CHECK (rig.advance.nextStep() == 0 && rig.advance.lastStep() == -1);
    rig.runTo (p, 8000, { 5000 });                                  // the next note plays step 0 again
    CHECK (rig.ons().back().e.note == 48);
}

TEST (casal_midi_advance_random_triggers_keep_every_note_paired)
{
    auto s = casal::Pattern::emptySnapshot();
    s.length[casal::Gate] = 5;
    s.steps[casal::Gate].fill (1);
    s.laneOn[casal::Ratchet] = true;
    s.length[casal::Ratchet] = 3;
    s.steps[casal::Ratchet][0] = 3; s.steps[casal::Ratchet][1] = 1; s.steps[casal::Ratchet][2] = 2;
    s.voiceMode = casal::VoiceChord;
    s.strum = 1 + casal::factoryMusic().strums.indexOf ("human");
    casal::Pattern p;
    p.load (s);

    Rig rig;
    std::mt19937 rng (5);
    std::vector<long long> at;
    for (long long t = 300; t < 400000; t += 200 + (long long) (rng() % 9000))
        at.push_back (t);
    rig.runTo (p, 420000, at);
    rig.stop();
    std::map<int, int> open;
    bool never = true;
    for (const auto& o : rig.out)
        if (! o.e.cc)
        {
            open[o.e.note] += o.e.on ? 1 : -1;
            never = never && open[o.e.note] >= 0 && open[o.e.note] <= 1;
        }
    bool closed = true;
    for (const auto& kv : open)
        closed = closed && kv.second == 0;
    CHECK (never && closed && rig.out.size() > 100);
}
