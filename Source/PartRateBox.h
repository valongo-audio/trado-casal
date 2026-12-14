#pragma once

#include "Pattern.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace trado::ui
{
class PartRateBox final : public juce::ComboBox
{
public:
    explicit PartRateBox (Pattern& p) : pattern (p)
    {
        for (int r = 0; r < rate::kCount; ++r)
            addItem (rate::kLabels[static_cast<std::size_t> (r)], r + 1);

        setTooltip ("Rate of this part: the speed of every track of the selected part that does not have its own rate. Every part keeps its own");

        // ComboBox::onChange is deferred. Commit the choice as the item changes, while it still belongs to the displayed part.
        getSelectedIdAsValue().referTo (juce::ValueTree ("Rate").getPropertyAsValue ("item", nullptr, true));
        syncFromPattern();
    }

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
            pattern.setPatternRateAt (displayedPart, static_cast<int> (item.getValue()) - 1);
    }

    Pattern& pattern;
    int displayedPart = -1;
    bool syncing = false;
};
} // namespace trado::ui
