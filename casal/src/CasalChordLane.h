#pragma once

#include "CasalComposeState.h"

// The chords of the Harmony block (docs/CASAL.md §4 bis; layout chosen by the user: named blocks). One block per chord, as wide as its steps,
// with the roman numeral on top and the chord as played below. A click selects and plays a block; its right edge drags its length; Edit on the
// selected one (also a double click or a right click on any) opens its row in the block (CasalHarmonyBlock.h). The lane shows its own cycle from
// step 0, like every other lane; the scale is the grid's (a step is as wide as in the lanes below) unless the cycle is longer than 32 steps, then
// the whole cycle is squeezed in.
#include "CasalChords.h"
#include "CasalLookAndFeel.h"
#include "CasalPattern.h"

namespace casal::ui
{
class ChordLaneView : public juce::Component
{
public:
    explicit ChordLaneView (PatternBank& b) : bank (b), table (&factoryQualities()) {}

    // The qualities the chord names come from (the instance's library, C26). The pointer must outlive the view.
    void setTable (const QualityTable* newTable)
    {
        table = newTable;
        repaint();
    }

    int getSelectedBlock() const
    {
        const int len = std::max (pattern().chordLength(), 1);
        return std::clamp (selectedBlock, 0, len - 1);
    }

    void setSelectedBlock (int index)
    {
        const int len = std::max (pattern().chordLength(), 1);
        const int clamped = std::clamp (index, 0, len - 1);
        if (clamped != selectedBlock)
        {
            selectedBlock = clamped;
            repaint();
        }
    }

    /** The Edit row of the selected chord is open: its button is lit. */
    void setEditing (bool on)
    {
        if (on != editing)
        {
            editing = on;
            repaint();
        }
    }

    std::function<void (int)> onSelectBlock;
    std::function<void (int)> onEdit;       // the Edit button of the selected chord: open its row, or close it
    std::function<void (int)> onOpenEdit;   // a double click or a right click: open the row of that chord
    std::function<void (int)> onAuditionBlockStart;
    std::function<void ()> onAuditionBlockStop;

#if CASAL_UI_SNAPSHOT
    juce::Rectangle<float> blockBoundsForSnapshot (int i) const { return blockBounds (i); }
    juce::Rectangle<float> editBoundsForSnapshot (int i) const { return editBounds (blockBounds (i)); }
#endif

    // Editor timer: the playing global step (-1 stopped). Repaints when the playing chord or anything shown changes.
    void tick (long long globalStep)
    {
        const long long cycle = chordLaneSteps (pattern());
        const int pos = globalStep < 0 ? -1 : (int) (globalStep % cycle);
        const auto sig = signature();
        if (pos != playPos || sig != lastSignature)
        {
            playPos = pos;
            lastSignature = sig;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const int len = pattern().chordLength();
        const auto area = stage();
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (area);
            g.setColour (cellOff);
            g.fillRoundedRectangle (area.toFloat(), 4.0f);
            int start = 0; // first step of chord i
            for (int i = 0; i < len; ++i)
            {
                const auto b = blockBounds (i);
                const int steps = chordCellSteps (pattern(), i);
                const bool playing = playPos >= start && playPos < start + steps;
                start += steps;
                g.setColour (cell);
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (isChromaticDegree (pattern().chordDegree (i)) ? accent : melodyA.withAlpha (0.5f));
                g.fillRoundedRectangle (b.withWidth (3.0f), 1.5f);
                if (i == dragBlock)
                {
                    g.setColour (accent);
                    g.drawRoundedRectangle (b.reduced (0.75f), 4.0f, 1.5f);
                }
                else if (playing)
                {
                    g.setColour (ink);
                    g.drawRoundedRectangle (b.reduced (0.75f), 4.0f, 1.5f);
                }
                else if (i == getSelectedBlock())
                {
                    g.setColour (accent);
                    g.drawRoundedRectangle (b.reduced (0.75f), 4.0f, 1.5f);
                }

                if (i == getSelectedBlock() && hasEditButton (b))
                    paintEditButton (g, b);

                if (i == hoverEdge || i == dragBlock)
                {
                    const auto handle = juce::Rectangle<float> (b.getRight() - 3.0f, b.getY() + 6.0f, 3.0f, std::max (8.0f, b.getHeight() - 12.0f));
                    g.setColour (i == dragBlock ? accent : ink.withAlpha (0.55f));
                    g.fillRoundedRectangle (handle, 1.5f);
                }

                if (b.getWidth() < 18.0f)
                    continue; // too narrow for text; the click and edge drag still work
                const auto label = chordLabel (*table, pattern().getRoot(), pattern().getMode(), pattern().chordDegree (i),
                                               pattern().chordQuality (i), pattern().getHarmonize(), pattern().getShape(),
                                               prefersFlats (pattern().getRoot(), pattern().getMode()));
                const bool narrow = b.getWidth() < 44.0f, ownSteps = pattern().chordSteps (i) > 0, ownType = pattern().chordQuality (i) > 0;
                auto text = b.withTrimmedLeft (narrow ? 5.0f : 10.0f).withTrimmedRight (narrow ? 2.0f : 8.0f).reduced (0.0f, 5.0f);
                auto topRow = text.removeFromTop (20.0f);
                if (b.getWidth() >= 52.0f)
                {
                    const auto badge = topRow.removeFromRight (20.0f);
                    g.setColour (ownSteps ? accent : dim);
                    g.setFont (juce::FontOptions (12.4f, ownSteps ? juce::Font::bold : juce::Font::plain));
                    g.drawText (juce::String (steps), badge.toNearestInt(), juce::Justification::centredRight, false);
                }
                g.setColour (ink);
                g.setFont (juce::FontOptions (narrow ? 12.0f : 17.0f, juce::Font::bold));
                g.drawFittedText (juce::String::fromUTF8 (label.roman.c_str()), topRow.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
                auto nameRow = text.removeFromBottom (18.0f);
                if (i == getSelectedBlock() && hasEditButton (b) && nameRow.getBottom() > editBounds (b).getY())
                    nameRow.setRight (std::max (nameRow.getX() + 12.0f, editBounds (b).getX() - 3.0f));
                const auto name = juce::String::fromUTF8 (label.name.c_str());
                const juce::Font nameFont (juce::FontOptions (narrow ? 11.0f : 14.0f));
                g.setColour (melodyA);
                g.setFont (nameFont);
                g.drawFittedText (name, nameRow.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
                const float dotX = nameRow.getX() + juce::GlyphArrangement::getStringWidth (nameFont, name) + 5.0f;
                if (ownType && dotX + 4.0f <= nameRow.getRight()) // it has its own type
                {
                    g.setColour (accent);
                    g.fillEllipse (dotX, nameRow.getCentreY() - 1.5f, 4.0f, 4.0f);
                }
            }

            // Floating step readout while dragging a block's right edge.
            if (dragBlock >= 0 && dragBlock < len)
            {
                const int st = chordCellSteps (pattern(), dragBlock);
                const auto badgeText = juce::String (st) + (st == 1 ? " step" : " steps");
                const juce::Font font (juce::FontOptions (11.0f, juce::Font::bold));
                const float pillW = std::max (54.0f, juce::GlyphArrangement::getStringWidth (font, badgeText) + 14.0f);
                const float pillH = 18.0f;
                const float edgeX = blockBounds (dragBlock).getRight();
                const float pillX = std::clamp (edgeX - pillW * 0.5f, (float) area.getX() + 2.0f, (float) area.getRight() - pillW - 2.0f);
                const juce::Rectangle<float> pill (pillX, (float) area.getY() + 2.0f, pillW, pillH);
                g.setColour (accent);
                g.fillRoundedRectangle (pill, 4.0f);
                g.setColour (bg);
                g.setFont (font);
                g.drawText (badgeText, pill.toNearestInt(), juce::Justification::centred);
            }
        }

        if (! chordsAreHeard()) // nothing reads the chord row: dim it and say so (a click on the strip fixes it)
        {
            g.setColour (bg.withAlpha (0.3f));
            g.fillRoundedRectangle (area.toFloat(), 4.0f);
            const auto strip = hintStrip().toFloat();
            g.setColour (panel);
            g.fillRoundedRectangle (strip, 5.0f);
            g.setColour (accent);
            g.drawRoundedRectangle (strip.reduced (0.5f), 5.0f, 1.0f);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawFittedText ("Nothing plays these chords. Click: Pitch A follows them", strip.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
            const int sel = getSelectedBlock();
            if (const auto b = blockBounds (sel); hasEditButton (b)) // over the strip and its veil: it still works
                paintEditButton (g, b);
        }
    }

    // The chords are heard when the voice plays whole chords or a pitch lane reads chord notes; with Notes and both lanes on Scale
    // the chord row changes nothing in the output.
    bool chordsAreHeard() const
    {
        return casal::ui::chordsAreHeard (pattern().playedSnapshot());
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int edge = edgeAt (e.position);
        const bool onEditButton = edge < 0 && overEdit (e.position);
        if (edge != hoverEdge || onEditButton != hoverEdit)
        {
            hoverEdge = edge;
            hoverEdit = onEditButton;
            setMouseCursor (hoverEdge >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if ((hoverEdge >= 0 || hoverEdit) && dragBlock < 0)
        {
            hoverEdge = -1;
            hoverEdit = false;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (overEdit (e.position) || overHint (e.getPosition()))
            return; // two clicks on a button
        if (const int edge = edgeAt (e.position); edge >= 0)
        {
            dragBlock = -1;
            dragPixelsPerStep = 0.0f;
            pattern().setChordSteps (edge, 0); // back to Default length
            repaint();
            return;
        }
        for (int i = 0; i < pattern().chordLength(); ++i)
            if (blockBounds (i).contains (e.position))
            {
                if (onOpenEdit)
                    onOpenEdit (i);
                return;
            }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (overEdit (e.position))
        {
            if (onEdit)
                onEdit (getSelectedBlock());
            return;
        }
        if (overHint (e.getPosition()))
        {
            pattern().editPitchMode (PitchA, PitchChord); // Play as: Chord notes
            repaint();
            return;
        }
        if (! e.mods.isPopupMenu())
        {
            if (const int edge = edgeAt (e.position); edge >= 0)
            {
                dragBlock = edge;
                dragStartX = e.position.x;
                dragPixelsPerStep = pixelsPerStep(); // freeze scale during the drag
                dragStartSteps = chordCellSteps (pattern(), edge);
                dragged = false;
                repaint();
                return;
            }
        }
        for (int i = 0; i < pattern().chordLength(); ++i)
        {
            const auto b = blockBounds (i);
            if (b.contains (e.position))
            {
                selectedBlock = i;
                if (onSelectBlock)
                    onSelectBlock (i);
                repaint();
                if (e.mods.isPopupMenu())
                {
                    if (onOpenEdit)
                        onOpenEdit (i);
                }
                else
                {
                    auditioningBlock = true;
                    if (onAuditionBlockStart)
                        onAuditionBlockStart (i);
                }
                return;
            }
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragBlock < 0 || dragPixelsPerStep <= 0.0f)
            return;
        if (dragBlock >= pattern().chordLength())
        {
            dragBlock = -1;
            dragPixelsPerStep = 0.0f;
            return;
        }
        const float dx = e.position.x - dragStartX;
        if (! dragged && std::abs (dx) < 3.0f)
            return;
        dragged = true;
        int target = dragStartSteps + (int) std::lround (dx / dragPixelsPerStep);
        if (e.mods.isShiftDown())
            target = std::clamp ((int) std::lround ((double) target / 4.0) * 4, 4, kMaxStepsPerChord);
        else
            target = std::clamp (target, 1, kMaxStepsPerChord);
        if (target != chordCellSteps (pattern(), dragBlock) || pattern().chordSteps (dragBlock) == 0)
        {
            pattern().setChordSteps (dragBlock, target);
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (auditioningBlock)
        {
            auditioningBlock = false;
            if (onAuditionBlockStop)
                onAuditionBlockStop();
        }
        if (dragBlock < 0)
            return;
        dragBlock = -1;
        dragPixelsPerStep = 0.0f;
        hoverEdge = edgeAt (e.position);
        setMouseCursor (hoverEdge >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

private:
    // "Nothing plays these chords": over the middle of the lane, only while no lane reads it.
    juce::Rectangle<int> hintStrip() const
    {
        const int side = getWidth() / 5;
        return { side, getHeight() - 27, getWidth() - side * 2, 22 };
    }
    bool overHint (juce::Point<int> pos) const { return ! chordsAreHeard() && hintStrip().contains (pos); }

    // The button of the selected chord: "Edit", or a pencil when the block is narrow. It rises while the strip above takes its place.
    static bool hasEditButton (const juce::Rectangle<float>& b) { return b.getWidth() >= 30.0f; }
    static bool narrowEdit (const juce::Rectangle<float>& b) { return b.getWidth() < 110.0f; }
    juce::Rectangle<float> editBounds (const juce::Rectangle<float>& b) const
    {
        const float w = narrowEdit (b) ? 21.0f : 42.0f;
        const float bottom = chordsAreHeard() ? b.getBottom() - 6.0f : (float) hintStrip().getY() - 1.0f;
        return { b.getRight() - w - (narrowEdit (b) ? 5.0f : 7.0f), bottom - 20.0f, w, 20.0f };
    }
    bool overEdit (juce::Point<float> pos) const
    {
        const auto b = blockBounds (getSelectedBlock());
        return hasEditButton (b) && editBounds (b).contains (pos);
    }
    void paintEditButton (juce::Graphics& g, const juce::Rectangle<float>& block) const
    {
        const auto r = editBounds (block);
        g.setColour (cell);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (editing ? accent : accent.withAlpha (hoverEdit ? 0.30f : 0.16f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (accent);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
        g.setColour (editing ? bg : ink);
        if (! narrowEdit (block))
        {
            g.setFont (juce::FontOptions (12.4f, juce::Font::bold));
            g.drawText ("Edit", r.toNearestInt(), juce::Justification::centred, false);
            return;
        }
        juce::Path pencil; // a body and its point, turned 45 degrees
        pencil.addRectangle (-1.8f, -6.0f, 3.6f, 8.5f);
        pencil.addTriangle (-1.8f, 3.2f, 1.8f, 3.2f, 0.0f, 6.6f);
        g.fillPath (pencil, juce::AffineTransform::rotation (juce::MathConstants<float>::pi * 0.25f).translated (r.getCentreX(), r.getCentreY()));
    }

    juce::Rectangle<int> stage() const { return getLocalBounds(); }

    // Steps drawn across the stage: 32, or the whole cycle when it is longer. Frozen while dragging a block edge.
    float pixelsPerStep() const
    {
        if (dragBlock >= 0 && dragPixelsPerStep > 0.0f)
            return dragPixelsPerStep;
        return (float) stage().getWidth() / (float) std::max<long long> (kMaxSteps, chordLaneSteps (pattern()));
    }

    // Index of the block whose right resize handle sits under `pos`, or -1.
    int edgeAt (juce::Point<float> pos) const
    {
        const auto s = stage();
        if (pos.y < (float) s.getY() || pos.y > (float) s.getBottom())
            return -1;
        const int len = pattern().chordLength();
        for (int i = 0; i < len; ++i)
        {
            const auto b = blockBounds (i);
            const float left = b.getRight() - std::min (7.0f, b.getWidth() * 0.4f);
            const float right = b.getRight() + 1.5f;
            if (pos.x >= left && pos.x <= right && pos.x <= (float) s.getRight() + 2.0f)
                return i;
        }
        return -1;
    }

    // Each block is as wide as its own steps: chords of different lengths sit side by side.
    juce::Rectangle<float> blockBounds (int i) const
    {
        const auto s = stage();
        int before = 0;
        for (int c = 0; c < i; ++c)
            before += chordCellSteps (pattern(), c);
        const float w = pixelsPerStep() * (float) chordCellSteps (pattern(), i);
        return { (float) s.getX() + pixelsPerStep() * (float) before + 1.0f, (float) s.getY(), w - 2.0f, (float) s.getHeight() };
    }

    uint64_t signature() const
    {
        uint64_t h = 1469598103934665603ull;
        const auto mix = [&h] (int v) { h = (h ^ (uint64_t) (v + 1)) * 1099511628211ull; };
        mix (pattern().getRoot()); mix (pattern().getMode()); mix (pattern().getHarmonize()); mix (pattern().getShape());
        mix (pattern().stepsPerChord()); mix (pattern().chordLength());
        for (int i = 0; i < kMaxChords; ++i)
        {
            mix (pattern().chordDegree (i));
            mix (pattern().chordQuality (i));
            mix (pattern().chordSteps (i));
        }
        return h;
    }

    PatternBank& bank;
    Pattern& pattern() const { return bank.current(); } // the active pattern: what plays and what the editor shows
    const QualityTable* table;
    int playPos = -1;
    uint64_t lastSignature = 0;

    int selectedBlock = 0;
    bool editing = false, hoverEdit = false;
    bool auditioningBlock = false;
    int hoverEdge = -1, dragBlock = -1, dragStartSteps = 0;
    float dragStartX = 0.0f, dragPixelsPerStep = 0.0f;
    bool dragged = false;
};
} // namespace casal::ui
