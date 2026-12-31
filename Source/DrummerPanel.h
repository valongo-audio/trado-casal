#pragma once

// The dedicated Drummer workspace (D163). In Drummer view it takes the full body below Row 1 and SongBar; in Sequencer view it is hidden.
// Message thread only.
//
// Every control edits the processor's DrummerState (saved with the project) and every gesture writes the plan live through
// trado::drummer::live::LiveGesture (DrummerLive.h): pinned section, at most 30 writes a second, the final state on release, one undo
// edit in that section's history. Nothing is written when the panel appears or a project loads: only a gesture writes.

#include "DrummerGroove.h"
#include "GrooveUndo.h"
#include "GrooveSlider.h"
#include "DrummerLive.h"
#include "DrummerNotices.h"
#include "DrummerPreview.h"
#include "DrummerWidgets.h"
#include "Library.h"
#include "PartRateBox.h"
#include "PluginProcessor.h"
#include "StylePicker.h"
#include "Theme.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace trado::drummerui
{

/** The dedicated Drummer workspace: contextual header strip (active kit badge, transport pill, notices/status, Keep summary),
    left column (style selector + tags/description, prominent XY pad, Fills, Lock protection, Reroll Groove), right column
    (3x3 Kit Pieces grid with toggle/lock/reroll/manner + compact Groove section), and bottom live pattern preview strip. */
class DrummerPanel : public juce::Component,
                     public juce::TooltipClient,
                     private juce::Timer
{
public:
    /** Every grid row: the rows `reroll` regenerates when the dice rolls the whole part. */
    static constexpr std::uint32_t kEveryRow = 0xffffffffu;

    DrummerPanel (TradoProcessor&, icons::Cache&);
    ~DrummerPanel() override;

    /** A gesture wrote cells (the grid/preview has to repaint). */
    std::function<void()> onPatternWritten;
    /** A gesture ended and may have recorded an undo edit (the undo buttons have to update). */
    std::function<void()> onGestureEnded;
    /** Legacy callback kept for editor compatibility. */
    std::function<void()> onAdvancedChanged;
    /** The notices or the keep text changed. */
    std::function<void()> onHeaderChanged;
    /** A gesture changed nothing, or less than it seems to promise: a short message for the status line. */
    std::function<void (const juce::String&)> onTransient;
    /** Switches back to the Sequencer view ("Edit N tracks in Sequencer ->"). */
    std::function<void()> onOpenSequencer;
    /** Opens the Groove overlay panel ("Groove..."). */
    std::function<void()> onOpenGroove;
    /** Changes the selected part's step length (with undo and extension, handled by the editor). */
    std::function<void (int newSteps)> onStepsChanged;
    /** Provides the Note Map / Kit menu and active kit name for the contextual header badge. */
    std::function<juce::PopupMenu()> buildKitMenu;
    std::function<juce::String()> currentNoteMapName;

    /** While a gesture is open the editor must not undo, redo or select another pattern from the UI. */
    bool isGestureOpen() const noexcept { return gesture.isOpen() || grooveGesture.isOpen(); }

    /** Ends an open gesture as if the mouse had been released (records it). */
    void finishGesture();

    /** Drops an open gesture without recording it (the host loaded a state: the history was cleared). */
    void cancelGesture();

    /** Re-reads the DrummerState and Pattern when changed behind the panel's back. Never writes cells. */
    void sync();

    /** Sets the hover help text (from StatusHelp) and transient feedback in the contextual status line. */
    void setHelp (const juce::String& text);
    void showTransient (const juce::String& text);
    juce::String getStatusText() const;

    /** Updates the contextual transport pill and live preview playhead from the audio/editor timer. */
    void setTransportStatus (bool playing, int playingSlot, int playingStep, int stepsPerBar, int numSteps);
    void setGrooveActive (bool active);

    /** Kept for DrummerState::advanced persistence compatibility. */
    bool isAdvancedOpen() const noexcept { return processorRef.getDrummerState().advanced; }

    /** The notices of DrummerNotices.h for the status line, most important first. */
    juce::StringArray noticeList (bool& warning) const;

    /** What the next gesture keeps and rewrites in the selected section: "Rewrites 12 · keeps SD, CH", and its tooltip. */
    juce::String keepText() const;
    juce::String keepTooltip() const;

    /** Gestures without a mouse (the snapshot tool and the tests of the view): each is one whole gesture, like a click. */
    bool chooseStyleById (const std::string& id);
    /** The previous (-1) or next (+1) style of the style window's filtered list, written into the part as Use style does (one undo
        step); the ends wrap round. The < > buttons and Cmd+Left / Cmd+Right (Drummer view) call it. False if there is none to go to. */
    bool stepStyle (int step);
    /** The expanded song bar's Style cell: the style window of the selected part, and a new seed for all its rows. */
    void chooseStyleFromBar() { openStylePicker(); }
    void rerollFromBar() { reroll (kEveryRow); }
    void setAdvanced (bool open);

#if TRADO_UI_SNAPSHOT
    void hoverPieceForSnapshot (int piece) { pieceHovered (piece); }
    StylePicker* openStylePickerForSnapshot() { openStylePicker(); return stylePicker.get(); }
    void closeStylePickerForSnapshot (bool keep) { closeStylePicker (keep); }
    void setPadForSnapshot (double x, double y);
    bool isPadManualForSnapshot() const noexcept { return pad.isManual(); }
    bool isPadEnabledForSnapshot() const noexcept { return pad.isEnabled(); }
    void togglePieceForSnapshot (int piece, bool on);
    void togglePieceLockForSnapshot (int piece) { togglePieceLock (piece); }
    void chooseFillsForSnapshot (int button);
    void rerollPieceForSnapshot (int piece);
    void rerollForSnapshot() { reroll (kEveryRow); }
    void setEntropyForSnapshot (std::uint64_t first) noexcept { snapshotEntropy = first; }
    void moveMannerForSnapshot (int piece, double manner);
    void setPlayingStepForSnapshot (int step);
    juce::Slider& getSwingForSnapshot() noexcept { return swingSlider; }
    juce::Slider& getHumanizeForSnapshot() noexcept { return humanizeSlider; }
    juce::Button& getApplyGrooveForSnapshot() noexcept { return applyButton; }
    juce::Button& getRepairForSnapshot() noexcept { return repairButton; }
    bool grooveFitsForSnapshot() const;
    PieceCardsGrid& getCardsForSnapshot() noexcept { return pieceCards; }
    FillsButtons& getFillsForSnapshot() noexcept { return fills; }
    juce::Button& getKitButtonForSnapshot() noexcept { return kitButton; }
    juce::Button& getEditSequencerButtonForSnapshot() noexcept { return editSequencerButton; }
#endif
    const style::Library& getLibrary() const noexcept { return library; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

private:
    class KitBadgeButton : public juce::Button
    {
    public:
        KitBadgeButton() : juce::Button ("Kit") {}
        void setKitName (const juce::String& name);
        void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;

    private:
        juce::String kitName { "General MIDI" };
    };

    class RerollActionButton : public juce::Button
    {
    public:
        explicit RerollActionButton (icons::Cache& c) : juce::Button ("Reroll"), icons (c) {}
        void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;

    private:
        icons::Cache& icons;
    };

    struct TransientTimer : private juce::Timer
    {
        std::function<void()> onTimeout;
        void trigger (int ms) { startTimer (ms); }
        void cancel() { stopTimer(); }
        void timerCallback() override { stopTimer(); if (onTimeout) onTimeout(); }
    };

    void timerCallback() override;

    drummer::DrummerState& state() noexcept { return processorRef.getDrummerState(); }
    int recipeSlot() const noexcept { return gesture.isOpen() ? gesture.slot() : processorRef.getPattern().getSelectedPattern(); }
    drummer::Recipe& recipe() noexcept { return state().recipe (recipeSlot()); }
    const drummer::Recipe& recipe() const noexcept { return processorRef.getDrummerState().recipe (recipeSlot()); }

    const style::Style* currentStyle() const;
    double now() const;

    void beginGesture();
    void beginPadGesture();
    drummer::Recipe startRecipe() const;
    void gestureChanged();
    void endGesture (std::uint32_t extraProtectedRows = 0);
    void oneShotGesture (std::uint32_t extraProtectedRows = 0);
    void applyStyleGroove (const style::Style&, bool preview);
    void applyStyleChosen (const style::LibraryEntry& entry);
    std::string copyToSong (const style::LibraryEntry& entry);
    void afterWrite (int written);

    std::vector<drummer::notices::PanelNotice> currentNotices() const;
    void refresh();
    void refreshGroove();
    void beginGrooveEdit();
    void endGrooveEdit (bool joinPrevious = false);
    void setGrooveValue (undo::GrooveField, int);
    void repairNotice();
    void layoutNotice();
    juce::Rectangle<int> noticeArea; // the header space left for the status line and its button
    undo::GrooveGesture grooveGesture;
    void syncStepsBox();
    void updatePreview();
    void updateLivePreview();
    void togglePieceLock (int piece);
    void rerollPiece (int piece);

    drummer::DrumPlan currentPlan() const;
    void reroll (std::uint32_t rows);
    juce::String silentHint (int piece);
    void say (const juce::String& message);
    void updateHeader();
    void pieceHovered (int piece);
    void openStylePicker();
    void closeStylePicker (bool keep);
    void previewStyle (const std::string& id);
    void refreshStyleButton();
    void reloadLibrary();
    void saveSongStyleToYours (const std::string& id);

    TradoProcessor& processorRef;
    icons::Cache& icons;
    const style::Library& library;
    drummer::live::LiveGesture gesture;
    std::uint32_t gestureProtectedRows = 0;
    drummer::DrummerState shown;
    int shownSection = -1, shownSteps = 0;
    bool refreshed = false;
    bool startedRecipe = false;

    // Contextual header strip.
    KitBadgeButton kitButton;
    juce::Rectangle<int> headerBar, transportPillArea, statusArea, keepArea;
    bool transportPlaying = false;
    int transportBar = 1, transportStep = 1, transportSteps = 16;
    int snapshotPlayingStep = -1;
    juce::String shownKitName, shownKeep, helpText, transientText;
    juce::StringArray shownNotices;
    juce::TextButton repairButton;
    bool noticeWarning = false;
    TransientTimer transientTimer;

    // Left column (Style + XY Pad + Fills + Lock protection + Reroll).
    juce::Rectangle<int> leftCard, rightCard, previewCard;
    juce::Rectangle<int> styleCaption, styleBadgeArea, styleInfoArea;
    juce::Rectangle<int> lockCardArea, seedMetaArea;
    StyleButton styleButton;
    StepArrowButton prevStyleButton { false }, nextStyleButton { true };
    std::unique_ptr<StylePicker> stylePicker;
    drummer::stylegroove::GrooveValues grooveSaved;
    drummer::DrummerState styleSaved;
    XYPad pad;
    FillsButtons fills;
    RerollActionButton diceButton { icons };
    int hoveredPiece = -1;
    std::string mannerFigure;
    std::array<juce::String, style::kNumPieces> silentHints;
    std::uint32_t silentHintsValid = 0;
    drummer::DrumPlan previewPlan;
    drummer::DrummerState previewState;

    // Cached manner notches so dragging XY or sliders stays fast.
    std::array<std::vector<double>, style::kNumPieces> cachedNotches;
    std::array<bool, style::kNumPieces> cachedRerollAvailable {};
    std::string notchesStyle;
    double notchesX = -1.0, notchesY = -1.0;
    std::uint64_t notchesSeed = 0;
    std::uint32_t notchesPieces = 0, notchesLocks = 0;
    int notchesSlot = -1, notchesSteps = 0;

    // Right column (3x3 Kit Pieces + compact Groove).
    juce::Rectangle<int> piecesHeaderArea, grooveHeaderArea, grooveDividerArea;
    juce::Rectangle<int> swingLabelArea, humanizeLabelArea, stepsLabelArea, rateLabelArea;
    PieceCardsGrid pieceCards;
    trado::ui::GrooveSlider swingSlider;
    trado::ui::GrooveSlider humanizeSlider;
    juce::ComboBox stepsBox;
    trado::ui::PartRateButtons rateBox;
    int swingSuggestion = 0;
    juce::TextButton applyButton { "Apply style groove" };
    juce::TextButton grooveMoreButton { "Groove..." };

    // Bottom live pattern preview strip.
    juce::Rectangle<int> previewHeaderArea;
    juce::String previewTitleText;
    LiveGroovePreview livePreview;
    juce::TextButton editSequencerButton;

#if TRADO_UI_SNAPSHOT
    std::uint64_t snapshotEntropy = 0;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrummerPanel)
};

} // namespace trado::drummerui
