#include "PluginEditor.h"
#include "DrummerLocks.h"
#include "Roles.h"
#include "StepsExtend.h"

// The TradoEditor members that change what the window shows: the selected track, the edit mode and the Tracks page, the pages of
// the grid, the fold of the bottom panel and its header, the Drummer view, and the Groove and settings windows. The rest of the editor
// is in PluginEditor.cpp and the Editor*.cpp files.

void TradoEditor::selectVoice (int voice)
{
    const auto& pattern = processorRef.getPattern();
    selectedVoice = juce::jlimit (0, pattern.getNumRows() - 1, voice);
    grid.setSelectedVoice (selectedVoice);
    generatePanel.setVoice (selectedVoice);
    bottomPanel.setTrack (selectedVoice, juce::Colour (trado::iconColour (pattern.getRowIcon (selectedVoice))), juce::String::fromUTF8 (pattern.getRowLabel (selectedVoice).c_str()));
}

void TradoEditor::openLayer (std::unique_ptr<trado::ui::WindowLayer> window)
{
    closeLayer();
    layer = std::move (window);
    addAndMakeVisible (*layer);
    layer->setBounds (getLocalBounds());
    layer->toFront (true);
    layer->grabKeyboardFocus();
}

void TradoEditor::closeLayer()
{
    if (layer == nullptr)
        return;

    presetPicker = nullptr;
    if (auto* groove = dynamic_cast<GroovePanel*> (layer.get())) groove->finishEdit();
    layer->setVisible (false);
    removeChildComponent (layer.get());

    // It is closing from one of its own callbacks (a button, a key): it goes once they have returned.
    juce::MessageManager::callAsync ([owned = std::shared_ptr<trado::ui::WindowLayer> (std::move (layer))] {});
}

void TradoEditor::openGroovePanel()
{
    if (layer != nullptr && dynamic_cast<GroovePanel*> (layer.get()) != nullptr)
    {
        closeLayer();
        return;
    }

    auto panel = std::make_unique<GroovePanel> (processorRef.getPattern(), &processorRef);
    panel->onClose = [this] { closeLayer(); };
    panel->onEdited = [this] { updateUndoButtons(); drummerPanel.sync(); };
    openLayer (std::move (panel));
}

void TradoEditor::setZoom (int percent)
{
    // The whole interface is drawn at this scale (JUCE's host scale transform); the layout, the minimum size and the remembered size stay in the
    // unzoomed points, and the host window grows or shrinks with it. Not part of the project or of undo.
    percent = juce::jlimit (100, 150, percent);
    processorRef.editorMemory.zoomPercent.store (percent);
    trado::presets::saveZoom (trado::presets::defaultZoomFile(), percent); // a failure only loses the default of the next instance
    setScaleFactor (static_cast<float> (percent) / 100.0f);
}

void TradoEditor::openGearPanel()
{
    refreshUserNoteMaps();
    auto panel = std::make_unique<GearPanel> (processorRef, [this] { return buildKitMenu(); }, [this] { return noteMapName(); });
    panel->onClose = [this] { closeLayer(); };
    panel->onZoom = [this] (int percent) { setZoom (percent); };
    openLayer (std::move (panel));
}

void TradoEditor::setTracksPage (bool on)
{
    if (on && ccPage)
    {
        ccPage = false;
        processorRef.editorMemory.ccPage.store (false);
    }

    processorRef.editorMemory.tracksPage.store (on);
    grid.setTracksPage (on);
    updateViewVisibility();
    syncPages();
    ruler.repaint(); // the column titles, or the step numbers

    // The radio group: Tracks, CC, or the button of the grid's mode.
    if (on)
        tracksButton.setToggleState (true, juce::dontSendNotification);
    else if (ccPage)
        ccButton.setToggleState (true, juce::dontSendNotification);
    else
        modeButtons[static_cast<std::size_t> (grid.getMode())]->setToggleState (true, juce::dontSendNotification);
}

void TradoEditor::setCcPage (bool on)
{
    if (on && grid.isTracksPage())
    {
        processorRef.editorMemory.tracksPage.store (false);
        grid.setTracksPage (false);
    }

    ccPage = on;
    processorRef.editorMemory.ccPage.store (on);
    updateViewVisibility();

    if (on)
    {
        ccLanesView.setPage (grid.getPage());
        ccLanesView.syncFromPattern();
        ccButton.setToggleState (true, juce::dontSendNotification);
    }
    else if (grid.isTracksPage())
    {
        tracksButton.setToggleState (true, juce::dontSendNotification);
    }
    else
    {
        modeButtons[static_cast<std::size_t> (grid.getMode())]->setToggleState (true, juce::dontSendNotification);
    }

    syncPages();
    ruler.repaint();
}

void TradoEditor::updateCcButtonLabel()
{
    const auto& pattern = processorRef.getPattern();
    int active = 0;

    for (int lane = 0; lane < trado::cc::kNumLanes; ++lane)
        if (pattern.getCcEnabled (lane))
            ++active;

    if (active != shownCcEnabledCount)
    {
        shownCcEnabledCount = active;
        ccButton.setLabel (active > 0 ? ("CC (" + juce::String (active) + ")") : "CC");
    }
}

void TradoEditor::ensureSelectionVisible()
{
    const auto& pattern = processorRef.getPattern();

    if (! pattern.getHidden (selectedVoice) || grid.isTracksPage()) // the Tracks page has a row for every track, hidden or not
        return;

    // Nearest visible track below, then above; if none (every track hidden) the selection stays where it is.
    for (int i = 1; i < pattern.getNumRows(); ++i)
        for (int candidate : { selectedVoice + i, selectedVoice - i })
            if (candidate >= 0 && candidate < pattern.getNumRows() && ! pattern.getHidden (candidate))
            {
                selectVoice (candidate);
                return;
            }
}

void TradoEditor::setPanelOpen (bool open, bool resizeWindow)
{
    if (open == panelOpen)
        return;

    panelOpen = open;
    processorRef.editorMemory.panelOpen.store (open);
    bottomPanel.setOpen (open);

    if (! open)
        drummerPanel.finishGesture();

    // The grid keeps its height: the window grows or shrinks by the panel's body. setResizeLimits clamps the current size at once, so
    // the window grows before the minimum rises (otherwise 624 would first become 690 and then 786) and shrinks after it falls.
    if (resizeWindow && open)
        setSize (getWidth(), getHeight() + kFoldDelta);

    setResizeLimits (kMinWidth, open ? kMinOpenHeight : kMinFoldedHeight, 1600, 1100);

    if (resizeWindow && ! open)
        setSize (getWidth(), getHeight() - kFoldDelta);
    else if (! resizeWindow)
        resized();
}

void TradoEditor::updateViewVisibility()
{
    const bool seq = ! drummerView;

    for (auto& b : modeButtons)
        b->setVisible (seq);

    tracksButton.setVisible (seq);
    ccButton.setVisible (seq);
    pageStrip.setVisible (seq);
    lengthLabel.setVisible (seq);
    lengthBox.setVisible (seq);
    rateLabel.setVisible (seq);
    rateBox.setVisible (seq);
    grooveButton.setVisible (seq);
    followButton.setVisible (seq);
    midiLed.setVisible (seq);
    blockLed.setVisible (seq);
    ruler.setVisible (seq);
    grid.setVisible (seq && ! ccPage);
    ccLanesView.setVisible (seq && ccPage);
    bottomPanel.setVisible (seq);
    drummerPanel.setVisible (drummerView);
}

void TradoEditor::setPartLength (int newSteps)
{
    auto& pattern = processorRef.getPattern();
    const int oldSteps = pattern.getNumSteps();

    if (newSteps <= 0 || newSteps == oldSteps)
        return;

    // Decision 53: growing from the selector copies the pattern into the empty revealed steps, as one undoable edit.
    beginUndoEdit();
    pattern.setNumSteps (newSteps);
    trado::stepsextend::extend (pattern, pattern.getSelectedPattern(), oldSteps, newSteps);
    endUndoEdit();

    syncLengthBox();
    grid.repaint();
    syncPages();
    drummerPanel.sync();
    updatePanelHeader();
}

void TradoEditor::setDrummerView (bool on)
{
    // The Drummer is active only while its view is chosen: leaving it closes any gesture. Switching never writes cells.
    drummerPanel.finishGesture();
    drummerView = on;
    processorRef.editorMemory.drummerView.store (on);
    viewSwitch.setDrummer (on);
    grid.setDrummerLocks (on);
    bottomPanel.setDrummerMode (on);
    bottomPanel.setAdvanced (generatePanel.isAdvanced());
    drummerPanel.sync();
    updatePanelHeader();
    updateViewVisibility();
    resized();
    repaint();
}

void TradoEditor::updatePanelHeader()
{
    const auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    bottomPanel.setPart (slot, juce::String::fromUTF8 (pattern.getPatternName (slot).c_str()));

    if (drummerView)
    {
        bool warning = false;
        const auto notices = drummerPanel.noticeList (warning);
        bottomPanel.setNotices (notices, warning);
        bottomPanel.setKeep (drummerPanel.keepText());
    }
    else
    {
        // The Sequencer's own notice: the open hat rings over the closed one when both play in this part without a common choke group.
        const int ch = pattern.getRowOfRole (trado::style::Role::hat), oh = pattern.getRowOfRole (trado::style::Role::hatOpen);
        const auto withHits = trado::drummer::locks::rowsWithHits (pattern, slot);
        const bool shared = ch >= 0 && oh >= 0 && (ch == oh || (pattern.getChoke (ch) != 0 && pattern.getChoke (ch) == pattern.getChoke (oh)));
        juce::StringArray notices;

        if (ch >= 0 && oh >= 0 && ! shared && ((withHits >> ch) & 1u) != 0 && ((withHits >> oh) & 1u) != 0)
            notices.add ("CH and OH are not in the same choke group: the open hat rings over the closed one");

        const bool warning = notices.size() > 0;

        // A part with a Drummer recipe says so here too (the Drummer view says it of a Sequencer part): the pad can write over its steps.
        if (const auto& recipe = processorRef.getDrummerState().recipe (slot); recipe.hasStyle())
        {
            const auto* entry = drummerPanel.getLibrary().find (recipe.style);
            const auto name = juce::String::fromUTF8 ((entry == nullptr ? recipe.style : entry->style.name.empty() ? entry->style.id : entry->style.name).c_str());
            notices.add ("Drummer part: " + name + " (X " + juce::String (recipe.complexity, 2) + ", Y " + juce::String (recipe.intensity, 2)
                         + "). Moving the pad rewrites it; Keep protects your edits");
        }

        bottomPanel.setNotices (notices, warning);
        bottomPanel.setKeep ({});
    }
}

void TradoEditor::syncLengthBox()
{
    // The lengths worth a menu entry: the bars of 4/4 and of 3/4, 5/4, 6/8, 7/4 at 1/16. A part of any other length (a song may bring
    // one, E14.1) gets its own entry while it is the part on screen.
    static constexpr int kLengths[] = { 8, 12, 16, 20, 24, 28, 32, 48, 64 };
    const int current = processorRef.getPattern().getNumSteps();
    bool listed = false;

    for (int n : kLengths)
        listed = listed || n == current;

    const int wanted = listed ? 9 : 10;

    if (lengthBox.getNumItems() != wanted || (! listed && lengthBox.indexOfItemId (current) < 0))
    {
        lengthBox.clear (juce::dontSendNotification);
        bool added = listed;

        for (int n : kLengths)
        {
            if (! added && current < n)
            {
                lengthBox.addItem (juce::String (current), current);
                added = true;
            }

            lengthBox.addItem (juce::String (n), n);
        }

        if (! added)
            lengthBox.addItem (juce::String (current), current);
    }

    lengthBox.setSelectedId (current, juce::dontSendNotification);
}

#if TRADO_UI_SNAPSHOT
void TradoEditor::setLengthAndPageForSnapshot (int numSteps, int page)
{
    processorRef.getPattern().setNumSteps (numSteps);
    syncLengthBox();
    grid.setPage (page);
    ccLanesView.setPage (page);
    ruler.repaint();
    syncPages();
}
#endif

void TradoEditor::syncPages()
{
    // The visible page is UI state: it is clamped when the length shrinks. The page strip shows the page that is playing;
    // with Follow on, the view jumps there too (a manual page click turns Follow back off, see the constructor).
    const auto& pattern = processorRef.getPattern();

    if (ccPage)
    {
        const int numSteps = pattern.getCcGridSteps();
        int step = -1;

        for (int lane = 0; lane < trado::cc::kNumLanes; ++lane)
            if (pattern.getCcEnabled (lane))
                if (const int s = shownCcStep (lane); s >= 0) { step = s; break; }

        if (step < 0)
            step = shownCcStep (0);

        const int playingPage = step >= 0 ? step / StepGrid::kVisibleSteps : -1;
        const int pageBefore = ccLanesView.getPage();

        if (followPage && playingPage >= 0)
            ccLanesView.setPage (playingPage);
        else
            ccLanesView.setPage (pageBefore);

        ruler.setCcMode (true, numSteps, ccLanesView.getPage());
        pageStrip.setPages (numSteps / StepGrid::kVisibleSteps, ccLanesView.getPage());
        pageStrip.setPlayingPage (playingPage);
        return;
    }

    const int numSteps = pattern.getGridSteps();
    const int step = shownTrackStep (selectedVoice); // the page strip follows the selected track
    const int playingPage = step >= 0 ? step / StepGrid::kVisibleSteps : -1;
    const int pageBefore = grid.getPage();

    if (followPage && playingPage >= 0)
        grid.setPage (playingPage);
    else
        grid.setPage (pageBefore); // re-clamps

    ruler.setCcMode (false, numSteps, grid.getPage());

    if (grid.getPage() != pageBefore)
        ruler.repaint(); // StepRuler reads grid.getPage() itself but is a sibling, not a child: it needs its own repaint

    pageStrip.setPages (numSteps / StepGrid::kVisibleSteps, grid.getPage());
    pageStrip.setPlayingPage (playingPage);
}

void TradoEditor::setEditMode (int index)
{
    if (index >= 0 && index < (int) modeButtons.size())
    {
        grid.setMode (static_cast<EditMode> (index));
        if (ccPage)
            setCcPage (false);
        setTracksPage (false); // lights the mode's button, which also deselects the rest of the radio group
    }
}
