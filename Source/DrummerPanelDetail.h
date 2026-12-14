#pragma once

// Helpers shared by DrummerWidgets.cpp and DrummerPanel.cpp: internal to the Drummer view, not part of their headers.

#include <juce_graphics/juce_graphics.h>

namespace trado::drummerui
{
namespace
{
inline void drawText (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, juce::Colour c, float size,
                      juce::Justification j = juce::Justification::centredLeft, bool bold = false)
{
    g.setColour (c);
    g.setFont (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    g.drawText (t, r, j, true);
}
} // namespace
} // namespace trado::drummerui
