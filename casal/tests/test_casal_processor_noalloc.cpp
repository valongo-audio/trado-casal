#include "check.h"
#include "TestPlatform.h"

#include "CasalProcessor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

// Full CasalProcessor::processBlock zero-allocation test and headless host simulator (C112, mirrors Trado's test_processor_noalloc.cpp).
// Global operator new/delete hooks count every heap allocation made while `AllocGuard` is active.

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

class SimPlayHead : public juce::AudioPlayHead
{
public:
    bool playing = false;
    double ppq = 0.0;
    double bpm = 120.0;
    int timeSigNum = 4;
    int timeSigDen = 4;
    bool looping = false;
    double loopStart = 0.0;
    double loopEnd = 16.0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (bpm);
        info.setTimeSignature (TimeSignature { timeSigNum, timeSigDen });
        info.setPpqPosition (ppq);
        info.setIsLooping (looping);
        if (looping)
            info.setLoopPoints (LoopPoints { loopStart, loopEnd });
        return info;
    }
};

struct CapturedEvent
{
    std::int64_t sample = 0;
    int channel = 0;
    int kind = 0; // 0 = off, 1 = on, 2 = cc, 3 = bend
    int data1 = 0;
    int data2 = 0;
};

struct CasalHostSimulator
{
    static constexpr int kMaxBlock = 4096;
    static constexpr std::size_t kMidiReserveBytes = 32768;

    CasalProcessor processor;
    SimPlayHead playHead;
    juce::AudioBuffer<float> audio { 2, kMaxBlock };
    juce::MidiBuffer midi;
    double sampleRate = 48000.0;
    std::int64_t totalSamples = 0;

    explicit CasalHostSimulator (double sr = 48000.0) : sampleRate (sr)
    {
        processor.setPlayHead (&playHead);
        processor.setRateAndBufferSizeDetails (sampleRate, kMaxBlock);
        processor.prepareToPlay (sampleRate, kMaxBlock);
        midi.ensureSize (kMidiReserveBytes);
    }

    ~CasalHostSimulator()
    {
        processor.setPlayHead (nullptr);
    }

    juce::AudioProcessorParameter* findParam (const char* id)
    {
        for (auto* p : processor.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (withId->paramID == id)
                    return p;

        return nullptr;
    }

    void processBlock (int numSamples, std::vector<CapturedEvent>* capture = nullptr)
    {
        juce::AudioBuffer<float> view (audio.getArrayOfWritePointers(), audio.getNumChannels(), numSamples);
        processor.processBlock (view, midi);

        if (capture != nullptr)
        {
            for (const auto meta : midi)
            {
                if (meta.numBytes < 3)
                    continue;

                const int status = meta.data[0] & 0xf0;
                const int ch = (meta.data[0] & 0x0f) + 1;
                const int d1 = meta.data[1] & 0x7f;
                const int d2 = meta.data[2] & 0x7f;

                if (status == 0x90 && d2 > 0)
                    capture->push_back ({ totalSamples + meta.samplePosition, ch, 1, d1, d2 });
                else if (status == 0x80 || (status == 0x90 && d2 == 0))
                    capture->push_back ({ totalSamples + meta.samplePosition, ch, 0, d1, 0 });
                else if (status == 0xb0)
                    capture->push_back ({ totalSamples + meta.samplePosition, ch, 2, d1, d2 });
                else if (status == 0xe0)
                    capture->push_back ({ totalSamples + meta.samplePosition, ch, 3, d1 | (d2 << 7), 0 });
            }
        }

        if (playHead.playing)
            playHead.ppq += numSamples * playHead.bpm / 60.0 / sampleRate;

        totalSamples += numSamples;
        midi.clear();
    }
};

void assertAllNotesPaired (const std::vector<CapturedEvent>& events)
{
    std::array<int, 128> open {};
    for (const auto& e : events)
    {
        if (e.kind == 1)
            ++open[(size_t) e.data1];
        else if (e.kind == 0)
            --open[(size_t) e.data1];
        CHECK (open[(size_t) e.data1] >= 0);
    }
    for (int n = 0; n < 128; ++n)
        CHECK (open[(size_t) n] == 0);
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

TEST (casal_processor_noalloc_guard_counts_allocations)
{
    AllocGuard g;
    auto* v = new std::vector<int> (64);
    const long seen = g.count();
    delete v;
    CHECK (seen > 0);
}

TEST (casal_processor_host_parameters_zero_copy_text_audio_and_state)
{
    CasalHostSimulator sim (48000.0);
    auto& bank = sim.processor.getBank();

    // 24 host parameters: sync, activePart, mute, swing, humanizeVel, humanizeTime, rate, strum, transpose, padX, padY, + 13 optional lane toggles.
    const auto& params = sim.processor.getParameters();
    CHECK (params.size() == 24);

    auto* syncParam      = sim.findParam ("sync");
    auto* partParam      = sim.findParam (activepart::kParamId);
    auto* muteParam      = sim.findParam ("mute");
    auto* swingParam     = sim.findParam ("swing");
    auto* humVelParam    = sim.findParam ("humanizeVel");
    auto* humTimeParam   = sim.findParam ("humanizeTime");
    auto* rateParam      = sim.findParam ("rate");
    auto* strumParam     = sim.findParam ("strum");
    auto* transposeParam = sim.findParam ("transpose");
    auto* padXParam      = sim.findParam ("padX");
    auto* padYParam      = sim.findParam ("padY");
    auto* laneHoldParam  = sim.findParam ("laneHold");
    auto* laneVelParam   = sim.findParam ("laneVelocity");
    auto* laneCc1Param   = sim.findParam ("laneCc1");

    CHECK (syncParam != nullptr && partParam != nullptr && muteParam != nullptr && swingParam != nullptr
           && humVelParam != nullptr && humTimeParam != nullptr && rateParam != nullptr && strumParam != nullptr
           && transposeParam != nullptr && padXParam != nullptr && padYParam != nullptr
           && laneHoldParam != nullptr && laneVelParam != nullptr && laneCc1Param != nullptr);

    // Zero-copy single source of truth + text round-trip.
    swingParam->setValue (swingParam->getValueForText ("64 %"));
    humVelParam->setValue (humVelParam->getValueForText ("17"));
    humTimeParam->setValue (humTimeParam->getValueForText ("9 ms"));
    rateParam->setValue (rateParam->getValueForText ("1/8T"));
    strumParam->setValue (strumParam->getValueForText ("2"));
    transposeParam->setValue (transposeParam->getValueForText ("-5 st"));
    muteParam->setValue (1.0f);
    laneHoldParam->setValue (1.0f);
    laneVelParam->setValue (1.0f);
    laneCc1Param->setValue (1.0f);

    CHECK (bank.current().getSwing() == 64);
    CHECK (bank.current().getHumanizeVelocity() == 17);
    CHECK (bank.current().getHumanizeTime() == 9);
    CHECK (bank.current().getRate() == casal::Rate8T);
    CHECK (bank.current().getStrum() == 2);
    CHECK (bank.getHostTranspose() == -5);
    CHECK (bank.getMuted());
    CHECK (bank.current().laneOn (casal::Hold));
    CHECK (bank.current().laneOn (casal::Velocity));
    CHECK (bank.current().laneOn (casal::Cc1));

    CHECK (swingParam->getText (swingParam->getValue(), 32) == "64 %");
    CHECK (humVelParam->getText (humVelParam->getValue(), 32) == "17");
    CHECK (humTimeParam->getText (humTimeParam->getValue(), 32) == "9 ms");
    CHECK (rateParam->getText (rateParam->getValue(), 32) == "1/8T");
    CHECK (strumParam->getValueForText (strumParam->getText (strumParam->getValue(), 64)) == strumParam->getValue());
    CHECK (transposeParam->getText (transposeParam->getValue(), 32) == "-5 st");
    CHECK (muteParam->getText (muteParam->getValue(), 16) == "On");

    // Round-trip through getStateInformation / setStateInformation into a fresh processor.
    juce::MemoryBlock state;
    sim.processor.getStateInformation (state);

    CasalHostSimulator restored (48000.0);
    restored.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    auto& rbank = restored.processor.getBank();
    CHECK (rbank.current().getSwing() == 64);
    CHECK (rbank.current().getHumanizeVelocity() == 17);
    CHECK (rbank.current().getHumanizeTime() == 9);
    CHECK (rbank.current().getRate() == casal::Rate8T);
    CHECK (rbank.current().getStrum() == 2);
    CHECK (rbank.getHostTranspose() == -5);
    CHECK (rbank.getMuted());
    CHECK (rbank.current().laneOn (casal::Hold));
    CHECK (rbank.current().laneOn (casal::Velocity));
    CHECK (rbank.current().laneOn (casal::Cc1));

    // Verify Mute flushes sounding notes with paired noteOffs and Transpose shifts MIDI note numbers by exact semitones.
    CasalHostSimulator playSim (48000.0);
    auto& pbank = playSim.processor.getBank();
    auto snap = casal::Pattern::emptySnapshot();
    snap.root = 0; // C
    snap.mode = 0; // Major
    snap.voiceMode = casal::VoiceMono;
    snap.pitchMode = { casal::PitchScale, casal::PitchScale };
    snap.length[casal::Gate] = 4;
    snap.steps[casal::Gate][0] = 1;
    snap.length[casal::PitchA] = 1;
    snap.steps[casal::PitchA][0] = 0; // C3 = 48
    pbank.slot (0).load (snap);

    auto* pMute = playSim.findParam ("mute");
    auto* pTrans = playSim.findParam ("transpose");
    playSim.playHead.playing = true;
    playSim.playHead.ppq = 0.0;
    playSim.playHead.bpm = 120.0;

    std::vector<CapturedEvent> ev;
    // Play beat 0 unmuted at transpose 0 -> emits note 48, then mute mid-note -> emits noteOff 48.
    playSim.processBlock (512, &ev);
    CHECK (std::any_of (ev.begin(), ev.end(), [] (const CapturedEvent& e) { return e.kind == 1 && e.data1 == 48; }));

    pMute->setValue (1.0f);
    playSim.processBlock (512, &ev);
    CHECK (std::any_of (ev.begin(), ev.end(), [] (const CapturedEvent& e) { return e.kind == 0 && e.data1 == 48; }));
    assertAllNotesPaired (ev);

    // While muted, no noteOns occur.
    const size_t beforeMuted = ev.size();
    for (int i = 0; i < 40; ++i)
        playSim.processBlock (512, &ev);
    CHECK (ev.size() == beforeMuted);

    // Unmute with transpose = +7 semitones -> next beat emits note 55 (G3).
    pMute->setValue (0.0f);
    pTrans->setValue (pTrans->getValueForText ("7 st"));
    playSim.playHead.ppq = 2.0;
    ev.clear();
    for (int i = 0; i < 40; ++i)
        playSim.processBlock (512, &ev);
    playSim.playHead.playing = false;
    playSim.processBlock (512, &ev);
    assertAllNotesPaired (ev);
    CHECK (std::any_of (ev.begin(), ev.end(), [] (const CapturedEvent& e) { return e.kind == 1 && e.data1 == 55; }));
}

TEST (casal_processor_processBlock_never_allocates_while_automating_all_parameters)
{
    CasalHostSimulator sim (48000.0);
    auto& bank = sim.processor.getBank();
    for (int slot = 0; slot < 4; ++slot)
    {
        bank.slot (slot).load (casal::Pattern::newSongSnapshot());
        bank.slot (slot).setLaneOn (casal::Cc1, true);
        bank.slot (slot).setCcNumber (casal::Cc1, 74);
        bank.slot (slot).setLaneOn (casal::Offset, true);
        bank.slot (slot).setLaneOn (casal::Ratchet, true);
    }
    bank.setRecallMode (casal::RecallNextBar);
    bank.setTransposeOn (true);
    bank.setFollowOn (true);

    const auto& params = sim.processor.getParameters();
    CHECK (params.size() == 24);

    // Warm up MIDI buffer and engine before turning on AllocGuard.
    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;
    sim.processBlock (256);

    const juce::uint8 noteOnBytes[3] = { 0x90, 60, 100 };
    const juce::uint8 noteOffBytes[3] = { 0x80, 60, 0 };
    juce::uint8 sysexBytes[32];
    sysexBytes[0] = 0xf0;
    for (int i = 1; i < 31; ++i)
        sysexBytes[i] = static_cast<juce::uint8> (i);
    sysexBytes[31] = 0xf7;

    const int blockSizes[] = { 1, 13, 64, 128, 256, 512, 1024, 2048 };

    std::vector<CapturedEvent> captured;
    captured.reserve (8192);

    AllocGuard guard;

    for (int iter = 0; iter < 600; ++iter)
    {
        const int n = blockSizes[iter % 8];
        sim.playHead.playing = (iter / 150) % 4 != 3;
        sim.playHead.bpm = 90.0 + (iter % 7) * 15.0;
        sim.playHead.looping = (iter % 200) < 100;
        if (iter % 180 == 179)
            sim.playHead.ppq = 0.5;

        // Sweep every single host parameter inside the audio loop.
        const float norm = static_cast<float> (iter % 32) / 31.0f;
        for (int p = 0; p < params.size(); ++p)
        {
            if (p == 0)
                params[p]->setValue (1.0f); // keep Sync on so engine plays
            else if (p == 1)
                params[p]->setValue (activepart::slotToNormalised (iter % 4)); // cycle populated parts 0..3
            else if (p == 2)
                params[p]->setValue ((iter % 97 == 0) ? 1.0f : 0.0f); // occasional Mute toggle
            else
                params[p]->setValue (norm);
        }

        if (iter % 29 == 0)
            sim.midi.addEvent (noteOnBytes, 3, 0);
        if (iter % 29 == 5)
            sim.midi.addEvent (noteOffBytes, 3, 0);
        if (iter % 53 == 0)
            sim.midi.addEvent (sysexBytes, sizeof (sysexBytes), 0);

        sim.processBlock (n, &captured);
    }

    CHECK (guard.count() == 0);
    CHECK (sim.processor.getBlockCount() > 600u);
    CHECK (captured.size() > 50u);
}

// Song mode  through the real processBlock: three parts of one bar advance on their bar lines, the last goes back to the first,
// and nothing is allocated. With parts of two bars, a 1-bar host loop stops the song in Host clock (every wrap starts the count again) and
// not in Free clock.
TEST (casal_processor_song_mode_advances_without_allocating_in_host_and_free_clock)
{
    for (const int mode : { casal::ClockHost, casal::ClockFree })
    {
        CasalHostSimulator sim (48000.0);
        auto& bank = sim.processor.getBank();
        for (int slot = 0; slot < 3; ++slot)
        {
            bank.slot (slot).load (casal::Pattern::newSongSnapshot());
            bank.setPartName (slot, "Part " + std::to_string (slot + 1));
            bank.setPartBars (slot, 1);
        }
        bank.setSongMode (true);
        bank.setClockMode (mode);
        sim.processor.followSongMode(); // the timer: the song has 3 parts
        CHECK (bank.getActive() == 0);

        sim.playHead.playing = true;
        sim.playHead.ppq = 0.0;
        sim.playHead.bpm = 120.0;
        sim.processBlock (512); // warm up

        std::vector<CapturedEvent> captured;
        captured.reserve (16384);
        std::vector<int> seen;
        seen.reserve (64);
        int last = bank.getActive();

        AllocGuard guard;
        for (int i = 0; i < 1100; ++i) // ~23 quarter notes: bars 2, 3, 4, 5 and 6 begin
        {
            sim.processBlock (512, &captured);
            if (bank.getActive() != last)
            {
                last = bank.getActive();
                if (seen.size() < seen.capacity())
                    seen.push_back (last);
            }
        }
        const long allocs = guard.count();
        CHECK (allocs == 0);
        CHECK (seen.size() == 5);
        if (seen.size() == 5)
            CHECK (seen[0] == 1 && seen[1] == 2 && seen[2] == 0 && seen[3] == 1 && seen[4] == 2);

        // A 1-bar host loop under parts of 2 bars: Host starts the count again at every wrap (the part stays); Free goes on.
        for (int slot = 0; slot < 3; ++slot)
            bank.setPartBars (slot, 2);
        sim.playHead.looping = true;
        sim.playHead.loopStart = 0.0;
        sim.playHead.loopEnd = 4.0;
        sim.playHead.ppq = 0.0;
        const int before = bank.getActive();
        int changes = 0;
        last = before;
        for (int i = 0; i < 1500; ++i)
        {
            sim.processBlock (512, &captured);
            if (sim.playHead.ppq >= 4.0 - 1.0e-9)
                sim.playHead.ppq -= 4.0;
            if (bank.getActive() != last)
            {
                last = bank.getActive();
                ++changes;
            }
        }
        if (mode == casal::ClockHost)
            CHECK (changes == 0);
        else
            CHECK (changes >= 3); // 32 quarter notes of the Free clock: a new part every 2 bars
    }
}

TEST (casal_processor_pad_xy_automation_rewrites_part_respects_locks_and_no_audio_allocs)
{
    CasalHostSimulator sim (48000.0);
    auto& bank = sim.processor.getBank();
    const auto lib = sim.processor.getLibrary();
    CHECK (lib != nullptr && lib->styles.size() > 0);
    const std::string styleId = lib->styles.names.id[0];

    bank.setRecipe (0, casal::makeRecipe (styleId, 19, 50, 50));
    bank.slot (0).load (casal::generate (bank.slot (0).snapshot(), lib->styles.items[0], lib->sources(), 19, 50, 50));
    bank.slot (0).setStep (casal::PitchA, 2, 10);
    bank.slot (0).setLocked (casal::PitchA, 2, true);
    sim.processor.syncPadToRecipe();

    auto* padX = sim.findParam ("padX");
    auto* padY = sim.findParam ("padY");
    CHECK (padX != nullptr && padY != nullptr);
    CHECK (! padX->isDiscrete() && ! padY->isDiscrete());
    CHECK (padX->getText (0.5f, 32) == "50 %");
    CHECK (std::abs (padX->getValueForText ("80 %") - 0.80f) < 1e-4f);

    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    sim.playHead.bpm = 120.0;
    sim.processBlock (256); // warm-up

    long allocs = 0;
    {
        AllocGuard guard;
        padX->setValue (0.85f);
        padY->setValue (0.90f);
        sim.processBlock (256);
        allocs = guard.count();
    }
    CHECK (allocs == 0);

    // Message-thread automation tick rewrites slot 0, bumps write count, preserves locked cell.
    const unsigned before = sim.processor.getGeneratorWriteCount();
    CHECK (sim.processor.processPadAutomation (10.0));
    CHECK (sim.processor.getGeneratorWriteCount() == before + 1u);
    CHECK (bank.recipe (0).x == 85 && bank.recipe (0).y == 90);
    CHECK (bank.slot (0).step (casal::PitchA, 2) == 10);

    // State round-trip syncs Pad XY without firing a spurious rewrite.
    juce::MemoryBlock state;
    sim.processor.getStateInformation (state);
    CasalHostSimulator restored (48000.0);
    restored.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (std::abs (restored.findParam ("padX")->getValue() - 0.85f) < 1e-4f);
    CHECK (std::abs (restored.findParam ("padY")->getValue() - 0.90f) < 1e-4f);
    CHECK (! restored.processor.processPadAutomation (20.0));
    CHECK (restored.findParam ("activePart")->isMetaParameter());
    CHECK (restored.findParam ("padX")->isMetaParameter() && restored.findParam ("padY")->isMetaParameter());
}

TEST (casal_processor_state_save_applies_a_pending_pad_change)
{
    const juce::ScopedJuceInitialiser_GUI messageManager; // the flush only writes on the message thread

    const auto prepare = [] (CasalHostSimulator& sim)
    {
        auto& bank = sim.processor.getBank();
        const auto lib = sim.processor.getLibrary();
        CHECK (lib != nullptr && lib->styles.size() > 0);
        bank.setRecipe (0, casal::makeRecipe (lib->styles.names.id[0], 19, 50, 50));
        bank.slot (0).load (casal::generate (bank.slot (0).snapshot(), lib->styles.items[0], lib->sources(), 19, 50, 50));
        bank.slot (0).setStep (casal::PitchA, 2, 11); // a hand edit: regenerating would undo it
        sim.processor.syncPadToRecipe();
    };
    const auto save = [] (CasalHostSimulator& sim)
    {
        juce::MemoryBlock state;
        sim.processor.getStateInformation (state);
        return state;
    };
    const auto load = [] (CasalHostSimulator& sim, const juce::MemoryBlock& state)
    {
        sim.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    };
    const auto cells = [] (CasalHostSimulator& sim)
    {
        std::vector<int> values;
        for (int lane = 0; lane < casal::kLanes; ++lane)
            for (int step = 0; step < casal::kMaxSteps; ++step)
                values.push_back (sim.processor.getBank().slot (0).step (lane, step));
        return values;
    };

    CasalHostSimulator sim (48000.0);
    prepare (sim);

    // Nothing pending: saving regenerates nothing and gives the same bytes.
    const auto untouched = cells (sim);
    const auto first = save (sim);
    CHECK (save (sim) == first);
    CHECK (cells (sim) == untouched);
    CHECK (sim.processor.getGeneratorWriteCount() == 0u);

    // The host sets Generate Intensity and takes its snapshot before the timer has run.
    sim.findParam ("padY")->setValue (0.80f);
    const auto saved = save (sim);
    CHECK (sim.processor.getGeneratorWriteCount() == 1u);
    // The save used the real clock: a timer tick well after it finds nothing left to write.
    const double later = juce::Time::getMillisecondCounterHiRes() * 0.001 + 10.0;
    CHECK (! sim.processor.processPadAutomation (later));

    CasalHostSimulator restored (48000.0);
    load (restored, saved);
    CHECK (std::abs (restored.findParam ("padY")->getValue() - 0.80f) < 1e-4f);
    CHECK (restored.processor.getBank().recipe (0).y == 80);
    CHECK (cells (restored) == cells (sim));

    // The saved state is the one the timer would have produced.
    CasalHostSimulator timed (48000.0);
    prepare (timed);
    timed.findParam ("padY")->setValue (0.80f);
    CHECK (timed.processor.processPadAutomation (10.0));
    CHECK (save (timed) == saved);

    // A change the rate limit is holding back is saved too.
    timed.findParam ("padY")->setValue (0.30f);
    CHECK (! timed.processor.processPadAutomation (10.001));
    CasalHostSimulator throttled (48000.0);
    load (throttled, save (timed));
    CHECK (std::abs (throttled.findParam ("padY")->getValue() - 0.30f) < 1e-4f);
    CHECK (! timed.processor.processPadAutomation (later));
}

TEST (casal_processor_state_save_during_an_editor_pad_drag_regenerates_nothing)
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

    CasalHostSimulator sim (48000.0);
    const auto lib = sim.processor.getLibrary();
    CHECK (lib != nullptr && lib->styles.size() > 0);
    sim.processor.getBank().setRecipe (0, casal::makeRecipe (lib->styles.names.id[0], 19, 50, 50)); // a part that pad automation can rewrite
    sim.processor.syncPadToRecipe();
    SavingHost host;
    sim.processor.addListener (&host);
    sim.processor.movePadHostGesture (30, 90);
    sim.processor.removeListener (&host);

    // The editor writes the cells of its own drag, so neither the save nor the timer may write them.
    CHECK (host.saves > 0);
    CHECK (! sim.processor.processPadAutomation (juce::Time::getMillisecondCounterHiRes() * 0.001 + 10.0));
    CHECK (sim.processor.getGeneratorWriteCount() == 0u);
}

TEST (casal_processor_stop_only_audition_zero_alloc_and_paired_notes)
{
    CasalHostSimulator sim (48000.0);
    sim.playHead.playing = false;
    sim.processor.getBank().current().setStrum (0);
    sim.processor.getBank().setMuted (false);

    // Warm-up one stopped block.
    sim.processBlock (256);

    std::vector<CapturedEvent> captured;
    captured.reserve (256);
    long allocs = 0;

    // Trigger a chord audition while stopped, hold, then release: strictly 0 allocs in processBlock.
    sim.processor.auditionChord (0, 0);
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    const size_t afterOn = captured.size();
    CHECK (afterOn >= 3);

    sim.processor.stopAudition();
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    CHECK (captured.size() == afterOn * 2);

    // Trigger another chord and start Play: noteOffs must flush cleanly before sequencer starts, with 0 allocs.
    sim.processor.auditionChord (4, 0);
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    // Stop transport to flush any sequencer note started during that play block.
    sim.playHead.playing = false;
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }

    // Muted while stopped must not emit audition notes.
    const size_t beforeMute = captured.size();
    sim.processor.getBank().setMuted (true);
    sim.processor.auditionNote (60);
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    CHECK (captured.size() == beforeMute);

    CHECK (allocs == 0);
    assertAllNotesPaired (captured);
}

TEST (casal_processor_midi_bind_white_key_zero_alloc_and_paired_notes)
{
    CasalHostSimulator sim (48000.0);
    sim.playHead.playing = false;
    sim.processor.getBank().setBindOn (true);
    sim.processor.getBank().setTransposeOn (false);
    sim.processor.getBank().setFollowOn (false);
    sim.processor.getBank().current().setStrum (0);
    sim.processor.syncMidiBindDefaults();

    sim.processBlock (256); // warm-up

    std::vector<CapturedEvent> captured;
    captured.reserve (256);
    long allocs = 0;

    // Press C2 (48) while stopped -> triggers full voiced I triad, consumes raw C2, 0 allocs.
    sim.midi.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 10);
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    const size_t afterOn = captured.size();
    CHECK (afterOn >= 3);

    // Release C2 (48) -> paired noteOffs, 0 allocs.
    sim.midi.addEvent (juce::MidiMessage::noteOff (1, 48), 10);
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    CHECK (captured.size() == afterOn * 2);

    // Press D2 (50) and enter Play -> cuts direct audition notes cleanly and lets sequencer follow chord, 0 allocs.
    sim.midi.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 100), 0);
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    sim.playHead.playing = true;
    sim.playHead.ppq = 0.0;
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }
    sim.midi.addEvent (juce::MidiMessage::noteOff (1, 50), 0);
    sim.playHead.playing = false;
    {
        AllocGuard guard;
        sim.processBlock (256, &captured);
        allocs += guard.count();
    }

    CHECK (allocs == 0);
    assertAllNotesPaired (captured);
}

// the cost of the message-thread timer step of 8 idle instances (Link off, nothing pending), 1000 ticks each. Printed, not asserted
// (a timing is not a test); the before and after figures are in C121.
TEST (casal_processor_idle_timer_bench_8_instances_1000_ticks)
{
    constexpr int kInstances = 8, kTicks = 1000;
    std::vector<std::unique_ptr<CasalProcessor>> procs;
    for (int i = 0; i < kInstances; ++i)
        procs.push_back (std::make_unique<CasalProcessor>());

    const auto t0 = std::chrono::steady_clock::now();
    for (int tick = 0; tick < kTicks; ++tick)
        for (auto& p : procs)
            p->runLinkTimerStep();
    const auto us = std::chrono::duration_cast<std::chrono::microseconds> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("[bench] idle timer: %d instances x %d ticks = %lld us (%.3f us per tick)\n", kInstances, kTicks, (long long) us,
                 (double) us / (kInstances * kTicks));
    CHECK (us >= 0);
}

// ---- Pazo's live Pull/Push in memory. The test plays pazo-link with its own mapping of a private bus: it bumps the
// generations and reads and writes live/ as tools/pazo_link.h does (and, in the last test, runs pazo_link.h itself on another thread).

#include "CasalSong.h"
#include "CasalUndo.h"
#include "pazo_link.h"

#include <thread>

namespace
{
struct LiveRig
{
    juce::File dir;
    std::string segment;
    CasalHostSimulator sim;
    linkbus::Bus pazo; // pazo-link's mapping
    static constexpr int kBlock = 512;

    LiveRig()
    {
        static int count = 0;
        ++count;
        dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile ("casal-live-" + juce::String ((int) testProcessId()) + "-" + juce::String (count));
        dir.deleteRecursively();
        dir.createDirectory();
        segment = "/valink1t" + std::to_string (testProcessId() % 100000) + "n" + std::to_string (count);
        linkbus::unlinkSegment (segment.c_str());
        sim.processor.startLinkForTests (dir.getChildFile ("link.json"), segment.c_str());
        tick(); // opens the bus and claims a slot
        pazo.open (segment.c_str(), linkbus::nowMs());
        tick();
    }

    ~LiveRig()
    {
        linkbus::unlinkSegment (segment.c_str());
        dir.deleteRecursively();
    }

    void tick() { sim.processor.runLinkTimerStep(); }
    void ticks (int n) { for (int i = 0; i < n; ++i) tick(); }
    juce::File live() const { return dir.getChildFile ("live"); }
    std::string id() const { return sim.processor.getLiveId(); }
    casal::PatternBank& bank() { return sim.processor.getBank(); }

    juce::var pull()
    {
        pazo.bump (linkbus::Generation::pull);
        tick();
        const auto f = casal::live::snapshotFile (live(), id());
        const auto v = juce::JSON::parse (f.loadFileAsString());
        f.deleteFile(); // Pazo deletes a snapshot once read
        return v;
    }

    juce::var push (const juce::var& payload, juce::int64 editRev)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", juce::String (id()));
        o->setProperty ("kind", "casal");
        o->setProperty ("edit_rev", editRev);
        o->setProperty ("payload", payload);
        casal::live::writeAtomically (casal::live::patchFile (live(), id()), juce::JSON::toString (juce::var (o)));
        pazo.bump (linkbus::Generation::push);
        tick();
        const auto f = casal::live::ackFile (live(), id());
        const auto v = juce::JSON::parse (f.loadFileAsString());
        f.deleteFile();
        return v;
    }

    // The bus's editRev of this instance, as `pazo-link list` reads it.
    juce::int64 listedEditRev()
    {
        const auto v = juce::JSON::parse (juce::String (pazolink::list (pazo).json));
        for (const auto& inst : *v["instances"].getArray())
            if (inst["id"].toString().toStdString() == id())
                return (juce::int64) inst["edit_rev"];
        return -1;
    }

    // `blocks` blocks from where the play head is, advancing it.
    void play (int blocks, bool playing = true)
    {
        for (int i = 0; i < blocks; ++i)
        {
            sim.playHead.playing = playing;
            sim.processBlock (kBlock);
            if (playing)
                sim.playHead.ppq += kBlock * sim.playHead.bpm / 60.0 / sim.sampleRate;
        }
    }
};

// The snapshot's song with `edit` applied to this track's parts, written back as Pazo would send it.
template <typename Edit>
juce::var patchedPayload (const juce::var& snapshot, Edit&& edit)
{
    const auto song = casal::readSongFile (juce::JSON::toString (snapshot["payload"]));
    CHECK (song.has_value());
    if (! song)
        return {};
    auto b = casal::instanceBank (*song, 0);
    edit (b);
    std::array<std::string, casal::kPatterns> chords, keys;
    for (int i = 0; i < casal::kPatterns; ++i)
    {
        chords[(size_t) i] = casal::chordKey (b.patterns[(size_t) i]);
        keys[(size_t) i] = casal::keyKey (b.patterns[(size_t) i]);
    }
    return juce::JSON::parse (casal::writeSongFile (song->root, song->tracks[0].name, song->tracks[0].ownHarmony, b, *song->library, chords, keys));
}

int payloadStep (const juce::var& snapshot, int part, int lane, int step)
{
    const auto song = casal::readSongFile (juce::JSON::toString (snapshot["payload"]));
    return song ? (int) casal::instanceBank (*song, 0).patterns[(size_t) part].steps[(size_t) lane][(size_t) step] : -1;
}
} // namespace

TEST (casal_live_pull_writes_unsaved_edits_with_gen_and_edit_rev)
{
    LiveRig rig;
    CHECK (! rig.id().empty());
    rig.bank().slot (0).setStep (casal::PitchA, 3, 5); // never saved: there is no song file at all
    rig.ticks (8);
    const auto rev = (juce::int64) rig.sim.processor.getEditRev();
    CHECK (rev >= 1);
    CHECK (rig.listedEditRev() == rev);

    const auto snap = rig.pull();
    CHECK (snap.isObject());
    CHECK ((juce::int64) snap["gen"] == (juce::int64) rig.pazo.generation (linkbus::Generation::pull));
    CHECK (snap["id"].toString().toStdString() == rig.id());
    CHECK (snap["kind"].toString() == "casal");
    CHECK ((juce::int64) snap["edit_rev"] == rev);
    CHECK ((int) snap["active_part"] == 1);
    CHECK (snap["track"].toString() == "Track 1");
    CHECK (! snap.hasProperty ("last_patch_cancelled"));
    CHECK (payloadStep (snap, 0, casal::PitchA, 3) == 5);
}

TEST (casal_live_push_of_the_same_song_changes_nothing)
{
    LiveRig rig;
    const auto before = rig.bank().snapshot();
    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    const auto ack = rig.push (patchedPayload (snap, [] (casal::BankSnapshot&) {}), rev);
    CHECK (ack["status"].toString() == "applied");
    CHECK ((juce::int64) ack["gen"] == (juce::int64) rig.pazo.generation (linkbus::Generation::push));
    CHECK ((juce::int64) ack["new_edit_rev"] == rev);
    CHECK (rig.bank().snapshot().patterns == before.patterns);
    CHECK (rig.sim.processor.getLiveNotice().state == casal::live::Notice::none);
    CHECK (! casal::live::patchFile (rig.live(), rig.id()).existsAsFile()); // read and deleted
}

TEST (casal_live_push_stopped_applies_now_as_one_undo_step_and_undo_bumps_edit_rev)
{
    LiveRig rig;
    rig.play (2, false);
    casal::PartHistory history; // as the editor keeps it (settle every few ticks)
    std::array<casal::PartState, casal::kPatterns> now;
    const auto stateOf = [&] (int i) { return casal::PartState { rig.bank().slot (i).snapshot(), rig.bank().recipe (i) }; };
    for (int i = 0; i < casal::kPatterns; ++i)
        now[(size_t) i] = stateOf (i);
    history.reset (now);

    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    const int oldPitch = rig.bank().slot (0).step (casal::PitchA, 0);
    const auto payload = patchedPayload (snap, [&] (casal::BankSnapshot& b)
    {
        b.patterns[0].steps[casal::PitchA][0] = (uint8_t) (oldPitch == 7 ? 8 : 7);
        b.patterns[1].steps[casal::Gate][0] = 1;
        b.names[1] = "Drop";
    });
    const auto ack = rig.push (payload, rev);
    CHECK (ack["status"].toString() == "applied");
    CHECK ((juce::int64) ack["new_edit_rev"] == rev + 1);
    CHECK (rig.bank().slot (0).step (casal::PitchA, 0) == (oldPitch == 7 ? 8 : 7));
    CHECK (rig.bank().slot (1).step (casal::Gate, 0) == 1);
    CHECK (rig.bank().partName (1) == "Drop");
    CHECK (rig.sim.processor.getLiveNotice().state == casal::live::Notice::applied);
    CHECK (rig.sim.processor.getLiveNotice().parts.contains ("Drop"));
    CHECK (rig.sim.processor.hasUnsaved() || rig.sim.processor.songWorking.isNotEmpty()); // the song file is never written
    rig.ticks (8);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 1); // counted once
    CHECK (rig.listedEditRev() == rev + 1);

    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < casal::kPatterns; ++i)
            history.settle (i, stateOf (i), false);
    CHECK (history.size (0) == 1);
    CHECK (history.size (1) == 1);
    const auto* back = history.undo (1, stateOf (1));
    CHECK (back != nullptr);
    if (back != nullptr)
        rig.bank().slot (1).load (back->snap);
    rig.ticks (8);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 2); // the undo is a change of the state too

    // Pazo pushing on the editRev it was told no longer matches: nothing is overwritten.
    const auto again = rig.push (payload, rev + 1);
    CHECK (again["status"].toString() == "conflict");
    CHECK ((juce::int64) again["current_edit_rev"] == rev + 2);
    CHECK (rig.bank().slot (1).step (casal::Gate, 0) == 0);
}

TEST (casal_live_push_rejects_a_stale_edit_rev_without_touching_anything)
{
    LiveRig rig;
    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    rig.bank().slot (0).setStep (casal::PitchA, 2, 9); // the user edits while the LLM thinks
    const auto payload = patchedPayload (snap, [] (casal::BankSnapshot& b) { b.patterns[0].steps[casal::PitchA][2] = 4; });
    const auto ack = rig.push (payload, rev); // the push itself looks again: no need to wait for the ~250 ms check
    CHECK (ack["status"].toString() == "conflict");
    CHECK ((juce::int64) ack["current_edit_rev"] == rev + 1);
    CHECK (! ack.hasProperty ("new_edit_rev"));
    CHECK (rig.bank().slot (0).step (casal::PitchA, 2) == 9);
    CHECK (rig.sim.processor.getLiveNotice().state == casal::live::Notice::none);
}

TEST (casal_live_push_while_playing_waits_for_the_bar_line_without_allocating)
{
    LiveRig rig;
    rig.sim.playHead.ppq = 1.0; // inside the first bar
    rig.play (2);
    rig.tick();
    const auto snap = rig.pull();
    CHECK ((bool) snap["playing"]);
    const auto rev = (juce::int64) snap["edit_rev"];
    const int oldPitch = rig.bank().slot (0).step (casal::PitchA, 0);
    const int newPitch = oldPitch == 7 ? 8 : 7;
    const auto payload = patchedPayload (snap, [&] (casal::BankSnapshot& b)
    {
        b.patterns[0].steps[casal::PitchA][0] = (uint8_t) newPitch;
        b.patterns[1].steps[casal::Gate][0] = 1;
    });
    rig.play (1); // the host keeps calling while Pazo works (a quiet host for 250 ms counts as stopped)
    const auto ack = rig.push (payload, rev);
    CHECK (ack["status"].toString() == "queued");
    CHECK ((juce::int64) ack["new_edit_rev"] == rev + 1);
    CHECK (rig.bank().slot (1).step (casal::Gate, 0) == 1);          // not playing: now
    CHECK (rig.bank().slot (0).step (casal::PitchA, 0) == oldPitch); // playing: at its boundary
    CHECK (rig.sim.processor.getLiveNotice().state == casal::live::Notice::waiting);
    CHECK (payloadStep (rig.pull(), 0, casal::PitchA, 0) == newPitch); // the snapshot already has it as it will be
    rig.play (1);
    rig.tick();

    long allocs = 0;
    while (rig.sim.playHead.ppq + LiveRig::kBlock * rig.sim.playHead.bpm / 60.0 / rig.sim.sampleRate < 4.0)
    {
        AllocGuard guard;
        rig.play (1);
        allocs += guard.count();
        CHECK (rig.bank().slot (0).step (casal::PitchA, 0) == oldPitch);
    }
    {
        AllocGuard guard;
        rig.play (1); // the block with the bar line
        allocs += guard.count();
    }
    CHECK (allocs == 0);
    CHECK (rig.bank().slot (0).step (casal::PitchA, 0) == newPitch);
    rig.ticks (9);
    CHECK (rig.sim.processor.getLiveNotice().state == casal::live::Notice::applied);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 1); // landing is not another change
}

TEST (casal_live_edit_of_the_waiting_part_cancels_its_patch_and_the_next_snapshot_says_so)
{
    LiveRig rig;
    rig.sim.playHead.ppq = 0.5;
    rig.play (2);
    rig.tick();
    const auto snap = rig.pull();
    const auto rev = (juce::int64) snap["edit_rev"];
    const int oldPitch = rig.bank().slot (0).step (casal::PitchA, 0);
    const auto payload = patchedPayload (snap, [&] (casal::BankSnapshot& b)
    {
        b.patterns[0].steps[casal::PitchA][0] = (uint8_t) (oldPitch == 7 ? 8 : 7);
    });
    rig.play (1);
    const auto ack = rig.push (payload, rev);
    CHECK (ack["status"].toString() == "queued");

    rig.bank().slot (0).setStep (casal::PitchA, 5, 3); // the user edits the part that waits
    rig.tick();
    CHECK (rig.sim.processor.getLiveNotice().state == casal::live::Notice::cancelled);
    CHECK (! casal::live::ackFile (rig.live(), rig.id()).existsAsFile()); // no acknowledgement outside a push
    rig.play (250); // well past the bar line
    CHECK (rig.bank().slot (0).step (casal::PitchA, 0) == oldPitch);
    CHECK (rig.bank().slot (0).step (casal::PitchA, 5) == 3);
    rig.ticks (8);
    CHECK ((juce::int64) rig.sim.processor.getEditRev() == rev + 2); // the patch, then the user's edit

    const auto next = rig.pull();
    CHECK (next["last_patch_cancelled"].isObject());
    CHECK (next["last_patch_cancelled"]["reason"].toString() == "user_edit");
    CHECK (rig.pull()["last_patch_cancelled"].isVoid()); // said once
}

// The plugin against pazo_link.h itself: pull and push run on another thread (they wait with usleep) while this one is the message thread.
TEST (casal_live_answers_pazo_link_pull_and_push)
{
    LiveRig rig;
    pazolink::Options options;
    options.segment = rig.segment;
    options.liveDir = rig.live().getFullPathName().toStdString();
    rig.live().createDirectory();
    const auto run = [&] (bool pull)
    {
        pazolink::Result result;
        std::atomic<bool> done { false };
        std::thread pazo ([&]
        {
            linkbus::Bus bus;
            bus.open (rig.segment.c_str(), linkbus::nowMs());
            result = pull ? pazolink::pull (bus, options) : pazolink::push (bus, options);
            done = true;
        });
        while (! done)
        {
            rig.tick();
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }
        pazo.join();
        return juce::JSON::parse (juce::String (result.json));
    };

    const auto index = run (true);
    CHECK (index["status"].toString() == "ok");
    const auto* instances = index["instances"].getArray();
    CHECK (instances != nullptr && instances->size() == 1);
    if (instances == nullptr || instances->isEmpty())
        return;
    const auto file = (*instances)[0]["file"].toString();
    CHECK (file == juce::String (rig.id()) + ".json");
    const auto snap = juce::JSON::parse (rig.live().getChildFile (file).loadFileAsString());
    CHECK ((juce::int64) snap["gen"] == (juce::int64) index["gen"]);

    auto* o = new juce::DynamicObject();
    o->setProperty ("id", juce::String (rig.id()));
    o->setProperty ("kind", "casal");
    o->setProperty ("edit_rev", snap["edit_rev"]);
    o->setProperty ("payload", patchedPayload (snap, [] (casal::BankSnapshot& b) { b.patterns[2].steps[casal::Gate][0] = 1; }));
    casal::live::writeAtomically (casal::live::patchFile (rig.live(), rig.id()), juce::JSON::toString (juce::var (o)));
    const auto pushed = run (false);
    const auto result = pushed["results"][juce::Identifier (juce::String (rig.id()))];
    CHECK (result["status"].toString() == "applied");
    CHECK ((juce::int64) result["new_edit_rev"] == (juce::int64) snap["edit_rev"] + 1);
    CHECK (rig.bank().slot (2).step (casal::Gate, 0) == 1);
}

TEST (casal_octave_editor_change_notifies_host_with_a_gesture)
{
    CasalHostSimulator sim (48000.0);
    auto* param = sim.findParam ("transpose");
    struct Listener : juce::AudioProcessorParameter::Listener
    {
        int begins = 0, ends = 0, changes = 0;
        void parameterValueChanged (int, float) override { ++changes; }
        void parameterGestureChanged (int, bool starting) override { starting ? ++begins : ++ends; }
    } listener;
    param->addListener (&listener);
    param->setValue (param->getValueForText ("3"));
    sim.processor.setHostTransposeFromEditor (15);
    CHECK (sim.processor.getBank().getHostTranspose() == 15);
    CHECK (listener.begins == 1 && listener.ends == 1 && listener.changes == 1);
    param->removeListener (&listener);
}

// A style, Pazo, undo or a part change writes the part without going through a host parameter: the timer tells the host.
TEST (casal_part_parameters_changed_in_the_bank_reach_the_host)
{
    CasalHostSimulator sim (48000.0);
    auto* slide = sim.findParam ("laneSlide");
    auto* swing = sim.findParam ("swing");
    struct Listener : juce::AudioProcessorParameter::Listener
    {
        int begins = 0, ends = 0, changes = 0;
        float last = -1.0f;
        void parameterValueChanged (int, float v) override { ++changes; last = v; }
        void parameterGestureChanged (int, bool starting) override { starting ? ++begins : ++ends; }
    } lane, amount;
    slide->addListener (&lane);
    swing->addListener (&amount);

    sim.processor.runLinkTimerStep();
    CHECK (lane.changes == 0 && amount.changes == 0); // nothing moved

    sim.processor.getBank().current().setLaneOn (casal::Slide, true);
    sim.processor.getBank().current().setSwing (60);
    sim.processor.runLinkTimerStep();
    sim.processor.runLinkTimerStep();
    CHECK (lane.changes == 1 && lane.last == 1.0f && lane.begins == 1 && lane.ends == 1);
    CHECK (amount.changes == 1 && amount.last == swing->getValue() && amount.begins == 1 && amount.ends == 1);

    // What the host sets itself is not sent back to it.
    slide->setValue (0.0f);
    slide->sendValueChangedMessageToListeners (0.0f);
    sim.processor.runLinkTimerStep();
    CHECK (lane.changes == 2 && lane.begins == 1);

    slide->removeListener (&lane);
    swing->removeListener (&amount);
}

TEST (casal_track_name_follows_daw_when_default_and_accepts_link_rename)
{
    LiveRig rig;
    CHECK (rig.bank().getSongLink().track.empty());

    // Host names the track "Bass" -> adopted while instance has default name.
    juce::AudioProcessor::TrackProperties props;
    props.name = juce::String ("Bass");
    rig.sim.processor.updateTrackProperties (props);
    rig.tick();
    CHECK (rig.bank().getSongLink().track == "Bass");
    CHECK (rig.bank().getWantedTrack() == "Bass");

    // Host renames the track -> adopted as long as it was DAW-inherited.
    props.name = juce::String ("Sub Bass");
    rig.sim.processor.updateTrackProperties (props);
    rig.tick();
    CHECK (rig.bank().getSongLink().track == "Sub Bass");

    // Link single-track patch can explicitly rename the track to "Acid Bass".
    const auto snap = rig.pull();
    const auto editRev = (juce::int64) snap["edit_rev"];
    auto song = snap["payload"].clone();
    auto* tracks = song.getProperty ("tracks", {}).getArray();
    CHECK (tracks != nullptr && tracks->size() == 1);
    tracks->getReference (0).getDynamicObject()->setProperty ("name", "Acid Bass");
    const auto ack = rig.push (song, editRev);
    CHECK (ack["status"].toString() == "applied");
    CHECK (rig.bank().getSongLink().track == "Acid Bass");

    // Host rename afterwards does NOT overwrite the explicit track name.
    props.name = juce::String ("Other Track");
    rig.sim.processor.updateTrackProperties (props);
    rig.tick();
    CHECK (rig.bank().getSongLink().track == "Acid Bass");
}

TEST (casal_live_patch_changes_song_mode_and_synth_profile_and_rejects_unknown_profile)
{
    LiveRig rig;
    const auto snap0 = rig.pull();
    CHECK (snap0.hasProperty ("synth_profile"));
    CHECK (snap0["synth_profile"].toString().isEmpty());
    CHECK (! (bool) snap0["song_mode"]);
    const auto rev0 = (juce::int64) snap0["edit_rev"];

    auto pushEnvelope = [&] (const juce::var& payload, juce::int64 editRev,
                             const std::optional<bool>& songMode,
                             const std::optional<juce::String>& synthProfile)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", juce::String (rig.id()));
        o->setProperty ("kind", "casal");
        o->setProperty ("edit_rev", editRev);
        o->setProperty ("payload", payload);
        if (songMode)
            o->setProperty ("song_mode", *songMode);
        if (synthProfile)
            o->setProperty ("synth_profile", *synthProfile);
        casal::live::writeAtomically (casal::live::patchFile (rig.live(), rig.id()), juce::JSON::toString (juce::var (o)));
        rig.pazo.bump (linkbus::Generation::push);
        rig.tick();
        const auto f = casal::live::ackFile (rig.live(), rig.id());
        const auto v = juce::JSON::parse (f.loadFileAsString());
        f.deleteFile();
        return v;
    };

    const auto badAck = pushEnvelope (snap0["payload"], rev0, true, juce::String ("no-such-synth"));
    CHECK (badAck["status"].toString() == "error");
    CHECK (badAck["message"].toString().containsIgnoreCase ("unknown synth profile"));
    CHECK (rig.bank().getSynthProfile().empty());
    CHECK (! rig.bank().getSongMode());

    const auto okAck = pushEnvelope (snap0["payload"], rev0, true, juce::String ("arturia"));
    CHECK (okAck["status"].toString() == "applied");
    const auto rev1 = (juce::int64) okAck["new_edit_rev"];
    CHECK (rev1 == rev0 + 1);
    CHECK (rig.bank().getSynthProfile() == "arturia");
    CHECK (rig.bank().getSongMode());

    const auto snap1 = rig.pull();
    CHECK (snap1["synth_profile"].toString() == "arturia");
    CHECK ((bool) snap1["song_mode"]);

    const auto resetAck = pushEnvelope (snap1["payload"], rev1, false, juce::String (""));
    CHECK (resetAck["status"].toString() == "applied");
    CHECK ((juce::int64) resetAck["new_edit_rev"] == rev1 + 1);
    CHECK (rig.bank().getSynthProfile().empty());
    CHECK (! rig.bank().getSongMode());
}
