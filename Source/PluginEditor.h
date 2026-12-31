#pragma once

#include <optional>
#include "BottomPanel.h"
#include "CcLanesView.h"
#include "DrummerPanel.h"
#include "GeneratePanel.h"
#include "NoteMaps.h"
#include "PartRateBox.h"
#include "PluginProcessor.h"
#include "PopupPanels.h"
#include "Presets.h"
#include "StepGrid.h"
#include "StepRuler.h"
#include "SongLibrary.h"
#include "Theme.h"
#include "PartBlocks.h"
#include "PartMenuItem.h"
#include "SongBarView.h"
#include "UnsavedDialog.h"
#include "SongView.h"
#include "TradoNewSongSheet.h"
#include "TopBar.h"
#include "Rows.h"
#include "Undo.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

class TradoEditor : public juce::AudioProcessorEditor,
                    public juce::FileDragAndDropTarget,
                    private juce::Timer
{
public:
    explicit TradoEditor (TradoProcessor&);
    ~TradoEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    // A.mid dropped on the window is imported into the selected part.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /** Keyboard shortcuts: Cmd+Z / Shift+Cmd+Z, Cmd+C / X / V / D / A, Delete or Backspace (clear), Esc (select none), M and S
        (mute / solo of the selected track), Cmd+Up / Cmd+Down (previous / next part) and, in the Drummer view, Cmd+Left / Cmd+Right (style). They only arrive if the host forwards the keys to the plugin window; every one of them also has a
        button or a menu item. */
    bool keyPressed (const juce::KeyPress&) override;

#if TRADO_UI_SNAPSHOT
    /** Highlights a step without waiting for the timer (used by the UI snapshot tool). */
    void tickForSnapshot() { timerCallback(); }
    void setPlayingStepForSnapshot (int step)
    {
        grid.setPlayingStep (step);
        ccLanesView.setPlayingStepAll (step);
        pageStrip.setPlayingPage (step / StepGrid::kVisibleSteps);
        drummerPanel.setPlayingStepForSnapshot (step);
    }

    /** Unfolds sub-rows under a track (used by the snapshot tool). */
    void setSubRowsForSnapshot (int voice, const std::vector<StepGrid::SubRowSpec>& specs) { grid.setSubRows (voice, specs, ! specs.empty()); }

    StepGrid& getGridForSnapshot() noexcept { return grid; }
    StepRuler& getRulerForSnapshot() noexcept { return ruler; }

    /** Selects a track (as if its strip had been clicked) and folds or unfolds the bottom panel without resizing the window. */
    void selectVoiceForSnapshot (int voice) { selectVoice (voice); }
    void setPanelOpenForSnapshot (bool open) { setPanelOpen (open, false); }

    /** Switches to the Drummer view (or back) and gives access to its panel (used by the snapshot tool). */
    void setDrummerViewForSnapshot (bool on) { setDrummerView (on); }
    trado::drummerui::DrummerPanel& getDrummerPanelForSnapshot() noexcept { return drummerPanel; }
    BottomPanel& getBottomPanelForSnapshot() noexcept { return bottomPanel; }
    const StatusHelp& getStatusHelpForSnapshot() const noexcept { return statusHelp; }

    /** Sets the pattern length (16, 32 or 64) and the visible page, as if chosen in the UI (used by the snapshot tool). */
    void setLengthAndPageForSnapshot (int numSteps, int page);
#endif

    /** Undo / redo of the last pattern edit; the same as the buttons and Cmd+Z / Shift+Cmd+Z. */
    void undo();
    void redo();

    /** Parts. Selecting shows and edits that part at once; the scheduler takes it over at the configured boundary. */
    void selectPattern (int slot);

    /** Previous (-1) / next (+1) part: selects the neighbour of the selected part as choosing it in the selector does (the
        scheduler takes it over with the switch mode). Stops at the first and the last part. The arrows beside the part button and
        Cmd+Up / Cmd+Down call it. Returns false when there is nowhere to go or an edit or a Drummer gesture is open. */
    bool stepPart (int direction);

    /** Parts: add an empty one after the selected part, copy it, delete it (asks first when it holds something). `slot` -1 = the selected part. */
    void addPart();
    void duplicatePart (int slot = -1);
    void deletePart (int slot = -1);

    /** Move earlier / later: swaps the selected part with its neighbour (`direction` -1 earlier, +1 later), with everything that
        belongs to it, and keeps it selected. Not undoable. Returns false at the first / last part or while an edit or a Drummer gesture is open. */
    bool movePart (int direction, int slot = -1);

    /** Copies the selected pattern over `target` (cells and length) and shows it; one undo step of the target. */
    void copyPatternTo (int target);

    /** Switches off every step of the selected pattern (one undo step); the lengths and track settings stay. */
    void clearPattern();

#if TRADO_UI_SNAPSHOT
    /** Pretends the audio thread is playing pattern `slot` (-1 = stopped), so the snapshot shows a pending change; -2 goes back to the processor. */
    void setPlayingPatternForSnapshot (int slot) { playingOverride = slot; updateSongBar(); }

    /** Used by the snapshot tool to read the buttons and drive the menus' actions without a mouse. */
    trado::ui::SongBarView& getSongBarForSnapshot() noexcept { return songBar; }
    /** The notice of Pazo's live patch under the song bar, without a patch; none hides it. */
    void showLiveNoticeForSnapshot (const juce::String& parts, int state) { shownLiveNotice.parts = parts; shownLiveNotice.state = state; resized(); repaint(); }
    void openSongViewForSnapshot (bool drummer) { setDrummerView (drummer); openSongView(); }
    void closeSongViewForSnapshot() { closeSongView(); }
    trado::ui::SongView* getSongViewForSnapshot() noexcept { return songView.get(); }
    void openNewSongSheetForSnapshot() { openNewSongSheet(); }
    void createGuidedSongForSnapshot(); // as Create song, without the question and without writing the companion file
    void stepSongForSnapshot (int direction) { stepSong (direction); }
    void renamePatternForSnapshot (int slot, const juce::String& name) { processorRef.getPattern().setPatternName (slot, name.toStdString()); updateSongBar(); }
    /** Songs  for the snapshot tool: saves the selected part as a song of 1 part or the whole song in the library folder, and loads one into the
        selected part ("Replace part N") or as the whole song, without the dialogs. */
    bool savePartAsSongForSnapshot (const juce::String& name) { return saveSongNamed (name, processorRef.getPattern().getSelectedPattern()); }
    bool saveSongForSnapshot (const juce::String& name) { return saveSongNamed (name, -1); }
    bool loadSongForSnapshot (const juce::String& name, bool intoSelectedPart)
    {
        for (const auto& e : listPresets())
            if (e.name == name && e.index >= 0)
            {
                const auto& t = songLibrary.songs[static_cast<std::size_t> (e.index)].value;
                return intoSelectedPart ? applyPartSong (t, processorRef.getPattern().getSelectedPattern(), name) : applyWholeSong (t);
            }

        return false;
    }
    void setSongDirectoryForSnapshot (const juce::File& dir) { songDirectory = dir; }
    bool saveSongToFileForSnapshot (const juce::File& file) { return saveSongToFile (file); }
    std::unique_ptr<juce::AlertWindow> createSongChoiceWindowForSnapshot (const juce::String& label, int partNumber) { return createSongChoiceWindow (label, partNumber); }
    /** Opens the Presets window as the button does (the snapshot tool draws it inside the editor); closed again with closeLayerForSnapshot. */
    PresetPicker* openPresetPickerForSnapshot() { showPresetPicker(); return presetPicker; }
    juce::PopupMenu buildPatternMenuForSnapshot() { return buildPatternMenu(); }
    juce::PopupMenu buildFileMenuForSnapshot() { return buildFileMenu(); }
    juce::PopupMenu buildKitMenuForSnapshot() { return buildKitMenu(); }
    juce::PopupMenu buildPieceMenuForSnapshot (int voice) { return buildPieceMenu (voice); }
    void setKitDirectoryForSnapshot (const juce::File& dir) { kitDirectory = dir; refreshUserNoteMaps(); }
    void setLastNoteMapFileForSnapshot (const juce::File& file) { lastNoteMapFile = file; lastNoteMap = trado::presets::loadLastNoteMap (file); }
    void applyNoteMapForSnapshot (const std::string& factoryName)
    {
        for (const auto& map : trado::notemap::factoryMaps())
            if (map.name == factoryName)
                applyKitRows (map.rows, 0, juce::String (map.name), false, false);
    }
    juce::String noteMapNameForSnapshot() { return noteMapName(); }
    void insertRowForSnapshot (int index) { insertRow (index); }
    void deleteRowForSnapshot (int voice) { deleteRow (voice); }
    void renameRowForSnapshot (int voice, const juce::String& name)
    {
        changeRowInfo (voice, [voice, name] (trado::Pattern& p) { p.setRowName (voice, name.toStdString()); });
    }
    void setRowRoleForSnapshot (int voice, int role)
    {
        changeRowInfo (voice, [voice, role] (trado::Pattern& p) { p.setRole (voice, role); });
    }
    void setRowIconForSnapshot (int voice, trado::IconId icon)
    {
        changeRowInfo (voice, [voice, icon] (trado::Pattern& p) { p.setRowIcon (voice, icon); });
    }
    std::vector<PresetPicker::Entry> listPresetsForSnapshot() { return listPresets(); }
    /** Songs for the snapshot tool: loads the listed song called `name` without asking (as after "Load"). */
    bool applySongForSnapshot (const juce::String& name)
    {
        for (const auto& e : listPresets())
            if (e.name == name && e.index >= 0)
                return applyWholeSong (songLibrary.songs[static_cast<std::size_t> (e.index)].value);

        return false;
    }
    juce::AlertWindow* createUnsavedSongWindowForSnapshot (const juce::String& what) { return unsaved::createWindow ("Load song", what, this).release(); }
#endif

    /** Selects an edit mode by button index (0..4), as if it had been clicked (it leaves the Tracks page). */
    void setEditMode (int index);

#if TRADO_UI_SNAPSHOT
    /** Row 2 as laid out: the five modes, Tracks, CC, the tabs of a 64-step part (four pages) and Follow, left to right (snapshot tool). */
    std::vector<juce::Rectangle<int>> rowTwoForSnapshot() const
    {
        std::vector<juce::Rectangle<int>> r;
        for (const auto& b : modeButtons) r.push_back (b->getBounds());
        r.push_back (tracksButton.getBounds());
        r.push_back (ccButton.getBounds());
        r.push_back (pageStrip.getBounds().withWidth (juce::roundToInt ((pageStrip.getTabWidth() + 2.0f) * 4.0f - 2.0f)));
        r.push_back (followButton.getBounds());
        return r;
    }
    float getPageTabWidthForSnapshot() const { return pageStrip.getTabWidth(); }

    /** A button of row 2 (0..4 the modes in EditMode order, 5 Tracks, 6 CC), for the snapshot tool to click with synthetic mouse events. */
    juce::Button& getRowTwoButtonForSnapshot (int index)
    {
        if (index < 5)
            return *modeButtons[static_cast<std::size_t> (index)];

        return index == 5 ? tracksButton : ccButton;
    }
    int getEditModeForSnapshot() const { return static_cast<int> (grid.getMode()); }

    /** Shows the Tracks page (the settings of every track) or the step cells again, as the Tracks button does. */
    void setTracksPageForSnapshot (bool on) { setTracksPage (on); }

    /** Shows the CC lanes page (E17, D130, Option A) or the step cells again, as the CC button does. */
    void setCcPageForSnapshot (bool on) { setCcPage (on); }
    bool isCcPageForSnapshot() const noexcept { return ccPage; }
    CcLanesView& getCcLanesForSnapshot() noexcept { return ccLanesView; }

    /** Shows the Basic or the Advanced face of the Sequencer panel, Generate (used by the snapshot tool). */
    void setSequencerFaceForSnapshot (bool advanced) { generatePanel.setAdvanced (advanced); bottomPanel.setAdvanced (advanced); }
    GeneratePanel& getGeneratePanelForSnapshot() noexcept { return generatePanel; }
#endif

    /** What "+ Part" of the song bar can add after the selected part. `addPart` does what its menu item does; the snapshot tool uses it without a mouse. */
    enum class AddPart { empty, variation, fill, breakStop, clapRoll, tomBreak, build, rimRoll };
    bool addPart (AddPart what);
#if TRADO_UI_SNAPSHOT
    void closeLayerForSnapshot() { closeLayer(); }
    bool isLayerOpenForSnapshot() const noexcept { return layer != nullptr; }

    /** Opens the Groove panel as the button does (used by the snapshot tool, which draws it inside the editor). */
    void openGroovePanelForSnapshot() { openGroovePanel(); }
    GroovePanel* groovePanelForSnapshot() { return dynamic_cast<GroovePanel*> (layer.get()); }

    /** Opens the settings panel as the gear button does (used by the snapshot tool). */
    void openGearPanelForSnapshot() { openGearPanel(); }
#endif

    /** MIDI export: renders `bars` bars (0 = the active part's Song Mode bars) of the selected pattern with the real
        scheduler and writes a .mid file. Message thread only. Returns false if the file could not be written. */
    bool exportMidi (const juce::File& file, int bars = 0, double bpm = 0.0);
#if TRADO_UI_SNAPSHOT
    juce::PopupMenu buildExportMenuForSnapshot() { return buildExportMenu(); }

    /** Lights the diagnostic LEDs without a running processor (used by the snapshot tool). */
    void setActivityForSnapshot (bool midi, bool blocks, bool trackDots = true);
#endif

    // Sizes: 1180 x 847 with the bottom panel open (124 px plus a 6 px gap), 1180 x 751 folded (its 28 px header stays), so the
    // grid keeps its 14 rows of 34 px either way; the song bar (kSongBarBlock) is between row 1 and the modes. Folding or unfolding changes the window's
    // height by kFoldDelta.
    static constexpr int kDefaultWidth = 1180;
    static constexpr int kPanelGap = 6;
    static constexpr int kFoldDelta = BottomPanel::kHeight - BottomPanel::kHeaderHeight;
    static constexpr int kSongBarBlock = trado::ui::SongBarView::kHeightTall + 8; // the song bar and the gap over it
    static constexpr int kDefaultHeight = 744 + kSongBarBlock;
    static constexpr int kFoldedHeight = kDefaultHeight - kFoldDelta;
    static constexpr int kRulerHeight = 20; // row of step numbers above the grid
    static constexpr int kWordmarkWidth = 80;
    static constexpr int kMinSongWidth = 158, kMaxSongWidth = 250; // the song button of row 1
    static constexpr int kMinWidth = 1100; // row 1 needs this much with the narrowest song button; row 2, to keep the four page tabs of 64 steps
    static constexpr int kMinOpenHeight = 714 + kSongBarBlock;
    static constexpr int kMinFoldedHeight = 584 + kSongBarBlock;

private:
    void timerCallback() override;
    void syncPages();
    void selectVoice (int voice);
    void ensureSelectionVisible(); // after a hide: the selection moves to the nearest visible track
    void setPanelOpen (bool open, bool resizeWindow);
    void setTracksPage (bool on); // the Tracks page (view state, EditorMemory) or the cells in the current mode
    void setCcPage (bool on);     // the CC lanes page (view state, EditorMemory, E17 Option A)
    void updateCcButtonLabel();   // "CC" or "CC (n)" when >= 1 lane is enabled
    void openGroovePanel();
    void openGearPanel();

    // Patterns and presets.
    void updateSongBar();                     // the song bar: one block per part and its state
    void updateSongBarStatus();               // which part is chosen, which sounds, which waits, and how far through the sounding one we are
    std::string shownBarSig;                  // what the bar shows now, to change it only when it changes
    void showAddPartMenu (juce::Rectangle<int> anchor = {});                // "+ Part" (anchored at the song bar's, or at `anchor`, a screen area)
    void showPartContextMenu (int slot, juce::Rectangle<int> anchor = {});  // right click on a block
    // The expanded song bar: over the body of the editor, row 1 stays.
    std::unique_ptr<trado::ui::SongView> songView;
    std::unique_ptr<trado::ui::NewSongSheet> newSongSheet; // over the whole editor
    void openSongView();
    void closeSongView();
    void refreshSongView();
    trado::ui::SongViewModel buildSongViewModel() const;
    static constexpr int kSongViewTop = 52;
    void movePartTo (int from, int to);       // dragging a block: the part goes there, the selection follows it
    int shownTrackStep (int voice) const;
    int shownCcStep (int lane) const;
    juce::PopupMenu buildPatternMenu();
    /** The songs of the library folder and the songs (factory and user, read again into songLibrary), with their number of parts, sorted by name. */
    std::vector<PresetPicker::Entry> listPresets();
    void showPresetPicker();
    void deletePresetEntryAsk (const PresetPicker::Entry& e);
    void closePresetPicker();
    PresetPicker* presetPicker = nullptr; // the presets window while it is open
    juce::PopupMenu buildKitMenu();    // factory note maps and the user's kits
    /** Gives the pattern the rows of a note map. The rows it has no place for go away with their steps: with steps, it asks first (`ask` false:
        never, for the snapshot tool). One undo step. `channel` 0 keeps the output channel. */
    void applyKitRows (const std::vector<trado::KitRow>& rows, int channel, const juce::String& name, bool user, bool ask);
    void afterRowsChanged(); // what the window keeps by row place, after the rows changed (sub-rows, selection, the Drummer panel)

    // The rows (D70, EditorRows.cpp): the row menu of the strip and what it does. Each is one undo step in the part you are looking at; the ones that
    // change which rows exist (insert, delete, a note map) empty the history of the other parts.
    void commitRows (const trado::rows::Layout& after);                  // makes the pattern look like `after`, records it, refreshes the window
    juce::PopupMenu buildPieceMenu (int voice); // the Piece submenu of the row menu
    void showRowMenu (int voice);
    void insertRow (int index);                                          // a new empty row at that place (0 .. number of rows), selected
    void deleteRow (int voice);
    void addRowForUnmapped (int unmappedIndex);                         // the row of an instrument the song brought and the kit had none for                                           // asks first when the row has steps
    void renameRow (int voice);
    void changeRowInfo (int voice, const std::function<void (trado::Pattern&)>& change); // name, icon or piece of `voice` (and the row that loses the piece)
    void rememberNoteMap (bool user, const juce::String& name); // the default of new instances
    void refreshUserNoteMaps();
    juce::String noteMapName() const; // the map the tracks follow now, or "Custom"
    void loadKit (const juce::File& dir, const juce::String& name);
    void saveKitDialog();
    // Songs (D87, D94, EditorPresets.cpp): the only preset, of 1 to 32 parts, one.tradosong JSON format.
    void saveSongDialog (std::function<void()> then = {});      // Save: writes the song's own file; without one, Save as
    void songInfoDialog();                                      // what the song says about itself (description, genre, use, energy, tempo, tags)
    juce::Component::SafePointer<juce::AlertWindow> infoWindow; // Song info while it is open
    juce::Component::SafePointer<juce::AlertWindow> unsavedWindow; // "Save, then load" while it is open
    std::pair<unsigned, unsigned> infoSongMark;                 // songMark() when it opened
    // Moves when the host loads a state or a Pazo patch writes the song: what Song info shows is then out of date.
    std::pair<unsigned, unsigned> songMark() const { return { processorRef.editorMemory.stateLoads.load(), processorRef.getLivePatchWrites() }; }
    juce::File currentSongFile() const;                         // the file Save writes (File() when the song has none)
    void savePartAsSongDialog();                                // asks a name, saves the selected part as a song of 1 part
    trado::songfile::UserStyles userStyles() const { return { &drummerPanel.getLibrary(), trado::style::defaultUserDirectory() }; } // what a saved song embeds
    bool saveSongNamed (const juce::String& name, int slot, const trado::songfile::SongMeta* meta = nullptr);   // slot -1: every part; refreshes an open picker and says what went in and where
    /** Loads a song from the list: a song of several parts replaces every part after asking when there are steps; a song of 1 part asks "Replace part N" /
        "Whole song" / Cancel. */
    void confirmReplaceWholeSong (const trado::songfile::SongFile& t, const juce::String& name, const juce::String& note, int libraryIndex, const juce::File& file);
    void loadPresetEntry (const PresetPicker::Entry& e);
    void stepSong (int direction); // the < > beside the song button: loads like the Presets window does
    void loadSongFile (const juce::File& file, const juce::String& label);  // Open... or a drop: read like what a chat returned (importSongText)
    std::unique_ptr<juce::AlertWindow> createSongChoiceWindow (const juce::String& label, int partNumber); // the three buttons: 1 part, 2 whole, 0 cancel
    void askLoadSong (const trado::songfile::SongFile& t, const juce::String& name, const juce::String& note = {}, int libraryIndex = -1, const juce::File& file = {}); // asks when it is needed, then applies
    void openDataFolder (const juce::File& dir, const juce::String& what); // File > Open folder (bug 15): creates it when missing and shows it in Finder
    const trado::songfile::SongEntry* currentSongEntry();   // the library entry of the current song (read again from disk), or null
    trado::songfile::SongMeta currentSongMeta();   // what the current song says about itself: what the instance holds, over its file
    void saveSongLists();                         // writes songLists to SongLists.xml and refreshes the open Presets window
    juce::PopupMenu songRowMenu (const PresetPicker::Entry& e); // right-click on a song: favourite and lists (bug 22)
    void saveSongAsDialog (std::function<void()> then = {});                      // "Save as...": the system's dialog; the new file is the song's from then on
    std::uint64_t songFingerprint() const;       // a hash of the parts (cells, lengths, names): to tell unsaved changes
    bool songUnchanged() const;                  // a song is named and the project is as it was loaded or saved (no *): replacing it loses nothing
    void markSongSaved();                        // the project as it is now is the saved one
    void updateSongStatus();                     // the status line shows the current song and a * for unsaved changes (bug 20)
    juce::String currentSongLabel() const;       // "Song: name", or "No song loaded" (bug 20)
    void askNewSong();                            // File > "New song" (bug 19): asks when there are steps, then newSong()
    void openNewSongSheet();                      // File > "New song": the guided sheet; Start empty is askNewSong
    void closeNewSongSheet();
    void createGuidedSong();                      // Create song: builds the song of the sheet, sets the kit, loads it
    void loadGuidedSong (const trado::newsong::Built& built, const trado::ui::KitChoice* kit, bool alsoCasal, int casalRoot, bool casalMinor);
    void newSong();                               // one empty part, no recipe, default groove and track settings; not undoable
    bool applyWholeSong (const trado::songfile::SongFile& t, const juce::String& note = {}, int libraryIndex = -1, const juce::File& file = {}); // every part replaced; not undoable; says what was loaded in the status line
    bool applyPartSong (const trado::songfile::SongFile& t, int slot, const juce::String& label, const juce::String& note = {}); // one undo step of that part
    void songNotLoaded (const juce::String& label, const juce::String& reason);
    void importSongFromClipboard();                      // the text a chat returned, from the clipboard
    void importSongText (const juce::String& text, const juce::String& label, const juce::File& file = {}); // reads it (SongFileImport.h), says what is wrong or applies it
    trado::songlists::Lists songLists;               // the favourites and lists of songs, read again with every listing (bug 22)
    trado::songfile::SongLibrary songLibrary;       // what the Presets list showed last (an entry's index points into it)
    void loadSongFileDialog();                    // File > "Open..." and "Open..." in Presets, any .tradosong
    bool saveSongToFile (const juce::File& file); // writes it there and makes it the song's file; says where it went in the status line
    juce::PopupMenu buildFileMenu();   // Save song, Import, Export, and the actions of this part
    void showFileMenu() { trado::ui::menus::show (buildFileMenu(), *this, juce::PopupMenu::Options().withTargetComponent (fileButton)); }
    void renamePattern (int slot);
    void setPartBars (int slot, int bars);   // Repeat: the part's bars in Song mode, 0 = natural
    void askPartBars (int slot);             // "Bars..." of the Repeat menu
    void afterPartsChanged (int newSelected);  // parts were added, moved or deleted: show `newSelected` and refresh everything that depends on it

    // The windows over the editor: Parts, Presets, Groove and Settings are layers in the frame of the style window; one at a time.
    void openLayer (std::unique_ptr<trado::ui::WindowLayer> window);
    void closeLayer();
    std::unique_ptr<trado::ui::WindowLayer> layer;

    // MIDI export.
    juce::PopupMenu buildExportMenu();
    bool exportSongMidi (const juce::File& file, int barsPerPart = 0, double bpm = 0.0);
    void saveMidiDialog (int bars = 0, double bpm = 0.0);
    void importMidiDialog();             // choose a.mid and import it into the selected part
    void importMidiFile (const juce::File& file);
    void saveAllPartsDialog (int barsPerPart = 0, double bpm = 0.0); // one.mid per part into a folder
    void saveSongMidiDialog (int barsPerPart = 0, double bpm = 0.0); // all parts in sequence into one.mid file
    void customExportDialog();
    void dragMidiToHost();
    void dragSongMidiToHost();
    juce::String currentExportSongName() const;
    juce::String exportFileName (int bars = 0) const;
    juce::String exportSongFileName (int barsPerPart = 0) const;
    void askText (const juce::String& title, const juce::String& message, const juce::String& initial, std::function<void (juce::String)> onOk);
    trado::undo::UndoStack& undoStack() { return processorRef.editorMemory.undoStacks[static_cast<std::size_t> (processorRef.getPattern().getSelectedPattern())]; }

    // Undo / redo. An edit is whatever changed between beginUndoEdit and the matching endUndoEdit (calls may nest).
    void beginUndoEdit();
    void endUndoEdit();
    void updateUndoButtons();
    bool clearUndoHistoryIfStateChanged();

    TradoProcessor& processorRef; // not "processor": the base class already has a member with that name

    // Declaration order matters: the icon cache and look-and-feel outlive the widgets that use them.
    trado::icons::Cache icons;
    trado::theme::LookAndFeel lookAndFeel;

    std::array<std::unique_ptr<trado::theme::IconButton>, 5> modeButtons; // edit mode selector (EditMode order)
    trado::theme::IconButton tracksButton { icons, trado::IconId::count, "Tracks" }; // the Tracks page; one radio group with the modes
    trado::theme::IconButton ccButton { icons, trado::IconId::count, "CC" };         // the CC lanes page; same radio group
    int shownCcEnabledCount = -1; // avoids relabelling ccButton every timer tick
    juce::TooltipWindow tooltipWindow { this, 2500 }; // long: the status line already gives the help, a tooltip only for whoever lingers
    trado::theme::IconButton gearButton { icons, trado::IconId::gear }; // the settings panel: MIDI output channel and MIDI input
    SyncButton syncButton; // host sync on/off and the host's tempo
    juce::Label rateLabel;
    trado::ui::PartRateBox rateBox;
    juce::Label lengthLabel;
    juce::ComboBox lengthBox; // item id == number of steps of the selected part
    void syncLengthBox(); // the list of lengths (plus the part's own when it is not one of them) and the selection
    juce::Rectangle<int> wordmarkArea;  // where the product name is drawn (over the track strips' column)
    juce::Rectangle<int> modeGroupArea, viewGroupArea; // Sequencer row 2 visual grouping: step modes | Tracks & CC views
    PageStrip pageStrip;
    trado::theme::IconButton followButton { icons, trado::IconId::count, "Follow" }; // jumps the visible page to the one playing; a manual page click turns it off
    bool followPage = false; // view-only, like the page itself: not saved in the project
    trado::ui::SongBarView songBar; // the song as a row of blocks, one per part (common/SongBarView.h, E61.3): choose, rename, move, add; replaces the part selector and the parts window
    trado::theme::IconButton fileButton { icons, trado::IconId::menu };
    trado::ui::StyleButton presetsButton; // the loaded song's name (or "Presets"); a click opens the Presets window
    trado::ui::StepArrowButton songPrev { false }, songNext { true }; // the song before or after in the Presets list
    struct SongRef { juce::String name; bool factory = false; };
    std::optional<SongRef> songCursor; // the song the arrows go on from after "Replace part N", which leaves the current song as it was
    MidiExportHandle exportHandle;
    std::unique_ptr<juce::FileChooser> exportChooser; // alive while its asynchronous dialog is open
    bool exportIncludeMuted = false;                  // "Include muted tracks" of the export menu; view state, not saved
    juce::File exportDirectory;                       // last folder used by "Save"; the Documents folder to begin with
    juce::uint32 lastSongCheckMs = 0;
    juce::File songDirectory; // the library of songs (D87; the snapshot tool points it at a temporary one)
    juce::File songFileDirectory; // last folder of "Open..." / "Save as..."; the Songs folder to begin with
    juce::File kitDirectory;  // kits: note maps
    juce::File lastNoteMapFile;                       // the last map chosen, for new instances
    trado::presets::LastNoteMap lastNoteMap;          // ... and to name the current one when two maps share the notes
    std::vector<trado::notemap::Factory> userNoteMaps; // the kits in kitDirectory, read when the menu or the gear panel opens
    int ticksSinceBlock = 0;
#if TRADO_UI_SNAPSHOT
    int playingOverride = -2;
#endif
    ActivityLed midiLed { "MIDI" };
    ActivityLed blockLed { "blocks" };
    unsigned lastMidiCount = 0, lastBlockCount = 0, lastDrummerWriteCount = 0;
    int lastSelectedPattern = -1; // detects part switches from host automation or MIDI input
    trado::theme::IconButton grooveButton { icons, trado::IconId::count, "Groove" }; // lit while any groove value is not its default
    StepGrid grid;
    CcLanesView ccLanesView;
    bool ccPage = false;
    StepRuler ruler;
    trado::theme::IconButton undoButton { icons, trado::IconId::undo };
    trado::theme::IconButton redoButton { icons, trado::IconId::redo };
    trado::undo::SectionGesture undoGesture; // the edit in progress, pinned to the pattern it began in (decision 48)
    int undoDepth = 0;
    std::array<std::uint32_t, static_cast<std::size_t> (trado::kNumPatterns)> shownDrummerLocks {}; // repaints the grid when a state load changes the locks
    bool gridEdit = false; // the open edit comes from the grid (a hand edit: in the Drummer view it locks its rows, SPEC-v3 3.5)
    GeneratePanel generatePanel;
    int selectedVoice = 0;
    bool panelOpen = true;

    // Drummer view: the bottom panel shows the Drummer's body instead of the track's; the view is session state only
    // (editorMemory), never the project.
    trado::drummerui::ViewSwitch viewSwitch;
    trado::drummerui::DrummerPanel drummerPanel;
    BottomPanel bottomPanel; // after the two bodies it hosts
    StatusHelp statusHelp { bottomPanel, *this }; // the mouse over the whole editor -> the status line's help

    // Pazo's live patch (E78.5, D144; E78.0 variant B): a one-line notice at the foot of the song bar, whose blocks give up its height,
    // until the next click anywhere in the window. No buttons: conflicts are settled in Pazo's chat.
    struct ClickWatch : juce::MouseListener
    {
        std::function<void()> onDown;
        void mouseDown (const juce::MouseEvent&) override { if (onDown) onDown(); }
    };
    static constexpr int kLiveNoticeHeight = 19;
    ClickWatch liveNoticeDismiss;
    liveedit::Notice shownLiveNotice;
    unsigned shownLivePatchWrites = 0;
    juce::Rectangle<int> songBarArea; // the song bar's room, notice included
    void followLiveNotice();
    void paintLiveNotice (juce::Graphics& g);
    bool drummerView = false;
    void setDrummerView (bool on);
    void updateViewVisibility();
    void setPartLength (int newSteps);
    void setZoom (int percent);
    void updatePanelHeader(); // title of the part, the notices of the view and the Drummer's keep text

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TradoEditor)
};
