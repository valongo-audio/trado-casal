#pragma once

#include <juce_graphics/juce_graphics.h>

/** A component that has more to say in the status line than the first sentence of its tooltip: the gestures and modifiers
    of the spot under the mouse (`pos`, in the component's coordinates), or the value being dragged when `dragging` is true. An empty
    string falls back to the tooltip. */
struct HelpSource
{
    virtual ~HelpSource() = default;
    virtual juce::String getHelp (juce::Point<int> pos, bool dragging) = 0;
};
