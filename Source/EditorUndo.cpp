#include "PluginEditor.h"
#include "DrummerLocks.h"

// The TradoEditor members behind undo and redo. An edit is whatever changed between beginUndoEdit and the matching
// endUndoEdit; the history of each part lives in EditorMemory. The rest of the editor is in PluginEditor.cpp and the Editor*.cpp files.

void TradoEditor::beginUndoEdit()
{
    if (undoDepth++ == 0)
        undoGesture.begin (processorRef.getPattern()); // pinned: if MIDI switches the pattern meanwhile, the edit stays in this one
}

void TradoEditor::endUndoEdit()
{
    if (undoDepth > 0 && --undoDepth == 0)
    {
        const int slot = undoGesture.slot();
        std::uint32_t editedRows = 0;
        undoGesture.end (processorRef.getPattern(), processorRef.editorMemory.undoStacks, editedRows);
        updateUndoButtons();

        // SPEC-v3 3.5: in the Drummer view, a hand edit in the grid locks the rows it changed (the ones the Drummer plays), in the section it was made in.
        if (gridEdit && trado::drummer::locks::autoLock (processorRef.getDrummerState(), slot, editedRows & processorRef.getPattern().getRoleRows(), drummerView) != 0)
        {
            grid.repaint();
            drummerPanel.sync();
        }

        gridEdit = false;
    }
}

void TradoEditor::undo()
{
    auto& stack = undoStack();

    if (undoDepth == 0 && ! drummerPanel.isGestureOpen()
        && ! (dynamic_cast<GroovePanel*> (layer.get()) != nullptr && static_cast<GroovePanel*> (layer.get())->isEditing()))
        if (const auto* edit = stack.undo())
        {
            trado::undo::apply (processorRef.getPattern(), *edit, true, &processorRef.getDrummerState());

            if (trado::undo::changesRows (*edit))
            {
                trado::undo::clearOtherSections (processorRef.editorMemory.undoStacks, processorRef.getPattern().getSelectedPattern());
                afterRowsChanged();
            }
        }

    grid.syncFromPattern();
    ccLanesView.syncFromPattern();
    updateCcButtonLabel();
    syncPages();
    generatePanel.sync();

    if (drummerView)
        drummerPanel.sync(); // a Drummer gesture's edit also gives the part its recipe back: the pad and the style show it at once

    if (auto* groove = dynamic_cast<GroovePanel*> (layer.get())) groove->sync();
    updateUndoButtons();
}

void TradoEditor::redo()
{
    auto& stack = undoStack();

    if (undoDepth == 0 && ! drummerPanel.isGestureOpen()
        && ! (dynamic_cast<GroovePanel*> (layer.get()) != nullptr && static_cast<GroovePanel*> (layer.get())->isEditing()))
        if (const auto* edit = stack.redo())
        {
            trado::undo::apply (processorRef.getPattern(), *edit, false, &processorRef.getDrummerState());

            if (trado::undo::changesRows (*edit))
            {
                trado::undo::clearOtherSections (processorRef.editorMemory.undoStacks, processorRef.getPattern().getSelectedPattern());
                afterRowsChanged();
            }
        }

    grid.syncFromPattern();
    ccLanesView.syncFromPattern();
    updateCcButtonLabel();
    syncPages();
    generatePanel.sync();

    if (drummerView)
        drummerPanel.sync(); // a Drummer gesture's edit also gives the part its recipe back: the pad and the style show it at once

    if (auto* groove = dynamic_cast<GroovePanel*> (layer.get())) groove->sync();
    updateUndoButtons();
}

void TradoEditor::updateUndoButtons()
{
    const auto& stack = undoStack();
    undoButton.setEnabled (stack.canUndo());
    redoButton.setEnabled (stack.canRedo());
}

/** Empties the undo history if the host loaded a state since it was last cleared, even if that load happened while this window
    was closed (the counters live in EditorMemory, not in the editor). Returns true if it cleared. */
bool TradoEditor::clearUndoHistoryIfStateChanged()
{
    const auto loads = processorRef.editorMemory.stateLoads.load();

    if (! trado::undo::historyStale (loads, processorRef.editorMemory.undoClearedAt.load()))
        return false;

    processorRef.editorMemory.undoClearedAt = loads; // the old history describes another pattern
    drummerPanel.cancelGesture();
    if (auto* groove = dynamic_cast<GroovePanel*> (layer.get())) groove->cancelEdit();

    for (auto& stack : processorRef.editorMemory.undoStacks)
        stack.clear();

    processorRef.editorMemory.lastRecipe = {}; // the last recipe used belonged to the project that was replaced
    return true;
}
