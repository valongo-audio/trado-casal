#pragma once

// The padlock of the Voice header: closed (filled with the accent), every part of the track plays the same voice. A pushpin in its
// place: the voice is pinned and stays when another song is loaded.
#include "CasalLookAndFeel.h"

namespace casal::ui
{
class LockButton : public juce::Button
{
public:
    LockButton() : juce::Button ("Lock the voice") {}

    static constexpr int kWidth = 23, kHeight = 21;

    void setPinned (bool shouldBePinned)
    {
        if (pinned != shouldBePinned)
        {
            pinned = shouldBePinned;
            repaint();
        }
    }

    void setScopeLabel (const juce::String& text) { if (label != text) { label = text; repaint(); } }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool closed = getToggleState() || pinned;
        auto fill = closed ? accent : cell;
        if (over)
            fill = fill.brighter (0.15f);
        if (down)
            fill = fill.brighter (0.1f);
        g.setColour (fill);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
        if (getWidth() > 50)
        {
            g.setColour (closed ? bg : ink);
            g.setFont (juce::FontOptions (11.0f));
            g.drawText (label + juce::String::fromUTF8 (" \xe2\x96\xbe"), getLocalBounds().withTrimmedLeft (23).reduced (3, 0), juce::Justification::centredLeft);
        }
        if (pinned)
            return paintPushpin (g);

        // A 10 x 13 glyph: the body, and the shackle with both legs in it (closed) or one out (open).
        const auto at = getLocalBounds().withWidth (23).toFloat().withSizeKeepingCentre (10.0f, 13.0f);
        const float x = at.getX(), y = at.getY();
        juce::Path shackle;
        shackle.startNewSubPath (x + 2.0f, y + 6.0f);
        shackle.lineTo (x + 2.0f, y + (closed ? 3.5f : 2.5f));
        shackle.addCentredArc (x + 5.0f, y + (closed ? 3.5f : 2.5f), 3.0f, 3.0f, 0.0f, -juce::MathConstants<float>::halfPi,
                               juce::MathConstants<float>::halfPi, false);
        shackle.lineTo (x + 8.0f, y + (closed ? 6.0f : 4.0f));
        g.setColour (closed ? bg : dim);
        g.strokePath (shackle, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillRoundedRectangle (x, y + 6.0f, 10.0f, 7.0f, 1.5f);
    }

private:
    // Head, body, collar and needle, tilted.
    void paintPushpin (juce::Graphics& g) const
    {
        const auto c = getLocalBounds().withWidth (23).toFloat().getCentre();
        juce::Path pin;
        pin.addRoundedRectangle (c.x - 4.0f, c.y - 7.0f, 8.0f, 2.5f, 1.0f);
        pin.addRectangle (c.x - 2.5f, c.y - 5.0f, 5.0f, 5.0f);
        pin.addRoundedRectangle (c.x - 5.0f, c.y - 0.5f, 10.0f, 2.5f, 1.0f);
        pin.addRectangle (c.x - 0.75f, c.y + 2.0f, 1.5f, 5.5f);
        pin.applyTransform (juce::AffineTransform::rotation (0.6f, c.x, c.y));
        g.setColour (bg);
        g.fillPath (pin);
    }

    bool pinned = false;
    juce::String label { "Per part" };
};
} // namespace casal::ui
