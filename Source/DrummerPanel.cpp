#include "DrummerPanel.h"
#include "DrummerPanelDetail.h"
#include "NoteNames.h"
#include "SongStyles.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace trado::drummerui
{

namespace live = drummer::live;
using style::Piece;

namespace
{
juce::String styleName (const style::Style& st)
{
    return juce::String::fromUTF8 ((st.name.empty() ? st.id : st.name).c_str());
}

void drawWarningTriangle (juce::Graphics& g, float cx, float cy)
{
    juce::Path tri;
    tri.addTriangle (cx - 6.5f, cy + 5.5f, cx + 6.5f, cy + 5.5f, cx, cy - 6.5f);
    g.setColour (theme::accent);
    g.fillPath (tri);
    g.setColour (theme::background);
    g.fillRect (cx - 0.75f, cy - 2.5f, 1.5f, 4.5f);
    g.fillRect (cx - 0.75f, cy + 2.8f, 1.5f, 1.5f);
}

juce::String noteLabelForPiece (const trado::Pattern& pattern, std::uint32_t rowsMask, int piece)
{
    if (rowsMask == 0)
        return juce::String::charToString (0x2014); // em-dash when kit has no row for this piece

    std::vector<int> notes;

    for (int row = 0, n = pattern.getNumRows(); row < n; ++row)
        if (((rowsMask >> row) & 1u) != 0)
            notes.push_back (pattern.getNote (row));

    if (notes.empty())
        return juce::String::charToString (0x2014);

    if (notes.size() == 1)
        return juce::String (trado::noteName (notes.front()));

    if (static_cast<Piece> (piece) == Piece::toms || notes.size() > 2)
    {
        const auto [minIt, maxIt] = std::minmax_element (notes.begin(), notes.end());
        return juce::String (trado::noteName (*minIt)) + juce::String::charToString (0x2013) + juce::String (trado::noteName (*maxIt));
    }

    return juce::String (trado::noteName (notes[0])) + "/" + juce::String (trado::noteName (notes[1]));
}

int countBits (std::uint32_t v) noexcept
{
    int n = 0;

    for (; v != 0; v &= v - 1)
        ++n;

    return n;
}
} // namespace

// --- KitBadgeButton -----------------------------------------------------------------------------------------------------------------

void DrummerPanel::KitBadgeButton::setKitName (const juce::String& name)
{
    if (name != kitName)
    {
        kitName = name;
        repaint();
    }
}

void DrummerPanel::KitBadgeButton::paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    const auto r = getLocalBounds().toFloat();
    auto fill = theme::panelRaised.brighter (isButtonDown ? 0.14f : isMouseOver ? 0.08f : 0.0f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (theme::panelRaised.brighter (0.18f));
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

    auto content = getLocalBounds().reduced (9, 0);
    const float cx = (float) content.getRight() - 5.0f;
    const float cy = (float) content.getCentreY() + 0.5f;
    juce::Path arrow;
    arrow.addTriangle (cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy + 2.5f);
    g.setColour (theme::textDim);
    g.fillPath (arrow);
    content.removeFromRight (14);

    g.setFont (juce::FontOptions (11.5f));
    g.setColour (theme::textDim);
    const int prefixW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), "Kit: ");
    g.drawText ("Kit: ", content.removeFromLeft (prefixW), juce::Justification::centredLeft, false);

    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.setColour (theme::text);
    g.drawText (kitName, content, juce::Justification::centredLeft, true);
}

// --- RerollActionButton -------------------------------------------------------------------------------------------------------------

void DrummerPanel::RerollActionButton::paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    const auto r = getLocalBounds().toFloat();
    const float alpha = isEnabled() ? 1.0f : 0.40f;
    auto fill = theme::accent;

    if (isEnabled() && isButtonDown)
        fill = fill.darker (0.08f);
    else if (isEnabled() && isMouseOver)
        fill = fill.brighter (0.10f);

    g.setColour (fill.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (r, 6.0f);

    const juce::String text ("Reroll");
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    const int textW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text);
    const int iconSize = 16;
    const int gap = 7;
    const int totalW = iconSize + gap + textW;
    const int x0 = (getWidth() - totalW) / 2;

    const auto fg = juce::Colours::black.withMultipliedAlpha (alpha);
    icons.draw (g, IconId::dice, juce::Rectangle<float> ((float) x0, (float) (getHeight() - iconSize) * 0.5f, (float) iconSize, (float) iconSize), fg);
    g.setColour (fg);
    g.drawText (text, x0 + iconSize + gap, 0, textW + 4, getHeight(), juce::Justification::centredLeft, false);
}

// --- DrummerPanel -------------------------------------------------------------------------------------------------------------------

DrummerPanel::DrummerPanel (TradoProcessor& p, icons::Cache& c)
    : processorRef (p), icons (c),
      library (p.getDrummerService().getLibrary (p.getDrummerState().songStyles)),
      pieceCards (c),
      rateBox (p.getPattern(), p.editorMemory.undoStacks)
{
    kitButton.setTooltip ("Active kit / note map: click to switch drum maps (sets the tracks and MIDI notes)");
    kitButton.onClick = [this]
    {
        if (buildKitMenu)
            trado::ui::menus::show (buildKitMenu(), *this, juce::PopupMenu::Options().withTargetComponent (kitButton));
    };
    addAndMakeVisible (kitButton);

    transientTimer.onTimeout = [this]
    {
        transientText.clear();
        layoutNotice();
        repaint (headerBar);
    };

    styleButton.setTooltip ("Style: click to browse the styles. The list shows the whole description before anything is written; "
                            "Use style writes the selected part (one undo step)");
    styleButton.onClick = [this] { openStylePicker(); };
    addAndMakeVisible (styleButton);

    prevStyleButton.setTooltip ("Previous style of the list the style window shows (its tags, source and search), written into the part "
                                "(one undo step). Cmd+Left");
    nextStyleButton.setTooltip ("Next style of the list the style window shows (its tags, source and search), written into the part "
                                "(one undo step). Cmd+Right");
    prevStyleButton.onClick = [this] { stepStyle (-1); };
    nextStyleButton.onClick = [this] { stepStyle (1); };
    addAndMakeVisible (prevStyleButton);
    addAndMakeVisible (nextStyleButton);

    pad.setTooltip ("Drag: left = simpler, right = more complex; down = softer, up = harder. "
                    "The selected part is rewritten while you drag (one undo step)");
    pad.onBegin = [this]
    {
        beginPadGesture();
        processorRef.beginPadHostGesture();
    };
    pad.onMove = [this] (live::PadPoint pt)
    {
        recipe().complexity = pt.x;
        recipe().intensity = pt.y;
        processorRef.movePadHostGesture (pt.x, pt.y);
        gestureChanged();
    };
    pad.onEnd = [this]
    {
        endGesture();
        processorRef.endPadHostGesture();
    };
    addAndMakeVisible (pad);

    fills.onChoose = [this] (double v)
    {
        const auto& pattern = processorRef.getPattern();
        state().fills[static_cast<std::size_t> (pattern.getSelectedPattern())] = v;
        oneShotGesture();

        if (const int steps = pattern.getNumStepsAt (pattern.getSelectedPattern()); steps <= kDefaultSteps && v > 0.0)
            say ("Fills need 32 or 64 steps: this part has " + juce::String (steps));
    };
    addAndMakeVisible (fills);

    diceButton.setTooltip ("Reroll: a new seed, other choices of the same style with the same pieces and pad position (one undo step, respects locks)");
    diceButton.onClick = [this] { reroll (kEveryRow); };
    addAndMakeVisible (diceButton);

    // 3x3 Kit Pieces cards: toggle, lock, individual reroll, and direct manner control.
    pieceCards.onToggle = [this] (int piece, bool on)
    {
        beginGesture();
        recipe().setPieceOn (static_cast<Piece> (piece), on);
        endGesture();

        if (on && currentStyle() != nullptr && gesture.hasPlan()
            && (drummer::preview::soundingPieces (gesture.lastPlan(), true) & (1u << piece)) == 0)
        {
            const juce::String name (PieceStrip::pieceLabel (piece));
            const auto available = style::piecesWithMaterial (*currentStyle());
            silentHintsValid = 0;
            say ((available & (1u << piece)) == 0 ? "This style has no " + name.toLowerCase() + ": it stays silent"
                                                  : name + ": on, but silent here. " + silentHint (piece));
        }
    };
    pieceCards.onToggleLock = [this] (int piece) { togglePieceLock (piece); };
    pieceCards.onReroll = [this] (int piece) { rerollPiece (piece); };
    pieceCards.onHover = [this] (int piece) { pieceHovered (piece); };
    pieceCards.silentHint = [this] (int piece) { return silentHint (piece); };
    pieceCards.onMannerBegin = [this] (int piece)
    {
        mannerFigure = drummer::preview::figureOf (currentPlan(), static_cast<Piece> (piece));
        beginGesture();
        gestureProtectedRows = ~drummer::preview::rowsOfPiece (processorRef.getPattern(), static_cast<Piece> (piece));
    };
    pieceCards.onMannerMove = [this] (int piece, double m)
    {
        recipe().setManner (static_cast<Piece> (piece), m);
        gestureChanged();
    };
    pieceCards.onMannerEnd = [this] (int piece)
    {
        endGesture();

        if (currentStyle() == nullptr || drummer::preview::figureOf (currentPlan(), static_cast<Piece> (piece)) != mannerFigure)
            return;

        const juce::String name (PieceStrip::pieceLabel (piece));
        say (pieceCards.isMannerMute (piece) ? name + " manner does nothing here: one " + name.toLowerCase() + " figure at this pad position"
                                             : name + " manner: the same figure until the next notch");
    };
    addAndMakeVisible (pieceCards);

    // Compact Groove section inside right card.
    swingSlider.setName ("Swing");
    swingSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    swingSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
    swingSlider.setRange (groove::kMinSwing, groove::kMaxSwing, 1.0);
    swingSlider.setTextValueSuffix (" %");
    swingSlider.setDoubleClickReturnValue (true, groove::kDefaultSwing);
    theme::styleSlider (swingSlider);
    swingSlider.setTooltip ("Swing of this part, matching the Groove panel (every part has its own), one undo step per drag. "
                            "The green mark is what the style suggests. Double-click: straight (50 %)");
    swingSlider.onDragStart = [this] { beginGrooveEdit(); };
    swingSlider.onDragEnd = [this] { endGrooveEdit (swingSlider.continuesScroll()); };
    swingSlider.onValueChange = [this] { setGrooveValue (undo::GrooveField::swing, juce::roundToInt (swingSlider.getValue())); };
    addAndMakeVisible (swingSlider);

    humanizeSlider.setName ("Humanize timing");
    humanizeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    humanizeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
    humanizeSlider.setRange (0, groove::kMaxHumanizeTiming, 1.0);
    humanizeSlider.setTextValueSuffix (" ms");
    humanizeSlider.setDoubleClickReturnValue (true, groove::kDefaultHumanizeTiming);
    theme::styleSlider (humanizeSlider);
    humanizeSlider.setTooltip ("Timing humanize of this part in ms (0-20 ms), matching the Groove panel. Double-click: 0 ms");
    humanizeSlider.onDragStart = [this] { beginGrooveEdit(); };
    humanizeSlider.onDragEnd = [this] { endGrooveEdit (humanizeSlider.continuesScroll()); };
    humanizeSlider.onValueChange = [this] { setGrooveValue (undo::GrooveField::humanizeTiming, juce::roundToInt (humanizeSlider.getValue())); };
    addAndMakeVisible (humanizeSlider);

    stepsBox.setTooltip ("Steps of this part: 16, 32 and 64 are 1, 2 and 4 bars of 4/4 at 1/16 (the Drummer writes only those). "
                         "Growing repeats the part into the new steps (one undo step)");
    stepsBox.onChange = [this]
    {
        const int chosen = stepsBox.getSelectedId();

        if (chosen > 0 && chosen != processorRef.getPattern().getNumSteps() && onStepsChanged)
            onStepsChanged (chosen);
    };
    addAndMakeVisible (stepsBox);

    rateBox.onEdited = [this] { if (onGestureEnded) onGestureEnded(); updateHeader(); };
    addAndMakeVisible (rateBox);

    applyButton.setColour (juce::TextButton::buttonColourId, theme::panelRaised);
    applyButton.setColour (juce::TextButton::textColourOffId, theme::text);
    applyButton.setTooltip ("Writes the swing and humanize the style suggests into this part's Groove settings");
    applyButton.onClick = [this]
    {
        if (const auto* st = currentStyle())
        {
            const auto values = drummer::stylegroove::suggested (*st);
            beginGrooveEdit();
            setGrooveValue (undo::GrooveField::swing, values.swing);
            setGrooveValue (undo::GrooveField::humanizeTiming, values.humanizeTiming);
            setGrooveValue (undo::GrooveField::humanizeVelocity, values.humanizeVelocity);
            endGrooveEdit();
            refreshGroove();
        }
    };
    addAndMakeVisible (applyButton);

    grooveMoreButton.setColour (juce::TextButton::buttonColourId, theme::panelRaised);
    grooveMoreButton.setColour (juce::TextButton::textColourOffId, theme::text);
    grooveMoreButton.setTooltip ("Open the full Groove panel (swing, timing & velocity humanize, beat emphasis, accent, note length, flam time)");
    grooveMoreButton.onClick = [this] { if (onOpenGroove) onOpenGroove(); };
    addAndMakeVisible (grooveMoreButton);

    // Bottom live pattern preview & switch to Sequencer.
    addAndMakeVisible (livePreview);

    editSequencerButton.setButtonText ("Edit in Sequencer " + juce::String::charToString (0x2192));
    editSequencerButton.setColour (juce::TextButton::buttonColourId, theme::accent.withAlpha (0.14f));
    editSequencerButton.setColour (juce::TextButton::textColourOffId, theme::accent);
    editSequencerButton.setTooltip ("Switch to the 14-track Sequencer view to edit individual steps, sub-rows, Tracks settings, and CC lanes");
    editSequencerButton.onClick = [this] { if (onOpenSequencer) onOpenSequencer(); };
    addAndMakeVisible (editSequencerButton);

    repairButton.setColour (juce::TextButton::buttonColourId, theme::accent.withAlpha (0.14f));
    repairButton.setColour (juce::TextButton::textColourOffId, theme::accent);
    repairButton.onClick = [this] { repairNotice(); };
    addChildComponent (repairButton);
    refresh();
}

DrummerPanel::~DrummerPanel()
{
    endGrooveEdit();
    stopTimer();
    transientTimer.cancel();
    processorRef.endPadHostGesture();

    if (stylePicker != nullptr)
        closeStylePicker (true);
}

const style::Style* DrummerPanel::currentStyle() const
{
    const auto& id = recipe().style;

    if (id.empty())
        return nullptr;

    const auto* entry = library.find (id);
    return entry != nullptr ? &entry->style : nullptr;
}

double DrummerPanel::now() const
{
    return juce::Time::getMillisecondCounterHiRes() * 0.001;
}

// --- Gestures -----------------------------------------------------------------------------------------------------------------------

void DrummerPanel::beginGesture()
{
    if (gesture.isOpen())
        endGesture();

    gesture.begin (processorRef.getPattern(), state());
    startTimerHz (60);
    startedRecipe = false;
}

drummer::Recipe DrummerPanel::startRecipe() const
{
    const auto& pattern = processorRef.getPattern();
    return live::startRecipe (processorRef.getDrummerState(), pattern.getSelectedPattern(), pattern.getNumParts(), &processorRef.editorMemory.lastRecipe,
                              [this] (const std::string& id) { return library.find (id) != nullptr; });
}

void DrummerPanel::beginPadGesture()
{
    beginGesture();

    if (! state().hasRecipe (gesture.slot()))
        if (auto start = startRecipe(); start.hasStyle())
        {
            recipe() = std::move (start);
            startedRecipe = true;

            if (songstyles::find (state(), recipe().style) == nullptr)
                if (const auto* e = library.find (recipe().style))
                    recipe().style = copyToSong (*e);
        }
}

void DrummerPanel::gestureChanged()
{
    if (! gesture.isOpen())
    {
        oneShotGesture();
        return;
    }

    afterWrite (gesture.update (processorRef.getPattern(), currentStyle(), state(), now(), gestureProtectedRows));
    refresh();
}

void DrummerPanel::endGesture (std::uint32_t extraProtectedRows)
{
    if (! gesture.isOpen())
        return;

    stopTimer();
    const int slot = gesture.slot();
    afterWrite (gesture.end (processorRef.getPattern(), currentStyle(), state(), processorRef.editorMemory.undoStacks, extraProtectedRows | gestureProtectedRows)
                    ? 1
                    : gesture.lastWritten());
    gestureProtectedRows = 0;

    if (state().hasRecipe (slot))
        processorRef.editorMemory.lastRecipe = state().recipe (slot);

    if (startedRecipe)
    {
        startedRecipe = false;
        const auto* entry = library.find (state().recipe (slot).style);
        say ("Part " + juce::String (slot + 1) + " now has a recipe, copied from " + (entry != nullptr ? styleName (entry->style) : juce::String ("the last one used")));
    }

    refresh();

    if (onGestureEnded)
        onGestureEnded();
}

void DrummerPanel::oneShotGesture (std::uint32_t extraProtectedRows)
{
    beginGesture();
    endGesture (extraProtectedRows);
}

void DrummerPanel::applyStyleGroove (const style::Style& st, bool preview)
{
    auto& p = processorRef.getPattern();
    if (preview || st.suggested.swing)
        gesture.setGroove (p, undo::GrooveField::swing, st.suggested.swing.value_or (grooveSaved.swing));
    if (preview || st.suggested.humanizeVelocity)
        gesture.setGroove (p, undo::GrooveField::humanizeVelocity, st.suggested.humanizeVelocity.value_or (grooveSaved.humanizeVelocity));
    if (preview || st.suggested.humanizeTiming)
        gesture.setGroove (p, undo::GrooveField::humanizeTiming, st.suggested.humanizeTiming.value_or (grooveSaved.humanizeTiming));
}

void DrummerPanel::applyStyleChosen (const style::LibraryEntry& entry)
{
    const style::Style st = entry.style;
    beginGesture();
    const auto key = copyToSong (entry);
    drummer::live::chooseStyle (recipe(), st);
    recipe().style = key;
    drummer::live::applyStyleChoke (processorRef.getPattern(), st);
    applyStyleGroove (st, false);
    endGesture();
    processorRef.syncPadToRecipe();
    refreshGroove();
}

std::string DrummerPanel::copyToSong (const style::LibraryEntry& entry)
{
    auto& ds = processorRef.getDrummerState();
    const auto before = ds.songStyles.size();
    const auto key = songstyles::adopt (ds, entry);

    if (ds.songStyles.size() != before)
        processorRef.getDrummerService().appendSongStyle (ds.songStyles.back(), ds.songStyles);

    return key;
}

void DrummerPanel::finishGesture()
{
    endGrooveEdit();
    endGesture();
    processorRef.endPadHostGesture();
}

void DrummerPanel::cancelGesture()
{
    grooveGesture.cancel();
    stopTimer();
    gesture.cancel();
    processorRef.endPadHostGesture();
}

void DrummerPanel::afterWrite (int written)
{
    if (written > 0 && onPatternWritten)
        onPatternWritten();

    updateHeader();
    updateLivePreview();
}

void DrummerPanel::timerCallback()
{
    if (! gesture.isOpen())
    {
        stopTimer();
        return;
    }

    afterWrite (gesture.tick (processorRef.getPattern(), currentStyle(), state(), now(), gestureProtectedRows));
}

bool DrummerPanel::chooseStyleById (const std::string& id)
{
    const auto* entry = library.find (id);

    if (entry == nullptr)
        return false;

    applyStyleChosen (*entry);
    return true;
}

bool DrummerPanel::stepStyle (int step)
{
    const auto current = recipe().style;
    const auto id = style::neighbour (library, processorRef.editorMemory.styleFilter, current, step);

    if (id.empty() || id == current || ! chooseStyleById (id))
    {
        say (library.styles.empty() ? "No styles to go to" : "No other style in the list the style window shows");
        return false;
    }

    refreshStyleButton();
    return true;
}

#if TRADO_UI_SNAPSHOT
void DrummerPanel::setPadForSnapshot (double x, double y)
{
    beginPadGesture();
    recipe().complexity = live::clampUnit (x);
    recipe().intensity = live::clampUnit (y);
    gestureChanged();
    endGesture();
}

void DrummerPanel::togglePieceForSnapshot (int piece, bool on)
{
    if (pieceCards.onToggle)
        pieceCards.onToggle (piece, on);
}

void DrummerPanel::moveMannerForSnapshot (int piece, double manner)
{
    if (pieceCards.onMannerBegin)
        pieceCards.onMannerBegin (piece);
    if (pieceCards.onMannerMove)
        pieceCards.onMannerMove (piece, manner);
    if (pieceCards.onMannerEnd)
        pieceCards.onMannerEnd (piece);
}

void DrummerPanel::rerollPieceForSnapshot (int piece)
{
    rerollPiece (piece);
}

void DrummerPanel::chooseFillsForSnapshot (int button)
{
    if (fills.onChoose)
        fills.onChoose (FillsButtons::valueOf (button));
}

void DrummerPanel::setPlayingStepForSnapshot (int step)
{
    snapshotPlayingStep = step;
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const int numSteps = pattern.getNumStepsAt (slot);
    setTransportStatus (step >= 0, slot, step, 16, numSteps);
    updateLivePreview();
}
#endif

void DrummerPanel::togglePieceLock (int piece)
{
    if (piece < 0 || piece >= style::kNumPieces)
        return;

    auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto rowsMask = drummer::preview::rowsOfPiece (pattern, static_cast<Piece> (piece));

    if (rowsMask == 0)
        return;

    const bool currentlyLocked = (drummer::locks::drummerLockedRows (state(), slot) & rowsMask) != 0;

    for (int row = 0; row < pattern.getNumRows(); ++row)
        if (((rowsMask >> row) & 1u) != 0)
            state().setLocked (slot, row, ! currentlyLocked);

    notchesSlot = -1; // refresh card lock state cleanly
    refresh();
    updateHeader();

    if (onPatternWritten)
        onPatternWritten();
}

void DrummerPanel::rerollPiece (int piece)
{
    reroll (drummer::preview::rowsOfPiece (processorRef.getPattern(), static_cast<Piece> (piece)));
}

drummer::DrumPlan DrummerPanel::currentPlan() const
{
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto& s = processorRef.getDrummerState();
    return drummer::preview::planFor (drummer::preview::inputFor (pattern, slot, currentStyle(), s), live::controlsFrom (s, slot), s.recipe (slot).seed);
}

void DrummerPanel::reroll (std::uint32_t rows)
{
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto in = drummer::preview::inputFor (pattern, slot, currentStyle(), state(), ~rows);
    const auto roles = drummer::preview::rolesOfRows (pattern, rows & ~in.protectedRows);
    const auto controls = live::controlsFrom (state(), slot);
#if TRADO_UI_SNAPSHOT
    const auto entropy = snapshotEntropy != 0 ? snapshotEntropy++ : static_cast<std::uint64_t> (juce::Time::getHighResolutionTicks());
#else
    const auto entropy = static_cast<std::uint64_t> (juce::Time::getHighResolutionTicks());
#endif
    const auto candidate = drummer::preview::rerollCandidate (pattern, slot, in, controls, recipe().seed, entropy, rows);
    if (candidate.change == drummer::preview::Change::nothing)
    {
        say (roles == 0 ? "Reroll unavailable: no unlocked mapped tracks" : "Reroll found no variation here; try another pad position or style");
        return;
    }
    beginGesture();
    recipe().seed = candidate.seed;
    endGesture (~rows);

    if (currentStyle() == nullptr || ! gesture.hasPlan())
        return;

    const auto change = candidate.change;

    if (change == drummer::preview::Change::figures)
        return;

    juce::String what = "figure";

    if (rows != kEveryRow)
        for (int p = 0; p < style::kNumPieces; ++p)
            if (drummer::preview::rowsOfPiece (pattern, static_cast<Piece> (p)) == rows)
                what = juce::String (PieceStrip::pieceLabel (p)) + " figure";

    say (change == drummer::preview::Change::velocitiesOnly ? "Reroll changed dynamics or timing only: no other " + what + " found at this pad position"
                                                             : "Reroll found no variation here");
}

juce::String DrummerPanel::silentHint (int piece)
{
    const auto bit = 1u << piece;
    const auto* st = currentStyle();

    if (st == nullptr || piece < 0 || piece >= style::kNumPieces)
        return {};

    if ((silentHintsValid & bit) != 0)
        return silentHints[static_cast<std::size_t> (piece)];

    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto& s = processorRef.getDrummerState();
    const auto where = drummer::preview::whereItSounds (drummer::preview::inputFor (pattern, slot, st, s), live::controlsFrom (s, slot), s.recipe (slot).seed,
                                                        static_cast<Piece> (piece));
    const auto axis = where.kind == drummer::preview::Where::Kind::alongY ? juce::String ("Y") : juce::String ("X");
    const auto num = [] (double v) { return juce::String (v, 2); };
    juce::String text;

    if (where.kind == drummer::preview::Where::Kind::alongY || where.kind == drummer::preview::Where::Kind::alongX)
    {
        const bool toTop = where.to >= 0.999, fromBottom = where.from <= 0.001;
        text = styleName (*st) + " plays it "
             + (toTop && ! fromBottom ? "from " + axis + " " + num (where.from) + (axis == "Y" ? " up" : " right")
                : fromBottom && ! toTop ? "up to " + axis + " " + num (where.to)
                                        : "between " + axis + " " + num (where.from) + " and " + num (where.to));
    }
    else if (where.kind == drummer::preview::Where::Kind::elsewhere)
        text = "Not along this X or Y: hover it to see where it sounds";

    silentHints[static_cast<std::size_t> (piece)] = text;
    silentHintsValid |= bit;
    return text;
}

void DrummerPanel::say (const juce::String& message)
{
    showTransient (message);

    if (onTransient)
        onTransient (message);
}

void DrummerPanel::setHelp (const juce::String& text)
{
    if (text != helpText)
    {
        helpText = text;
        layoutNotice();
        if (transientText.isEmpty())
            repaint (headerBar);
    }
}

void DrummerPanel::showTransient (const juce::String& text)
{
    transientText = text;
    layoutNotice();

    if (text.isNotEmpty())
        transientTimer.trigger (4000);
    else
        transientTimer.cancel();

    repaint (statusArea);
}

juce::String DrummerPanel::getStatusText() const
{
    if (transientText.isNotEmpty())
        return transientText;
    if (helpText.isNotEmpty())
        return helpText;
    return shownNotices.isEmpty() ? juce::String() : shownNotices[0];
}

void DrummerPanel::setTransportStatus (bool playing, int playingSlot, int playingStep, int stepsPerBar, int numSteps)
{
    const int spb = std::max (1, stepsPerBar);
    const int step0 = std::max (0, playingStep);
    const int bar = step0 / spb + 1;
    const int stepInBar = step0 % spb + 1;
    const bool active = playing && playingSlot >= 0 && playingStep >= 0;
    const bool changed = active != transportPlaying || bar != transportBar || stepInBar != transportStep || numSteps != transportSteps;

    if (changed)
    {
        transportPlaying = active;
        transportBar = bar;
        transportStep = stepInBar;
        transportSteps = std::max (1, numSteps);
        repaint (transportPillArea);
    }

    if (changed || active)
        updateLivePreview();
}

void DrummerPanel::setGrooveActive (bool active)
{
    const auto bg = active ? theme::accent.withAlpha (0.22f) : theme::panelRaised;
    const auto fg = active ? theme::accent : theme::text;

    if (grooveMoreButton.findColour (juce::TextButton::buttonColourId) == bg
        && grooveMoreButton.findColour (juce::TextButton::textColourOffId) == fg)
        return;

    grooveMoreButton.setColour (juce::TextButton::buttonColourId, bg);
    grooveMoreButton.setColour (juce::TextButton::textColourOffId, fg);
}

void DrummerPanel::pieceHovered (int piece)
{
    hoveredPiece = piece;
    const auto* st = currentStyle();

    if (piece < 0 || st == nullptr)
    {
        pad.setZone ({}, 0, 0, {});
        return;
    }

    constexpr int cols = 30, rows = 12;
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto in = drummer::preview::inputFor (pattern, slot, st, state());
    pad.setZone (drummer::preview::zoneOf (in, live::controlsFrom (state(), slot), recipe().seed, static_cast<Piece> (piece), cols, rows), cols, rows,
                 PieceStrip::pieceColour (piece));
}

void DrummerPanel::updatePreview()
{
    const auto* st = currentStyle();
    const auto& s = processorRef.getDrummerState();
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto& r = s.recipe (slot);
    const auto available = st != nullptr ? style::piecesWithMaterial (*st) : 0u;
    const auto plan = currentPlan();
    const auto sounding = st != nullptr ? drummer::preview::soundingPieces (plan) : 0u;

    if (! plan.sameAs (previewPlan) || s != previewState)
    {
        previewPlan = plan;
        previewState = s;
        silentHintsValid = 0;
    }

    const auto drummerLocks = drummer::locks::drummerLockedRows (s, slot);
    const auto genLocks = drummer::locks::generateLockedRows (pattern);
    const int numSteps = pattern.getNumStepsAt (slot);
    const bool recomputeNotches = ! gesture.isOpen()
        && (notchesStyle != r.style || ! juce::exactlyEqual (notchesX, r.complexity) || ! juce::exactlyEqual (notchesY, r.intensity)
            || notchesSeed != r.seed || notchesPieces != r.pieces || notchesLocks != (drummerLocks | genLocks)
            || notchesSlot != slot || notchesSteps != numSteps);

    if (recomputeNotches)
    {
        notchesStyle = r.style;
        notchesX = r.complexity;
        notchesY = r.intensity;
        notchesSeed = r.seed;
        notchesPieces = r.pieces;
        notchesLocks = drummerLocks | genLocks;
        notchesSlot = slot;
        notchesSteps = numSteps;

        const auto controls = live::controlsFrom (s, slot);

        for (int i = 0; i < style::kNumPieces; ++i)
        {
            const auto piece = static_cast<Piece> (i);
            const auto rows = drummer::preview::rowsOfPiece (pattern, piece);
            if (st != nullptr && ((available & (1u << i)) != 0))
            {
                const auto pieceInput = drummer::preview::inputFor (pattern, slot, st, s, ~rows);
                cachedNotches[static_cast<std::size_t> (i)] = drummer::preview::mannerNotches (pieceInput, controls, r.seed, piece);
                cachedRerollAvailable[static_cast<std::size_t> (i)] = r.isPieceOn (piece) && rows != 0
                    && drummer::preview::rerollCandidate (pattern, slot, pieceInput, controls, r.seed, 0, rows).change != drummer::preview::Change::nothing;
            }
            else
            {
                cachedNotches[static_cast<std::size_t> (i)].clear();
                cachedRerollAvailable[static_cast<std::size_t> (i)] = false;
            }
        }
    }

    std::array<PieceCardsGrid::Card, style::kNumPieces> cards {};

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto piece = static_cast<Piece> (i);
        const auto rowsMask = drummer::preview::rowsOfPiece (pattern, piece);
        auto& c = cards[static_cast<std::size_t> (i)];
        c.available = (available & (1u << i)) != 0;
        c.on = r.isPieceOn (piece);
        c.sounds = (sounding & (1u << i)) != 0;
        c.hasRows = rowsMask != 0;
        c.rerollAvailable = cachedRerollAvailable[static_cast<std::size_t> (i)];
        c.locked = (drummerLocks & rowsMask) != 0;
        c.genLocked = (genLocks & rowsMask) != 0;
        c.manner = r.getManner (piece);
        c.notches = cachedNotches[static_cast<std::size_t> (i)];
        c.noteLabel = noteLabelForPiece (pattern, rowsMask, i);
    }

    pieceCards.setCards (cards, st != nullptr ? styleName (*st) : juce::String());

    // E87.2: order cards by tier (Active/Locked -> Silent/Off with material -> No material) and active Note Map row order within each tier.
    std::array<int, style::kNumPieces> order { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    std::array<int, style::kNumPieces> firstRow {};
    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto mask = drummer::preview::rowsOfPiece (pattern, static_cast<Piece> (i));
        int first = 999;
        for (int row = 0; row < pattern.getNumRows(); ++row)
            if (((mask >> row) & 1u) != 0)
            {
                first = row;
                break;
            }
        firstRow[static_cast<std::size_t> (i)] = first;
    }
    auto tierOf = [&] (int i) -> int
    {
        const auto& c = cards[static_cast<std::size_t> (i)];
        if (st == nullptr)
            return c.hasRows ? 0 : 1;
        if (! c.available)
            return 2;
        if (c.locked || c.genLocked || (c.on && c.sounds))
            return 0;
        return 1;
    };
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b)
    {
        const int ta = tierOf (a), tb = tierOf (b);
        if (ta != tb)
            return ta < tb;
        const int ra = firstRow[static_cast<std::size_t> (a)], rb = firstRow[static_cast<std::size_t> (b)];
        if (ra != rb)
            return ra < rb;
        return a < b;
    });
    pieceCards.setOrder (order);

    pad.setNotches (st != nullptr ? drummer::preview::figureNotches (*st, r.pieces) : std::vector<double>());
    fills.setPart (slot + 1, numSteps);
    updateLivePreview();
}

void DrummerPanel::updateLivePreview()
{
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const int numSteps = pattern.getNumStepsAt (slot);
    const int numRows = pattern.getNumRows();
    const auto protectedMask = drummer::locks::protectedRows (pattern, slot, processorRef.getDrummerState());
    const int playingSlot = processorRef.getPlayingPattern();
    const bool sameSlotPlaying = (playingSlot < 0 || playingSlot == slot);

    std::vector<LiveGroovePreview::Row> rows;
    int activeVoices = 0;

    for (int row = 0; row < numRows; ++row)
    {
        bool hasHit = false;
        LiveGroovePreview::Row item;

        for (int s = 0; s < numSteps && s < kMaxSteps; ++s)
        {
            const auto cell = pattern.getCellAt (slot, row, s);

            if (cell.on)
            {
                hasHit = true;
                item.velocities[static_cast<std::size_t> (s)] = static_cast<std::uint8_t> (juce::jlimit (1, 127, cell.velocity));
                item.accents[static_cast<std::size_t> (s)] = cell.accent;
            }
        }

        if (! hasHit)
            continue;

        ++activeVoices;
        item.label = juce::String::fromUTF8 (pattern.getRowLabel (row).c_str());
        item.colour = juce::Colour (trado::iconColour (pattern.getRowIcon (row)));
        item.locked = ((protectedMask >> row) & 1u) != 0;
        const int liveStep = sameSlotPlaying ? processorRef.getTrackStep (row) : -1;
        item.playingStep = snapshotPlayingStep >= 0 ? snapshotPlayingStep : liveStep;
        const int role = pattern.getRole (row);
        if (role == static_cast<int> (style::Role::hat) || role == static_cast<int> (style::Role::hatOpen))
            item.group = 1;
        else if (role >= static_cast<int> (style::Role::tom1) && role <= static_cast<int> (style::Role::tom6))
            item.group = 2;
        rows.push_back (std::move (item));
    }

    const bool grouped = LiveGroovePreview::compactRows (rows);
    livePreview.setPreview (numSteps, std::move (rows));

    const auto nextTitle = "LIVE PATTERN  " + juce::String::charToString (0x00b7) + "  "
                         + juce::String (activeVoices) + "/" + juce::String (numRows)
                         + (activeVoices == 1 ? " VOICE" : " VOICES") + (grouped ? " (grouped)" : "");
    if (nextTitle != previewTitleText)
    {
        previewTitleText = nextTitle;
        repaint (previewHeaderArea);
    }

    const auto editLabel = juce::String ("Edit in Sequencer ") + juce::String::charToString (0x2192);
    if (editSequencerButton.getButtonText() != editLabel)
        editSequencerButton.setButtonText (editLabel);
}

void DrummerPanel::setAdvanced (bool open)
{
    state().advanced = open;
    refresh();
}

// --- Widgets <- state ---------------------------------------------------------------------------------------------------------------

void DrummerPanel::sync()
{
    const int section = processorRef.getPattern().getSelectedPattern();

    if (currentNoteMapName)
    {
        const auto nextKit = currentNoteMapName();
        const bool kitChanged = nextKit != shownKitName;
        shownKitName = nextKit;
        kitButton.setKitName (nextKit);
        if (kitChanged && getWidth() > 0)
            resized();
    }

    if (! refreshed || shown != processorRef.getDrummerState() || section != shownSection)
        refresh();
    else if (section != shownSection || processorRef.getPattern().getNumStepsAt (section) != shownSteps)
    {
        shownSection = section;
        shownSteps = processorRef.getPattern().getNumStepsAt (section);
        fills.setValue (processorRef.getDrummerState().fills[static_cast<std::size_t> (section)]);
        updatePreview();
    }

    refreshGroove();
    syncStepsBox();
    rateBox.syncFromPattern();
    updatePreview();
    updateHeader();
}

void DrummerPanel::updateHeader()
{
    layoutNotice();
    bool warning = false;
    const auto keep = keepText();
    const auto notices = noticeList (warning);

    if (keep != shownKeep || notices != shownNotices || warning != noticeWarning)
    {
        shownKeep = keep;
        shownNotices = notices;
        noticeWarning = warning;
        repaint (headerBar);
        repaint (lockCardArea);

        if (onHeaderChanged)
            onHeaderChanged();
    }
}

juce::String DrummerPanel::keepText() const
{
    if (currentStyle() == nullptr)
        return {};

    const auto& pattern = processorRef.getPattern();
    const auto plan = drummer::locks::planRows (pattern, pattern.getSelectedPattern(), processorRef.getDrummerState());
    return juce::String::fromUTF8 (drummer::locks::summary (plan, &pattern).c_str());
}

juce::String DrummerPanel::keepTooltip() const
{
    if (currentStyle() == nullptr)
        return {};

    const auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    const auto plan = drummer::locks::planRows (pattern, slot, processorRef.getDrummerState());
    juce::String tip = "What the next gesture of part " + juce::String (slot + 1)
                     + " does. Rewrites: " + (plan.rewritten != 0 ? juce::String (drummer::locks::rowNames (plan.rewritten, kMaxRows, &pattern)) : "nothing") + ".";

    if (plan.guides != 0)
        tip << " Kept as guides (the Drummer plays around them): " << drummer::locks::rowNames (plan.guides, kMaxRows, &pattern) << ".";
    if (plan.silences != 0)
        tip << " Kept silent: " << drummer::locks::rowNames (plan.silences, kMaxRows, &pattern) << ".";

    return tip + " Lock a piece on its card (or edit its row in Sequencer) to keep it across XY and Reroll gestures";
}

void DrummerPanel::refreshStyleButton()
{
    const auto& id = recipe().style;

    if (const auto* st = currentStyle())
        styleButton.setStyleName (styleName (*st) + (library.find (id) != nullptr && library.find (id)->fromSong ? "  " + juce::String::charToString (0x00b7) + " Song" : ""), true);
    else if (! id.empty())
        styleButton.setStyleName ("Not available: " + juce::String::fromUTF8 (id.c_str()), false);
    else
        styleButton.setStyleName (library.styles.empty() ? "No styles found" : "Choose a style", false);

    const auto& filter = processorRef.editorMemory.styleFilter;
    const auto list = style::filtered (library, filter);
    const bool canStep = list.size() > (style::positionOf (library, filter, id) > 0 ? 1u : 0u);
    prevStyleButton.setEnabled (canStep);
    nextStyleButton.setEnabled (canStep);
    repaint (styleInfoArea);
    repaint (styleBadgeArea);
}

void DrummerPanel::reloadLibrary()
{
    processorRef.getDrummerService().reload (processorRef.getDrummerState().songStyles);
    style::dropMissingTags (processorRef.editorMemory.styleFilter, library);

    if (stylePicker != nullptr)
        stylePicker->refresh();

    refresh();
    refreshStyleButton();
}

void DrummerPanel::openStylePicker()
{
    if (stylePicker != nullptr)
    {
        closeStylePicker (false);
        return;
    }

    auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>();

    if (editor == nullptr)
        return;

    finishGesture();
    reloadLibrary(); // a style saved to the user's folder since the last time (by Pazo, another instance or by hand) is listed without pressing Reload
    styleSaved = state();
    grooveSaved = drummer::stylegroove::current (processorRef.getPattern());
    beginGesture();

    stylePicker = std::make_unique<StylePicker> (library, processorRef.editorMemory.styleFilter, recipe().style,
                                                 processorRef.getPattern().getSelectedPattern() + 1);
    juce::Component::SafePointer<DrummerPanel> self (this);

    stylePicker->onFilterChange = [self] { if (self != nullptr) self->refreshStyleButton(); };
    stylePicker->onChoose = [self] (const std::string& id) { if (self != nullptr) self->previewStyle (id); };
    stylePicker->onDone = [self] { if (self != nullptr) self->closeStylePicker (true); };
    stylePicker->onCancel = [self] { if (self != nullptr) self->closeStylePicker (false); };
    stylePicker->onReload = [self] { if (self != nullptr) self->reloadLibrary(); };
    stylePicker->onSaveToYours = [self] (const std::string& id) { if (self != nullptr) self->saveSongStyleToYours (id); };
    stylePicker->onOpenFolder = []
    {
        const auto folder = style::defaultUserDirectory();
        folder.createDirectory();
        folder.revealToUser();
    };

    editor->addAndMakeVisible (*stylePicker);
    stylePicker->setBounds (editor->getLocalBounds());
    stylePicker->toFront (true);
    stylePicker->grabKeyboardFocus();
}

void DrummerPanel::saveSongStyleToYours (const std::string& id)
{
    for (const auto& text : processorRef.getDrummerState().songStyles)
    {
        juce::var parsed;

        if (! juce::JSON::parse (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())), parsed).wasOk()
            || parsed.getProperty ("id", {}).toString().toStdString() != id)
            continue;

        const auto folder = style::defaultUserDirectory();
        auto file = folder.getChildFile (juce::String::fromUTF8 (id.c_str()) + ".json");

        for (int n = 2; file.exists() && n < 1000; ++n)
            file = folder.getChildFile (juce::String::fromUTF8 (id.c_str()) + "-" + juce::String (n) + ".json");

        if (! folder.createDirectory().wasOk() || ! file.replaceWithText (juce::JSON::toString (parsed, false), false, false, "\n"))
        {
            say ("The style could not be saved to " + folder.getFullPathName());
            return;
        }

        reloadLibrary();
        say ("Saved the style to Yours: " + file.getFileName() + " (inside this song its own copy still wins)");
        return;
    }

    say ("That style is not one of the song's own");
}

void DrummerPanel::previewStyle (const std::string& id)
{
    const auto* entry = library.find (id);

    if (entry == nullptr)
        return;

    const style::Style st = entry->style;
    const auto key = copyToSong (*entry);
    drummer::live::previewStyle (processorRef.getPattern(), recipe(), st);
    recipe().style = key;
    applyStyleGroove (st, true);
    refreshGroove();
    gestureChanged();
    refreshStyleButton();
}

void DrummerPanel::closeStylePicker (bool keep)
{
    if (stylePicker == nullptr)
        return;

    if (keep)
        endGesture();
    else
    {
        stopTimer();
        drummer::live::revertStyleSession (gesture, processorRef.getPattern(), currentStyle(), state(), styleSaved,
                                           processorRef.editorMemory.undoStacks);
        drummer::stylegroove::apply (processorRef.getPattern(), grooveSaved);
        afterWrite (1);
        refresh();
        refreshGroove();

        if (onGestureEnded)
            onGestureEnded();
    }

    refreshStyleButton();
    stylePicker->setVisible (false);

    juce::MessageManager::callAsync ([owned = std::shared_ptr<StylePicker> (std::move (stylePicker))] {});
}

void DrummerPanel::refresh()
{
    const auto& s = processorRef.getDrummerState();

    if (processorRef.getDrummerService().ensureSynced (s.songStyles))
    {
        style::dropMissingTags (processorRef.editorMemory.styleFilter, library);

        if (stylePicker != nullptr)
            stylePicker->refresh();
    }

    const int section = recipeSlot();
    const auto& r = s.recipe (section);
    const bool styleChanged = ! refreshed || section != shownSection || r.style != shown.recipe (shownSection).style;
    const bool advancedChanged = ! refreshed || s.advanced != shown.advanced;
    shown = s;
    shownSection = section;
    refreshed = true;

    if (styleChanged)
        refreshStyleButton();

    const auto* st = currentStyle();
    shownSteps = processorRef.getPattern().getNumStepsAt (shownSection);
    updatePreview();

    if (hoveredPiece >= 0)
        pieceHovered (hoveredPiece);

    pad.setPoint ({ r.complexity, r.intensity });

    const bool manual = ! r.hasStyle();
    const bool canStart = manual && startRecipe().hasStyle();
    pad.setManual (! manual ? juce::String() : canStart ? juce::String ("No recipe. Drag to start one") : juce::String ("No recipe. Choose a style"));
    pad.setEnabled (st != nullptr || canStart);
    fills.setValue (s.fills[static_cast<std::size_t> (shownSection)]);
    fills.setEnabled (st != nullptr);
    diceButton.setEnabled (st != nullptr);
    applyButton.setEnabled (st != nullptr);

    refreshGroove();
    syncStepsBox();
    rateBox.syncFromPattern();
    repaint();

    if (advancedChanged && onAdvancedChanged)
        onAdvancedChanged();
}

void DrummerPanel::syncStepsBox()
{
    static constexpr int kLengths[] = { 8, 12, 16, 20, 24, 28, 32, 48, 64 };
    const int current = processorRef.getPattern().getNumSteps();
    bool listed = false;

    for (int n : kLengths)
        listed = listed || n == current;

    const int wanted = listed ? 9 : 10;

    if (stepsBox.getNumItems() != wanted || (! listed && stepsBox.indexOfItemId (current) < 0))
    {
        stepsBox.clear (juce::dontSendNotification);
        bool added = listed;

        for (int n : kLengths)
        {
            if (! added && current < n)
            {
                stepsBox.addItem (juce::String (current), current);
                added = true;
            }

            stepsBox.addItem (juce::String (n), n);
        }

        if (! added)
            stepsBox.addItem (juce::String (current), current);
    }

    if (stepsBox.getSelectedId() != current)
        stepsBox.setSelectedId (current, juce::dontSendNotification);
}

void DrummerPanel::beginGrooveEdit()
{
    if (! grooveGesture.isOpen())
        grooveGesture.begin (processorRef.getPattern().getSelectedPattern());
}

void DrummerPanel::endGrooveEdit (bool joinPrevious)
{
    if (grooveGesture.end (processorRef.editorMemory.undoStacks, joinPrevious) && onGestureEnded)
        onGestureEnded();
}

void DrummerPanel::setGrooveValue (undo::GrooveField field, int value)
{
    const bool single = ! grooveGesture.isOpen();
    beginGrooveEdit();
    auto& p = processorRef.getPattern();
    if (grooveGesture.set (p, field, value) && grooveGesture.slot() == p.getSelectedPattern())
    {
        if (field == undo::GrooveField::swing) processorRef.setSwingFromEditor (value);
        if (field == undo::GrooveField::humanizeTiming) processorRef.setHumanizeTimingFromEditor (value);
        if (field == undo::GrooveField::humanizeVelocity) processorRef.setHumanizeVelocityFromEditor (value);
    }
    if (single) endGrooveEdit();
    refreshGroove();
}

void DrummerPanel::repairNotice()
{
    // Re-read the cause at click time: a stale button must never repair a different part or notice.
    const auto list = currentNotices();
    if (list.empty() || shownNotices.isEmpty() || drummer::notices::text (list.front()) != shownNotices[0].toStdString()) return;
    if (! repairButton.isVisible() || helpText.isNotEmpty() || transientText.isNotEmpty()) return;
    auto& p = processorRef.getPattern();
    auto repair = drummer::notices::repair (p, p.getSelectedPattern(), list.front());
    if (repair.label != repairButton.getButtonText().toStdString() || isGestureOpen()) return;
    undo::apply (p, repair.edit, false);
    if (processorRef.editorMemory.undoStacks[static_cast<std::size_t> (p.getSelectedPattern())].push (std::move (repair.edit)) && onGestureEnded)
        onGestureEnded();
    sync();
}

void DrummerPanel::refreshGroove()
{
    const auto* st = currentStyle();
    const auto& pattern = processorRef.getPattern();

    if (! swingSlider.isMouseButtonDown())
        swingSlider.setValue (pattern.getSwing(), juce::dontSendNotification);

    if (! humanizeSlider.isMouseButtonDown())
        humanizeSlider.setValue (pattern.getHumanizeTiming(), juce::dontSendNotification);

    const int suggestion = drummer::stylegroove::suggestedSwing (st).value_or (0);

    if (suggestion != swingSuggestion)
    {
        swingSuggestion = suggestion;
        repaint();
    }

    repaint (styleBadgeArea);
}

std::vector<drummer::notices::PanelNotice> DrummerPanel::currentNotices() const
{
    const auto& pattern = processorRef.getPattern();
    std::string startStyle;

    if (! recipe().hasStyle())
        if (const auto* entry = library.find (startRecipe().style))
            startStyle = styleName (entry->style).toStdString();

    auto list = drummer::notices::collect (drummer::notices::inputFrom (pattern, pattern.getSelectedPattern(),
                                                                        processorRef.getDrummerState(), currentStyle(), startStyle));

    if (list.empty() && gesture.lastStatus() == live::WriteStatus::unsupportedLength)
        list.push_back ({ drummer::notices::Kind::unsupportedLength, {}, {}, 0 });

    return list;
}

juce::StringArray DrummerPanel::noticeList (bool& warning) const
{
    const auto list = currentNotices();
    juce::StringArray out;

    for (const auto& n : list)
        out.add (juce::String::fromUTF8 (drummer::notices::text (n).c_str()));

    warning = ! list.empty() && list.front().isWarning();
    return out;
}

// --- Paint and layout ---------------------------------------------------------------------------------------------------------------

void DrummerPanel::paint (juce::Graphics& g)
{
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto& r = recipe();

    // 1. Contextual header strip.
    g.setColour (theme::panel);
    g.fillRoundedRectangle (headerBar.toFloat(), 6.0f);
    g.setColour (theme::panelRaised);
    g.drawRoundedRectangle (headerBar.toFloat().reduced (0.5f), 6.0f, 1.0f);

    // Transport status pill.
    {
        const auto pill = transportPillArea.toFloat();
        g.setColour (theme::background.brighter (0.03f));
        g.fillRoundedRectangle (pill, 5.0f);
        g.setColour (theme::panelRaised);
        g.drawRoundedRectangle (pill.reduced (0.5f), 5.0f, 1.0f);

        const float dotX = pill.getX() + 11.0f;
        const float dotY = pill.getCentreY();
        g.setColour (transportPlaying ? theme::soloOn : theme::accent.withAlpha (0.65f));
        g.fillEllipse (dotX - 3.5f, dotY - 3.5f, 7.0f, 7.0f);

        const auto text = transportPlaying
                              ? ("Playing" + dot + "Bar " + juce::String (transportBar) + "  Step " + juce::String (transportStep))
                              : juce::String ("Press Play in DAW");
        drawText (g, transportPillArea.withTrimmedLeft (20).withTrimmedRight (6), text,
                  transportPlaying ? theme::text : theme::textDim, 11.0f, juce::Justification::centredLeft, transportPlaying);
    }

    // Contextual status line (transient -> help -> notices -> fallback).
    {
        auto sr = statusArea;
        g.setFont (juce::FontOptions (11.5f));

        if (transientText.isNotEmpty())
        {
            const int w = juce::jmin (sr.getWidth(), juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), transientText) + 16);
            const auto pill = sr.withWidth (w).withSizeKeepingCentre (w, 20).toFloat();
            g.setColour (theme::accent.withAlpha (0.18f));
            g.fillRoundedRectangle (pill, 4.0f);
            g.setColour (theme::text);
            g.drawText (transientText, pill.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
        }
        else if (helpText.isNotEmpty())
        {
            g.setColour (theme::textDim);
            g.drawText (helpText, sr, juce::Justification::centredLeft, true);
        }
        else if (! shownNotices.isEmpty())
        {
            if (noticeWarning)
            {
                drawWarningTriangle (g, (float) sr.getX() + 7.0f, (float) sr.getCentreY());
                sr.removeFromLeft (18);
            }

            const auto more = shownNotices.size() > 1 ? juce::String::charToString (0x00b7) + " +" + juce::String (shownNotices.size() - 1) : juce::String();
            const int moreWidth = more.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), more) + 8;
            g.setColour (noticeWarning ? theme::text : theme::textDim);
            g.drawText (shownNotices[0], sr.withTrimmedRight (moreWidth), juce::Justification::centredLeft, true);

            if (moreWidth > 0)
            {
                const int used = juce::jmin (sr.getWidth() - moreWidth, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), shownNotices[0]) + 6);
                g.setColour (theme::textDim);
                g.drawText (more, sr.withTrimmedLeft (used).withWidth (moreWidth), juce::Justification::centredLeft, false);
            }
        }
    }

    // 2. Card frames (Left, Right, Bottom Preview).
    for (const auto& card : { leftCard, rightCard, previewCard })
    {
        g.setColour (theme::panel);
        g.fillRoundedRectangle (card.toFloat(), 8.0f);
        g.setColour (theme::panelRaised);
        g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    // 3. Left card content: Style header, steps/feel badge, tags/description, Lock protection, seed/active meta.
    drawText (g, styleCaption, "STYLE", theme::accent, 10.5f, juce::Justification::centredLeft, true);

    {
        const auto* entry = library.find (r.style);
        const auto& filter = processorRef.editorMemory.styleFilter;
        juce::String line1, line2;

        if (filter.isActive())
        {
            juce::StringArray what;
            if (filter.sources.factory) what.add ("Factory");
            if (filter.sources.yours) what.add ("Yours");
            if (filter.sources.song) what.add ("Song");
            for (const auto& t : filter.tags) what.add (juce::String::fromUTF8 (t.c_str()));
            for (const auto& t : filter.character) what.add (juce::String::fromUTF8 (t.c_str()));
            for (int p = 0; p < style::kNumPieces; ++p)
                if ((filter.pieces & (1u << p)) != 0) what.add (PieceStrip::pieceLabel (p));
            const auto needle = juce::String::fromUTF8 (filter.search.c_str()).trim();
            if (needle.isNotEmpty())
                what.add (juce::String::charToString (0x201c) + needle + juce::String::charToString (0x201d));

            const int at = style::positionOf (library, filter, r.style);
            const int n = static_cast<int> (style::filtered (library, filter).size());
            line1 = "Filter " + (at > 0 ? juce::String (at) : juce::String ("-")) + " / " + juce::String (n) + dot + what.joinIntoString (" + ");
        }
        else if (entry != nullptr)
        {
            juce::StringArray tags;
            for (const auto& t : entry->style.tags)
                tags.add (juce::String::fromUTF8 (t.c_str()));
            line1 = (tags.isEmpty() ? styleSummary (*entry) : tags.joinIntoString ("  " + juce::String::charToString (0x00b7) + "  "));
            line2 = juce::String::fromUTF8 (entry->style.description.c_str());
        }
        else if (! r.style.empty())
        {
            line1 = "Style not in library: cells stay as they are; choose another";
        }
        else
        {
            line1 = juce::String (library.styles.size()) + " styles available: click above to browse or drag XY to start";
        }

        auto info = styleInfoArea;
        if (line2.isNotEmpty())
        {
            drawText (g, info.removeFromTop (15), line1, theme::textDim, 10.5f, juce::Justification::centredLeft, false);
            g.setColour (theme::text.withAlpha (0.82f));
            g.setFont (juce::FontOptions (11.0f));
            g.drawFittedText (line2, info, juce::Justification::topLeft, 2, 1.0f);
        }
        else
        {
            g.setColour (theme::textDim);
            g.setFont (juce::FontOptions (11.0f));
            g.drawFittedText (line1, info, juce::Justification::centredLeft, 2, 1.0f);
        }
    }

    // Compact lock + active pieces pill beside Reroll Groove (Drummer Option B).
    {
        g.setColour (theme::background.brighter (0.03f));
        g.fillRoundedRectangle (lockCardArea.toFloat(), 6.0f);
        const auto plan = drummer::locks::planRows (pattern, slot, processorRef.getDrummerState());
        const int lockedCount = drummer::locks::countRows (plan.protectedRows);
        const bool hasLocks = lockedCount > 0;
        g.setColour (hasLocks ? theme::accent.withAlpha (0.55f) : theme::panelRaised);
        g.drawRoundedRectangle (lockCardArea.toFloat().reduced (0.5f), 6.0f, 1.0f);

        const int activePieces = countBits (r.pieces & (currentStyle() != nullptr ? style::piecesWithMaterial (*currentStyle()) : 0u));
        const juce::String lockLabel = hasLocks ? (juce::String (lockedCount) + " locked") : juce::String ("All unlocked");
        const juce::String activeLabel = juce::String (activePieces) + " active";
        const juce::String sep = "  " + juce::String::charToString (0x00b7) + "  ";

        auto box = lockCardArea.reduced (10, 0);
        const auto iconR = juce::Rectangle<float> ((float) box.getX(), (float) box.getCentreY() - 5.5f, 11.0f, 11.0f);
        icons.draw (g, IconId::lock, iconR, hasLocks ? theme::accent : theme::textDim.withAlpha (0.75f));
        box.removeFromLeft (16);

        g.setFont (juce::FontOptions (11.0f));
        const int lockW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), lockLabel + sep);
        drawText (g, box.removeFromLeft (juce::jmin (lockW, box.getWidth())), lockLabel + sep,
                  hasLocks ? theme::accent : theme::textDim, 11.0f, juce::Justification::centredLeft, hasLocks);
        drawText (g, box, activeLabel, theme::text.withAlpha (0.90f), 11.0f, juce::Justification::centredLeft, true);
    }

    // 4. Right card content: Kit Pieces header, Groove divider + header + labels.
    {
        auto hdr = piecesHeaderArea;
        drawText (g, hdr.removeFromLeft (280), "KIT PIECES",
                  theme::accent, 10.5f, juce::Justification::centredLeft, true);
        const auto pill = hdr.removeFromRight (102).toFloat();
        g.setColour (theme::background.brighter (0.04f));
        g.fillRoundedRectangle (pill, 4.0f);
        g.setColour (theme::panelRaised);
        g.drawRoundedRectangle (pill.reduced (0.5f), 4.0f, 1.0f);
        drawText (g, pill.toNearestInt(), "Note map order", theme::textDim, 10.0f, juce::Justification::centred);
    }

    g.setColour (theme::panelRaised);
    g.fillRect (grooveDividerArea);

    drawText (g, grooveHeaderArea, "GROOVE  " + juce::String::charToString (0x00b7) + "  THIS PART",
              theme::textDim, 10.5f, juce::Justification::centredLeft, true);
    drawText (g, swingLabelArea, "Swing", theme::text, 11.5f, juce::Justification::centredLeft);
    drawText (g, humanizeLabelArea, "Humanize timing", theme::text, 11.5f, juce::Justification::centredLeft);
    drawText (g, stepsLabelArea, "Steps", theme::textDim, 11.0f, juce::Justification::centredRight);
    drawText (g, rateLabelArea, "Rate", theme::textDim, 11.0f, juce::Justification::centredRight);

    // 5. Bottom live pattern preview header.
    drawText (g, previewHeaderArea, previewTitleText, theme::textDim, 10.5f, juce::Justification::centredLeft, true);
}

void DrummerPanel::paintOverChildren (juce::Graphics& g)
{
    if (swingSuggestion <= 0 || ! swingSlider.isVisible())
        return;

    const auto track = swingSlider.getBounds().withTrimmedRight (44 + 4).reduced (8, 0);
    const double t = (swingSuggestion - groove::kMinSwing) / (double) (groove::kMaxSwing - groove::kMinSwing);
    g.setColour (theme::soloOn);
    g.fillEllipse ((float) track.getX() + (float) t * (float) track.getWidth() - 2.5f, (float) swingSlider.getY() - 1.0f, 5.0f, 5.0f);
}

void DrummerPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! statusArea.contains (e.getPosition()) || shownNotices.size() < 2 || transientText.isNotEmpty())
        return;

    juce::PopupMenu menu;

    for (const auto& n : shownNotices)
        menu.addItem (n, false, false, nullptr);

    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (statusArea.getWidth()));
}

juce::String DrummerPanel::getTooltip()
{
    const auto pos = getMouseXYRelative();

    if (statusArea.contains (pos) && ! shownNotices.isEmpty() && transientText.isEmpty())
        return shownNotices.size() > 1 ? shownNotices.joinIntoString ("\n")
                                       : shownNotices[0] + (noticeWarning ? ". The Drummer does not change it: the notice goes away when the cause is corrected" : "");

    if (keepArea.contains (pos) || lockCardArea.contains (pos))
        return keepTooltip();

    return {};
}

#if TRADO_UI_SNAPSHOT
bool DrummerPanel::grooveFitsForSnapshot() const
{
    const auto second = swingSlider.getBounds();
    const auto third = stepsBox.getBounds();
    if (! rightCard.contains (rateBox.getBounds()) || ! rightCard.contains (humanizeSlider.getBounds())
        || ! rightCard.contains (third) || ! rightCard.contains (applyButton.getBounds())
        || ! rightCard.contains (grooveMoreButton.getBounds()) || grooveHeaderArea.getWidth() < 150
        || second.getY() < rateBox.getBottom() || third.getY() < second.getBottom()
        || swingSlider.getWidth() < 120 || humanizeSlider.getWidth() < 120)
        return false;
    for (int piece = 0; piece < style::kNumPieces; ++piece)
    {
        const auto card = pieceCards.cardBoundsForSnapshot (piece);
        const auto slider = pieceCards.mannerBoundsForSnapshot (piece);
        const auto toggle = pieceCards.toggleBoundsForSnapshot (piece);
        const auto footer = card.reduced (8, 5).removeFromBottom (14);
        if (! pieceCards.getLocalBounds().contains (card) || card.getHeight() < 55
            || slider.getY() < toggle.getBottom() || slider.getBottom() > footer.getY()
            || pieceCards.getBottom() >= rateBox.getY()) return false;
    }
    return true;
}
#endif

// The status line and, right after a notice with a single possible fix, its button (mockup 5-trado).
void DrummerPanel::layoutNotice()
{
    statusArea = noticeArea;

    const auto list = currentNotices();
    const auto repair = list.empty() ? drummer::notices::Repair {}
                                     : drummer::notices::repair (processorRef.getPattern(), processorRef.getPattern().getSelectedPattern(), list.front());
    const bool showRepair = ! repair.edit.empty() && transientText.isEmpty() && helpText.isEmpty();
    repairButton.setVisible (showRepair);

    if (! showRepair)
        return;

    repairButton.setButtonText (juce::String::fromUTF8 (repair.label.c_str()));

    // As wide as what paint() draws before the button: warning triangle, notice and "+N".
    const juce::Font font { juce::FontOptions (11.5f) };
    int textWidth = (list.front().isWarning() ? 18 : 0)
                  + juce::GlyphArrangement::getStringWidthInt (font, juce::String::fromUTF8 (drummer::notices::text (list.front()).c_str())) + 6;

    if (list.size() > 1)
        textWidth += juce::GlyphArrangement::getStringWidthInt (font, juce::String::charToString (0x00b7) + " +" + juce::String (static_cast<int> (list.size()) - 1)) + 8;

    const int width = 24 + juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (12.0f), repairButton.getButtonText());
    const int x = juce::jmin (noticeArea.getX() + textWidth + 8, noticeArea.getRight() - width);
    repairButton.setBounds (noticeArea.withX (x).withWidth (width));
    statusArea.setRight (x - 8);
}

void DrummerPanel::resized()
{
    auto area = getLocalBounds();

    // 1. Contextual header strip (34 px).
    headerBar = area.removeFromTop (34);
    {
        auto h = headerBar.reduced (8, 5);
        const int kitW = juce::jlimit (140, 230, 62 + juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (11.5f, juce::Font::bold),
                                                                                                currentNoteMapName ? currentNoteMapName() : juce::String ("General MIDI")));
        kitButton.setBounds (h.removeFromLeft (kitW));
        h.removeFromLeft (8);
        transportPillArea = h.removeFromLeft (162);
        h.removeFromLeft (10);
        keepArea = {};
        noticeArea = h;
        layoutNotice();
    }

    area.removeFromTop (8);

    // Bottom live pattern preview card: header row on top, full-width preview rows below (Drummer Option B).
    const int previewHeight = 128;
    previewCard = area.removeFromBottom (previewHeight);
    {
        auto p = previewCard.reduced (12, 8);
        auto hdr = p.removeFromTop (24);
        editSequencerButton.setBounds (hdr.removeFromRight (juce::jmin (208, hdr.getWidth() / 2)));
        hdr.removeFromRight (10);
        previewHeaderArea = hdr;
        p.removeFromTop (6);
        livePreview.setBounds (p);
    }

    area.removeFromBottom (8);

    // 3. Main two columns (~43% Left, ~57% Right).
    const int colGap = 10;
    const int leftW = (area.getWidth() - colGap) * 43 / 100;
    leftCard = area.removeFromLeft (leftW);
    area.removeFromLeft (colGap);
    rightCard = area;

    // Left column (Drummer Option B): Style selector + tags/desc, full-width XY Pad, horizontal Fills strip, Reroll + Lock status pill.
    {
        auto l = leftCard.reduced (12, 10);
        auto styleTop = l.removeFromTop (16);
        styleBadgeArea = {};
        styleTop.removeFromRight (8);
        styleCaption = styleTop;

        l.removeFromTop (5);
        auto styleRow = l.removeFromTop (34);
        prevStyleButton.setBounds (styleRow.removeFromLeft (28));
        nextStyleButton.setBounds (styleRow.removeFromRight (28));
        styleButton.setBounds (styleRow.reduced (4, 0));

        l.removeFromTop (6);
        styleInfoArea = l.removeFromTop (36);
        l.removeFromTop (8);

        auto bottomRow = l.removeFromBottom (36);
        const int rerollW = juce::jlimit (156, 240, bottomRow.getWidth() * 55 / 100);
        diceButton.setBounds (bottomRow.removeFromLeft (rerollW));
        bottomRow.removeFromLeft (8);
        lockCardArea = bottomRow;
        seedMetaArea = {};

        l.removeFromBottom (8);
        fills.setBounds (l.removeFromBottom (30));
        l.removeFromBottom (8);
        pad.setBounds (l);
    }

    // Right column: 3x3 Kit Pieces grid + compact Groove section.
    {
        auto rc = rightCard.reduced (12, 10);
        piecesHeaderArea = rc.removeFromTop (16);
        rc.removeFromTop (8);

        auto grooveArea = rc.removeFromBottom (88);
        rc.removeFromBottom (8);
        grooveDividerArea = rc.removeFromBottom (1);
        rc.removeFromBottom (8);

        pieceCards.setBounds (rc);

        // Three rows, matching 5-trado: title + Rate; Swing + timing; Steps + actions.
        auto gTop = grooveArea.removeFromTop (24);
        rateBox.setBounds (gTop.removeFromRight (juce::jmin (364, gTop.getWidth() - 166)));
        gTop.removeFromRight (4);
        rateLabelArea = gTop.removeFromRight (28);
        grooveHeaderArea = gTop;

        grooveArea.removeFromTop (8);
        auto gRow = grooveArea.removeFromTop (24);
        auto swingBox = gRow.removeFromLeft ((gRow.getWidth() - 18) / 2);
        swingLabelArea = swingBox.removeFromLeft (42);
        swingSlider.setBounds (swingBox);
        gRow.removeFromLeft (18);
        humanizeLabelArea = gRow.removeFromLeft (98);
        humanizeSlider.setBounds (gRow);

        grooveArea.removeFromTop (8);
        auto last = grooveArea.removeFromTop (24);
        stepsLabelArea = last.removeFromLeft (34);
        last.removeFromLeft (4);
        stepsBox.setBounds (last.removeFromLeft (54));
        grooveMoreButton.setBounds (last.removeFromRight (84));
        last.removeFromRight (6);
        applyButton.setBounds (last.removeFromRight (126));
    }
}

} // namespace trado::drummerui
