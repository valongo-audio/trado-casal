#pragma once

// The register of the chord voice as a small keyboard with a band on it: the chord is moved by octaves to sit inside the band.
// Drag an end to change the lowest or the highest note, the middle to move both, or click outside to bring the nearest end there.
#include "CasalLookAndFeel.h"
#include "CasalRecall.h"
#include <functional>

namespace casal::ui
{
class RangeStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kFirstNote = 12, kLastNote = 108; // C-1 to C7 is shown (C3 = 60); the band is clamped to it
    static constexpr int kStripWidth = 192;                // the keyboard at its narrowest (two pixels per semitone); a wider component stretches it
    static constexpr int kLabelWidth = 70;                 // "C2 - C4", to the right of the keyboard

    std::function<void (int low, int high)> onChange;

    void setRange (int newLow, int newHigh)
    {
        if (newLow == low && newHigh == high)
            return;
        low = newLow;
        high = newHigh;
        repaint();
    }

    int getLow() const { return low; }
    int getHigh() const { return high; }

    void paint (juce::Graphics& g) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.4f;
        const auto strip = stripBounds().toFloat();
        g.setColour (cell.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (strip, 3.0f);
        // the keys: a thin line for each black key, a taller one at each C
        for (int n = kFirstNote; n <= kLastNote; ++n)
        {
            const float x = xOf (n);
            const int pc = n % 12;
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            if (pc == 0)
            {
                g.setColour (dim.withAlpha (0.55f * alpha));
                g.fillRect (x, strip.getBottom() - 8.0f, 1.0f, 8.0f);
            }
            else if (black)
            {
                g.setColour (line.withAlpha (alpha));
                g.fillRect (x, strip.getBottom() - 6.0f, std::max (2.0f, pixelsPerNote()), 6.0f);
            }
        }
        const float lo = xOf (std::clamp (low, kFirstNote, kLastNote)), hi = xOf (std::clamp (high, kFirstNote, kLastNote)) + pixelsPerNote();
        g.setColour (rhythm.withAlpha (0.45f * alpha));
        g.fillRoundedRectangle (juce::Rectangle<float> (lo, strip.getY(), std::max (3.0f, hi - lo), strip.getHeight()), 3.0f);
        g.setColour (rhythm.withAlpha (alpha));
        g.fillRect (lo, strip.getY(), 2.0f, strip.getHeight());
        g.fillRect (std::max (lo, hi - 2.0f), strip.getY(), 2.0f, strip.getHeight());
        g.setColour (ink.withAlpha (alpha));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (noteLabel (low) + " - " + noteLabel (high), getLocalBounds().withTrimmedLeft (stripWidth() + 8), juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabbed = low;
        grabbedHigh = high;
        const int n = noteAt (e.x);
        const bool nearLow = std::abs (e.x - (int) xOf (low)) <= 5, nearHigh = std::abs (e.x - (int) (xOf (high) + pixelsPerNote())) <= 5;
        if (nearLow && (! nearHigh || n <= low))
            drag = Low;
        else if (nearHigh)
            drag = High;
        else if (n > low && n < high)
        {
            drag = Both;
            anchor = n;
        }
        else
        {
            drag = n < low ? Low : High; // outside the band: the nearest end comes here
            apply (n, drag);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int n = noteAt (e.x);
        if (drag == Both)
        {
            const int span = grabbedHigh - grabbed;
            const int newLow = std::clamp (grabbed + n - anchor, 0, 126 - span);
            change (newLow, newLow + span);
        }
        else if (drag == Low || drag == High)
            apply (n, drag);
    }

    void mouseUp (const juce::MouseEvent&) override { drag = None; }

private:
    enum Drag { None, Low, High, Both };

    // The keyboard takes the width the component has, less the label (never narrower than kStripWidth).
    int stripWidth() const { return std::max (kStripWidth, getWidth() - kLabelWidth); }
    float pixelsPerNote() const { return (float) stripWidth() / (float) (kLastNote - kFirstNote + 1); }
    juce::Rectangle<int> stripBounds() const { return { 0, 2, stripWidth(), getHeight() - 4 }; }
    float xOf (int note) const { return (float) (std::clamp (note, kFirstNote, kLastNote) - kFirstNote) * pixelsPerNote(); }
    int noteAt (int x) const { return std::clamp (kFirstNote + (int) std::floor ((float) x / pixelsPerNote() + 0.5f), kFirstNote, kLastNote); }
    static juce::String noteLabel (int n) { return juce::String (noteNameBase (n)) + juce::String (noteOctave (n)); }

    void apply (int note, Drag which)
    {
        if (which == Low)
            change (std::min (note, high - 1), high);
        else
            change (low, std::max (note, low + 1));
    }

    void change (int newLow, int newHigh)
    {
        if (newLow == low && newHigh == high)
            return;
        low = newLow;
        high = newHigh;
        repaint();
        if (onChange)
            onChange (low, high);
    }

    int low = 36, high = 60;
    Drag drag = None;
    int grabbed = 0, grabbedHigh = 0, anchor = 0;
};
} // namespace casal::ui
