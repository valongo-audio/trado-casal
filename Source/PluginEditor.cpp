#include "PluginEditor.h"
#include "TopBarLayout.h"
#include "Presets.h"
#include "StepsExtend.h"

// TradoEditor: construction, layout and keys. The rest of the class is split by area: EditorView.cpp (what the window shows),
// EditorTimer.cpp (timer and lights), EditorUndo.cpp, EditorParts.cpp, EditorPresets.cpp (presets, songs, note maps) and
// EditorMidiFiles.cpp (File menu, .mid export and import).

using trado::IconId;
namespace theme = trado::theme;

// --- TradoEditor ------------------------------------------------------------

TradoEditor::TradoEditor (TradoProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p), rateBox (p.getPattern(), p.editorMemory.undoStacks),
      grid (p, icons), ccLanesView (p), ruler (grid), generatePanel (p, icons), drummerPanel (p, icons)
{
    pageStrip.leftInset = 0; // the strip starts after the view selector (see resized)
    pageStrip.onPageSelected = [this] (int page)
    {
        followPage = false; // a manual page click means the user is driving, not the playhead
        followButton.setToggleState (false, juce::dontSendNotification);

        if (ccPage)
            ccLanesView.setPage (page);
        else
            grid.setPage (page);

        ruler.repaint(); // StepRuler reads grid.getPage() itself but is a sibling, not a child: it needs its own repaint
        syncPages();
    };

    followButton.setClickingTogglesState (true);
    followButton.setTooltip ("Follow: the visible page jumps to whichever one is playing");
    followButton.onClick = [this] { followPage = followButton.getToggleState(); syncPages(); };
    addAndMakeVisible (followButton);

    setLookAndFeel (&lookAndFeel);
    setWantsKeyboardFocus (true);
    grid.setWantsKeyboardFocus (true);

    // Edit-mode selector (Step | Velocity | Repeat | Chance | Condition). The labels are short so five buttons fit at the minimum width;
    // the tooltips carry the full names. Step is home: a click on the mode (or on Tracks) that is already on goes back to it.
    struct Mode { IconId icon; const char* label; const char* tip; };
    const std::array<Mode, 5> modes { { { IconId::modeStep, "Step", "Step On/Off: click or drag to switch steps on and off" },
                                        { IconId::modeVelocity, "Velocity", "Velocity / value: drag a step up or down to set its velocity. Click again: back to Step" },
                                        { IconId::modeRepeat, "Repeat", "Note Repeat: drag a step up or down to split it into 1-4 notes. Click again: back to Step" },
                                        { IconId::modeChance, "Chance", "Chance: drag a step up or down to set its probability. Click again: back to Step" },
                                        { IconId::modeCondition, "Condition", "Condition: click a step to choose which laps it plays on (1:2, 2:4, first...). Alt+click resets it. Click again: back to Step" } } };

    for (size_t i = 0; i < modes.size(); ++i)
    {
        auto b = std::make_unique<theme::IconButton> (icons, modes[i].icon, modes[i].label);
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1);
        b->setToggleState (i == 0, juce::dontSendNotification);
        b->setTooltip (modes[i].tip);
        b->onClick = [this, i]
        {
            // A click on another button of the group turns this one off with a click notification of its own (JUCE's radio group):
            // that is not a click on this one. Acting on it lit Step next to the mode just chosen.
            if (! modeButtons[i]->getToggleState())
                return;

            // The radio group keeps a clicked button on, so "already on" is read from the grid, which has not changed yet.
            const bool wasOn = grid.getMode() == static_cast<EditMode> (i) && ! grid.isTracksPage() && ! ccPage;
            setEditMode (wasOn ? 0 : static_cast<int> (i));
        };
        addAndMakeVisible (*b);
        modeButtons[i] = std::move (b);
    }

    // The Tracks page (E10.6, layout C): the sixth button of the row, apart from the modes but in their radio group.
    tracksButton.setClickingTogglesState (true);
    tracksButton.setRadioGroupId (1);
    tracksButton.setTooltip ("Tracks: the settings of every track in columns (level, steps, rate, direction, rotation, choke, note length, swing, lock, hide). "
                             "A mode button shows the steps again; a click on Tracks again goes back to Step");
    tracksButton.onClick = [this]
    {
        if (! tracksButton.getToggleState())
            return; // turned off by a click on a mode button (see the modes above), not clicked itself

        if (grid.isTracksPage() && ! ccPage)
            setEditMode (0); // already on: back to the steps, in Step
        else
            setTracksPage (true);
    };
    addAndMakeVisible (tracksButton);

    // The CC lanes page (E17, D130, Option A): right next to Tracks in the same radio group.
    ccButton.setClickingTogglesState (true);
    ccButton.setRadioGroupId (1);
    ccButton.setTooltip ("CC lanes: up to 4 MIDI CC automation lanes (Latch or Slide, independent CC, channel and loop length). "
                         "A mode button shows the steps again; a click on CC again goes back to Step");
    ccButton.onClick = [this]
    {
        if (! ccButton.getToggleState())
            return;

        if (ccPage)
            setEditMode (0);
        else
            setCcPage (true);
    };
    addAndMakeVisible (ccButton);
    updateCcButtonLabel();


    syncButton.setTooltip ("Sync: on, Trado plays when the host plays. Off, it stays silent on Play so the MIDI recorded in the host plays alone "
                           "(test notes and pads still sound). The number is the host's tempo, dimmed while the host is not calling Trado");
    syncButton.setToggleState (processorRef.getPattern().getHostSync(), juce::dontSendNotification);
    syncButton.onClick = [this] { processorRef.setHostSyncFromEditor (syncButton.getToggleState()); };
    addAndMakeVisible (syncButton);

    gearButton.setTooltip ("Settings: MIDI output channel and MIDI input (channel, base note of the control notes)");
    gearButton.onClick = [this] { openGearPanel(); };
    addAndMakeVisible (gearButton);

    lengthLabel.setText ("Steps", juce::dontSendNotification); // of the part, next to it; a track's own length is "Track steps"
    lengthLabel.setColour (juce::Label::textColourId, theme::textDim);
    lengthLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (lengthLabel);

    syncLengthBox(); // item id == number of steps
    lengthBox.setTooltip ("Steps of this part: 16, 32 and 64 are 1, 2 and 4 bars of 4/4 at 1/16 (the Drummer writes only those); "
                          "12 is a bar of 3/4 or 6/8, 20 of 5/4, 28 of 7/4. Growing it repeats the part into the new empty steps (one undo step). "
                          "A track can loop over its own length: Track steps, on the Tracks page");
    lengthBox.onChange = [this] { setPartLength (lengthBox.getSelectedId()); };
    addAndMakeVisible (lengthBox);

    rateLabel.setText ("Rate", juce::dontSendNotification);
    rateLabel.setColour (juce::Label::textColourId, theme::textDim);
    rateLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (rateLabel);

    rateBox.onEdited = [this] { updateUndoButtons(); };
    addAndMakeVisible (rateBox);

    addAndMakeVisible (pageStrip);

    // Parts, copy / clear / rename / switch mode, and presets. Everything sits in the free zone above the track strips.
    songDirectory = trado::presets::defaultSongDirectory();
    kitDirectory = trado::presets::defaultKitDirectory();
    lastNoteMapFile = trado::presets::defaultLastNoteMapFile();
    lastNoteMap = trado::presets::loadLastNoteMap (lastNoteMapFile);
    refreshUserNoteMaps();

    // The song bar: the parts as blocks in song order; it replaces the part selector of row 1 and the parts window.
    {
        trado::ui::SongBarColours colours;
        colours.background = theme::background;
        colours.panel = theme::panel;
        colours.cell = theme::panelRaised;
        colours.ink = theme::text;
        colours.dim = theme::textDim;
        colours.accent = theme::accent;
        colours.second = theme::soloOn;
        colours.kind = { juce::Colour (0xff6b7385), theme::accent, theme::muteOn, juce::Colour (0xffb794f6) }; // neutral, verse, chorus, other
        songBar.setColours (colours);
    }
    songBar.setMinBlockWidth (75.0f);
    songBar.onSelect = [this] (int slot) { selectPattern (slot); };
    songBar.onRename = [this] (int slot) { renamePattern (slot); };
    songBar.onContext = [this] (int slot) { showPartContextMenu (slot); };
    songBar.onMove = [this] (int from, int to) { movePartTo (from, to); };
    songBar.onAdd = [this] { showAddPartMenu(); };
    songBar.onExpand = [this] { openSongView(); };
    addAndMakeVisible (songBar);


    fileButton.setTooltip ("File menu: import a .mid into this part, export .mid files, and the actions of this part (copy, clear, rename, when a change of part takes effect)");
    fileButton.onClick = [this] { showFileMenu(); };
    addAndMakeVisible (fileButton);
    presetsButton.setTooltip ("Presets: one searchable list of the presets of a single part and of all the parts. Double-click loads one. Track settings are not stored");
    presetsButton.setStyleName ("Presets", false);
    presetsButton.onClick = [this] { showPresetPicker(); };
    addAndMakeVisible (presetsButton);
    songPrev.setTooltip ("Previous song of the Presets list, as that window shows it (its search, tags and order). It loads like the window does: it asks before replacing steps");
    songNext.setTooltip ("Next song of the Presets list, as that window shows it (its search, tags and order). It loads like the window does: it asks before replacing steps");
    songPrev.onClick = [this] { stepSong (-1); };
    songNext.onClick = [this] { stepSong (1); };
    addAndMakeVisible (songPrev);
    addAndMakeVisible (songNext);

    exportHandle.setTooltip ("Export MIDI using each part's real Song Mode bars: drag Part or Song to the DAW, click to save, or click the arrow for more options.");
    exportHandle.onClickPart = [this] { saveMidiDialog(); };
    exportHandle.onDragPart = [this] { dragMidiToHost(); };
    exportHandle.onClickSong = [this] { saveSongMidiDialog(); };
    exportHandle.onDragSong = [this] { dragSongMidiToHost(); };
    exportHandle.onMenu = [this] { trado::ui::menus::show (buildExportMenu(), *this, juce::PopupMenu::Options().withTargetComponent (exportHandle)); };
    addAndMakeVisible (exportHandle);
    exportDirectory = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    songFileDirectory = songDirectory;
    updateSongBar();

    grooveButton.setTooltip ("Groove of the selected part: swing, humanize, beat emphasis, accent velocity, note length and flam time; every part has its own. Lit while any of them is not at its default");
    grooveButton.onClick = [this] { openGroovePanel(); };
    grooveButton.setToggleState (GroovePanel::isActive (processorRef.getPattern()), juce::dontSendNotification);
    grooveButton.setOffColour (theme::panel.withAlpha (0.55f));
    addAndMakeVisible (grooveButton);



    grid.onVoiceSelected = [this] (int voice) { selectVoice (voice); };
    grid.onRowMenu = [this] (int voice) { showRowMenu (voice); };
    grid.onAddRow = [this] { insertRow (processorRef.getPattern().getNumRows()); };
    grid.onSelectionChanged = [this] { ruler.repaint(); };
    grid.onEditBegin = [this]
    {
        gridEdit = true;
        beginUndoEdit();
    };
    grid.onDrummerLockChanged = [this] { drummerPanel.sync(); };
    grid.onTransient = [this] (const juce::String& message) { bottomPanel.showTransient (message); };
    grid.onEditEnd = [this] { endUndoEdit(); };
    generatePanel.onEditBegin = [this] { beginUndoEdit(); };
    generatePanel.onEditEnd = [this] { endUndoEdit(); };
    generatePanel.onPatternChanged = [this] { grid.repaint(); };

    undoButton.setTooltip ("Undo the last edit of the part (cells, values, notes, rotation, rate, direction, choke, note length, level, track length). "
                           "Part groove and Rate are included; one drag is one step. Mute, solo and visibility are not undoable");
    redoButton.setTooltip ("Redo");
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    clearUndoHistoryIfStateChanged();
    updateUndoButtons();

    addAndMakeVisible (ruler);

    // Dedicated Drummer workspace (D163): full body below Row 1 and SongBar when Drummer view is selected.
    viewSwitch.setTooltip ("Sequencer: the 14-track step grid and Generate panel. Drummer: dedicated style, XY pad, kit pieces, and live preview workspace. "
                           "The view is not saved in the project; a new instance starts with the last one chosen");
    viewSwitch.onChange = [this] (bool on)
    {
        setDrummerView (on);
        if (processorRef.editorMemory.keepWindowSize)
            trado::presets::saveDrummerView (trado::presets::defaultViewFile(), on); // a failure only loses it
    };
    addAndMakeVisible (viewSwitch);
    drummerPanel.onPatternWritten = [this] { grid.repaint(); updateSongBar(); };
    drummerPanel.onGestureEnded = [this] { updateUndoButtons(); grid.repaint(); updateSongBar(); };
    drummerPanel.onAdvancedChanged = [this]
    {
        if (drummerView)
            bottomPanel.setAdvanced (generatePanel.isAdvanced());
    };
    drummerPanel.onHeaderChanged = [this] { updatePanelHeader(); };
    drummerPanel.onTransient = [this] (const juce::String& message) { bottomPanel.showTransient (message); };
    drummerPanel.onOpenSequencer = [this]
    {
        setDrummerView (false);
        if (processorRef.editorMemory.keepWindowSize)
            trado::presets::saveDrummerView (trado::presets::defaultViewFile(), false);
    };
    drummerPanel.onOpenGroove = [this] { openGroovePanel(); };
    drummerPanel.onStepsChanged = [this] (int newSteps) { setPartLength (newSteps); };
    drummerPanel.buildKitMenu = [this] { return buildKitMenu(); };
    drummerPanel.currentNoteMapName = [this] { return noteMapName(); };
    addChildComponent (drummerPanel);

    // The bottom panel hosts Generate in Sequencer view; hidden in dedicated Drummer view.
    bottomPanel.setSequencerBody (generatePanel);
    bottomPanel.onFold = [this] { setPanelOpen (! panelOpen, true); };
    bottomPanel.onFaceChanged = [this] (bool advanced)
    {
        generatePanel.setAdvanced (advanced);
    };
    bottomPanel.keepTooltip = [this] { return drummerPanel.keepTooltip(); };
    addAndMakeVisible (bottomPanel);
    statusHelp.suppressTarget = &drummerPanel;
    statusHelp.onHelp = [this] (const juce::String& text) { drummerPanel.setHelp (text); };
    addMouseListener (&statusHelp, true);
    liveNoticeDismiss.onDown = [this] { processorRef.dismissLiveNotice(); };
    addMouseListener (&liveNoticeDismiss, true);
    shownLivePatchWrites = processorRef.getLivePatchWrites();
    shownLiveNotice = processorRef.getLiveNotice();

    // Diagnostics: "blocks" lights while the host calls processBlock; "MIDI" when events were really added to the output.
    midiLed.setTooltip ("MIDI: lights when Trado adds MIDI events to its output");
    blockLed.setTooltip ("Blocks: lights while the host calls Trado's processBlock. Studio Pro only does it while the transport is running; other hosts may also call it stopped");
    lastMidiCount = processorRef.getMidiEventCount();
    lastBlockCount = processorRef.getBlockCount();
    addAndMakeVisible (midiLed);
    addAndMakeVisible (blockLed);
    addAndMakeVisible (grid);
    ccLanesView.onEditBegin = [this] { beginUndoEdit(); };
    ccLanesView.onEditEnd = [this] { endUndoEdit(); };
    ccLanesView.onLanesChanged = [this]
    {
        updateCcButtonLabel();
        syncPages();
    };
    addChildComponent (ccLanesView);

    if (processorRef.editorMemory.starter && processorRef.editorMemory.starterFingerprint == 0)
    {
        processorRef.editorMemory.starterFingerprint = songFingerprint();
        auto& song = processorRef.getDrummerState().song;
        if (! song.name.empty() && song.savedFingerprint == 0)
            song.savedFingerprint = processorRef.editorMemory.starterFingerprint;
    }
    updateSongStatus();

    // Size and fold state of the last editor of this instance (kept in the processor for the session, not in the project).
    panelOpen = processorRef.editorMemory.panelOpen.load();
    drummerView = processorRef.editorMemory.drummerView.load();
    viewSwitch.setDrummer (drummerView);
    grid.setDrummerLocks (drummerView);
    bottomPanel.setOpen (panelOpen);
    bottomPanel.setDrummerMode (drummerView);
    bottomPanel.setAdvanced (generatePanel.isAdvanced());
    drummerPanel.sync();
    updatePanelHeader();
    setResizeLimits (kMinWidth, panelOpen ? kMinOpenHeight : kMinFoldedHeight, 1600, 1100);
    setResizable (true, true);

    setScaleFactor (static_cast<float> (processorRef.editorMemory.zoomPercent.load()) / 100.0f); // before setSize: the host window follows

    const int rememberedWidth = processorRef.editorMemory.width.load(), rememberedHeight = processorRef.editorMemory.height.load();
    setSize (rememberedWidth >= kMinWidth ? rememberedWidth : kDefaultWidth,
             rememberedHeight > 0 ? rememberedHeight : (panelOpen ? kDefaultHeight : kFoldedHeight));

    if (processorRef.editorMemory.ccPage.load())
        setCcPage (true);
    else
        setTracksPage (processorRef.editorMemory.tracksPage.load());

    updateViewVisibility();
    selectVoice (0);
    startTimerHz (30);
}

TradoEditor::~TradoEditor()
{
    stopTimer();
    removeMouseListener (&statusHelp);
    removeMouseListener (&liveNoticeDismiss);

    if (processorRef.editorMemory.keepWindowSize) // for the next instance and the next run of the host; a failure only loses it
        trado::presets::saveWindowSize (trado::presets::defaultWindowSizeFile(), { getWidth(), getHeight() + (panelOpen ? 0 : kFoldDelta) });

    drummerPanel.finishGesture();
    layer.reset(); // its callbacks point at this editor
    unsavedWindow.deleteAndZero();

    setLookAndFeel (nullptr);
}

void TradoEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    // The product name, beside the File menu (the same place as Casal's wordmark).
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("T R A D O", wordmarkArea, juce::Justification::centred);
    paintLiveNotice (g);

    // Sequencer row 2 visual grouping (Option A): step-edit modes separated from Tracks / CC page tabs.
    if (! drummerView && ! modeGroupArea.isEmpty() && ! viewGroupArea.isEmpty())
    {
        for (const auto& grp : { modeGroupArea, viewGroupArea })
        {
            g.setColour (theme::panel);
            g.fillRoundedRectangle (grp.toFloat(), 6.0f);
            g.setColour (theme::panelRaised);
            g.drawRoundedRectangle (grp.toFloat().reduced (0.5f), 6.0f, 1.0f);
        }
        const float divX = (float) (modeGroupArea.getRight() + viewGroupArea.getX()) * 0.5f;
        g.setColour (theme::panelRaised.brighter (0.15f));
        g.fillRect (divX - 0.5f, (float) modeGroupArea.getY() + 5.0f, 1.0f, (float) modeGroupArea.getHeight() - 10.0f);
    }
}

// The notice under the blocks: a dot, "Pazo · Chorus, Drop" and where it stands (E78.0, variant B).
void TradoEditor::paintLiveNotice (juce::Graphics& g)
{
    if (shownLiveNotice.state == liveedit::Notice::none)
        return;

    const auto& c = songBar.getColours();
    g.setColour (c.panel);
    g.fillRoundedRectangle (songBarArea.toFloat(), 6.0f);

    auto foot = songBarArea.toFloat().removeFromBottom ((float) kLiveNoticeHeight).reduced (9.0f, 0.0f).translated (0.0f, -2.0f);
    foot.removeFromLeft (50.0f);
    g.setColour (shownLiveNotice.state == liveedit::Notice::cancelled ? c.dim : c.accent);
    g.fillEllipse (foot.getX() + 1.0f, foot.getCentreY() - 3.0f, 6.0f, 6.0f);
    foot.removeFromLeft (13.0f);

    const auto head = liveedit::noticeHead (shownLiveNotice);
    g.setColour (c.ink);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.drawText (head, foot.removeFromLeft (trado::ui::SongBarView::textWidth (head, 11.5f, true) + 10.0f), juce::Justification::centredLeft, true);
    g.setColour (c.dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (liveedit::noticeWhen (shownLiveNotice.state), foot, juce::Justification::centredLeft, true);
}

// A patch from Pazo changed parts while the window was open: bring every widget in line, and show or hide the notice.
void TradoEditor::followLiveNotice()
{
    if (const auto writes = processorRef.getLivePatchWrites(); writes != shownLivePatchWrites)
    {
        shownLivePatchWrites = writes;
        afterRowsChanged();
        afterPartsChanged (processorRef.getPattern().getSelectedPattern());
        drummerPanel.sync();
    }

    if (const auto notice = processorRef.getLiveNotice(); notice.serial != shownLiveNotice.serial)
    {
        const bool shownBefore = shownLiveNotice.state != liveedit::Notice::none;
        shownLiveNotice = notice;
        if (shownBefore != (notice.state != liveedit::Notice::none))
            resized();
        repaint (songBarArea);
    }
}

void TradoEditor::resized()
{
    auto area = getLocalBounds().reduced (14);

    // Row 1 is in Casal's order: the File menu, the name, the song with its arrows and the view switch (the biggest and only amber
    // control of the row); right-aligned to the grid's right edge, Undo and Redo, the .mid grip, Sync with the host's tempo and the settings.
    auto bar = area.removeFromTop (34);

    namespace bars = topbar::layout;
    bars::takeGearAndSync (bar, gearButton, 0, syncButton, SyncButton::kWidth, 0);
    bar.removeFromRight (8);
    exportHandle.setBounds (bar.removeFromRight (bars::kMidiWidth).reduced (0, 1));
    bar.removeFromRight (14);
    bars::takeHistory (bar, undoButton, redoButton, 3);

    fileButton.setBounds (bar.removeFromLeft (bars::kIconWidth));
    bar.removeFromLeft (8);
    wordmarkArea = bar.removeFromLeft (kWordmarkWidth);

    // The song button takes what the row has to spare, up to the width a long name needs on one line.
    constexpr int groupGap = 12, switchWidth = 172;
    const int afterSong = groupGap + switchWidth;
    const int songWidth = juce::jlimit (kMinSongWidth, kMaxSongWidth, bar.getWidth() - bars::songGroupWidth (0) - afterSong);

    bars::takeSongGroup (bar, songPrev, presetsButton, songNext, songWidth, 3, 1);
    bar.removeFromLeft (groupGap);
    viewSwitch.setBounds (bar.removeFromLeft (std::min (switchWidth, std::max (bar.getWidth(), 0))));

    // The song bar: one block per part, between row 1 and the body.
    area.removeFromTop (8);
    songBarArea = area.removeFromTop (trado::ui::SongBarView::kHeightTall);
    songBar.setBounds (shownLiveNotice.state != liveedit::Notice::none ? songBarArea.withTrimmedBottom (kLiveNoticeHeight - 5) : songBarArea);

    if (drummerView)
    {
        modeGroupArea = {};
        viewGroupArea = {};
        area.removeFromTop (8);
        drummerPanel.setBounds (area);
    }
    else
    {
        // Row 2: how you edit. The five modes, Tracks and CC pages, the pages of the grid, then what belongs to the part (Steps, Rate, Groove)
        // and the quiet things: Follow and the two LEDs.
        area.removeFromTop (10);
        auto stripRow = area.removeFromTop (32); // always reserved, so the grid does not jump when the length changes
        blockLed.setBounds (stripRow.removeFromRight (18));
        midiLed.setBounds (stripRow.removeFromRight (18));
        stripRow.removeFromRight (6);
        followButton.setBounds (stripRow.removeFromRight (56).reduced (0, 2));
        stripRow.removeFromRight (6);
        grooveButton.setBounds (stripRow.removeFromRight (66).reduced (0, 2));
        stripRow.removeFromRight (8);
        rateBox.setBounds (stripRow.removeFromRight (64).reduced (0, 2));
        rateLabel.setBounds (stripRow.removeFromRight (30));
        stripRow.removeFromRight (6);
        lengthBox.setBounds (stripRow.removeFromRight (54).reduced (0, 2)); // Steps: the length of the part, beside the pages of the grid
        lengthLabel.setBounds (stripRow.removeFromRight (36));
        stripRow.removeFromRight (8); // the page tabs never touch Steps

        const int widths[] = { 64, 84, 76, 76, 94 };
        const int modeLeft = stripRow.getX();
        stripRow.removeFromLeft (2);
        for (size_t i = 0; i < modeButtons.size(); ++i)
        {
            modeButtons[i]->setBounds (stripRow.removeFromLeft (widths[i]).reduced (0, 3));
            stripRow.removeFromLeft (2);
        }
        modeGroupArea = { modeLeft, stripRow.getY(), stripRow.getX() - modeLeft, stripRow.getHeight() };

        stripRow.removeFromLeft (12); // clear visual divider between step edit modes and page views
        const int viewLeft = stripRow.getX();
        stripRow.removeFromLeft (2);
        tracksButton.setBounds (stripRow.removeFromLeft (66).reduced (0, 3));
        stripRow.removeFromLeft (2);
        ccButton.setBounds (stripRow.removeFromLeft (56).reduced (0, 3));
        stripRow.removeFromLeft (2);
        viewGroupArea = { viewLeft, stripRow.getY(), stripRow.getX() - viewLeft, stripRow.getHeight() };
        stripRow.removeFromLeft (10);
        pageStrip.setBounds (stripRow);
        area.removeFromTop (6);

        auto rulerRow = area.removeFromTop (kRulerHeight); // step numbers, over the cells
        rulerRow.removeFromLeft (StepGrid::kHeaderWidth);
        ruler.setBounds (rulerRow);
        area.removeFromTop (2);

        const auto panel = area.removeFromBottom (panelOpen ? BottomPanel::kHeight : BottomPanel::kHeaderHeight);
        bottomPanel.setBounds (panel);
        area.removeFromBottom (kPanelGap);

        grid.setBounds (area);
        ccLanesView.setBounds (area);
    }

    if (songView != nullptr)
        songView->setBounds (getLocalBounds().withTrimmedTop (kSongViewTop)); // the expanded song covers the body; row 1 stays
    if (newSongSheet != nullptr)
        newSongSheet->setBounds (getLocalBounds()); // New song covers everything

    processorRef.editorMemory.width.store (getWidth());
    processorRef.editorMemory.height.store (getHeight());
}

bool TradoEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && songView != nullptr) // the expanded song view, when the focus is not on it (a menu closed)
        return closeSongView(), true;

    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    const int letter = code >= 'A' && code <= 'Z' ? code - 'A' + 'a' : code; // Shift gives the capital letter

    // The Tracks, CC, and dedicated Drummer pages do not show the step grid: step selection/edit commands do nothing there.
    const bool steps = ! drummerView && ! grid.isTracksPage() && ! ccPage;

    // Drummer view: Cmd+Left / Cmd+Right write the previous / next style of the style window's list.
    if (drummerView && mods.isCommandDown() && ! mods.isAltDown() && ! mods.isShiftDown()
        && (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey))
    {
        drummerPanel.stepStyle (code == juce::KeyPress::rightKey ? 1 : -1);
        return true;
    }

    // Cmd+Up / Cmd+Down: previous / next part, like the arrows beside the part button. In both views and on the Tracks page.
    if (mods.isCommandDown() && ! mods.isAltDown() && ! mods.isShiftDown() && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey))
    {
        stepPart (code == juce::KeyPress::downKey ? 1 : -1);
        return true;
    }

    if (mods.isCommandDown() && ! mods.isAltDown())
    {
        if (! steps && letter != 'z')
            return false;

        switch (letter)
        {
            case 'z': if (mods.isShiftDown()) redo(); else undo(); return true;
            case 'c': grid.copySteps(); return true;
            case 'x': grid.cutSteps(); return true;
            case 'v': grid.pasteSteps(); return true;
            case 'd': grid.duplicateSteps(); return true;
            case 'a': grid.selectAllSteps(); return true;
            default: return false;
        }
    }

    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;

    if (steps && (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)) { grid.clearSteps(); return true; }
    if (steps && code == juce::KeyPress::escapeKey) { grid.clearSelection(); return true; }

    if (! drummerView && ! mods.isShiftDown() && letter == 'm') { grid.toggleMuteOfSelectedTrack(); return true; }
    if (! drummerView && ! mods.isShiftDown() && letter == 's') { grid.toggleSoloOfSelectedTrack(); return true; }

    return false;
}
