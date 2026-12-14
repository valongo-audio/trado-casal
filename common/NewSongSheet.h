#pragma once

// Trado and Casal share a dimmed editor with a New Song panel on top:
// title and hint, three numbered columns, and a footer with what will be created, "Start empty" and "Create song".
//
// `NewSongSheet` is the frame: it paints the dim, the panel, the step headers and the footer, owns the two buttons, and asks its product to lay out each
// column (`layoutColumn`). The widgets the columns are made of are here too (`ChipGrid`, `StructureList`, `IntensityBars`, `RadioCards`, `CheckRow`), all
// drawn with the product's palette (SongBarColours). The sheet decides nothing about music: the owner reads the choices and builds the song.
// Sizes are in logical pixels. Message thread only.
#include "SongBar.h"
#include "SongBarView.h"
#include "SongStructures.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>
#include <vector>

namespace trado::ui::newsong
{
inline juce::FontOptions font (float px, bool bold = false) { return juce::FontOptions (px, bold ? juce::Font::bold : juce::Font::plain); }

inline void drawText (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, float px, juce::Colour c, bool bold = false,
                      juce::Justification j = juce::Justification::centredLeft)
{
    g.setColour (c);
    g.setFont (font (px, bold));
    g.drawText (s, r, j, true);
}

/** A button of the sheet: a rounded cell, or the accent when `on`. */
inline void drawButton (juce::Graphics& g, const SongBarColours& c, juce::Rectangle<float> r, const juce::String& s, bool on, float px, bool hover = false)
{
    g.setColour (on ? c.accent : c.cell.brighter (hover ? 0.08f : 0.0f));
    g.fillRoundedRectangle (r, 5.0f);
    if (! on)
    {
        g.setColour (c.line());
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
    }
    drawText (g, s, r, px, on ? c.background : c.ink, on, juce::Justification::centred);
}

inline void drawCheckBox (juce::Graphics& g, const SongBarColours& c, juce::Rectangle<float> box, bool on)
{
    if (on)
    {
        g.setColour (c.accent);
        g.fillRoundedRectangle (box, 3.0f);
        juce::Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.23f, box.getCentreY());
        tick.lineTo (box.getX() + box.getWidth() * 0.43f, box.getBottom() - box.getHeight() * 0.27f);
        tick.lineTo (box.getRight() - box.getWidth() * 0.2f, box.getY() + box.getHeight() * 0.27f);
        g.setColour (c.background);
        g.strokePath (tick, juce::PathStrokeType (1.8f));
    }
    else
    {
        g.setColour (c.line().brighter (0.3f));
        g.drawRoundedRectangle (box.reduced (0.5f), 3.0f, 1.0f);
    }
}

/** A grid of buttons, one of them chosen (genre, feel, energy). */
class ChipGrid : public juce::Component
{
public:
    static constexpr int kRowHeight = 28, kGap = 4;

    std::function<void (int)> onChange;

    ChipGrid (const SongBarColours& colours, int columnCount, float textPx = 11.0f) : c (colours), columns (columnCount), px (textPx) {}

    void setItems (const std::vector<juce::String>& names)
    {
        items = names;
        selected = std::min (selected, (int) items.size() - 1);
        repaint();
    }
    void setSelected (int i) { selected = i; repaint(); }
    int getSelected() const noexcept { return selected; }
    int heightForRows() const noexcept { return rows() * kRowHeight; }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < (int) items.size(); ++i)
            drawButton (g, c, cellOf (i).toFloat(), items[(size_t) i], i == selected, px, i == hovered);
    }
    void mouseMove (const juce::MouseEvent& e) override { setHovered (indexAt (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int i = indexAt (e.getPosition()); i >= 0 && i != selected)
        {
            selected = i;
            repaint();
            if (onChange)
                onChange (i);
        }
    }

private:
    int rows() const noexcept { return ((int) items.size() + columns - 1) / std::max (1, columns); }
    juce::Rectangle<int> cellOf (int i) const
    {
        const int col = i % columns, row = i / columns;
        const int x0 = getWidth() * col / columns, x1 = getWidth() * (col + 1) / columns;
        return { x0 + (col > 0 ? kGap / 2 : 0), row * kRowHeight + 2, x1 - x0 - (col > 0 ? kGap / 2 : 0) - (col < columns - 1 ? kGap / 2 : 0), kRowHeight - kGap };
    }
    int indexAt (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) items.size(); ++i)
            if (cellOf (i).contains (p))
                return i;
        return -1;
    }
    void setHovered (int i)
    {
        if (i != hovered)
        {
            hovered = i;
            repaint();
        }
    }

    SongBarColours c;
    int columns = 3, selected = 0, hovered = -1;
    float px = 11.0f;
    std::vector<juce::String> items;
};

/** The paint of the little blocks of a template ("I V C V B C O"): one block per part, in the colour of its kind. */
inline void drawPartStrip (juce::Graphics& g, const SongBarColours& c, juce::Rectangle<float> strip, const songstructure::Structure& s)
{
    for (const auto& p : s.parts)
    {
        const float w = std::max (24.0f, (float) juce::String (p.label).length() * 9.0f + 13.0f);
        auto b = strip.removeFromLeft (w).withHeight (strip.getHeight());
        strip.removeFromLeft (3.0f);
        g.setColour (c.kind[(size_t) p.kind].withAlpha (0.88f));
        g.fillRoundedRectangle (b, 3.0f);
        drawText (g, p.label, b, 9.5f, c.background, true, juce::Justification::centred);
    }
}

/** The templates as cards: name and the strip of parts. One chosen. */
class StructureList : public juce::Component
{
public:
    static constexpr int kCardHeight = 53, kGap = 6;

    std::function<void (int)> onChange; // index into `indices`

    explicit StructureList (const SongBarColours& colours) : c (colours) {}

    /** `indices` = which of songstructure::all() are listed. */
    void setStructures (std::vector<int> indices)
    {
        shown = std::move (indices);
        selected = std::min (selected, (int) shown.size() - 1);
        repaint();
    }
    int getSelected() const noexcept { return selected; }
    int selectedStructure() const noexcept { return shown.empty() ? 0 : shown[(size_t) std::clamp (selected, 0, (int) shown.size() - 1)]; }
    void setSelected (int i) { selected = i; repaint(); }
    int heightForCards() const noexcept { return (int) shown.size() * (kCardHeight + kGap); }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < (int) shown.size(); ++i)
        {
            const auto r = cardOf (i).toFloat();
            const bool on = i == selected;
            g.setColour (on ? c.accent.withAlpha (0.17f) : c.cell.brighter (i == hovered ? 0.06f : 0.0f));
            g.fillRoundedRectangle (r, 5.0f);
            if (on)
            {
                g.setColour (c.accent);
                g.drawRoundedRectangle (r.reduced (0.7f), 5.0f, 1.4f);
            }
            auto inner = r.reduced (8.0f, 6.0f);
            const auto& s = songstructure::at (shown[(size_t) i]);
            drawText (g, s.name, inner.removeFromTop (17.0f), 12.0f, c.ink, true);
            inner.removeFromTop (3.0f);
            drawPartStrip (g, c, inner.removeFromTop (19.0f), s);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { setHovered (indexAt (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int i = indexAt (e.getPosition()); i >= 0 && i != selected)
        {
            selected = i;
            repaint();
            if (onChange)
                onChange (i);
        }
    }

private:
    juce::Rectangle<int> cardOf (int i) const { return { 0, i * (kCardHeight + kGap), getWidth(), kCardHeight }; }
    int indexAt (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) shown.size(); ++i)
            if (cardOf (i).contains (p))
                return i;
        return -1;
    }
    void setHovered (int i)
    {
        if (i != hovered)
        {
            hovered = i;
            repaint();
        }
    }

    SongBarColours c;
    std::vector<int> shown;
    int selected = 0, hovered = -1;
};

/** Trado's "intensity per part": one bar per part that can be dragged (the pad of the Drummer for that part). */
class IntensityBars : public juce::Component
{
public:
    std::function<void()> onChange;

    explicit IntensityBars (const SongBarColours& colours) : c (colours) {}

    void setParts (const songstructure::Structure& s)
    {
        labels.clear();
        values.clear();
        for (const auto& p : s.parts)
        {
            labels.push_back (p.label);
            values.push_back (p.intensity);
        }
        repaint();
    }
    const std::vector<float>& get() const noexcept { return values; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (c.cell);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
        if (values.empty())
            return;
        const auto bars = area();
        const float bw = bars.getWidth() / (float) values.size();
        for (int i = 0; i < (int) values.size(); ++i)
        {
            auto col = juce::Rectangle<float> (bars.getX() + bw * (float) i, bars.getY(), bw - 6.0f, bars.getHeight());
            auto labelRect = col.removeFromBottom (13.0f);
            const float h = col.getHeight() * values[(size_t) i];
            g.setColour (c.accent.withAlpha (0.35f + 0.6f * values[(size_t) i]));
            g.fillRoundedRectangle (col.removeFromBottom (h), 2.0f);
            drawText (g, labels[(size_t) i], labelRect, 9.0f, c.dim, true, juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override { setFrom (e.getPosition()); }
    void mouseDrag (const juce::MouseEvent& e) override { setFrom (e.getPosition()); }

private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (9.0f, 7.0f); }
    void setFrom (juce::Point<int> p)
    {
        if (values.empty())
            return;
        const auto bars = area();
        const int i = std::clamp ((int) ((float) (p.x - bars.getX()) / (bars.getWidth() / (float) values.size())), 0, (int) values.size() - 1);
        const float top = bars.getY(), bottom = bars.getBottom() - 13.0f;
        const float v = std::clamp (1.0f - ((float) p.y - top) / std::max (1.0f, bottom - top), 0.1f, 1.0f);
        const float stepped = std::round (v * 20.0f) / 20.0f; // 5 % steps
        if (stepped != values[(size_t) i])
        {
            values[(size_t) i] = stepped;
            repaint();
            if (onChange)
                onChange();
        }
    }

    SongBarColours c;
    std::vector<juce::String> labels;
    std::vector<float> values;
};

/** Trado's kits: a card with a radio dot, the name and a note on the right. One chosen. */
class RadioCards : public juce::Component
{
public:
    static constexpr int kCardHeight = 35, kGap = 4;

    std::function<void (int)> onChange;

    explicit RadioCards (const SongBarColours& colours) : c (colours) {}

    void setItems (std::vector<std::pair<juce::String, juce::String>> list)
    {
        items = std::move (list);
        selected = std::min (selected, (int) items.size() - 1);
        repaint();
    }
    void setSelected (int i) { selected = i; repaint(); }
    int getSelected() const noexcept { return selected; }
    int heightForCards() const noexcept { return (int) items.size() * (kCardHeight + kGap); }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < (int) items.size(); ++i)
        {
            const auto r = cardOf (i).toFloat();
            const bool on = i == selected;
            g.setColour (on ? c.accent.withAlpha (0.17f) : c.cell.brighter (i == hovered ? 0.06f : 0.0f));
            g.fillRoundedRectangle (r, 5.0f);
            if (on)
            {
                g.setColour (c.accent);
                g.drawRoundedRectangle (r.reduced (0.7f), 5.0f, 1.4f);
            }
            const auto dot = juce::Rectangle<float> (r.getX() + 9.0f, r.getCentreY() - 6.0f, 12.0f, 12.0f);
            g.setColour (on ? c.accent : c.line().brighter (0.4f));
            g.drawEllipse (dot, 1.4f);
            if (on)
                g.fillEllipse (dot.reduced (3.0f));
            auto t = r.withTrimmedLeft (31.0f);
            drawText (g, items[(size_t) i].first, t, 12.5f, c.ink, true);
            drawText (g, items[(size_t) i].second, t.withTrimmedRight (9.0f), 10.0f, c.dim, false, juce::Justification::centredRight);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { setHovered (indexAt (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int i = indexAt (e.getPosition()); i >= 0 && i != selected)
        {
            selected = i;
            repaint();
            if (onChange)
                onChange (i);
        }
    }

private:
    juce::Rectangle<int> cardOf (int i) const { return { 0, i * (kCardHeight + kGap), getWidth(), kCardHeight }; }
    int indexAt (juce::Point<int> p) const
    {
        for (int i = 0; i < (int) items.size(); ++i)
            if (cardOf (i).contains (p))
                return i;
        return -1;
    }
    void setHovered (int i)
    {
        if (i != hovered)
        {
            hovered = i;
            repaint();
        }
    }

    SongBarColours c;
    std::vector<std::pair<juce::String, juce::String>> items;
    int selected = 0, hovered = -1;
};

/** A check box with its text ("Also make the drum song in Trado (same parts)"). */
class CheckRow : public juce::Component
{
public:
    std::function<void (bool)> onToggle;

    CheckRow (const SongBarColours& colours, const juce::String& label) : c (colours), text (label) {}

    bool isOn() const noexcept { return on; }
    void setOn (bool v) { on = v; repaint(); }
    /** Room kept on the right for something the owner puts there (a menu button). */
    void reserveRight (int px) { right = px; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        drawCheckBox (g, c, { r.getX(), r.getCentreY() - 7.0f, 14.0f, 14.0f }, on);
        drawText (g, text, r.withTrimmedLeft (22.0f).withTrimmedRight ((float) right), 10.5f, c.ink);
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        on = ! on;
        repaint();
        if (onToggle)
            onToggle (on);
    }

private:
    SongBarColours c;
    juce::String text;
    bool on = false;
    int right = 0;
};

/** A button with its own paint, for "Start empty" and "Create song" and any button of the columns. */
class SheetButton : public juce::Button
{
public:
    SheetButton (const SongBarColours& colours, const juce::String& label, bool primaryButton, float textPx = 12.0f)
        : juce::Button (label), c (colours), primary (primaryButton), px (textPx), text (label)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void setText (const juce::String& s) { text = s; repaint(); }

protected:
    void paintButton (juce::Graphics& g, bool over, bool) override { drawButton (g, c, getLocalBounds().toFloat(), text, primary, px, over); }

private:
    SongBarColours c;
    bool primary;
    float px;
    juce::String text;
};

/** The frame of the sheet. A product derives from it, makes its columns and lays them out in `layoutColumn`. */
class NewSongSheet : public juce::Component
{
public:
    std::function<void()> onStartEmpty, onCreate, onClose;

    NewSongSheet (const SongBarColours& colours, int panelWidth)
        : c (colours), width (panelWidth), startEmpty (colours, "Start empty", false, 12.0f), create (colours, "Create song", true, 13.0f)
    {
        setWantsKeyboardFocus (true);
        addAndMakeVisible (startEmpty);
        addAndMakeVisible (create);
        startEmpty.onClick = [this] { if (onStartEmpty) onStartEmpty(); };
        create.onClick = [this] { if (onCreate) onCreate(); };
    }

    void setStep (int column, const juce::String& title, const juce::String& hint)
    {
        stepTitle[(size_t) column] = title;
        stepHint[(size_t) column] = hint;
    }
    void setHint (const juce::String& s) { hint = s; repaint(); }
    void setSummary (const juce::String& s) { summary = s; repaint(); }

    /** The panel and the content area of a column (below its header) for a given size of the sheet: also what the snapshot draws. */
    juce::Rectangle<int> panelRect() const
    {
        const int w = std::min (width, getWidth() - 24);
        const int margin = getHeight() > 560 ? 45 : 12;
        return juce::Rectangle<int> ((getWidth() - w) / 2, margin, w, getHeight() - 2 * margin);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.68f));
        const auto panel = panelRect().toFloat();
        g.setColour (c.panel);
        g.fillRoundedRectangle (panel, 9.0f);
        g.setColour (c.line().brighter (0.2f));
        g.drawRoundedRectangle (panel.reduced (0.5f), 9.0f, 1.0f);

        auto in = panel.reduced (22.0f, 17.0f);
        auto titleRow = in.removeFromTop (35.0f);
        drawText (g, "New song", titleRow, 22.0f, c.ink, true);
        drawText (g, hint, titleRow, 11.5f, c.dim, false, juce::Justification::centredRight);

        for (int i = 0; i < 3; ++i)
        {
            auto r = columnRect (i).toFloat().removeFromTop ((float) kHeader);
            auto titleLine = r.removeFromTop (27.0f);
            auto badge = titleLine.removeFromLeft (22.0f).withSizeKeepingCentre (20.0f, 20.0f);
            g.setColour (c.accent);
            g.fillEllipse (badge);
            drawText (g, juce::String (i + 1), badge, 12.0f, c.background, true, juce::Justification::centred);
            titleLine.removeFromLeft (6.0f);
            drawText (g, stepTitle[(size_t) i], titleLine, 15.0f, c.ink, true);
            drawText (g, stepHint[(size_t) i], r.removeFromTop (17.0f), 10.0f, c.dim);
        }
        drawText (g, summary, footerRect().toFloat().withTrimmedRight (310.0f), 11.0f, c.dim);
    }

    void resized() override
    {
        auto f = footerRect();
        create.setBounds (f.removeFromRight (150).reduced (0, 4));
        f.removeFromRight (8);
        startEmpty.setBounds (f.removeFromRight (110).reduced (0, 4));
        for (int i = 0; i < 3; ++i)
            layoutColumn (i, columnRect (i).withTrimmedTop (kHeader));
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (onClose)
                onClose();
            return true;
        }
        if (key == juce::KeyPress::returnKey)
        {
            if (onCreate)
                onCreate();
            return true;
        }
        return true; // the sheet is modal: the editor under it gets no keys
    }

    // The sheet swallows the mouse: nothing under the dim reacts.
    void mouseDown (const juce::MouseEvent&) override {}
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}

protected:
    static constexpr int kHeader = 27 + 17 + 7;

    /** `content` is the area of the column under its numbered header. */
    virtual void layoutColumn (int column, juce::Rectangle<int> content) = 0;

    SongBarColours c;

private:
    juce::Rectangle<int> bodyRect() const
    {
        auto in = panelRect().reduced (22, 17);
        in.removeFromTop (35 + 10);
        return in;
    }
    juce::Rectangle<int> footerRect() const
    {
        auto in = panelRect().reduced (22, 17);
        return in.removeFromBottom (40);
    }
    juce::Rectangle<int> columnRect (int i) const
    {
        auto body = bodyRect();
        body.removeFromBottom (40 + 8);
        const int gap = 18, w = (body.getWidth() - 2 * gap) / 3;
        return { body.getX() + i * (w + gap), body.getY(), w, body.getHeight() };
    }

    int width;
    SheetButton startEmpty, create;
    std::array<juce::String, 3> stepTitle, stepHint;
    juce::String hint = "Three choices, then it plays. Everything can be changed afterwards.", summary;
};

/** A small label above a group of buttons ("GENRE"): 10 px bold, dim. */
class SectionLabel : public juce::Component
{
public:
    SectionLabel (const SongBarColours& colours, const juce::String& label) : c (colours), text (label) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override { drawText (g, text, getLocalBounds().toFloat(), 10.0f, c.dim, true); }

private:
    SongBarColours c;
    juce::String text;
};

/** Shows the song tempo without changing the host tempo. */
class TempoPill : public juce::Component
{
public:
    TempoPill (const SongBarColours& colours, int bpm)
        : c (colours), text (bpm > 0 ? juce::String (bpm) + juce::String::fromUTF8 (" BPM \xc2\xb7 host") : juce::String::fromUTF8 ("BPM \xc2\xb7 host"))
    {
        setInterceptsMouseClicks (false, false);
    }
    void paint (juce::Graphics& g) override { drawButton (g, c, getLocalBounds().toFloat(), text, false, 11.0f); }

private:
    SongBarColours c;
    juce::String text;
};
} // namespace trado::ui::newsong
