#pragma once

#include "PartMenuItem.h"
#include "CasalTrackRoles.h"
#include "CasalBrowser.h"
#include "CasalHarmonyBlock.h"
#include "CasalPreviewData.h"
#include "CasalFavorites.h"
#include "CasalCapture.h"
#include "CasalCycle.h"
#include "CasalCycleWindow.h"
#include "CasalExport.h"
#include "CasalGeneratePad.h"
#include "CasalImport.h"
#include "CasalImportMidi.h"
#include "CasalSettingsWindow.h"
#include "CasalSynthProfiles.h"
#include "CasalSong.h"
#include "CasalSongTemplates.h"
#include "CasalUndo.h"
#include "CasalLaneView.h"
#include "CasalRangeStrip.h"
#include "CasalSelector.h"
#include "SongBarView.h"
#include "CasalSongView.h"
#include "CasalNewSong.h"
#include "CasalNewSongSheet.h"
#include "SongCompanion.h"
#include "CasalLinkButton.h"
#include "CasalLockButton.h"
#include "CasalMenuButton.h"
#include "CasalComposeWidgets.h"
#include "TopBarWidgets.h"
#include "UnsavedDialog.h"

#include <optional>
#include "CasalPreset.h"
#include "CasalProcessor.h"

#include <optional>
#include <random>

// The shared Harmony and Style / Voice / Groove panels frame Compose or the scrollable Lanes stack.
// Lanes keeps its transport, optional switches and chord ruler fixed above the rows (W5.4).
class CasalEditor : public juce::AudioProcessorEditor,
                    public juce::FileDragAndDropTarget,
                    private juce::Timer
{
public:
    explicit CasalEditor (CasalProcessor&);
#if CASAL_UI_SNAPSHOT
    void tickForSnapshot() { timerCallback(); }
    void openNewSongSheetForSnapshot() { openNewSongSheet(); }   // the snapshot tool draws the sheet and the song it makes
    void selectComposeTabForSnapshot (casal::ui::ComposeTab tab) { selectComposeTab (tab); }
    void createGuidedSongForSnapshot() // as Create song, without the question a fresh instance would ask
    {
        const auto choice = newSongSheet->choice (1);
        const auto built = casal::newsong::build (choice, *library);
        closeNewSongSheet();
        if (built)
            loadGuidedSong (*built, choice, false);
    }
    casal::ui::HarmonyBlock& harmonyForSnapshot() { return *harmony; }
    void setPaletteOpenForSnapshot (bool open) { harmony->setPaletteOpen (open); }
    void setEditOpenForSnapshot (bool open) { harmony->setEditOpen (open); }
    void setPaletteTabForSnapshot (casal::palette::Tab tab) { harmony->paletteForSnapshot().setTabForSnapshot (tab); }
    void setComposeViewForSnapshot (bool on) { setComposeView (on, false); } // without writing the preference of the user
    void selectChordForSnapshot (int idx) { harmony->select (idx); }
    void setPaletteHoverForSnapshot (int cardIdx, bool pressed = false) { harmony->paletteForSnapshot().setHoverForSnapshot (cardIdx, pressed); }
    void refreshAfterChordEditForSnapshot()
    {
        harmony->refresh();
        updateProgressionButton();
        repaint();
    }
    void chooseStyleForSnapshot (const std::string& id) { styleBox.setSelectedId (library->styles.names.indexOf (id) + 1, juce::sendNotificationSync); }
    juce::String styleFilterTextForSnapshot() const { return styleFilterSummary; }
    bool useFreeForSnapshot()
    {
        if (! loopWarnButton.isVisible()) return false;
        loopWarnButton.onClick();
        return bank.getClockMode() == casal::ClockFree && ! loopWarnButton.isVisible();
    }
    bool composeFitsForSnapshot() const { return composeView && studioFitsForSnapshot(); }
    bool lanesFitForSnapshot (bool five = false);
    casal::ui::LaneView& laneForSnapshot (int lane) { return *lanes[(size_t) lane]; }
    void foldLanesForSnapshot (std::optional<bool> fold) { lanesFolded = fold; resized(); repaint(); }
    juce::Rectangle<int> rulerForSnapshot() const { return laneRulerBox; }
    juce::Rectangle<int> headerForSnapshot() const { return lanesHeaderBox; }
    void scrollLanesForSnapshot (int y) { laneViewport.setViewPosition (0, y); }
    bool studioFitsForSnapshot() const
    {
        if (composeView && (composePreviewBox.getWidth() != getWidth() - 20 || composePreviewBox.getHeight() < 70))
            return false;
        std::vector<const juce::Component*> controls {
            &pad, &styleBrowse, &stylePrev, &styleNext, &saveStyleButton, &genDice,
            &inspectorTabs, &voiceLockButton, &registerStrip, &voicingSel, &strumSel, &passingSel,
            &octaveDown, &octaveValue, &octaveUp, &voiceLeading, &swing, &velocity, &velocityLaneButton,
            &humanTime, &humanVelocity, &composeSynthProfileBox, &transportPill, &composeCycleCard, &openLanesButton, &loopWarnButton, &foldPanels, &foldedVoice, &foldedGroove
        };
        for (const auto& chip : playAsChips) controls.push_back (&chip);
        for (const auto& chip : rateChips) controls.push_back (&chip);
        for (const auto& row : ccRows) controls.push_back (row.get());
        for (size_t i = 0; i < controls.size(); ++i)
        {
            const auto* c = controls[i];
            if (! c->isVisible()) continue;
            const auto b = c->getBounds();
            if (b.isEmpty() || ! getLocalBounds().contains (b))
            {
                std::printf ("Compose %d px, palette %d, tab %d: control %d (%s) at %s\n", getHeight(), harmony->isPaletteOpen(), (int) activeComposeTab, (int) i, c->getName().toRawUTF8(), b.toString().toRawUTF8());
                return false;
            }
            for (size_t j = i + 1; j < controls.size(); ++j)
                if (controls[j]->isVisible() && b.intersects (controls[j]->getBounds()))
                {
                    std::printf ("Compose: controls overlap: %s / %s\n", c->getName().toRawUTF8(), controls[j]->getName().toRawUTF8());
                    return false;
                }
        }
        if (! composeView) return true;
        return generateBox.getBottom() < composePreviewBox.getY() && inspectorBox.getBottom() < composePreviewBox.getY()
               && grooveBox.getBottom() < composePreviewBox.getY();
    }
    void setPadVisualPointForSnapshot (double x01, double y01)
    {
        pad.setPos ({ juce::jlimit (0.0, 1.0, x01), juce::jlimit (0.0, 1.0, y01) });
    }
    void commitPadForSnapshot (int x, int y)
    {
        pad.setPoint (x, y);
        generateNow();
        syncRecipeControls();
        repaint();
    }
    void stepStyleForSnapshot (int dir) { stepStyle (dir); }
    juce::Point<float> padPointForSnapshot (double x01, double y01) const
    {
        const auto area = pad.getLocalBounds().withTrimmedBottom (trado::ui::PadView::kLabelHeight).toFloat();
        const juce::Point<float> local {
            area.getX() + static_cast<float> (juce::jlimit (0.0, 1.0, x01)) * area.getWidth(),
            area.getY() + static_cast<float> (1.0 - juce::jlimit (0.0, 1.0, y01)) * area.getHeight()
        };
        return getLocalPoint (&pad, local);
    }
    juce::Point<float> targetPointForSnapshot (const juce::String& target)
    {
        const auto centreOf = [this] (const juce::Component& c) -> juce::Point<float>
        {
            return getLocalPoint (&c, c.getLocalBounds().getCentre().toFloat());
        };
        auto& lane = harmony->laneForSnapshot();
        auto& cards = harmony->paletteForSnapshot();
        if (target == "palette_btn")   return centreOf (*harmony->buttonForSnapshot ("Palette"));
        if (target == "style_btn")     return centreOf (styleBrowse);
        if (target == "style_prev")    return centreOf (stylePrev);
        if (target == "style_next")    return centreOf (styleNext);
        if (target == "reroll")        return centreOf (genDice);
        if (target == "view_compose")  return getLocalPoint (&viewToggle, juce::Point<float> (viewToggle.getWidth() * 0.25f, viewToggle.getHeight() * 0.5f));
        if (target == "view_lanes")    return getLocalPoint (&viewToggle, juce::Point<float> (viewToggle.getWidth() * 0.75f, viewToggle.getHeight() * 0.5f));
        if (target == "pad")
        {
            const auto pos = pad.getPos();
            return padPointForSnapshot (pos.x, pos.y);
        }
        if (target.startsWith ("pad:"))
        {
            const auto rest = target.fromFirstOccurrenceOf ("pad:", false, false);
            const double x = rest.upToFirstOccurrenceOf (",", false, false).getDoubleValue() / 100.0;
            const double y = rest.fromFirstOccurrenceOf (",", false, false).getDoubleValue() / 100.0;
            return padPointForSnapshot (x, y);
        }
        const auto index = [&target] { return target.fromFirstOccurrenceOf (":", false, false).getIntValue(); };
        if (target.startsWith ("chord:"))        return getLocalPoint (&lane, lane.blockBoundsForSnapshot (index()).getCentre());
        if (target.startsWith ("chord_edit:"))   return getLocalPoint (&lane, lane.editBoundsForSnapshot (index()).getCentre());
        if (target.startsWith ("palette_tab:"))  return getLocalPoint (&cards, cards.tabBoundsForSnapshot (index()).getCentre().toFloat());
        if (target.startsWith ("palette_card:")) return getLocalPoint (&cards, cards.cardBoundsForSnapshot (index()).getCentre());
        return getLocalBounds().getCentre().toFloat();
    }
#endif
    ~CasalEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void resized() override;
    // A.casalsong dropped on the window loads as "Load file..." does.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void refreshControls();
    void randomizeAll();
    int desiredHeight() const;
    void applyLaneVisibility();
    void onActivePatternChanged();
    void updateVoiceEnabled();
    enum class Existing { ask, replace, addTrack }; // Save as onto another song that holds other tracks
    void saveSong (bool ask, std::function<void()> then = {}); // Save (ask false) and Save as (ask true)
    bool saveSongTo (juce::File file, bool confirmed = false, std::function<void()> then = {}, Existing existing = Existing::ask); // false: not written (a failure, or waiting for the user to confirm)
    void loadSongFile();
    void openSongFile (const juce::File& file); // what the "Load file..." chooser and a drop share
    void reloadSong();
    void showTrackMenu();                              // the ▾ of the track label of the song bar: the tracks, Add track and what the current one can do
    void showAddTrackRoleMenu (juce::Rectangle<int> targetArea);
    juce::PopupMenu addTrackRoleItems() const;         // the roles of C117 and a custom name
    void addTrackChoice (int itemId);
    void addTrackByRole (casal::roles::TrackRole role, bool takeIt = true); // takeIt: this instance plays the new track (the track menu); not from the expanded view
    void updateSongBar();                              // the parts, the track label and the link badge of the song bar
    void updateSongBarStatus();                        // the parts that play, wait and are chosen, and the progress line
    void addTrackDialog();
    void duplicateCurrentTrack();
    void renameTrackDialog();
    void moveCurrentTrack (int direction);
    void askDeleteTrack();
    juce::var ensureWorkingSong();
    std::string currentTrackName() const;
    void applySong (casal::LoadedSong song, int track, const juce::File& file, bool keepWorking = false, const std::string& factoryId = {});
    void askNewSong();
    void openNewSongSheet();                  // File > New song: the guided sheet; Start empty is askNewSong
    void closeNewSongSheet();
    void createGuidedSong();
    void loadGuidedSong (const casal::newsong::Built&, const casal::newsong::Choice&, bool alsoTrado);
    juce::File companionSongDirectory() const { return casal::userSongsDirectory().getParentDirectory().getParentDirectory().getChildFile ("Trado").getChildFile ("Songs"); } // where Trado keeps its songs                  // Create song: builds the song of the sheet and loads it here
    // `target` is the song file being loaded, if any: when Save writes that very file, nothing is loaded over it.
    void askBeforeReplacing (const juce::String& title, const juce::String& what, std::function<void()> apply, const juce::File& target = {});
    void newSong();
    void switchTrack (const std::string& name);
    // Unsaved work on the song: the track's edits go to a working copy when the track is switched, so nothing is lost on the way.
    bool hasUnsaved() const;                  // a song is loaded and this track or its working copy has changes not saved to the file
    bool needsWarning() const;                // replacing the song would lose something
    void keepWorkingCopy();                   // fold this track's edits (and the chords it changed) into the working copy of the song
    bool shownUnsaved = false;
    void refreshTracks (const casal::LoadedSong* known = nullptr); // `known`: the song just read, so it is not read again
    void watchSongFile();
    juce::File songFile() const;
    juce::var baseOfSong() const;                     // the root of a song with no file: the factory one it came from, or the clipboard's
    juce::String songTitle() const;                   // the loaded song's name, "" = none
    juce::String songText() const; // the linked file's text, or the song imported from the clipboard that has no file yet
    juce::PopupMenu buildExportMenu();
    void exportMidiDialog (int bars = 0, double bpm = 0.0);
    void exportSongMidiDialog (bool multiTrack, int barsPerPart = 0, double bpm = 0.0);
    void exportTrackSongMidiDialog (int trackIndex);
    void customExportDialog();
    void importMidiDialog();
    void detectChordsDialog();   // From .mid... of the Harmony block: the key and the chord lane a MIDI file implies
    void renamePartDialog (int slot);
    void setPartBarsInSong (int slot, int bars); // Repeat: the part's bars in Song mode, 0 = natural
    void askPartBarsDialog (int slot);           // "Bars..." of the Repeat menu
    void refreshPartNames();
    void dragMidiToHost();
    void dragSongMidiToHost();
    void dragTrackSongMidiToHost (int trackIndex, juce::Component* source = nullptr);
    void dragAllTracksMidiToHost (juce::Component* source = nullptr);
    void fileMenu();
    void importSongFromClipboard();
    void openUserDataFolder();
    enum class BrowserKind { Progression, Style, Song, Key, Length, Shape, Voicing, Strum, Passing, ChordType, ChordLength }; // from Key on: the lists of the selectors, as fieldlist::Field
    void openBrowser (BrowserKind kind, int cell = 0);  // `cell`: the chord whose type or length it lists
    void closeLayer();
    void absorbReceivedHarmony();                     // names, keys and chords another instance sent: shown, and not undoable
    void takeInLoadedSong();                          // a song or a state replaced the bank while the window was open
    void stepProgression (int direction);
    void stepSong (int direction);
    std::vector<browser::Entry> songEntries();
    void updateProgressionButton();
    std::vector<browser::Entry> progressionEntries() const;
    void useSongTemplate (int index);
    std::vector<browser::Entry> styleEntries() const;
    void stepStyle (int direction);
    void openSongsFolder();
    void songInfoDialog (std::function<void()> then = {});
    std::vector<casal::SongTemplate> songItems; // what the Presets window listed when it opened (factory, then yours)
    void applyProgression (int index);
    void undoPart();
    void loadFromHistory (const casal::PartState* state);
    void redoPart();
    void settleUndo();
    void resetUndo();
    void showUserDataDiscards();
    bool writePatternMidi (const juce::File&, int bars, double bpm);
    int defaultExportBars() const;
    double defaultExportBpm() const;
    juce::String partExportFileStem (int bars = 0) const;
    juce::String songExportFileStem (int barsPerPart = 0) const;
    std::optional<casal::LoadedSong> songForExport (juce::String& why, std::string& trackName) const; // the song as it would be saved; changes nothing
    void setCapture (bool on);
    void pumpCapture();
    void generateNow (std::optional<uint32_t> newSeed = std::nullopt);
    void syncRecipeControls();
    void clearRecipe();
    void refreshLibrary();
    void adoptLibrary (std::shared_ptr<const casal::Library> extended);
    void fillLibraryControls();
    juce::String styleFilterSummary;
    void updateStyleButton(); // the style button shows the name of the style the (hidden) styleBox holds
    // Where the voice of the part now differs from what the style of its recipe wrote: the "edited" marks over Spread, Strum and Passing chord.
    struct VoiceEdits
    {
        bool voicing = false, strum = false, passing = false;
        juce::String styleName, voicingName, strumName, passingName; // what the style brings, for the tooltips
    };
    VoiceEdits voiceEdits();
    void layoutAfterHarmony();
    void toggleOwnChords();
    void setComposeView (bool on, bool persist = true);
    void updateComposeVisibility();
    void updateVelocityControl();
    void selectComposeTab (casal::ui::ComposeTab tab);
    void showComposeCcMenu (int lane, juce::Component& target);
    void updateComposeStatus();
    void paintComposeStudioSplit (juce::Graphics& g);
    void paintComposePreview (juce::Graphics& g);
    void paintPatternRows (juce::Graphics& g, juce::Rectangle<int> area, const casal::Snapshot& pat, const std::vector<int>& marks, int gatePlay, int pitchPlay,
                           const casal::ui::PreviewData* notes);
    void saveProgressionDialog();
    void saveUserEntry (const juce::String& table, const juce::var& entry, const juce::String& name, bool replace); // E66.1, C126
    void showAddPartMenu (juce::Rectangle<int> screenArea = {});                            // "+ Part": Empty, Variation of, Breakdown of, Bridge and Copy of (absorbs Derive part, C120)
    void showPartContextMenu (int slot, juce::Rectangle<int> screenArea = {}); // `screenArea` empty: anchored at the block of the song bar
    void derivePartPreset (int preset, int sourceSlot);
    void copyPartInSong (int sourceSlot, int afterSlot);
    void saveStyleDialog();
    void openCycleWindow();
    void openSettingsWindow();
    void styleSlider (juce::Slider&, juce::String prefix, juce::String suffix, double lo, double hi);

    CasalProcessor& casalProcessor;
    // The chord lane (and scale) before the last progression of the menu was applied, to undo it: one step, only on the pattern it was applied to.
    casal::PartHistory undoHistory;                    // one history per part
    unsigned undoClearedAt = 0;
    unsigned shownLoads = 0;                          // the songs and states loaded behind the window (the host, the Link) it has taken in
    unsigned shownGeneratorWrites = 0;                // automated Pad XY writes from CasalProcessor
    unsigned shownLivePatches = 0, shownNoticeSerial = 0; // Pazo's patches and its notice
    // The user's next gesture (a click anywhere in the window) hides Pazo's notice.
    struct GestureWatch : juce::MouseListener
    {
        std::function<void()> onDown;
        void mouseDown (const juce::MouseEvent&) override { if (onDown) onDown(); }
    } gestureWatch;
    int undoTick = 0;
    casal::ui::HistoryButton undoButton { false }, redoButton { true }; // ↶ ↷ in the title bar
    std::shared_ptr<const casal::Library> library; // the instance's tables (a preset can bring its own, C26); changed only on the message thread
    casal::PatternBank& bank;
    casal::Pattern& pattern() const { return bank.current(); }
    casal::ui::Look look;
    std::mt19937 rng { std::random_device{}() };

    casal::ui::SegmentedToggle viewToggle { "Compose", "Lanes" };
    juce::TextButton openLanesButton { "Edit in Lanes" };
    bool composeView = false;
    long long shownComposeStep = -2;
    juce::Rectangle<int> composePreviewBox;
    std::unique_ptr<casal::ui::HarmonyBlock> harmony; // one instance, placed by both views
    juce::TextButton saveStyleButton { "Save as style..." };
    // Only the lane rows scroll; Harmony, the header, switches, ruler and shared footer stay fixed.
    juce::Component laneHolder;
    uint64_t shownRulerSig = 0;
    juce::Viewport laneViewport;
    int lastAutoWidth = 0;                            // the width the editor opened with by default; another width is the user's
    int lastAutoHeight = 0;                           // the height the editor gave itself; another height is the user's
    int laneContentHeight() const;
    std::array<std::unique_ptr<casal::ui::LaneView>, casal::kLanes> lanes;
    std::array<juce::TextButton, casal::kLanes> chips; // the 13 optional lanes
    trado::ui::SongBarView songBar;                   // the song as a row of parts with the track label and "+ Part" (common/SongBarView.h, C120, E61.2)
    std::string shownBarSig;                          // what the bar's parts were last built from
    int shownActive = -1;
    int shownMask = 0;                                // optional lanes currently shown (bit = lane index)
    topbar::SyncButton sync;                          // Sync with the host's tempo, as Trado's (common/TopBarWidgets.h)
    casal::ui::ClockModeButton clockModeButton;       // Host | Free clock mode, left of Sync
    casal::ui::LinkButton linkButton;                 // Link of song and part between instances, left of Host | Free
    casal::ui::LoopWarnButton loopWarnButton;         // loop-vs-chords mismatch pill on the right of the Key bar
    casal::HostLoopInfo shownLoop;                    // last host loop info drawn
    int shownClockMode = casal::ClockHost;            // last clock mode drawn
    void updateLoopWarning();
    unsigned lastBlockCount = 0;                      // blocks the host has called, to know whether it is calling now
    int ticksSinceBlock = 1000;
    juce::ComboBox root, mode, recallMode, recallNote, transposeLow, transposeHigh, channelBox;
    std::array<juce::TextButton, casal::kNumRates> rateChips; // the rate as one chip each, a radio group
    casal::ui::GearButton settingsButton;                // opens the Settings window: MIDI output, recall and input notes
    juce::ComboBox advance; // what moves the steps: the clock, each input note, or the clock with a note that resets
    juce::ComboBox inputMode; // Off / Transpose / Chord follow: what the notes of the range do
    // The voice strip under the chord lane: how the part plays (three buttons), voicing, register (a keyboard with a band), smooth chords, strum and passing chord.
    std::array<juce::TextButton, 3> playAsChips;       // Chords / Arpeggio / Notes, a radio group
    juce::ComboBox voicing, strum, passing; // the hidden models of the selectors below: the state and the engine read and write these
    // The selectors that show them: ◀ name 🔍 ▶ as Style and Progression have it. Those of the key and the chords are in the Harmony block.
    casal::ui::FieldSelector voicingSel, strumSel, passingSel;
    void updateSelectors();                          // names and state of the selectors, from their models
    void bindSelector (casal::ui::FieldSelector& sel, juce::ComboBox& model, BrowserKind kind);
    void setKey (int tonic, int scale);
    void changeKey (casal::SongKey key);                    // ◀ ▶: with the scope chosen, one step of Undo
    void writeSongKeys (const casal::SongKeys& keys);
    void setKeyScope (bool wholeSong);
    void settleEveryPart();                                 // what is being edited becomes its own edit now
    casal::ui::RangeStrip registerStrip;
    juce::TextButton octaveDown { "-" }, octaveUp { "+" };
    juce::Label octaveValue;
    void updateOctaveControl();
    casal::ui::LockButton voiceLockButton; // in the Voice header: one voice for every part of the track
    juce::ToggleButton voiceLeading { "Smooth" };
    juce::Slider swing, velocity, humanTime, humanVelocity, trackOffset;
    casal::ui::SegmentedToggle songModeToggle { "Loop", "Song" };      // Loop | Song: lives in Settings
    casal::ui::SegmentedToggle followTradoToggle { "Off", "On" };        // follow the part changes of Trado: lives in Settings
    juce::ComboBox zoomBox;                            // the interface zoom: 100, 125 or 150 % (lives in Settings)
    juce::ComboBox synthProfileBox;                    // the synth behind this instance: Generic or a profile; lives in Settings
    casal::synth::Table synthTable = casal::synth::loadTable (casal::synth::defaultDirectory());                  // the profiles: factory plus the user's folder, read when the editor opens
    std::string synthMissingShown;                     // the profile id of the state that the table does not have (shown as "(missing)"); "" = none
    void fillSynthProfileBox();                        // the items of synthProfileBox (and its "(missing)" row); relabels the CC lane headers' source
    casal::ui::ComposeTab activeComposeTab = casal::ui::ComposeTab::Voice;
    casal::ui::ComposeTransportPill transportPill;
    casal::ui::ComposeInspectorTabs inspectorTabs;
    casal::ui::ComposeCycleCard composeCycleCard;
    juce::ComboBox composeSynthProfileBox;
    std::array<std::unique_ptr<casal::ui::ComposeCcRow>, casal::kCcLanes> ccRows;
    bool hasLoopWarning = false, compactCompose = false;
    std::optional<bool> lanesFolded;
    bool lanesPanelIsFolded() const;
    void layoutStudioPanels (juce::Rectangle<int> area, bool compact);
    void paintLaneRuler (juce::Graphics&);
    juce::TextButton foldPanels, foldedVoice, foldedGroove;
    juce::Rectangle<int> lanesHeaderBox, laneRulerBox, foldedPanelBox;
    juce::String loopWarningText;
    juce::TextButton velocityLaneButton { juce::String::fromUTF8 ("lane \xe2\x86\x92") };
    juce::ComboBox slideMode;                          // how Slide glides: pitch bend or the synth's portamento; lives in Settings
    juce::Slider portaTime;                            // the portamento time sent with it
    juce::ComboBox bendRange;                          // the pitch bend range of the synth, for Slide; lives in Settings
    juce::TextButton randomAll { "Randomize" };
    casal::ui::MenuButton fileButton;                  // the File menu: three lines at the left of the title bar, as in Trado
    topbar::MidiHandle midiHandle;                     // split pill [ Part | Song | v ]: drag to host or click to save (shared with Trado)
    juce::File exportDirectory { juce::File::getSpecialLocation (juce::File::userDocumentsDirectory) };
    std::unique_ptr<juce::FileChooser> chooser;       // kept alive while a file dialog is open
    juce::TextButton reloadButton { "Reload" };        // shown when the file changed on disk
    casal::peers::Summary shownPeers;                  // live Link peer presence cached for the track menu & Link · N
    std::vector<int> trackPlayAs;
    std::vector<bool> trackOwnHarmony;
    std::array<bool, casal::kPatterns> partShown {};   // which parts have a button in the strip
    // The song expanded over the body: the song bar's blocks, the Harmony row and one row per track. Not saved.
    std::unique_ptr<casal::ui::SongView> songView;
    std::unique_ptr<casal::ui::NewSongSheet> newSongSheet; // over the whole editor
    void openSongView();
    void closeSongView();
    void refreshSongView();
    casal::ui::SongViewModel buildSongViewModel() const;
    void songViewCellAction (int partSlot, int trackIndex, casal::ui::CellAction action, juce::Rectangle<int> screenArea);
    bool editCell (int partSlot, const std::string& trackName, const std::function<bool (casal::Snapshot&, casal::Recipe&, const casal::Library&)>& edit);
    std::optional<casal::BankSnapshot> trackBankOf (const std::string& trackName) const;
    trado::ui::SongBarPart songBarPartOf (int slot) const;
    trado::ui::SongBarColours songBarColours() const;
    int totalSongParts() const;
    std::vector<std::string> tracksWithNotesAt (int slot) const;
    void addPartInSong (int afterSlot);
    void duplicatePartInSong (int slot);
    void askDeletePartInSong (int slot);
    void deletePartInSong (int slot);
    void movePartInSong (int slot, int direction);
    void stepPartBy (int direction);
    int chosenPart();
    juce::Rectangle<int> songInfoBox;                  // the song's name, key and tempo, at the right of Presets
    std::optional<casal::SongInfo> pendingInfo;               // what the Song info dialog set: written into the file on the next save
    juce::Component::SafePointer<juce::AlertWindow> infoWindow; // Song info while it is open
    juce::Component::SafePointer<juce::AlertWindow> unsavedWindow; // "Save, then load" while it is open
    std::pair<unsigned, unsigned> infoSongMark;                 // songMark() when it opened
    // Moves when the host loads a state or a Pazo patch writes the song: what Song info shows is then out of date.
    std::pair<unsigned, unsigned> songMark() const { return { casalProcessor.getStateLoads(), casalProcessor.getLivePatchWrites() }; }
    juce::var& songBase;                               // the processor's: it outlives the window
    std::vector<std::string> trackNames;
    int songCachedParts = 1;
    std::array<std::vector<std::string>, casal::kPatterns> songOtherTracksWithNotes;
    // The processor's (they outlive the window, E42.1): chordKey and keyKey of each part when this instance last loaded or saved (see
    // writeSongFile), the file's modification time then, whether it changed on disk since, and the track's name in the file if renamed since.
    std::array<std::string, casal::kPatterns>& syncedChords;
    std::array<std::string, casal::kPatterns>& syncedKeys;
    juce::Time& syncedTime;
    bool& diskChanged;
    std::string& renameFrom;
    casal::SongLink shownLink;
    std::string shownNames;
    int songTick = 0;
    // Generate panel: a style, the X/Y pad, and a seed of its own.
    juce::ComboBox styleBox;
    casal::ui::GeneratePad pad;
    juce::TextButton generateButton { "Generate" };
    casal::ui::RerollButton genDice;                     // the recipe's dice: another seed, another figure of the style
    juce::Label genSeedLabel;
    uint32_t genSeed = 1;
    int lastStyle = 0; // the last style a part's recipe showed: what the pad or Reroll use on a part without a recipe
    trado::ui::StepArrowButton songPrev { false }, songNext { true };
    int loadedSongIndex() const;                      // the loaded song in `songItems`, -1 = none: the arrows and the window start there
    trado::ui::StyleButton songsButton;                // the song loaded in this instance (or "Presets"); a click opens the Presets window
    trado::ui::StyleButton styleBrowse;               // the style button and its arrows, as Trado's Drummer has them
    trado::ui::StepArrowButton stylePrev { false }, styleNext { true };
    juce::Rectangle<int> styleSummaryBox;             // the line under the style button: genre, variants, energy
    bool liveVisit = false;                          // a live browser (Styles, Progressions, the selector lists) is open and writes at once: Done keeps it, anything else puts the part back
    int liveVisitStrum = 0;
    casal::PartState liveVisitBefore;                // the part as it was when the visit began
    int liveVisitSlot = 0;
    std::optional<casal::SongKeys> liveVisitKeys;    // the keys of the song when the list of keys was opened with Whole song
    std::unique_ptr<trado::ui::WindowLayer> layer;      // the browser window over the editor, if open
    browser::Filter &progressionFilter, &styleFilter, &songFilter; // what each browser was left with (the processor's, C94)
    int lastBrowserKind = -1;
    casal::Recipe shownRecipe;                          // the recipe "what the recipe did" was last drawn for
    int lastProgression = -1;                           // the one chosen last: ◀ ▶ walk the filtered list from it
    std::array<std::vector<std::string>, casal::kPatterns> partAlternatives; // what the song proposes for each part (progression ids)
    casal::CaptureSession captureSession;
    std::vector<casal::DetectedChord> captured;
    long long shownCycle = -1;                        // the cycle last drawn, to repaint the Cycle panel when it changes
    juce::Rectangle<int> playAsLabelBox, voicingLabelBox, registerLabelBox, octaveLabelBox, strumLabelBox, passingLabelBox, smoothLabelBox, generateBox, rateLabelBox, swingLabelBox, velocityLabelBox, humanTimeLabelBox, humanVelocityLabelBox;
    juce::Rectangle<int> velocityControlBox, styleCaptionBox, styleDescriptionBox, variantBox, grooveBox, loopWarningBox, inspectorBox, inspectorBodyBox, synthProfileLabelBox, synthInfoLabelBox, synthInfoValueBox, ccLanesLabelBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CasalEditor)
};
