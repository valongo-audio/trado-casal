#include "check.h"
#include "ActivePartParam.h"
#include "CasalEngine.h"
#include "CasalFreeClock.h"
#include "CasalMusicData.h"
#include "CasalPartHandoff.h"
#include "CasalState.h"

#include <array>
#include <cmath>
#include <functional>
#include <vector>

using namespace casal;

namespace
{
struct TimedEvent
{
    int note = 0;
    bool on = false;
    long long sample = 0;
    double ppq = 0.0;
};

// Simple 1-bar quarter-note pattern playing a single scale degree (`degree`: 0 = C3 (48), 2 = E3 (52), 4 = G3 (55)).
Snapshot makeDegreePattern (int degree)
{
    auto s = Pattern::emptySnapshot();
    s.root = 0;  // C
    s.mode = 0;  // Major
    s.rate = 2;  // 1/16 (4 steps/beat -> 16 steps/bar)
    s.voiceMode = VoiceMono;
    s.pitchMode = { PitchScale, PitchScale };
    s.registerLow = 48;
    s.registerHigh = 72;
    s.chordLength = 1;
    s.stepsPerChord = 16;
    s.chordDegree[0] = 0;
    s.chordQuality[0] = 0;
    s.chordSteps[0] = 0;
    s.length[Gate] = 4;
    s.steps[Gate][0] = 1;
    s.length[PitchA] = 1;
    s.steps[PitchA][0] = (uint8_t) degree;
    return s;
}

void assertPairedNotes (const std::vector<TimedEvent>& events)
{
    std::array<int, 128> open {};

    for (const auto& e : events)
    {
        CHECK (e.note >= 0 && e.note < 128);
        if (e.on)
            open[(size_t) e.note] += 1;
        else
            open[(size_t) e.note] -= 1;
        CHECK (open[(size_t) e.note] >= 0);
    }

    for (int n = 0; n < 128; ++n)
        CHECK (open[(size_t) n] == 0);
}

// Runs `CasalEngine` + `PartHandoff` + `FreeClock` across blocks with a callback invoked before each block
// to simulate host `ActivePartParameter::setValue` calls.
std::vector<TimedEvent> runBlocks (PatternBank& bank, PartHandoff& handoff, int numBlocks, int blockSamples,
                                   const std::function<HostBlock (int blockIdx, double blockPpq)>& hostForBlock,
                                   const std::function<void (int blockIdx, const HostBlock& hb)>& beforeBlock)
{
    constexpr double kSr = 48000.0;
    constexpr double kBpm = 120.0;
    constexpr double kPpqPerSample = kBpm / (60.0 * kSr);
    const double blockPpq = blockSamples * kPpqPerSample;

    Engine engine;
    RecallState recall;
    FreeClock freeClock;
    const auto shapes = factoryShapes();
    std::array<Event, Engine::kMaxEvents> scratch {};
    std::vector<TimedEvent> out;

    for (int b = 0; b < numBlocks; ++b)
    {
        const HostBlock hb = hostForBlock (b, blockPpq);
        if (beforeBlock)
            beforeBlock (b, hb);

        const auto step = freeClock.advance (bank.getClockMode(), hb);
        const bool clocked = hb.playing && kPpqPerSample > 0.0;
        handoff.take (bank, recall, clocked, hb.ppq, step.ppq, 4.0,
                      hb.looping, hb.hasLoop, hb.loopStart, hb.loopEnd);

        Transport t;
        t.playing = hb.playing;
        t.ppq = step.ppq;
        t.bpm = kBpm;
        processBlockWithRecall (engine, bank, recall, shapes, t, kSr, blockSamples, scratch.data(),
                                [&] (const Event& e, int sampleInBlock)
                                {
                                    out.push_back ({ e.note, e.on, (long long) b * blockSamples + sampleInBlock,
                                                     step.ppq + sampleInBlock * kPpqPerSample });
                                });
        handoff.publish (recall);
    }

    // Stop block to flush any trailing note-offs for paired-note audit.
    HostBlock stop;
    stop.playing = false;
    const auto stopStep = freeClock.advance (bank.getClockMode(), stop);
    handoff.take (bank, recall, false, stop.ppq, stopStep.ppq, 4.0, false, false, 0.0, 0.0);
    Transport tStop;
    tStop.playing = false;
    tStop.bpm = kBpm;
    processBlockWithRecall (engine, bank, recall, shapes, tStop, kSr, blockSamples, scratch.data(),
                            [&] (const Event& e, int sampleInBlock)
                            {
                                out.push_back ({ e.note, e.on, (long long) numBlocks * blockSamples + sampleInBlock, 0.0 });
                            });
    handoff.publish (recall);
    return out;
}
} // namespace

TEST (casal_active_part_on_bar_line_switches_immediately_even_with_recall_off)
{
    PatternBank bank;
    bank.slot (0).load (makeDegreePattern (0)); // C4 = 60
    bank.slot (1).load (makeDegreePattern (2)); // E4 = 64
    bank.setActive (0);
    bank.setRecallMode (RecallOff); // host automation works even when MIDI recall is Off

    PartHandoff handoff;
    // 480 samples @ 48 kHz, 120 BPM = 0.02 beats/block -> 200 blocks/bar, 400 blocks = 2 bars.
    bool fired = false;
    const auto events = runBlocks (bank, handoff, 400, 480,
        [] (int b, double blockPpq)
        {
            HostBlock hb;
            hb.playing = true;
            hb.ppq = b * blockPpq;
            hb.blockPpq = blockPpq;
            return hb;
        },
        [&] (int b, const HostBlock&)
        {
            // Automation step right ON bar 2 (ppq == 4.0 at block 200).
            if (! fired && b == 200)
            {
                fired = true;
                handoff.askNextBar (activepart::normalisedToSlot (activepart::slotToNormalised (1)));
            }
        });

    assertPairedNotes (events);

    const int kNoteC = 48;
    const int kNoteE = 52;
    const int kNoteG = 55;
    (void) kNoteG;

    int bar1C = 0, bar2C = 0, bar2E = 0;
    for (const auto& e : events)
    {
        if (! e.on)
            continue;
        if (e.ppq < 4.0 - 1e-6 && e.note == kNoteC)
            ++bar1C;
        else if (e.ppq >= 4.0 - 1e-6 && e.note == kNoteC)
            ++bar2C;
        else if (e.ppq >= 4.0 - 1e-6 && e.note == kNoteE)
            ++bar2E;
    }

    CHECK (bar1C == 4);
    CHECK (bar2C == 0);
    CHECK (bar2E == 4);
    CHECK (bank.getActive() == 1);
    CHECK (handoff.waiting() == -1);
    CHECK (handoff.requestedPart (bank.getActive()) == 1);
}

TEST (casal_active_part_mid_bar_waits_for_next_bar_and_cancels_when_returning_to_active)
{
    PatternBank bank;
    bank.slot (0).load (makeDegreePattern (0)); // C4 = 60
    bank.slot (1).load (makeDegreePattern (2)); // E4 = 64
    bank.slot (2).load (makeDegreePattern (4)); // G4 = 67
    bank.setActive (0);
    bank.setRecallMode (RecallOff);

    PartHandoff handoff;
    // 600 blocks = 3 bars (0..12 beats). Automation fires mid-bar 2 at beat 5.0 (block 250).
    // Redundant host setValue on block 260 must NOT disturb the pending switch.
    bool sawRequestedPending = false;
    const auto events = runBlocks (bank, handoff, 600, 480,
        [] (int b, double blockPpq)
        {
            HostBlock hb;
            hb.playing = true;
            hb.ppq = b * blockPpq;
            hb.blockPpq = blockPpq;
            return hb;
        },
        [&] (int b, const HostBlock&)
        {
            if (b == 250)
            {
                handoff.askNextBar (1);
                sawRequestedPending = handoff.requestedPart (bank.getActive()) == 1 && bank.getActive() == 0;
            }
            else if (b == 260)
            {
                // Simulates CasalActivePartParameter::setValue guarding redundant updates:
                const int target = 1;
                if (target != handoff.requestedPart (bank.getActive()))
                    handoff.askNextBar (target);
            }
        });

    assertPairedNotes (events);
    CHECK (sawRequestedPending);

    int bar2E = 0, bar3C = 0, bar3E = 0;
    for (const auto& e : events)
    {
        if (! e.on)
            continue;
        if (e.ppq < 8.0 - 1e-6 && e.note == 52)
            ++bar2E;
        else if (e.ppq >= 8.0 - 1e-6 && e.note == 48)
            ++bar3C;
        else if (e.ppq >= 8.0 - 1e-6 && e.note == 52)
            ++bar3E;
    }

    CHECK (bar2E == 0);
    CHECK (bar3C == 0);
    CHECK (bar3E == 4);

    // Cancelling back to the currently active part mid-bar drops the pending change cleanly.
    bank.setActive (0);
    PartHandoff cancelHandoff;
    const auto cancelEvents = runBlocks (bank, cancelHandoff, 600, 480,
        [] (int b, double blockPpq)
        {
            HostBlock hb;
            hb.playing = true;
            hb.ppq = b * blockPpq;
            hb.blockPpq = blockPpq;
            return hb;
        },
        [&] (int b, const HostBlock&)
        {
            if (b == 250)
                cancelHandoff.askNextBar (2); // ask Part 3 mid-bar 2
            else if (b == 300)
                cancelHandoff.askNextBar (0); // host returns to Part 1 before bar 3
        });

    assertPairedNotes (cancelEvents);
    int g4Hits = 0;
    for (const auto& e : cancelEvents)
        if (e.on && e.note == 55)
            ++g4Hits;

    CHECK (g4Hits == 0);
    CHECK (bank.getActive() == 0);
    CHECK (cancelHandoff.waiting() == -1);
}

TEST (casal_active_part_handles_loop_wrap_in_host_mode_and_free_mode)
{
    // 1) Host mode, 4-bar loop [0, 16): automation fires in bar 4 (beat 13.0) -> enters at the loop wrap!
    {
        PatternBank bank;
        bank.slot (0).load (makeDegreePattern (0)); // C4 = 60
        bank.slot (1).load (makeDegreePattern (2)); // E4 = 64
        bank.setActive (0);
        bank.setClockMode (ClockHost);

        PartHandoff handoff;
        // 800 blocks = 16 beats (1 loop pass); run 1000 blocks (20 beats, 1 bar into second pass).
        const auto events = runBlocks (bank, handoff, 1000, 480,
            [] (int b, double blockPpq)
            {
                HostBlock hb;
                hb.playing = true;
                hb.ppq = std::fmod (b * blockPpq, 16.0);
                hb.blockPpq = blockPpq;
                hb.looping = true;
                hb.hasLoop = true;
                hb.loopStart = 0.0;
                hb.loopEnd = 16.0;
                return hb;
            },
            [&] (int b, const HostBlock&)
            {
                if (b == 650) // beat 13.0 (bar 4 beat 2)
                    handoff.askNextBar (1);
            });

        assertPairedNotes (events);
        int secondPassE = 0, secondPassC = 0;
        for (const auto& e : events)
        {
            if (! e.on)
                continue;
            if (e.sample >= 800LL * 480)
            {
                if (e.note == 52)
                    ++secondPassE;
                else if (e.note == 48)
                    ++secondPassC;
            }
        }
        CHECK (secondPassC == 0);
        CHECK (secondPassE == 4);
    }

    // 2) Free mode, 4-bar loop [0, 16): automation fires right at loop wrap (effective ppq 16.0) -> immediate on bar 5!
    {
        PatternBank bank;
        bank.slot (0).load (makeDegreePattern (0)); // C4 = 60
        bank.slot (1).load (makeDegreePattern (2)); // E4 = 64
        bank.setActive (0);
        bank.setClockMode (ClockFree);

        PartHandoff handoff;
        const auto events = runBlocks (bank, handoff, 1000, 480,
            [] (int b, double blockPpq)
            {
                HostBlock hb;
                hb.playing = true;
                hb.ppq = std::fmod (b * blockPpq, 16.0);
                hb.blockPpq = blockPpq;
                hb.looping = true;
                hb.hasLoop = true;
                hb.loopStart = 0.0;
                hb.loopEnd = 16.0;
                return hb;
            },
            [&] (int b, const HostBlock&)
            {
                if (b == 800) // host wraps to 0.0, free clock is at 16.0 (exact bar line)
                    handoff.askNextBar (1);
            });

        assertPairedNotes (events);
        int bar5E = 0, bar5C = 0;
        for (const auto& e : events)
        {
            if (! e.on)
                continue;
            if (e.sample >= 800LL * 480)
            {
                if (e.note == 52)
                    ++bar5E;
                else if (e.note == 48)
                    ++bar5C;
            }
        }
        CHECK (bar5C == 0);
        CHECK (bar5E == 4);
    }
}

TEST (casal_active_part_stopped_and_state_round_trip)
{
    PatternBank bank;
    PartHandoff handoff;

    // Stopped: askNextBar takes effect immediately on a stopped block, or via cancel + setActive.
    handoff.askNextBar (activepart::normalisedToSlot (activepart::slotToNormalised (23)));
    CHECK (handoff.requestedPart (bank.getActive()) == 23);

    // State saved even while waiting preserves the requested part (matches ActivePartParameter::getValue()).
    auto snap = bank.snapshot();
    snap.active = handoff.requestedPart (snap.active);
    auto xml = writeState (snap);
    CHECK (xml != nullptr);
    const auto restored = readState (xml.get());
    CHECK (restored.has_value());
    CHECK (restored->active == 23);

    // Stopped take() applies immediately to bank.
    RecallState r;
    handoff.take (bank, r, false, 0.0, 0.0, 4.0, false, false, 0.0, 0.0);
    handoff.publish (r);
    CHECK (bank.getActive() == 23);
    CHECK (handoff.waiting() == -1);
    CHECK (handoff.requestedPart (bank.getActive()) == 23);
}
