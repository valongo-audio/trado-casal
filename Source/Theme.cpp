#include "Theme.h"

namespace trado::theme
{

void styleSlider (juce::Slider& slider)
{
    slider.setColour (juce::Slider::trackColourId, accent);
    slider.setColour (juce::Slider::backgroundColourId, panelRaised);
    slider.setColour (juce::Slider::thumbColourId, text);
    slider.setColour (juce::Slider::textBoxTextColourId, text);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, panelRaised);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineWhenEditingColourId, accent);
    setColour (juce::TextEditor::backgroundColourId, panel);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::TextButton::buttonColourId, panel);
    setColour (juce::TextButton::textColourOffId, textDim);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ComboBox::backgroundColourId, panel);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::outlineColourId, panelRaised);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

IconButton::IconButton (icons::Cache& c, IconId i, juce::String l)
    : juce::Button (l.isEmpty() ? juce::String() : l), cache (c), icon (i), label (std::move (l))
{
}

void IconButton::paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    auto area = getLocalBounds().toFloat();
    const bool on = getToggleState();

    g.setOpacity (isEnabled() ? 1.0f : 0.4f);

    auto fill = on ? onColour : (isMouseOver ? offColour.brighter (0.15f) : offColour);
    if (isButtonDown)
        fill = fill.brighter (0.1f);

    if (label.isNotEmpty() || on || isMouseOver)
    {
        g.setColour (fill.withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f));
        g.fillRoundedRectangle (area, 4.0f);
    }

    const auto fg = (on ? juce::Colours::black : iconColour).withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f);
    const bool hasIcon = icon != IconId::count;

    if (label.isEmpty())
    {
        cache.draw (g, icon, area.reduced (3.0f), fg);
        return;
    }

    auto content = area.reduced (6.0f, 0.0f);

    if (hasIcon)
    {
        const float s = juce::jmin (content.getHeight() - 8.0f, 18.0f);
        cache.draw (g, icon, content.removeFromLeft (s).withSizeKeepingCentre (s, s), fg);
        content.removeFromLeft (5.0f);
    }

    g.setColour (fg);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (label, content, hasIcon ? juce::Justification::centredLeft : juce::Justification::centred, true);
}

void FaceSwitch::setAdvanced (bool on)
{
    if (on != advanced)
    {
        advanced = on;
        repaint();
    }
}

juce::Rectangle<float> FaceSwitch::half (bool advancedHalf) const
{
    // "Advanced" is the longer word: it gets a bit more than half (64 : 86 at the default width).
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    const float basicWidth = (r.getWidth() - 2.0f) * 64.0f / 150.0f;
    return advancedHalf ? r.withTrimmedLeft (basicWidth + 2.0f) : r.withWidth (basicWidth);
}

void FaceSwitch::paint (juce::Graphics& g)
{
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    g.setColour (background.brighter (0.03f).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);

    for (const bool adv : { false, true })
    {
        const auto r = half (adv);
        const bool on = adv == advanced;

        if (on)
        {
            g.setColour (accent.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, 4.0f);
        }

        g.setColour ((on ? juce::Colours::black : textDim).withMultipliedAlpha (alpha));
        g.setFont (juce::FontOptions (11.0f, on ? juce::Font::bold : juce::Font::plain));
        g.drawText (adv ? "Advanced" : "Basic", r, juce::Justification::centred, false);
    }
}

void FaceSwitch::mouseDown (const juce::MouseEvent& e)
{
    const bool want = half (true).contains (e.position);

    if (want != advanced && isEnabled())
    {
        setAdvanced (want);

        if (onChange)
            onChange (advanced);
    }
}

} // namespace trado::theme
