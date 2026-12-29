#pragma once

// Processor-side Generate Pad automation service (C112, mirrors Trado's DrummerService / E12.3).
// Message thread only; never called from processBlock.
// Rewrites the sounding part from its Recipe when host automation moves padX/padY, rate-limited to <= kWriteRateHz (30 Hz),
// respecting cell locks (C9) and leaving manual parts (no recipe) untouched, without pushing into the undo history.

#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalPattern.h"

#include <algorithm>
#include <cmath>

namespace casal
{

class GeneratorService
{
public:
    static constexpr int kWriteRateHz = 30;

    explicit GeneratorService (int maxHz = kWriteRateHz) noexcept
        : minInterval (maxHz > 0 ? 1.0 / static_cast<double> (maxHz) : 0.0)
    {}

    /** Applies an automated Pad X/Y change (both in [0, 1]) to `targetSlot` (the active/sounding part).
        - Rate-limited to <= kWriteRateHz; if throttled, stores the pending request so the next tick flushes it.
        - Leaves manual parts (no recipe) and unknown styles untouched.
        - Respects all cell locks (C9) and preserves key and chord lane (C34).
        - Does NOT record an undo step (C112, mirrors Trado D129).
        Returns true when the pattern was regenerated. */
    bool applyPadAutomation (PatternBank& bank, const Library& library, int targetSlot, double x01, double y01, double nowSec)
    {
        pending = true;
        pendingSlot = targetSlot;
        pendingX = clampPercent (x01);
        pendingY = clampPercent (y01);
        return flushPending (bank, library, nowSec);
    }

    /** Flushes a throttled automation write once the 1/30 s interval has passed. Returns true if it wrote. */
    bool flushPending (PatternBank& bank, const Library& library, double nowSec)
    {
        if (! pending || ! ready (nowSec))
            return false;

        pending = false;
        const int slot = pendingSlot;

        if (slot < 0 || slot >= kPatterns)
            return false;

        auto rec = bank.recipe (slot);

        if (! rec.has())
            return false;

        const int styleIdx = library.styles.names.indexOf (rec.style);

        if (styleIdx < 0 || styleIdx >= library.styles.size())
            return false;

        rec.x = pendingX;
        rec.y = pendingY;
        bank.setRecipe (slot, rec);

        const auto next = generate (bank.slot (slot).snapshot(), library.styles.items[(size_t) styleIdx],
                                    library.sources(), rec.seed, rec.x, rec.y, GenerateOptions { true });
        bank.slot (slot).load (next);
        mark (nowSec);
        return true;
    }

    /** Lets the next write through at once: a state save cannot wait for the interval. */
    void releaseRateLimit() noexcept { hasLastWrite = false; }

    bool hasPending() const noexcept { return pending; }

    /** Clears any pending throttled automation write and resets the limiter (e.g. after setStateInformation or manual UI drag). */
    void resetAutomation() noexcept
    {
        pending = false;
        hasLastWrite = false;
        lastWriteSec = 0.0;
    }

private:
    static int clampPercent (double unit) noexcept
    {
        if (unit != unit)
            return 50;
        return std::clamp ((int) std::lround (std::clamp (unit, 0.0, 1.0) * 100.0), 0, 100);
    }

    bool ready (double nowSec) const noexcept
    {
        return ! hasLastWrite || nowSec - lastWriteSec >= minInterval - 1e-9;
    }

    void mark (double nowSec) noexcept
    {
        hasLastWrite = true;
        lastWriteSec = nowSec;
    }

    double minInterval = 1.0 / 30.0;
    bool hasLastWrite = false;
    double lastWriteSec = 0.0;
    bool pending = false;
    int pendingSlot = 0;
    int pendingX = 50;
    int pendingY = 50;
};

} // namespace casal
