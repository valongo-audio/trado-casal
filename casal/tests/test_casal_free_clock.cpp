#include "check.h"

#include "CasalCycle.h"
#include "CasalEngine.h"
#include "CasalFreeClock.h"
#include "CasalMusicData.h"
#include "CasalPartHandoff.h"

#include <array>
#include <cmath>
#include <vector>

namespace
{
// Builds a 5-bar chord progression (C, Dm, Em, F, G in C major — 1 bar = 16 1/16 steps per chord) playing one note per bar on step 0.
casal::Snapshot fiveBarChordPattern (bool tieAcrossBar4)
{
    auto s = casal::Pattern::emptySnapshot();
    s.root = 0;  // C
    s.mode = 0;  // Major
    s.rate = 2;  // 1/16 (4 steps/beat -> 16 steps/bar)
    s.voiceMode = casal::VoiceMono;
    s.pitchMode = { casal::PitchChord, casal::PitchScale };
    s.registerLow = 48;
    s.registerHigh = 72;
    s.chordLength = 5;
    s.stepsPerChord = 16; // 1 bar per chord -> 5 bars = 20 beats
    for (int i = 0; i < 5; ++i)
    {
        s.chordDegree[(size_t) i] = (uint8_t) i; // I, ii, iii, IV, V -> roots C, D, E, F, G
        s.chordQuality[(size_t) i] = 0;          // Auto (diatonic)
        s.chordSteps[(size_t) i] = 0;
    }
    s.length[casal::Gate] = 16;
    s.length[casal::PitchA] = 16;
    s.steps[casal::Gate][0] = 1;
    s.steps[casal::PitchA][0] = 0; // chord root
    if (tieAcrossBar4)
    {
        // Play the same pitch (scale degree 0 = C) on step 15 held into step 0 of the next bar: when crossing bar 4 -> 5 on a 4-bar
        // loop, Free mode must keep the tie unbroken (no noteOff / retrigger at the wrap), whereas a jump would close held notes.
        s.pitchMode = { casal::PitchScale, casal::PitchScale };
        s.laneOn[casal::Hold] = true;
        s.length[casal::Hold] = 16;
        s.steps[casal::Gate][15] = 1;
        s.steps[casal::Hold][15] = 1;
        s.steps[casal::PitchA][15] = 0;
    }
    return s;
}

struct NoteAudit
{
    std::array<int, 128> active {};
    int orphanOffs = 0;
    int totalOn = 0;
    int totalOff = 0;
    std::vector<int> onNotes;

    void record (const casal::Event& e)
    {
        if (e.cc || e.bend || e.note < 0 || e.note >= 128)
            return;
        if (e.on)
        {
            ++active[(size_t) e.note];
            ++totalOn;
            onNotes.push_back (e.note);
        }
        else
        {
            if (active[(size_t) e.note] > 0)
                --active[(size_t) e.note];
            else
                ++orphanOffs;
            ++totalOff;
        }
    }

    int heldCount() const
    {
        int n = 0;
        for (int c : active)
            n += c;
        return n;
    }
};
} // namespace

TEST (casal_free_clock_5_bar_chords_advance_across_4_bar_host_loop_with_paired_notes)
{
    const auto shapes = casal::factoryShapes();
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0; // 2 beats/sec
    constexpr int block = 240;    // 5 ms = 0.01 beats (400 blocks per bar, exact on bar boundaries)
    const double blockPpq = block * (bpm / 60.0 / sr);

    const auto runLoop = [&] (int clockMode, double loopStart, double loopEnd, bool overshoot)
    {
        casal::PatternBank bank;
        bank.slot (0).load (fiveBarChordPattern (false));
        casal::Engine engine;
        casal::RecallState recall;
        casal::FreeClock freeClock;
        std::array<casal::Event, casal::Engine::kMaxEvents> events {};
        NoteAudit audit;

        const double span = loopEnd - loopStart;
        double hostPpq = loopStart;
        // 8 bars = 32 beats -> 3200 blocks
        for (int i = 0; i < 3200; ++i)
        {
            casal::HostBlock hb;
            hb.playing = true;
            hb.ppq = hostPpq;
            hb.blockPpq = blockPpq;
            hb.looping = true;
            hb.hasLoop = true;
            hb.loopStart = loopStart;
            hb.loopEnd = loopEnd;

            const auto step = freeClock.advance (clockMode, hb);
            casal::Transport t;
            t.playing = true;
            t.ppq = step.ppq;
            t.bpm = bpm;
            casal::processBlockWithRecall (engine, bank, recall, shapes, t, sr, block, events.data(),
                                           [&] (const casal::Event& e, int) { audit.record (e); });

            hostPpq += blockPpq;
            if (hostPpq >= loopEnd - 1e-9)
            {
                if (overshoot)
                    hostPpq = loopStart + (hostPpq - loopEnd) + 0.005; // simulate slight host overshoot
                else
                    hostPpq = loopStart;
            }
            if (hostPpq >= loopStart + span - 1e-9)
                hostPpq = loopStart;
        }
        // Stop cleanly at the end and verify every noteOn has a matching noteOff.
        casal::Transport stopped;
        stopped.playing = false;
        stopped.bpm = bpm;
        casal::processBlockWithRecall (engine, bank, recall, shapes, stopped, sr, block, events.data(),
                                       [&] (const casal::Event& e, int) { audit.record (e); });
        return audit;
    };

    // Host mode on a 4-bar loop [0, 16]: chords repeat bars 1..4 (C, D, E, F, C, D, E, F) — the 5th chord (G) never sounds.
    const auto hostAudit = runLoop (casal::ClockHost, 0.0, 16.0, false);
    CHECK (hostAudit.orphanOffs == 0 && hostAudit.heldCount() == 0 && hostAudit.totalOn == hostAudit.totalOff);
    CHECK (hostAudit.onNotes.size() == 8);
    if (hostAudit.onNotes.size() == 8)
    {
        const int expectedHost[8] = { 0, 2, 4, 5, 0, 2, 4, 5 }; // pitch classes C, D, E, F twice
        for (size_t i = 0; i < 8; ++i)
            CHECK (hostAudit.onNotes[i] % 12 == expectedHost[i]);
    }

    // Free mode on [0, 16] (exact wrap), [0, 16] (with overshoot), and non-zero loop [16, 32]: all 5 chords play in order!
    const int expectedFree[8] = { 0, 2, 4, 5, 7, 0, 2, 4 }; // C, D, E, F, G, C, D, E
    for (int variant = 0; variant < 3; ++variant)
    {
        const double start = variant == 2 ? 16.0 : 0.0;
        const double end = start + 16.0;
        const bool overshoot = variant == 1;
        const auto freeAudit = runLoop (casal::ClockFree, start, end, overshoot);
        CHECK (freeAudit.orphanOffs == 0 && freeAudit.heldCount() == 0 && freeAudit.totalOn == freeAudit.totalOff);
        CHECK (freeAudit.onNotes.size() == 8);
        if (freeAudit.onNotes.size() == 8)
            for (size_t i = 0; i < 8; ++i)
                CHECK (freeAudit.onNotes[i] % 12 == expectedFree[i]);
    }
}

TEST (casal_free_clock_keeps_ties_across_loop_wrap_and_resyncs_cleanly_on_manual_seek)
{
    const auto shapes = casal::factoryShapes();
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr int block = 240; // 0.01 beats
    const double blockPpq = block * (bpm / 60.0 / sr);

    // 1. Hold note spanning bar 4 step 15 -> bar 5 step 0 across a 4-bar loop wrap: Free mode keeps it unbroken.
    {
        casal::PatternBank bank;
        bank.slot (0).load (fiveBarChordPattern (true));
        casal::Engine engine;
        casal::RecallState recall;
        casal::FreeClock freeClock;
        std::array<casal::Event, casal::Engine::kMaxEvents> events {};
        NoteAudit audit;
        int wraps = 0;
        int offRightAtWrap = 0;

        double hostPpq = 0.0;
        for (int i = 0; i < 2000; ++i) // 5 bars (20 beats)
        {
            casal::HostBlock hb { true, hostPpq, blockPpq, true, true, 0.0, 16.0 };
            const auto step = freeClock.advance (casal::ClockFree, hb);
            if (step.event == casal::FreeClockEvent::LoopWrap)
                ++wraps;

            casal::Transport t;
            t.playing = true;
            t.ppq = step.ppq;
            t.bpm = bpm;
            casal::processBlockWithRecall (engine, bank, recall, shapes, t, sr, block, events.data(),
                                           [&] (const casal::Event& e, int)
                                           {
                                               audit.record (e);
                                               if (step.event == casal::FreeClockEvent::LoopWrap && ! e.on && ! e.cc && ! e.bend)
                                                   ++offRightAtWrap;
                                           });

            hostPpq += blockPpq;
            if (hostPpq >= 16.0 - 1e-9)
                hostPpq = 0.0;
        }
        casal::Transport stopped;
        stopped.playing = false;
        stopped.bpm = bpm;
        casal::processBlockWithRecall (engine, bank, recall, shapes, stopped, sr, block, events.data(),
                                       [&] (const casal::Event& e, int) { audit.record (e); });
        CHECK (wraps == 1);
        CHECK (offRightAtWrap == 0); // tie was not cut by a jump at the wrap block
        CHECK (audit.orphanOffs == 0 && audit.heldCount() == 0 && audit.totalOn == audit.totalOff);
    }

    // 2. Stop -> Play starts at 0.0 even when host starts mid-loop; manual seek resyncs to host ppq with paired noteOffs.
    {
        casal::PatternBank bank;
        bank.slot (0).load (fiveBarChordPattern (false));
        casal::Engine engine;
        casal::RecallState recall;
        casal::FreeClock freeClock;
        std::array<casal::Event, casal::Engine::kMaxEvents> events {};
        NoteAudit audit;

        // Start from Stop at hostPpq = 8.0 -> FreeClock starts at 0.0 (chord 1 = C).
        const auto s0 = freeClock.advance (casal::ClockFree, { true, 8.0, blockPpq, true, true, 0.0, 16.0 });
        CHECK (std::abs (s0.ppq - 0.0) < 1e-9 && s0.event == casal::FreeClockEvent::None);

        // Run a few blocks forward from hostPpq = 8.0..8.10.
        double hostPpq = 8.0;
        for (int i = 0; i < 10; ++i)
        {
            const auto step = i == 0 ? s0 : freeClock.advance (casal::ClockFree, { true, hostPpq, blockPpq, true, true, 0.0, 16.0 });
            casal::Transport t;
            t.playing = true;
            t.ppq = step.ppq;
            t.bpm = bpm;
            casal::processBlockWithRecall (engine, bank, recall, shapes, t, sr, block, events.data(),
                                           [&] (const casal::Event& e, int) { audit.record (e); });
            hostPpq += blockPpq;
        }
        CHECK (audit.onNotes.size() == 1 && audit.onNotes[0] % 12 == 0); // C (chord 1)

        // Manual seek forward to hostPpq = 12.0 (not a loop wrap) -> resyncs to 12.0 (chord 4 = F) and closes any held note cleanly.
        const auto seek = freeClock.advance (casal::ClockFree, { true, 12.0, blockPpq, true, true, 0.0, 16.0 });
        CHECK (seek.event == casal::FreeClockEvent::ManualSeek && std::abs (seek.ppq - 12.0) < 1e-9);
        casal::Transport tSeek;
        tSeek.playing = true;
        tSeek.ppq = seek.ppq;
        tSeek.bpm = bpm;
        casal::processBlockWithRecall (engine, bank, recall, shapes, tSeek, sr, block, events.data(),
                                       [&] (const casal::Event& e, int) { audit.record (e); });
        CHECK (audit.onNotes.size() == 2 && audit.onNotes[1] % 12 == 5); // F (chord 4 at beat 12)

        // Stop -> Play again resets back to 0.0 (chord 1).
        freeClock.advance (casal::ClockFree, { false, 12.01, blockPpq, true, true, 0.0, 16.0 });
        casal::Transport stopped;
        stopped.playing = false;
        stopped.bpm = bpm;
        casal::processBlockWithRecall (engine, bank, recall, shapes, stopped, sr, block, events.data(),
                                       [&] (const casal::Event& e, int) { audit.record (e); });
        CHECK (audit.orphanOffs == 0 && audit.heldCount() == 0 && audit.totalOn == audit.totalOff);

        const auto restart = freeClock.advance (casal::ClockFree, { true, 4.0, blockPpq, true, true, 0.0, 16.0 });
        CHECK (std::abs (restart.ppq - 0.0) < 1e-9);
    }
}

TEST (casal_free_clock_link_handoff_switches_host_and_free_on_the_same_bar_line)
{
    const auto shapes = casal::factoryShapes();
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr int block = 240; // 0.01 beats
    const double blockPpq = block * (bpm / 60.0 / sr);

    struct Instance
    {
        casal::PatternBank bank;
        casal::Engine engine;
        casal::RecallState recall;
        casal::FreeClock freeClock;
        casal::PartHandoff handoff;
        int clockMode = casal::ClockHost;
    };
    Instance hostInst, freeInst;
    hostInst.clockMode = casal::ClockHost;
    freeInst.clockMode = casal::ClockFree;
    std::array<casal::Event, casal::Engine::kMaxEvents> events {};

    const auto stepBoth = [&] (double hostPpq)
    {
        casal::HostBlock hb { true, hostPpq, blockPpq, true, true, 0.0, 16.0 };
        for (Instance* inst : { &hostInst, &freeInst })
        {
            const auto cs = inst->freeClock.advance (inst->clockMode, hb);
            inst->handoff.take (inst->bank, inst->recall, true, hostPpq, cs.ppq, 4.0, hb.looping, hb.hasLoop, hb.loopStart, hb.loopEnd);
            casal::Transport t;
            t.playing = true;
            t.ppq = cs.ppq;
            t.bpm = bpm;
            casal::processBlockWithRecall (inst->engine, inst->bank, inst->recall, shapes, t, sr, block, events.data(),
                                           [] (const casal::Event&, int) {});
        }
    };

    // Advance one full 4-bar loop [0, 16] plus 1.5 bars into the second pass (hostPpq = 6.0, freePpq = 22.0).
    double hostPpq = 0.0;
    for (int i = 0; i < 2200; ++i)
    {
        stepBoth (hostPpq);
        hostPpq += blockPpq;
        if (hostPpq >= 16.0 - 1e-9)
            hostPpq = 0.0;
    }
    CHECK (std::abs (hostPpq - 6.0) < 1e-6);
    CHECK (std::abs (freeInst.freeClock.currentPpq() - 22.0) < 1e-6);

    // 1. Mid-loop Link change: published atPpq = 8.0 (host beats). Both instances must switch on the exact same block.
    hostInst.handoff.ask (3, 8.0);
    freeInst.handoff.ask (3, 8.0);
    int hostSwitchedAt = -1, freeSwitchedAt = -1;
    for (int i = 0; i < 250; ++i)
    {
        stepBoth (hostPpq);
        if (hostSwitchedAt < 0 && hostInst.bank.getActive() == 3)
            hostSwitchedAt = i;
        if (freeSwitchedAt < 0 && freeInst.bank.getActive() == 3)
            freeSwitchedAt = i;
        hostPpq += blockPpq;
        if (hostPpq >= 16.0 - 1e-9)
            hostPpq = 0.0;
    }
    CHECK (hostSwitchedAt >= 0 && hostSwitchedAt == freeSwitchedAt);

    // 2. Late bar-4 Link change inside a 4-bar loop: barLineAhead gives atPpq = 20.0 (> loopEnd 16.0).
    // Both Host (via loopEnd/wrap) and Free (via translateHostTarget loopEnd clamp) switch at the same bar line.
    while (hostPpq < 15.8 - 1e-9)
    {
        stepBoth (hostPpq);
        hostPpq += blockPpq;
    }
    hostInst.handoff.ask (5, 20.0);
    freeInst.handoff.ask (5, 20.0);
    hostSwitchedAt = freeSwitchedAt = -1;
    for (int i = 0; i < 50; ++i)
    {
        stepBoth (hostPpq);
        if (hostSwitchedAt < 0 && hostInst.bank.getActive() == 5)
            hostSwitchedAt = i;
        if (freeSwitchedAt < 0 && freeInst.bank.getActive() == 5)
            freeSwitchedAt = i;
        hostPpq += blockPpq;
        if (hostPpq >= 16.0 - 1e-9)
            hostPpq = 0.0;
    }
    CHECK (hostSwitchedAt >= 0 && freeSwitchedAt >= 0);
    CHECK (std::abs (hostSwitchedAt - freeSwitchedAt) <= 1); // same boundary (last block reaching 16.0 or first wrapped block at 0.0)
}

TEST (casal_transport_diag_ring_is_lock_free_and_bounded)
{
    casal::TransportDiagRing ring;
    casal::TransportDiagSample out;

    // Disabled by default: pushing does nothing.
    ring.push ({ 1.0, 1.0, 0.0, 16.0, 120.0, 256, casal::ClockHost, 1, 1, 1, 0 });
    CHECK (! ring.pop (out));

    // Enabled: FIFO order up to capacity - 1, then drops silently without blocking.
    ring.setEnabled (true);
    const int cap = (int) casal::TransportDiagRing::kCapacity - 1;
    for (int i = 0; i < cap + 20; ++i)
        ring.push ({ (double) i, (double) (i * 2), 0.0, 16.0, 120.0, 256, casal::ClockFree, 1, 1, 1, 1 });
    int popped = 0;
    while (ring.pop (out))
    {
        CHECK (std::abs (out.hostPpq - (double) popped) < 1e-9);
        CHECK (std::abs (out.effectivePpq - (double) (popped * 2)) < 1e-9);
        ++popped;
    }
    CHECK (popped == cap);

    // Clear discards unread entries.
    ring.push ({ 42.0, 42.0, 0.0, 16.0, 120.0, 256, casal::ClockFree, 1, 0, 0, 2 });
    ring.clear();
    CHECK (! ring.pop (out));
}

TEST (casal_host_loop_atomic_publishes_and_clears_loop_points)
{
    casal::HostLoopAtomic atom;
    CHECK (! atom.read().valid());
    CHECK (! atom.read().looping);

    // Active 4-bar loop in 4/4 (16 beats starting at bar 5 = ppq 16..32).
    casal::HostBlock hb;
    hb.playing = true;
    hb.looping = true;
    hb.hasLoop = true;
    hb.loopStart = 16.0;
    hb.loopEnd = 32.0;
    atom.publish (hb, 4.0);
    auto info = atom.read();
    CHECK (info.valid());
    CHECK (info.looping);
    CHECK (std::abs (info.loopBeats - 16.0) < 1e-9);
    CHECK (std::abs (info.endPpq - 32.0) < 1e-9);
    CHECK (std::abs (info.loopBars() - 4.0) < 1e-9);

    // 3/4 time signature: 12 beats = 4 bars.
    hb.loopStart = 0.0;
    hb.loopEnd = 12.0;
    atom.publish (hb, 3.0);
    info = atom.read();
    CHECK (info.valid());
    CHECK (std::abs (info.loopBars() - 4.0) < 1e-9);

    // Invalid loop points (end <= start) or looping off clear the published loop.
    hb.loopEnd = 0.0;
    atom.publish (hb, 4.0);
    CHECK (! atom.read().valid());
    CHECK (! atom.read().looping);

    hb.loopStart = 0.0;
    hb.loopEnd = 16.0;
    hb.looping = false;
    atom.publish (hb, 4.0);
    CHECK (! atom.read().valid());
}

TEST (casal_host_loop_chord_mismatch_detects_non_multiples)
{
    const auto fiveBars = fiveBarChordPattern (false); // 5 chords x 16 steps at 1/16 = 20 beats = 5 bars in 4/4

    // 4-bar loop vs 5-bar chords -> mismatch.
    {
        const auto m = casal::hostLoopMismatch (fiveBars, true, 16.0, 4.0);
        CHECK (m.active);
        CHECK (std::abs (m.loopBars - 4.0) < 1e-6);
        CHECK (std::abs (m.chordBars - 5.0) < 1e-6);
    }
    // 5-bar loop or 10-bar loop vs 5-bar chords -> exact multiple -> no mismatch.
    CHECK (! casal::hostLoopMismatch (fiveBars, true, 20.0, 4.0).active);
    CHECK (! casal::hostLoopMismatch (fiveBars, true, 40.0, 4.0).active);
    // 6-bar loop vs 4-bar chords -> 1.5x -> mismatch.
    {
        auto fourBars = fiveBars;
        fourBars.chordLength = 4; // 4 bars = 16 beats
        const auto m = casal::hostLoopMismatch (fourBars, true, 24.0, 4.0);
        CHECK (m.active);
        CHECK (std::abs (m.loopBars - 6.0) < 1e-6);
        CHECK (std::abs (m.chordBars - 4.0) < 1e-6);
        // 8-bar loop vs 4-bar chords -> 2x multiple -> no mismatch.
        CHECK (! casal::hostLoopMismatch (fourBars, true, 32.0, 4.0).active);
        // 2-bar loop vs 4-bar chords -> 0.5x -> mismatch.
        const auto shortLoop = casal::hostLoopMismatch (fourBars, true, 8.0, 4.0);
        CHECK (shortLoop.active);
        CHECK (std::abs (shortLoop.loopBars - 2.0) < 1e-6);
        CHECK (std::abs (shortLoop.chordBars - 4.0) < 1e-6);
    }
    // Loop off -> no mismatch.
    CHECK (! casal::hostLoopMismatch (fiveBars, false, 16.0, 4.0).active);
    // 3/4 time: 12-beat loop (4 bars) vs 15-beat chords (5 bars = 5 x 12 1/16 steps).
    {
        auto waltz = fiveBars;
        waltz.stepsPerChord = 12; // 3 beats = 1 bar of 3/4
        const auto m = casal::hostLoopMismatch (waltz, true, 12.0, 3.0);
        CHECK (m.active);
        CHECK (std::abs (m.loopBars - 4.0) < 1e-6);
        CHECK (std::abs (m.chordBars - 5.0) < 1e-6);
        CHECK (! casal::hostLoopMismatch (waltz, true, 15.0, 3.0).active);
    }
}
