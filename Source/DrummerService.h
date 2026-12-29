#pragma once

// Processor-side Drummer engine service. Message thread only; never called from processBlock.
// Owns the style::Library (factory + user + song styles) so host automation of Pad X / Y rewrites the sounding
// part even while the editor window is closed, rate-limited to <= kWriteRateHz (30 Hz), respecting D55 locks
// and without pushing into the undo history.

#include "Drummer.h"
#include "DrummerLive.h"
#include "DrummerState.h"
#include "DrummerWrite.h"
#include "Library.h"
#include "Pattern.h"

#include <cmath>
#include <string>
#include <vector>

namespace trado::drummer
{

class DrummerService
{
public:
    explicit DrummerService (int maxHz = kWriteRateHz) noexcept : limiter (maxHz) {}

    /** Ensures the style library is loaded and merged with `songStyles`. Returns true if the library was rebuilt. */
    bool ensureSynced (const std::vector<std::string>& songStyles)
    {
        if (loaded && mergedSongStyles == songStyles)
            return false;

        library = style::loadLibrary();
        style::addSongStyles (library, songStyles);
        mergedSongStyles = songStyles;
        loaded = true;
        return true;
    }

    /** Forces a full reload from disk (user + factory styles) and re-applies `songStyles`. */
    void reload (const std::vector<std::string>& songStyles)
    {
        library = style::loadLibrary();
        style::addSongStyles (library, songStyles);
        mergedSongStyles = songStyles;
        loaded = true;
    }

    /** Fast path when the editor copies a style into DrummerState::songStyles. */
    void appendSongStyle (const std::string& json, const std::vector<std::string>& allSongStyles)
    {
        if (! loaded)
        {
            ensureSynced (allSongStyles);
            return;
        }

        style::addSongStyles (library, { json });
        mergedSongStyles = allSongStyles;
    }

    const style::Library& getLibrary (const std::vector<std::string>& songStyles)
    {
        ensureSynced (songStyles);
        return library;
    }

    /** The library as it is, or nullptr when it was never loaded (loading reads the user's folder: Pazo's snapshot cannot wait for it, E78.5). */
    const style::Library* loadedLibrary() const noexcept { return loaded ? &library : nullptr; }

    const style::Style* findStyle (const DrummerState& state, const std::string& id)
    {
        if (id.empty())
            return nullptr;

        ensureSynced (state.songStyles);
        const auto* entry = library.find (id);
        return entry != nullptr ? &entry->style : nullptr;
    }

    /** Applies an automated Pad X/Y change to `targetSlot` (the sounding part, or selected when stopped).
        - Rate-limited to <= kWriteRateHz; if throttled, stores the pending request so the next tick flushes it.
        - Leaves manual parts (no recipe), unsupported lengths, and D55 locked cells/rows untouched.
        - Does NOT record an undo step (D129).
        Returns true when cells were regenerated (written count in `lastWritten()`). */
    bool applyPadAutomation (Pattern& pattern, DrummerState& state, int targetSlot, double x, double y, double nowSec)
    {
        pending = true;
        pendingSlot = targetSlot;
        pendingX = live::clampUnit (x);
        pendingY = live::clampUnit (y);
        return flushPending (pattern, state, nowSec);
    }

    /** Flushes a throttled automation write once the 1/30 s interval has passed. Returns true if it wrote. */
    bool flushPending (Pattern& pattern, DrummerState& state, double nowSec)
    {
        if (! pending || ! limiter.ready (nowSec))
            return false;

        pending = false;
        const int slot = pendingSlot;

        if (! isValidPatternSlot (slot) || ! state.hasRecipe (slot))
            return false;

        const int length = pattern.getNumStepsAt (slot);

        if (! live::isSupportedLength (length))
            return false;

        const auto* st = findStyle (state, state.recipe (slot).style);

        if (st == nullptr)
            return false;

        auto& rec = state.recipe (slot);
        rec.complexity = pendingX;
        rec.intensity = pendingY;

        const auto rows = live::protectedRows (pattern, slot, state);
        const auto plan = generate (*st, live::controlsFrom (state, slot), rec.seed, live::guidesFrom (pattern, slot, rows),
                                    length, live::contextFrom (pattern, slot));
        written = writePlan (pattern, plan, rows, slot);
        limiter.mark (nowSec);
        return true;
    }

    /** Lets the next write through at once: a state save cannot wait for the interval. */
    void releaseRateLimit() noexcept { limiter.reset(); }

    bool hasPending() const noexcept { return pending; }
    int lastWritten() const noexcept { return written; }

    /** Clears any pending throttled automation write and resets the limiter (e.g. after setStateInformation). */
    void resetAutomation() noexcept
    {
        pending = false;
        limiter.reset();
    }

private:
    style::Library library;
    std::vector<std::string> mergedSongStyles;
    bool loaded = false;
    live::RateLimiter limiter;
    bool pending = false;
    int pendingSlot = 0;
    double pendingX = DrummerLimits::kDefaultComplexity;
    double pendingY = DrummerLimits::kDefaultIntensity;
    int written = 0;
};

} // namespace trado::drummer
