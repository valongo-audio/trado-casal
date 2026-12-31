#pragma once

// The selector that replaces the standard combos of the Key strip and the Voice row: the button of Style and Progression
// (◀ name 🔍 ▶, common/PanelWidgets.h) as one component. ◀ ▶ walk the list without opening anything; a click on the name opens the list.
// The ComboBox (or slider) it stands for stays as the hidden model, so neither the state nor the engine change. Message thread only.
#include "CasalSelectorMath.h"
#include "PanelWidgets.h"

#include <functional>

namespace casal::ui
{
class FieldSelector : public juce::Component
{
public:
    std::function<void (int)> onStep; // -1 = ◀, +1 = ▶
    std::function<void()> onOpen;     // a click on the name

    static constexpr int kArrow = 26;
    static constexpr int kGap = 4;

    FieldSelector()
    {
        field.onClick = [this] { if (onOpen) onOpen(); };
        prev.onClick = [this] { if (onStep) onStep (-1); };
        next.onClick = [this] { if (onStep) onStep (1); };
        for (auto* c : std::initializer_list<juce::Component*> { &prev, &field, &next })
            addAndMakeVisible (*c);
    }

    /** `known` = false dims the name (nothing chosen yet). */
    void setName (const juce::String& name, bool known = true) { field.setStyleName (name, known); }

    /** The narrow version, for the Harmony block: smaller arrows and name. */
    void setCompact (int arrowWidth, int gapWidth, float fontHeight)
    {
        arrow = arrowWidth;
        gap = gapWidth;
        field.setCompact (fontHeight);
        resized();
    }

    void setHelp (const juce::String& what, const juce::String& prevTip = "The previous one of the list",
                  const juce::String& nextTip = "The next one of the list")
    {
        field.setTooltip (what);
        prev.setTooltip (prevTip);
        next.setTooltip (nextTip);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        prev.setBounds (r.removeFromLeft (arrow));
        next.setBounds (r.removeFromRight (arrow));
        r.reduce (gap, 0);
        field.setBounds (r);
    }

    /** A selector that cannot be used (Spread and Strum outside Chords mode) is drawn faded, as the combos were. */
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! isEnabled())
        {
            g.setColour (trado::ui::palette().background.withAlpha (0.5f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
        }
    }

private:
    trado::ui::StepArrowButton prev { false }, next { true };
    trado::ui::StyleButton field;
    int arrow = kArrow, gap = kGap;
};

} // namespace casal::ui
