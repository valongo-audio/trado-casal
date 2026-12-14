#pragma once

// Helpers shared by the StepGrid*.cpp files: internal to the grid, not part of StepGrid.h.

#include "ValueDraw.h"

#include <juce_core/juce_core.h>

namespace
{
inline const char* paramName (trado::draw::Param p)
{
    using trado::draw::Param;
    return p == Param::offset ? "Offset" : p == Param::repeat ? "Repeat" : p == Param::chance ? "Chance" : "Velocity";
}

inline const char* paramUnit (trado::draw::Param p)
{
    using trado::draw::Param;
    return p == Param::chance ? " %" : p == Param::offset ? " ms" : "";
}

/** A value as the grid writes it: the time offset signed ("+12", a true minus sign for "-35", "0"), the others as they are. */
inline juce::String paramValueText (trado::draw::Param p, int value)
{
    if (! trado::draw::isBipolar (p) || value == 0)
        return juce::String (value);

    return (value > 0 ? juce::String ("+") : juce::String::charToString (0x2212)) + juce::String (std::abs (value));
}
} // namespace
