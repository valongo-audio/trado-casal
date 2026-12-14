#pragma once

#include "DrumMap.h"

#include <array>
#include <atomic>
#include <cstddef>

namespace trado
{

/** Per-track activity. No JUCE, no allocation, no locks.

    The audio thread bumps a free-running counter per track for every noteOn that really went out (sequencer and test
    notes); the UI timer compares each counter with the value it saw last time (ActivityMeter) and flashes the track's
    dot. Counters wrap around harmlessly: only "changed" matters. */
struct VoiceHits
{
    std::array<std::atomic<unsigned>, static_cast<std::size_t> (kMaxRows)> count {};

    /** Audio thread. Out-of-range voices are ignored. */
    void hit (int voice) noexcept
    {
        if (voice >= 0 && voice < kMaxRows)
            count[static_cast<std::size_t> (voice)].fetch_add (1, std::memory_order_relaxed);
    }

    unsigned get (int voice) const noexcept
    {
        return voice >= 0 && voice < kMaxRows ? count[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : 0u;
    }
};

static_assert (std::atomic<unsigned>::is_always_lock_free, "std::atomic<unsigned> must be lock-free");

/** UI side: turns "the counter changed" into a level that fades. Light to full on a hit; each tick() subtracts `kDecay`
    (about 270 ms from full to off at the 30 Hz timer, like the global lights). */
class ActivityMeter
{
public:
    static constexpr float kDecay = 0.12f;

    /** Starts from the current counters, so a hit that happened before the editor existed does not flash. */
    void sync (const VoiceHits& hits) noexcept
    {
        for (int v = 0; v < kMaxRows; ++v)
            seen[static_cast<std::size_t> (v)] = hits.get (v);

        level.fill (0.0f);
    }

    /** One timer tick: lights the tracks whose counter moved and fades the rest. Returns true if any level changed (to repaint). */
    bool tick (const VoiceHits& hits) noexcept
    {
        bool changed = false;

        for (int v = 0; v < kMaxRows; ++v)
        {
            const auto i = static_cast<std::size_t> (v);
            const unsigned now = hits.get (v);
            const float before = level[i];

            if (now != seen[i])
            {
                seen[i] = now;
                level[i] = 1.0f;
            }
            else
            {
                level[i] = before - kDecay > 0.0f ? before - kDecay : 0.0f;
            }

            changed = changed || level[i] > before || level[i] < before;
        }

        return changed;
    }

    float getLevel (int voice) const noexcept
    {
        return voice >= 0 && voice < kMaxRows ? level[static_cast<std::size_t> (voice)] : 0.0f;
    }

    /** Lights a track without a processor (snapshot tool). */
    void setLevel (int voice, float value) noexcept
    {
        if (voice >= 0 && voice < kMaxRows)
            level[static_cast<std::size_t> (voice)] = value;
    }

private:
    std::array<unsigned, static_cast<std::size_t> (kMaxRows)> seen {};
    std::array<float, static_cast<std::size_t> (kMaxRows)> level {};
};

} // namespace trado
