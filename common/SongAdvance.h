#pragma once

// Song mode (E61.7, Casal C120 and Trado D133): the bar count of the part that plays, shared by Trado and Casal. Pure C++ without JUCE,
// no allocation and no locks: it lives on the audio thread. Each product asks for the next part with its own path (Casal's RecallState,
// Trado's selected part) when the last bar of the part begins; this only says where the part began and where it ends.
//
// The count starts at the bar line the part began on (or the one at or before a start or a jump of the transport), with the host's bar
// (4/4 when it gives none). A jump (also a host loop wrap) starts the count again; a stop forgets it. The caller works in the clock its
// engine plays (Casal's Free clock does not see the host loop, so a wrap is not a jump there).
#include <algorithm>
#include <cmath>

namespace songadvance
{
inline constexpr int kMinBars = 1, kMaxBars = 64; // the bars of a part in the song; 0 = not given (its natural length)
inline constexpr double kJumpPpq = 0.01;          // a block that does not start where the last one ended is a jump (quarter notes)
inline constexpr double kEps = 1.0e-6;

constexpr bool validBars (int bars) noexcept { return bars == 0 || (bars >= kMinBars && bars <= kMaxBars); }

inline double barLength (double beatsPerBar) noexcept { return std::isfinite (beatsPerBar) && beatsPerBar > 0.0 ? beatsPerBar : 4.0; }

// The bar line at or before `ppq` (bars count from ppq 0, as the hosts and both engines do).
inline double barAtOrBefore (double ppq, double beatsPerBar) noexcept
{
    const double bar = barLength (beatsPerBar);
    return std::floor ((ppq + kEps) / bar) * bar;
}

// A length in quarter notes as whole bars, rounded up, 1..64.
inline int wholeBars (double beats, double beatsPerBar) noexcept
{
    if (! std::isfinite (beats) || beats <= 0.0)
        return kMinBars;
    return std::clamp ((int) std::ceil (beats / barLength (beatsPerBar) - kEps), kMinBars, kMaxBars);
}

// The bars a part lasts in the song: its own field, else its natural length.
inline int partBars (int field, double naturalBeats, double beatsPerBar) noexcept
{
    return field >= kMinBars && field <= kMaxBars ? field : wholeBars (naturalBeats, beatsPerBar);
}

// After the last part comes the first: the whole song loops.
constexpr int nextPart (int part, int count) noexcept { return part + 1 < count && part >= 0 ? part + 1 : 0; }

class Counter
{
public:
    // Block start. Stopped (or without a clock) the count is forgotten; a start or a jump starts it again at the bar line at or before
    // `ppq`, for the part that plays after this block (`entered` tells it). True when the count started again (a start or a jump): a
    // request Song mode made for the end of the old count is no longer its own to keep.
    bool begin (bool playing, double ppq, double blockPpq, double beatsPerBar) noexcept
    {
        if (! playing || ! (blockPpq > 0.0) || ! std::isfinite (ppq))
        {
            running = false;
            part = -1;
            return false;
        }
        const bool restart = ! running || std::abs (ppq - expected) > kJumpPpq;
        if (restart)
        {
            start = barAtOrBefore (ppq, beatsPerBar);
            part = -1; // the part is the one that plays, whichever it is
            asked = false;
            running = true;
        }
        expected = ppq + blockPpq;
        return restart;
    }

    // The part that plays now; `atPpq` is where it began if it changed (the bar line at or before is where its count starts).
    void entered (int playing, double atPpq, double beatsPerBar) noexcept
    {
        if (! running || playing == part)
            return;
        if (part >= 0)
            start = barAtOrBefore (atPpq, beatsPerBar);
        part = playing;
        asked = false;
    }

    bool isRunning() const noexcept { return running; }
    int countedPart() const noexcept { return part; }
    double startPpq() const noexcept { return start; }
    double endPpq (int bars, double beatsPerBar) const noexcept { return start + std::max (bars, 1) * barLength (beatsPerBar); }
    double lastBarPpq (int bars, double beatsPerBar) const noexcept { return endPpq (bars, beatsPerBar) - barLength (beatsPerBar); }

    // Song mode asks once per part (another request that wins, or a cancel, is not asked over).
    bool hasAsked() const noexcept { return asked; }
    void markAsked() noexcept { asked = true; }

private:
    bool running = false, asked = false;
    int part = -1;
    double expected = 0.0, start = 0.0;
};
} // namespace songadvance
