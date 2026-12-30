#pragma once

// The Chord lane (docs/CASAL.md §4 bis; layout chosen by the user: named blocks). One block per chord, as wide as its steps,
// with the roman numeral on top and the chord as played below. Click a block: its degree and quality. The lane shows its own
// cycle from step 0, like every other lane; the scale is the grid's (a step is as wide as in the lanes below) unless the cycle
// is longer than 32 steps, then the whole cycle is squeezed in.
#include "CasalChords.h"
#include "CasalChordAnalysis.h"
#include "CasalLookAndFeel.h"
#include "CasalPattern.h"

namespace casal::ui
{
class ChordLaneView : public juce::Component
{
public:
    explicit ChordLaneView (PatternBank& b) : bank (b), table (&factoryQualities())
    {
        length.setSliderStyle (juce::Slider::IncDecButtons);
        length.setRange (1, kMaxChords, 1);
        length.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
        length.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 28, 22);
        length.setTooltip ("Number of chords in the progression");
        length.setValue (pattern().chordLength(), juce::dontSendNotification);
        length.onValueChange = [this] { pattern().setChordLength ((int) length.getValue()); repaint(); };
        addAndMakeVisible (length);
    }

    // The qualities the chord names and the quality menu come from (the instance's library, C26). The pointer must outlive the view.
    void setTable (const QualityTable* newTable)
    {
        table = newTable;
        repaint();
    }

    // The chord the user is playing, named ("Dm7/F", "?" when the table has no name for it); empty = nothing held.
    void setHeldName (const juce::String& name)
    {
        if (name != heldName)
        {
            heldName = name;
            repaint (0, 0, kHeaderWidth, getHeight());
        }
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

    std::function<void (int)> onSelectBlock;
    std::function<void (int)> onAuditionBlockStart;
    std::function<void ()> onAuditionBlockStop;

#if CASAL_UI_SNAPSHOT
    void openMenuForSnapshot (int cellIndex)
    {
        setSelectedBlock (cellIndex);
        openMenu (cellIndex);
    }
    juce::Rectangle<float> blockBoundsForSnapshot (int i) const { return blockBounds (i); }
    juce::Rectangle<float> menuIconBoundsForSnapshot (int i) const { return menuIconBounds (blockBounds (i)); }
    void setHoverForSnapshot (int block, int menuBlock)
    {
        hoverBlock = block;
        hoverMenuBlock = menuBlock;
        repaint();
    }
#endif

    // Editor timer: the playing global step (-1 stopped). Repaints when the playing chord or anything shown changes.
    void tick (long long globalStep)
    {
        const int len = pattern().chordLength();
        if ((int) length.getValue() != len)
            length.setValue (len, juce::dontSendNotification);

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

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 4);
        auto tail = r.removeFromRight (kTailWidth);
        length.setBounds (tail.getX() + 2, r.getY() + 2, tail.getWidth() - 4, 24); // the Progression button goes below (the editor places it)
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
        g.setColour (ink);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("Chord", 10, 6, kHeaderWidth - 12, 18, juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (juce::FontOptions (10.0f));
        if (heldName.isNotEmpty()) // what the user is playing (Chord follow, Capture), named
        {
            g.setColour (accent);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 ("\xe2\x99\xaa ") + heldName, 10, 22, kHeaderWidth - 12, 14, juce::Justification::centredLeft);
        }
        else
        {
            if (! chordsAreHeard())
                g.setColour (accent); // the chords sound in nothing: said again in the strip over the stage
            g.drawText (! chordsAreHeard() ? "not heard" : pattern().getHarmonize() == FixedShape ? "same shape" : "in key", 10, 22, kHeaderWidth - 12, 14,
                        juce::Justification::centredLeft);
        }
        g.setColour (line);
        g.fillRect (kHeaderWidth, 0, 1, getHeight());

        const int len = pattern().chordLength();
        const auto area = stage();
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (area);
            int start = 0; // first step of chord i
            for (int i = 0; i < len; ++i)
            {
                const auto b = blockBounds (i);
                const int steps = chordCellSteps (pattern(), i);
                const bool playing = playPos >= start && playPos < start + steps;
                start += steps;
                g.setColour (cell);
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (isChromaticDegree (pattern().chordDegree (i)) ? accent.withAlpha (0.75f) : melodyA.withAlpha (0.22f));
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
                    g.setColour (accent.withAlpha (0.65f));
                    g.drawRoundedRectangle (b.reduced (0.75f), 4.0f, 1.25f);
                }

                if ((i == hoverBlock || i == getSelectedBlock()) && b.getWidth() >= 44.0f)
                {
                    const auto mb = menuIconBounds (b);
                    g.setColour (i == hoverMenuBlock ? accent : bg.withAlpha (0.55f));
                    g.fillRoundedRectangle (mb, 3.0f);
                    g.setColour (i == hoverMenuBlock ? bg : dim);
                    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x8b\xaf"), mb.toNearestInt(), juce::Justification::centred, false);
                }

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
                auto text = b.reduced (5.0f, 3.0f);
                auto topRow = text.removeFromTop (text.getHeight() * 0.55f);
                if (b.getWidth() >= 52.0f)
                {
                    const bool customSteps = pattern().chordSteps (i) > 0;
                    const auto badge = topRow.removeFromRight (22.0f);
                    g.setColour (customSteps ? accent : dim);
                    g.setFont (juce::FontOptions (10.5f, customSteps ? juce::Font::bold : juce::Font::plain));
                    g.drawText (juce::String (steps), badge.toNearestInt(), juce::Justification::centredRight, false);
                }
                g.setColour (ink);
                g.setFont (juce::FontOptions (b.getWidth() < 44.0f ? 12.0f : 15.0f, juce::Font::bold));
                g.drawText (juce::String::fromUTF8 (label.roman.c_str()), topRow.toNearestInt(),
                            juce::Justification::centredLeft, true);
                g.setColour (melodyA);
                g.setFont (juce::FontOptions (11.0f));
                g.drawText (juce::String::fromUTF8 (label.name.c_str()), text.toNearestInt(), juce::Justification::centredLeft, true);
            }

            // The rest of the stage (the cycle is shorter than 32 steps): the same dim cells as a short lane.
            const auto end = blockBounds (len - 1).getRight();
            if (end < (float) area.getRight() - 2.0f)
            {
                g.setColour (cellOff);
                g.fillRoundedRectangle ((float) end + 2.0f, (float) area.getY(), (float) area.getRight() - end - 2.0f,
                                        (float) area.getHeight(), 4.0f);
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
            g.fillRoundedRectangle (strip, 4.0f);
            g.setColour (accent);
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText ("No lane reads these chords. Click here to make Pitch A follow them.", strip, juce::Justification::centred);
        }
    }

    // The chords are heard when the voice plays whole chords or a pitch lane reads chord notes; with Notes and both lanes on Scale
    // the chord row changes nothing in the output.
    bool chordsAreHeard() const
    {
        return pattern().getVoiceMode() == VoiceChord || pattern().getPitchMode (PitchA) == PitchChord || pattern().getPitchMode (PitchB) == PitchChord;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int edge = edgeAt (e.position);
        int blk = -1, menuBlk = -1;
        if (edge < 0)
        {
            for (int i = 0; i < pattern().chordLength(); ++i)
            {
                const auto b = blockBounds (i);
                if (b.contains (e.position))
                {
                    blk = i;
                    if (b.getWidth() >= 44.0f && menuIconBounds (b).contains (e.position))
                        menuBlk = i;
                    break;
                }
            }
        }
        if (edge != hoverEdge || blk != hoverBlock || menuBlk != hoverMenuBlock)
        {
            hoverEdge = edge;
            hoverBlock = blk;
            hoverMenuBlock = menuBlk;
            setMouseCursor (hoverEdge >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if ((hoverEdge >= 0 || hoverBlock >= 0 || hoverMenuBlock >= 0) && dragBlock < 0)
        {
            hoverEdge = -1;
            hoverBlock = -1;
            hoverMenuBlock = -1;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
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
                openMenu (i);
                return;
            }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! chordsAreHeard() && hintStrip().contains (e.getPosition()))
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
                const bool hitMenuIcon = b.getWidth() >= 44.0f && menuIconBounds (b).contains (e.position);
                if (e.mods.isPopupMenu() || hitMenuIcon)
                {
                    openMenu (i);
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
    static constexpr int kHeaderWidth = 104, kTailWidth = 122;

    juce::Rectangle<int> hintStrip() const { return stage().removeFromBottom (22).reduced (6, 2); }

    juce::Rectangle<int> stage() const
    {
        return { kHeaderWidth + 4, 4, getWidth() - kHeaderWidth - kTailWidth - 12, getHeight() - 8 };
    }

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

    // Degrees at the top (one click), qualities in a submenu. Only the degrees of the scale are offered.
    void openMenu (int cellIndex)
    {
        const int degree = pattern().chordDegree (cellIndex), quality = pattern().chordQuality (cellIndex);
        const int degrees = std::min (scaleDef (pattern().getMode()).size, kMaxChordDegree + 1);

        juce::PopupMenu menu;
        for (int d = 0; d < degrees; ++d)
        {
            const auto label = chordLabel (*table, pattern().getRoot(), pattern().getMode(), d, quality, pattern().getHarmonize(),
                                           pattern().getShape(), prefersFlats (pattern().getRoot(), pattern().getMode()));
            menu.addItem (1 + d, juce::String::fromUTF8 ((label.roman + "     " + label.name).c_str()), true, d == degree);
        }

        // Borrowed chords (modal interchange) and secondary dominants / subV in a clean submenu  so 1-click diatonic degrees stay uncluttered.
        const auto borrowedOpts = analysis::borrowedMenuOptions (pattern().snapshot(), cellIndex, *table);
        if (! borrowedOpts.empty())
        {
            juce::PopupMenu borrowedMenu;
            bool addedModal = false, addedSecondary = false;
            for (size_t i = 0; i < borrowedOpts.size(); ++i)
            {
                const auto& opt = borrowedOpts[i];
                if (! opt.secondary && ! addedModal)
                {
                    borrowedMenu.addSectionHeader ("Modal interchange");
                    addedModal = true;
                }
                else if (opt.secondary && ! addedSecondary)
                {
                    if (addedModal)
                        borrowedMenu.addSeparator();
                    borrowedMenu.addSectionHeader ("Secondary dominants / subV");
                    addedSecondary = true;
                }
                const bool active = opt.degree == degree && opt.quality == quality;
                borrowedMenu.addItem (kBorrowedBase + (int) i,
                                      juce::String::fromUTF8 ((opt.roman + "     " + opt.name).c_str()), true, active);
            }
            menu.addSeparator();
            menu.addSubMenu ("Borrowed / Secondary", borrowedMenu);
        }
        menu.addSeparator();

        juce::PopupMenu qualities;
        qualities.addItem (kQualityBase, pattern().getHarmonize() == FixedShape ? "Follow the mode (same shape)" : "Follow the mode (in key)", true,
                           quality == 0);
        qualities.addSeparator();
        for (int q = 0; q < table->size; ++q)
            qualities.addItem (kQualityBase + 1 + q, juce::String::fromUTF8 (table->items[(size_t) q].name.c_str()), true,
                               quality == q + 1);
        menu.addSubMenu ("Quality", qualities);

        // How long the chord lasts: the lane's default, the usual lengths, or any length 1-64 via Other...
        juce::PopupMenu lengths;
        const int own = pattern().chordSteps (cellIndex);
        lengths.addItem (kLengthBase, "Default (" + juce::String (pattern().stepsPerChord()) + " steps)", true, own == 0);
        lengths.addSeparator();
        bool listed = own == 0;
        for (const int n : kChordLengths)
        {
            lengths.addItem (kLengthBase + n, juce::String (n) + (n == 1 ? " step" : " steps"), true, own == n);
            listed = listed || own == n;
        }
        if (! listed)
            lengths.addItem (kLengthBase + own, juce::String (own) + " steps", true, true);
        lengths.addSeparator();
        lengths.addItem (kLengthOther, "Other...");
        menu.addSubMenu ("Length", lengths);

        // Other chords for this cell: diatonic substitutions at the top, borrowed / secondary grouped in a clean submenu.
        const auto suggestions = analysis::substitutions (pattern().snapshot(), cellIndex, *table);
        if (! suggestions.empty())
        {
            juce::PopupMenu suggest;
            juce::PopupMenu suggestBorrowed;
            int diatonicCount = 0, borrowedCount = 0;
            for (size_t i = 0; i < suggestions.size(); ++i)
            {
                if (suggestions[i].borrowed)
                {
                    suggestBorrowed.addItem (kSuggestBase + (int) i, juce::String::fromUTF8 (suggestions[i].label.c_str()));
                    ++borrowedCount;
                }
                else
                {
                    suggest.addItem (kSuggestBase + (int) i, juce::String::fromUTF8 (suggestions[i].label.c_str()));
                    ++diatonicCount;
                }
            }
            if (borrowedCount > 0)
            {
                if (diatonicCount > 0)
                    suggest.addSeparator();
                suggest.addSubMenu ("Borrowed / Secondary", suggestBorrowed);
            }
            menu.addSubMenu ("Suggest", suggest);
        }

        // Structural block edits: insert, duplicate block/progression, move left/right, delete.
        const int len = pattern().chordLength();
        juce::PopupMenu blockMenu;
        blockMenu.addItem (kBlockInsertBefore, "Insert before", len < kMaxChords);
        blockMenu.addItem (kBlockInsertAfter, "Insert after", len < kMaxChords);
        blockMenu.addSeparator();
        blockMenu.addItem (kBlockDup, "Duplicate block", len < kMaxChords);
        blockMenu.addItem (kBlockDupAll, "Duplicate progression (x2)", len * 2 <= kMaxChords);
        blockMenu.addSeparator();
        blockMenu.addItem (kBlockMoveLeft, "Move left", cellIndex > 0);
        blockMenu.addItem (kBlockMoveRight, "Move right", cellIndex + 1 < len);
        blockMenu.addSeparator();
        blockMenu.addItem (kBlockDelete, "Delete block", len > 1);
        menu.addSeparator();
        menu.addSubMenu ("Block", blockMenu);

        auto menuOpts = juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (blockBounds (cellIndex).toNearestInt()));
#if CASAL_UI_SNAPSHOT
        if (auto* top = getTopLevelComponent())
            menuOpts = menuOpts.withParentComponent (top);
#endif
        menu.showMenuAsync (menuOpts,
                            [safe = juce::Component::SafePointer<ChordLaneView> (this), cellIndex, suggestions, borrowedOpts] (int result)
                            {
                                if (safe == nullptr || result == 0)
                                    return;
                                auto& p = safe->pattern();
                                if (result == kLengthOther)
                                {
                                    safe->askLengthDialog (cellIndex);
                                    return;
                                }
                                if (result >= kBorrowedBase && result < kBorrowedBase + (int) borrowedOpts.size())
                                {
                                    const auto& opt = borrowedOpts[(size_t) (result - kBorrowedBase)];
                                    p.setChord (cellIndex, opt.degree, opt.quality);
                                    safe->repaint();
                                    return;
                                }
                                if (result >= kBlockBase)
                                {
                                    auto snap = p.snapshot();
                                    bool ok = false;
                                    if (result == kBlockInsertBefore)
                                        ok = insertChord (snap, cellIndex);
                                    else if (result == kBlockInsertAfter)
                                        ok = insertChord (snap, cellIndex + 1);
                                    else if (result == kBlockDup)
                                        ok = duplicateChords (snap, cellIndex, 1);
                                    else if (result == kBlockDupAll)
                                        ok = duplicateChords (snap, 0, snap.chordLength);
                                    else if (result == kBlockMoveLeft)
                                        ok = moveChord (snap, cellIndex, cellIndex - 1);
                                    else if (result == kBlockMoveRight)
                                        ok = moveChord (snap, cellIndex, cellIndex + 1);
                                    else if (result == kBlockDelete)
                                        ok = removeChord (snap, cellIndex);
                                    if (ok)
                                    {
                                        p.load (snap);
                                        safe->length.setValue (p.chordLength(), juce::dontSendNotification);
                                        safe->repaint();
                                    }
                                    return;
                                }
                                if (result >= kSuggestBase && result < kSuggestBase + (int) suggestions.size())
                                    p.setChord (cellIndex, suggestions[(size_t) (result - kSuggestBase)].degree, suggestions[(size_t) (result - kSuggestBase)].quality);
                                else if (result >= kLengthBase)
                                    p.setChordSteps (cellIndex, result - kLengthBase);
                                else if (result >= kQualityBase)
                                    p.setChord (cellIndex, p.chordDegree (cellIndex), result - kQualityBase);
                                else
                                    p.setChord (cellIndex, result - 1, p.chordQuality (cellIndex));
                                safe->repaint();
                            });
    }

    void askLengthDialog (int cellIndex)
    {
        auto* window = new juce::AlertWindow ("Chord length", "Duration of this chord in steps (1 to " + juce::String (kMaxStepsPerChord) + ").",
                                              juce::MessageBoxIconType::NoIcon);
        window->addTextEditor ("steps", juce::String (chordCellSteps (pattern(), cellIndex)));
        window->getTextEditor ("steps")->setInputRestrictions (2, "0123456789");
        window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<ChordLaneView> (this), window, cellIndex] (int r)
        {
            if (r == 1 && safe != nullptr && cellIndex < safe->pattern().chordLength())
            {
                const int n = window->getTextEditorContents ("steps").trim().getIntValue();
                if (n >= 1 && n <= kMaxStepsPerChord)
                {
                    safe->pattern().setChordSteps (cellIndex, n);
                    safe->repaint();
                }
            }
        }), true);
    }

    static constexpr int kQualityBase = 100, kLengthBase = 300, kLengthOther = 500, kSuggestBase = 700, kBlockBase = 900, kBorrowedBase = 1100;
    static constexpr int kBlockInsertBefore = kBlockBase + 1, kBlockInsertAfter = kBlockBase + 2,
                         kBlockDup = kBlockBase + 3, kBlockDupAll = kBlockBase + 4,
                         kBlockMoveLeft = kBlockBase + 5, kBlockMoveRight = kBlockBase + 6, kBlockDelete = kBlockBase + 7;
    static constexpr int kChordLengths[] = { 1, 2, 4, 8, 12, 16, 24, 32, 48, 64 };

    PatternBank& bank;
    Pattern& pattern() const { return bank.current(); } // the active pattern: what plays and what the editor shows
    const QualityTable* table;
    juce::Slider length;
    int playPos = -1;
    juce::String heldName;
    uint64_t lastSignature = 0;
    static juce::Rectangle<float> menuIconBounds (const juce::Rectangle<float>& b)
    {
        return { b.getRight() - 22.0f, b.getBottom() - 18.0f, 18.0f, 15.0f };
    }

    int selectedBlock = 0;
    int hoverBlock = -1, hoverMenuBlock = -1;
    bool auditioningBlock = false;
    int hoverEdge = -1, dragBlock = -1, dragStartSteps = 0;
    float dragStartX = 0.0f, dragPixelsPerStep = 0.0f;
    bool dragged = false;
};
} // namespace casal::ui
