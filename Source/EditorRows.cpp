#include "PluginEditor.h"
#include "RowRoleText.h"

// The TradoEditor members that edit the rows: the menu of a row's strip (rename, icon, piece, insert above or below, delete) and the "Add row" strip
// at the end of the list. Naming, the icon and the piece are one small edit (Undo.h rowInfoEdit); inserting and deleting change which rows exist, so they
// go through a whole layout (Rows.h) like applying a note map. The rest of the editor is in PluginEditor.cpp and the Editor*.cpp files.

namespace
{
const char* const kIconMenuNames[trado::kNumRowIcons] = { "Kick", "Snare", "Rimshot", "Clap", "Closed hat", "Open hat", "Floor tom (low)", "Floor tom (high)",
                                                          "Tom (low)", "Tom (low-mid)", "Tom (high-mid)", "Tom (high)", "Crash", "Ride" };
} // namespace

void TradoEditor::commitRows (const trado::rows::Layout& after)
{
    auto& pattern = processorRef.getPattern();
    auto& drummerState = processorRef.getDrummerState();
    const auto before = trado::rows::capture (pattern, &drummerState);

    trado::rows::restore (pattern, after, &drummerState);
    const auto now = trado::rows::capture (pattern, &drummerState);

    if (! (before == now)) // one undo step, in the part you are looking at: it restores every part's rows and steps, and empties the other parts' history
    {
        auto& stacks = processorRef.editorMemory.undoStacks;
        stacks[static_cast<std::size_t> (pattern.getSelectedPattern())].push (trado::undo::rowsEdit (before, now));
        trado::undo::clearOtherSections (stacks, pattern.getSelectedPattern());
    }

    afterRowsChanged();
}

void TradoEditor::changeRowInfo (int voice, const std::function<void (trado::Pattern&)>& change)
{
    auto& pattern = processorRef.getPattern();

    if (voice < 0 || voice >= pattern.getNumRows() || undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    // The rows an edit can touch: this one, and the one that has the piece now (a piece is on one row at most).
    std::vector<int> touched { voice };

    for (int row = 0; row < pattern.getNumRows(); ++row)
        if (row != voice && pattern.getRole (row) != trado::Pattern::kNoRole)
            touched.push_back (row);

    std::vector<trado::undo::RowInfo> before, after;

    for (int row : touched)
        before.push_back (trado::undo::rowInfoOf (pattern, row));

    change (pattern);

    for (int row : touched)
        after.push_back (trado::undo::rowInfoOf (pattern, row));

    // Only the rows that really changed go into the edit.
    for (std::size_t i = touched.size(); i-- > 0;)
        if (before[i] == after[i])
        {
            before.erase (before.begin() + static_cast<std::ptrdiff_t> (i));
            after.erase (after.begin() + static_cast<std::ptrdiff_t> (i));
        }

    if (! before.empty())
        undoStack().push (trado::undo::rowInfoEdit (std::move (before), std::move (after)));

    selectVoice (selectedVoice); // the header of the bottom panel names the selected row
    generatePanel.sync();
    drummerPanel.sync();
    updateUndoButtons();
    grid.syncFromPattern();
    grid.repaint();
}

void TradoEditor::renameRow (int voice)
{
    const auto& pattern = processorRef.getPattern();

    if (voice < 0 || voice >= pattern.getNumRows())
        return;

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    askText ("Rename row", "Name of the row (up to " + juce::String (static_cast<int> (trado::kMaxRowNameBytes)) + " characters; empty: \"Row n\"):",
             juce::String::fromUTF8 (pattern.getRowName (voice).c_str()), [self, voice] (juce::String name)
    {
        if (self != nullptr)
            self->changeRowInfo (voice, [voice, name] (trado::Pattern& p) { p.setRowName (voice, name.toStdString()); });
    });
}

void TradoEditor::insertRow (int index)
{
    auto& pattern = processorRef.getPattern();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || pattern.getNumRows() >= trado::kMaxRows)
        return;

    auto layout = trado::rows::capture (pattern, &processorRef.getDrummerState());
    index = juce::jlimit (0, pattern.getNumRows(), index);

    if (! trado::rows::insertRow (layout, index, trado::rows::newRow (layout)))
        return;

    commitRows (layout);
    selectVoice (index);
}

void TradoEditor::addRowForUnmapped (int unmappedIndex)
{
    auto& pattern = processorRef.getPattern();
    auto& state = processorRef.getDrummerState();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || pattern.getNumRows() >= trado::kMaxRows || unmappedIndex < 0 || unmappedIndex >= static_cast<int> (state.unmapped.size()))
        return;

    const auto instrument = state.unmapped[static_cast<std::size_t> (unmappedIndex)];
    auto layout = trado::rows::capture (pattern, &state);
    const int index = pattern.getNumRows();

    if (! trado::rows::insertRow (layout, index, trado::rows::rowForUnmapped (layout, instrument)))
        return;

    for (int slot = 0; slot < trado::kNumPatterns; ++slot) // its Drummer locks go with the row
        if ((instrument.lockedParts >> slot) & 1u)
            layout.drummerLocks[static_cast<std::size_t> (slot)] |= 1u << index;

    state.unmapped.erase (state.unmapped.begin() + unmappedIndex); // the row carries it now (not undone with the row: the instrument would be gone)
    commitRows (layout);
    selectVoice (index);
    bottomPanel.showTransient ("Added a row for " + juce::String::fromUTF8 (instrument.key.c_str()) + ": its steps and settings are in it");
}

void TradoEditor::deleteRow (int voice)
{
    auto& pattern = processorRef.getPattern();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || voice < 0 || voice >= pattern.getNumRows() || pattern.getNumRows() <= 1)
        return;

    auto layout = trado::rows::capture (pattern, &processorRef.getDrummerState());
    const bool hasSteps = layout.rows[static_cast<std::size_t> (voice)].hasSteps();

    if (! trado::rows::removeRow (layout, voice))
        return;

    const auto apply = [self = juce::Component::SafePointer<TradoEditor> (this), layout, voice]
    {
        if (self == nullptr)
            return;

        self->commitRows (layout);
        self->selectVoice (juce::jmin (voice, self->processorRef.getPattern().getNumRows() - 1));
    };

    if (! hasSteps)
    {
        apply();
        return;
    }

    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete row \"" + juce::String::fromUTF8 (pattern.getRowLabel (voice).c_str()) + "\"",
                                        "The row has steps in some of the parts. They go with it. Undo brings it back.", "Delete", "Cancel", this,
                                        juce::ModalCallbackFunction::create ([apply] (int result) { if (result == 1) apply(); }));
}

juce::PopupMenu TradoEditor::buildPieceMenu (int voice)
{
    const auto& pattern = processorRef.getPattern();
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto& roles = pattern.getRoles (voice);
    juce::PopupMenu pieces;

    // A row of several pieces  ticks all of them, names the main one and warns first that choosing one (setRole) leaves the row with that one only; a row
    // of one piece or none is the plain list.
    if (const auto warning = trado::style::rolesMenuWarning (roles); ! warning.empty())
        pieces.addSectionHeader (warning);

    pieces.addItem ("No piece (the Drummer leaves the row alone)", true, roles.empty(), [self, voice]
    {
        if (self != nullptr)
            self->changeRowInfo (voice, [voice] (trado::Pattern& p) { p.setRole (voice, trado::Pattern::kNoRole); });
    });
    pieces.addSeparator();

    for (int role = 0; role < trado::style::kNumRoles; ++role)
    {
        const int holder = pattern.getRowOfRole (role);
        juce::String text = trado::style::kRoleMenuLabels[static_cast<std::size_t> (role)];

        if (holder >= 0 && holder != voice) // choosing it takes the piece from that row
            text << "  (now " << juce::String::fromUTF8 (pattern.getRowLabel (holder).c_str()) << ")";

        juce::PopupMenu::Item item (text);
        item.setTicked (roles.contains (role));
        item.shortcutKeyDescription = trado::style::roleMenuMark (roles, role); // "main", at the right
        item.setAction ([self, voice, role]
                        {
                            if (self != nullptr)
                                self->changeRowInfo (voice, [voice, role] (trado::Pattern& p) { p.setRole (voice, role); });
                        });
        pieces.addItem (item);
    }

    return pieces;
}

void TradoEditor::showRowMenu (int voice)
{
    auto& pattern = processorRef.getPattern();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || voice < 0 || voice >= pattern.getNumRows())
        return;

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const int numRows = pattern.getNumRows();

    juce::PopupMenu iconMenu;

    for (int i = 0; i < trado::kNumRowIcons; ++i)
        iconMenu.addItem (kIconMenuNames[i], true, static_cast<int> (pattern.getRowIcon (voice)) == i, [self, voice, i]
        {
            if (self != nullptr)
                self->changeRowInfo (voice, [voice, i] (trado::Pattern& p) { p.setRowIcon (voice, static_cast<trado::IconId> (i)); });
        });

    juce::PopupMenu menu;
    menu.addItem ("Rename...", [self, voice] { if (self != nullptr) self->renameRow (voice); });
    menu.addSubMenu ("Icon", iconMenu);
    menu.addSubMenu ("Piece", buildPieceMenu (voice));
    menu.addSeparator();
    menu.addItem ("Copy track", [self, voice] { if (self != nullptr) self->grid.copyTrack (voice); });
    menu.addItem ("Paste track", grid.canPaste(), false, [self, voice] { if (self != nullptr) self->grid.pasteTrack (voice); });
    menu.addItem ("Clear track", [self, voice] { if (self != nullptr) self->grid.clearTrack (voice); });
    menu.addSeparator();
    menu.addItem ("Insert row above", numRows < trado::kMaxRows, false, [self, voice] { if (self != nullptr) self->insertRow (voice); });
    menu.addItem ("Insert row below", numRows < trado::kMaxRows, false, [self, voice] { if (self != nullptr) self->insertRow (voice + 1); });
    menu.addItem ("Delete row...", numRows > 1, false, [self, voice] { if (self != nullptr) self->deleteRow (voice); });

    // The instruments of the song that no row carries: each can get its row, with its steps and settings.
    const auto& unmapped = processorRef.getDrummerState().unmapped;

    if (! unmapped.empty())
    {
        juce::PopupMenu add;

        for (std::size_t i = 0; i < unmapped.size(); ++i)
            add.addItem (juce::String::fromUTF8 (unmapped[i].key.c_str()), numRows < trado::kMaxRows, false, [self, i] { if (self != nullptr) self->addRowForUnmapped (static_cast<int> (i)); });

        menu.addSeparator();
        menu.addSubMenu ("Add row for song instrument", add);
    }
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options());
}
