#pragma once

// MIDI Bind (C119, Phase 4 Option A): 1-finger chord trigger mapped to white keys (C2, D2, E2, F2, G2, A2, B2, C3...
// like Scaler 3). Pure, no JUCE, zero allocation, zero locks on the audio thread.
// The message thread publishes the active Chord Palette cards into `MidiBindTable` (one uint32_t atomic per pad).
// On the audio thread, pressing a mapped white key resolves the pad's (degree, quality) live through the pattern's
// active Voice (voicing, register, voice leading, strum):
// - In Stop (unmuted): emits the voiced chord directly to MIDI output (paired noteOff on key release, Play, Mute or All Notes Off).
// - In Play: drives `transport.followChord` so the polyrhythmic engine plays the bound chord in real time.
// - With Capture ON: feeds the voiced chord's notes into CaptureQueue so Capture records both diatonic and borrowed chords.
#include "CasalAudition.h"
#include "CasalCaptureQueue.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace casal
{

inline constexpr int kMaxBindPads = 16;
inline constexpr int kDefaultBindStartNote = 48; // C2 (center of default C1..C3 transpose range; white keys C2..D4)

struct BindPad
{
    uint8_t degree = 0;  // 0..11 diatonic, 12..23 chromatic
    uint8_t quality = 0; // 0 = Auto, 1..N = quality index + 1
    bool valid = false;
};

// Semitone offsets of white keys within an octave (C, D, E, F, G, A, B).
inline constexpr int kWhiteKeySemis[7] = { 0, 2, 4, 5, 7, 9, 11 };

// Maps pad index `0..kMaxBindPads-1` to its white-key MIDI note starting from `startC` (snapped down to C).
inline int whiteKeyForPad (int padIndex, int startC = kDefaultBindStartNote) noexcept
{
    if (padIndex < 0)
        return -1;
    const int baseC = (startC / 12) * 12;
    const int oct = padIndex / 7;
    const int step = padIndex % 7;
    const int note = baseC + oct * 12 + kWhiteKeySemis[step];
    return (note >= 0 && note <= 127) ? note : -1;
}

// Reverse lookup: MIDI note -> pad index `0..numPads-1`, or -1 if black key or out of bound range.
inline int padForWhiteKey (int midiNote, int startC = kDefaultBindStartNote, int numPads = kMaxBindPads) noexcept
{
    const int baseC = (startC / 12) * 12;
    if (midiNote < baseC || midiNote > 127 || numPads <= 0)
        return -1;
    const int diff = midiNote - baseC;
    const int oct = diff / 12;
    const int semi = diff % 12;
    int step = -1;
    for (int i = 0; i < 7; ++i)
        if (kWhiteKeySemis[i] == semi)
            step = i;
    if (step < 0)
        return -1;
    const int idx = oct * 7 + step;
    return (idx >= 0 && idx < std::min (numPads, kMaxBindPads)) ? idx : -1;
}

// Short display name for a pad's white key.
inline void formatWhiteKeyLabel (int padIndex, char out[8], int startC = kDefaultBindStartNote) noexcept
{
    static constexpr const char kLetters[7] = { 'C', 'D', 'E', 'F', 'G', 'A', 'B' };
    const int note = whiteKeyForPad (padIndex, startC);
    if (note < 0)
    {
        out[0] = '\0';
        return;
    }
    const int oct = (note / 12) - 2; // Casal/Logic convention: MIDI 60 = C3, MIDI 48 = C2
    const int step = padIndex % 7;
    int pos = 0;
    out[pos++] = kLetters[step];
    if (oct < 0)
    {
        out[pos++] = '-';
        out[pos++] = (char) ('0' + (-oct));
    }
    else
    {
        out[pos++] = (char) ('0' + oct);
    }
    out[pos] = '\0';
}

// Wait-free atomic chord pad table (message thread writes, audio thread reads).
class MidiBindTable
{
public:
    MidiBindTable() noexcept
    {
        setDiatonicDefaults (0);
    }

    void setPads (const BindPad* pads, int n) noexcept
    {
        const int clamped = std::clamp (n, 0, kMaxBindPads);
        for (int i = 0; i < kMaxBindPads; ++i)
        {
            if (i < clamped && pads != nullptr && pads[i].valid)
                slots[(size_t) i].store (pack (pads[i]), std::memory_order_relaxed);
            else
                slots[(size_t) i].store (0u, std::memory_order_relaxed);
        }
        padCount.store (clamped, std::memory_order_release);
    }

    void setDiatonicDefaults (int mode) noexcept
    {
        const int n = std::min (scaleDef (mode).size, kMaxBindPads);
        std::array<BindPad, kMaxBindPads> defaults {};
        for (int i = 0; i < n; ++i)
            defaults[(size_t) i] = { (uint8_t) i, 0, true };
        setPads (defaults.data(), n);
    }

    int count() const noexcept
    {
        return std::clamp (padCount.load (std::memory_order_acquire), 0, kMaxBindPads);
    }

    bool readPad (int index, BindPad& out) const noexcept
    {
        if (index < 0 || index >= kMaxBindPads)
            return false;
        const uint32_t raw = slots[(size_t) index].load (std::memory_order_relaxed);
        if ((raw & kValidBit) == 0u)
            return false;
        out.degree = (uint8_t) (raw & 0xffu);
        out.quality = (uint8_t) ((raw >> 8) & 0xffu);
        out.valid = true;
        return true;
    }

private:
    static constexpr uint32_t kValidBit = 1u << 16;

    static uint32_t pack (const BindPad& p) noexcept
    {
        return kValidBit | ((uint32_t) p.degree & 0xffu) | (((uint32_t) p.quality & 0xffu) << 8);
    }

    std::array<std::atomic<uint32_t>, kMaxBindPads> slots {};
    std::atomic<int> padCount { 0 };
};

// Audio-thread state for MIDI Bind (zero alloc, zero locks, guaranteed paired noteOffs).
class MidiBindState
{
public:
    static constexpr int kMaxEvents = kMaxVoices * 4;

    void reset() noexcept
    {
        heldKey = -1;
        hasActiveChord = false;
        soundingCount = 0;
        pendingCount = 0;
        capturedCount = 0;
        strumCounter = 0;
    }

    bool chordActive() const noexcept { return hasActiveChord; }
    const Chord& chord() const noexcept { return activeChord; }
    bool isSounding() const noexcept { return soundingCount > 0; }
    int activeKey() const noexcept { return heldKey; }

    // Closes any sounding MIDI output notes (e.g. when entering Play, Mute, All Notes Off, or disabling MIDI Bind).
    void cutSounding (int sample, Event* out, int& outCount, int maxOut) noexcept
    {
        for (int i = 0; i < soundingCount; ++i)
            if (outCount < maxOut)
                out[outCount++] = { sample, false, soundingNote[(size_t) i], 0, soundingChannel[(size_t) i] };
        soundingCount = 0;
        pendingCount = 0;
    }

    void allNotesOff (int sample, Event* out, int& outCount, int maxOut,
                      NoteQueue* captureQueue, bool capturingNow, uint64_t* shownWords) noexcept
    {
        cutSounding (sample, out, outCount, maxOut);
        releaseCaptured (captureQueue, capturingNow, shownWords);
        heldKey = -1;
        hasActiveChord = false;
    }

    bool handleNoteOn (int midiNote, int startC, const MidiBindTable& table,
                       const Pattern& pat, const ChordShapes& shapes, int hostTranspose,
                       bool emitToOutput, double sampleRate, int sampleInBlock,
                       Event* out, int& outCount, int maxOut,
                       NoteQueue* captureQueue, bool capturingNow, uint64_t* shownWords) noexcept
    {
        const int padIdx = padForWhiteKey (midiNote, startC, table.count());
        if (padIdx < 0)
            return false;
        BindPad pad {};
        if (! table.readPad (padIdx, pad))
            return false;

        // Release any previous held bind chord cleanly first (monophonic chord trigger, like Scaler 3).
        cutSounding (sampleInBlock, out, outCount, maxOut);
        releaseCaptured (captureQueue, capturingNow, shownWords);

        activeChord = resolveChord (shapes, pat.getRoot(), pat.getMode(), pad.degree, pad.quality, pat.getHarmonize(), pat.getShape());
        hasActiveChord = activeChord.count > 0;
        heldKey = midiNote;

        const AuditionRequest req = buildChordAudition (pat, shapes, pad.degree, pad.quality,
                                                        pat.getChannel(), nullptr, hostTranspose, strumCounter++);

        // Feed Capture & Chord display  with the resolved voiced notes.
        if (capturingNow || shownWords != nullptr)
        {
            capturedCount = std::min (req.count, kMaxVoices);
            for (int i = 0; i < capturedCount; ++i)
            {
                const int n = std::clamp (req.note[(size_t) i], 0, 127);
                capturedNote[(size_t) i] = n;
                if (capturingNow && captureQueue != nullptr)
                    captureQueue->push (n, true);
                if (shownWords != nullptr)
                    shownWords[n >> 6] |= (uint64_t { 1 } << (n & 63));
            }
        }

        if (emitToOutput && req.count > 0)
        {
            const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
            const int n = std::min (req.count, kMaxVoices);
            for (int i = 0; i < n; ++i)
            {
                const int delaySamples = (int) std::max (0L, std::lround (req.delayMs[(size_t) i] * sr / 1000.0));
                pendingNote[(size_t) pendingCount] = req.note[(size_t) i];
                pendingVelocity[(size_t) pendingCount] = req.velocity[(size_t) i];
                pendingChannel[(size_t) pendingCount] = req.channel;
                pendingSamples[(size_t) pendingCount] = sampleInBlock + delaySamples;
                ++pendingCount;
            }
        }
        return true;
    }

    bool handleNoteOff (int midiNote, int startC, const MidiBindTable& table,
                        int sampleInBlock, Event* out, int& outCount, int maxOut,
                        NoteQueue* captureQueue, bool capturingNow, uint64_t* shownWords) noexcept
    {
        const int padIdx = padForWhiteKey (midiNote, startC, table.count());
        if (padIdx < 0)
            return false;
        if (midiNote == heldKey)
        {
            cutSounding (sampleInBlock, out, outCount, maxOut);
            releaseCaptured (captureQueue, capturingNow, shownWords);
            heldKey = -1;
            hasActiveChord = false;
        }
        return true;
    }

    void flushPending (int numSamples, Event* out, int& outCount, int maxOut) noexcept
    {
        if (numSamples <= 0)
            return;
        int remaining = 0;
        for (int i = 0; i < pendingCount; ++i)
        {
            const int s = pendingSamples[(size_t) i];
            if (s < numSamples)
            {
                if (outCount < maxOut && soundingCount < kMaxVoices)
                {
                    const int note = pendingNote[(size_t) i];
                    const int vel = pendingVelocity[(size_t) i];
                    const int ch = pendingChannel[(size_t) i];
                    out[outCount++] = { std::max (0, s), true, note, vel, ch };
                    soundingNote[(size_t) soundingCount] = note;
                    soundingChannel[(size_t) soundingCount] = ch;
                    ++soundingCount;
                }
            }
            else
            {
                pendingNote[(size_t) remaining] = pendingNote[(size_t) i];
                pendingVelocity[(size_t) remaining] = pendingVelocity[(size_t) i];
                pendingChannel[(size_t) remaining] = pendingChannel[(size_t) i];
                pendingSamples[(size_t) remaining] = s - numSamples;
                ++remaining;
            }
        }
        pendingCount = remaining;
    }

private:
    void releaseCaptured (NoteQueue* captureQueue, bool capturingNow, uint64_t* shownWords) noexcept
    {
        for (int i = 0; i < capturedCount; ++i)
        {
            const int n = capturedNote[(size_t) i];
            if (capturingNow && captureQueue != nullptr)
                captureQueue->push (n, false);
            if (shownWords != nullptr)
                shownWords[n >> 6] &= ~(uint64_t { 1 } << (n & 63));
        }
        capturedCount = 0;
    }

    int heldKey = -1;
    bool hasActiveChord = false;
    Chord activeChord;
    uint32_t strumCounter = 0;

    std::array<int, kMaxVoices> soundingNote {};
    std::array<int, kMaxVoices> soundingChannel {};
    int soundingCount = 0;

    std::array<int, kMaxVoices> pendingNote {};
    std::array<int, kMaxVoices> pendingVelocity {};
    std::array<int, kMaxVoices> pendingChannel {};
    std::array<int, kMaxVoices> pendingSamples {};
    int pendingCount = 0;

    std::array<int, kMaxVoices> capturedNote {};
    int capturedCount = 0;
};

} // namespace casal
