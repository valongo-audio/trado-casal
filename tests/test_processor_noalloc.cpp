#include "check.h"
#include "TestPlatform.h"

#include "PluginProcessor.h"
#include "GrooveUndo.h"
#include "HostSim.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// full TradoProcessor::processBlock zero-allocation test and headless host simulator.
// The global operator new/delete hooks in this binary count every heap allocation made while `AllocGuard` is active.
// Unlike tests/test_noalloc.cpp (which covers the JUCE-free headers), this executable links the real TradoProcessor
// and drives processBlock() through a simulated AudioPlayHead, AudioBuffer and pre-reserved MidiBuffer.

namespace
{
std::atomic<bool> g_counting { false };
std::atomic<long> g_allocs { 0 };

void* countedAlloc (std::size_t n)
{
    if (g_counting.load (std::memory_order_relaxed))
        g_allocs.fetch_add (1, std::memory_order_relaxed);

    if (void* p = std::malloc (n == 0 ? 1 : n))
        return p;

    throw std::bad_alloc();
}

void* countedAlignedAlloc (std::size_t n, std::size_t align)
{
    if (g_counting.load (std::memory_order_relaxed))
        g_allocs.fetch_add (1, std::memory_order_relaxed);

    if (void* p = testAlignedAlloc (n == 0 ? 1 : n, align < sizeof (void*) ? sizeof (void*) : align))
        return p;

    throw std::bad_alloc();
}

struct AllocGuard
{
    AllocGuard()  { g_allocs.store (0, std::memory_order_relaxed); g_counting.store (true, std::memory_order_release); }
    ~AllocGuard() { g_counting.store (false, std::memory_order_release); }
    long count() const noexcept { return g_allocs.load (std::memory_order_acquire); }
};

using hostsim::CapturedEvent;
using HostSimulator = hostsim::HostSimulator<TradoProcessor>;

void populateStressPattern (trado::Pattern& p)
{
    p.setNumRows (trado::kMaxRows);
    p.setNumParts (4);
    p.setInputEnabled (true);
    p.setInputChannel (trado::midiin::kOmni);
    p.setInputBase (trado::midiin::kDefaultBase);
    p.setSwitchMode (trado::patswitch::kBar);

    for (int v = 0; v < trado::kMaxRows; ++v)
        if (p.getNote (v) < 0)
            p.setNote (v, 36 + v);

    for (int part = 0; part < 4; ++part)
    {
        p.setSelectedPattern (part);
        p.setNumSteps (64);
        p.setPatternRate (part % 2 == 0 ? trado::rate::kDefault : 0); // 1/16 and 1/8
        p.setSwing (56 + part * 2);
        p.setHumanizeVelocity (10);
        p.setHumanizeTiming (6);
        p.setBeatEmphasis (8);

        for (int v = 0; v < trado::kMaxRows; ++v)
        {
            p.setTrackChannel (v, 1 + (v % 4));
            p.setChoke (v, v < 4 ? 1 : 0);
            p.setTrackLength (v, v % 5 == 0 ? 12 : trado::tracklen::kFollowPattern);
            p.setTrackRate (v, v % 6 == 0 ? 0 : trado::rate::kFollowPattern);
            p.setTrackSwing (v, v % 7 == 0 ? 62 : trado::groove::kFollowGlobalSwing);
            p.setTrackOffset (v, v % 3 == 0 ? -4 : (v % 3 == 1 ? 5 : 0));
            p.setDirection (v, v % trado::direction::kCount);
            p.setRotation (v, (v * 3) % 16);

            for (int s = 0; s < 64; ++s)
            {
                const bool on = ((s + v + part) % 4) == 0;
                p.set (v, s, on);

                if (on)
                {
                    p.setVelocity (v, s, 40 + ((v * 11 + s * 5) % 85));
                    p.setChance (v, s, s % 3 == 0 ? 100 : 75);
                    p.setRepeat (v, s, 1 + ((v + s) % 3));
                    p.setFlam (v, s, (s % 16) == 12 && v == 1);
                    p.setAccent (v, s, (s % 16) == 0 && v == 0);
                    p.setStepOffset (v, s, (s % 8 == 4) ? 3 : 0);
                }
            }
        }
    }

    p.setSelectedPattern (0);
}
} // namespace

void* operator new (std::size_t n)                                         { return countedAlloc (n); }
void* operator new[] (std::size_t n)                                       { return countedAlloc (n); }
void* operator new (std::size_t n, std::align_val_t a)                     { return countedAlignedAlloc (n, static_cast<std::size_t> (a)); }
void* operator new[] (std::size_t n, std::align_val_t a)                   { return countedAlignedAlloc (n, static_cast<std::size_t> (a)); }
void operator delete (void* p) noexcept                                    { std::free (p); }
void operator delete[] (void* p) noexcept                                  { std::free (p); }
void operator delete (void* p, std::size_t) noexcept                       { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept                     { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept                  { testAlignedFree (p); }
void operator delete[] (void* p, std::align_val_t) noexcept                { testAlignedFree (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept     { testAlignedFree (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept   { testAlignedFree (p); }

TEST (processor_noalloc_guard_counts_allocations)
{
    AllocGuard g;
    auto* v = new std::vector<int> (64);
    const long seen = g.count();
    delete v;
    CHECK (seen > 0);
}

TEST (processor_processBlock_never_allocates_in_steady_state)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    populateStressPattern (pat);

    auto* syncParam = sim.findParam ("sync");
    auto* partParam = sim.findParam (activepart::kParamId);
    CHECK (syncParam != nullptr);
    CHECK (partParam != nullptr);

    // Pre-built raw MIDI messages (including a 32-byte SysEx that would allocate if MidiBuffer::Iterator copied MidiMessages).
    const juce::uint8 padHitBytes[3] = { 0x90, static_cast<juce::uint8> (pat.getNote (0)), 110 };
    const juce::uint8 muteToggleBytes[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + 2), 100 };
    const juce::uint8 resetBytes[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kReset), 100 };
    const juce::uint8 partSwitchBytes[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kPatternFirst + 1), 100 };
    const juce::uint8 transposeUpBytes[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kTransposeUp), 100 };
    const juce::uint8 transposeDownBytes[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kTransposeDown), 100 };
    juce::uint8 sysexBytes[32];
    sysexBytes[0] = 0xf0;
    for (int i = 1; i < 31; ++i)
        sysexBytes[i] = static_cast<juce::uint8> (i);
    sysexBytes[31] = 0xf7;

    const int blockSizes[] = { 1, 7, 64, 128, 256, 480, 1024, 4096 };
    const int timeSigNums[] = { 4, 7, 5, 3 };
    const int timeSigDens[] = { 4, 8, 4, 4 };

    sim.playHead.playing = true;
    sim.playHead.ppq = -0.25; // start in pre-roll
    sim.playHead.bpm = 124.0;

    AllocGuard guard;

    for (int iter = 0; iter < 1600; ++iter)
    {
        const int n = blockSizes[iter % 8];
        sim.playHead.playing = (iter / 200) % 4 != 3;
        sim.playHead.bpm = 80.0 + (iter % 9) * 15.0;
        sim.playHead.timeSigNum = timeSigNums[(iter / 150) % 4];
        sim.playHead.timeSigDen = timeSigDens[(iter / 150) % 4];

        if (iter % 350 == 349)
            sim.playHead.ppq = 1.0; // backward loop jump

        if (iter % 180 == 90)
            syncParam->setValue (0.0f);
        else if (iter % 180 == 105)
            syncParam->setValue (1.0f);

        if (iter % 130 == 65)
            partParam->setValue (activepart::slotToNormalised ((iter / 130) % 4));

        if (iter % 53 == 0)
            sim.processor.requestTestNote (iter % trado::kMaxRows);

        if (iter % 241 == 0)
            sim.processor.requestPanic();

        // Inject raw MIDI events into the pre-reserved MidiBuffer (zero allocation).
        if (iter % 41 == 0)
            sim.midi.addEvent (padHitBytes, 3, 0);

        if (iter % 67 == 0)
            sim.midi.addEvent (muteToggleBytes, 3, 0);

        if (iter % 97 == 0)
            sim.midi.addEvent (partSwitchBytes, 3, 0);

        if (iter % 199 == 0)
            sim.midi.addEvent (resetBytes, 3, 0);

        if (iter % 83 == 0)
            sim.midi.addEvent (sysexBytes, sizeof (sysexBytes), 0);

        if (iter % 59 == 0) // transposition by MIDI: up three times as often as down, so it also reaches the +24 clamp
            sim.midi.addEvent ((iter / 59) % 4 == 3 ? transposeDownBytes : transposeUpBytes, 3, 0);

        sim.processBlock (n);
    }

    CHECK (guard.count() == 0);
    CHECK (sim.processor.getBlockCount() == 1600u);
    CHECK (sim.processor.getMidiEventCount() > 500u);
    CHECK (sim.processor.getInputEventCount() > 50u);
}

// Song mode  through the real processBlock: three parts of one bar advance on their bar lines (the last goes back to the
// first), at varied block sizes, without allocating.
TEST (processor_song_mode_advances_on_the_bar_lines_without_allocating)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    populateStressPattern (pat);
    pat.setNumParts (3);
    for (int slot = 0; slot < 3; ++slot)
        pat.setPartBarsAt (slot, 1);
    pat.setSongMode (true);
    pat.setSelectedPattern (0);

    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;
    sim.processBlock (480); // warm up

    std::vector<CapturedEvent> captured;
    captured.reserve (32768);
    std::vector<int> seen;
    seen.reserve (64);
    int last = sim.processor.getPlayingPattern();
    const int blockSizes[] = { 64, 480, 512, 1024, 7, 256 };

    AllocGuard guard;
    for (int iter = 0; sim.playHead.ppq < 22.0 && iter < 100000; ++iter)
    {
        sim.processBlock (blockSizes[iter % 6], &captured);
        if (const int now = sim.processor.getPlayingPattern(); now >= 0 && now != last)
        {
            last = now;
            if (seen.size() < seen.capacity())
                seen.push_back (now);
        }
    }
    const long allocs = guard.count();
    CHECK (allocs == 0);
    CHECK (seen.size() == 5); // bars 2, 3, 4, 5 and 6 begin before ppq 22
    if (seen.size() == 5)
        CHECK (seen[0] == 1 && seen[1] == 2 && seen[2] == 0 && seen[3] == 1 && seen[4] == 2);
}

TEST (processor_simulator_audio_passthrough_is_bit_exact)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    pat.setNumSteps (16);
    pat.set (0, 0, true);
    pat.set (1, 4, true);

    constexpr int kBlock = 512;
    std::vector<float> refL (kBlock), refR (kBlock);

    for (int i = 0; i < kBlock; ++i)
    {
        refL[static_cast<std::size_t> (i)] = std::sin (static_cast<float> (i) * 0.05f);
        refR[static_cast<std::size_t> (i)] = std::cos (static_cast<float> (i) * 0.03f) * 0.7f;
        sim.audio.setSample (0, i, refL[static_cast<std::size_t> (i)]);
        sim.audio.setSample (1, i, refR[static_cast<std::size_t> (i)]);
    }

    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;

    std::vector<CapturedEvent> captured;
    sim.processBlock (kBlock, &captured);

    CHECK (! captured.empty()); // MIDI was generated

    for (int i = 0; i < kBlock; ++i)
    {
        CHECK (sim.audio.getSample (0, i) == refL[static_cast<std::size_t> (i)]);
        CHECK (sim.audio.getSample (1, i) == refR[static_cast<std::size_t> (i)]);
    }
}

TEST (processor_simulator_block_size_invariance_and_text_dump)
{
    const auto runWithBlockSize = [] (int blockSize)
    {
        HostSimulator sim (48000.0);
        auto& pat = sim.processor.getPattern();
        pat.setNumParts (2);
        pat.setSwitchMode (trado::patswitch::kBar);

        // Part 0: kick on 1/3, snare on 2/4 with flam on step 12, hat on 8ths with choke.
        pat.setSelectedPattern (0);
        pat.setNumSteps (16);
        pat.setSwing (58);
        pat.setBeatEmphasis (6);
        pat.setChoke (2, 1);
        pat.setChoke (3, 1);
        pat.set (0, 0, true); pat.setVelocity (0, 0, 120);
        pat.set (0, 8, true); pat.setVelocity (0, 8, 110);
        pat.set (1, 4, true); pat.setVelocity (1, 4, 115);
        pat.set (1, 12, true); pat.setVelocity (1, 12, 118); pat.setFlam (1, 12, true);
        pat.set (3, 2, true); pat.setVelocity (3, 2, 95);
        pat.set (2, 4, true); pat.setVelocity (2, 4, 80);

        // Part 1: clap on every beat, half-time rate (1/8).
        pat.setSelectedPattern (1);
        pat.setNumSteps (16);
        pat.setPatternRate (0);
        pat.set (5, 0, true); pat.setVelocity (5, 0, 108);
        pat.set (5, 2, true); pat.setVelocity (5, 2, 96);

        pat.setSelectedPattern (0);

        sim.playHead.playing = true;
        sim.playHead.ppq = 0.0;
        sim.playHead.bpm = 120.0; // 24000 samples per beat, 96000 samples per bar

        auto* partParam = sim.findParam (activepart::kParamId);
        CHECK (partParam != nullptr);

        std::vector<CapturedEvent> events;
        constexpr std::int64_t kTotalSamples = 96000 * 2; // 2 bars
        bool switched = false;

        while (sim.totalSamples < kTotalSamples)
        {
            if (! switched && sim.playHead.ppq >= 2.0)
            {
                partParam->setValue (activepart::slotToNormalised (1));
                switched = true;
            }

            const int n = static_cast<int> (std::min<std::int64_t> (blockSize, kTotalSamples - sim.totalSamples));
            sim.processBlock (n, &events);
        }

        // Stop on a final block so trailing note-offs flush identically.
        sim.playHead.playing = false;
        sim.processBlock (blockSize, &events);
        return hostsim::formatDump (events);
    };

    const std::string refDump = runWithBlockSize (256);
    CHECK (! refDump.empty());
    CHECK (refDump.find (" on ") != std::string::npos);
    CHECK (refDump.find (" off ") != std::string::npos);

    for (int bs : { 13, 64, 1024 })
        CHECK (runWithBlockSize (bs) == refDump);
}

TEST (processor_simulator_sync_and_active_part_automation)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    pat.setNumParts (2);
    pat.setSwitchMode (trado::patswitch::kBar);
    pat.setSelectedPattern (0);
    pat.set (0, 0, true); pat.set (0, 4, true); pat.set (0, 8, true); pat.set (0, 12, true);
    pat.setSelectedPattern (1);
    pat.set (1, 0, true); pat.set (1, 4, true);
    pat.setSelectedPattern (0);

    auto* syncParam = sim.findParam ("sync");
    auto* partParam = sim.findParam (activepart::kParamId);
    CHECK (syncParam != nullptr && partParam != nullptr);

    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;

    // Bar 0 beat 0: plays part 0 kick.
    std::vector<CapturedEvent> ev;
    sim.processBlock (512, &ev);
    CHECK (sim.processor.getPlayingPattern() == 0);
    CHECK (sim.processor.getTrackStep (0) == 0);
    CHECK (std::any_of (ev.begin(), ev.end(), [&] (const CapturedEvent& e) { return e.kind == 1 && e.data1 == pat.getNote (0); }));

    // Turn Sync off: sounding kick flushes with noteOff, and subsequent blocks stay silent.
    syncParam->setValue (0.0f);
    ev.clear();
    sim.processBlock (512, &ev);
    CHECK (sim.processor.getPlayingPattern() == -1);
    CHECK (std::any_of (ev.begin(), ev.end(), [&] (const CapturedEvent& e) { return e.kind == 0 && e.data1 == pat.getNote (0); }));

    ev.clear();
    for (int i = 0; i < 10; ++i)
        sim.processBlock (512, &ev);
    CHECK (ev.empty());

    // Re-enable Sync, select Part 1 before the bar line, and advance past ppq 4.0 -> switches to Part 1 at bar 2.
    syncParam->setValue (1.0f);
    partParam->setValue (activepart::slotToNormalised (1));
    sim.playHead.ppq = 3.95;
    ev.clear();
    for (int i = 0; i < 8; ++i)
        sim.processBlock (512, &ev);

    CHECK (sim.processor.getPlayingPattern() == 1);
    CHECK (std::any_of (ev.begin(), ev.end(), [&] (const CapturedEvent& e) { return e.kind == 1 && e.data1 == pat.getNote (1); }));
}

TEST (processor_simulator_midi_input_routes_pads_mute_part_and_reset)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    pat.setNumParts (2);
    pat.setInputEnabled (true);
    pat.setInputChannel (trado::midiin::kOmni);
    pat.setInputBase (trado::midiin::kDefaultBase);
    pat.setSwitchMode (trado::patswitch::kImmediate);
    pat.set (0, 0, true);
    pat.set (1, 0, true);

    sim.playHead.playing = true;
    sim.playHead.ppq = 1.5;
    sim.playHead.bpm = 120.0;

    // 1) Pad hit on track 1 note fires track 1 immediately at the input sample offset.
    const juce::uint8 pad[3] = { 0x90, static_cast<juce::uint8> (pat.getNote (1)), 99 };
    sim.midi.addEvent (pad, 3, 24);
    std::vector<CapturedEvent> ev;
    sim.processBlock (256, &ev);
    CHECK (sim.processor.getInputEventCount() == 1u);
    CHECK (std::any_of (ev.begin(), ev.end(), [&] (const CapturedEvent& e) { return e.kind == 1 && e.data1 == pat.getNote (1) && e.sample == 24 && e.data2 == 99; }));

    // 2) Mute control note toggles track 0 mute.
    CHECK (! pat.getMute (0));
    const juce::uint8 mute0[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + 0), 100 };
    sim.midi.addEvent (mute0, 3, 0);
    sim.processBlock (256);
    CHECK (pat.getMute (0));

    // 3) Part control note selects part 1, and reset note shifts scheduler back to step 0.
    const juce::uint8 selPart1[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kPatternFirst + 1), 100 };
    const juce::uint8 reset[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kReset), 100 };
    sim.midi.addEvent (selPart1, 3, 0);
    sim.midi.addEvent (reset, 3, 0);
    sim.processBlock (256);
    CHECK (pat.getSelectedPattern() == 1);
    CHECK (sim.processor.getPlayingPattern() == 1);
    CHECK (sim.processor.getTrackStep (0) == 0);
}

TEST (processor_simulator_midi_transpose_notes_move_the_sequencer_output_and_leave_pads_alone)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    pat.setInputEnabled (true);
    pat.setInputChannel (trado::midiin::kOmni);
    pat.setInputBase (trado::midiin::kDefaultBase);
    pat.set (0, 0, true);
    pat.set (0, 4, true);

    sim.playHead.playing = true;
    sim.playHead.bpm = 120.0;
    const int note0 = pat.getNote (0);

    auto noteOnsOf = [] (const std::vector<CapturedEvent>& ev, int note)
    { return std::count_if (ev.begin(), ev.end(), [note] (const CapturedEvent& e) { return e.kind == 1 && e.data1 == note; }); };

    // Untransposed: step 0 plays the track's own note.
    sim.playHead.ppq = 0.0;
    std::vector<CapturedEvent> ev;
    sim.processBlock (512, &ev);
    CHECK (noteOnsOf (ev, note0) == 1);

    // Two semitones up by MIDI; the control notes themselves are swallowed, not passed on.
    const juce::uint8 up[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kTransposeUp), 100 };
    sim.midi.addEvent (up, 3, 0);
    sim.midi.addEvent (up, 3, 1);
    ev.clear();
    sim.playHead.ppq = 4.0; // a lap later: step 0 again
    sim.processBlock (512, &ev);
    CHECK (pat.getTranspose() == 2);
    CHECK (noteOnsOf (ev, note0 + 2) == 1 && noteOnsOf (ev, note0) == 0);
    CHECK (noteOnsOf (ev, trado::midiin::kDefaultBase + trado::midiin::kTransposeUp) == 0);

    // A pad hit still plays the track's own note (the noteOff of a transposed note is covered in test_scheduler.cpp).
    const juce::uint8 pad[3] = { 0x90, static_cast<juce::uint8> (note0), 99 };
    sim.midi.addEvent (pad, 3, 8);
    ev.clear();
    sim.playHead.ppq = 8.0;
    sim.processBlock (512, &ev);
    CHECK (noteOnsOf (ev, note0) >= 1);

    // Back down: 2 x -1.
    const juce::uint8 down[3] = { 0x90, static_cast<juce::uint8> (trado::midiin::kDefaultBase + trado::midiin::kTransposeDown), 100 };
    sim.midi.addEvent (down, 3, 0);
    sim.midi.addEvent (down, 3, 1);
    sim.processBlock (64);
    CHECK (pat.getTranspose() == 0);
}

// A style, Pazo, undo or a part change writes the part without going through a host parameter: the timer tells the host.
TEST (trado_part_parameters_changed_in_the_pattern_reach_the_host)
{
    HostSimulator sim (48000.0);
    auto* swing = sim.findParam ("swing");
    auto* mute = sim.findParam ("mute1");
    struct Listener : juce::AudioProcessorParameter::Listener
    {
        int begins = 0, ends = 0, changes = 0;
        float last = -1.0f;
        void parameterValueChanged (int, float v) override { ++changes; last = v; }
        void parameterGestureChanged (int, bool starting) override { starting ? ++begins : ++ends; }
    } amount, muted;
    swing->addListener (&amount);
    mute->addListener (&muted);

    sim.processor.runLinkTimerStep();
    CHECK (amount.changes == 0 && muted.changes == 0); // nothing moved

    sim.processor.getPattern().setSwing (60);
    sim.processor.getPattern().setMute (0, true);
    sim.processor.runLinkTimerStep();
    sim.processor.runLinkTimerStep();
    CHECK (amount.changes == 1 && amount.last == swing->getValue() && amount.begins == 1 && amount.ends == 1);
    CHECK (muted.changes == 1 && muted.last == 1.0f && muted.begins == 1 && muted.ends == 1);

    // What the host sets itself is not sent back to it.
    mute->setValue (0.0f);
    mute->sendValueChangedMessageToListeners (0.0f);
    sim.processor.runLinkTimerStep();
    CHECK (muted.changes == 2 && muted.begins == 1);

    swing->removeListener (&amount);
    mute->removeListener (&muted);
}

TEST (processor_e12_4_host_parameters_zero_copy_range_text_and_state)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();

    const auto& params = sim.processor.getParameters();
    CHECK (params.size() >= 35); // sync + activePart + 5 int params + 14 mutes + 14 solos

    auto* swingParam = sim.findParam ("swing");
    auto* humVelParam = sim.findParam ("humanizeVel");
    auto* humTimeParam = sim.findParam ("humanizeTime");
    auto* accentParam = sim.findParam ("accent");
    auto* densityParam = sim.findParam ("generateDensity");
    CHECK (swingParam != nullptr && humVelParam != nullptr && humTimeParam != nullptr && accentParam != nullptr && densityParam != nullptr);

    // Zero-copy single source of truth: parameter writes land in Pattern, and Pattern writes appear in getValue().
    swingParam->setValue (swingParam->getValueForText ("66 %"));
    humVelParam->setValue (humVelParam->getValueForText ("18"));
    humTimeParam->setValue (humTimeParam->getValueForText ("11 ms"));
    accentParam->setValue (accentParam->getValueForText ("99"));
    densityParam->setValue (densityParam->getValueForText ("73 %"));

    CHECK (pat.getSwing() == 66);
    CHECK (pat.getHumanizeVelocity() == 18);
    CHECK (pat.getHumanizeTiming() == 11);
    CHECK (pat.getAccentVelocity() == 99);
    CHECK (pat.getGenerateDensity() == 73);

    CHECK (swingParam->getText (swingParam->getValue(), 32) == "66 %");
    CHECK (humVelParam->getText (humVelParam->getValue(), 32) == "18");
    CHECK (humTimeParam->getText (humTimeParam->getValue(), 32) == "11 ms");
    CHECK (accentParam->getText (accentParam->getValue(), 32) == "99");
    CHECK (densityParam->getText (densityParam->getValue(), 32) == "73 %");

    for (int v = 0; v < trado::kDefaultRows; ++v)
    {
        auto* mp = sim.findParam (("mute" + std::to_string (v + 1)).c_str());
        auto* sp = sim.findParam (("solo" + std::to_string (v + 1)).c_str());
        CHECK (mp != nullptr && sp != nullptr);
        CHECK (mp->isBoolean() && sp->isBoolean());
        mp->setValue ((v % 2 == 0) ? 1.0f : 0.0f);
        sp->setValue ((v % 3 == 0) ? 1.0f : 0.0f);
        CHECK (pat.getMute (v) == (v % 2 == 0));
        CHECK (pat.getSolo (v) == (v % 3 == 0));
    }

    // Round-trip through getStateInformation / setStateInformation into a fresh processor.
    juce::MemoryBlock state;
    sim.processor.getStateInformation (state);

    HostSimulator restored (48000.0);
    restored.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restored.processor.getPattern().getSwing() == 66);
    CHECK (restored.processor.getPattern().getHumanizeVelocity() == 18);
    CHECK (restored.processor.getPattern().getHumanizeTiming() == 11);
    CHECK (restored.processor.getPattern().getAccentVelocity() == 99);
    CHECK (restored.processor.getPattern().getGenerateDensity() == 73);

    for (int v = 0; v < trado::kDefaultRows; ++v)
    {
        CHECK (restored.processor.getPattern().getMute (v) == (v % 2 == 0));
        CHECK (restored.processor.getPattern().getSolo (v) == (v % 3 == 0));
    }

    // Sweeping every parameter in the audio loop allocates nothing in processBlock.
    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;
    sim.processBlock (256); // warm-up

    auto* mute1Param = sim.findParam ("mute1");
    auto* solo2Param = sim.findParam ("solo2");
    CHECK (mute1Param != nullptr && solo2Param != nullptr);

    long allocs = 0;
    {
        AllocGuard guard;
        for (int b = 0; b < 32; ++b)
        {
            const float norm = static_cast<float> (b) / 31.0f;
            swingParam->setValue (norm);
            humVelParam->setValue (norm);
            humTimeParam->setValue (norm);
            accentParam->setValue (norm);
            densityParam->setValue (norm);
            mute1Param->setValue ((b & 1) ? 1.0f : 0.0f);
            solo2Param->setValue ((b & 2) ? 1.0f : 0.0f);
            sim.processBlock (256);
        }
        allocs = guard.count();
    }
    CHECK (allocs == 0);
}

TEST (processor_e12_3_pad_xy_automation_rewrites_sounding_part_without_undo_and_no_audio_allocs)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    auto& ds = sim.processor.getDrummerState();
    pat.setNumParts (2);
    pat.setSwitchMode (trado::patswitch::kBar);

    const auto& params = sim.processor.getParameters();
    CHECK (params.size() == 37); // sync + activePart + 5 int + 14 mute + 14 solo + padX + padY

    auto* padX = sim.findParam ("padX");
    auto* padY = sim.findParam ("padY");
    CHECK (padX != nullptr && padY != nullptr);
    CHECK (! padX->isDiscrete() && ! padY->isDiscrete());
    CHECK (padX->getText (0.5f, 32) == "50 %");
    CHECK (std::abs (padX->getValueForText ("75 %") - 0.75f) < 1e-4f);

    // Configure part 0 with a factory recipe ("rock"), part 1 as manual.
    const auto& lib = sim.processor.getDrummerService().getLibrary (ds.songStyles);
    const auto* rock = lib.find ("rock");
    CHECK (rock != nullptr);
    trado::drummer::live::chooseStyle (ds.recipe (0), rock->style);
    ds.recipe (0).seed = 7;

    // Start playing part 0, then select part 1 in the UI (switch pending at next bar -> playingPattern == 0 while selected == 1).
    pat.setSelectedPattern (0);
    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;
    sim.processBlock (256);
    CHECK (sim.processor.getPlayingPattern() == 0);

    pat.setSelectedPattern (1); // selected is part 1, sounding is still part 0
    sim.processBlock (256);
    CHECK (sim.processor.getPlayingPattern() == 0);

    // Lock one cell in part 0  and put a manual hit in part 1.
    pat.setRawAt (0, 0, 7, trado::cell::pack (true, 121, 100, 1) | trado::cell::kLockMask);
    pat.setRawAt (1, 0, 2, trado::cell::pack (true, 105, 100, 1));

    // Automate Pad XY from the audio thread: zero allocations in processBlock.
    long allocs = 0;
    {
        AllocGuard guard;
        padX->setValue (0.85f);
        padY->setValue (0.90f);
        sim.processBlock (256);
        allocs = guard.count();
    }
    CHECK (allocs == 0);

    // Message-thread timer processes the automation: rewrites SOUNDING part (0), leaves part 1 untouched,
    // preserves D55 locked cell, and records NO undo step.
    const unsigned writesBefore = sim.processor.getDrummerWriteCount();
    CHECK (sim.processor.processPadAutomation (10.0));
    CHECK (sim.processor.getDrummerWriteCount() == writesBefore + 1u);
    CHECK (std::abs (ds.recipe (0).complexity - 0.85) < 1e-4);
    CHECK (std::abs (ds.recipe (0).intensity - 0.90) < 1e-4);
    CHECK (pat.getRawAt (0, 0, 7) == (trado::cell::pack (true, 121, 100, 1) | trado::cell::kLockMask));
    CHECK (pat.getRawAt (1, 0, 2) == trado::cell::pack (true, 105, 100, 1));
    CHECK (! sim.processor.editorMemory.undoStacks[0].canUndo());
    CHECK (! sim.processor.editorMemory.undoStacks[1].canUndo());

    // State round-trip syncs Pad XY without firing a rewrite.
    pat.setSelectedPattern (0);
    sim.playHead.playing = false;
    sim.processBlock (256);
    juce::MemoryBlock state;
    sim.processor.getStateInformation (state);

    HostSimulator restored (48000.0);
    restored.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (std::abs (restored.findParam ("padX")->getValue() - 0.85f) < 1e-4f);
    CHECK (std::abs (restored.findParam ("padY")->getValue() - 0.90f) < 1e-4f);
    CHECK (! restored.processor.processPadAutomation (20.0));
}

TEST (processor_restored_project_is_not_the_untouched_starter)
{
    const juce::ScopedJuceInitialiser_GUI messageManager;
    juce::MemoryBlock state;
    HostSimulator saved (48000.0);
    saved.processor.getStateInformation (state);

    HostSimulator reopened (48000.0);
    reopened.processor.editorMemory.starter = true; // what createPluginFilter sets on a new instance
    const char junk[] = "not a state";
    reopened.processor.setStateInformation (junk, static_cast<int> (sizeof (junk)));
    CHECK (reopened.processor.editorMemory.starter); // a rejected state leaves the new instance as it was
    reopened.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (! reopened.processor.editorMemory.starter); // restored work must be asked about before replacing it
}

TEST (processor_state_save_applies_a_pending_pad_change)
{
    const juce::ScopedJuceInitialiser_GUI messageManager; // the flush only writes on the message thread

    const auto prepare = [] (HostSimulator& sim)
    {
        auto& ds = sim.processor.getDrummerState();
        const auto* rock = sim.processor.getDrummerService().getLibrary (ds.songStyles).find ("rock");
        CHECK (rock != nullptr);
        trado::drummer::live::chooseStyle (ds.recipe (0), rock->style);
        ds.recipe (0).seed = 7;
        sim.processor.syncPadToRecipe();
        sim.processor.getPattern().setRawAt (0, 0, 3, trado::cell::pack (true, 113, 100, 1)); // a hand edit: regenerating would undo it
    };
    const auto save = [] (HostSimulator& sim)
    {
        juce::MemoryBlock state;
        sim.processor.getStateInformation (state);
        return state;
    };
    const auto load = [] (HostSimulator& sim, const juce::MemoryBlock& state)
    {
        sim.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    };
    const auto cells = [] (HostSimulator& sim)
    {
        std::vector<std::uint32_t> raw;
        for (int row = 0; row < trado::kMaxRows; ++row)
            for (int step = 0; step < trado::kMaxSteps; ++step)
                raw.push_back (sim.processor.getPattern().getRawAt (0, row, step));
        return raw;
    };

    HostSimulator sim (48000.0);
    prepare (sim);

    // Nothing pending: saving regenerates nothing and gives the same bytes.
    const auto untouched = cells (sim);
    const auto first = save (sim);
    CHECK (save (sim) == first);
    CHECK (cells (sim) == untouched);
    CHECK (sim.processor.getDrummerWriteCount() == 0u);

    // The host sets Drummer Intensity and takes its snapshot before the timer has run.
    sim.findParam ("padY")->setValue (0.80f);
    const auto saved = save (sim);
    CHECK (sim.processor.getDrummerWriteCount() == 1u);
    // The save used the real clock: a timer tick well after it finds nothing left to write.
    const double later = juce::Time::getMillisecondCounterHiRes() * 0.001 + 10.0;
    CHECK (! sim.processor.processPadAutomation (later));
    CHECK (! sim.processor.editorMemory.undoStacks[0].canUndo());

    HostSimulator restored (48000.0);
    load (restored, saved);
    CHECK (std::abs (restored.findParam ("padY")->getValue() - 0.80f) < 1e-4f);
    CHECK (cells (restored) == cells (sim));

    // The saved state is the one the timer would have produced.
    HostSimulator timed (48000.0);
    prepare (timed);
    timed.findParam ("padY")->setValue (0.80f);
    CHECK (timed.processor.processPadAutomation (10.0));
    CHECK (save (timed) == saved);

    // A change the rate limit is holding back is saved too.
    timed.findParam ("padY")->setValue (0.30f);
    CHECK (! timed.processor.processPadAutomation (10.001));
    HostSimulator throttled (48000.0);
    load (throttled, save (timed));
    CHECK (std::abs (throttled.findParam ("padY")->getValue() - 0.30f) < 1e-4f);
    CHECK (! timed.processor.processPadAutomation (later));
}

TEST (processor_state_save_during_an_editor_pad_drag_regenerates_nothing)
{
    const juce::ScopedJuceInitialiser_GUI messageManager;

    // A host may save from inside the notification of a control that moves.
    struct SavingHost : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor* processor, int, float) override
        {
            juce::MemoryBlock state;
            processor->getStateInformation (state);
            ++saves;
        }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        int saves = 0;
    };

    HostSimulator sim (48000.0);
    auto& ds = sim.processor.getDrummerState();
    const auto* rock = sim.processor.getDrummerService().getLibrary (ds.songStyles).find ("rock");
    CHECK (rock != nullptr);
    trado::drummer::live::chooseStyle (ds.recipe (0), rock->style); // a part that pad automation can rewrite
    sim.processor.syncPadToRecipe();
    SavingHost host;
    sim.processor.addListener (&host);
    sim.processor.movePadHostGesture (0.30, 0.90);
    sim.processor.removeListener (&host);

    // The editor writes the cells of its own drag, so neither the save nor the timer may write them.
    CHECK (host.saves > 0);
    CHECK (! sim.processor.processPadAutomation (juce::Time::getMillisecondCounterHiRes() * 0.001 + 10.0));
    CHECK (sim.processor.getDrummerWriteCount() == 0u);
}

TEST (processor_e17_cc_lanes_emit_midi_with_zero_allocations)
{
    HostSimulator sim (48000.0);
    auto& pat = sim.processor.getPattern();
    pat.set (0, 0, true);
    pat.setCcLaneConfig (0, { true, 74, 0, trado::cc::Mode::slide, 4 });
    pat.setCcLaneConfig (1, { true, 11, 3, trado::cc::Mode::latch, 4 });
    pat.setCcValueAt (0, 0, 0, 0);
    pat.setCcValueAt (0, 0, 1, 127);
    pat.setCcValueAt (0, 0, 2, 64);
    pat.setCcValueAt (0, 0, 3, 127);
    pat.setCcValueAt (0, 1, 0, 40);
    pat.setCcValueAt (0, 1, 2, 100);

    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;
    sim.processBlock (256); // warm-up

    std::vector<CapturedEvent> captured;
    captured.reserve (512);
    long allocs = 0;
    {
        AllocGuard guard;
        for (int b = 0; b < 48; ++b)
            sim.processBlock (256, &captured);
        allocs = guard.count();
    }

    CHECK (allocs == 0);
    CHECK (std::any_of (captured.begin(), captured.end(), [] (const CapturedEvent& e) { return e.kind == 2 && e.data1 == 74; }));
    CHECK (std::any_of (captured.begin(), captured.end(), [] (const CapturedEvent& e) { return e.kind == 2 && e.data1 == 11 && e.channel == 3 && e.data2 == 100; }));
    CHECK (sim.processor.getCcStep (0) >= 0 && sim.processor.getCcStep (0) < 4);
    CHECK (sim.processor.getCcStep (1) >= 0 && sim.processor.getCcStep (1) < 4);

    sim.playHead.playing = false;
    sim.processBlock (256);
    CHECK (sim.processor.getCcStep (0) == -1);
}

TEST (processor_active_part_declares_meta_parameter_for_auval)
{
    HostSimulator sim (48000.0);
    auto* activePart = sim.findParam ("activePart");
    CHECK (activePart != nullptr && activePart->isMetaParameter());
}

// ---- Pazo's live Pull/Push in memory, Trado's side. The test plays pazo-link with its own mapping of a private bus: it bumps
// the generations and reads and writes live/ as tools/pazo_link.h does (and, in the last test, runs pazo_link.h itself on another thread).

#include "PatternState.h"
#include "SongFileParse.h"
#include "SongLibrary.h"
#include "pazo_link.h"

#include <thread>

namespace
{
struct TradoLiveRig
{
    juce::File dir;
    std::string segment;
    HostSimulator sim;
    linkbus::Bus pazo; // pazo-link's mapping
    static constexpr int kBlock = 512;

    TradoLiveRig()
    {
        static int count = 0;
        ++count;
        dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile ("trado-live-" + juce::String ((int) testProcessId()) + "-" + juce::String (count));
        dir.deleteRecursively();
        dir.createDirectory();
        segment = "/pwltl" + std::to_string (testProcessId() % 100000) + "n" + std::to_string (count);
        linkbus::unlinkSegment (segment.c_str());

        auto& p = pattern();
        p.setNumParts (2);
        p.setSwitchMode (trado::patswitch::kBar);
        p.setSendToCasal (true);
        for (int part = 0; part < 2; ++part)
        {
            p.clearPattern (part);
            p.setNumStepsAt (part, 16);
        }
        p.setSelectedPattern (0);

        sim.processor.startLink (dir.getChildFile ("link.json"), segment.c_str());
        tick(); // opens the bus and claims a slot
        pazo.open (segment.c_str(), linkbus::nowMs());
        ticks (9);
    }

    ~TradoLiveRig()
    {
        linkbus::unlinkSegment (segment.c_str());
        dir.deleteRecursively();
    }

    trado::Pattern& pattern() { return sim.processor.getPattern(); }
    void tick() { sim.processor.runLinkTimerStep(); }
    void ticks (int n) { for (int i = 0; i < n; ++i) tick(); }
    juce::File live() const { return dir.getChildFile ("live"); }
    std::string id() { return sim.processor.getLinkId(); }

    juce::var pull()
    {
        pazo.bump (linkbus::Generation::pull);
        tick();
        const auto f = liveedit::snapshotFile (live(), id());
        const auto v = juce::JSON::parse (f.loadFileAsString());
        f.deleteFile(); // Pazo deletes a snapshot once read
        return v;
    }

    void writePatch (const juce::var& payload, juce::int64 editRev)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", juce::String (id()));
        o->setProperty ("kind", "trado");
        o->setProperty ("edit_rev", editRev);
        o->setProperty ("payload", payload);
        liveedit::writeAtomically (liveedit::patchFile (live(), id()), juce::JSON::toString (juce::var (o)));
    }

    juce::var push (const juce::var& payload, juce::int64 editRev)
    {
        writePatch (payload, editRev);
        pazo.bump (linkbus::Generation::push);
        tick();
        const auto f = liveedit::ackFile (live(), id());
        const auto v = juce::JSON::parse (f.loadFileAsString());
        f.deleteFile();
        return v;
    }

    // The bus's editRev of this instance, as `pazo-link list` reads it.
    juce::int64 listedEditRev()
    {
        const auto v = juce::JSON::parse (juce::String (pazolink::list (pazo).json));
        if (auto* a = v["instances"].getArray())
            for (const auto& inst : *a)
                if (inst["id"].toString().toStdString() == id())
                    return (juce::int64) inst["edit_rev"];
        return -1;
    }

    // `blocks` blocks from where the play head is (HostSimulator advances it), then one timer step.
    void play (int blocks, std::vector<CapturedEvent>* capture = nullptr, bool playing = true)
    {
        sim.playHead.playing = playing;
        for (int i = 0; i < blocks; ++i)
            sim.processBlock (kBlock, capture);
        tick();
    }
};

// The snapshot's song with `edit` applied, as Pazo would send it back: the payload read into a scratch pattern through the real loader.
juce::var patchedPayload (TradoProcessor& processor, const std::function<void (trado::Pattern&, trado::drummer::DrummerState&)>& edit)
{
    juce::MemoryBlock block;
    trado::state::write (processor.getPattern(), processor.getDrummerState(), block);
    auto scratch = std::make_unique<trado::Pattern>();
    trado::drummer::DrummerState ds;
    CHECK (trado::state::read (*scratch, ds, block.getData(), (int) block.getSize()));
    edit (*scratch, ds);
    return juce::JSON::parse (juce::String (trado::songfile::songText (*scratch, ds, "Trado song")));
}

int countOns (const std::vector<CapturedEvent>& events, int note, std::int64_t from, std::int64_t until)
{
    int n = 0;
    for (const auto& e : events)
        n += e.kind == 1 && e.data1 == note && e.sample >= from && e.sample < until ? 1 : 0;
    return n;
}
} // namespace

TEST (trado_follows_casal_part_at_its_boundary_without_echo)
{
    TradoLiveRig rig;
    auto& p = rig.pattern();
    p.setSwitchMode (trado::patswitch::kImmediate); // Casal's boundary overrides this instance's mode
    p.setSelectedPattern (1);
    rig.tick();
    rig.play (2);
    CHECK (rig.sim.processor.getPlayingPattern() == 1);
    linkbox::Message m;
    m.from = "casal"; m.id = "casal:1"; m.part = 0; m.atPpq = 4.0;
    CHECK (linkbox::writeMailbox (rig.dir.getChildFile ("link.json"), m));
    CHECK (rig.pazo.announce (linkbus::Generation::mailbox, linkbus::nowMs()));
    rig.tick();
    CHECK (p.getSelectedPattern() == 0);
    CHECK (linkbox::readMailbox (rig.dir.getChildFile ("link.json"))->id == "casal:1");
    rig.play (10);
    CHECK (rig.sim.processor.getPlayingPattern() == 1);
    while (rig.sim.playHead.ppq < 3.95)
        rig.play (1);
    CHECK (rig.sim.processor.getPlayingPattern() == 1);
    while (rig.sim.playHead.ppq < 4.03)
        rig.play (1);
    CHECK (rig.sim.processor.getPlayingPattern() == 0);
    rig.tick();
    CHECK (linkbox::readMailbox (rig.dir.getChildFile ("link.json"))->id == "casal:1");
    m.id = "casal:2"; m.part = 2; // nonexistent part is ignored
    CHECK (linkbox::writeMailbox (rig.dir.getChildFile ("link.json"), m));
    CHECK (rig.pazo.announce (linkbus::Generation::mailbox, linkbus::nowMs()));
    rig.tick();
    CHECK (p.getSelectedPattern() == 0);
    p.setSwitchMode (trado::patswitch::kPatternEnd);
    m.id = "casal:3"; m.part = 1; m.atPpq.reset();
    CHECK (linkbox::writeMailbox (rig.dir.getChildFile ("link.json"), m));
    CHECK (rig.pazo.announce (linkbus::Generation::mailbox, linkbus::nowMs()));
    rig.tick();
    rig.play (1);
    CHECK (rig.sim.processor.getPlayingPattern() == 1); // null boundary means immediate, regardless of switch mode
}

TEST (trado_live_pull_writes_unsaved_edits_with_gen_and_edit_rev)
{
    TradoLiveRig rig;
    CHECK (! rig.id().empty());
    rig.pattern().setPatternName (1, "Chorus");
    rig.pattern().set (2, 5, true); // never saved: there is no song file at all
    rig.ticks (9);
    const auto rev = (juce::int64) rig.sim.processor.getEditRev();
    CHECK (rev >= 1);
    CHECK (rig.listedEditRev() == rev);

    const auto snap = rig.pull();
    CHECK (snap.isObject());
    CHECK ((juce::int64) snap["gen"] == (juce::int64) rig.pazo.generation (linkbus::Generation::pull));
    CHECK (snap["id"].toString().toStdString() == rig.id());
    CHECK (snap["kind"].toString() == "trado");
    CHECK ((juce::int64) snap["edit_rev"] == rev);
    CHECK ((int) snap["active_part"] == 1);
    CHECK (snap["track"].toString() == "Drums");
    CHECK (! snap.hasProperty ("last_patch_cancelled"));

    juce::AudioProcessor::TrackProperties track;
    track.name = juce::String ("QA Drums Renamed");
    rig.sim.processor.updateTrackProperties (track);
    CHECK (rig.pull()["track"].toString() == "QA Drums Renamed");
    track.name = juce::String();
    rig.sim.processor.updateTrackProperties (track);

    const auto parsed = trado::songfile::parseAndValidate (juce::JSON::toString (snap["payload"]).toStdString());
    CHECK (parsed.parsed && parsed.report.ok());
    CHECK (parsed.value.parts.size() == 2);
    CHECK (parsed.value.parts.size() == 2 && parsed.value.parts[1].name == "Chorus");
    const auto plan = trado::drummer::batch::plan (parsed.value, trado::drummer::batch::rowsOf (rig.pattern()));
    CHECK (plan.ok() && (plan.parts[0].cells[2][5] & trado::cell::kOnBit) != 0);
}

TEST (trado_live_push_of_the_same_song_changes_nothing)
{
    TradoLiveRig rig;
    rig.pattern().set (0, 0, true);
    rig.ticks (9);
    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    const auto ack = rig.push (snap["payload"], rev);
    CHECK (ack["status"].toString() == "applied");
    CHECK ((juce::int64) ack["gen"] == (juce::int64) rig.pazo.generation (linkbus::Generation::push));
    CHECK ((juce::int64) ack["new_edit_rev"] == rev);
    CHECK (rig.sim.processor.getLiveNotice().state == liveedit::Notice::none);
    CHECK (rig.sim.processor.editorMemory.undoStacks[0].canUndo() == false);
    CHECK (! liveedit::patchFile (rig.live(), rig.id()).existsAsFile()); // read and deleted
}

TEST (trado_live_push_stopped_applies_now_as_one_undo_step_per_part_and_undo_bumps_edit_rev)
{
    TradoLiveRig rig;
    rig.play (2, nullptr, false);
    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    const auto payload = patchedPayload (rig.sim.processor, [] (trado::Pattern& p, trado::drummer::DrummerState&)
    {
        p.setRawAt (0, 0, 0, p.getRawAt (0, 0, 0) | trado::cell::kOnBit);
        p.setRawAt (1, 1, 4, p.getRawAt (1, 1, 4) | trado::cell::kOnBit);
        p.setPatternName (1, "Drop");
        p.setNumStepsAt (1, 32);
    });
    const auto ack = rig.push (payload, rev);
    CHECK (ack["status"].toString() == "applied");
    CHECK ((juce::int64) ack["new_edit_rev"] == rev + 1);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 1);
    rig.tick();
    CHECK (rig.listedEditRev() == rev + 1);

    auto& p = rig.pattern();
    CHECK (p.get (0, 0) && p.getCellAt (1, 1, 4).on && p.getPatternName (1) == "Drop" && p.getNumStepsAt (1) == 32);
    const auto notice = rig.sim.processor.getLiveNotice();
    CHECK (notice.state == liveedit::Notice::applied);
    CHECK (notice.parts == "Part 1, Drop");

    auto& stacks = rig.sim.processor.editorMemory.undoStacks;
    CHECK (stacks[0].canUndo() && stacks[1].canUndo());
    CHECK (trado::undo::undoSection (p, stacks, 0, &rig.sim.processor.getDrummerState()));
    CHECK (! p.get (0, 0));
    CHECK (! stacks[0].canUndo()); // one step
    rig.ticks (9);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 2); // an undo is a change of the state too
}

TEST (trado_live_push_after_an_edit_is_a_conflict_and_changes_nothing)
{
    TradoLiveRig rig;
    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    const auto payload = patchedPayload (rig.sim.processor, [] (trado::Pattern& p, trado::drummer::DrummerState&) { p.setRawAt (1, 0, 0, trado::cell::pack (true, 100, 100, 1)); });
    rig.pattern().set (3, 7, true); // the user edits while Pazo thinks; the push looks at editRev first, without waiting for the next look
    const auto ack = rig.push (payload, rev);
    CHECK (ack["status"].toString() == "conflict");
    CHECK ((juce::int64) ack["current_edit_rev"] == rev + 1);
    CHECK (! ack.hasProperty ("new_edit_rev"));
    CHECK (! rig.pattern().getCellAt (1, 0, 0).on);
    CHECK (rig.pattern().get (3, 7));
    CHECK (rig.sim.processor.getLiveNotice().state == liveedit::Notice::none);
}

TEST (trado_live_push_playing_queues_the_playing_part_and_lands_it_at_the_bar_line_without_allocations)
{
    TradoLiveRig rig;
    auto& p = rig.pattern();
    const int note = p.getNote (0);
    std::vector<CapturedEvent> events;
    rig.sim.playHead.ppq = 0.0;
    rig.play (40, &events); // ~1.7 beats into the first bar
    CHECK (rig.sim.processor.getPlayingPattern() == 0);

    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    CHECK (snap["playing"]);
    const auto payload = patchedPayload (rig.sim.processor, [] (trado::Pattern& q, trado::drummer::DrummerState&)
    {
        q.setRawAt (0, 0, 0, trado::cell::pack (true, 100, 100, 1)); // the bar line
        q.setRawAt (0, 0, 8, trado::cell::pack (true, 100, 100, 1)); // beat 3: it must not sound in this bar
        q.setRawAt (1, 0, 4, trado::cell::pack (true, 100, 100, 1)); // the part that does not play: now
    });
    rig.play (1, &events); // the host goes on calling (the first pull loads the style library, which takes a while here)
    const auto ack = rig.push (payload, rev);
    CHECK (ack["status"].toString() == "queued");
    CHECK ((juce::int64) ack["new_edit_rev"] == rev + 1);
    CHECK (rig.sim.processor.isLivePatchWaiting());
    CHECK (p.getCellAt (1, 0, 4).on);  // now
    CHECK (! p.getCellAt (0, 0, 0).on); // waits
    CHECK (rig.sim.processor.getLiveNotice().state == liveedit::Notice::waiting);

    events.reserve (events.size() + 4096); // the capture itself must not allocate inside the guard
    {
        AllocGuard guard;
        rig.sim.playHead.playing = true;
        while (rig.sim.playHead.ppq < 6.5)
            rig.sim.processBlock (TradoLiveRig::kBlock, &events);
        CHECK (guard.count() == 0);
    }
    rig.ticks (9);

    constexpr std::int64_t bar = 96000; // 4 beats at 120 BPM and 48 kHz
    CHECK (countOns (events, note, 0, bar) == 0);       // beat 3 of the first bar stayed silent
    CHECK (countOns (events, note, bar, bar + 1) == 1); // exactly on the bar line
    CHECK (countOns (events, note, bar + 1, bar + 48000 + 1) == 1); // and beat 3 of the next bar
    CHECK (! rig.sim.processor.isLivePatchWaiting());
    CHECK (p.getCellAt (0, 0, 0).on && p.getCellAt (0, 0, 8).on);
    CHECK (rig.sim.processor.getLiveNotice().state == liveedit::Notice::applied);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 1); // landing is not a change of its own
    CHECK (rig.sim.processor.editorMemory.undoStacks[0].canUndo());
}

TEST (trado_live_waiting_patch_is_cancelled_by_an_edit_of_that_part)
{
    TradoLiveRig rig;
    auto& p = rig.pattern();
    rig.sim.playHead.ppq = 0.0;
    rig.play (20);
    const auto snap = rig.pull();
    const auto payload = patchedPayload (rig.sim.processor, [] (trado::Pattern& q, trado::drummer::DrummerState&) { q.setRawAt (0, 0, 0, trado::cell::pack (true, 100, 100, 1)); });
    rig.play (1);
    CHECK (rig.push (payload, (juce::int64) snap["edit_rev"])["status"].toString() == "queued");

    p.set (5, 2, true); // the user edits the waiting part before the bar line: the user wins
    rig.tick();
    CHECK (! rig.sim.processor.isLivePatchWaiting());
    CHECK (rig.sim.processor.getLiveNotice().state == liveedit::Notice::cancelled);
    rig.play (200); // well past the bar line
    CHECK (! p.getCellAt (0, 0, 0).on);
    CHECK (p.get (5, 2));
    CHECK (! liveedit::ackFile (rig.live(), rig.id()).existsAsFile()); // no acknowledgement outside a push

    const auto next = rig.pull();
    CHECK (next.hasProperty ("last_patch_cancelled"));
    CHECK (next["last_patch_cancelled"]["reason"].toString() == "user_edit");
    CHECK (next["last_patch_cancelled"]["parts"][0].toString() == "Part 1");
    CHECK (! rig.pull().hasProperty ("last_patch_cancelled")); // said once
}

TEST (trado_live_answers_the_real_pazo_link_on_another_thread)
{
    TradoLiveRig rig;
    rig.pattern().set (1, 3, true);
    rig.ticks (9);
    pazolink::Options options;
    options.segment = rig.segment;
    options.liveDir = rig.live().getFullPathName().toStdString();

    const auto runWhileTicking = [&] (auto&& call)
    {
        std::atomic<bool> done { false };
        pazolink::Result result;
        std::thread t ([&] { result = call(); done = true; });
        while (! done)
        {
            rig.tick();
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        t.join();
        return result;
    };

    const auto pulled = runWhileTicking ([&] { return pazolink::pull (rig.pazo, options); });
    CHECK (pulled.exitCode == pazolink::kExitOk);
    const auto index = juce::JSON::parse (juce::String (pulled.json));
    juce::var mine;
    if (auto* a = index["instances"].getArray())
        for (const auto& inst : *a)
            if (inst["id"].toString().toStdString() == rig.id())
                mine = inst;
    CHECK (mine.hasProperty ("file"));
    const auto snap = juce::JSON::parse (rig.live().getChildFile (mine["file"].toString()).loadFileAsString());
    CHECK (snap["kind"].toString() == "trado");
    const auto rev = (juce::int64) snap["edit_rev"];

    rig.writePatch (patchedPayload (rig.sim.processor, [] (trado::Pattern& q, trado::drummer::DrummerState&) { q.setRawAt (1, 2, 2, trado::cell::pack (true, 90, 100, 1)); }), rev);
    const auto pushed = runWhileTicking ([&] { return pazolink::push (rig.pazo, options); });
    CHECK (pushed.exitCode == pazolink::kExitOk);
    const auto results = juce::JSON::parse (juce::String (pushed.json));
    const auto& r = results["results"][juce::Identifier (juce::String (rig.id()))];
    CHECK (r["status"].toString() == "applied");
    CHECK ((juce::int64) r["new_edit_rev"] == rev + 1);
    CHECK (rig.pattern().getCellAt (1, 2, 2).on);
}

TEST (processor_diaglog_logs_lifecycle_and_errors_without_touching_audio_thread)
{
    const juce::ScopedJuceInitialiser_GUI messageManager;
    const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("trado-proc-diag-" + juce::String (static_cast<int> (testProcessId())));
    tempDir.deleteRecursively();
    tempDir.createDirectory();
    const auto logFile = tempDir.getChildFile ("trado.log");

    {
        HostSimulator sim (48000.0);
        std::thread factory ([&] { sim.processor.enableDiagLog (logFile, true); });
        factory.join();
        CHECK (! logFile.existsAsFile());
        sim.processor.runLinkTimerStep();
        sim.processor.enableDiagLog (logFile); // startup is logged once per instance

        CHECK (logFile.existsAsFile());
        const auto afterStartup = logFile.loadFileAsString();
        CHECK (afterStartup.contains ("INFO startup"));
        CHECK (afterStartup.contains ("version="));
        CHECK (afterStartup.contains ("format="));
        CHECK (afterStartup.contains ("WARN kit.load failed to restore last note map"));
        CHECK (afterStartup.indexOf ("INFO startup") == afterStartup.lastIndexOf ("INFO startup"));

        const auto sizeBeforeAudio = logFile.getSize();

        sim.playHead.playing = true;
        sim.playHead.ppq = 0.0;
        sim.playHead.bpm = 120.0;
        sim.processor.getPattern().set (0, 0, true);
        sim.processBlock (256); // warm up

        long allocs = 0;
        {
            AllocGuard guard;
            for (int i = 0; i < 64; ++i)
                sim.processBlock (256);
            allocs = guard.count();
        }
        CHECK (allocs == 0);
        CHECK (logFile.getSize() == sizeBeforeAudio); // processBlock never writes to DiagLog

        // Rejected state load logs a concise warning without touching the pattern.
        const char badXml[] = "<TRADO version=\"999\"/>";
        sim.processor.setStateInformation (badXml, static_cast<int> (std::strlen (badXml)));
        CHECK (sim.processor.getPattern().get (0, 0));

        const auto afterStateErr = logFile.loadFileAsString();
        CHECK (afterStateErr.contains ("WARN state.load"));
        CHECK (afterStateErr.contains ("unsupported state version 999"));

       #if ! JUCE_DEBUG
        // The host can deliver a rejected payload outside the normal state-loading thread in release builds.
        std::thread host ([&] { sim.processor.setStateInformation (nullptr, 0); });
        host.join();
        CHECK (logFile.loadFileAsString() == afterStateErr);
        sim.processor.runLinkTimerStep();
        CHECK (logFile.loadFileAsString().contains ("WARN state.load rejected outside message thread count=1"));
       #endif
    }

    // Pazo Link push conflict logs a warning on the message thread.
    {
        TradoLiveRig rig;
        rig.sim.processor.enableDiagLog (logFile);
        const auto snap = rig.pull();
        const auto payload = patchedPayload (rig.sim.processor, [] (trado::Pattern& q, trado::drummer::DrummerState&)
                                             { q.setRawAt (0, 0, 0, trado::cell::pack (true, 100, 100, 1)); });
        const auto badRev = (juce::int64) snap["edit_rev"] + 99;
        const auto ack = rig.push (payload, badRev);
        CHECK (ack["status"].toString() == "conflict");
        const auto text = logFile.loadFileAsString();
        CHECK (text.contains ("WARN link.push conflict"));
    }

    tempDir.deleteRecursively();
}

TEST (trado_live_patch_changes_note_map_and_song_mode_and_rejects_unknown_map)
{
    TradoLiveRig rig;
    const auto emptyKitDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getChildFile ("trado_live_kits_" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    emptyKitDir.createDirectory();
    rig.sim.processor.setLiveKitDirectoryForTests (emptyKitDir);

    const auto snap0 = rig.pull();
    CHECK (snap0["note_map"].toString() == "General MIDI");
    CHECK (! (bool) snap0["song_mode"]);
    const auto rev0 = (juce::int64) snap0["edit_rev"];

    auto pushEnvelope = [&] (const juce::var& payload, juce::int64 editRev,
                             const std::optional<juce::String>& noteMap,
                             const std::optional<bool>& songMode)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", juce::String (rig.id()));
        o->setProperty ("kind", "trado");
        o->setProperty ("edit_rev", editRev);
        o->setProperty ("payload", payload);
        if (noteMap)
            o->setProperty ("note_map", *noteMap);
        if (songMode)
            o->setProperty ("song_mode", *songMode);
        liveedit::writeAtomically (liveedit::patchFile (rig.live(), rig.id()), juce::JSON::toString (juce::var (o)));
        rig.pazo.bump (linkbus::Generation::push);
        rig.tick();
        const auto f = liveedit::ackFile (rig.live(), rig.id());
        const auto v = juce::JSON::parse (f.loadFileAsString());
        f.deleteFile();
        return v;
    };

    // Unknown note map is rejected atomically without changing rows or song_mode.
    const auto badAck = pushEnvelope (snap0["payload"], rev0, juce::String ("Nonexistent Kit"), true);
    CHECK (badAck["status"].toString() == "error");
    CHECK (badAck["message"].toString().containsIgnoreCase ("unknown note map"));
    CHECK (rig.sim.processor.currentNoteMapName() == "General MIDI");
    CHECK (! rig.pattern().getSongMode());

    // Factory map "MY DRUM CORE" + song_mode=true apply cleanly in one patch.
    const auto okAck = pushEnvelope (snap0["payload"], rev0, juce::String ("MY DRUM CORE"), true);
    CHECK (okAck["status"].toString() == "applied");
    const auto rev1 = (juce::int64) okAck["new_edit_rev"];
    CHECK (rev1 == rev0 + 1);
    CHECK (rig.sim.processor.currentNoteMapName() == "MY DRUM CORE");
    CHECK (rig.pattern().getSongMode());

    const auto snap1 = rig.pull();
    CHECK (snap1["note_map"].toString() == "MY DRUM CORE");
    CHECK ((bool) snap1["song_mode"]);

    // Toggling song_mode alone back to false bumps edit_rev.
    const auto loopAck = pushEnvelope (snap1["payload"], rev1, std::nullopt, false);
    CHECK (loopAck["status"].toString() == "applied");
    CHECK ((juce::int64) loopAck["new_edit_rev"] == rev1 + 1);
    CHECK (! rig.pattern().getSongMode());

    emptyKitDir.deleteRecursively();
}

TEST (processor_groove_host_automation_never_enters_ui_history)
{
    HostSimulator sim (48000.0);
    auto& p = sim.processor.getPattern();
    auto& history = sim.processor.editorMemory.undoStacks;
    for (const auto* id : { "swing", "humanizeVel", "humanizeTime", "accent" })
    {
        auto* param = sim.findParam (id);
        CHECK (param != nullptr);
        param->setValue (0.4f);
        CHECK (history[0].size() == 0);
    }
    trado::undo::GrooveGesture edit;
    edit.begin (0);
    edit.set (p, trado::undo::GrooveField::swing, 70);
    sim.findParam ("humanizeTime")->setValue (0.8f);
    CHECK (edit.end (history) && history[0].size() == 1);
    CHECK (trado::undo::undoSection (p, history, 0));
    CHECK (p.getHumanizeTiming() == 16 && p.getSwing() == 60);
}
