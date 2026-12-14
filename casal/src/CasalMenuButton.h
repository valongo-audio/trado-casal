#pragma once

// The File menu button (C25, as Trado's): three lines, no label, a fill only under the pointer, at the left of the title bar.
#include "CasalLookAndFeel.h"
#include "SharedIcons.h"

namespace casal::ui
{
class MenuButton : public juce::Button
{
public:
    MenuButton() : juce::Button ("File") {}

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        if (over || down)
        {
            g.setColour (down ? cell.brighter (0.25f) : cell.brighter (0.1f));
            g.fillRoundedRectangle (r, 4.0f);
        }
        icons->draw (g, shared_icons::Id::menu, r.reduced (4.0f), ink); // Trado's three lines
    }

private:
    juce::SharedResourcePointer<shared_icons::IconStore> icons;
};
} // namespace casal::ui
