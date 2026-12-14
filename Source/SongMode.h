#pragma once

// Song mode (E61.7, D133, Casal C120): at the end of a part the next one plays, and after the last one the first. Audio thread, no JUCE,
// no allocation and no locks. When the last bar of the part that plays begins, the next part is selected by the path of ▼ and of the MIDI
// part notes (the audio thread may change the selection, D43, D55), and Scheduler::followSelection brings it in at the boundary of the
// switch mode (§3.6 of SPEC.md): with *At bar* at the bar line at the end of the part, with *End of pattern* at the first pattern end from
// that bar line, with *Immediate* at that bar line. The Link publisher sees the new selection and sends it. Another selection
// that is pending wins (it is not asked over), and the count starts again when the new part comes in. The bar count is
// common/SongAdvance.h.
#include "Pattern.h"
#include "SongAdvance.h"

#include <cmath>

namespace trado::songmode
{
/** The natural length of part `slot` in quarter notes: its steps at its pattern rate (the tracks' own lengths do not count). */
inline double naturalBeats (const Pattern& pattern, int slot) noexcept
{
    return pattern.getNumStepsAt (slot) * rate::stepPpq (pattern.getPatternRateAt (slot));
}

/** The bars part `slot` lasts in the song: its `bars`, else its natural length, in bars of `beatsPerBar` quarter notes. */
inline int songBars (const Pattern& pattern, int slot, double beatsPerBar = 4.0) noexcept
{
    return songadvance::partBars (pattern.getPartBarsAt (slot), naturalBeats (pattern, slot), beatsPerBar);
}

class SongMode
{
public:
    /** Block start, before Scheduler::process. `playingSlot` is the part the last block played, `ppq` the scheduler's clock and `blockPpq`
        the block's length in it. True when it selected the next part in this block. */
    bool beforeBlock (Pattern& pattern, int playingSlot, bool playing, double ppq, double blockPpq, double beatsPerBar) noexcept
    {
        // A stop, a jump (also a host loop wrap) or a start makes the scheduler take the selected part at once, and the count starts
        // again: Song mode takes back the part it selected for the end of the old count, so that a host loop shorter than the part never
        // advances and the start plays the part that played (as Casal drops a waiting part when the transport stops).
        const bool restarted = counter.begin (playing, ppq, blockPpq, beatsPerBar);
        if ((restarted || ! counter.isRunning()) && ownPending && pattern.getSelectedPattern() == askedPart)
            pattern.setSelectedPattern (playingSlot);
        ownPending = false;

        const int part = counter.countedPart();
        const int parts = pattern.getNumParts();
        if (! counter.isRunning() || part < 0 || ! pattern.getSongMode() || parts < 2 || counter.hasAsked()
            || pattern.getSelectedPattern() != part || playingSlot != part)
            return false; // stopped, just (re)started, Loop, one part, already asked, or another part is pending

        const int bars = songBars (pattern, part, beatsPerBar);
        const double end = counter.endPpq (bars, beatsPerBar);

        // The scheduler places the change from the block start, so the block must start inside the last bar; and the boundary its switch
        // mode gives from here must not come before the end of the part (else wait for the end).
        if (ppq <= counter.lastBarPpq (bars, beatsPerBar) + songadvance::kEps)
            return false;
        if (ppq < end - songadvance::kEps && boundaryFrom (pattern, part, ppq, beatsPerBar) < end - songadvance::kEps)
            return false;

        askedPart = songadvance::nextPart (part, parts);
        pattern.setSelectedPattern (askedPart);
        counter.markAsked();
        ownPending = true;
        return true;
    }

    /** Block end, after Scheduler::process: the part that plays now and where it took over (Scheduler::getSwitchPpq). */
    void afterBlock (const Pattern& pattern, int playingSlot, double switchPpq, double ppq, double beatsPerBar) noexcept
    {
        counter.entered (playingSlot, switchPpq > ppq - 1.0e6 ? switchPpq : ppq, beatsPerBar);
        ownPending = counter.hasAsked() && pattern.getSelectedPattern() == askedPart && playingSlot != askedPart;
    }

    int lastAskedPart() const noexcept { return askedPart; }
    const songadvance::Counter& count() const noexcept { return counter; }

private:
    /** Where the scheduler would bring a new selection in if it were made at `ppq` (the same maths as Scheduler::process). */
    static double boundaryFrom (const Pattern& pattern, int playingSlot, double ppq, double beatsPerBar) noexcept
    {
        constexpr double eps = 1.0e-9;
        const int mode = pattern.getSwitchMode();
        double period = 0.0;

        if (mode == patswitch::kBar)
            period = songadvance::barLength (beatsPerBar);
        else if (mode == patswitch::kPatternEnd)
            period = pattern.getNumStepsAt (playingSlot) * rate::stepPpq (pattern.getPatternRateAt (playingSlot));

        return period > 0.0 ? std::ceil ((ppq - eps) / period) * period : ppq;
    }

    songadvance::Counter counter;
    int askedPart = -1;
    bool ownPending = false; // the selection is the one Song mode made and it has not come in yet
};
} // namespace trado::songmode
