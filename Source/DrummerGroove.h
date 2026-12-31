#pragma once

// The Drummer's Swing wheel and "Apply style groove". No JUCE; message thread only.
//
// Both write the Groove panel's values of the SELECTED part (Pattern::setSwing, setHumanizeVelocity, setHumanizeTiming; per part since D84),
// the same atomics the Groove panel edits, so moving the wheel is seen in the Groove panel and the other way round. The UI records their explicit writes in GrooveUndo.h (D173); these pure helpers never create history or write cells. The audio thread reads these atomics once per block, as before.

#include "Pattern.h"
#include "Style.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace trado::drummer::stylegroove
{

/** The three values "Apply style groove" writes. */
struct GrooveValues
{
    int swing = groove::kDefaultSwing;
    int humanizeVelocity = groove::kDefaultHumanizeVelocity;
    int humanizeTiming = groove::kDefaultHumanizeTiming;

    friend bool operator== (const GrooveValues& a, const GrooveValues& b) noexcept
    {
        return a.swing == b.swing && a.humanizeVelocity == b.humanizeVelocity && a.humanizeTiming == b.humanizeTiming;
    }
    friend bool operator!= (const GrooveValues& a, const GrooveValues& b) noexcept { return ! (a == b); }
};

constexpr int clampSwing (int v) noexcept { return std::clamp (v, groove::kMinSwing, groove::kMaxSwing); }

/** The swing the style suggests (the wheel's green mark), or nothing when the style has no value of its own (or there is no style). */
inline std::optional<int> suggestedSwing (const style::Style* st) noexcept
{
    if (st == nullptr || ! st->suggested.swing)
        return std::nullopt;

    return clampSwing (*st->suggested.swing);
}

/** What "Apply style groove" writes: the style's suggestion, and for a value the style does not give, the Groove panel's default
    (straight, no humanize). A style "suggests no groove of its own" means it is played straight. Values are clamped to the panel's ranges. */
inline GrooveValues suggested (const style::Style& st) noexcept
{
    GrooveValues g;
    g.swing = clampSwing (st.suggested.swing.value_or (groove::kDefaultSwing));
    g.humanizeVelocity = std::clamp (st.suggested.humanizeVelocity.value_or (groove::kDefaultHumanizeVelocity), 0, groove::kMaxHumanizeVelocity);
    g.humanizeTiming = std::clamp (st.suggested.humanizeTiming.value_or (groove::kDefaultHumanizeTiming), 0, groove::kMaxHumanizeTiming);
    return g;
}

/** The three values as the Groove panel has them now. */
inline GrooveValues current (const Pattern& pattern) noexcept
{
    return { pattern.getSwing(), pattern.getHumanizeVelocity(), pattern.getHumanizeTiming() };
}

/** "Apply style groove": writes the three values into the Groove panel (the selected part's). Accent velocity, note length and flam time
    are not part of a style's groove and stay. Returns true if anything changed. */
inline bool apply (Pattern& pattern, const GrooveValues& g) noexcept
{
    const auto before = current (pattern);
    pattern.setSwing (clampSwing (g.swing));
    pattern.setHumanizeVelocity (std::clamp (g.humanizeVelocity, 0, groove::kMaxHumanizeVelocity));
    pattern.setHumanizeTiming (std::clamp (g.humanizeTiming, 0, groove::kMaxHumanizeTiming));
    return current (pattern) != before;
}

/** Choosing a style: the part takes what the style suggests, and only that. A value the style does not give stays as it is (Casal does the same, C86); the
    "Apply style groove" button still writes all three, with the defaults for what the style leaves out. Returns true if anything changed. */
inline bool applyGiven (Pattern& pattern, const style::Style& st) noexcept
{
    const auto before = current (pattern);

    if (st.suggested.swing)
        pattern.setSwing (clampSwing (*st.suggested.swing));

    if (st.suggested.humanizeVelocity)
        pattern.setHumanizeVelocity (std::clamp (*st.suggested.humanizeVelocity, 0, groove::kMaxHumanizeVelocity));

    if (st.suggested.humanizeTiming)
        pattern.setHumanizeTiming (std::clamp (*st.suggested.humanizeTiming, 0, groove::kMaxHumanizeTiming));

    return current (pattern) != before;
}

/** The Swing wheel writes the Groove panel's swing (clamped to 50-75). Returns true if it changed. */
inline bool setSwing (Pattern& pattern, int value) noexcept
{
    const int v = clampSwing (value);

    if (v == pattern.getSwing())
        return false;

    pattern.setSwing (v);
    return true;
}

/** The wheel's position, 0 (50 %, straight) .. 1 (75 %). */
constexpr double wheelPosition (int swing) noexcept
{
    return static_cast<double> (clampSwing (swing) - groove::kMinSwing) / static_cast<double> (groove::kMaxSwing - groove::kMinSwing);
}

/** A vertical drag on the wheel: `startValue` plus one percent every `pixelsPerPercent` dragged upwards (`dragUp` > 0 = up). */
inline int swingFromDrag (int startValue, double dragUp, double pixelsPerPercent) noexcept
{
    if (! std::isfinite (dragUp) || ! (pixelsPerPercent > 0.0))
        return clampSwing (startValue);

    return clampSwing (startValue + static_cast<int> (std::lround (dragUp / pixelsPerPercent)));
}

} // namespace trado::drummer::stylegroove
