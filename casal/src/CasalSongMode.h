#pragma once

// Song mode: at the end of a part the next one plays, and after the last one the first. Audio thread, no allocation and no
// locks. When the last bar of the part that plays begins, the next part is asked for by the path of a recall (RecallState, the same one
// PartHandoff fills for ▼, the song bar and Link): it waits for the bar line at the end of the part, PartHandoff publishes it as waiting
// and the message thread can send it by Link. Any other request that is pending wins (it is not asked over), and the count starts again
// when the new part comes in. The bar count is common/SongAdvance.h.
#include "CasalEngine.h"
#include "SongAdvance.h"

namespace casal
{
// The natural length of a part in quarter notes: its chord lane (the sum of every chord's steps) at its rate.
inline double naturalBeats (const Pattern& p) noexcept
{
    long long steps = 0;
    for (int i = 0, n = p.chordLength(); i < n; ++i)
        steps += p.chordSteps (i) > 0 ? p.chordSteps (i) : p.stepsPerChord();
    const double spb = stepsPerBeat (p.getRate());
    return spb > 0.0 ? (double) steps / spb : 0.0;
}

// The bars part `part` lasts in the song: its `bars`, else its natural length, in bars of `beatsPerBar` quarter notes.
inline int songBars (const PatternBank& bank, int part, double beatsPerBar = 4.0) noexcept
{
    return songadvance::partBars (bank.partBars (part), naturalBeats (bank.slot (part)), beatsPerBar);
}

class SongMode
{
public:
    // Block start, after PartHandoff::take and before processBlockWithRecall. `ppq` is the engine's clock (Host or Free, C106) and
    // `blockPpq` the block's length in it; `parts` is how many parts the song has; `enabled` = Song mode on and no Trado to follow.
    // True when it asked for the next part in this block (`askedPart`, at `askedAt`).
    bool beforeBlock (const PatternBank& bank, RecallState& r, bool playing, double ppq, double blockPpq, double beatsPerBar, int parts,
                      bool enabled) noexcept
    {
        // A jump (also a host loop wrap in Host clock) starts the count again: Song mode takes back the request it made for the end of
        // the old count, so that the wrap does not bring it in at once  and a host loop shorter than the part never advances.
        if (counter.begin (playing, ppq, blockPpq, beatsPerBar) && ownPending && r.pending == askedPart)
            r.pending = -1;
        ownPending = false;
        if (! counter.isRunning())
            return false;
        counter.entered (bank.getActive(), ppq, beatsPerBar); // a part set at once from the message thread starts its count here
        if (! enabled || parts < 2 || counter.hasAsked() || r.pending >= 0)
            return false;
        const int part = counter.countedPart();
        const int bars = songBars (bank, part, beatsPerBar);
        if (ppq + blockPpq <= counter.lastBarPpq (bars, beatsPerBar) + songadvance::kEps)
            return false; // the last bar has not begun by the end of this block
        askedPart = songadvance::nextPart (part, parts);
        askedAt = counter.endPpq (bars, beatsPerBar);
        r.pending = askedPart;
        r.atPpq = askedAt;
        counter.markAsked();
        ownPending = true;
        return true;
    }

    // Block end, after processBlockWithRecall: a part that came in during the block starts its count at the bar line it landed on.
    void afterBlock (const PatternBank& bank, const RecallState& r, double beatsPerBar) noexcept
    {
        counter.entered (bank.getActive(), r.lastSwitchPpq, beatsPerBar);
        ownPending = counter.hasAsked() && r.pending == askedPart && r.pending >= 0; // still its own and still waiting
    }

    int lastAskedPart() const noexcept { return askedPart; }
    double lastAskedAt() const noexcept { return askedAt; }
    const songadvance::Counter& count() const noexcept { return counter; }

private:
    songadvance::Counter counter;
    int askedPart = -1;
    double askedAt = 0.0;
    bool ownPending = false; // the request in RecallState is the one Song mode made (no other came after it)
};
} // namespace casal
