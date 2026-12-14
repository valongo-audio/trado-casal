#pragma once

#include "IconId.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

namespace trado::icons
{

/** The SVG for an icon: single-stroke line art on a 24x24 grid, drawn in white so it can be recoloured. */
juce::String svgFor (IconId);

/** Parses and caches the icons. Message thread only; owned by the editor so it dies before JUCE shuts down. */
class Cache
{
public:
    /** Draws `id` centred in `area` with every stroke / fill replaced by `colour`. */
    void draw (juce::Graphics&, IconId, juce::Rectangle<float> area, juce::Colour colour);

private:
    std::array<std::unique_ptr<juce::Drawable>, static_cast<std::size_t> (IconId::count)> drawables;
};

} // namespace trado::icons
