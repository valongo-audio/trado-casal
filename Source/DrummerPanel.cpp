#include "DrummerPanel.h"
#include "SongStyles.h"
#include "DrummerPanelDetail.h"

#include "DrummerGroove.h"
#include "DrummerNotices.h"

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
} // namespace

// --- DrummerPanel -----------------------------------------------------------------------------------------------------------------

DrummerPanel::DrummerPanel (TradoProcessor& p, icons::Cache& c)
    : processorRef (p), icons (c),
      library (p.getDrummerService().getLibrary (p.getDrummerState().songStyles)),
      pieces (c), manners (c)
{
    styleButton.setTooltip ("Style: click to browse the styles. The list shows the whole description before anything is written; "
                            "Use style writes the selected part (one undo step)");
    styleButton.onClick = [this] { openStylePicker(); };
    addAndMakeVisible (styleButton);

    // Previous / next walk the style window's filtered list and write each style as they go: with the transport running, a quick
    // way to hear the styles a filter leaves.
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

    pieces.onToggle = [this] (int piece, bool on)
    {
        beginGesture(); // first: the gesture remembers the recipe as it was, so Cmd+Z gives it back
        recipe().setPieceOn (static_cast<Piece> (piece), on);
        endGesture();

        // Switched on but silent at this point of the pad: say where it would sound.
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
    pieces.silentHint = [this] (int piece) { return silentHint (piece); };
    pieces.onHover = [this] (int piece) { pieceHovered (piece); };
    addAndMakeVisible (pieces);

    fills.onChoose = [this] (double v)
    {
        const auto& pattern = processorRef.getPattern();
        state().fills[static_cast<std::size_t> (pattern.getSelectedPattern())] = v; // the value of the selected part
        oneShotGesture();

        if (const int steps = pattern.getNumStepsAt (pattern.getSelectedPattern()); steps <= kDefaultSteps && v > 0.0)
            say ("Fills need 32 or 64 steps: this part has " + juce::String (steps));
    };
    addAndMakeVisible (fills);

    // Advanced face: the way of each piece with its die, the seed, and the groove of the part.
    manners.onBegin = [this] (int piece)
    {
        mannerFigure = drummer::preview::figureOf (currentPlan(), static_cast<Piece> (piece));
        beginGesture();
    };
    manners.onMove = [this] (int piece, double m)
    {
        recipe().setManner (static_cast<Piece> (piece), m);
        gestureChanged();
    };
    manners.onEnd = [this] (int piece)
    {
        endGesture();

        if (currentStyle() == nullptr || drummer::preview::figureOf (currentPlan(), static_cast<Piece> (piece)) != mannerFigure)
            return;

        const juce::String name (PieceStrip::pieceLabel (piece));
        say (manners.isMute (piece) ? name + " way does nothing here: one " + name + " figure at this pad position"
                                    : name + " way: the same figure until the next notch");
    };
    manners.onReroll = [this] (int piece) { rerollPiece (piece); };
    addChildComponent (manners);

    seedDice.setOffColour (theme::panelRaised);
    seedDice.setTooltip ("Reroll: a new seed, other choices of the same style with the same pieces and pad position (one undo step)");
    seedDice.onClick = [this] { if (diceButton.onClick) diceButton.onClick(); };
    addChildComponent (seedDice);

    swingSlider.setName ("Swing");
    swingSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    swingSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
    swingSlider.setRange (groove::kMinSwing, groove::kMaxSwing, 1.0);
    swingSlider.setTextValueSuffix (" %");
    swingSlider.setDoubleClickReturnValue (true, groove::kDefaultSwing);
    theme::styleSlider (swingSlider);
    swingSlider.setTooltip ("Swing of this part, the one of the Groove panel (moving it here moves it there; every part has its own), not undoable. "
                            "The green mark is what the style suggests. Double-click: straight (50 %)");
    swingSlider.onValueChange = [this]
    {
        processorRef.setSwingFromEditor (juce::roundToInt (swingSlider.getValue()));
        refreshGroove();
    };
    addChildComponent (swingSlider);

    applyButton.setColour (juce::TextButton::buttonColourId, theme::panelRaised);
    applyButton.setColour (juce::TextButton::textColourOffId, theme::text);
    applyButton.setTooltip ("Writes the swing and the humanize (velocity and timing) the style suggests into the Groove panel (choosing a style already writes the values it gives). "
                            "They apply to this part (Apply to all parts in the Groove panel copies them), and undo does not cover them. A value the style does not give "
                            "goes back to its default (straight, no humanize)");
    applyButton.onClick = [this]
    {
        if (const auto* st = currentStyle())
        {
            drummer::stylegroove::apply (processorRef.getPattern(), drummer::stylegroove::suggested (*st));
            refreshGroove();
        }
    };
    addChildComponent (applyButton);

    diceButton.setOffColour (theme::panelRaised);
    diceButton.setTooltip ("Reroll: other choices of the same style, with the same pieces and the same pad position (one undo step)");
    diceButton.onClick = [this] { reroll (kEveryRow); };
    addAndMakeVisible (diceButton);

    refresh();
}

DrummerPanel::~DrummerPanel()
{
    stopTimer();
    processorRef.endPadHostGesture();

    if (stylePicker != nullptr)
        closeStylePicker (true); // its callbacks point at this panel; what was browsed stays, as one edit
}

const style::Style* DrummerPanel::currentStyle() const
{
    const auto& id = recipe().style; // the style of the part the panel shows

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

    gesture.begin (processorRef.getPattern(), state()); // pins the section selected now and remembers its recipe (undone with the cells, D81)
    startTimerHz (60);                                  // flushes the writes the 30 Hz limit held back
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

    // A manual part: the drag writes as on any part, and its recipe starts as a copy of the last one used (the drag then moves
    // its pad). Inside the gesture, so Cmd+Z makes the part manual again with its cells as they were.
    if (! state().hasRecipe (gesture.slot()))
        if (auto start = startRecipe(); start.hasStyle())
        {
            recipe() = std::move (start);
            startedRecipe = true;

            // The style of the last recipe may come from another song: a recipe names a style of THIS song.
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

    afterWrite (gesture.update (processorRef.getPattern(), currentStyle(), state(), now()));
    refresh();
}

void DrummerPanel::endGesture (std::uint32_t extraProtectedRows)
{
    if (! gesture.isOpen())
        return;

    stopTimer();
    const int slot = gesture.slot();
    afterWrite (gesture.end (processorRef.getPattern(), currentStyle(), state(), processorRef.editorMemory.undoStacks, extraProtectedRows)
                    ? 1
                    : gesture.lastWritten());

    // The recipe a drag on a manual part copies next: the one this gesture used, whichever part it is in.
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

/** Sets the pad/pieces/manners and the choke groups of a newly chosen style as one gesture, so Cmd+Z undoes both together. The
    choke change must happen between begin() (which snapshots the pattern) and end() (which diffs it): applying it before begin()
    would make the snapshot already show the new groups and leave them out of the undo edit. */
void DrummerPanel::applyStyleChosen (const style::LibraryEntry& entry)
{
    const style::Style st = entry.style; // a copy: copying the style into the song rebuilds the library entries
    beginGesture(); // before the recipe changes: Cmd+Z gives back the part's recipe with its cells
    const auto key = copyToSong (entry);
    drummer::live::chooseStyle (recipe(), st);
    recipe().style = key;
    drummer::live::applyStyleChoke (processorRef.getPattern(), st);
    drummer::stylegroove::applyGiven (processorRef.getPattern(), st); // the groove is not part of undo (like the Groove panel)
    endGesture();
    processorRef.syncPadToRecipe();
    refreshGroove();
}

/** Choosing a style copies it into the song: the library then shows the song's copy (it wins over the catalogue's with the same id). The entry
    is not valid after this call. */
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
    endGesture();
    processorRef.endPadHostGesture();
}

void DrummerPanel::cancelGesture()
{
    stopTimer();
    gesture.cancel();
    processorRef.endPadHostGesture();
}

void DrummerPanel::afterWrite (int written)
{
    if (written > 0 && onPatternWritten)
        onPatternWritten();

    updateHeader();
}

void DrummerPanel::timerCallback()
{
    if (! gesture.isOpen())
    {
        stopTimer();
        return;
    }

    afterWrite (gesture.tick (processorRef.getPattern(), currentStyle(), state(), now()));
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
    if (pieces.onToggle)
        pieces.onToggle (piece, on);
}

void DrummerPanel::moveMannerForSnapshot (int piece, double manner)
{
    manners.onBegin (piece);
    manners.onMove (piece, manner);
    manners.onEnd (piece);
}

void DrummerPanel::rerollPieceForSnapshot (int piece)
{
    rerollPiece (piece);
}
#endif

void DrummerPanel::rerollPiece (int piece)
{
    // a new seed, written only into the rows of this piece (every other row is protected for this one write).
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
    const auto before = currentPlan();
#if TRADO_UI_SNAPSHOT
    const auto entropy = snapshotEntropy != 0 ? snapshotEntropy++ : static_cast<std::uint64_t> (juce::Time::getHighResolutionTicks());
#else
    const auto entropy = static_cast<std::uint64_t> (juce::Time::getHighResolutionTicks());
#endif
    beginGesture(); // before the seed changes: Cmd+Z gives the old seed back with the cells
    recipe().seed = live::nextSeed (recipe().seed, entropy);
    endGesture (~rows);

    if (currentStyle() == nullptr || ! gesture.hasPlan())
        return;

    // Compare the rows the reroll could change: a style without alternatives at this point may only move velocities, or nothing.
    const auto& pattern = processorRef.getPattern();
    const auto change = drummer::preview::compare (before, gesture.lastPlan(),
                                                   drummer::preview::rolesOfRows (pattern, rows & ~drummer::locks::protectedRows (pattern, pattern.getSelectedPattern(), state())));

    if (change == drummer::preview::Change::figures)
        return;

    juce::String what = "figure";

    if (rows != kEveryRow)
        for (int p = 0; p < style::kNumPieces; ++p)
            if (drummer::preview::rowsOfPiece (pattern, static_cast<Piece> (p)) == rows)
                what = juce::String (PieceStrip::pieceLabel (p)) + " figure";

    say (change == drummer::preview::Change::velocitiesOnly ? "Reroll changed velocities only: no other " + what + " at this pad position"
                                                             : "Reroll changed nothing: no other " + what + " at this pad position");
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

void DrummerPanel::showFace()
{
    const bool adv = isAdvancedOpen();

    for (auto* c : std::initializer_list<juce::Component*> { &styleButton, &prevStyleButton, &nextStyleButton, &pad, &pieces, &fills, &diceButton })
        c->setVisible (! adv);

    for (auto* c : std::initializer_list<juce::Component*> { &manners, &seedDice, &swingSlider, &applyButton })
        c->setVisible (adv);

    if (adv)
        pieceHovered (-1);

    repaint();
}

void DrummerPanel::updateManners()
{
    const auto* st = currentStyle();
    const auto& s = processorRef.getDrummerState();
    const auto& pattern = processorRef.getPattern();
    const int slot = recipeSlot();
    const auto& r = s.recipe (slot);
    const auto available = st != nullptr ? style::piecesWithMaterial (*st) : 0u;
    std::array<MannerStrip::Column, style::kNumPieces> columns {};
    const auto in = drummer::preview::inputFor (pattern, slot, st, s);
    const auto controls = live::controlsFrom (s, slot);

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        auto& c = columns[static_cast<std::size_t> (i)];
        c.available = (available & (1u << i)) != 0;
        c.manner = r.getManner (static_cast<Piece> (i));

        if (c.available)
            c.notches = drummer::preview::mannerNotches (in, controls, r.seed, static_cast<Piece> (i));
    }

    manners.setColumns (columns, st != nullptr);
}

#if TRADO_UI_SNAPSHOT
void DrummerPanel::chooseFillsForSnapshot (int button)
{
    if (fills.onChoose)
        fills.onChoose (FillsButtons::valueOf (button));
}
#endif

void DrummerPanel::pieceHovered (int piece)
{
    hoveredPiece = piece;
    const auto* st = currentStyle();

    if (piece < 0 || st == nullptr)
    {
        pad.setZone ({}, 0, 0, {});
        return;
    }

    // Where the piece sounds, with everything else as it is now (sampled through the pure generator; nothing is written).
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
        silentHintsValid = 0; // the silent pieces may sound somewhere else now
    }
    std::array<PieceStrip::PieceView, style::kNumPieces> views {};

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        auto& v = views[static_cast<std::size_t> (i)];
        v.available = (available & (1u << i)) != 0;
        v.on = r.isPieceOn (static_cast<Piece> (i));
        v.sounds = (sounding & (1u << i)) != 0;
    }

    pieces.setPieces (views, st != nullptr ? styleName (*st) : juce::String());
    pad.setNotches (st != nullptr ? drummer::preview::figureNotches (*st, r.pieces) : std::vector<double>());
    fills.setPart (slot + 1, pattern.getNumStepsAt (slot));
}

void DrummerPanel::setAdvanced (bool open)
{
    // Not undoable and not a gesture: the fold is a saved setting of the panel (DrummerState::advanced).
    state().advanced = open;
    refresh(); // tells the editor (onAdvancedChanged)
}

// --- Widgets <- state -----------------------------------------------------------------------------------------------------------------

void DrummerPanel::sync()
{
    const int section = processorRef.getPattern().getSelectedPattern();

    if (! refreshed || shown != processorRef.getDrummerState() || section != shownSection)
        refresh(); // another part shows its own recipe
    else if (section != shownSection || processorRef.getPattern().getNumStepsAt (section) != shownSteps)
    {
        shownSection = section;
        shownSteps = processorRef.getPattern().getNumStepsAt (section);
        fills.setValue (processorRef.getDrummerState().fills[static_cast<std::size_t> (section)]); // each part keeps its own value
        updatePreview();
    }

    refreshGroove(); // the Groove panel may have moved the swing
    updatePreview(); // one plan: a guide the user edited by hand may change what sounds
    updateHeader();
}

void DrummerPanel::updateHeader()
{
    bool warning = false;
    const auto keep = keepText();
    const auto notices = noticeList (warning);

    if (keep != shownKeep || notices != shownNotices)
    {
        shownKeep = keep;
        shownNotices = notices;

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

    return tip + " A track is kept when it has the Drummer lock of this part (click the lock in its row; editing it by hand "
                 "in this view locks it) or the Generate lock";
}

void DrummerPanel::refreshStyleButton()
{
    const auto& id = recipe().style;

    if (const auto* st = currentStyle())
        styleButton.setStyleName (styleName (*st) + (library.find (id) != nullptr && library.find (id)->fromSong ? "  · Song" : ""), true); // one of the song's own
    else if (! id.empty())
        styleButton.setStyleName ("Not available: " + juce::String::fromUTF8 (id.c_str()), false);
    else
        styleButton.setStyleName (library.styles.empty() ? "No styles found" : "Choose a style", false);

    // < > can go somewhere when the list holds a style other than the one in use.
    const auto& filter = processorRef.editorMemory.styleFilter;
    const auto list = style::filtered (library, filter);
    const bool canStep = list.size() > (style::positionOf (library, filter, id) > 0 ? 1u : 0u);
    prevStyleButton.setEnabled (canStep);
    nextStyleButton.setEnabled (canStep);
    repaint (summaryArea);
}

void DrummerPanel::reloadLibrary()
{
    processorRef.getDrummerService().reload (processorRef.getDrummerState().songStyles); // user JSON files read again; current cells stay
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
    styleSaved = state();
    grooveSaved = drummer::stylegroove::current (processorRef.getPattern());
    beginGesture(); // open for the whole visit: every style looked at is written, and Done records them as one edit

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
    // The song's own style is kept as the text it travels as; the file is that JSON, written in a readable form, in the user's folder.
    for (const auto& text : processorRef.getDrummerState().songStyles)
    {
        juce::var parsed;

        if (! juce::JSON::parse (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())), parsed).wasOk()
            || parsed.getProperty ("id", {}).toString().toStdString() != id)
            continue;

        const auto folder = style::defaultUserDirectory();
        auto file = folder.getChildFile (juce::String::fromUTF8 (id.c_str()) + ".json");

        for (int n = 2; file.exists() && n < 1000; ++n) // never replaces a file of the user's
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
    drummer::stylegroove::apply (processorRef.getPattern(), grooveSaved); // every preview starts from the groove the part had
    drummer::stylegroove::applyGiven (processorRef.getPattern(), st);
    refreshGroove();
    gestureChanged(); // writes now (at most 30 a second; the timer flushes the rest) and refreshes the widgets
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

    // Closed from one of its own buttons: it is deleted once that handler has returned.
    juce::MessageManager::callAsync ([owned = std::shared_ptr<StylePicker> (std::move (stylePicker))] {});
}

void DrummerPanel::refresh()
{
    const auto& s = processorRef.getDrummerState();

    if (processorRef.getDrummerService().ensureSynced (s.songStyles)) // another song came in: its own styles, on top of the library
    {
        style::dropMissingTags (processorRef.editorMemory.styleFilter, library);

        if (stylePicker != nullptr)
            stylePicker->refresh();
    }

    const int section = recipeSlot();
    const auto& r = s.recipe (section);
    const bool styleChanged = ! refreshed || section != shownSection || r.style != shown.recipe (shownSection).style;
    const bool advancedChanged = ! refreshed || s.advanced != shown.advanced; // a click, or a project loaded with the card open / folded
    shown = s;
    shownSection = section;
    refreshed = true;

    if (styleChanged)
        refreshStyleButton();

    const auto* st = currentStyle();
    shownSteps = processorRef.getPattern().getNumStepsAt (shownSection);
    updatePreview();

    if (hoveredPiece >= 0)
        pieceHovered (hoveredPiece); // the zone depends on everything else too

    pad.setPoint ({ r.complexity, r.intensity });

    // A manual part: the pad off with a hint; a drag starts its recipe when there is one to copy, otherwise choose a style.
    const bool manual = ! r.hasStyle();
    const bool canStart = manual && startRecipe().hasStyle();
    pad.setManual (! manual ? juce::String() : canStart ? juce::String ("No recipe. Drag to start one") : juce::String ("No recipe. Choose a style"));
    pad.setEnabled (st != nullptr || canStart);
    fills.setValue (s.fills[static_cast<std::size_t> (shownSection)]);
    fills.setEnabled (st != nullptr);
    diceButton.setEnabled (st != nullptr);

    seedDice.setEnabled (st != nullptr);
    applyButton.setEnabled (st != nullptr);

    if (advancedChanged)
        showFace();

    // The ways' notches sample the generator along each way: on the Advanced face only, and not on every move of a drag.
    if (isAdvancedOpen() && ! gesture.isOpen())
        updateManners();
    else if (isAdvancedOpen())
        manners.repaint();

    refreshGroove();
    repaint();

    if (advancedChanged && onAdvancedChanged)
        onAdvancedChanged(); // the editor updates the header's switch
}

void DrummerPanel::refreshGroove()
{
    const auto* st = currentStyle();
    const auto& pattern = processorRef.getPattern();

    if (! swingSlider.isMouseButtonDown())
        swingSlider.setValue (pattern.getSwing(), juce::dontSendNotification);

    const int suggestion = drummer::stylegroove::suggestedSwing (st).value_or (0);
    juce::String text;

    if (st != nullptr)
    {
        const auto& gr = st->suggested;
        text = styleName (*st) + " suggests ";

        if (! gr.swing && ! gr.humanizeVelocity && ! gr.humanizeTiming)
            text << "no groove of its own (straight)";
        else
        {
            juce::StringArray parts;
            if (gr.swing) parts.add ("swing " + juce::String (*gr.swing) + " %");
            if (gr.humanizeVelocity) parts.add ("humanize " + juce::String (*gr.humanizeVelocity));
            if (gr.humanizeTiming) parts.add (juce::String (*gr.humanizeTiming) + " ms");
            text << parts.joinIntoString (", ");
        }

        if (drummer::stylegroove::current (pattern) == drummer::stylegroove::suggested (*st))
            text << " (the Groove panel has it)";
    }
    else
        text = "Choose a style first";

    if (text != suggestionText || suggestion != swingSuggestion)
    {
        suggestionText = text;
        swingSuggestion = suggestion;
        repaint();
    }
}

std::vector<drummer::notices::PanelNotice> DrummerPanel::currentNotices() const
{
    const auto& pattern = processorRef.getPattern();
    std::string startStyle; // a manual part: the style a drag of the pad would start its recipe from

    if (! recipe().hasStyle())
        if (const auto* entry = library.find (startRecipe().style))
            startStyle = styleName (entry->style).toStdString();

    auto list = drummer::notices::collect (drummer::notices::inputFrom (pattern, pattern.getSelectedPattern(),
                                                                        processorRef.getDrummerState(), currentStyle(), startStyle));

    // A gesture pinned to a section whose length the Drummer cannot write (unreachable while Pattern only accepts 16 / 32 / 64).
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
    // The background, the colour bar and the header (title, notices, keep text) belong to the panel around this body (BottomPanel).
    if (isAdvancedOpen())
    {
        const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";
        const auto seed = recipe().seed;
        drawText (g, seedCaption, "SEED", theme::textDim, 10.0f);
        g.setColour (theme::panelRaised);
        g.fillRoundedRectangle (seedArea.toFloat(), 4.0f);
        drawText (g, seedArea, juce::String (static_cast<juce::int64> (seed % 1000000)), theme::text, 12.5f, juce::Justification::centred);
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawFittedText ("Same style, pad and pieces with the same seed: the same part", seedTextArea, juce::Justification::topLeft, 2, 1.0f);
        drawText (g, wayCaption, "WAY  (SIMPLER " + juce::String::charToString (0x2190) + " " + juce::String::charToString (0x2192)
                                     + " RICHER)" + dot + "REROLL ONE PIECE", theme::textDim, 10.0f);
        drawText (g, grooveCaption, "GROOVE" + dot + "THIS PART", theme::textDim, 10.0f); // the selected part's, like the Groove panel
        drawText (g, swingLabelArea, "Swing", theme::text, 12.0f);
        drawText (g, suggestionArea, suggestionText, theme::textDim, 10.5f);
        return;
    }

    drawText (g, styleCaption, "STYLE", theme::textDim, 10.0f);
    juce::String summary;

    const auto& filter = processorRef.editorMemory.styleFilter;

    if (filter.isActive())
    {
        // With a filter, the line says where < > are in its list and what the list is.
        juce::StringArray what;

        if (filter.sources.factory)
            what.add ("Factory");

        if (filter.sources.yours)
            what.add ("Yours");

        if (filter.sources.song)
            what.add ("Song");

        for (const auto& t : filter.tags)
            what.add (juce::String::fromUTF8 (t.c_str()));

        const auto needle = juce::String::fromUTF8 (filter.search.c_str()).trim();

        if (needle.isNotEmpty())
            what.add (juce::String::charToString (0x201c) + needle + juce::String::charToString (0x201d));

        const int at = style::positionOf (library, filter, recipe().style);
        const int n = static_cast<int> (style::filtered (library, filter).size());
        summary = (at > 0 ? juce::String (at) : juce::String ("-")) + " / " + juce::String (n) + "  " + juce::String::charToString (0x00b7) + "  "
                  + what.joinIntoString (" + ");
    }
    else if (const auto* entry = library.find (recipe().style))
        summary = styleSummary (*entry);
    else if (! recipe().style.empty())
        summary = "Not in the library: its cells stay; choose another";
    else
        summary = juce::String (library.styles.size()) + " styles: click to browse";

    drawText (g, summaryArea, summary, theme::textDim, 10.5f);
    drawText (g, diceCaption, "Reroll", theme::textDim.withMultipliedAlpha (diceButton.isEnabled() ? 1.0f : 0.4f), 10.5f,
              juce::Justification::centred);
}

void DrummerPanel::paintOverChildren (juce::Graphics& g)
{
    // The style's swing: a green mark over the Swing slider's track.
    if (! isAdvancedOpen() || swingSuggestion <= 0 || ! swingSlider.isVisible())
        return;

    const auto track = swingSlider.getBounds().withTrimmedRight (52 + 4).reduced (8, 0);
    const double t = (swingSuggestion - groove::kMinSwing) / (double) (groove::kMaxSwing - groove::kMinSwing);
    g.setColour (theme::soloOn);
    g.fillEllipse ((float) track.getX() + (float) t * (float) track.getWidth() - 2.5f, (float) swingSlider.getY() - 1.0f, 5.0f, 5.0f);
}

void DrummerPanel::resized()
{
    // Basic face (layout B): style | pad | the eight pieces | Fills | dice. From the right: the dice and Fills keep their width, the pad
    // its 150 px; the pieces narrow a little at the minimum width so the style's name keeps room for two lines.
    auto row = getLocalBounds().reduced (16, 0);
    auto dice = row.removeFromRight (52);
    diceButton.setBounds (dice.getCentreX() - 21, 18, 42, 42);
    diceCaption = { dice.getX(), 64, dice.getWidth(), 14 };
    row.removeFromRight (10);
    fills.setBounds (row.removeFromRight (104).withY (6).withHeight (68));
    row.removeFromRight (10);

    const int cell = row.getWidth() - 150 - 14 - 8 - 8 * 46 >= 190 ? 46 : 40;
    pieces.setBounds (row.removeFromRight (8 * cell).withY (12).withHeight (PieceStrip::kButtonHeight + PieceStrip::kNameHeight + 4));
    row.removeFromRight (8);
    pad.setBounds (row.removeFromRight (150).withY (8).withHeight (66 + XYPad::kLabelHeight + 2));
    row.removeFromRight (14);

    styleCaption = { row.getX(), 6, row.getWidth(), 12 };
    {
        auto styleRow = juce::Rectangle<int> (row.getX(), 20, row.getWidth(), 42);
        prevStyleButton.setBounds (styleRow.removeFromLeft (22));
        nextStyleButton.setBounds (styleRow.removeFromRight (22));
        styleButton.setBounds (styleRow.reduced (3, 0));
    }
    summaryArea = { row.getX(), 65, row.getWidth(), 16 };

    // Advanced face (layout B): seed | the way of each piece and its die | the groove of the part.
    auto adv = getLocalBounds().reduced (16, 0);
    auto seed = adv.removeFromLeft (150);
    seedCaption = { seed.getX(), 6, seed.getWidth(), 12 };
    seedArea = { seed.getX(), 22, 72, 26 };
    seedDice.setBounds (seed.getX() + 78, 21, 30, 28);
    seedTextArea = { seed.getX(), 54, seed.getWidth(), 30 };
    adv.removeFromLeft (14);

    auto groove = adv.removeFromRight (getWidth() < 900 ? 240 : 270);
    adv.removeFromRight (20);
    grooveCaption = { groove.getX(), 6, groove.getWidth(), 12 };
    swingLabelArea = { groove.getX(), 22, 44, 22 };
    swingSlider.setBounds (groove.getX() + 48, 22, juce::jmin (groove.getWidth() - 48, 200), 22);
    suggestionArea = { groove.getX(), 46, groove.getWidth(), 14 };
    applyButton.setBounds (groove.getX(), 64, 150, 22);

    wayCaption = { adv.getX(), 6, adv.getWidth(), 12 };
    manners.setBounds (adv.getX(), 22, juce::jmin (adv.getWidth(), 8 * 60), 64);
}

} // namespace trado::drummerui
