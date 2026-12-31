#pragma once

// The widgets of a plugin's bottom panel that Trado's Drummer and Casal's Generate share: the style button (the whole name and a
// magnifier) with its ◀ ▶, the XY pad (Simple to Complex, Soft to Hard) and the look of the horizontal sliders with a value box. They draw
// with the plugin's palette (WindowPalette.h), so each plugin keeps its own colours and the two look the same. Message thread only.
#include "WindowPalette.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace trado::ui
{
/** A horizontal slider with its value box on the right, as the Groove window of Trado draws them: a thin accent track, a round thumb and a
    raised box. `valueWidth` is the width of the box. */
inline void styleValueSlider (juce::Slider& slider, int valueWidth = 62)
{
    const auto& p = palette();
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, valueWidth, 24);
    slider.setTextBoxIsEditable (false);
    slider.setColour (juce::Slider::trackColourId, p.accent);
    slider.setColour (juce::Slider::backgroundColourId, p.panelRaised);
    slider.setColour (juce::Slider::thumbColourId, p.text);
    slider.setColour (juce::Slider::textBoxTextColourId, p.text);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, p.panelRaised);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.updateText(); // a new text box keeps the old text until the value changes: show what the slider's own text function says now
}

/** The panel's style button: the whole name on up to two lines and a magnifier that says "browse". */
class StyleButton : public juce::Button
{
public:
    StyleButton() : juce::Button ("Style") {}

    /** `known` = false dims the name (no style, or one the library lacks). */
    void setStyleName (const juce::String& name, bool known)
    {
        if (name != text || known != isKnown)
        {
            text = name;
            isKnown = known;
            repaint();
        }
    }

    /** For a narrow button: the name in this size with less margin at both sides. */
    void setCompact (float newFontHeight)
    {
        fontHeight = newFontHeight;
        margin = 7;
        repaint();
    }

protected:
    void paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        const auto& pal = palette();
        const auto r = getLocalBounds().toFloat();
        g.setColour (pal.panelRaised.brighter (isButtonDown ? 0.12f : isMouseOver ? 0.07f : 0.0f));
        g.fillRoundedRectangle (r, 5.0f);

        const float cx = r.getRight() - (float) (margin + 6), cy = r.getCentreY() - 1.0f;
        g.setColour (pal.textDim);
        g.drawEllipse (cx - 5.0f, cy - 5.0f, 9.0f, 9.0f, 1.6f);
        g.drawLine (cx + 2.5f, cy + 2.5f, cx + 6.0f, cy + 6.0f, 1.6f);

        g.setColour (isKnown ? pal.text : pal.textDim);
        g.setFont (juce::FontOptions (fontHeight, isKnown ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText (text, getLocalBounds().reduced (margin, 3).withTrimmedRight (margin == 10 ? 22 : 15), juce::Justification::centredLeft, margin == 10 ? 2 : 1, margin == 10 ? 1.0f : 0.8f);
    }

private:
    juce::String text;
    bool isKnown = false;
    float fontHeight = 13.0f;
    int margin = 10;
};

/** The < and > beside the style button: a triangle on the raised colour, dimmed when there is nowhere to go. */
class StepArrowButton : public juce::Button
{
public:
    explicit StepArrowButton (bool forwards) : juce::Button (forwards ? "Next style" : "Previous style"), forward (forwards) {}

protected:
    void paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        const auto& pal = palette();
        const auto r = getLocalBounds().toFloat();
        const bool on = isEnabled();
        g.setColour (pal.panelRaised.brighter (on && isButtonDown ? 0.12f : on && isMouseOver ? 0.07f : 0.0f));
        g.fillRoundedRectangle (r, 5.0f);

        const float cx = r.getCentreX(), cy = r.getCentreY(), w = 3.5f, h = 5.0f;
        juce::Path p;
        p.addTriangle (cx + (forward ? -w : w), cy - h, cx + (forward ? -w : w), cy + h, cx + (forward ? w : -w), cy);
        g.setColour (on ? pal.text : pal.textDim.withMultipliedAlpha (0.4f));
        g.fillPath (p);
    }

private:
    bool forward;
};

/** A point of the pad: both 0 to 1, y up (1 = Hard). */
struct PadPos
{
    double x = 0.5, y = 0.5;
};

/** The XY pad: X = Simple <-> Complex, Y = Soft <-> Hard. Pressing jumps to the point; dragging follows it. Notches along the bottom mark where
    the figure changes along X. The owner reacts through `onBegin`, `onMove` and `onEnd` (or a subclass through `moved`). A subclass can draw
    under the point (`paintUnder`, Trado's shaded zones) or draw the pad off (`paintOff`, a part without a recipe). */
class PadView : public juce::Component,
                public juce::SettableTooltipClient
{
public:
    std::function<void()> onBegin, onEnd;
    std::function<void (PadPos)> onMovePos;

    static constexpr int kLabelHeight = 13; // "Simple / Complex" under the pad

    void setPos (PadPos p)
    {
        if (! juce::exactlyEqual (p.x, pos.x) || ! juce::exactlyEqual (p.y, pos.y))
        {
            pos = p;
            repaint();
        }
    }
    PadPos getPos() const noexcept { return pos; }
    bool isDragging() const noexcept { return dragging; }

    /** X positions (0..1) where the figure changes. */
    void setNotches (std::vector<double> xs)
    {
        if (xs != notches)
        {
            notches = std::move (xs);
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& pal = palette();
        const float alpha = isEnabled() ? 1.0f : 0.4f;
        auto labels = getLocalBounds().removeFromBottom (kLabelHeight);
        drawText (g, labels, "Simple", pal.textDim.withMultipliedAlpha (alpha), juce::Justification::centredLeft);
        drawText (g, labels, "Complex", pal.textDim.withMultipliedAlpha (alpha), juce::Justification::centredRight);

        const auto r = padArea();
        if (paintOff (g, r))
            return;

        g.setColour (pal.panel.darker (0.2f).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (pal.panelRaised.brighter (0.07f).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

        g.setColour (pal.panel.brighter (0.05f).withMultipliedAlpha (alpha));
        for (const float t : { 0.25f, 0.5f, 0.75f })
            g.drawVerticalLine (juce::roundToInt (r.getX() + r.getWidth() * t), r.getY() + 1.0f, r.getBottom() - 1.0f);
        g.drawHorizontalLine (juce::roundToInt (r.getCentreY()), r.getX() + 1.0f, r.getRight() - 1.0f);

        // A soft glow behind the point, where the pad is tall enough for it to read as light and not as a tint.
        if (r.getHeight() > 110.0f)
        {
            const float px = r.getX() + (float) pos.x * r.getWidth(), py = r.getY() + (float) (1.0 - pos.y) * r.getHeight();
            const float radius = juce::jmax (r.getWidth(), r.getHeight()) * 0.55f;
            g.setGradientFill (juce::ColourGradient (pal.accent.withAlpha (0.14f * alpha), px, py,
                                                     pal.accent.withAlpha (0.0f), px + radius, py + radius, true));
            g.fillRoundedRectangle (r, 5.0f);
        }

        paintUnder (g, r, alpha);

        drawText (g, r.toNearestInt().reduced (5, 2).removeFromTop (12), "Hard", pal.textDim.withMultipliedAlpha (alpha), juce::Justification::centredLeft);
        drawText (g, r.toNearestInt().reduced (5, 2).withTrimmedBottom (6).removeFromBottom (12), "Soft", pal.textDim.withMultipliedAlpha (alpha),
                  juce::Justification::centredLeft);

        g.setColour (pal.text.darker (0.2f).withMultipliedAlpha (alpha));
        for (const double n : notches)
            g.fillRect (r.getX() + r.getWidth() * (float) n - 0.75f, r.getBottom() - 7.0f, 1.5f, 6.0f);

        const float x = r.getX() + (float) pos.x * r.getWidth(), y = r.getY() + (float) (1.0 - pos.y) * r.getHeight();
        g.setColour (pal.accent.withAlpha (0.35f * alpha));
        g.drawLine (x, r.getY() + 1.0f, x, r.getBottom() - 1.0f);
        g.drawLine (r.getX() + 1.0f, y, r.getRight() - 1.0f, y);
        g.setColour (pal.background);
        g.fillEllipse (x - 6.0f, y - 6.0f, 12.0f, 12.0f);
        g.setColour (pal.accent.withMultipliedAlpha (alpha));
        g.drawEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f, 2.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! padArea().contains (e.position))
            return;
        dragging = true;
        if (onBegin)
            onBegin();
        moveTo (e.position);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging)
            moveTo (e.position);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging)
            return;
        dragging = false;
        if (onEnd)
            onEnd();
    }

protected:
    juce::Rectangle<float> padArea() const { return getLocalBounds().withTrimmedBottom (kLabelHeight).toFloat(); }

    /** Draws something over the grid and under the point (Trado shades where a piece sounds). */
    virtual void paintUnder (juce::Graphics&, juce::Rectangle<float>, float /*alpha*/) {}
    /** True when the subclass drew the pad off (instead of the grid and the point). */
    virtual bool paintOff (juce::Graphics&, juce::Rectangle<float>) { return false; }
    /** The point moved (a press or a drag). */
    virtual void moved (PadPos) {}

    static void drawText (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text, juce::Colour colour,
                          juce::Justification how = juce::Justification::centredLeft)
    {
        g.setColour (colour);
        g.setFont (juce::FontOptions (9.5f));
        g.drawText (text, area, how, false);
    }

private:
    void moveTo (juce::Point<float> p)
    {
        const auto r = padArea();
        if (! (r.getWidth() > 0.0f) || ! (r.getHeight() > 0.0f))
            return;
        const auto clamp = [] (double v) { return std::isfinite (v) ? juce::jlimit (0.0, 1.0, v) : 0.5; };
        const PadPos np { clamp ((p.x - r.getX()) / r.getWidth()), clamp (1.0 - (p.y - r.getY()) / r.getHeight()) };
        if (! juce::exactlyEqual (np.x, pos.x) || ! juce::exactlyEqual (np.y, pos.y))
        {
            pos = np;
            repaint();
            moved (pos);
            if (onMovePos)
                onMovePos (pos);
        }
    }

    PadPos pos;
    bool dragging = false;
    std::vector<double> notches;
};
} // namespace trado::ui
