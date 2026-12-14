#pragma once

// The expanded song bar of Trado.
// It is Casal's expanded view (casal/src/CasalSongView.h) with Trado's data. Over the body of the editor (row 1 of the top bar stays):
//   - a header with the song's name and counts, one block per part (the blocks of the song bar, SongBarView::paintBlock: the same gestures, "+ Part")
//     and the collapse button ("SEQUENCER" or "DRUMMER", the view the user came from; Esc does the same);
//   - one row per family of the kit (Kick, Snare, Hats, Toms, Cymbals, and Perc only when the song uses it: SongFamilies.h) with, in each part's column,
//     the hits of the family in the part's first bar as thin columns. These cells are not edited here: a click goes back to the editor on that part;
//   - the Style row ("click: choose · reroll"): the style of each part's recipe and a small pad with its X / Y; a click chooses the style, the reroll
//     button that shows while the mouse is over it draws a new seed;
//   - the Link row, only when `linkText` is not empty: which Casal instances follow these parts (Trado does not read the bus yet: E62.3).
// The columns of every row are the blocks' columns: the width of a part says its bars, with a readable floor; when the floor does not fit, everything
// scrolls sideways together. The owner supplies the data (SongViewModel) and what the gestures do (the callbacks). Message thread only.
#include "SongBarView.h"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace trado::ui
{
/** One family row: its name, the line under it, its colour and, per part, the hits of the first bar (SongFamilies.h `hitsOf`; empty = no steps). */
struct SongViewFamily
{
    juce::String name, detail;
    juce::Colour colour;
    std::vector<std::vector<float>> cells; // one per part
};

/** The Style row's cell of a part: its recipe's style name ("" = none) and the pad point. A part with no recipe draws the pad off. */
struct SongViewStyle
{
    juce::String style;
    bool hasRecipe = false;
    float x = 0.0f, y = 0.0f; // 0..1: complexity (right = complex) and intensity (up = hard)
};

struct SongViewModel
{
    juce::String songName;
    std::vector<SongBarPart> parts;
    std::vector<SongViewFamily> families;
    std::vector<SongViewStyle> styles; // one per part
    juce::String linkText;             // the Link row's sentence; empty = the row does not show
    int totalBars = 0;                 // the song's bars (the header)
    bool canAddPart = true;
};

class SongView : public juce::Component
{
public:
    std::function<void (int)> onSelect, onRename, onContext;        // a part's block: click, double click, right click
    std::function<void (int, int)> onMove;                           // a block dragged to another place: from, to
    std::function<void (juce::Rectangle<int>)> onAddPart;            // "+ Part" (the screen area to anchor the menu at)
    std::function<void()> onCollapse;                                // the collapse button and Esc
    std::function<void (int)> onOpenPart;                            // a click on a family cell: back to the editor on that part
    std::function<void (int, juce::Rectangle<int>)> onChooseStyle;   // a click on a Style cell: the part, the screen area of the cell
    std::function<void (int)> onReroll;                              // the reroll button of a Style cell

    SongView()
    {
        setWantsKeyboardFocus (true);
        setRepaintsOnMouseActivity (false);
    }

    void setColours (const SongBarColours& c)
    {
        colours = c;
        repaint();
    }

    void setModel (SongViewModel m)
    {
        model = std::move (m);
        clampScroll();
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

    /** The word of the collapse button: "SEQUENCER" or "DRUMMER". */
    void setBackLabel (const juce::String& text)
    {
        backLabel = text;
        repaint();
    }

    /** What the mouse is over, set from outside (the snapshot tool): a family cell (part, row) or a Style cell (row = -2). -1 = none. */
    void setHover (int part, int row)
    {
        hoverPart = part;
        hoverRow = row;
        repaint();
    }

    int numParts() const noexcept { return (int) model.parts.size(); }
    int numFamilies() const noexcept { return (int) model.families.size(); }

    /** The block of a part as drawn now, in this component's coordinates. */
    juce::Rectangle<float> blockBounds (int part) const
    {
        const auto g = geometry();
        if (part < 0 || part >= (int) g.cols.slots.size())
            return {};
        const auto& s = g.cols.slots[(size_t) part];
        return { g.blocks.getX() + s.x - scrollX, g.blocks.getY(), s.width, g.blocks.getHeight() };
    }

    /** The cell of family `row` (0-based) in a part, in this component's coordinates; `row` -2 = the Style cell. */
    juce::Rectangle<float> cellBounds (int part, int row) const
    {
        const auto g = geometry();
        if (part < 0 || part >= (int) g.cols.slots.size())
            return {};
        const auto& s = g.cols.slots[(size_t) part];
        const float x = g.blocks.getX() + s.x - scrollX;
        if (row == -2)
            return { x, styleTop (g) + 6.0f, s.width, kStyleH - 12.0f };
        return { x, familyTop (g, row) + 5.5f, s.width, kRowH - 11.0f };
    }

    juce::Rectangle<float> addPartBounds() const { return geometry().plus; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours.background);
        const auto geo = geometry();
        paintHeader (g, geo);
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (geo.rows.toNearestInt());
            paintFamilies (g, geo);
            paintStyleRow (g, geo);
            paintLinkRow (g, geo);
        }
        if (geo.cols.overflows)
            HScrollBar::paint (g, geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), scrollX,
                               colours.panel, colours.dim.withAlpha (0.65f), hit.what == Hit::scrollBar, scrollingThumb, colours.accent);
        paintFooter (g, geo);
    }

    void resized() override { clampScroll(); }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (onCollapse)
                onCollapse();
            return true;
        }
        return false;
    }

    void mouseMove (const juce::MouseEvent& e) override { updateHover (e.position); }

    void mouseExit (const juce::MouseEvent&) override
    {
        hit = {};
        hoverPart = hoverRow = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        down = hitAt (e.position);
        dragging = false;
        scrollingThumb = false;
        dragTarget = -1;
        if (! e.mods.isPopupMenu() && down.what == Hit::scrollBar)
        {
            const auto geo = geometry();
            if (geo.cols.overflows)
            {
                const auto thumb = HScrollBar::thumbRect (geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), scrollX);
                scrollingThumb = true;
                if (thumb.contains (e.position))
                {
                    scrollGrabOffset = e.position.x - thumb.getX();
                }
                else
                {
                    scrollGrabOffset = thumb.getWidth() * 0.5f;
                    setScroll (HScrollBar::scrollForThumbX (geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), e.position.x - scrollGrabOffset), scrollY);
                }
                repaint();
                return;
            }
        }
        if (e.mods.isPopupMenu() && down.what == Hit::block && onContext)
            onContext (down.index);
    }

    /** A block dragged along the header: a marker shows where it would land; letting go moves it. */
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (scrollingThumb)
        {
            const auto geo = geometry();
            setScroll (HScrollBar::scrollForThumbX (geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), e.position.x - scrollGrabOffset), scrollY);
            return;
        }
        if (down.what != Hit::block || e.mods.isPopupMenu() || ! onMove)
            return;
        if (! dragging && e.getDistanceFromDragStart() < 6)
            return;
        dragging = true;
        const auto geo = geometry();
        const float x = juce::jlimit (geo.blocks.getX(), geo.blocks.getRight() - 1.0f, e.position.x) - geo.blocks.getX() + scrollX;
        int target = -1;
        for (int i = 0; i < (int) geo.cols.slots.size(); ++i)
            if (x >= geo.cols.slots[(size_t) i].x)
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
        if (e.mods.isPopupMenu())
            return;
        const auto up = hitAt (e.position);
        if (! (up == down))
            return;
        switch (down.what)
        {
            case Hit::block: if (onSelect) onSelect (down.index); break;
            case Hit::plus: if (model.canAddPart && onAddPart) onAddPart (localAreaToGlobal (geometry().plus.toNearestInt())); break;
            case Hit::collapse: if (onCollapse) onCollapse(); break;
            case Hit::cell: if (onOpenPart) onOpenPart (down.index); break;
            case Hit::style: if (onChooseStyle) onChooseStyle (down.index, localAreaToGlobal (cellBounds (down.index, -2).toNearestInt())); break;
            case Hit::reroll: if (onReroll) onReroll (down.index); break;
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
        const auto geo = geometry();
        if (std::abs (w.deltaX) > std::abs (w.deltaY) || (geo.cols.overflows && geo.rowsContent <= geo.rows.getHeight()))
            setScroll (scrollX - (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 240.0f, scrollY);
        else
            setScroll (scrollX, scrollY - w.deltaY * 240.0f);
    }

private:
    struct Hit
    {
        enum What { none, block, plus, collapse, cell, style, reroll, scrollBar } what = none;
        int index = -1, row = -1; // block / cell / style / reroll: the part; cell: the family row
        bool operator== (const Hit& o) const noexcept { return what == o.what && index == o.index && row == o.row; }
    };

    static constexpr float kMargin = 10.0f, kHeadW = 150.0f, kHeaderH = 85.0f, kRowH = 62.0f, kStyleH = 51.0f, kLinkH = 45.0f, kGap = 5.0f, kColGap = 5.0f,
                           kMinW = 75.0f, kPlusW = 75.0f, kCollapseW = 125.0f, kFooterH = 24.0f, kPadW = 27.0f;

    struct Geometry
    {
        juce::Rectangle<float> head, blocks, plus, collapse, collapseHint, rows, scrollBar, footer;
        songbar::Layout cols;
        float rowsContent = 0.0f; // the height of the family rows, Style and Link, to scroll them
    };

    Geometry geometry() const
    {
        Geometry g;
        const float left = kMargin, right = (float) getWidth() - kMargin;
        float y = 8.0f;
        const float blocksX = left + kHeadW + 6.0f;
        g.head = { left, y, kHeadW, kHeaderH };
        g.collapse = { right - kCollapseW, y, kCollapseW, 33.0f };
        g.collapseHint = { g.collapse.getX(), y + 38.0f, kCollapseW, 15.0f };
        g.plus = { g.collapse.getX() - 8.0f - kPlusW, y, kPlusW, kHeaderH };
        g.blocks = { blocksX, y, juce::jmax (0.0f, g.plus.getX() - 8.0f - blocksX), kHeaderH };
        std::vector<int> bars;
        for (const auto& p : model.parts)
            bars.push_back (p.bars);
        g.cols = songbar::layoutBlocks (bars, g.blocks.getWidth(), kColGap, kMinW);
        y += kHeaderH + kGap + 2.0f;
        g.footer = { left, (float) getHeight() - kFooterH, right - left, kFooterH - 4.0f };
        const float sbReserve = g.cols.overflows ? HScrollBar::kHeight + 6.0f : 0.0f;
        if (g.cols.overflows)
            g.scrollBar = { g.blocks.getX(), g.footer.getY() - HScrollBar::kHeight - 4.0f, g.blocks.getWidth(), HScrollBar::kHeight };
        g.rows = { left, y, right - left, juce::jmax (0.0f, g.footer.getY() - 2.0f - sbReserve - y) };
        g.rowsContent = (float) model.families.size() * (kRowH + kGap) + kStyleH + (model.linkText.isNotEmpty() ? kGap + kLinkH : 0.0f);
        return g;
    }

    float familyTop (const Geometry& g, int row) const { return g.rows.getY() + (float) row * (kRowH + kGap) - scrollY; }
    float styleTop (const Geometry& g) const { return g.rows.getY() + (float) model.families.size() * (kRowH + kGap) - scrollY; }
    float linkTop (const Geometry& g) const { return styleTop (g) + kStyleH + kGap; }

    /** The pad of a Style cell (at its right) and the reroll button beside it. */
    static juce::Rectangle<float> padRect (juce::Rectangle<float> c) { return c.removeFromRight (kPadW + 5.0f).withTrimmedRight (5.0f).withSizeKeepingCentre (kPadW, kPadW); }
    static juce::Rectangle<float> rerollRect (juce::Rectangle<float> c) { return padRect (c).translated (-23.0f, 0.0f).withWidth (18.0f); }

    // ---- drawing ----------------------------------------------------------------------------------------------------------------------
    static void text (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r, float px, juce::Colour c, bool bold = false,
                      juce::Justification j = juce::Justification::centredLeft)
    {
        g.setColour (c);
        g.setFont (juce::FontOptions (px, bold ? juce::Font::bold : juce::Font::plain));
        g.drawText (s, r, j, true);
    }

    void paintHeader (juce::Graphics& g, const Geometry& geo) const
    {
        const auto& c = colours;
        auto head = geo.head.reduced (4.0f, 0.0f);
        text (g, model.songName.isEmpty() ? juce::String ("Untitled song") : model.songName, head.removeFromTop (27.0f), 19.0f, c.ink, true);
        const int nParts = (int) model.parts.size();
        text (g, juce::String (model.totalBars) + (model.totalBars == 1 ? " bar" : " bars") + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (nParts)
                     + (nParts == 1 ? " part" : " parts"),
              head.removeFromTop (16.0f), 10.5f, c.dim);
        text (g, "Drag a part to move it", head.removeFromTop (15.0f), 9.5f, c.dim.withAlpha (0.7f));

        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (geo.blocks.expanded (1.0f, 8.0f).toNearestInt());
            for (int i = 0; i < (int) model.parts.size(); ++i)
            {
                const auto r = blockBounds (i);
                if (r.getRight() < geo.blocks.getX() - 2.0f || r.getX() > geo.blocks.getRight() + 2.0f)
                    continue;
                SongBarView::paintBlock (g, c, r, model.parts[(size_t) i], songbar::flagsOf (status, i), status.progress, hit.what == Hit::block && hit.index == i);
            }
            if (dragging && dragTarget >= 0 && dragTarget != down.index)
            {
                const auto r = blockBounds (dragTarget);
                const float x = dragTarget < down.index ? r.getX() - kColGap * 0.5f : r.getRight() + kColGap * 0.5f;
                g.setColour (c.accent);
                g.fillRoundedRectangle (x - 1.5f, r.getY() + 2.0f, 3.0f, r.getHeight() - 4.0f, 1.5f);
            }
        }

        SongBarView::drawDashed (g, geo.plus, c.dim.withAlpha (hit.what == Hit::plus ? 1.0f : 0.8f), 5.0f, 1.25f);
        text (g, "+  Part", geo.plus, 13.0f, model.canAddPart ? c.ink : c.dim, true, juce::Justification::centred);

        g.setColour (hit.what == Hit::collapse ? c.accent.brighter (0.15f) : c.accent);
        g.fillRoundedRectangle (geo.collapse, 5.0f);
        auto btn = geo.collapse;
        SongBarView::paintExpandIcon (g, btn.removeFromLeft (35.0f), c.background, true);
        text (g, backLabel, btn.withTrimmedRight (7.0f), 12.5f, c.background, true, juce::Justification::centred);
        text (g, "or Esc", geo.collapseHint, 9.5f, c.dim, false, juce::Justification::centred);
    }

    /** The hits of a family in a part: one thin column per step of its first bar; a step with nothing is a dim column, one with a hit is lit by its velocity. */
    static void drawHits (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, const std::vector<float>& hits)
    {
        if (hits.empty())
            return;
        const float w = r.getWidth() / (float) hits.size();
        for (size_t s = 0; s < hits.size(); ++s)
        {
            g.setColour (hits[s] > 0.0f ? c.withAlpha (0.55f + 0.45f * juce::jlimit (0.0f, 1.0f, hits[s])) : c.withAlpha (0.16f));
            g.fillRoundedRectangle (r.getX() + (float) s * w, r.getY(), juce::jmax (1.0f, w - 1.5f), r.getHeight(), 1.0f);
        }
    }

    void paintFamilies (juce::Graphics& g, const Geometry& geo) const
    {
        const auto& c = colours;
        for (int f = 0; f < (int) model.families.size(); ++f)
        {
            const auto& fam = model.families[(size_t) f];
            const float y = familyTop (geo, f);
            if (y + kRowH < geo.rows.getY() || y > geo.rows.getBottom())
                continue;
            g.setColour (c.panel);
            g.fillRoundedRectangle (geo.rows.getX(), y, geo.rows.getWidth(), kRowH, 5.0f);

            g.setColour (fam.colour);
            g.fillRoundedRectangle (geo.rows.getX() + 9.0f, y + 16.0f, 3.5f, 30.0f, 1.5f);
            auto h = juce::Rectangle<float> (geo.rows.getX() + 20.0f, y + 9.0f, kHeadW - 20.0f, kRowH - 18.0f);
            text (g, fam.name, h.removeFromTop (24.0f), 14.0f, c.ink, true);
            text (g, fam.detail, h.removeFromTop (16.0f), 10.5f, c.dim);

            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (juce::Rectangle<float> (geo.blocks.getX(), y, geo.blocks.getWidth(), kRowH).toNearestInt());
            for (int i = 0; i < (int) model.parts.size() && i < (int) fam.cells.size(); ++i)
            {
                const auto cell = cellBounds (i, f);
                if (cell.getRight() < geo.blocks.getX() || cell.getX() > geo.blocks.getRight())
                    continue;
                const bool over = hoverPart == i && hoverRow == f;
                g.setColour (over ? c.cell.brighter (0.06f) : c.cell);
                g.fillRoundedRectangle (cell, 4.5f);
                drawHits (g, cell.reduced (8.0f, 6.0f), fam.colour, fam.cells[(size_t) i]);
                if (over)
                {
                    g.setColour (c.accent);
                    g.drawRoundedRectangle (cell, 4.5f, 1.5f);
                }
            }
        }
    }

    void paintStyleRow (juce::Graphics& g, const Geometry& geo) const
    {
        const auto& c = colours;
        const float y = styleTop (geo);
        if (y + kStyleH < geo.rows.getY() || y > geo.rows.getBottom())
            return;
        g.setColour (c.panel);
        g.fillRoundedRectangle (geo.rows.getX(), y, geo.rows.getWidth(), kStyleH, 5.0f);
        auto h = juce::Rectangle<float> (geo.rows.getX() + 9.0f, y + 8.0f, kHeadW - 9.0f, kStyleH - 14.0f);
        text (g, "Style", h.removeFromTop (22.0f), 14.0f, c.ink, true);
        text (g, juce::String::fromUTF8 ("click: choose \xc2\xb7 \xe2\x86\xbb reroll"), h, 10.0f, c.dim);

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float> (geo.blocks.getX(), y, geo.blocks.getWidth(), kStyleH).toNearestInt());
        for (int i = 0; i < (int) model.parts.size() && i < (int) model.styles.size(); ++i)
        {
            const auto cell = cellBounds (i, -2);
            if (cell.getRight() < geo.blocks.getX() || cell.getX() > geo.blocks.getRight())
                continue;
            const auto& st = model.styles[(size_t) i];
            const bool over = (hit.what == Hit::style || hit.what == Hit::reroll) && hit.index == i;
            g.setColour (over ? c.cell.brighter (0.06f) : c.cell);
            g.fillRoundedRectangle (cell, 4.5f);

            const auto pad = padRect (cell);
            g.setColour (c.background);
            g.fillRoundedRectangle (pad, 3.5f);
            g.setColour (c.panel.brighter (0.2f));
            g.drawRoundedRectangle (pad, 3.5f, 0.75f);
            if (st.hasRecipe)
            {
                const auto in = pad.reduced (5.0f);
                g.setColour (c.accent);
                g.fillEllipse (in.getX() + st.x * in.getWidth() - 2.5f, in.getBottom() - st.y * in.getHeight() - 2.5f, 5.0f, 5.0f);
            }

            auto label = cell.withTrimmedLeft (7.0f).withTrimmedRight (kPadW + 12.0f);
            if (over && st.hasRecipe)
            {
                const auto rr = rerollRect (cell);
                label.setRight (rr.getX() - 2.0f);
                g.setColour (hit.what == Hit::reroll ? c.accent : c.panel.brighter (0.2f));
                g.fillRoundedRectangle (rr, 4.0f);
                text (g, juce::String::fromUTF8 ("\xe2\x86\xbb"), rr, 12.0f, hit.what == Hit::reroll ? c.background : c.ink, true, juce::Justification::centred);
            }
            text (g, st.style, label, 11.0f, c.ink, true);
        }
    }

    void paintLinkRow (juce::Graphics& g, const Geometry& geo) const
    {
        if (model.linkText.isEmpty())
            return;
        const auto& c = colours;
        const juce::Rectangle<float> r (geo.rows.getX(), linkTop (geo), geo.rows.getWidth(), kLinkH);
        if (r.getBottom() < geo.rows.getY() || r.getY() > geo.rows.getBottom())
            return;
        SongBarView::drawDashed (g, r, c.dim.withAlpha (0.55f), 5.0f, 1.0f);
        text (g, "Link", r.withTrimmedLeft (9.0f).withWidth (kHeadW), 14.0f, c.second, true);
        text (g, model.linkText, r.withTrimmedLeft (kHeadW + 11.0f).withTrimmedRight (10.0f), 12.0f, c.ink);
    }

    void paintFooter (juce::Graphics& g, const Geometry& geo) const
    {
        text (g, juce::String ("Click a cell: back to ") + (backLabel == "DRUMMER" ? "Drummer" : "Sequencer") + " on that part" + juce::String::fromUTF8 ("  \xc2\xb7  ")
                     + "Double-click a name: rename" + juce::String::fromUTF8 ("  \xc2\xb7  ") + "Drag a part: reorder" + juce::String::fromUTF8 ("  \xc2\xb7  ") + "Right-click a part: repeat",
              geo.footer, 10.5f, colours.dim);
    }

    // ---- mouse ------------------------------------------------------------------------------------------------------------------------
    Hit hitAt (juce::Point<float> p) const
    {
        const auto geo = geometry();
        if (geo.cols.overflows && geo.scrollBar.expanded (0.0f, 4.0f).contains (p))
            return { Hit::scrollBar, -1, -1 };
        if (geo.collapse.contains (p))
            return { Hit::collapse, -1, -1 };
        if (geo.plus.contains (p))
            return { Hit::plus, -1, -1 };
        const bool inBlocksX = p.x >= geo.blocks.getX() && p.x < geo.blocks.getRight();
        if (! inBlocksX)
            return {};
        const int part = songbar::blockAt (geo.cols, p.x - geo.blocks.getX() + scrollX, kColGap);
        if (part < 0)
            return {};
        if (p.y >= geo.blocks.getY() && p.y < geo.blocks.getBottom())
            return { Hit::block, part, -1 };
        if (! geo.rows.contains (p))
            return {};
        for (int f = 0; f < (int) model.families.size(); ++f)
            if (cellBounds (part, f).contains (p))
                return { Hit::cell, part, f };
        if (cellBounds (part, -2).contains (p) && part < (int) model.styles.size())
        {
            if (model.styles[(size_t) part].hasRecipe && rerollRect (cellBounds (part, -2)).contains (p))
                return { Hit::reroll, part, -2 };
            return { Hit::style, part, -2 };
        }
        return {};
    }

    void updateHover (juce::Point<float> p)
    {
        const auto h = hitAt (p);
        const int part = h.what == Hit::cell ? h.index : -1, row = h.what == Hit::cell ? h.row : -1;
        if (h == hit && part == hoverPart && row == hoverRow)
            return;
        hit = h;
        hoverPart = part;
        hoverRow = row;
        repaint();
    }

    void clampScroll() { setScroll (scrollX, scrollY); }

    void revealSelected()
    {
        const auto geo = geometry();
        setScroll (songbar::scrollToReveal (geo.cols, status.selected, geo.blocks.getWidth(), scrollX), scrollY);
    }

    void setScroll (float x, float y)
    {
        const auto geo = geometry();
        x = juce::jlimit (0.0f, juce::jmax (0.0f, geo.cols.contentWidth - geo.blocks.getWidth()), x);
        y = juce::jlimit (0.0f, juce::jmax (0.0f, geo.rowsContent - geo.rows.getHeight()), y);
        if (x != scrollX || y != scrollY)
        {
            scrollX = x;
            scrollY = y;
            repaint();
        }
    }

    SongBarColours colours;
    SongViewModel model;
    songbar::Status status;
    juce::String backLabel { "SEQUENCER" };
    Hit hit, down;
    int hoverPart = -1, hoverRow = -1;
    bool dragging = false;
    bool scrollingThumb = false;
    float scrollGrabOffset = 0.0f;
    int dragTarget = -1;
    float scrollX = 0.0f, scrollY = 0.0f;
};
} // namespace trado::ui
