#pragma once

// The two small widgets of the top bar that Trado and Casal share, so that both look and behave the same: the handle of the MIDI
// export (a click opens the export, a drag starts an external file drag, so the .mid goes to the DAW's timeline) and the host Sync with the
// host's tempo. Painted by hand. Each product gives its own colours; nothing here knows either theme. Message thread only.
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace topbar
{
struct Colours
{
    juce::Colour raised; // fill of the widgets
    juce::Colour accent; // the Sync dot when it is on
    juce::Colour text;
    juce::Colour dim;
};

/** Split pill of the MIDI export: [ :: Part | :: Song | v ] (collapses to [ :: .mid | v ] when narrow).
    - Drag Part / Song: starts an external .mid file drag to the DAW.
    - Click Part / Song: opens the direct Save dialog for that .mid.
    - Click v: opens the contextual export menu. */
class MidiHandle : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    std::function<void()> onClickPart;
    std::function<void()> onDragPart;
    std::function<void()> onClickSong;
    std::function<void()> onDragSong;
    std::function<void()> onMenu;

    void setColours (const Colours& c) { colours = c; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.0f, 2.0f);
        if (r.isEmpty())
            return;

        const auto segs = segments (r);

        // Clip to the rounded pill so per-segment hover fills respect the outer corners.
        juce::Path pill;
        pill.addRoundedRectangle (r, 5.0f);
        g.setColour (colours.raised);
        g.fillPath (pill);

        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (pill);

            const auto highlight = colours.raised.brighter (0.14f);
            if (hovered == Segment::part && ! segs.part.isEmpty())
            {
                g.setColour (highlight);
                g.fillRect (segs.part);
            }
            else if (hovered == Segment::song && ! segs.song.isEmpty())
            {
                g.setColour (highlight);
                g.fillRect (segs.song);
            }
            else if (hovered == Segment::menu && ! segs.menu.isEmpty())
            {
                g.setColour (highlight);
                g.fillRect (segs.menu);
            }
        }

        // Subtle vertical dividers between segments.
        const auto divider = colours.dim.withAlpha (0.28f);
        g.setColour (divider);
        if (! segs.song.isEmpty())
            g.drawVerticalLine (juce::roundToInt (segs.song.getX()), r.getY() + 4.0f, r.getBottom() - 4.0f);
        if (! segs.menu.isEmpty())
            g.drawVerticalLine (juce::roundToInt (segs.menu.getX()), r.getY() + 4.0f, r.getBottom() - 4.0f);

        auto drawGripAndLabel = [&] (juce::Rectangle<float> box, const juce::String& label, bool isHovered)
        {
            const float gripX = box.getX() + 6.5f;
            const float gripY = box.getCentreY() - 5.5f;
            g.setColour (isHovered ? colours.text.withAlpha (0.75f) : colours.dim);
            for (int col = 0; col < 2; ++col)
                for (int row = 0; row < 3; ++row)
                    g.fillEllipse (gripX + (float) col * 4.0f, gripY + (float) row * 4.5f, 2.2f, 2.2f);

            g.setColour (colours.text);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText (label, box.withTrimmedLeft (17.0f).withTrimmedRight (2.0f), juce::Justification::centredLeft, false);
        };

        if (segs.split)
        {
            drawGripAndLabel (segs.part, "Part", hovered == Segment::part);
            drawGripAndLabel (segs.song, "Song", hovered == Segment::song);
        }
        else if (! segs.part.isEmpty())
        {
            drawGripAndLabel (segs.part, ".mid", hovered == Segment::part);
        }

        // Down chevron in the menu segment.
        if (! segs.menu.isEmpty())
        {
            const float cx = segs.menu.getCentreX();
            const float cy = segs.menu.getCentreY() + 0.5f;
            juce::Path arrow;
            arrow.addTriangle (cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy + 2.8f);
            g.setColour (hovered == Segment::menu ? colours.text : colours.dim);
            g.fillPath (arrow);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto s = segmentAt (e.position);
        if (s != hovered)
        {
            hovered = s;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hovered != Segment::none)
        {
            hovered = Segment::none;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = segmentAt (e.position);
        dragged = false;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged || e.getDistanceFromDragStart() <= 6)
            return;

        if (pressed == Segment::part && onDragPart)
        {
            dragged = true;
            onDragPart();
        }
        else if (pressed == Segment::song && onDragSong)
        {
            dragged = true;
            onDragSong();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto released = segmentAt (e.position);
        const auto target = pressed;
        pressed = Segment::none;

        if (dragged || released != target)
            return;

        if (target == Segment::part && onClickPart)
            onClickPart();
        else if (target == Segment::song && onClickSong)
            onClickSong();
        else if (target == Segment::menu && onMenu)
            onMenu();
    }

private:
    enum class Segment { none, part, song, menu };

    struct Segments
    {
        bool split = false;
        juce::Rectangle<float> part, song, menu;
    };

    static Segments segments (juce::Rectangle<float> r)
    {
        Segments s;
        s.split = r.getWidth() >= 116.0f;
        const float menuW = s.split ? 22.0f : 20.0f;
        s.menu = r.removeFromRight (menuW);
        if (s.split)
        {
            const float partW = std::floor (r.getWidth() * 0.48f);
            s.part = r.removeFromLeft (partW);
            s.song = r;
        }
        else
        {
            s.part = r;
        }
        return s;
    }

    Segment segmentAt (juce::Point<float> p) const
    {
        const auto r = getLocalBounds().toFloat().reduced (0.0f, 2.0f);
        if (! r.contains (p))
            return Segment::none;
        const auto s = segments (r);
        if (s.menu.contains (p))
            return Segment::menu;
        if (! s.song.isEmpty() && s.song.contains (p))
            return Segment::song;
        if (s.part.contains (p))
            return Segment::part;
        return Segment::none;
    }

    Colours colours;
    Segment hovered = Segment::none;
    Segment pressed = Segment::none;
    bool dragged = false;
};

/** Host sync and tempo: one toggle. On (accent dot), the sequencer plays while the host plays; off (grey dot, dimmed text), it stays
    silent on the host's Play so the recorded MIDI plays alone. Beside it, the host's tempo: "---" until the host has given one, dimmed while
    the host is not calling the plugin (Studio Pro stops calling a FX with the transport stopped). */
class SyncButton : public juce::Button
{
public:
    SyncButton() : juce::Button ("Sync") { setClickingTogglesState (true); }

    static constexpr int kWidth = 104;

    void setColours (const Colours& c) { colours = c; repaint(); }

    /** bpm <= 0 = not known yet; live = the host called the plugin recently. Repaints only on a change. */
    void setTempo (double bpm, bool live)
    {
        const auto t = bpm > 0.0 ? juce::String (bpm, 1) : juce::String ("---");

        if (t != tempoText || live != tempoLive)
        {
            tempoText = t;
            tempoLive = live;
            repaint();
        }
    }

    void paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown) override
    {
        auto r = getLocalBounds().toFloat();
        auto fill = isMouseOver ? colours.raised.brighter (0.15f) : colours.raised;

        if (isButtonDown)
            fill = fill.brighter (0.1f);

        g.setColour (fill);
        g.fillRoundedRectangle (r.reduced (0.0f, 1.0f), 5.0f);

        const bool on = getToggleState();
        auto content = r.reduced (9.0f, 0.0f);
        const auto dot = content.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (on ? colours.accent : colours.dim.withAlpha (0.6f));
        g.fillEllipse (dot);

        content.removeFromLeft (6.0f);
        g.setFont (juce::FontOptions (13.0f));
        g.setColour (on ? colours.text : colours.dim);
        g.drawText ("Sync", content.removeFromLeft (32.0f), juce::Justification::centredLeft);

        g.setColour (tempoLive ? colours.text : colours.dim);
        g.drawText (tempoText, content, juce::Justification::centredRight);
    }

private:
    Colours colours;
    juce::String tempoText { "---" };
    bool tempoLive = false;
};
} // namespace topbar
