#pragma once

// The small widgets of the two top rows of the editor: the page tabs, the part button, the diagnostic LEDs and the .mid handle.

#include "Theme.h"
#include "TopBarWidgets.h"

#include <functional>

/** Tabs "1-16", "17-32"... above the grid, one per page of 16 steps (hidden while the pattern has 16 steps).
    The selected page is what the grid shows; the page that is playing carries a bar so it can be followed
    without the view jumping. Holds only UI state: it never touches the Pattern. */
class PageStrip : public juce::Component
{
public:
    std::function<void (int)> onPageSelected;

    void setPages (int numPages, int selected);
    void setPlayingPage (int page); // -1 = none


    /** Width of one tab: they share the strip, from 52 px down to 24; under 44 px a tab shows only its first step ("17", not "17-32"). */
    float getTabWidth() const { return tabBounds (0).getWidth(); }
    static constexpr float kShortLabelWidth = 44.0f;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Pixels left of the first tab (aligns the strip with the grid cells). */
    int leftInset = 0;

private:
    juce::Rectangle<float> tabBounds (int page) const;

    int numPages = 1, selectedPage = 0, playingPage = -1;
};
/** A small round indicator with a caption. trigger() lights it up fully; every tick() it fades, so a one-off event
    stays visible for a few timer ticks. Painted by hand, no images. */
class ActivityLed : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    explicit ActivityLed (juce::String caption) : text (std::move (caption)) {}

    void trigger() noexcept { level = 1.0f; }
    void tick();
    float getLevel() const noexcept { return level; }

    void paint (juce::Graphics&) override;

private:
    juce::String text;
    float level = 0.0f;
    float shown = -1.0f; // level at the last repaint, to repaint only on change
};

/** Handle of the MIDI export: a click opens the export menu, a drag starts an external file drag (the.mid goes to
    the DAW's timeline). The widget is shared with Casal (common/TopBarWidgets.h); this gives it Trado's colours. */
class MidiExportHandle : public topbar::MidiHandle
{
public:
    MidiExportHandle() { setColours ({ trado::theme::panelRaised, trado::theme::accent, trado::theme::text, trado::theme::textDim }); }
};

/** Host sync and tempo: one toggle in row 1 (see common/TopBarWidgets.h, shared with Casal). Trado's colours. */
class SyncButton : public topbar::SyncButton
{
public:
    SyncButton() { setColours ({ trado::theme::panelRaised, trado::theme::accent, trado::theme::text, trado::theme::textDim }); }
};
