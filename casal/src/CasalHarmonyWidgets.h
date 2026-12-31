#pragma once

// The small widgets of the Harmony block (CasalHarmonyBlock.h): its button, the row of keys and the switch of the palette. Message thread only.
#include "CasalLookAndFeel.h"
#include "CasalScale.h"

#include <array>
#include <functional>

namespace casal::ui
{
/** A flat button of the block: plain, filled (on) or tinted (open), with an optional dot before its text. It can say when it is pressed and let go,
    to play a chord while it is held. */
class HarmonyButton : public juce::Button
{
public:
    enum class Look { plain, filled, tinted };
    static constexpr float kFont = 13.0f, kSmallFont = 12.4f;

    explicit HarmonyButton (const juce::String& text = {}, float font = kFont) : juce::Button (text), fontHeight (font) { setButtonText (text); }

    std::function<void()> onPress, onRelease;

    void setLook (Look next, bool boldText = false)
    {
        if (next != look || boldText != bold)
        {
            look = next;
            bold = boldText;
            repaint();
        }
    }
    void setTextColour (juce::Colour c) { textColour = c; repaint(); }
    void setDot (juce::Colour c)
    {
        if (c != dot)
        {
            dot = c;
            repaint();
        }
    }

    /** The width its text needs, in the heavier of its fonts: the button keeps its size when it lights up. */
    int widthFor (const juce::String& text, int margin = 7) const
    {
        return juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (fontHeight, juce::Font::bold)), text)) + margin * 2
             + (dot.isTransparent() ? 0 : 11);
    }
    int idealWidth (int margin = 7) const { return widthFor (getButtonText(), margin); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        juce::Button::mouseDown (e);
        if (isEnabled() && ! e.mods.isPopupMenu() && onPress)
        {
            held = true;
            onPress();
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const juce::Component::SafePointer<HarmonyButton> safe (this);
        juce::Button::mouseUp (e);
        if (safe != nullptr && held)
        {
            held = false;
            if (onRelease)
                onRelease();
        }
    }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        const bool filled = look == Look::filled, tinted = look == Look::tinted;
        g.setColour ((filled ? accent : down ? cell.brighter (0.12f) : over && isEnabled() ? cell.brighter (0.06f) : cell).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, 5.0f);
        if (tinted)
        {
            g.setColour (accent.withAlpha (0.16f));
            g.fillRoundedRectangle (r, 5.0f);
        }
        g.setColour ((filled || tinted ? accent : line).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        auto text = getLocalBounds().toFloat().reduced (3.0f, 0.0f);
        const juce::Font font (juce::FontOptions (fontHeight, filled || tinted || bold ? juce::Font::bold : juce::Font::plain));
        if (! dot.isTransparent())
        {
            const float w = juce::GlyphArrangement::getStringWidth (font, getButtonText()) + 11.0f;
            const float x = text.getCentreX() - w * 0.5f;
            g.setColour (dot);
            g.fillEllipse (x, text.getCentreY() - 3.0f, 6.0f, 6.0f);
            text.setLeft (x + 11.0f);
            text.setRight (std::max (text.getRight(), text.getX() + 10.0f));
        }
        g.setColour ((filled ? bg : textColour).withMultipliedAlpha (alpha));
        g.setFont (font);
        g.drawFittedText (getButtonText(), text.toNearestInt(), dot.isTransparent() ? juce::Justification::centred : juce::Justification::centredLeft, 1, 0.8f);
    }

private:
    float fontHeight;
    Look look = Look::plain;
    bool bold = false, held = false;
    juce::Colour textColour { ink }, dot { juce::Colours::transparentBlack };
};

/** The twelve pitch classes with the notes of the scale lit; a key pressed plays its note. */
class KeyStrip : public juce::Component,
                 public juce::SettableTooltipClient
{
public:
    static constexpr int kWidth = 90, kHeight = 24;

    std::function<void (int)> onNote;   // the pitch class pressed
    std::function<void()> onRelease;

    KeyStrip() { setTooltip ("The notes of the scale. Click a key to hear it (with the transport stopped)"); }

    void setKey (int newRoot, int newMode)
    {
        if (newRoot != root || newMode != mode)
        {
            root = newRoot;
            mode = newMode;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        for (int pc = 0; pc < 12; ++pc)
        {
            const bool black = isBlack (pc), on = inScale (root, mode, pc);
            g.setColour (pc == pressed ? accent : on ? (black ? melodyA.interpolatedWith (bg, 0.4f) : melodyA) : black ? bg : juce::Colour (0xff2a2f3b));
            g.fillRoundedRectangle (keyBounds (pc), 2.0f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        pressed = std::clamp ((int) (e.position.x / step()), 0, 11);
        repaint();
        if (onNote)
            onNote (pressed);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (pressed < 0)
            return;
        pressed = -1;
        repaint();
        if (onRelease)
            onRelease();
    }

private:
    static bool isBlack (int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
    float step() const { return (float) getWidth() / 12.0f; }
    juce::Rectangle<float> keyBounds (int pc) const
    {
        const float h = (float) getHeight(), w = std::max (3.0f, step() - 1.5f);
        return isBlack (pc) ? juce::Rectangle<float> (step() * (float) pc, 0.0f, w, h * 14.0f / 24.0f)
                            : juce::Rectangle<float> (step() * (float) pc, h * 0.25f, w, h * 0.75f);
    }

    int root = 0, mode = 0, pressed = -1;
};
} // namespace casal::ui
