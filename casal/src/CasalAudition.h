#pragma once

// Stop-only MIDI audition: pure, no JUCE, no allocation, no locks on the audio thread.
// The message thread builds a chord (using the pattern's active Voice: voicing, register, voice leading and strum)
// or a single note (mini-keyboard in KEY) and pushes it to a lock-free SPSC queue. The audio thread emits paired
// noteOn/noteOff events ONLY while the host transport is stopped and the instance is unmuted. Any transition to
// Play, Mute, a new audition, a stop request, or prepareToPlay cleanly closes every sounding note on its original
// channel and cancels any still-pending strummed notes without emitting stray noteOffs.
#include "CasalEngine.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace casal
{

struct AuditionRequest
{
    bool stop = false;
    int count = 0;
    int channel = 1;
    std::array<int, kMaxVoices> note {};
    std::array<int, kMaxVoices> velocity {};
    std::array<int, kMaxVoices> delayMs {};
};

// Lock-free SPSC ring buffer (message thread -> audio thread) with a guaranteed stop fallback if the ring ever fills.
class AuditionQueue
{
public:
    static constexpr size_t kCapacity = 32;
    static constexpr size_t kMask = kCapacity - 1;

    bool push (const AuditionRequest& req) noexcept
    {
        const uint32_t w = writeIdx.load (std::memory_order_relaxed);
        const uint32_t r = readIdx.load (std::memory_order_acquire);
        if (w - r >= kCapacity)
        {
            if (req.stop)
                overflowStopGen.fetch_add (1, std::memory_order_release);
            return false;
        }
        slots[w & kMask] = req;
        writeIdx.store (w + 1, std::memory_order_release);
        return true;
    }

    bool pushStop() noexcept
    {
        AuditionRequest req;
        req.stop = true;
        return push (req);
    }

    bool pop (AuditionRequest& out) noexcept
    {
        const uint32_t r = readIdx.load (std::memory_order_relaxed);
        const uint32_t w = writeIdx.load (std::memory_order_acquire);
        if (r == w)
            return false;
        out = slots[r & kMask];
        readIdx.store (r + 1, std::memory_order_release);
        return true;
    }

    uint32_t getOverflowStopGen() const noexcept
    {
        return overflowStopGen.load (std::memory_order_acquire);
    }

    // Discards unread entries from the consumer side (called on audio thread / prepareToPlay).
    void drainConsumer (uint32_t& seenOverflowStop) noexcept
    {
        AuditionRequest tmp;
        while (pop (tmp)) {}
        seenOverflowStop = getOverflowStopGen();
    }

private:
    std::array<AuditionRequest, kCapacity> slots {};
    std::atomic<uint32_t> writeIdx { 0 };
    std::atomic<uint32_t> readIdx { 0 };
    std::atomic<uint32_t> overflowStopGen { 0 };
};

// Pure builder (message thread): resolves a chord through the pattern's active Voice (voicing, register, voice leading, strum).
inline AuditionRequest buildChordAudition (const Pattern& p, const ChordShapes& shapes,
                                           int degree, int quality, int channel,
                                           const Voicing* previous = nullptr,
                                           int hostTranspose = 0,
                                           uint32_t strumCounter = 0) noexcept
{
    AuditionRequest req;
    req.stop = false;
    req.channel = std::clamp (channel, 1, 16);

    const Chord chord = resolveChord (shapes, p.getRoot(), p.getMode(), degree, quality, p.getHarmonize(), p.getShape());
    Voicing v;
    if (p.getVoiceLeading())
    {
        bool differs = false;
        if (previous != nullptr && previous->count > 0)
        {
            unsigned prevMask = 0;
            for (int i = 0; i < previous->count; ++i)
                prevMask |= 1u << (((previous->note[(size_t) i] % 12) + 12) % 12);
            differs = prevMask != chordPitchClasses (chord);
        }
        v = leadVoicing (chord, shapes.voicings, p.getVoicing(), p.getRegisterLow(), p.getRegisterHigh(), previous, differs);
    }
    else
    {
        v = voiceChord (chord, shapes.voicings, p.getVoicing(), 0);
        const int move = fitRegister (v, p.getRegisterLow(), p.getRegisterHigh());
        for (int i = 0; i < v.count; ++i)
            v.note[(size_t) i] += move;
    }

    for (int i = 0; i < v.count; ++i)
        v.note[(size_t) i] = std::clamp (v.note[(size_t) i] + hostTranspose, 0, 127);
    sortUnique (v);

    req.count = std::min (v.count, kMaxVoices);
    const int baseVelocity = std::clamp (p.getVelocity(), 1, 127);
    const int s = p.getStrum() - 1;
    const bool hasStrum = s >= 0 && s < shapes.strums.size;

    std::array<int, kMaxVoices> position {};
    for (int i = 0; i < req.count; ++i)
        position[(size_t) i] = i;

    if (hasStrum && req.count > 1)
    {
        const int order = shapes.strums.order[(size_t) s];
        const bool down = order == StrumDown || (order == StrumAlternate && (strumCounter & 1u) == 1u);
        if (down)
        {
            for (int i = 0; i < req.count; ++i)
                position[(size_t) i] = req.count - 1 - i;
        }
        else if (order == StrumRandom)
        {
            for (int i = req.count - 1; i > 0; --i)
                std::swap (position[(size_t) i],
                           position[(size_t) (hash64 ((long long) strumCounter, 40 + i, p.getSeed()) % (uint64_t) (i + 1))]);
        }
    }

    for (int i = 0; i < req.count; ++i)
    {
        const int pos = position[(size_t) i];
        req.note[(size_t) i] = v.note[(size_t) i];
        int delay = 0;
        int bonus = 0;
        if (hasStrum)
        {
            delay = std::clamp ((int) shapes.strums.offsetMs[(size_t) s][(size_t) pos], 0, kMaxStrumMs);
            bonus = (int) shapes.strums.velocity[(size_t) s][(size_t) pos];
        }
        req.delayMs[(size_t) i] = delay;
        req.velocity[(size_t) i] = std::clamp (baseVelocity + bonus, 1, 127);
    }

    return req;
}

// Pure builder (message thread): single note audition (e.g. mini-keyboard in KEY).
inline AuditionRequest buildNoteAudition (int midiNote, int velocity, int channel) noexcept
{
    AuditionRequest req;
    req.stop = false;
    req.count = 1;
    req.channel = std::clamp (channel, 1, 16);
    req.note[0] = std::clamp (midiNote, 0, 127);
    req.velocity[0] = std::clamp (velocity, 1, 127);
    req.delayMs[0] = 0;
    return req;
}

// Audio-thread audition processor. Zero allocations, zero locks, guaranteed paired noteOffs.
class Audition
{
public:
    static constexpr int kMaxEvents = kMaxVoices * 2;

    void reset() noexcept
    {
        soundingCount = 0;
        pendingCount = 0;
    }

    void prepare (AuditionQueue& queue) noexcept
    {
        reset();
        queue.drainConsumer (seenOverflowStop);
    }

    bool isSounding() const noexcept { return soundingCount > 0; }
    bool hasPending() const noexcept { return pendingCount > 0; }

    // Processes queued requests and pending strummed noteOns for this audio block.
    // Returns number of events written to `out` (in time order, noteOff before noteOn at the same sample).
    int process (AuditionQueue& queue, bool allowAudition, double sampleRate, int numSamples,
                 Event* out, int maxOut) noexcept
    {
        int count = 0;
        const auto emit = [&] (const Event& e) noexcept
        {
            if (count < maxOut)
                out[count++] = e;
        };

        const auto closeAllSounding = [&] () noexcept
        {
            for (int i = 0; i < soundingCount; ++i)
                emit ({ 0, false, soundingNote[(size_t) i], 0, soundingChannel[(size_t) i] });
            soundingCount = 0;
            pendingCount = 0;
        };

        // Drain the SPSC queue so only the latest gesture takes effect in this block.
        bool hasAction = false;
        AuditionRequest latest {};
        AuditionRequest req {};
        while (queue.pop (req))
        {
            hasAction = true;
            latest = req;
        }

        const uint32_t overflowNow = queue.getOverflowStopGen();
        if (overflowNow != seenOverflowStop)
        {
            seenOverflowStop = overflowNow;
            hasAction = true;
            latest = {};
            latest.stop = true;
        }

        if (! allowAudition)
        {
            closeAllSounding();
            return count;
        }

        if (hasAction)
        {
            // Both a stop and a new start cut whatever was sounding or waiting to strum.
            closeAllSounding();

            if (! latest.stop && latest.count > 0)
            {
                const int n = std::min (latest.count, kMaxVoices);
                const int ch = std::clamp (latest.channel, 1, 16);
                const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
                for (int i = 0; i < n; ++i)
                {
                    pendingNote[(size_t) pendingCount] = std::clamp (latest.note[(size_t) i], 0, 127);
                    pendingVelocity[(size_t) pendingCount] = std::clamp (latest.velocity[(size_t) i], 1, 127);
                    pendingChannel[(size_t) pendingCount] = ch;
                    const int delayMs = std::clamp (latest.delayMs[(size_t) i], 0, kMaxStrumMs);
                    pendingSamples[(size_t) pendingCount] = (int) std::max (0L, std::lround (delayMs * sr / 1000.0));
                    ++pendingCount;
                }
            }
        }

        if (numSamples <= 0)
            return count;

        // Emit any pending noteOns whose delay falls within [0, numSamples) and advance the rest.
        int remaining = 0;
        for (int i = 0; i < pendingCount; ++i)
        {
            const int s = pendingSamples[(size_t) i];
            if (s < numSamples)
            {
                const int note = pendingNote[(size_t) i];
                const int vel = pendingVelocity[(size_t) i];
                const int ch = pendingChannel[(size_t) i];
                if (count < maxOut && soundingCount < kMaxVoices)
                {
                    emit ({ s, true, note, vel, ch });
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

        // Insertion sort by (sample, on) so noteOff always precedes noteOn at the same sample.
        for (int i = 1; i < count; ++i)
        {
            const Event key = out[i];
            int j = i - 1;
            while (j >= 0 && (out[j].sample > key.sample || (out[j].sample == key.sample && out[j].on && ! key.on)))
            {
                out[j + 1] = out[j];
                --j;
            }
            out[j + 1] = key;
        }

        return count;
    }

private:
    std::array<int, kMaxVoices> soundingNote {};
    std::array<int, kMaxVoices> soundingChannel {};
    int soundingCount = 0;

    std::array<int, kMaxVoices> pendingNote {};
    std::array<int, kMaxVoices> pendingVelocity {};
    std::array<int, kMaxVoices> pendingChannel {};
    std::array<int, kMaxVoices> pendingSamples {};
    int pendingCount = 0;

    uint32_t seenOverflowStop = 0;
};

} // namespace casal
