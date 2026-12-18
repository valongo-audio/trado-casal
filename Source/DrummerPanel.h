#pragma once

// The Drummer view's panel. It takes the bottom
// Generate panel's place while the Drummer view is chosen; the grid stays above it, visible and editable. Message thread only.
//
// Every control edits the processor's DrummerState (saved with the project) and every gesture writes the plan live through
// trado::drummer::live::LiveGesture (DrummerLive.h): pinned section, at most 30 writes a second, the final state on release, one undo
// edit in that section's history. Nothing is written when the panel appears or a project loads: only a gesture writes.
//
// E4.5-E4.8 (decision 49): the header says which tracks the next gesture keeps (Drummer locks, DrummerLocks.h) and shows the notices.

#include "DrummerGroove.h"
#include "DrummerLive.h"
#include "DrummerNotices.h"
#include "DrummerPreview.h"
#include "DrummerWidgets.h"
#include "Library.h"
#include "PluginProcessor.h"
#include "StylePicker.h"
#include "Theme.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace trado::drummerui
{

/** The body of the Drummer panel, under BottomPanel's header. The header shows what noticeList() and keepText() say. */
class DrummerPanel : public juce::Component,
                     private juce::Timer
{
public:
    /** Every grid row: the rows `reroll` regenerates when the dice rolls the whole part. */
    static constexpr std::uint32_t kEveryRow = 0xffffffffu;

    DrummerPanel (TradoProcessor&, icons::Cache&);
    ~DrummerPanel() override;

    /** A gesture wrote cells (the grid has to repaint). */
    std::function<void()> onPatternWritten;
    /** A gesture ended and may have recorded an undo edit (the undo buttons have to update). */
    std::function<void()> onGestureEnded;
    /** The Advanced face was chosen or left, here or by a state load (the editor updates the header's switch). */
    std::function<void()> onAdvancedChanged;
    /** The notices or the keep text changed (the editor passes them to the header). */
    std::function<void()> onHeaderChanged;
    /** A gesture changed nothing, or less than it seems to promise: a short message for the header's status line. */
    std::function<void (const juce::String&)> onTransient;

    /** While a gesture is open the editor must not undo, redo or select another pattern from the UI. */
    bool isGestureOpen() const noexcept { return gesture.isOpen(); }

    /** Ends an open gesture as if the mouse had been released (records it). */
    void finishGesture();

    /** Drops an open gesture without recording it (the host loaded a state: the history was cleared). */
    void cancelGesture();

    /** Re-reads the DrummerState when it changed behind the panel's back (a state load) and the section letter. Never writes cells. */
    void sync();

    /** The face: Basic or Advanced (DrummerState::advanced, saved with the project). */
    bool isAdvancedOpen() const noexcept { return processorRef.getDrummerState().advanced; }

    /** The notices of DrummerNotices.h for the header's status line, most important first (style not available or none chosen, a
        length the Drummer cannot write, choke, track settings, silent pieces). `warning` is the first one's kind. Recomputed on the
        editor's timer (sync) and after every gesture, so each one goes away when its cause is corrected. */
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
    /** Chooses the Advanced or the Basic face as the header's switch does. */
    void setAdvanced (bool open);
#if TRADO_UI_SNAPSHOT
    /** Shades the pad as the mouse over `piece` does (-1 clears it). */
    void hoverPieceForSnapshot (int piece) { pieceHovered (piece); }
    /** Opens the style browser as the style button does; returns it (it lives over the whole editor). */
    StylePicker* openStylePickerForSnapshot() { openStylePicker(); return stylePicker.get(); }
    /** Closes the style browser as Done (`keep`) or Cancel / Esc do. */
    void closeStylePickerForSnapshot (bool keep) { closeStylePicker (keep); }
    /** Drags the pad to (x, y) and releases, as the mouse does: on a manual part this starts its recipe. */
    void setPadForSnapshot (double x, double y);
    /** Whether the pad shows a manual part (pad off with its hint) and can be dragged (used by the snapshot tool). */
    bool isPadManualForSnapshot() const noexcept { return pad.isManual(); }
    bool isPadEnabledForSnapshot() const noexcept { return pad.isEnabled(); }
    /** Switches a piece on or off as a click on it does (one gesture). */
    void togglePieceForSnapshot (int piece, bool on);
    /** Chooses a Fills button as a click does (0 = None .. 3 = Bar). */
    void chooseFillsForSnapshot (int button);
    /** The die of one piece on the Advanced face, as a click does. */
    void rerollPieceForSnapshot (int piece);
    /** The whole dice, as a click does. */
    void rerollForSnapshot() { reroll (kEveryRow); }
    /** Makes the dice's entropy a fixed sequence (first, first + 1, ...) instead of the clock, so the snapshot tool's results repeat from
        run to run. 0 = the clock again. */
    void setEntropyForSnapshot (std::uint64_t first) noexcept { snapshotEntropy = first; }
    /** Drags the way of `piece` to `manner` and releases, as the mouse does (one gesture). */
    void moveMannerForSnapshot (int piece, double manner);
#endif
    const style::Library& getLibrary() const noexcept { return library; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    drummer::DrummerState& state() noexcept { return processorRef.getDrummerState(); }

    /** The part whose recipe the panel shows and edits: the open gesture's part, otherwise the selected one. */
    int recipeSlot() const noexcept { return gesture.isOpen() ? gesture.slot() : processorRef.getPattern().getSelectedPattern(); }
    drummer::Recipe& recipe() noexcept { return state().recipe (recipeSlot()); }
    const drummer::Recipe& recipe() const noexcept { return processorRef.getDrummerState().recipe (recipeSlot()); }

    const style::Style* currentStyle() const;
    double now() const;

    // Gestures. Each one begins BEFORE it changes the recipe, so its undo edit gives the recipe back.
    void beginGesture();
    void beginPadGesture();             // the pad's: on a manual part, its recipe starts as a copy of startRecipe()
    drummer::Recipe startRecipe() const; // what a drag on a manual part copies (live::startRecipe; no style = nothing to copy)
    void gestureChanged();
    void endGesture (std::uint32_t extraProtectedRows = 0);
    void oneShotGesture (std::uint32_t extraProtectedRows = 0);
    void applyStyleChosen (const style::LibraryEntry& entry);
    std::string copyToSong (const style::LibraryEntry& entry); // the style goes into the song's own; returns the id it has there
    void afterWrite (int written);

    // Widgets <- state.
    std::vector<drummer::notices::PanelNotice> currentNotices() const;
    void refresh();
    void refreshGroove(); // Swing and the style's suggestion <- the Groove panel's values (they may change there)
    void updateManners(); // the ways' notches (Advanced face) <- the generator, sampled along each way
    void showFace();      // shows the widgets of the face DrummerState::advanced names
    void rerollPiece (int piece);

    // "Nothing happened" (E10.6 step 7): the generator's plans before and after a gesture, compared on the message thread.
    drummer::DrumPlan currentPlan() const;  // what the part would get now (no writing)
    void reroll (std::uint32_t rows);       // a new seed written into `rows` (all, or one piece's); says so if nothing moved
    juce::String silentHint (int piece);    // where a piece that is on but silent would sound, cached per state
    void say (const juce::String& message) { if (onTransient) onTransient (message); }
    void updateHeader(); // recomputes the header's texts (locks, notices) and tells the editor if they changed
    void pieceHovered (int piece);
    void updatePreview(); // the pieces' looks and the pad's notches <- what the generator would write now
    void openStylePicker();
    void closeStylePicker (bool keep);   // Done (keep the style chosen: one undo step) or Cancel (give back what there was)
    void previewStyle (const std::string& id); // the browser chose a style: write it into the part now, inside the open gesture
    void refreshStyleButton(); // the name, the < > buttons and the line under them
    void reloadLibrary();
    void saveSongStyleToYours (const std::string& id); // a style of the song copied to the user's folder

    TradoProcessor& processorRef;
    icons::Cache& icons;
    const style::Library& library; // owned by processorRef.getDrummerService()
    drummer::live::LiveGesture gesture;
    drummer::DrummerState shown; // the state the widgets show (to notice changes made elsewhere)
    int shownSection = -1, shownSteps = 0;
    bool refreshed = false;
    bool startedRecipe = false; // the open gesture gave a manual part its recipe (the status line says so when it ends)

    StyleButton styleButton;
    StepArrowButton prevStyleButton { false }, nextStyleButton { true };
    std::unique_ptr<StylePicker> stylePicker; // a child of the editor while the style browser is open
    drummer::stylegroove::GrooveValues grooveSaved; // the part's groove when the style window opened: previews start from it, Cancel gives it back
    drummer::DrummerState styleSaved;         // what the state was when it opened: Cancel gives it back
    juce::Rectangle<int> styleCaption, summaryArea, diceCaption;
    juce::Rectangle<int> seedCaption, seedArea, seedTextArea, wayCaption, grooveCaption, swingLabelArea, suggestionArea;
    juce::String suggestionText;
    juce::String shownKeep;
    juce::StringArray shownNotices;
    XYPad pad;
    PieceStrip pieces;
    FillsButtons fills;
    int hoveredPiece = -1;
    std::string mannerFigure; // the figure of the piece whose way is being dragged, at the start of the drag
    std::array<juce::String, style::kNumPieces> silentHints;
    std::uint32_t silentHintsValid = 0; // bit = piece: its hint is up to date
    drummer::DrumPlan previewPlan;      // the plan and state updatePreview last saw (to know when the hints go stale)
    drummer::DrummerState previewState;
#if TRADO_UI_SNAPSHOT
    std::uint64_t snapshotEntropy = 0;  // setEntropyForSnapshot: the dice's next entropy, counting up; 0 = the clock
#endif

    // Advanced face.
    MannerStrip manners;
    theme::IconButton seedDice { icons, IconId::dice };
    juce::Slider swingSlider; // the Groove panel's swing of the selected part, not undoable
    int swingSuggestion = 0;  // the style's suggestion (0 = none): a green mark on the slider
    juce::TextButton applyButton { "Apply style groove" };
    theme::IconButton diceButton { icons, IconId::dice };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrummerPanel)
};

} // namespace trado::drummerui
