#pragma once

#include "Pattern.h"
#include "GrooveUndo.h"
#include "Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace trado::ui
{
class PartRateBox final : public juce::ComboBox
{
public:
    explicit PartRateBox (Pattern& p, undo::SectionStacks& h) : pattern (p), history (h)
    {
        for (int r = 0; r < rate::kCount; ++r)
            addItem (rate::kLabels[static_cast<std::size_t> (r)], r + 1);

        setTooltip ("Rate of this part: the speed of every track of the selected part that does not have its own rate. Every part keeps its own");

        // ComboBox::onChange is deferred. Commit the choice as the item changes, while it still belongs to the displayed part.
        getSelectedIdAsValue().referTo (juce::ValueTree ("Rate").getPropertyAsValue ("item", nullptr, true));
        syncFromPattern();
    }

    std::function<void()> onEdited;

    void syncFromPattern()
    {
        // The menu result also arrives asynchronously. Keep its part until JUCE delivers the choice or dismissal.
        if (isPopupActive())
            return;

        displayedPart = pattern.getSelectedPattern();
        const int id = pattern.getPatternRateAt (displayedPart) + 1;
        if (getSelectedId() != id)
        {
            const juce::ScopedValueSetter<bool> refreshing (syncing, true);
            setSelectedId (id, juce::dontSendNotification);
        }
    }

private:
    void valueChanged (juce::Value& item) override
    {
        juce::ComboBox::valueChanged (item);
        if (! syncing)
        {
            undo::GrooveGesture edit;
            edit.begin (displayedPart);
            edit.set (pattern, undo::GrooveField::patternRate, static_cast<int> (item.getValue()) - 1);
            if (edit.end (history) && onEdited) onEdited();
        }
    }

    Pattern& pattern;
    undo::SectionStacks& history;
    int displayedPart = -1;
    bool syncing = false;
};
/** The same part rate transaction, with every subdivision visible in Drummer. */
class PartRateButtons final : public juce::Component
{
public:
    PartRateButtons (Pattern& p, undo::SectionStacks& h) : pattern (p), history (h)
    {
        for (int r = 0; r < rate::kCount; ++r)
        {
            auto& button = buttons[static_cast<std::size_t> (r)];
            button.setButtonText (rate::kLabels[static_cast<std::size_t> (r)]);
            button.setColour (juce::TextButton::buttonOnColourId, theme::accent);
            button.setColour (juce::TextButton::buttonColourId, theme::background);
            button.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            button.setColour (juce::TextButton::textColourOffId, theme::textDim);
            button.setConnectedEdges ((r > 0 ? juce::Button::ConnectedOnLeft : 0) | (r < rate::kCount - 1 ? juce::Button::ConnectedOnRight : 0));
            button.setTooltip ("Rate of this part: " + button.getButtonText() + ". One undo step");
            button.onClick = [this, r]
            {
                undo::GrooveGesture edit;
                edit.begin (pattern.getSelectedPattern());
                edit.set (pattern, undo::GrooveField::patternRate, r);
                if (edit.end (history) && onEdited) onEdited();
                syncFromPattern();
            };
            addAndMakeVisible (button);
        }
        syncFromPattern();
    }

    std::function<void()> onEdited;

    void syncFromPattern()
    {
        for (int r = 0; r < rate::kCount; ++r)
            buttons[static_cast<std::size_t> (r)].setToggleState (r == pattern.getPatternRate(), juce::dontSendNotification);
    }

    void resized() override
    {
        const int width = getWidth() / rate::kCount;
        for (int r = 0; r < rate::kCount; ++r)
            buttons[static_cast<std::size_t> (r)].setBounds (r * width, 0, r == rate::kCount - 1 ? getWidth() - r * width : width, getHeight());
    }

private:
    Pattern& pattern;
    undo::SectionStacks& history;
    std::array<juce::TextButton, rate::kCount> buttons;
};
} // namespace trado::ui
