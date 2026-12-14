#pragma once

// The expanded song bar of Casal.
// Over the body of the editor (the title bar stays):
//   - a header with the song's name and counts, one block per part (the blocks of the song bar, SongBarView::paintBlock: the same gestures, "+ Part")
//     and the collapse button ("COMPOSE" or "LANES", the view the user came from; Esc does the same);
//   - the Harmony row ("shared by every track"): the chords of each part, under its block;
//   - one row per track: a dot (this instance, another instance, nobody), the name, who plays it, and a cell per part with the name of the style of its recipe,
//     the Gate as thin columns and the contour of Pitch A. The cell of the chosen part in this instance's track has a frame. An empty cell has
//     "+ Generate…". Over a cell with notes a bar offers Style, Reroll, Copy from and Clear;
//   - a "+ Track" row with the roles of C117 (Bass, Arp, Lead, Pad, Empty).
// The columns of every row are the blocks' columns: the width of a part says its bars, with a readable floor; when the floor does not fit, everything scrolls
// sideways together. The owner supplies the data (SongViewModel) and what the gestures do (the callbacks); a cell edit of another track is not done here
// (the owner writes it into the working copy of the song, C120). Message thread only.
#include "CasalCellCard.h"
#include "CasalLookAndFeel.h"
#include "CasalTrackRoles.h"
#include "SongBarView.h"

#include <algorithm>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace casal::ui
{
/** Who plays a track: this instance (filled dot), another one (triangle) or nobody (ring). */
enum class TrackPlayer { thisInstance, anotherInstance, nobody };

struct SongViewTrack
{
    std::string name;
    juce::Colour colour;
    TrackPlayer player = TrackPlayer::nobody;
    std::vector<SongViewCell> cells; // one per part
};

struct SongViewModel
{
    juce::String songName;
    std::vector<trado::ui::SongBarPart> parts;
    std::vector<std::vector<juce::String>> harmony; // the chords of each part
    std::vector<SongViewTrack> tracks;
    bool canAddPart = true, canAddTrack = true;
};

/** What the bar over a cell offers. */
enum class CellAction { style, reroll, copyFrom, clear };

class SongView : public juce::Component
{
public:
    std::function<void (int)> onSelect, onRename, onContext;        // a part's block: click, double click, right click
    std::function<void (int, int)> onMove;                           // a block dragged to another place: from, to
    std::function<void (juce::Rectangle<int>)> onAddPart;            // "+ Part" (the screen area to anchor the menu at)
    std::function<void()> onCollapse;                                // the collapse button and Esc
    std::function<void (int)> onOpenPart;                            // a click on the Harmony row: back to the song bar on that part
    std::function<void (int, int)> onOpenCell;                       // a click on a cell (part, track)
    std::function<void (int, int, CellAction, juce::Rectangle<int>)> onCellAction; // part, track, what, the screen area of the button
    std::function<void (int)> onAddTrack;                            // a role button of the "+ Track" row (casal::roles::TrackRole as int)
    std::function<void (int)> onDragTrack;                           // drag the mini-grip of a track row -> whole song .mid of that track
    std::function<void (int)> onClickTrack;                          // click the mini-grip of a track row -> direct Save dialog
    std::function<void()> onDragAllTracks;                           // drag "All tracks" in header -> multitrack .mid
    std::function<void()> onClickAllTracks;                          // click "All tracks" in header -> direct Save dialog

    SongView()
    {
        setWantsKeyboardFocus (true);
        setRepaintsOnMouseActivity (false);
    }

    void setColours (const trado::ui::SongBarColours& c)
    {
        colours = c;
        repaint();
    }

    void setModel (SongViewModel m)
    {
        model = std::move (m);
        if (hoverPart >= (int) model.parts.size() || hoverTrack >= (int) model.tracks.size())
            clearHover();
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

    /** The word of the collapse button: "COMPOSE" or "LANES". */
    void setBackLabel (const juce::String& text)
    {
        backLabel = text;
        repaint();
    }

    /** The cell the mouse is over (the bar of its actions shows). -1 = none. */
    void setHover (int part, int track)
    {
        if (part == hoverPart && track == hoverTrack)
            return;
        hoverPart = part;
        hoverTrack = track;
        hoverAction = -1;
        repaint();
    }

    int numParts() const noexcept { return (int) model.parts.size(); }
    int numTracks() const noexcept { return (int) model.tracks.size(); }

    /** The cell (part, track) as drawn now, in this component's coordinates; empty if it is not there. */
    juce::Rectangle<float> cellBounds (int part, int track) const
    {
        const auto g = geometry();
        if (part < 0 || part >= (int) g.cols.slots.size() || track < 0 || track >= (int) model.tracks.size())
            return {};
        const auto& s = g.cols.slots[(size_t) part];
        return { g.blocks.getX() + s.x - scrollX, rowTop (g, track) + 7.0f, s.width, kRowH - 14.0f };
    }

    /** The block of a part as drawn now, in this component's coordinates. */
    juce::Rectangle<float> blockBounds (int part) const
    {
        const auto g = geometry();
        if (part < 0 || part >= (int) g.cols.slots.size())
            return {};
        const auto& s = g.cols.slots[(size_t) part];
        return { g.blocks.getX() + s.x - scrollX, g.blocks.getY(), s.width, g.blocks.getHeight() };
    }

    juce::Rectangle<float> addPartBounds() const { return geometry().plus; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (bg);
        const auto geo = geometry();
        paintHeader (g, geo);
        paintHarmony (g, geo);
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (geo.rows.toNearestInt());
            paintTrackRows (g, geo);
        }
        if (geo.cols.overflows)
            trado::ui::HScrollBar::paint (g, geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), scrollX,
                                          panel, dim.withAlpha (0.65f), hit.what == Hit::scrollBar, scrollingThumb, accent);
        paintFooter (g, geo);
        if (hoverPart >= 0 && hoverTrack >= 0)
            paintActionBar (g, geo);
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
        clearHover();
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
                const auto thumb = trado::ui::HScrollBar::thumbRect (geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), scrollX);
                scrollingThumb = true;
                if (thumb.contains (e.position))
                {
                    scrollGrabOffset = e.position.x - thumb.getX();
                }
                else
                {
                    scrollGrabOffset = thumb.getWidth() * 0.5f;
                    setScroll (trado::ui::HScrollBar::scrollForThumbX (geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), e.position.x - scrollGrabOffset), scrollY);
                }
                repaint();
                return;
            }
        }
        if (e.mods.isPopupMenu() && down.what == Hit::block && onContext)
            onContext (down.index);
    }

    /** A block dragged along the header moves it; dragging a track grip or "All tracks" starts an external .mid drag to the DAW. */
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (scrollingThumb)
        {
            const auto geo = geometry();
            setScroll (trado::ui::HScrollBar::scrollForThumbX (geo.scrollBar, geo.cols.contentWidth, geo.blocks.getWidth(), e.position.x - scrollGrabOffset), scrollY);
            return;
        }
        if (e.mods.isPopupMenu())
            return;
        if (down.what == Hit::trackGrip)
        {
            if (! dragging && e.getDistanceFromDragStart() >= 6)
            {
                dragging = true;
                if (onDragTrack)
                    onDragTrack (down.index);
            }
            return;
        }
        if (down.what == Hit::allTracksGrip)
        {
            if (! dragging && e.getDistanceFromDragStart() >= 6)
            {
                dragging = true;
                if (onDragAllTracks)
                    onDragAllTracks();
            }
            return;
        }
        if (down.what != Hit::block || ! onMove)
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
            const bool movedBlock = down.what == Hit::block;
            const int from = down.index, to = dragTarget;
            dragging = false;
            dragTarget = -1;
            repaint();
            if (movedBlock && ! e.mods.isPopupMenu() && to >= 0 && to != from && onMove)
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
            case Hit::plus: if (onAddPart) onAddPart (localAreaToGlobal (geometry().plus.toNearestInt())); break;
            case Hit::collapse: if (onCollapse) onCollapse(); break;
            case Hit::harmony: if (onOpenPart) onOpenPart (down.index); break;
            case Hit::cell: if (onOpenCell) onOpenCell (down.index, down.track); break;
            case Hit::action:
                if (onCellAction && hoverPart >= 0 && hoverTrack >= 0)
                    onCellAction (hoverPart, hoverTrack, (CellAction) down.index, localAreaToGlobal (actionRects (geometry())[(size_t) down.index].toNearestInt()));
                break;
            case Hit::generate:
                if (onCellAction)
                    onCellAction (down.index, down.track, CellAction::style, localAreaToGlobal (generateRect (geometry(), down.index, down.track).toNearestInt()));
                break;
            case Hit::addTrack: if (onAddTrack) onAddTrack (down.index); break;
            case Hit::trackGrip: if (onClickTrack) onClickTrack (down.index); break;
            case Hit::allTracksGrip: if (onClickAllTracks) onClickAllTracks(); break;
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
        enum What { none, block, plus, collapse, harmony, cell, action, generate, addTrack, trackGrip, allTracksGrip, scrollBar } what = none;
        int index = -1, track = -1; // block / harmony / cell / generate: the part (and track); action: CellAction; addTrack: role; trackGrip: track
        bool operator== (const Hit& o) const noexcept { return what == o.what && index == o.index && track == o.track; }
    };

    static constexpr float kMargin = 10.0f, kHeadW = 165.0f, kHeaderH = 75.0f, kHarmonyH = 46.0f, kRowH = 100.0f, kGap = 7.0f, kColGap = 5.0f,
                           kMinW = 60.0f, kPlusW = 75.0f, kCollapseW = 112.0f, kFooterH = 24.0f, kAddTrackH = 38.0f;

    struct Geometry
    {
        juce::Rectangle<float> head, allTracksGrip, blocks, plus, collapse, collapseHint, harmony, rows, scrollBar, footer;
        songbar::Layout cols;
        float rowsContent = 0.0f; // the height of the track rows and "+ Track", to scroll them
    };

    Geometry geometry() const
    {
        Geometry g;
        const float left = kMargin, right = (float) getWidth() - kMargin;
        float y = 8.0f;
        const float blocksX = left + kHeadW + 6.0f;
        g.head = { left, y, kHeadW, kHeaderH };
        g.allTracksGrip = { left + 4.0f, y + 48.0f, 112.0f, 22.0f };
        g.collapse = { right - kCollapseW, y, kCollapseW, 33.0f };
        g.collapseHint = { g.collapse.getX(), y + 38.0f, kCollapseW, 15.0f };
        g.plus = { g.collapse.getX() - 8.0f - kPlusW, y, kPlusW, kHeaderH };
        g.blocks = { blocksX, y, juce::jmax (0.0f, g.plus.getX() - 8.0f - blocksX), kHeaderH };
        std::vector<int> bars;
        for (const auto& p : model.parts)
            bars.push_back (p.bars);
        g.cols = songbar::layoutBlocks (bars, g.blocks.getWidth(), kColGap, kMinW);
        y += kHeaderH + kGap;
        g.harmony = { left, y, right - left, kHarmonyH };
        y += kHarmonyH + kGap - 1.0f;
        g.footer = { left, (float) getHeight() - kFooterH, right - left, kFooterH - 4.0f };
        const float sbReserve = g.cols.overflows ? trado::ui::HScrollBar::kHeight + 6.0f : 0.0f;
        if (g.cols.overflows)
            g.scrollBar = { g.blocks.getX(), g.footer.getY() - trado::ui::HScrollBar::kHeight - 4.0f, g.blocks.getWidth(), trado::ui::HScrollBar::kHeight };
        g.rows = { left, y, right - left, juce::jmax (0.0f, g.footer.getY() - 2.0f - sbReserve - y) };
        g.rowsContent = (float) model.tracks.size() * (kRowH + kGap) + kAddTrackH + 4.0f;
        return g;
    }

    float rowTop (const Geometry& g, int track) const { return g.rows.getY() + (float) track * (kRowH + kGap) - scrollY; }

    juce::Rectangle<float> trackGripRect (const Geometry& g, int track) const
    {
        return { g.rows.getX() + kHeadW - 28.0f, rowTop (g, track) + 6.0f, 22.0f, 20.0f };
    }

    static void paintMiniGrip (juce::Graphics& g, float x, float y, juce::Colour c)
    {
        g.setColour (c);
        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 3; ++row)
                g.fillEllipse (x + (float) col * 4.0f, y + (float) row * 4.2f, 2.0f, 2.0f);
    }

    juce::Rectangle<float> addTrackRowRect (const Geometry& g) const
    {
        return { g.rows.getX(), rowTop (g, (int) model.tracks.size()), g.rows.getWidth(), kAddTrackH };
    }

    juce::Rectangle<float> generateRect (const Geometry& g, int part, int track) const
    {
        const auto c = cellBounds (part, track);
        (void) g;
        return c.withSizeKeepingCentre (juce::jmin (c.getWidth() - 10.0f, 95.0f), 23.0f);
    }

    std::vector<juce::Rectangle<float>> addTrackButtons (const Geometry& g) const
    {
        std::vector<juce::Rectangle<float>> out;
        auto r = addTrackRowRect (g).reduced (9.0f, 7.0f);
        r.removeFromLeft (kHeadW - 9.0f);
        for (int i = 0; i < 5; ++i)
        {
            out.push_back (r.removeFromLeft (75.0f));
            r.removeFromLeft (6.0f);
        }
        return out;
    }

    static constexpr casal::roles::TrackRole kAddRoles[5] = { casal::roles::TrackRole::Bass, casal::roles::TrackRole::Arp, casal::roles::TrackRole::Lead,
                                                              casal::roles::TrackRole::Pad, casal::roles::TrackRole::Empty };

    /** The bar over the hovered cell: Style, Reroll, Copy from, Clear. Under the cell, or over it when there is no room below. */
    juce::Rectangle<float> actionBarRect (const Geometry& g) const
    {
        const auto c = cellBounds (hoverPart, hoverTrack);
        const float w = juce::jmax (c.getWidth() + 130.0f, 270.0f);
        float x = c.getX() - 3.0f;
        x = juce::jlimit (kMargin, juce::jmax (kMargin, (float) getWidth() - kMargin - w), x);
        float y = c.getBottom() - 2.0f;
        if (y + 29.0f > (float) getHeight() - kFooterH)
            y = c.getY() - 27.0f;
        (void) g;
        return { x, y, w, 29.0f };
    }

    std::array<juce::Rectangle<float>, 4> actionRects (const Geometry& g) const
    {
        auto b = actionBarRect (g).reduced (4.0f);
        std::array<juce::Rectangle<float>, 4> out;
        const float widths[4] = { 65.0f, 65.0f, 80.0f, 45.0f };
        for (int i = 0; i < 4; ++i)
        {
            out[(size_t) i] = b.removeFromLeft (widths[i]);
            b.removeFromLeft (4.0f);
        }
        return out;
    }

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
        auto head = geo.head.reduced (4.0f, 0.0f);
        text (g, model.songName.isEmpty() ? juce::String ("Untitled song") : model.songName, head.removeFromTop (27.0f), 19.0f, ink, true);
        int bars = 0;
        for (const auto& p : model.parts)
            bars += juce::jmax (1, p.bars);
        const int nTracks = (int) model.tracks.size(), nParts = (int) model.parts.size();
        text (g, juce::String (bars) + (bars == 1 ? " bar" : " bars") + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (nTracks)
                     + (nTracks == 1 ? " track" : " tracks") + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (nParts) + (nParts == 1 ? " part" : " parts"),
              head.removeFromTop (16.0f), 10.5f, dim);
        if (! model.tracks.empty())
        {
            const bool overAll = hit.what == Hit::allTracksGrip;
            g.setColour (overAll ? cell.brighter (0.14f) : cell);
            g.fillRoundedRectangle (geo.allTracksGrip, 4.0f);
            g.setColour (line);
            g.drawRoundedRectangle (geo.allTracksGrip, 4.0f, 0.75f);
            paintMiniGrip (g, geo.allTracksGrip.getX() + 7.0f, geo.allTracksGrip.getCentreY() - 5.2f, overAll ? ink : dim);
            text (g, "All tracks", geo.allTracksGrip.withTrimmedLeft (18.0f).withTrimmedRight (4.0f), 10.5f, ink, false, juce::Justification::centredLeft);
        }

        {
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (geo.blocks.expanded (1.0f, 8.0f).toNearestInt());
            for (int i = 0; i < (int) model.parts.size(); ++i)
            {
                const auto r = blockBounds (i);
                if (r.getRight() < geo.blocks.getX() - 2.0f || r.getX() > geo.blocks.getRight() + 2.0f)
                    continue;
                // the song bar's block with the third line left out: the chords are in the Harmony row
                trado::ui::SongBarView::paintBlock (g, colours, r, model.parts[(size_t) i], songbar::flagsOf (status, i), status.progress,
                                                    hit.what == Hit::block && hit.index == i);
            }
            if (dragging && dragTarget >= 0 && dragTarget != down.index)
            {
                const auto r = blockBounds (dragTarget);
                const float x = dragTarget < down.index ? r.getX() - kColGap * 0.5f : r.getRight() + kColGap * 0.5f;
                g.setColour (accent);
                g.fillRoundedRectangle (x - 1.5f, r.getY() + 2.0f, 3.0f, r.getHeight() - 4.0f, 1.5f);
            }
        }

        trado::ui::SongBarView::drawDashed (g, geo.plus, dim.withAlpha (hit.what == Hit::plus ? 1.0f : 0.8f), 5.0f, 1.25f);
        text (g, "+  Part", geo.plus, 13.0f, ink, true, juce::Justification::centred);

        g.setColour (hit.what == Hit::collapse ? accent.brighter (0.15f) : accent);
        g.fillRoundedRectangle (geo.collapse, 5.0f);
        auto btn = geo.collapse;
        trado::ui::SongBarView::paintExpandIcon (g, btn.removeFromLeft (35.0f), bg, true);
        text (g, backLabel, btn.withTrimmedRight (7.0f), 12.5f, bg, true, juce::Justification::centred);
        text (g, "or Esc", geo.collapseHint, 9.5f, dim, false, juce::Justification::centred);
    }

    void paintHarmony (juce::Graphics& g, const Geometry& geo) const
    {
        g.setColour (panel);
        g.fillRoundedRectangle (geo.harmony, 5.0f);
        auto h = geo.harmony.withTrimmedLeft (9.0f).withWidth (kHeadW - 9.0f);
        text (g, "Harmony", h.removeFromTop (26.0f).withTrimmedTop (6.0f), 13.0f, ink, true);
        text (g, "shared by every track", h.withTrimmedBottom (7.0f), 9.5f, dim);

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float> (geo.blocks.getX(), geo.harmony.getY(), geo.blocks.getWidth(), geo.harmony.getHeight()).toNearestInt());
        for (int i = 0; i < (int) model.harmony.size() && i < (int) geo.cols.slots.size(); ++i)
        {
            const auto& s = geo.cols.slots[(size_t) i];
            const juce::Rectangle<float> c (geo.blocks.getX() + s.x - scrollX, geo.harmony.getY() + 6.0f, s.width, geo.harmony.getHeight() - 12.0f);
            const auto& chords = model.harmony[(size_t) i];
            if (chords.empty())
                continue;
            const float cw = c.getWidth() / (float) chords.size();
            for (size_t k = 0; k < chords.size(); ++k)
            {
                const juce::Rectangle<float> b (c.getX() + cw * (float) k, c.getY(), cw - 2.0f, c.getHeight());
                g.setColour (hit.what == Hit::harmony && hit.index == i ? cell.brighter (0.08f) : cell);
                g.fillRoundedRectangle (b, 3.5f);
                text (g, chords[k], b.reduced (4.0f, 0.0f), 11.0f, melodyA, true);
            }
        }
    }

    void paintTrackRows (juce::Graphics& g, const Geometry& geo) const
    {
        for (int t = 0; t < (int) model.tracks.size(); ++t)
        {
            const auto& tr = model.tracks[(size_t) t];
            const float y = rowTop (geo, t);
            if (y + kRowH < geo.rows.getY() || y > geo.rows.getBottom())
                continue;
            g.setColour (panel);
            g.fillRoundedRectangle (geo.rows.getX(), y, geo.rows.getWidth(), kRowH, 5.0f);

            auto h = juce::Rectangle<float> (geo.rows.getX() + 9.0f, y + 7.0f, kHeadW - 15.0f, 68.0f);
            const juce::Rectangle<float> dot (h.getX(), h.getY() + 5.0f, 9.0f, 9.0f);
            g.setColour (tr.colour);
            if (tr.player == TrackPlayer::thisInstance)
                g.fillEllipse (dot);
            else if (tr.player == TrackPlayer::anotherInstance)
            {
                juce::Path d;
                d.addTriangle (dot.getCentreX(), dot.getY() - 1.0f, dot.getRight() + 1.0f, dot.getBottom(), dot.getX() - 1.0f, dot.getBottom());
                g.fillPath (d);
            }
            else
                g.drawEllipse (dot, 1.25f);
            text (g, juce::String::fromUTF8 (tr.name.c_str()), h.removeFromTop (20.0f).withTrimmedLeft (15.0f).withTrimmedRight (26.0f), 14.0f, ink, true);
            {
                const auto grip = trackGripRect (geo, t);
                const bool overGrip = hit.what == Hit::trackGrip && hit.index == t;
                g.setColour (overGrip ? cell.brighter (0.14f) : cell.withAlpha (0.85f));
                g.fillRoundedRectangle (grip, 4.0f);
                g.setColour (line);
                g.drawRoundedRectangle (grip, 4.0f, 0.75f);
                paintMiniGrip (g, grip.getCentreX() - 3.0f, grip.getCentreY() - 5.2f, overGrip ? ink : dim);
            }
            const char* who = tr.player == TrackPlayer::thisInstance ? "this instance" : tr.player == TrackPlayer::anotherInstance ? "another instance" : "nobody plays it yet";
            text (g, who, h.removeFromTop (15.0f), 10.5f, tr.player == TrackPlayer::nobody ? dim : ink.withAlpha (0.8f));
            if (tr.player == TrackPlayer::nobody)
            {
                g.setColour (dim.withAlpha (0.75f));
                g.setFont (juce::FontOptions (9.0f));
                g.drawFittedText ("Open Casal on another DAW track and pick " + juce::String::fromUTF8 (tr.name.c_str()), h.removeFromTop (27.0f).toNearestInt(),
                                  juce::Justification::topLeft, 2);
            }
            else
                text (g, tr.player == TrackPlayer::thisInstance ? "click a cell to edit it" : "plays on its own DAW track", h.removeFromTop (15.0f), 9.0f,
                      dim.withAlpha (0.75f));

            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (juce::Rectangle<float> (geo.blocks.getX(), y, geo.blocks.getWidth(), kRowH).toNearestInt());
            for (int i = 0; i < (int) model.parts.size() && i < (int) tr.cells.size(); ++i)
            {
                const auto c = cellBounds (i, t);
                if (c.getRight() < geo.blocks.getX() || c.getX() > geo.blocks.getRight())
                    continue;
                paintCell (g, c, tr, tr.cells[(size_t) i], i, t);
            }
        }

        // "+ Track": the roles are on screen, no menu to find
        const auto add = addTrackRowRect (geo);
        trado::ui::SongBarView::drawDashed (g, add, line.brighter (0.4f), 5.0f, 1.0f);
        text (g, "+  Track", add.reduced (9.0f, 7.0f).withWidth (kHeadW - 9.0f), 13.0f, ink, true);
        const auto buttons = addTrackButtons (geo);
        for (int i = 0; i < 5; ++i)
        {
            const bool over = hit.what == Hit::addTrack && hit.index == i;
            g.setColour (! model.canAddTrack ? cell.withAlpha (0.5f) : over ? cell.brighter (0.1f) : cell);
            g.fillRoundedRectangle (buttons[(size_t) i], 4.5f);
            g.setColour (line);
            g.drawRoundedRectangle (buttons[(size_t) i], 4.5f, 0.75f);
            text (g, juce::String ("+ ") + casal::roles::specOf (kAddRoles[i]).menuLabel, buttons[(size_t) i], 11.0f, model.canAddTrack ? ink : dim, false,
                  juce::Justification::centred);
        }
    }

    void paintCell (juce::Graphics& g, juce::Rectangle<float> c, const SongViewTrack& tr, const SongViewCell& info, int part, int track) const
    {
        const bool over = hit.what == Hit::cell && hit.index == part && hit.track == track;
        if (! info.hasNotes)
        {
            trado::ui::SongBarView::drawDashed (g, c, line.brighter (0.4f), 4.5f, 1.0f);
            const auto b = generateRect (geometry(), part, track);
            const bool overButton = hit.what == Hit::generate && hit.index == part && hit.track == track;
            g.setColour (overButton ? cell.brighter (0.1f) : cell);
            g.fillRoundedRectangle (b, 4.0f);
            text (g, c.getWidth() < 85.0f ? juce::String ("+") : juce::String::fromUTF8 ("+  Generate\xe2\x80\xa6"), b, 10.5f, ink, false, juce::Justification::centred);
            return;
        }
        const bool hovered = over || (hoverPart == part && hoverTrack == track);
        g.setColour (hovered ? cell.brighter (0.06f) : cell);
        g.fillRoundedRectangle (c, 4.5f);
        drawCellBody (g, c.reduced (6.0f, 5.0f), tr.colour, ink, info);
        if (tr.player == TrackPlayer::thisInstance && status.selected == part)
        {
            g.setColour (accent);
            g.drawRoundedRectangle (c, 4.5f, 1.5f);
        }
    }

    void paintActionBar (juce::Graphics& g, const Geometry& geo) const
    {
        if (hoverTrack >= (int) model.tracks.size() || hoverPart >= (int) model.tracks[(size_t) hoverTrack].cells.size()
            || ! model.tracks[(size_t) hoverTrack].cells[(size_t) hoverPart].hasNotes)
            return;
        const auto bar = actionBarRect (geo);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (bar.translated (0.0f, 3.0f), 6.0f);
        g.setColour (panel.brighter (0.1f));
        g.fillRoundedRectangle (bar, 6.0f);
        g.setColour (line.brighter (0.3f));
        g.drawRoundedRectangle (bar, 6.0f, 0.75f);
        const auto rects = actionRects (geo);
        const juce::String labels[4] = { juce::String::fromUTF8 ("Style \xe2\x96\xbe"), juce::String::fromUTF8 ("\xe2\x86\xbb  Reroll"),
                                         juce::String::fromUTF8 ("Copy from \xe2\x96\xbe"), "Clear" };
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (hoverAction == i ? cell.brighter (0.12f) : cell);
            g.fillRoundedRectangle (rects[(size_t) i], 4.5f);
            g.setColour (line);
            g.drawRoundedRectangle (rects[(size_t) i], 4.5f, 0.75f);
            text (g, labels[i], rects[(size_t) i], 10.5f, ink, false, juce::Justification::centred);
        }
    }

    void paintFooter (juce::Graphics& g, const Geometry& geo) const
    {
        text (g, juce::String ("Click a cell: back to ") + (backLabel == "LANES" ? "Lanes" : "Compose") + " on that part" + juce::String::fromUTF8 ("  \xc2\xb7  ")
                     + "Double-click a name: rename" + juce::String::fromUTF8 ("  \xc2\xb7  ") + "Right-click a part: repeat" + juce::String::fromUTF8 ("  \xc2\xb7  ") + "Drag grip: .mid to DAW",
              geo.footer, 10.5f, dim);
    }

    // ---- mouse ------------------------------------------------------------------------------------------------------------------------
    Hit hitAt (juce::Point<float> p) const
    {
        const auto geo = geometry();
        if (hoverPart >= 0 && hoverTrack >= 0 && isActionCell (hoverPart, hoverTrack))
            if (actionBarRect (geo).contains (p))
            {
                const auto rects = actionRects (geo);
                for (int i = 0; i < 4; ++i)
                    if (rects[(size_t) i].expanded (2.0f, 0.0f).contains (p))
                        return { Hit::action, i, -1 };
                return { Hit::none, -1, -1 };
            }
        if (geo.cols.overflows && geo.scrollBar.expanded (0.0f, 4.0f).contains (p))
            return { Hit::scrollBar, -1, -1 };
        if (geo.collapse.contains (p))
            return { Hit::collapse, -1, -1 };
        if (geo.plus.contains (p))
            return { Hit::plus, -1, -1 };
        if (! model.tracks.empty() && geo.allTracksGrip.contains (p))
            return { Hit::allTracksGrip, -1, -1 };
        const bool inBlocksX = p.x >= geo.blocks.getX() && p.x < geo.blocks.getRight();
        if (inBlocksX && p.y >= geo.blocks.getY() && p.y < geo.blocks.getBottom())
        {
            const int i = songbar::blockAt (geo.cols, p.x - geo.blocks.getX() + scrollX, kColGap);
            if (i >= 0)
                return { Hit::block, i, -1 };
            return {};
        }
        if (inBlocksX && geo.harmony.contains (p))
        {
            const int i = songbar::blockAt (geo.cols, p.x - geo.blocks.getX() + scrollX, kColGap);
            if (i >= 0)
                return { Hit::harmony, i, -1 };
            return {};
        }
        if (geo.rows.contains (p))
        {
            if (model.canAddTrack)
            {
                const auto buttons = addTrackButtons (geo);
                for (int i = 0; i < 5; ++i)
                    if (buttons[(size_t) i].contains (p))
                        return { Hit::addTrack, (int) kAddRoles[i], -1 };
            }
            for (int t = 0; t < (int) model.tracks.size(); ++t)
                if (trackGripRect (geo, t).contains (p))
                    return { Hit::trackGrip, t, -1 };
            if (inBlocksX)
            {
                const int part = songbar::blockAt (geo.cols, p.x - geo.blocks.getX() + scrollX, kColGap);
                for (int t = 0; part >= 0 && t < (int) model.tracks.size(); ++t)
                    if (cellBounds (part, t).contains (p))
                    {
                        const auto& cells = model.tracks[(size_t) t].cells;
                        const bool empty = part < (int) cells.size() && ! cells[(size_t) part].hasNotes;
                        if (empty && generateRect (geo, part, t).contains (p))
                            return { Hit::generate, part, t };
                        return { Hit::cell, part, t };
                    }
            }
        }
        return {};
    }

    bool isActionCell (int part, int track) const
    {
        return track >= 0 && track < (int) model.tracks.size() && part >= 0 && part < (int) model.tracks[(size_t) track].cells.size()
            && model.tracks[(size_t) track].cells[(size_t) part].hasNotes;
    }

    void clearHover()
    {
        hoverPart = hoverTrack = -1;
        hoverAction = -1;
    }

    void updateHover (juce::Point<float> p)
    {
        const auto geo = geometry();
        const auto h = hitAt (p);
        int part = hoverPart, track = hoverTrack, action = -1;
        if (h.what == Hit::action)
            action = h.index; // on the bar: the cell stays
        else if (h.what == Hit::cell && isActionCell (h.index, h.track))
            part = h.index, track = h.track;
        else if (hoverPart >= 0 && hoverTrack >= 0 && cellBounds (hoverPart, hoverTrack).expanded (0.0f, 0.0f).withBottom (actionBarRect (geo).getY() + 3.0f).contains (p))
            action = -1; // the few pixels between the cell and its bar
        else
            part = track = -1;
        if (h == hit && part == hoverPart && track == hoverTrack && action == hoverAction)
            return;
        hit = h;
        hoverPart = part;
        hoverTrack = track;
        hoverAction = action;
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

    trado::ui::SongBarColours colours;
    SongViewModel model;
    songbar::Status status;
    juce::String backLabel { "COMPOSE" };
    Hit hit, down;
    int hoverPart = -1, hoverTrack = -1, hoverAction = -1;
    bool dragging = false;
    bool scrollingThumb = false;
    float scrollGrabOffset = 0.0f;
    int dragTarget = -1;
    float scrollX = 0.0f, scrollY = 0.0f;
};
} // namespace casal::ui
