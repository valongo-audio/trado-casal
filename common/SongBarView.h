#pragma once

// The song bar that Trado and Casal share.
// A rounded strip with, from left to right: a label column ("SONG", and in Casal the track this instance plays as a pill; in Trado an optional
// Link badge), one block per part in song order (SongBar.h: width = bars, with a readable floor), a dashed "+ Part" and the expand button.
// Each block: a strip on top in the colour of its kind, the name and its bars, a second line (Casal: the chords; Trado: the density of the steps)
// and a third (the style). States: selected = solid outline, playing = triangle and progress line, waiting = dashed outline and a "next" tag.
//
// The owner supplies the data and the palette (each product has its own: SongBarColours) and decides what the callbacks do: a click on a block
// chooses the part, "+ Part" opens the owner's menu (the view only says where, `addBounds()`), the expand button and the track pill call back.
// When the blocks do not fit at their floor the strip scrolls with the wheel; choosing a part scrolls it into view. Message thread only.
#include "SongBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <vector>

namespace trado::ui
{
/** The colours of the bar. `kind` is indexed by songbar::Kind (neutral, verse, chorus, other). */
struct SongBarColours
{
    juce::Colour background, panel, cell, ink, dim, accent, second;
    std::array<juce::Colour, songbar::kKindCount> kind;
    juce::Colour line() const { return cell.brighter (0.05f); }
};

/** One part as the bar shows it. `chords` (Casal) wins over `density` (Trado: 0..1 per step, drawn as thin columns); `style` is the third line. */
struct SongBarPart
{
    juce::String name;
    int bars = 1;
    songbar::Kind kind = songbar::Kind::verse;
    juce::String chords, style;
    std::vector<float> density;
    int naturalBars = 0; // the pattern's own length in whole bars: `bars` over it, when it divides exactly, is the "x4" of the card; 0 = unknown
    juce::String keyBadge; // Casal E61.13: non-empty when this part modulates away from the song's base key (e.g. "D minor")
};

/** Shared horizontal scrollbar geometry, painting and drag maths for SongBarView, Trado SongView and Casal SongView. */
struct HScrollBar
{
    static constexpr float kHeight = 6.5f;
    static constexpr float kMinThumb = 28.0f;

    static float maxScroll (float contentW, float viewW) noexcept
    {
        return juce::jmax (0.0f, contentW - viewW);
    }

    static juce::Rectangle<float> thumbRect (juce::Rectangle<float> track, float contentW, float viewW, float scroll) noexcept
    {
        if (contentW <= viewW || track.getWidth() <= 0.0f)
            return {};
        const float maxS = maxScroll (contentW, viewW);
        const float thumbW = juce::jlimit (juce::jmin (kMinThumb, track.getWidth()), track.getWidth(), track.getWidth() * (viewW / contentW));
        const float travel = juce::jmax (0.0f, track.getWidth() - thumbW);
        const float frac = maxS > 0.0f ? juce::jlimit (0.0f, 1.0f, scroll / maxS) : 0.0f;
        return { track.getX() + frac * travel, track.getY(), thumbW, track.getHeight() };
    }

    /** New scroll value when the thumb's left edge is dragged to `thumbLeftX` (in component coordinates). */
    static float scrollForThumbX (juce::Rectangle<float> track, float contentW, float viewW, float thumbLeftX) noexcept
    {
        const float maxS = maxScroll (contentW, viewW);
        if (maxS <= 0.0f)
            return 0.0f;
        const float thumbW = juce::jlimit (juce::jmin (kMinThumb, track.getWidth()), track.getWidth(), track.getWidth() * (viewW / contentW));
        const float travel = juce::jmax (1.0f, track.getWidth() - thumbW);
        const float frac = juce::jlimit (0.0f, 1.0f, (thumbLeftX - track.getX()) / travel);
        return frac * maxS;
    }

    static void paint (juce::Graphics& g, juce::Rectangle<float> track, float contentW, float viewW, float scroll,
                       juce::Colour trackColour, juce::Colour thumbColour, bool hovered, bool dragging, juce::Colour accent)
    {
        if (contentW <= viewW || track.isEmpty())
            return;
        const float radius = track.getHeight() * 0.5f;
        g.setColour (trackColour);
        g.fillRoundedRectangle (track, radius);
        const auto thumb = thumbRect (track, contentW, viewW, scroll);
        g.setColour (dragging ? accent : hovered ? thumbColour.brighter (0.28f) : thumbColour);
        g.fillRoundedRectangle (thumb, radius);
    }
};

class SongBarView : public juce::Component,
                    public juce::TooltipClient
{
public:
    static constexpr int kHeightCompact = 73; // Casal's bar (two lines under the name: chords, style)
    static constexpr int kHeightTall = 95;    // Trado's bar (the density columns need room)

    std::function<void (int)> onSelect, onRename, onContext; // a part: click, double click, right click
    std::function<void (int, int)> onMove;                    // a part dragged to another place: from, to (indices in song order)
    std::function<void()> onAdd, onExpand, onTrack;           // "+ Part", the expand button, the track pill

    SongBarView() { setRepaintsOnMouseActivity (false); }

    void setColours (const SongBarColours& c)
    {
        colours = c;
        repaint();
    }

    /** The parts in song order. Keeps the chosen one in view. */
    void setParts (std::vector<SongBarPart> newParts)
    {
        parts = std::move (newParts);
        relayout();
        revealSelected();
        repaint();
    }

    void setStatus (const songbar::Status& s)
    {
        if (s == status)
            return;
        const bool moved = s.selected != status.selected;
        status = s;
        if (moved)
            revealSelected();
        repaint();
    }

    const std::vector<SongBarPart>& getParts() const noexcept { return parts; }
    const SongBarColours& getColours() const noexcept { return colours; }

    /** The word over the label column ("SONG"). */
    void setLabel (const juce::String& text)
    {
        label = text;
        repaint();
    }

    /** Casal: the track this instance plays, a pill with `name` and a line `subtitle` under it. An empty name hides the pill and narrows the column. */
    void setTrack (const juce::String& name, const juce::String& subtitle, juce::Colour dot)
    {
        if (name == trackName && subtitle == trackSubtitle && dot == trackDot) // Casal calls this ten times a second
            return;
        trackName = name;
        trackSubtitle = subtitle;
        trackDot = dot;
        relayout();
        repaint();
    }

    /** Trado: a small badge at the foot of the label column ("Link · 2"); empty hides it. */
    void setBadge (const juce::String& text)
    {
        if (text == badge)
            return;
        badge = text;
        repaint();
    }

    /** The smallest width of a block (Casal 60, Trado 75). */
    void setMinBlockWidth (float w)
    {
        minWidth = w;
        relayout();
        repaint();
    }

    /** The "+ Part" button, in this component's coordinates (the owner anchors its menu there). */
    juce::Rectangle<int> addBounds() const { return plusRect().toNearestInt(); }

    /** The track pill (Casal), in this component's coordinates (the owner anchors its menu there). */
    juce::Rectangle<int> trackBounds() const { return trackRect().toNearestInt(); }

    /** Where block `index` is drawn now, in this component's coordinates (scroll included); empty if there is none. */
    juce::Rectangle<float> blockBounds (int index) const
    {
        if (index < 0 || index >= (int) layout.slots.size())
            return {};
        const auto& s = layout.slots[(size_t) index];
        const auto area = blocksArea();
        return { area.getX() + s.x - scroll, area.getY(), s.width, area.getHeight() };
    }

    int numParts() const noexcept { return (int) parts.size(); }
    bool overflows() const noexcept { return layout.overflows; }

    /** The expand gesture of Reza's KIT (V96): two diagonal arrows; outwards to expand, inwards to collapse. Also used by the expanded view. */
    static void paintExpandIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool collapse)
    {
        auto b = r.withSizeKeepingCentre (13.0f, 13.0f);
        juce::Path a;
        const auto tl = b.getTopLeft(), br = b.getBottomRight(), mid = b.getCentre();
        if (! collapse)
        {
            a.startNewSubPath (tl.translated (2.0f, 2.0f));
            a.lineTo (br.translated (-2.0f, -2.0f));
        }
        else
        {
            a.startNewSubPath (tl);
            a.lineTo (mid.translated (-2.0f, -2.0f));
            a.startNewSubPath (br);
            a.lineTo (mid.translated (2.0f, 2.0f));
        }
        g.setColour (c);
        g.strokePath (a, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        auto head = [&] (juce::Point<float> tip, float sx, float sy)
        {
            juce::Path h;
            h.startNewSubPath (tip.translated (sx * 5.5f, 0.0f));
            h.lineTo (tip);
            h.lineTo (tip.translated (0.0f, sy * 5.5f));
            g.strokePath (h, juce::PathStrokeType (1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        };
        if (! collapse)
        {
            head (tl, 1.0f, 1.0f);
            head (br, -1.0f, -1.0f);
        }
        else
        {
            head (mid.translated (-1.5f, -1.5f), -1.0f, -1.0f);
            head (mid.translated (1.5f, 1.5f), 1.0f, 1.0f);
        }
    }

    /** One block of the bar (the expanded view reuses it for its column heads). `flags` are songbar::Flag bits; `progress` 0..1 of the playing part. */
    static void paintBlock (juce::Graphics& g, const SongBarColours& c, juce::Rectangle<float> r, const SongBarPart& part, int flags, float progress,
                            bool hovered)
    {
        const auto kindColour = c.kind[(size_t) part.kind];
        g.setColour (hovered ? c.cell.brighter (0.08f) : c.cell);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (kindColour);
        g.fillRoundedRectangle (r.withHeight (3.5f), 1.5f);

        const bool playing = (flags & songbar::kPlaying) != 0;
        const bool narrow = songbar::isNarrow (r.getWidth());
        auto in = r.reduced (7.0f, 5.0f).withTrimmedTop (3.0f);
        auto top = in.removeFromTop (16.0f);
        if (playing)
        {
            juce::Path tri;
            tri.addTriangle (top.getX(), top.getCentreY() - 4.5f, top.getX(), top.getCentreY() + 4.5f, top.getX() + 7.5f, top.getCentreY());
            g.setColour (c.accent);
            g.fillPath (tri);
            top.removeFromLeft (12.0f);
        }

        const juce::String barsText = narrow ? juce::String (part.bars) : juce::String (songbar::barsLabel (part.bars));
        // The bars on the right only when the name and they fit side by side; a short block gives all its width to the name (the tooltip has the rest).
        // When the part modulates (keyBadge non-empty, Casal E61.13), place a solid mint pill right after the name whenever there is room.
        const float nameSize = narrow ? 11.0f : 13.0f;
        const float barsWidth = textWidth (barsText, 10.0f, false) + 6.0f;
        const float nameW = textWidth (part.name, nameSize, true);
        const bool wantBadge = ! narrow && part.keyBadge.isNotEmpty();
        const float badgeW = wantBadge ? textWidth (part.keyBadge, 9.5f, true) + 14.0f : 0.0f;
        const float badgeGap = wantBadge ? 7.0f : 0.0f;
        const bool showBadge = wantBadge && (badgeW + 34.0f <= top.getWidth());
        const bool both = showBadge
            ? (std::min (nameW, std::max (42.0f, top.getWidth() - barsWidth - badgeW - badgeGap)) + badgeGap + badgeW + barsWidth <= top.getWidth() + 0.5f)
            : (nameW + barsWidth <= top.getWidth());
        auto nameArea = both ? top.withTrimmedRight (barsWidth) : top;
        if (showBadge)
        {
            const float maxNameW = std::max (24.0f, nameArea.getWidth() - badgeW - badgeGap);
            const float drawnNameW = std::min (nameW + 2.0f, maxNameW);
            drawText (g, part.name, nameArea.withWidth (drawnNameW), nameSize, c.ink, true, juce::Justification::centredLeft);
            const juce::Rectangle<float> pill (nameArea.getX() + drawnNameW + badgeGap, top.getCentreY() - 7.0f, badgeW, 14.0f);
            g.setColour (c.second);
            g.fillRoundedRectangle (pill, 7.0f);
            drawText (g, part.keyBadge, pill, 9.5f, c.background, true, juce::Justification::centred);
        }
        else
        {
            drawText (g, part.name, nameArea, nameSize, c.ink, true, juce::Justification::centredLeft);
        }
        if (both)
            drawText (g, barsText, top, 10.0f, c.dim, false, juce::Justification::centredRight);

        auto second = in.removeFromTop (15.0f);
        if (part.chords.isNotEmpty())
            drawText (g, part.chords, second, 11.0f, c.second, false, juce::Justification::centredLeft);
        else if (! part.density.empty())
        {
            const float n = (float) part.density.size();
            const float cw = juce::jmin (5.0f, (second.getWidth() - 2.0f) / n);
            g.setColour (kindColour.withAlpha (0.85f));
            for (size_t s = 0; s < part.density.size(); ++s)
            {
                const float h = juce::jlimit (0.0f, 1.0f, part.density[s]) * second.getHeight();
                g.fillRect (second.getX() + (float) s * cw, second.getBottom() - h, cw - 1.0f, h);
            }
        }
        if (part.style.isNotEmpty()) // the line is kept in a narrow block too (not drawn), so the "x4" sits at the same height in every block
        {
            auto line = in.removeFromTop (13.0f);
            if (! narrow)
                drawText (g, part.style, line, 9.5f, c.dim, false, juce::Justification::centredLeft);
        }

        // The repeats: "x4" at the foot, above the progress line, and the pattern's own length beside it when it fits.
        if (const int times = songbar::repeatsOf (part.bars, part.naturalBars); times >= 2)
        {
            const juce::String label = juce::String::fromUTF8 (songbar::repeatLabel (times).c_str());
            const juce::Rectangle<float> chip (in.getX(), in.getY(), textWidth (label, 10.5f, true) + 12.0f, 14.0f);
            if (chip.getBottom() <= r.getBottom() - 6.0f)
            {
                g.setColour (playing || (flags & songbar::kSelected) != 0 ? c.accent.withAlpha (0.22f) : c.line());
                g.fillRoundedRectangle (chip, 4.0f);
                drawText (g, label, chip, 10.5f, (flags & songbar::kSelected) != 0 ? c.accent : c.ink, true, juce::Justification::centred);
                const juce::String loop = juce::String (songbar::loopLabel (part.naturalBars));
                const float room = in.getRight() - chip.getRight() - 5.0f;
                if (room >= textWidth (loop, 9.5f, false) + 2.0f)
                    drawText (g, loop, { chip.getRight() + 5.0f, chip.getY(), room, chip.getHeight() }, 9.5f, c.dim, false, juce::Justification::centredLeft);
            }
        }

        if (playing)
        {
            auto bar = r.reduced (5.0f, 0.0f).removeFromBottom (4.0f).withTrimmedBottom (1.5f);
            g.setColour (c.line());
            g.fillRoundedRectangle (bar, 1.0f);
            g.setColour (c.accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)), 1.0f);
        }
        if ((flags & songbar::kSelected) != 0)
        {
            g.setColour (c.accent);
            g.drawRoundedRectangle (r, 5.0f, 1.5f);
        }
        if ((flags & songbar::kWaiting) != 0)
        {
            drawDashed (g, r.expanded (1.0f), c.accent.withAlpha (0.9f), 5.0f, 1.25f);
            const juce::Rectangle<float> tag (r.getRight() - 39.0f, r.getY() - 7.0f, 33.0f, 13.0f);
            g.setColour (c.accent);
            g.fillRoundedRectangle (tag, 3.0f);
            drawText (g, "next", tag, 9.0f, c.background, true, juce::Justification::centred);
        }
    }

    static float textWidth (const juce::String& s, float px, bool bold)
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (juce::FontOptions (px, bold ? juce::Font::bold : juce::Font::plain), s, 0.0f, 0.0f);
        return glyphs.getBoundingBox (0, -1, true).getWidth();
    }

    static void drawDashed (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float corner, float width)
    {
        juce::Path outline, dashes;
        outline.addRoundedRectangle (r, corner);
        const float pattern[] = { 5.0f, 3.5f };
        juce::PathStrokeType (width).createDashedStroke (dashes, outline, pattern, 2);
        g.setColour (colour);
        g.fillPath (dashes);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = colours;
        const auto area = getLocalBounds().toFloat();
        g.setColour (c.panel);
        g.fillRoundedRectangle (area, 6.0f);

        const auto lab = labelRect();
        auto col = lab;
        drawText (g, label, col.removeFromTop (15.0f), 10.0f, c.dim, true, juce::Justification::centredLeft);
        if (trackName.isNotEmpty())
        {
            const auto pill = trackRect();
            const bool over = hit.what == Hit::track;
            g.setColour (c.accent.withAlpha (over ? 0.28f : 0.18f));
            g.fillRoundedRectangle (pill, 4.5f);
            g.setColour (c.accent);
            g.drawRoundedRectangle (pill, 4.5f, 1.0f);
            g.setColour (trackDot);
            g.fillEllipse (pill.getX() + 7.0f, pill.getCentreY() - 3.5f, 7.0f, 7.0f);
            drawText (g, trackName + juce::String::fromUTF8 ("  \xe2\x96\xbe"), pill.withTrimmedLeft (19.0f), 11.5f, c.ink, true, juce::Justification::centredLeft);
            drawText (g, trackSubtitle, { lab.getX(), pill.getBottom() + 1.0f, lab.getWidth(), 17.0f }, 9.5f, c.dim, false, juce::Justification::centredLeft);
        }
        if (badge.isNotEmpty())
        {
            const auto b = badgeRect();
            g.setColour (c.cell);
            g.fillRoundedRectangle (b, 4.0f);
            drawText (g, badge, b, 9.5f, c.second, true, juce::Justification::centred);
        }

        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (blocksArea().expanded (1.0f, (float) kInsetY).toNearestInt());
            for (int i = 0; i < (int) parts.size(); ++i)
            {
                const auto r = blockBounds (i);
                if (r.getRight() < blocksArea().getX() - 2.0f || r.getX() > blocksArea().getRight() + 2.0f)
                    continue;
                paintBlock (g, c, r, parts[(size_t) i], songbar::flagsOf (status, i), status.progress, hit.what == Hit::block && hit.index == i);
            }
            if (dragging && dragTarget >= 0 && dragTarget != down.index)
            {
                const auto r = blockBounds (dragTarget);
                const float x = dragTarget < down.index ? r.getX() - kGap * 0.5f : r.getRight() + kGap * 0.5f; // the dragged part lands on this side
                g.setColour (c.accent);
                g.fillRoundedRectangle (x - 1.5f, r.getY() + 2.0f, 3.0f, r.getHeight() - 4.0f, 1.5f);
            }
        }

        if (layout.overflows)
            HScrollBar::paint (g, scrollBarRect(), layout.contentWidth, blocksArea().getWidth(), scroll,
                               c.background.withAlpha (0.65f), c.dim.withAlpha (0.6f), hit.what == Hit::scrollBar, scrollingThumb, c.accent);

        const auto plus = plusRect();
        drawDashed (g, plus, c.dim.withAlpha (hit.what == Hit::plus ? 1.0f : 0.8f), 5.0f, 1.25f);
        drawText (g, "+  Part", plus, 13.0f, c.ink, true, juce::Justification::centred);

        const auto ex = expandRect();
        g.setColour (hit.what == Hit::expand ? c.cell.brighter (0.1f) : c.cell);
        g.fillRoundedRectangle (ex, 4.5f);
        g.setColour (c.line().brighter (0.2f));
        g.drawRoundedRectangle (ex, 4.5f, 0.75f);
        paintExpandIcon (g, ex, c.ink, false);
    }

    void resized() override
    {
        relayout();
        revealSelected();
    }

    void mouseMove (const juce::MouseEvent& e) override { setHit (hitAt (e.position)); }
    void mouseExit (const juce::MouseEvent&) override { setHit ({}); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        down = hitAt (e.position);
        dragging = false;
        scrollingThumb = false;
        dragTarget = -1;
        if (! e.mods.isPopupMenu() && down.what == Hit::scrollBar && layout.overflows)
        {
            const auto track = scrollBarRect();
            const auto thumb = HScrollBar::thumbRect (track, layout.contentWidth, blocksArea().getWidth(), scroll);
            scrollingThumb = true;
            if (thumb.contains (e.position))
            {
                scrollGrabOffset = e.position.x - thumb.getX();
            }
            else
            {
                scrollGrabOffset = thumb.getWidth() * 0.5f;
                setScroll (HScrollBar::scrollForThumbX (track, layout.contentWidth, blocksArea().getWidth(), e.position.x - scrollGrabOffset));
            }
            repaint();
            return;
        }
        if (e.mods.isPopupMenu() && down.what == Hit::block && onContext)
            onContext (down.index);
    }

    /** A part dragged along the bar: a marker shows where it would land; letting go moves it (`onMove`). */
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (scrollingThumb)
        {
            setScroll (HScrollBar::scrollForThumbX (scrollBarRect(), layout.contentWidth, blocksArea().getWidth(), e.position.x - scrollGrabOffset));
            return;
        }
        if (down.what != Hit::block || e.mods.isPopupMenu() || ! onMove)
            return;
        if (! dragging && e.getDistanceFromDragStart() < 6)
            return;
        dragging = true;
        const auto area = blocksArea();
        const float x = juce::jlimit (area.getX(), area.getRight() - 1.0f, e.position.x) - area.getX() + scroll;
        int target = -1;
        for (int i = 0; i < (int) layout.slots.size(); ++i)
            if (x >= layout.slots[(size_t) i].x)
                target = i;
        dragTarget = juce::jmax (0, target);
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (scrollingThumb)
        {
            scrollingThumb = false;
            repaint();
            return;
        }
        if (dragging)
        {
            const int from = down.index, to = dragTarget;
            dragging = false;
            dragTarget = -1;
            repaint();
            if (! e.mods.isPopupMenu() && to >= 0 && to != from && onMove)
                onMove (from, to);
            return;
        }
        if (e.mods.isPopupMenu() || ! (down == hitAt (e.position)))
            return;
        switch (down.what)
        {
            case Hit::block: if (onSelect) onSelect (down.index); break;
            case Hit::plus: if (onAdd) onAdd(); break;
            case Hit::expand: if (onExpand) onExpand(); break;
            case Hit::track: if (onTrack) onTrack(); break;
            case Hit::scrollBar:
            case Hit::none: break;
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto h = hitAt (e.position);
        if (h.what == Hit::block && ! e.mods.isPopupMenu() && onRename)
            onRename (h.index);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (! layout.overflows)
            return;
        const float delta = (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 240.0f;
        setScroll (scroll - delta);
    }

    juce::String getTooltip() override
    {
        switch (hit.what)
        {
            case Hit::block:
            {
                if (hit.index >= (int) parts.size())
                    return {};
                const auto& p = parts[(size_t) hit.index];
                const int times = songbar::repeatsOf (p.bars, p.naturalBars);
                return p.name
                       + (p.keyBadge.isNotEmpty() ? juce::String::fromUTF8 (" \xc2\xb7 ") + p.keyBadge : juce::String())
                       + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (songbar::barsLabel (p.bars))
                       + (times >= 2 ? juce::String::fromUTF8 (" (\xc3\x97") + juce::String (times) + " of its " + juce::String (p.naturalBars) + "-bar pattern)" : juce::String())
                       + ". Click to choose, double click to rename, drag to move, right click for more (Repeat)";
            }
            case Hit::plus: return "Add a part after the chosen one";
            case Hit::expand: return "Expand the song: every part and every track";
            case Hit::track: return "The track this instance plays";
            case Hit::scrollBar: return "Drag to scroll all parts of the song";
            case Hit::none: break;
        }
        return {};
    }

private:
    struct Hit
    {
        enum What { none, block, plus, expand, track, scrollBar } what = none;
        int index = -1;
        bool operator== (const Hit& o) const noexcept { return what == o.what && index == o.index; }
    };

    static constexpr int kInsetX = 9, kInsetY = 7;
    static constexpr float kGap = 5.0f, kPlusWidth = 75.0f, kExpandSize = 32.0f;

    static void drawText (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, float px, juce::Colour colour, bool bold,
                          juce::Justification j)
    {
        g.setColour (colour);
        g.setFont (juce::FontOptions (px, bold ? juce::Font::bold : juce::Font::plain));
        g.drawText (s, r, j, true);
    }

    juce::Rectangle<float> inner() const { return getLocalBounds().toFloat().reduced ((float) kInsetX, (float) kInsetY); }
    float labelWidth() const { return trackName.isNotEmpty() ? 105.0f : 50.0f; }

    juce::Rectangle<float> labelRect() const
    {
        auto in = inner();
        return in.removeFromLeft (labelWidth());
    }

    juce::Rectangle<float> trackRect() const
    {
        auto lab = labelRect();
        lab.removeFromTop (3.0f + 15.0f);
        return lab.removeFromTop (24.0f).withTrimmedRight (10.0f);
    }

    juce::Rectangle<float> badgeRect() const
    {
        const auto area = getLocalBounds().toFloat();
        return { area.getX() + (float) kInsetX, area.getBottom() - 31.0f, 46.0f, 22.0f };
    }

    juce::Rectangle<float> expandRect() const
    {
        auto in = inner();
        return in.removeFromRight (kExpandSize).withSizeKeepingCentre (kExpandSize, kExpandSize).withY (in.getY() + 2.0f);
    }

    juce::Rectangle<float> plusRect() const
    {
        auto in = inner();
        in.removeFromRight (kExpandSize + 7.0f);
        return in.removeFromRight (kPlusWidth).reduced (0.0f, 2.0f);
    }

    juce::Rectangle<float> blocksArea() const
    {
        auto in = inner();
        in.removeFromLeft (labelWidth());
        in.removeFromRight (kExpandSize + 7.0f + kPlusWidth + 8.0f);
        if (layout.overflows)
            in.removeFromBottom (5.0f);
        return in;
    }

    juce::Rectangle<float> scrollBarRect() const
    {
        const auto area = blocksArea();
        return { area.getX(), getLocalBounds().toFloat().getBottom() - HScrollBar::kHeight - 2.0f, area.getWidth(), HScrollBar::kHeight };
    }

    void relayout()
    {
        std::vector<int> bars;
        bars.reserve (parts.size());
        for (const auto& p : parts)
            bars.push_back (p.bars);
        layout = songbar::layoutBlocks (bars, blocksArea().getWidth(), kGap, minWidth);
        scroll = juce::jlimit (0.0f, juce::jmax (0.0f, layout.contentWidth - blocksArea().getWidth()), scroll);
    }

    void revealSelected()
    {
        setScroll (songbar::scrollToReveal (layout, status.selected, blocksArea().getWidth(), scroll));
    }

    void setScroll (float s)
    {
        s = juce::jlimit (0.0f, juce::jmax (0.0f, layout.contentWidth - blocksArea().getWidth()), s);
        if (s != scroll)
        {
            scroll = s;
            repaint();
        }
    }

    Hit hitAt (juce::Point<float> p) const
    {
        if (layout.overflows && scrollBarRect().expanded (0.0f, 3.0f).contains (p))
            return { Hit::scrollBar, -1 };
        if (expandRect().contains (p))
            return { Hit::expand, -1 };
        if (plusRect().contains (p))
            return { Hit::plus, -1 };
        if (trackName.isNotEmpty() && trackRect().contains (p))
            return { Hit::track, -1 };
        const auto area = blocksArea();
        if (p.y >= area.getY() && p.y < area.getBottom() && p.x >= area.getX() && p.x < area.getRight())
        {
            const int i = songbar::blockAt (layout, p.x - area.getX() + scroll, kGap);
            if (i >= 0)
                return { Hit::block, i };
        }
        return {};
    }

    void setHit (Hit h)
    {
        if (h == hit)
            return;
        hit = h;
        repaint();
    }

    SongBarColours colours;
    std::vector<SongBarPart> parts;
    songbar::Status status;
    songbar::Layout layout;
    juce::String label { "SONG" }, trackName, trackSubtitle, badge;
    juce::Colour trackDot { juce::Colours::white };
    float minWidth = 60.0f, scroll = 0.0f;
    Hit hit, down;
    bool dragging = false;
    bool scrollingThumb = false;
    float scrollGrabOffset = 0.0f;
    int dragTarget = -1;
};
} // namespace trado::ui
