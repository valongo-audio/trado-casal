#pragma once

// Pazo's live Pull/Push for Casal. `pazo-link pull` bumps the bus's pullGeneration and the instance writes what it has in
// memory (unsaved edits included) to live/<id>.json; `pazo-link push` bumps pushGeneration and the instance reads live/<id>.patch.json,
// applies it if its editRev still matches and answers in live/<id>.ack.json. The contract is the one tools/pazo_link.h and Pazo's
// link.py read: snapshots and acknowledgements carry "gen" (the generation that asked for them) as a top-level number; "active_part" in
// JSON counts from 1. Here: the part that waits for its boundary (`Stage`, message thread <-> audio thread, lock-free), what counts as
// the instance's state for editRev (`Tracked`), and the JSON of the three files (message thread, it allocates).
#include "CasalPattern.h"
#include "LiveEdit.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <cmath>
#include <optional>
#include <thread>

namespace casal::live
{
// The playing part of a patch: its new content waits in the part's prepared copy (Pattern::prepare) until the boundary, where whoever wins
// `begin` (the audio thread at the bar line, or the message thread with the transport stopped) calls `land`. `before` is the part as it
// was when the patch came: if it is not that any more, the user edited the waiting part and the patch is dropped (the user wins).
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

    // Message thread, with nothing armed: the part `slot` (already prepared) waits; `before` is what it holds now.
    void arm (int slot, const Snapshot& before) noexcept
    {
        slotIndex = slot;
        beforeSnap = before;
        serial.fetch_add (1, std::memory_order_relaxed);
        phase.store (armed, std::memory_order_release);
    }

    // Any thread: takes the right to land or drop it. One caller wins.
    bool begin() noexcept
    {
        int expected = armed;
        return phase.compare_exchange_strong (expected, applying, std::memory_order_acq_rel);
    }

    // The winner of `begin`: lands the prepared copy if the part is still as it was armed, else drops it. No allocation, no lock.
    void land (PatternBank& bank) noexcept
    {
        auto& part = bank.slot (slotIndex);
        if (part.snapshot() == beforeSnap && part.publishPrepared())
            phase.store (applied, std::memory_order_release);
        else
        {
            part.dropPrepared();
            phase.store (edited, std::memory_order_release);
        }
    }

    // The winner of `begin`, when the part is known to have been edited: drops it.
    void drop (PatternBank& bank) noexcept
    {
        bank.slot (slotIndex).dropPrepared();
        phase.store (edited, std::memory_order_release);
    }

    // Message thread: forgets it without landing (a newer patch, a song or a state loaded). Waits out a landing in flight; returns the
    // phase it ended in (idle when it was dropped here, or the applied / edited the other thread left).
    int cancel (PatternBank& bank) noexcept
    {
        for (;;)
        {
            int p = phase.load (std::memory_order_acquire);
            if (p == applying)
            {
                std::this_thread::yield();
                continue;
            }
            if (p == armed)
            {
                if (! phase.compare_exchange_strong (p, idle, std::memory_order_acq_rel))
                    continue;
                bank.slot (slotIndex).dropPrepared();
                return idle;
            }
            phase.store (idle, std::memory_order_release);
            return p;
        }
    }

    // Message thread: an applied or edited result, once (then idle); otherwise idle or armed as it is.
    int take() noexcept
    {
        int p = phase.load (std::memory_order_acquire);
        if ((p == applied || p == edited) && phase.compare_exchange_strong (p, idle, std::memory_order_acq_rel))
            return p;
        return p == applying ? armed : p;
    }

    int state() const noexcept { return phase.load (std::memory_order_acquire); }
    bool isArmed() const noexcept { const int p = state(); return p == armed || p == applying; }
    int slot() const noexcept { return slotIndex; }               // valid once `armed` was seen (written before the release)
    const Snapshot& before() const noexcept { return beforeSnap; }
    unsigned armSerial() const noexcept { return serial.load (std::memory_order_relaxed); }

private:
    std::atomic<int> phase { idle };
    std::atomic<unsigned> serial { 0 };
    int slotIndex = 0;
    Snapshot beforeSnap;
};

// The bar line at or after `ppq` (quarter notes, bars of `beatsPerBar`): where a part asked for in Loop would come in.
inline double nextBarLine (double ppq, double beatsPerBar) noexcept
{
    const double bar = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    return std::ceil (ppq / bar - 1e-9) * bar;
}

// What counts as the instance's state for editRev: what a snapshot carries, without the performance settings (Sync, Mute, the
// host's Transpose, the active part), which the host automates. The song's other tracks count through the working copy's hash.
struct Tracked
{
    std::array<Snapshot, kPatterns> patterns;
    std::array<std::string, kPatterns> names;
    std::array<Recipe, kPatterns> recipes;
    std::array<int, kPatterns> bars {};
    uint64_t voiceLock = 0;
    SongLink link;
    const void* library = nullptr;
    juce::int64 working = 0;

    bool operator== (const Tracked& o) const
    {
        return patterns == o.patterns && names == o.names && recipes == o.recipes && bars == o.bars && voiceLock == o.voiceLock
            && link == o.link && library == o.library && working == o.working;
    }
};

// The part of a patch that waits, as the message thread keeps it: the content (also in the prepared copy) and what goes with it, set when
// it lands (the name, the recipe and the bars are not the audio thread's, and the bars would move the boundary they wait for).
struct Waiting
{
    int slot = -1;
    Snapshot next;
    std::string name;
    Recipe recipe;
    int bars = 0;
    juce::int64 gen = 0;
    juce::String label; // the part's name as the notice says it
};

// The notice, the files of live/ and their JSON are shared with Trado (common/LiveEdit.h).
using liveedit::Notice;
using liveedit::noticeWhen;
using liveedit::partLabel;
using liveedit::snapshotFile;
using liveedit::patchFile;
using liveedit::ackFile;
using liveedit::writeAtomically;
using liveedit::SnapshotInfo;
using liveedit::snapshotJson;
using liveedit::ackJson;
using liveedit::Patch;

// live/<id>.patch.json for Casal ("kind": "casal").
inline std::optional<Patch> readPatch (const juce::String& text, const std::string& id, juce::String& error)
{
    return liveedit::readPatch (text, id, "casal", error);
}
} // namespace casal::live
