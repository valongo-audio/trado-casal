#pragma once

// The Cycle window: after how many steps every visible lane and the chord lane start together again, and for each lane how long it is and
// when it meets the Gate. It used to be a panel in the footer; now it is a layer over the editor in the frame the plugins share (common/WindowLayer.h),
// opened by the "cycle N bars" text of the title bar, and it follows the pattern while it is open. Informs only. Message thread only.
#include "CasalCycle.h"
#include "CasalFreeClock.h"
#include "CasalPattern.h"
#include "WindowLayer.h"

#include <cmath>
#include <functional>

namespace casal::ui
{
inline const char* const kLaneTitles[kLanes] = { "Gate", "Pitch A", "Prob A/B", "Pitch B", "Hold", "Slide", "Length", "Ratchet", "Chance", "Octave", "Transpose",
                                                  "Velocity", "Offset", "Pitch bend", "CC 1", "CC 2", "CC 3" };

inline juce::String formatBarsCount (double bars)
{
    const double rounded = std::round (bars);
    const bool whole = std::abs (bars - rounded) < 1e-3;
    const juce::String num = whole ? juce::String ((int) rounded)
                                   : juce::String (bars, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    const bool singular = whole && (int) rounded == 1;
    return num + (singular ? " bar" : " bars");
}

class CycleWindow : public trado::ui::WindowLayer,
                    private juce::Timer
{
public:
    explicit CycleWindow (std::function<Snapshot()> current,
                          std::function<HostLoopInfo()> loop = {},
                          std::function<int()> clockMode = {})
        : trado::ui::WindowLayer ("Cycle", false),
          snapshotOf (std::move (current)),
          loopOf (std::move (loop)),
          clockModeOf (std::move (clockMode))
    {
        closeButton.setTooltip ("Close the window. Esc");
        closeButton.onClick = [this] { if (onClose) onClose(); };
        addTop (closeButton, 78, true);
        setHint ("Informs only: nothing here changes the pattern");
        startTimerHz (10);
    }
    ~CycleWindow() override { stopTimer(); }

protected:
    void paintBody (juce::Graphics& g) override
    {
        const auto& pal = trado::ui::palette();
        const auto snap = snapshotOf();
        const auto steps = cycleSteps (snap);
        const auto bars = cycleBars (snap);
        const auto barsText = steps >= kCycleCap ? juce::String ("practically never") : formatBarsCount (bars);
        auto r = bodyArea.reduced (14, 10);
        g.setColour (pal.accent);
        g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
        g.drawText (barsText, r.removeFromTop (40), juce::Justification::centredLeft);
        g.setColour (pal.textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (steps >= kCycleCap ? "the lanes (almost) never line up again"
                                       : juce::String (steps) + " steps until every visible lane and the chord lane start together again",
                    r.removeFromTop (22), juce::Justification::centredLeft);
        if (loopOf)
        {
            const auto loop = loopOf();
            const auto mismatch = hostLoopMismatch (snap, loop.looping, loop.loopBeats, loop.beatsPerBar);
            if (mismatch.active)
            {
                const bool isFree = clockModeOf && clockModeOf() == ClockFree;
                const auto msg = isFree
                    ? "Host loop " + formatBarsCount (mismatch.loopBars) + " vs chords " + formatBarsCount (mismatch.chordBars)
                          + " — Free clock active (chords advance across the loop)"
                    : "Host loop " + formatBarsCount (mismatch.loopBars) + " is not a multiple of chords " + formatBarsCount (mismatch.chordBars)
                          + " — switch to Free clock so the chords finish";
                g.setColour (isFree ? melodyA : melodyB.brighter (0.15f));
                g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
                g.drawText (msg, r.removeFromTop (22), juce::Justification::centredLeft);
            }
        }
        r.removeFromTop (14);

        const auto row = [&] (const juce::String& name, const juce::String& length, const juce::String& meets)
        {
            auto line = r.removeFromTop (26);
            g.setColour (pal.text);
            g.setFont (juce::FontOptions (14.0f));
            g.drawText (name, line.removeFromLeft (120), juce::Justification::centredLeft);
            g.setColour (pal.textDim);
            g.drawText (length, line.removeFromLeft (220), juce::Justification::centredLeft);
            g.drawText (meets, line, juce::Justification::centredLeft);
        };
        for (int l = 0; l < kLanes; ++l)
            if (snap.laneOn[(size_t) l] && l != Gate)
                row (kLaneTitles[l], juce::String (snap.length[(size_t) l]) + " steps",
                     "meets the Gate every " + juce::String (std::min (realignSteps (snap, l, Gate), kCycleCap)) + " steps");
        row ("Gate", juce::String (snap.length[Gate]) + " steps", {});
        row ("Chord", juce::String (snap.chordLength) + " chords, " + juce::String (chordCycleSteps (snap)) + " steps",
             "meets the Gate every " + juce::String (std::min (realignSteps (snap, -1, Gate), kCycleCap)) + " steps");
    }

private:
    void timerCallback() override { repaint(); }

    std::function<Snapshot()> snapshotOf;
    std::function<HostLoopInfo()> loopOf;
    std::function<int()> clockModeOf;
    juce::TextButton closeButton { "Close" };
};
} // namespace casal::ui
