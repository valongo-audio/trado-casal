#pragma once

// The Link button of the top bar: on, this instance follows and drives the song and part of the others. It reads as the Sync button
// beside it: an accent dot when on, a grey dot and dimmed text when off.
#include "CasalLookAndFeel.h"

namespace casal::ui
{
class LinkButton : public juce::Button
{
public:
    LinkButton() : juce::Button ("Link") { setClickingTogglesState (true); }

    static constexpr int kWidth = 76;

    void setPeerCount (int count)
    {
        if (peerCount != count)
        {
            peerCount = count;
            repaint();
        }
    }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        auto fill = over ? cell.brighter (0.15f) : cell;
        if (down)
            fill = fill.brighter (0.1f);
        g.setColour (fill);
        g.fillRoundedRectangle (r.reduced (0.0f, 1.0f), 5.0f);

        const bool on = getToggleState();
        auto content = r.reduced (8.0f, 0.0f);
        g.setColour (on ? accent : dim.withAlpha (0.6f));
        g.fillEllipse (content.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 8.0f));
        content.removeFromLeft (5.0f);
        g.setColour (on ? ink : dim);
        g.setFont (juce::FontOptions (12.5f));
        const auto label = (on && peerCount > 0)
            ? (juce::String::fromUTF8 ("Link \xc2\xb7 ") + juce::String (peerCount))
            : juce::String ("Link");
        g.drawText (label, content, juce::Justification::centredLeft, false);
    }

private:
    int peerCount = 0;
};

// Host | Free clock mode toggle: sits beside Sync in the top bar.
// Host follows the DAW loop; Free runs its own counter across loop wraps so longer chord cycles finish.
class ClockModeButton : public juce::Button
{
public:
    ClockModeButton() : juce::Button ("Clock mode") { setClickingTogglesState (true); }

    static constexpr int kWidth = 84;

    bool isFree() const { return getToggleState(); }
    void setFree (bool freeMode, juce::NotificationType n = juce::dontSendNotification)
    {
        if (getToggleState() != freeMode)
            setToggleState (freeMode, n); // repaints itself; refreshControls calls this on every timer tick
    }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.0f, 1.0f);
        auto fill = over ? cell.brighter (0.12f) : cell;
        if (down)
            fill = fill.brighter (0.08f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (over ? accent.withAlpha (0.6f) : line);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        const bool freeOn = getToggleState();
        const auto left = r.withWidth (r.getWidth() * 0.5f).reduced (2.0f);
        const auto right = r.withTrimmedLeft (r.getWidth() * 0.5f).reduced (2.0f);
        g.setColour (freeOn ? fill : accent);
        g.fillRoundedRectangle (left, 4.0f);
        g.setColour (freeOn ? accent : fill);
        g.fillRoundedRectangle (right, 4.0f);

        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.setColour (freeOn ? dim : bg);
        g.drawText ("Host", left, juce::Justification::centred);
        g.setColour (freeOn ? bg : dim);
        g.drawText ("Free", right, juce::Justification::centred);
    }
};

// Loop-vs-chords mismatch pill on the right side of the Key bar.
// Shown only when the host loop is not an integer multiple of the chord cycle. Clicking switches between Host and Free.
class LoopWarnButton : public juce::Button
{
public:
    LoopWarnButton() : juce::Button ("Loop mismatch") {}

    void setDisplay (const juce::String& label, bool freeActive)
    {
        if (text != label || resolved != freeActive)
        {
            text = label;
            resolved = freeActive;
            repaint();
        }
    }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto col = resolved ? melodyA : juce::Colour (0xffe9b653);
        const float alpha = down ? 0.28f : over ? 0.24f : (resolved ? 0.12f : 0.18f);
        g.setColour (col.withAlpha (alpha));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (col.withAlpha (over ? 0.85f : (resolved ? 0.45f : 0.65f)));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (resolved ? melodyA : col.brighter (0.2f));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (text, r.reduced (6.0f, 0.0f), juce::Justification::centred);
    }

private:
    juce::String text;
    bool resolved = false;
};
} // namespace casal::ui
