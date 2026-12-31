#pragma once

// Casal colours and a small dark look for the stock widgets.
#include "../../common/MenuLook.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace casal::ui
{
inline const juce::Colour bg { 0xff14161b }, panel { 0xff1b1e25 }, cell { 0xff232731 }, cellOff { 0xff1a1d24 },
                          line { 0xff2c313c }, ink { 0xffe6e8ee }, dim { 0xff8b93a3 },
                          rhythm { 0xff7aa2f7 }, melodyA { 0xff4fd1c0 }, melodyB { 0xffb794f6 }, accent { 0xff7aa2f7 }; // one blue for everything active: the same as the rhythm colour; no amber in Casal

/** The colours of Casal's menus and dialog lists. */
inline const trado::ui::menus::Palette menuColours { panel, juce::Colour (0xff3a4150), line, juce::Colour (0xff363b47), ink, dim, accent, bg };

class Look : public trado::ui::menus::Look
{
public:
    Look() : trado::ui::menus::Look (menuColours)
    {
        setColour (juce::ComboBox::backgroundColourId, cell);
        setColour (juce::ComboBox::textColourId, ink);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::Slider::backgroundColourId, cell);
        setColour (juce::Slider::trackColourId, rhythm.withAlpha (0.55f));
        setColour (juce::Slider::textBoxTextColourId, ink);
        setColour (juce::Slider::textBoxBackgroundColourId, cell);
        setColour (juce::Slider::textBoxOutlineColourId, line);
        setColour (juce::TextButton::buttonColourId, cell);
        setColour (juce::TextButton::buttonOnColourId, rhythm);
        setColour (juce::TextButton::textColourOffId, ink);
        setColour (juce::TextButton::textColourOnId, bg);
    }

    // The combo boxes: a rounded field with a small chevron, a lit outline on hover, focus or while open, and a smaller font than JUCE's default.
    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown, int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
        const bool enabled = box.isEnabled();
        g.setColour (enabled ? cell : cellOff);
        g.fillRoundedRectangle (area, 6.0f);
        const bool lit = enabled && (isButtonDown || box.hasKeyboardFocus (true));
        g.setColour (lit ? rhythm : enabled && box.isMouseOver (true) ? rhythm.withAlpha (0.55f) : line);
        g.drawRoundedRectangle (area, 6.0f, 1.0f);

        const float cx = (float) width - 15.0f, cy = (float) height * 0.5f;
        juce::Path chevron;
        chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
        chevron.lineTo (cx, cy + 2.0f);
        chevron.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (enabled ? (lit ? rhythm : dim) : dim.withAlpha (0.4f));
        g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Calm lane toggle chips (Lanes Option A): tinted surface + colored dot/border when on, quiet dark outline when off.
    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override
    {
        if (! button.getProperties().contains ("laneChip"))
        {
            juce::LookAndFeel_V4::drawButtonBackground (g, button, backgroundColour, highlighted, down);
            return;
        }
        const auto r = button.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = button.getToggleState();
        const auto onCol = button.findColour (juce::TextButton::buttonOnColourId);
        if (on)
        {
            g.setColour (onCol.withAlpha (down ? 0.28f : highlighted ? 0.22f : 0.16f));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (onCol.withAlpha (highlighted ? 0.90f : 0.72f));
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }
        else
        {
            g.setColour (highlighted ? cell.brighter (0.06f) : cellOff);
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (highlighted ? line.brighter (0.25f) : line);
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool highlighted, bool down) override
    {
        if (! button.getProperties().contains ("laneChip"))
        {
            juce::LookAndFeel_V4::drawButtonText (g, button, highlighted, down);
            return;
        }
        const bool on = button.getToggleState();
        const auto onCol = button.findColour (juce::TextButton::buttonOnColourId);
        const auto b = button.getLocalBounds().toFloat();
        const auto text = button.getButtonText();
        const auto font = juce::Font (juce::FontOptions (button.getProperties().contains ("compactLaneChip") ? 10.5f : 11.5f, on ? juce::Font::bold : juce::Font::plain));
        const float textW = juce::GlyphArrangement::getStringWidth (font, text);
        const float dotD = 5.0f, gap = 5.0f;
        const float totalW = dotD + gap + textW;
        const float startX = std::max (b.getX() + 6.0f, b.getCentreX() - totalW * 0.5f);
        const float cy = b.getCentreY();

        if (on)
        {
            g.setColour (onCol);
            g.fillEllipse (startX, cy - dotD * 0.5f, dotD, dotD);
        }
        else
        {
            g.setColour (dim.withAlpha (0.55f));
            g.drawEllipse (startX + 0.5f, cy - dotD * 0.5f + 0.5f, dotD - 1.0f, dotD - 1.0f, 1.0f);
        }

        g.setFont (font);
        g.setColour (on ? ink : (highlighted ? ink.withAlpha (0.85f) : dim.brighter (0.08f)));
        g.drawText (text, juce::Rectangle<float> (startX + dotD + gap, b.getY(), std::max (10.0f, b.getRight() - (startX + dotD + gap) - 4.0f), b.getHeight()),
                    juce::Justification::centredLeft, true);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (14.0f)); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (10, 1, box.getWidth() - 30, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (juce::Justification::centredLeft);
    }
};
} // namespace casal::ui
