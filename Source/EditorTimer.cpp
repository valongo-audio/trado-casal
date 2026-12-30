#include "PluginEditor.h"
#include "PartBlocks.h"

// The TradoEditor's timer (30 Hz): it brings the widgets in line with the pattern and the audio thread (undo history, parts, pages,
// the playhead of each track, the Groove button) and drives the lights. The rest of the editor is in PluginEditor.cpp and the
// Editor*.cpp files.

void TradoEditor::timerCallback()
{
    rateBox.syncFromPattern();

    if (infoWindow != nullptr && songMark() != infoSongMark) // another song, or Pazo changed this one
    {
        infoWindow->exitModalState (0);
        infoWindow = nullptr;
    }

    if (clearUndoHistoryIfStateChanged())
    {
        afterRowsChanged(); // the host may have loaded other rows
        updateUndoButtons();
        if (ccPage)
            ccLanesView.syncFromPattern();
    }

    if (const int selected = processorRef.getPattern().getSelectedPattern(); selected != lastSelectedPattern)
    {
        if (lastSelectedPattern >= 0)
            grid.clearSelection(); // a selection belongs to the part it was made in (automation or MIDI switch, E44.1)

        lastSelectedPattern = selected;
        updateUndoButtons();
        if (ccPage)
            ccLanesView.syncFromPattern();
    }

    grid.syncFromPattern();
    updateCcButtonLabel();
    ensureSelectionVisible();

    {
        // The rows can change under the window (a state loaded by the host, a note map): keep the selection on a row that exists and the header current.
        const auto& pattern = processorRef.getPattern();
        const int shown = juce::jmin (selectedVoice, pattern.getNumRows() - 1);

        if (shown != selectedVoice)
            selectVoice (shown);

        bottomPanel.setTrack (selectedVoice, juce::Colour (trado::iconColour (pattern.getRowIcon (selectedVoice))),
                              juce::String::fromUTF8 (pattern.getRowLabel (selectedVoice).c_str()));
    }

    if (const auto now = juce::Time::getMillisecondCounter(); now - lastSongCheckMs > 500) // the song in the status line, with a * for unsaved changes
    {
        lastSongCheckMs = now;
        updateSongStatus();
    }

    generatePanel.sync();

    if (drummerView)
        drummerPanel.sync(); // never writes: only a gesture does; a change of its notices comes back through onHeaderChanged

    if (drummerView)
    {
        const auto& pattern = processorRef.getPattern();
        const int slot = pattern.getSelectedPattern();
        bottomPanel.setPart (slot, juce::String::fromUTF8 (pattern.getPatternName (slot).c_str())); // repaints only on a change
    }
    else
        updatePanelHeader(); // the Sequencer's notices are cheap: recomputed on every tick

    if (const auto& locks = processorRef.getDrummerState().locks; locks != shownDrummerLocks)
    {
        shownDrummerLocks = locks;
        grid.repaint();
    }

    if (const auto writes = processorRef.getDrummerWriteCount(); writes != lastDrummerWriteCount)
    {
        lastDrummerWriteCount = writes;
        grid.repaint();
    }

    if (lengthBox.getSelectedId() != processorRef.getPattern().getNumSteps())
        syncLengthBox();

    for (int v = 0; v < trado::kMaxRows; ++v)
        grid.setPlayingStep (v, shownTrackStep (v));

    for (int lane = 0; lane < trado::cc::kNumLanes; ++lane)
        ccLanesView.setPlayingStep (lane, shownCcStep (lane));

    syncPages();

    const bool grooveActive = GroovePanel::isActive (processorRef.getPattern());

    if (grooveButton.getToggleState() != grooveActive)
        grooveButton.setToggleState (! grooveButton.getToggleState(), juce::dontSendNotification);

    drummerPanel.setGrooveActive (grooveActive);

    const auto midiCount = processorRef.getMidiEventCount();
    const auto blockCount = processorRef.getBlockCount();

    if (midiCount != lastMidiCount)
        midiLed.trigger();

    if (blockCount != lastBlockCount)
        blockLed.trigger();

    ticksSinceBlock = blockCount != lastBlockCount ? 0 : std::min (ticksSinceBlock + 1, 1000);

    {
        const auto& pattern = processorRef.getPattern();
        const int playingSlot = processorRef.getPlayingPattern();
        const bool running = playingSlot >= 0 && ticksSinceBlock < 10;
        int playingStep = -1;

        if (running)
        {
            for (int voice = 0, rows = pattern.getNumRows(); voice < rows; ++voice)
                if (pattern.getTrackLength (voice) == trado::tracklen::kFollowPattern
                    && pattern.getTrackRate (voice) == trado::rate::kFollowPattern)
                {
                    playingStep = processorRef.getTrackStep (voice);
                    break;
                }

            if (playingStep < 0)
                playingStep = processorRef.getTrackStep (0);
        }

        const int slotForBar = running ? playingSlot : pattern.getSelectedPattern();
        const int spb = trado::partblocks::stepsPerBar (pattern.getPatternRateAt (slotForBar));
        const int numSteps = pattern.getNumStepsAt (slotForBar);
        drummerPanel.setTransportStatus (running, playingSlot, playingStep, spb, numSteps);
    }

    if (syncButton.getToggleState() != processorRef.getPattern().getHostSync()) // a state load
        syncButton.setToggleState (processorRef.getPattern().getHostSync(), juce::dontSendNotification);

    syncButton.setTempo (processorRef.isBpmKnown() ? processorRef.getLastBpm() : 0.0, ticksSinceBlock < 10); // live: a block in the last ~330 ms
    updateSongBar();
    followLiveNotice();

    lastMidiCount = midiCount;
    lastBlockCount = blockCount;
    midiLed.tick();
    blockLed.tick();
    grid.tickActivity();
}

int TradoEditor::shownTrackStep (int voice) const
{
    // The playhead belongs to the pattern that is sounding: while another one is shown (a change is pending) it is not drawn.
    const int playing = processorRef.getPlayingPattern();
    return playing >= 0 && playing != processorRef.getPattern().getSelectedPattern() ? -1 : processorRef.getTrackStep (voice);
}

int TradoEditor::shownCcStep (int lane) const
{
    const int playing = processorRef.getPlayingPattern();
    return playing >= 0 && playing != processorRef.getPattern().getSelectedPattern() ? -1 : processorRef.getCcStep (lane);
}

#if TRADO_UI_SNAPSHOT
void TradoEditor::setActivityForSnapshot (bool midi, bool blocks, bool trackDots)
{
    if (trackDots)
        for (int v : { 0, 3, 8 })
            grid.setActivityForSnapshot (v, v == 0 ? 1.0f : 0.5f);

    if (midi)
        midiLed.trigger();

    if (blocks)
        blockLed.trigger();

    midiLed.tick();
    blockLed.tick();
}
#endif
