#pragma once

// Pazo's live Pull/Push for Trado (E78.5, D144; the rule is Casal's, C136). The files of live/ and their JSON are common/LiveEdit.h.
// Here: what of a part a patch changes on the audio thread's side (`PartContent`: its cells, length, groove with its rate and bars),
// the part that waits for its boundary (`Stage`, message thread <-> audio thread, lock-free) and the sample of the block where it
// comes in (`landingSample`, the boundary of the part change mode, SPEC §3.6). PartContent and Stage never allocate.
#include "LiveEdit.h"
#include "Pattern.h"
#include "TradoLink.h"

#include <atomic>
#include <cmath>
#include <thread>

namespace trado::live
{
using liveedit::Notice;

/** What the audio thread reads of one part and a patch can change: the cells of the active rows, the length, the groove (pattern rate
    included) and the bars of Song mode. The name, the recipe, the Fills wheel and the Drummer locks are the message thread's. */
struct PartContent
{
    std::array<std::array<std::uint32_t, kMaxSteps>, kMaxRows> cells {};
    int rows = 0;
    int length = kDefaultSteps;
    groove::Settings groove;
    int bars = 0;

    static void capture (const Pattern& pattern, int slot, PartContent& out) noexcept
    {
        out.rows = pattern.getNumRows();
        for (int r = 0; r < kMaxRows; ++r)
            for (int s = 0; s < kMaxSteps; ++s)
                out.cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)] = r < out.rows ? pattern.getRawAt (slot, r, s) : 0u;
        out.length = pattern.getNumStepsAt (slot);
        out.groove = pattern.getGrooveAt (slot);
        out.bars = pattern.getPartBarsAt (slot);
    }

    /** True when part `slot` holds exactly this (its active rows; the rows past them do not play). */
    bool sameAs (const Pattern& pattern, int slot) const noexcept
    {
        if (pattern.getNumRows() != rows || pattern.getNumStepsAt (slot) != length || pattern.getGrooveAt (slot) != groove
            || pattern.getPartBarsAt (slot) != bars)
            return false;
        for (int r = 0; r < rows; ++r)
            for (int s = 0; s < kMaxSteps; ++s)
                if (pattern.getRawAt (slot, r, s) != cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)])
                    return false;
        return true;
    }

    /** Writes it into part `slot`: one atomic store per cell, as an edit does. */
    void writeTo (Pattern& pattern, int slot) const noexcept
    {
        for (int r = 0; r < rows; ++r)
            for (int s = 0; s < kMaxSteps; ++s)
                pattern.setRawAt (slot, r, s, cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)]);
        pattern.setNumStepsAt (slot, length);
        pattern.setGrooveAt (slot, groove);
        pattern.setPartBarsAt (slot, bars);
    }

    bool operator== (const PartContent& o) const noexcept
    {
        if (rows != o.rows || length != o.length || groove != o.groove || bars != o.bars)
            return false;
        for (int r = 0; r < rows; ++r)
            if (cells[static_cast<std::size_t> (r)] != o.cells[static_cast<std::size_t> (r)])
                return false;
        return true;
    }

    bool operator!= (const PartContent& o) const noexcept { return ! (*this == o); }
};

/** The playing part of a patch: its new content waits here until the boundary, where whoever wins `begin` (the audio thread at the boundary
    sample, or the message thread with the transport stopped) calls `land`. `before` is the part as it was when the patch came: if it is not
    that any more, the user edited the waiting part and the patch is dropped (the user wins). */
class Stage
{
public:
    enum Phase : int
    {
        idle = 0,
        armed = 1,    // waiting for the boundary
        applying = 2, // someone is landing it (a few microseconds)
        applied = 3,  // landed; the message thread takes it
        edited = 4    // dropped because the part had changed; the message thread takes it
    };

    /** Message thread, with nothing armed: part `slot` will take `next`; `before` is what it holds now. */
    void arm (int slot, const PartContent& before, const PartContent& next) noexcept
    {
        slotIndex = slot;
        beforeContent = before;
        nextContent = next;
        phase.store (armed, std::memory_order_release);
    }

    /** Any thread: takes the right to land or drop it. One caller wins. */
    bool begin() noexcept
    {
        int expected = armed;
        return phase.compare_exchange_strong (expected, applying, std::memory_order_acq_rel);
    }

    /** The winner of `begin`: lands the new content if the part is still as it was armed, else drops it. No allocation, no lock. */
    void land (Pattern& pattern) noexcept
    {
        if (beforeContent.sameAs (pattern, slotIndex))
        {
            nextContent.writeTo (pattern, slotIndex);
            phase.store (applied, std::memory_order_release);
        }
        else
            phase.store (edited, std::memory_order_release);
    }

    /** The winner of `begin`, when the part is known to have been edited: drops it. */
    void drop() noexcept { phase.store (edited, std::memory_order_release); }

    /** Message thread: forgets it without landing (a newer patch, a state loaded). Waits out a landing in flight; returns the phase it
        ended in (idle when it was dropped here, or the applied / edited the other thread left). */
    int cancel() noexcept
    {
        for (;;)
        {
            int p = phase.load (std::memory_order_acquire);
            if (p == applying)
            {
                std::this_thread::yield();
                continue;
            }
            if (p == armed && ! phase.compare_exchange_strong (p, idle, std::memory_order_acq_rel))
                continue;
            phase.store (idle, std::memory_order_release);
            return p == armed ? int { idle } : p;
        }
    }

    /** Message thread: an applied or edited result, once (then idle); otherwise idle or armed as it is. */
    int take() noexcept
    {
        int p = phase.load (std::memory_order_acquire);
        if ((p == applied || p == edited) && phase.compare_exchange_strong (p, idle, std::memory_order_acq_rel))
            return p;
        return p == applying ? int { armed } : p;
    }

    int state() const noexcept { return phase.load (std::memory_order_acquire); }
    bool isArmed() const noexcept { const int p = state(); return p == armed || p == applying; }
    int slot() const noexcept { return slotIndex; } // valid once `armed` was seen (written before the release)
    const PartContent& before() const noexcept { return beforeContent; }
    const PartContent& next() const noexcept { return nextContent; }

private:
    std::atomic<int> phase { idle };
    int slotIndex = 0;
    PartContent beforeContent, nextContent;
};

/** The sample of a block of `numSamples` (starting at `ppq`, at `ppqPerSample`) where the waiting part comes in, by the part change mode
    (SPEC §3.6, the boundary Scheduler::process uses): 0 = before the block (immediate), -1 = not in this block. The sample is the last one
    whose time is not past the boundary, so the step on the boundary is read from the new content. */
inline int landingSample (int switchMode, double ppq, double ppqPerSample, int numSamples, double beatsPerBar, int playingSteps,
                          int playingRate) noexcept
{
    const auto boundary = link::switchBoundaryPpq (switchMode, ppq, beatsPerBar, playingSteps, playingRate);
    if (! boundary)
        return 0;
    if (! (ppqPerSample > 0.0))
        return 0;
    const double at = std::floor ((*boundary - ppq) / ppqPerSample + 1e-9);
    if (at >= numSamples)
        return -1;
    return at <= 0.0 ? 0 : static_cast<int> (at);
}
} // namespace trado::live
