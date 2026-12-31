#pragma once

// Free clock mode and optional transport diagnostics.
// Pure C++ (no JUCE): zero allocations, zero locks, safe on the audio thread.
// In Host mode, the engine sees the DAW ppq untouched. In Free mode, a local counter starts at 0.0 on Stop -> Play (so multiple
// Free instances start in phase), runs uninterrupted across host loop wraps, and resyncs to host ppq on any manual seek.
#include "CasalRecall.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace casal
{
struct HostBlock
{
    bool playing = false;
    double ppq = 0.0;
    double blockPpq = 0.0; // numSamples * ppqPerSample
    bool looping = false;
    bool hasLoop = false;
    double loopStart = 0.0;
    double loopEnd = 0.0;
};

enum class FreeClockEvent : uint8_t { None = 0, LoopWrap = 1, ManualSeek = 2 };

struct FreeClockStep
{
    double ppq = 0.0;
    FreeClockEvent event = FreeClockEvent::None;
};

class FreeClock
{
public:
    static constexpr double kJumpEps = 0.01;     // matches Engine::process / RecallState jump threshold (quarter notes)
    static constexpr double kLoopWrapTol = 0.05; // absorbs DAW block-boundary jitter at loopEnd / loopStart

    void reset() noexcept
    {
        running = false;
        freePpq = 0.0;
        lastHostEnd = 0.0;
        lastBlockPpq = 0.0;
    }

    FreeClockStep advance (int mode, const HostBlock& host) noexcept
    {
        if (mode != ClockFree)
        {
            reset();
            return { host.ppq, FreeClockEvent::None };
        }
        if (! host.playing)
        {
            reset();
            return { host.ppq, FreeClockEvent::None };
        }
        if (host.blockPpq <= 0.0)
            return { running ? freePpq : 0.0, FreeClockEvent::None };

        FreeClockEvent ev = FreeClockEvent::None;
        if (! running)
        {
            // Stop -> Play (or Host -> Free): always start from chord 1 (0.0) so Free instances stay phase-locked.
            freePpq = 0.0;
            running = true;
        }
        else if (std::abs (host.ppq - lastHostEnd) > kJumpEps)
        {
            const double span = host.loopEnd - host.loopStart;
            const double rawTol = std::max (kLoopWrapTol, std::max (lastBlockPpq, host.blockPpq) + kJumpEps);
            const double tol = std::min (rawTol, std::max (kJumpEps, 0.5 * span));
            const bool loopWrap = host.looping && host.hasLoop && span > kJumpEps
                                  && host.ppq < lastHostEnd - kJumpEps
                                  && lastHostEnd >= host.loopEnd - tol && lastHostEnd <= host.loopEnd + tol
                                  && host.ppq >= host.loopStart - kJumpEps && host.ppq <= host.loopStart + tol;
            if (loopWrap)
                ev = FreeClockEvent::LoopWrap; // keep freePpq running seamlessly across the loop boundary
            else
            {
                freePpq = std::max (0.0, host.ppq); // manual seek: resync to the host position
                ev = FreeClockEvent::ManualSeek;
            }
        }

        const double out = freePpq;
        freePpq += host.blockPpq;
        lastHostEnd = host.ppq + host.blockPpq;
        lastBlockPpq = host.blockPpq;
        return { out, ev };
    }

    double currentPpq() const noexcept { return freePpq; }
    bool isRunning() const noexcept { return running; }

private:
    bool running = false;
    double freePpq = 0.0;
    double lastHostEnd = 0.0;
    double lastBlockPpq = 0.0;
};

// Translates a Link target `atHostPpq` (expressed in host quarter notes) into the clock seen by the engine (`effectivePpq`).
// In Host mode (`effectivePpq == hostPpq`), this returns the target host bar line directly. In Free mode, the remaining delta
// to the host boundary is added to `effectivePpq` so Host and Free instances switch parts on the exact same physical bar line.
// When the host is looping and the target lies beyond `loopEnd`, the boundary is clamped to `loopEnd` to match C97/E55.1 wrap behavior.
inline double translateHostTarget (double hostPpq, double effectivePpq, double atHostPpq, double beatsPerBar,
                                   bool looping = false, bool hasLoop = false, double loopStart = 0.0, double loopEnd = 0.0) noexcept
{
    constexpr double kEps = 1e-9;
    const double bar = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    double targetHost = atHostPpq < hostPpq - kEps ? recallSwitchPpq (RecallNextBar, hostPpq, 0.0, bar) : atHostPpq;
    if (looping && hasLoop && loopEnd > loopStart + FreeClock::kJumpEps && hostPpq < loopEnd && targetHost > loopEnd)
        targetHost = loopEnd;
    return effectivePpq + (targetHost - hostPpq);
}

// Optional real-time transport diagnostic ring: inactive unless a flag file exists on disk.
// Single producer (audio thread) / single consumer (message thread), fixed capacity, lock-free atomics only.
struct TransportDiagSample
{
    double hostPpq = 0.0;
    double effectivePpq = 0.0;
    double loopStart = 0.0;
    double loopEnd = 0.0;
    double bpm = 0.0;
    int numSamples = 0;
    int clockMode = 0;
    uint8_t playing = 0;
    uint8_t looping = 0;
    uint8_t hasLoop = 0;
    uint8_t event = 0; // FreeClockEvent
};

class TransportDiagRing
{
public:
    static constexpr size_t kCapacity = 256; // power of two

    void setEnabled (bool on) noexcept { enabled.store (on, std::memory_order_relaxed); }
    bool isEnabled() const noexcept { return enabled.load (std::memory_order_relaxed); }

    // Audio thread only: never blocks or allocates; drops if full.
    void push (const TransportDiagSample& s) noexcept
    {
        if (! enabled.load (std::memory_order_relaxed))
            return;
        const size_t w = writeIndex.load (std::memory_order_relaxed);
        const size_t next = (w + 1) & (kCapacity - 1);
        if (next == readIndex.load (std::memory_order_acquire))
            return;
        ring[w] = s;
        writeIndex.store (next, std::memory_order_release);
    }

    // Message thread only.
    bool pop (TransportDiagSample& out) noexcept
    {
        const size_t r = readIndex.load (std::memory_order_relaxed);
        if (r == writeIndex.load (std::memory_order_acquire))
            return false;
        out = ring[r];
        readIndex.store ((r + 1) & (kCapacity - 1), std::memory_order_release);
        return true;
    }

    void clear() noexcept
    {
        readIndex.store (writeIndex.load (std::memory_order_acquire), std::memory_order_release);
    }

private:
    std::array<TransportDiagSample, kCapacity> ring {};
    std::atomic<size_t> writeIndex { 0 }, readIndex { 0 };
    std::atomic<bool> enabled { false };
};

// Snapshot of the host loop published lock-free from processBlock to the editor.
struct HostLoopInfo
{
    bool looping = false;
    double loopBeats = 0.0;   // > 0 when host is looping with valid loop points
    double beatsPerBar = 4.0; // host time signature length in quarter notes (> 0)
    double endPpq = 0.0;     // absolute loop end, for the chord named by the UI warning

    bool valid() const noexcept { return looping && loopBeats > FreeClock::kJumpEps && beatsPerBar > 0.0; }
    double loopBars() const noexcept { return valid() ? loopBeats / beatsPerBar : 0.0; }

    bool operator== (const HostLoopInfo& o) const noexcept
    {
        return looping == o.looping
            && std::abs (loopBeats - o.loopBeats) <= 1e-6
            && std::abs (beatsPerBar - o.beatsPerBar) <= 1e-6
            && std::abs (endPpq - o.endPpq) <= 1e-6;
    }
    bool operator!= (const HostLoopInfo& o) const noexcept { return ! (*this == o); }
};

// Audio-thread publisher -> message-thread reader for host loop points (zero allocs, zero locks; E53.2).
class HostLoopAtomic
{
public:
    void publish (const HostBlock& host, double beatsPerBar) noexcept
    {
        const double span = (host.looping && host.hasLoop && host.loopEnd > host.loopStart + FreeClock::kJumpEps)
                                ? (host.loopEnd - host.loopStart)
                                : 0.0;
        const double bpb = (std::isfinite (beatsPerBar) && beatsPerBar > 0.0) ? beatsPerBar : 4.0;
        loopBeats.store (span, std::memory_order_relaxed);
        barBeats.store (bpb, std::memory_order_relaxed);
        endPpq.store (span > 0.0 ? host.loopEnd : 0.0, std::memory_order_relaxed);
        looping.store (span > 0.0, std::memory_order_release);
    }

    HostLoopInfo read() const noexcept
    {
        const bool on = looping.load (std::memory_order_acquire);
        return { on, on ? loopBeats.load (std::memory_order_relaxed) : 0.0, barBeats.load (std::memory_order_relaxed),
                 on ? endPpq.load (std::memory_order_relaxed) : 0.0 };
    }

private:
    std::atomic<bool> looping { false };
    std::atomic<double> loopBeats { 0.0 };
    std::atomic<double> barBeats { 4.0 };
    std::atomic<double> endPpq { 0.0 };
    static_assert (std::atomic<double>::is_always_lock_free, "std::atomic<double> must be lock-free");
};
} // namespace casal
