#pragma once

// The Harmony block (W5.4, C154): everything that decides the chords of the part, in one component that Compose and Lanes both show. From top to
// bottom: the key with its reach and the progression, each in its frame, and what writes, opens or shares the chords; the defaults of every chord,
// the lane of chords and what acts on the whole lane; and, one at a time, the row that edits the chosen chord (Edit) or the Palette. It writes the
// lane itself; the lists, the dialogs, the key of the song and the sound belong to the editor, which gives them as callbacks. Message thread only.
#include "CasalChordEdit.h"
#include "CasalChordLane.h"
#include "CasalHarmonyWidgets.h"
#include "CasalLaneView.h"
#include "CasalPaletteView.h"
#include "CasalSelector.h"

#include <array>
#include <functional>

namespace casal::ui
{
class HarmonyBlock : public juce::Component
{
public:
    static constexpr int kClosedHeight = 7 + 32 + 7 + 66 + 8;
    static constexpr int kEditHeight = 7 + 32;
    static constexpr int kPaletteHeight = 7 + 1 + 7 + PaletteView::kHeight;

    explicit HarmonyBlock (PatternBank& b) : bank (b), lane (b)
    {
        // The key and the progression.
        keySel.setCompact (22, 4, kNameFont);
        keySel.setHelp ("The key: the tonic and the scale in one. Click to choose one of the 12 tonics with any of the 34 scales. Every chord and note follows it.",
                        "Down a semitone. The scale stays", "Up a semitone. The scale stays");
        keySel.onStep = [this] (int d) { call (onKeyStep, d); };
        keySel.onOpen = [this] { call (onKeyOpen); };
        keyScope.setTooltip ("What a change of key reaches. Whole song: the parts in this key take the new one, and the parts in another key move by the same distance. "
                             "This part: the others keep theirs. With Link, the other instances of the song follow.");
        keyScope.onChoose = [this] (int index) { call (onKeyScope, index == 0); };
        keys.onNote = [this] (int pc) { call (onKeyNote, pc); };
        keys.onRelease = [this] { call (onSilence); };
        progressionSel.setCompact (22, 4, kNameFont);
        progressionSel.setHelp ("The progression in the chord lane (dimmed when the lane is your own). Click to browse the progressions and replace the chord lane with one. The scale it suggests is shown but never applied. Undo takes it back.",
                                "The previous progression of the list the browser shows (with its search and tags)",
                                "The next progression of the list the browser shows (with its search and tags)");
        progressionSel.onStep = [this] (int d) { call (onProgressionStep, d); };
        progressionSel.onOpen = [this] { call (onProgressionOpen); };
        saveButton.setTooltip ("Save these chords as a progression in your data folder, to pick it from the list");
        saveButton.onClick = [this] { call (onProgressionSave); };

        // What writes, opens and shares the chords.
        captureButton.setTooltip ("Play chords on the input: each one you let go of is written into the chord lane as the next chord (degree and "
                                  "type in the scale of the part). Stops at 64 chords or when you click again. A chord with no name is skipped.");
        captureButton.onClick = [this] { call (onCapture, ! capturing); };
        fromMidiButton.setTooltip ("Detect the key and the chords of a .mid file. You see them before anything is written");
        fromMidiButton.onClick = [this] { call (onFromMidi); };
        paletteButton.setTooltip ("Show or hide the Chord Palette: chords of the key, borrowed ones and ideas from the chosen chord");
        paletteButton.onClick = [this] { setPaletteOpen (! paletteOpen); };
        bindButton.setTooltip ("MIDI Bind (one-finger chords): the white keys from C2 play the cards of the Palette, in its order. Works with Voice and Capture");
        bindButton.onClick = [this]
        {
            const bool on = ! bank.getBindOn();
            if (on)
                setPaletteOpen (true); // the cards are what the keys play
            call (onBind, on);
            refresh();
        };
        ownButton.onClick = [this] { call (onOwnChords); refresh(); };

        // The defaults of every chord.
        for (auto* sel : { &typeSel, &lengthSel })
            sel->setCompact (18, 3, kSmallNameFont);
        typeSel.setHelp ("The type of every chord without its own. In key: each degree gives its natural chord (major, minor, diminished). Or one type that moves in parallel to every degree.",
                         "The previous type", "The next type");
        typeSel.onStep = [this] (int d)
        {
            auto s = pattern().snapshot();
            chordedit::setDefaultType (s, chordedit::steppedDefaultType (chordedit::defaultType (s), table->size, d));
            write (s);
        };
        typeSel.onOpen = [this] { call (onTypeOpen); };
        lengthSel.setHelp ("The length in steps of every chord without its own. The harmony drifts against the lanes when it does not divide them.",
                           "One step less per chord", "One step more per chord");
        lengthSel.onStep = [this] (int d)
        {
            pattern().setStepsPerChord (juce::jlimit (1, kMaxStepsPerChord, pattern().stepsPerChord() + d));
            changed();
        };
        lengthSel.onOpen = [this] { call (onLengthOpen); };

        // The lane and what acts on all of it.
        lane.onSelectBlock = [this] (int) { refresh(); };
        lane.onEdit = [this] (int) { setEditOpen (! editOpen); };
        lane.onOpenEdit = [this] (int) { setEditOpen (true); };
        lane.onAuditionBlockStart = [this] (int cell)
        {
            if (cell >= 0 && cell < pattern().chordLength())
                call (onAudition, pattern().chordDegree (cell), pattern().chordQuality (cell), cell - 1);
        };
        lane.onAuditionBlockStop = [this] { call (onSilence); };
        fewerButton.setTooltip ("One chord less, from the end");
        moreButton.setTooltip ("One chord more, at the end");
        doubleButton.setTooltip ("Duplicate the progression after itself");
        rotateBackButton.setTooltip ("Rotate the chords back: the second one comes first");
        rotateButton.setTooltip ("Rotate the chords forward: the last one comes first");
        fewerButton.onClick = [this] { setCount (pattern().chordLength() - 1); };
        moreButton.onClick = [this] { setCount (pattern().chordLength() + 1); };
        for (auto* b2 : { &fewerButton, &moreButton })
            b2->setRepeatSpeed (400, 90);
        doubleButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return duplicateChords (s, 0, s.chordLength) ? sel : -1; }); };
        rotateBackButton.onClick = [this] { rotate (-1); };
        rotateButton.onClick = [this] { rotate (1); };

        // The row of the chosen chord.
        for (size_t i = 0; i < typeButtons.size(); ++i)
        {
            auto& b2 = typeButtons[i];
            b2.onPress = [this, i] { call (onAudition, pattern().chordDegree (selected()), typeValues[i], selected() - 1); };
            b2.onRelease = [this] { call (onSilence); };
            b2.onClick = [this, i]
            {
                pattern().setChord (selected(), pattern().chordDegree (selected()), typeValues[i]);
                changed();
            };
        }
        typeButtons[0].setTooltip ("Auto: the chord follows Type, the default of the lane");
        allTypesButton.setTextColour (dim);
        allTypesButton.setTooltip ("Every type, in a list");
        allTypesButton.onClick = [this] { call (onChordTypeOpen, selected()); };
        chordLengthSel.setCompact (18, 3, kSmallNameFont);
        chordLengthSel.setHelp ("How long this chord lasts. Default: as long as Length says. Also: drag the right edge of its block, or double-click it to go back to the default.",
                                "One step less", "One step more");
        chordLengthSel.onStep = [this] (int d)
        {
            pattern().setChordSteps (selected(), juce::jlimit (1, kMaxStepsPerChord, chordCellSteps (pattern(), selected()) + d));
            changed();
        };
        chordLengthSel.onOpen = [this] { call (onChordLengthOpen, selected()); };
        beforeButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return insertChord (s, sel) ? sel : -1; }); };
        afterButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return insertChord (s, sel + 1) ? sel + 1 : -1; }); };
        duplicateButton.setTooltip ("Duplicate this chord after itself");
        duplicateButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return duplicateChords (s, sel, 1) ? sel + 1 : -1; }); };
        leftButton.setTooltip ("Move this chord left");
        rightButton.setTooltip ("Move this chord right");
        leftButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return moveChord (s, sel, sel - 1) ? sel - 1 : -1; }); };
        rightButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return moveChord (s, sel, sel + 1) ? sel + 1 : -1; }); };
        deleteButton.setTextColour (juce::Colour (0xffff9aa5));
        deleteButton.setTooltip ("Delete this chord");
        deleteButton.onClick = [this] { edit ([] (Snapshot& s, int sel) { return removeChord (s, sel) ? std::max (0, sel - 1) : -1; }); };
        closeButton.setTooltip ("Close the row of the chord");
        closeButton.onClick = [this] { setEditOpen (false); };

        cardsView.onAuditionStart = [this] (const palette::Card& card) { call (onAudition, card.degree, card.quality, selected()); };
        cardsView.onAuditionStop = [this] { call (onSilence); };
        cardsView.onAdd = [this] (const palette::Card& card)
        {
            edit ([&card] (Snapshot& s, int sel) { return insertChord (s, sel + 1, (uint8_t) card.degree, (uint8_t) card.quality) ? sel + 1 : -1; });
        };
        cardsView.onReplace = [this] (const palette::Card& card)
        {
            pattern().setChord (selected(), card.degree, card.quality);
            changed();
        };
        cardsView.onTabChanged = [this] { refresh(); };

        for (auto* c : std::initializer_list<juce::Component*> { &keySel, &keyScope, &keys, &progressionSel, &saveButton, &captureButton, &fromMidiButton,
                                                                 &paletteButton, &bindButton, &ownButton, &typeSel, &lengthSel, &lane, &fewerButton, &moreButton,
                                                                 &doubleButton, &rotateBackButton, &rotateButton })
            addAndMakeVisible (*c);
        for (auto* c : editRow())
            addChildComponent (*c);
        addChildComponent (cardsView);
        refresh();
    }

    // What the editor does for the block.
    std::function<void (int)> onKeyStep, onKeyNote, onProgressionStep, onChordTypeOpen, onChordLengthOpen;
    std::function<void()> onKeyOpen, onSilence, onProgressionOpen, onProgressionSave, onFromMidi, onOwnChords, onTypeOpen, onLengthOpen;
    std::function<void (bool)> onKeyScope, onCapture, onBind;
    std::function<void (int, int, int)> onAudition;  // degree, quality, the chord before it in the lane (-1 = none)
    std::function<void()> onChanged;                 // the lane or its defaults were written here
    std::function<void()> onLayoutChanged;           // Edit or the Palette opened or closed: the block has another height
    std::function<void (const std::vector<palette::Card>&)> onCards; // the cards shown now, for MIDI Bind

    bool isPaletteOpen() const noexcept { return paletteOpen; }
    bool isEditOpen() const noexcept { return editOpen; }
    int height() const noexcept { return kClosedHeight + (editOpen ? kEditHeight : 0) + (paletteOpen ? kPaletteHeight : 0); }

    /** One of the two at most is open. */
    void setPaletteOpen (bool open) { setOpen (open ? false : editOpen, open); }
    void setEditOpen (bool open) { setOpen (open, open ? false : paletteOpen); }
    void closeBoth() { setOpen (false, false); }

    int selected() const { return lane.getSelectedBlock(); }
    void select (int cell)
    {
        lane.setSelectedBlock (cell);
        refresh();
    }

    /** Turns the lane one place (+1: the last chord comes first); the chosen chord goes with its own. */
    void rotate (int direction)
    {
        edit ([direction] (Snapshot& s, int sel) { return chordedit::rotateChords (s, direction) ? ((sel + direction) % s.chordLength + s.chordLength) % s.chordLength : -1; });
    }

    void setTable (const QualityTable* newTable)
    {
        table = newTable;
        lane.setTable (newTable);
        shownSignature = 0;
        refresh();
    }

    void setKeyScope (bool wholeSong) { keyScope.setChosen (wholeSong ? 0 : 1); }
    void setProgressionName (const juce::String& name, bool known) { progressionSel.setName (name, known); }

    /** `written` < 0 = waiting for the first chord. */
    void setCapturing (bool on, int written = -1)
    {
        capturing = on;
        captureButton.setLook (on ? HarmonyButton::Look::filled : HarmonyButton::Look::plain);
        captureButton.setButtonText (! on ? juce::String ("Capture") : written < 0 ? juce::String ("Listening") : juce::String (written) + " / " + juce::String (kMaxChords));
    }
    bool isCapturing() const noexcept { return capturing; }

    /** The editor's timer: the playing step (-1 = stopped) and the name of the chord held on the input ("" = none). */
    void tick (long long globalStep, const juce::String& held)
    {
        lane.tick (globalStep);
        if (held != heldName)
        {
            heldName = held;
            repaint (defaultsBox);
        }
        refresh();
    }

    /** Reads the part again, if anything the block shows has changed. */
    void refresh()
    {
        const auto snap = pattern().snapshot();
        const int sel = selected();
        const bool own = bank.getSongLink().ownHarmony, bind = bank.getBindOn();
        uint64_t h = 1469598103934665603ull;
        const auto mix = [&h] (int v) { h = (h ^ (uint64_t) (v + 1)) * 1099511628211ull; };
        for (const int v : { snap.root, snap.mode, snap.harmonize, snap.shape, snap.chordLength, snap.stepsPerChord, sel, (int) cardsView.activeTab(), table->size, (int) own, (int) bind })
            mix (v);
        for (int i = 0; i < snap.chordLength; ++i)
            for (const int v : { (int) snap.chordDegree[(size_t) i], (int) snap.chordQuality[(size_t) i], (int) snap.chordSteps[(size_t) i] })
                mix (v);
        if (h == shownSignature)
            return;
        shownSignature = h;

        keySel.setName (juce::String (tonicName (snap.root, snap.mode)) + juce::String::fromUTF8 (" \xc2\xb7 ") + scaleDef (snap.mode).name);
        keys.setKey (snap.root, snap.mode);
        bindButton.setLook (bind ? HarmonyButton::Look::filled : HarmonyButton::Look::plain);
        ownButton.setButtonText (own ? "Own chords" : "Shared chords");
        ownButton.setDot (own ? accent : melodyA);
        ownButton.setLook (own ? HarmonyButton::Look::tinted : HarmonyButton::Look::plain);
        ownButton.setTooltip (own ? "This track keeps its own chords. The key is still shared by Link. Click: follow the chords of the song"
                                  : "This track follows the chords of the song. Click: keep its own");

        const int type = chordedit::defaultType (snap);
        const auto typeName = [this] (int index) { return juce::String::fromUTF8 (chordedit::shortName (table->items[(size_t) (index - 1)]).c_str()); };
        const auto known = type > 0 && type <= table->size;
        typeSel.setName (type == 0 ? juce::String ("In key") : ! known ? juce::String ("Type...") : "All " + (typeName (type) == "maj" ? juce::String ("major") : typeName (type) == "min" ? juce::String ("minor") : typeName (type)),
                         type == 0 || known);
        lengthSel.setName (stepsText (snap.stepsPerChord));
        fewerButton.setEnabled (snap.chordLength > 1);
        moreButton.setEnabled (snap.chordLength < kMaxChords);
        doubleButton.setEnabled (snap.chordLength * 2 <= kMaxChords);
        rotateBackButton.setEnabled (snap.chordLength > 1);
        rotateButton.setEnabled (snap.chordLength > 1);

        // The row of the chosen chord.
        const auto common = chordedit::commonTypes (snap, sel, *table);
        const int ownType = snap.chordQuality[(size_t) sel];
        shownTypes = 0;
        const auto addType = [&] (int value, const juce::String& text)
        {
            if (shownTypes >= (int) typeButtons.size())
                return;
            auto& b2 = typeButtons[(size_t) shownTypes];
            typeValues[(size_t) shownTypes++] = value;
            b2.setButtonText (text);
            b2.setLook (value == ownType ? HarmonyButton::Look::filled : HarmonyButton::Look::plain);
        };
        addType (0, juce::String::fromUTF8 ("Auto \xc2\xb7 ") + (type == 0 || ! known ? juce::String ("in key") : typeName (type)));
        for (const int value : common)
            addType (value, typeName (value));
        const int steps = snap.chordSteps[(size_t) sel];
        chordLengthSel.setName (steps == 0 ? juce::String::fromUTF8 ("Default \xc2\xb7 ") + juce::String (snap.stepsPerChord) : stepsText (steps));
        const auto home = nameOf (snap, 0, 0);
        beforeButton.setButtonText ("+ " + home + " before");
        afterButton.setButtonText ("+ " + home + " after");
        beforeButton.setTooltip ("Insert " + home + " with the defaults before this chord");
        afterButton.setTooltip ("Insert " + home + " with the defaults after this chord");
        const bool room = snap.chordLength < kMaxChords;
        for (auto* b2 : { &beforeButton, &afterButton, &duplicateButton })
            b2->setEnabled (room);
        leftButton.setEnabled (sel > 0);
        rightButton.setEnabled (sel + 1 < snap.chordLength);
        deleteButton.setEnabled (snap.chordLength > 1);
        shownChord = nameOf (snap, snap.chordDegree[(size_t) sel], ownType);
        shownCount = snap.chordLength;

        auto cards = palette::buildTab (cardsView.activeTab(), snap, *table, sel);
        call (onCards, cards);
        cardsView.setShowBindKeys (bind);
        cardsView.setCards (std::move (cards), shownChord, room);
        resized();
        lane.repaint();
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 0).withTrimmedTop (7);
        placeTop (r.removeFromTop (32));
        r.removeFromTop (7);
        auto row = r.removeFromTop (66);
        const int extra = std::max (0, getWidth() - 1240);
        defaultsBox = row.removeFromLeft (168 + std::min (48, extra / 8));
        row.removeFromLeft (16);
        auto box = defaultsBox;
        captionBox = box.removeFromTop (16);
        box.removeFromTop (1);
        typeLabelBox = box.removeFromTop (22);
        typeSel.setBounds (typeLabelBox.withTrimmedLeft (43));
        box.removeFromTop (4);
        lengthLabelBox = box.removeFromTop (22);
        lengthSel.setBounds (lengthLabelBox.withTrimmedLeft (43));

        auto tail = row.removeFromRight (122).reduced (0, 3);
        row.removeFromRight (8);
        lane.setBounds (row);
        auto countRow = tail.removeFromTop (24);
        moreButton.setBounds (countRow.removeFromRight (26));
        countRow.removeFromRight (4);
        fewerButton.setBounds (countRow.removeFromRight (26));
        countBox = countRow;
        auto wholeRow = tail.removeFromBottom (24);
        const int w = (wholeRow.getWidth() - 8) / 3;
        doubleButton.setBounds (wholeRow.removeFromLeft (w));
        rotateButton.setBounds (wholeRow.removeFromRight (w));
        rotateBackButton.setBounds (wholeRow.withSizeKeepingCentre (w, 24));

        for (auto* c : editRow())
            c->setVisible (editOpen);
        for (int i = shownTypes; i < (int) typeButtons.size(); ++i)
            typeButtons[(size_t) i].setVisible (false);
        cardsView.setVisible (paletteOpen);
        r.removeFromTop (7);
        editBox = editOpen ? r.removeFromTop (32) : juce::Rectangle<int>();
        if (editOpen)
            placeEditRow (editBox.reduced (6, 4));
        if (paletteOpen)
        {
            separatorY = r.getY();
            r.removeFromTop (8);
            cardsView.setBounds (r.removeFromTop (PaletteView::kHeight));
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto card = getLocalBounds().toFloat();
        g.setColour (panel);
        g.fillRoundedRectangle (card, 8.0f);
        g.setColour (line);
        g.drawRoundedRectangle (card.reduced (0.5f), 8.0f, 1.0f);

        const auto caption = [&g] (const juce::String& text, juce::Rectangle<int> box, juce::Colour colour)
        {
            g.setColour (colour);
            g.setFont (juce::FontOptions (11.2f, juce::Font::bold));
            g.drawFittedText (text, box, juce::Justification::centredLeft, 1, 0.8f);
        };
        const auto quiet = dim.brighter (0.12f);
        caption ("HARMONY", titleBox, accent);
        for (const auto& frame : { keyFrame, progressionFrame })
        {
            g.setColour (juce::Colour (0xff181a20));
            g.fillRoundedRectangle (frame.toFloat(), 7.0f);
            g.setColour (juce::Colour (0xff333a47));
            g.drawRoundedRectangle (frame.toFloat().reduced (0.5f), 7.0f, 1.0f);
        }
        caption ("KEY", keyLabelBox, quiet);

        if (heldName.isNotEmpty()) // what the user is playing (Chord follow, Capture), named
            caption (juce::String::fromUTF8 ("\xe2\x99\xaa ") + heldName, captionBox, accent);
        else
            caption ("CHORD DEFAULTS", captionBox, quiet);
        g.setColour (dim);
        g.setFont (juce::FontOptions (12.4f));
        g.drawText ("Type", typeLabelBox, juce::Justification::centredLeft, false);
        g.drawText ("Length", lengthLabelBox, juce::Justification::centredLeft, false);
        g.setColour (line);
        g.fillRect (defaultsBox.getRight() + 8, defaultsBox.getY(), 1, defaultsBox.getHeight());

        const juce::String count (shownCount);
        const juce::Font countFont (juce::FontOptions (15.3f, juce::Font::bold));
        g.setColour (ink);
        g.setFont (countFont);
        g.drawText (count, countBox, juce::Justification::centredLeft, false);
        g.setColour (dim);
        g.setFont (juce::FontOptions (HarmonyButton::kFont));
        g.drawFittedText (shownCount == 1 ? "chord" : "chords", countBox.withTrimmedLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (countFont, count)) + 5),
                          juce::Justification::centredLeft, 1, 0.8f);

        if (editOpen)
        {
            g.setColour (accent.withAlpha (0.07f));
            g.fillRoundedRectangle (editBox.toFloat(), 6.0f);
            g.setColour (accent);
            g.drawRoundedRectangle (editBox.toFloat().reduced (0.5f), 6.0f, 1.0f);
            caption ("CHORD " + juce::String (selected() + 1), chordCaptionBox, accent);
            g.setColour (melodyA);
            g.setFont (juce::FontOptions (15.3f, juce::Font::bold));
            g.drawFittedText (shownChord, chordNameBox, juce::Justification::centredLeft, 1, 0.6f);
            g.setColour (dim);
            g.setFont (juce::FontOptions (HarmonyButton::kFont));
            g.drawText ("Length", chordLengthLabelBox, juce::Justification::centredRight, false);
            g.setColour (line);
            g.fillRect (editSeparatorX, editBox.getY() + 6, 1, 20);
        }
        if (paletteOpen)
        {
            g.setColour (line);
            g.fillRect (10, separatorY, getWidth() - 20, 1);
        }
    }

#if CASAL_UI_SNAPSHOT
    ChordLaneView& laneForSnapshot() { return lane; }
    PaletteView& paletteForSnapshot() { return cardsView; }
    HarmonyButton* buttonForSnapshot (const juce::String& textStart) // the visible one whose text begins so
    {
        for (auto* c : getChildren())
            if (auto* b2 = dynamic_cast<HarmonyButton*> (c); b2 != nullptr && b2->isVisible() && b2->getButtonText().startsWith (textStart))
                return b2;
        return nullptr;
    }
#endif

private:
    static constexpr float kNameFont = 13.0f, kSmallNameFont = 12.6f;

    Pattern& pattern() const { return bank.current(); }
    static juce::String stepsText (int n) { return juce::String (n) + (n == 1 ? " step" : " steps"); }
    juce::String nameOf (const Snapshot& s, int degree, int quality) const
    {
        return juce::String::fromUTF8 (chordLabel (*table, s.root, s.mode, degree, quality, s.harmonize, s.shape, prefersFlats (s.root, s.mode)).name.c_str());
    }

    template <typename Fn, typename... Args>
    static void call (const Fn& fn, Args&&... args)
    {
        if (fn)
            fn (std::forward<Args> (args)...);
    }

    void changed()
    {
        refresh();
        call (onChanged);
    }
    void write (const Snapshot& s)
    {
        pattern().load (s);
        changed();
    }

    /** Runs a change of the lane: it gives the chord chosen afterwards, or -1 when it did nothing. */
    void edit (const std::function<int (Snapshot&, int)>& change)
    {
        auto s = pattern().snapshot();
        const int next = change (s, selected());
        if (next < 0)
            return;
        pattern().load (s);
        lane.setSelectedBlock (next);
        changed();
    }

    void setCount (int count)
    {
        if (count < 1 || count > kMaxChords)
            return;
        pattern().setChordLength (count); // the cells beyond the end keep what they had: − and + again bring them back
        changed();
    }

    void setOpen (bool edits, bool cards)
    {
        if (edits == editOpen && cards == paletteOpen)
            return;
        editOpen = edits;
        paletteOpen = cards;
        lane.setEditing (edits);
        paletteButton.setButtonText (juce::String::fromUTF8 (cards ? "Palette \xe2\x96\xb4" : "Palette \xe2\x96\xbe"));
        paletteButton.setLook (cards ? HarmonyButton::Look::tinted : HarmonyButton::Look::plain);
        if (! cards)
            cardsView.clearPick();
        call (onLayoutChanged);
        resized();
        repaint();
    }

    std::vector<juce::Component*> editRow()
    {
        std::vector<juce::Component*> out { &allTypesButton, &chordLengthSel, &beforeButton, &afterButton, &duplicateButton, &leftButton, &rightButton, &deleteButton, &closeButton };
        for (auto& b2 : typeButtons)
            out.push_back (&b2);
        return out;
    }

    // The buttons take the width of their text; what is left goes to the names of the key and of the progression.
    void placeTop (juce::Rectangle<int> r)
    {
        constexpr int gap = 5, inner = 4, arrows = 2 * (22 + 4);
        titleBox = r.removeFromLeft (54);
        r.removeFromLeft (gap);
        const auto put = [&r] (juce::Component& c, int w) { c.setBounds (r.removeFromLeft (w).withSizeKeepingCentre (w, 24)); };
        const int captureW = std::max (captureButton.widthFor ("Capture"), captureButton.widthFor ("Listening")), midiW = fromMidiButton.idealWidth(),
                  paletteW = paletteButton.idealWidth(), bindW = bindButton.idealWidth(), ownW = ownButton.widthFor ("Shared chords"), saveW = saveButton.idealWidth (6);
        const int fixedKey = 5 + 24 + inner + arrows + inner + 150 + inner + 3 + KeyStrip::kWidth + 5, fixedProgression = 5 + arrows + inner + saveW + 5;
        const int names = r.getWidth() - (fixedKey + gap + fixedProgression + gap + captureW + gap + midiW + gap + paletteW + gap + bindW + gap + ownW);
        const int keyName = std::clamp (names * 52 / 100, 100, 210), progressionName = std::clamp (names - keyName, 100, 320);

        keyFrame = r.removeFromLeft (fixedKey + keyName);
        r.removeFromLeft (gap);
        progressionFrame = r.removeFromLeft (fixedProgression + progressionName);
        r.removeFromLeft (gap);
        put (captureButton, captureW);
        r.removeFromLeft (gap);
        put (fromMidiButton, midiW);
        r.removeFromLeft (gap);
        put (paletteButton, paletteW);
        r.removeFromLeft (gap);
        put (bindButton, bindW);
        ownButton.setBounds (r.removeFromRight (std::max (0, std::min (ownW, r.getWidth() - gap))).reduced (0, 4));

        r = keyFrame.reduced (5, 4);
        keyLabelBox = r.removeFromLeft (24);
        r.removeFromLeft (inner);
        put (keySel, arrows + keyName);
        r.removeFromLeft (inner);
        put (keyScope, 150);
        r.removeFromLeft (inner + 3);
        put (keys, KeyStrip::kWidth);
        r = progressionFrame.reduced (5, 4);
        put (progressionSel, arrows + progressionName);
        r.removeFromLeft (inner);
        put (saveButton, saveW);
    }

    void placeEditRow (juce::Rectangle<int> r)
    {
        const auto fromRight = [&r] (juce::Component& c, int w, int gap = 3) { c.setBounds (r.removeFromRight (w)); r.removeFromRight (gap); };
        fromRight (closeButton, 22);
        fromRight (deleteButton, deleteButton.idealWidth (6));
        fromRight (rightButton, 22);
        fromRight (leftButton, 22);
        fromRight (duplicateButton, duplicateButton.idealWidth (6));
        fromRight (afterButton, std::min (110, afterButton.idealWidth (6)));
        fromRight (beforeButton, std::min (118, beforeButton.idealWidth (6)), 5);
        editSeparatorX = r.getRight() - 1;
        r.removeFromRight (6);
        fromRight (chordLengthSel, 146, 5);
        chordLengthLabelBox = r.removeFromRight (46);
        r.removeFromRight (6);

        chordCaptionBox = r.removeFromLeft (58);
        chordNameBox = r.removeFromLeft (52);
        r.removeFromLeft (4);
        // The types take their width, or share what there is when the names are long.
        int wanted = allTypesButton.idealWidth (8);
        for (int i = 0; i < shownTypes; ++i)
            wanted += std::max (34, typeButtons[(size_t) i].idealWidth (8)) + 3;
        const float fit = std::min (1.0f, (float) r.getWidth() / (float) std::max (wanted, 1));
        const auto fromLeft = [&r, fit] (juce::Component& c, int w) { c.setBounds (r.removeFromLeft ((int) ((float) w * fit))); r.removeFromLeft (3); };
        for (int i = 0; i < shownTypes; ++i)
            fromLeft (typeButtons[(size_t) i], std::max (34, typeButtons[(size_t) i].idealWidth (8)));
        fromLeft (allTypesButton, allTypesButton.idealWidth (8));
    }

    PatternBank& bank;
    const QualityTable* table = &factoryQualities();

    FieldSelector keySel, progressionSel, typeSel, lengthSel, chordLengthSel;
    SegmentedToggle keyScope { "Whole song", "This part" };
    KeyStrip keys;
    HarmonyButton saveButton { juce::String::fromUTF8 ("Save\xe2\x80\xa6") }, captureButton { "Capture" }, fromMidiButton { juce::String::fromUTF8 ("From .mid\xe2\x80\xa6") },
                  paletteButton { juce::String::fromUTF8 ("Palette \xe2\x96\xbe") }, bindButton { "MIDI Bind" }, ownButton { "Shared chords" };
    ChordLaneView lane;
    HarmonyButton fewerButton { juce::String::fromUTF8 ("\xe2\x88\x92") }, moreButton { "+" }, doubleButton { juce::String::fromUTF8 ("\xc3\x97" "2") },
                  rotateBackButton { juce::String::fromUTF8 ("\xe2\x86\xba"), 16.0f }, rotateButton { juce::String::fromUTF8 ("\xe2\x86\xbb"), 16.0f };
    // Auto, the common types and the chord's own; what each writes is in typeValues.
    std::array<HarmonyButton, 8> typeButtons;
    std::array<int, 8> typeValues {};
    int shownTypes = 0;
    HarmonyButton allTypesButton { juce::String::fromUTF8 ("All\xe2\x80\xa6") }, beforeButton { {}, HarmonyButton::kSmallFont }, afterButton { {}, HarmonyButton::kSmallFont },
                  duplicateButton { "Duplicate", HarmonyButton::kSmallFont }, leftButton { juce::String::fromUTF8 ("\xe2\x86\x90") }, rightButton { juce::String::fromUTF8 ("\xe2\x86\x92") },
                  deleteButton { "Delete", HarmonyButton::kSmallFont }, closeButton { juce::String::fromUTF8 ("\xe2\x9c\x95") };
    PaletteView cardsView;

    bool editOpen = false, paletteOpen = false, capturing = false;
    juce::String heldName, shownChord;
    int shownCount = 1, separatorY = 0, editSeparatorX = 0;
    uint64_t shownSignature = 0;
    juce::Rectangle<int> titleBox, keyFrame, keyLabelBox, progressionFrame, defaultsBox, captionBox, typeLabelBox, lengthLabelBox, countBox, editBox, chordCaptionBox,
                         chordNameBox, chordLengthLabelBox;
};
} // namespace casal::ui
