#pragma once

// The drawing of one cell of the song view (name, Gate strip, line of Pitch A), taken out of CasalSongView.h so that the right-hand card of every
// browser of Casal draws the same thing. The data is CasalCellData.h. Message thread only.
#include "CasalCellData.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace casal::ui
{
inline constexpr float kCellCardH = 75.0f; // the height of the card: 5 + name 15 + Gate 11 + gap 9 + contour 30 + 5

inline void drawCellGate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, const SongViewCell& cellInfo)
{
    const int steps = juce::jlimit (1, 16, cellInfo.gateLen);
    const float w = r.getWidth() / (float) steps;
    for (int s = 0; s < steps; ++s)
    {
        const bool on = ((cellInfo.gateBits >> s) & 1u) != 0u;
        g.setColour (on ? c : c.withAlpha (0.12f));
        g.fillRoundedRectangle (r.getX() + (float) s * w, r.getY(), w - 1.5f, r.getHeight(), 1.25f);
    }
}

inline void drawCellContour (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, const std::vector<uint8_t>& v)
{
    if (v.size() < 2)
        return;
    int lo = 255, hi = 0;
    for (const auto n : v)
        lo = std::min (lo, (int) n), hi = std::max (hi, (int) n);
    juce::Path path;
    for (size_t i = 0; i < v.size(); ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) (v.size() - 1);
        const float t = hi > lo ? (float) ((int) v[i] - lo) / (float) (hi - lo) : 0.5f;
        const float y = r.getBottom() - t * r.getHeight();
        if (i == 0)
            path.startNewSubPath (x, y);
        else
            path.lineTo (x, y);
    }
    g.setColour (c.withAlpha (0.9f));
    g.strokePath (path, juce::PathStrokeType (1.25f, juce::PathStrokeType::curved));
}

/** The inside of a cell: `in` is the cell already reduced by its padding (6 × 5). */
inline void drawCellBody (juce::Graphics& g, juce::Rectangle<float> in, juce::Colour colour, juce::Colour ink, const SongViewCell& info)
{
    g.setColour (ink);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (info.style.empty() ? juce::String ("Manual") : juce::String::fromUTF8 (info.style.c_str()), in.removeFromTop (15.0f), juce::Justification::centredLeft, true);
    drawCellGate (g, in.removeFromTop (11.0f), colour, info);
    in.removeFromTop (9.0f);
    drawCellContour (g, in.removeFromTop (30.0f), colour, info.contour);
}

/** The card of the browsers: the cell on a panel, `kCellCardH` high and as wide as `r`. */
inline void paintCellCard (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour colour, juce::Colour background, juce::Colour ink, const SongViewCell& info)
{
    const auto c = r.withHeight ((int) kCellCardH).toFloat();
    g.setColour (background);
    g.fillRoundedRectangle (c, 4.5f);
    drawCellBody (g, c.reduced (6.0f, 5.0f), colour, ink, info);
}
} // namespace casal::ui
