#pragma once

// An item of the "+ Part" menu of the song bar: a title with a line of explanation under it, and an arrow
// when it opens a submenu. A JUCE popup item that draws itself with the colours of its product; the menu and what its items do are the editor's.
#include <juce_gui_basics/juce_gui_basics.h>

namespace trado::ui
{
class PartMenuItem : public juce::PopupMenu::CustomComponent
{
public:
    PartMenuItem (juce::String titleText, juce::String hintText, juce::Colour ink, juce::Colour dim, juce::Colour accent, bool hasSubMenu = false)
        : juce::PopupMenu::CustomComponent (! hasSubMenu), title (std::move (titleText)), hint (std::move (hintText)), arrow (hasSubMenu),
          inkColour (ink), dimColour (dim), accentColour (accent)
    {
    }

    void getIdealSize (int& width, int& height) override
    {
        width = 330;
        height = 44;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f, 1.0f);
        const bool lit = isItemHighlighted() && isEnabled();
        if (lit)
        {
            g.setColour (accentColour.withAlpha (0.28f));
            g.fillRoundedRectangle (r, 4.0f);
        }
        const auto inner = r.reduced (9.0f, 3.0f);
        const auto ink2 = isEnabled() ? inkColour : dimColour;
        g.setColour (ink2);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (title, inner.withTrimmedBottom (inner.getHeight() * 0.5f).withTrimmedRight (arrow ? 16.0f : 0.0f), juce::Justification::centredLeft, true);
        g.setColour (dimColour);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (hint, inner.withTrimmedTop (inner.getHeight() * 0.5f), juce::Justification::centredLeft, true);
        if (arrow)
        {
            juce::Path tri;
            const float cx = inner.getRight() - 4.0f, cy = inner.getY() + 11.0f;
            tri.addTriangle (cx - 3.0f, cy - 4.0f, cx - 3.0f, cy + 4.0f, cx + 3.0f, cy);
            g.setColour (ink2);
            g.fillPath (tri);
        }
    }

private:
    juce::String title, hint;
    bool arrow;
    juce::Colour inkColour, dimColour, accentColour;
};
} // namespace trado::ui
