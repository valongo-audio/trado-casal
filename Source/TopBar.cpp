#include "TopBar.h"

using trado::IconId;
namespace theme = trado::theme;

// --- ActivityLed ------------------------------------------------------------

void ActivityLed::tick()
{
    level = std::max (0.0f, level - 0.12f); // about 270 ms from full to off at 30 Hz

    if (! juce::exactlyEqual (level, shown))
    {
        shown = level;
        repaint();
    }
}

void ActivityLed::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const auto dot = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.28f);

    g.setColour (theme::panelRaised);
    g.fillEllipse (dot);

    if (level > 0.0f)
    {
        g.setColour (theme::soloOn.withAlpha (level));
        g.fillEllipse (dot);
        g.setColour (theme::soloOn.withAlpha (level * 0.25f));
        g.fillEllipse (dot.expanded (2.5f));
    }

    juce::ignoreUnused (r); // the caption is the tooltip's job now: a dot is all the bar needs
}

// --- PageStrip --------------------------------------------------------------

void PageStrip::setPages (int pages, int selected)
{
    pages = juce::jmax (1, pages);
    selected = juce::jlimit (0, pages - 1, selected);

    if (pages != numPages || selected != selectedPage)
    {
        numPages = pages;
        selectedPage = selected;
        repaint();
    }
}

void PageStrip::setPlayingPage (int newPage)
{
    if (newPage != playingPage)
    {
        playingPage = newPage;
        repaint();
    }
}

juce::Rectangle<float> PageStrip::tabBounds (int p) const
{
    const auto area = getLocalBounds().withTrimmedLeft (leftInset).toFloat();
    const float fit = numPages > 0 ? (area.getWidth() - 2.0f * (float) (numPages - 1)) / (float) numPages : 52.0f;
    const float tabW = juce::jlimit (24.0f, 52.0f, fit); // small tabs: the pages are a quiet aid, the modes and the view are the loud controls
    return { area.getX() + (tabW + 2.0f) * (float) p, area.getY() + 3.0f, tabW, area.getHeight() - 6.0f };
}

void PageStrip::paint (juce::Graphics& g)
{
    if (numPages <= 1)
        return;

    g.setFont (juce::FontOptions (11.5f));

    for (int p = 0; p < numPages; ++p)
    {
        const auto r = tabBounds (p);
        const bool sel = p == selectedPage;

        if (sel)
        {
            g.setColour (theme::panelRaised);
            g.fillRoundedRectangle (r, 4.0f);
        }

        g.setColour (sel ? theme::accent : theme::textDim);
        g.drawText (r.getWidth() >= kShortLabelWidth ? juce::String (p * 16 + 1) + "-" + juce::String (p * 16 + 16) : juce::String (p * 16 + 1), r, juce::Justification::centred);

        if (p == playingPage)
        {
            // The page that is sounding: a bar under the tab, whether or not it is the one being shown.
            g.setColour (juce::Colours::white);
            g.fillRoundedRectangle (r.getX() + 6.0f, r.getBottom() - 2.5f, r.getWidth() - 12.0f, 2.0f, 1.0f);
        }
    }
}

void PageStrip::mouseDown (const juce::MouseEvent& e)
{
    if (numPages <= 1)
        return;

    for (int p = 0; p < numPages; ++p)
        if (tabBounds (p).contains (e.position))
        {
            if (onPageSelected)
                onPageSelected (p);
            return;
        }
}

