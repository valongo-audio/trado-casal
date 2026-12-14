#pragma once

// Casal colours and a small dark look for the stock widgets.
#include <juce_gui_basics/juce_gui_basics.h>

namespace casal::ui
{
inline const juce::Colour bg { 0xff14161b }, panel { 0xff1b1e25 }, cell { 0xff232731 }, cellOff { 0xff1a1d24 },
                          line { 0xff2c313c }, ink { 0xffe6e8ee }, dim { 0xff8b93a3 },
                          rhythm { 0xff7aa2f7 }, melodyA { 0xff4fd1c0 }, melodyB { 0xffb794f6 }, accent { 0xff7aa2f7 }; // one blue for everything active: the same as the rhythm colour; no amber in Casal

class Look : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        setColour (juce::ComboBox::backgroundColourId, cell);
        setColour (juce::ComboBox::textColourId, ink);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, rhythm);
        setColour (juce::PopupMenu::highlightedTextColourId, bg);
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

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (14.0f)); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (10, 1, box.getWidth() - 30, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (juce::Justification::centredLeft);
    }
};
} // namespace casal::ui
