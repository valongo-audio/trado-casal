#pragma once

#include "Activity.h"
#include "Clip.h"
#include "GridScroll.h"
#include "HelpSource.h"
#include "PluginProcessor.h"
#include "RangeOps.h"
#include "SubRows.h"
#include "Theme.h"
#include "ValueDraw.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

/** What the cells show and what dragging edits. In `condition` a click opens the list of step conditions. */
enum class EditMode { step, velocity, repeat, chance, condition };

/** The tracks x steps grid. Each visible row has a track strip (expand, icon, name, editable note, M / S) followed by the
    16 step cells of the selected page. The triangle of a track unfolds sub-rows under it (SPEC-v2 §3): each one shows one value
    of the track (Velocity, Chance, Note Repeat or the time offset in ms) for every step and edits it with the same gestures as a cell; a sub-row can be
    switched to a tall draw lane (SPEC-v2 §13). When the rows do not fit, the grid scrolls vertically (mouse wheel). Hidden tracks (a view setting only) take no row
    (except on the Tracks page, where the cells give way to the settings of every track). Clicking the strip selects the track,
    which Generate then works on; clicking the icon plays its test note. Each row has its own playhead because tracks
    can have their own rate, direction and rotation.
    Clicking a cell toggles it; dragging paints the value of the first cell. Everything writes straight to the
    Pattern atomics (the audio thread only reads them). */
class StepGrid : public juce::Component,
                 public juce::TooltipClient,
                 public HelpSource
{
public:
    StepGrid (TradoProcessor&, trado::icons::Cache&);

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override; // Tracks page: a dragged value back to its default
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

    /** The status line's help: the gestures of the cell, header or sub-row under the mouse in the current mode, or the value
        being dragged. */
    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

    /** Sub-rows of one track (view state only: it is not saved in the pattern; the editor keeps it in `editorMemory`). A track has
        at most one sub-row per value. `tall` makes it a draw lane instead of a compact row. */
    struct SubRowSpec { trado::draw::Param param; bool tall; };
    static constexpr int kMaxSubRows = trado::subrows::kMax;

    /** Replaces the sub-rows of `voice` (at most kMaxSubRows, no repeated parameter) and folds / unfolds the track. */
    void setSubRows (int voice, const std::vector<SubRowSpec>& specs, bool expanded);

#if TRADO_UI_SNAPSHOT
    /** Bounds of a main-row cell in the grid's coordinates (used by the snapshot tool). */
    int getScrollYForSnapshot() const { return scrollY; }
    void setScrollYForSnapshot (int y) { scrollY = y; clampScroll(); layoutRows(); }
    int getContentHeightForSnapshot() const { return contentHeight; }
    juce::Rectangle<int> cellRectForSnapshot (int voice, int column) const { return cellBounds (voice, column).toNearestInt(); }

    /** Bounds of a sub-row cell in the grid's coordinates (used by the snapshot tool to synthesise mouse gestures). */
    juce::Rectangle<int> subCellRectForSnapshot (int voice, int sub, int column) const { return subCellBounds (voice, sub, column).toNearestInt(); }
#endif

    /** Called once when a gesture that edits the pattern begins and once when it ends (also for a ramp, a paste or a range operation,
        in a pair). The editor groups what happens in between into a single undo step (F7). */
    std::function<void()> onEditBegin, onEditEnd;

    // --- Selection and editing commands  ------------------------------------------------------
    // The selection is a range of absolute steps; the commands act on it in the selected track. With no selection, copy, cut and
    // clear take the whole track. Every command that writes is one edit (onEditBegin / onEditEnd). The clipboard is the system's text.
    enum class RangeOp { rampUp, rampDown, flat, random, plus, minus, invert, reset }; // reset = the default value (what Alt+click does on one step)

    void selectRange (int stepA, int stepB); // any order; clipped to the pattern length
    void clearSelection();
    void selectAllSteps();
    bool hasSelection() const noexcept { return selected; }
    trado::range::Range getSelection() const noexcept { return selection; }
    std::function<void()> onSelectionChanged;

    void copySteps();
    void cutSteps();
    void pasteSteps();
    void duplicateSteps();
    void clearSteps();
    void toggleAccent (int voice, int step);
    void toggleFlam (int voice, int step);

    /** Step conditions: sets `code` on the steps of `range` of `voice` as one edit. */
    void setConditionOfRange (int voice, trado::range::Range range, int code);

    /** Opens the list of conditions for the step (or for the whole selection when the step is inside it). */
    void showConditionMenu (int voice, int step);

    /** Locks or unlocks the selected track for the generators. Not an undoable edit. */
    void toggleLockOfSelectedTrack();
    void toggleAccentOfSelection();
    void toggleFlamOfSelection();
    void toggleMuteOfSelectedTrack();
    void toggleSoloOfSelectedTrack();
    /** Range operation on the selection, on the value `param`. Does nothing without a selection. */
    void applyRangeOp (RangeOp, trado::draw::Param param);
    bool canPaste() const;

    /** The strip menu's commands on a whole track: copy its loop, paste the clipboard from step 1, empty it entirely. One undo step each. */
    void copyTrack (int voice);
    void pasteTrack (int voice);
    void clearTrack (int voice);
    int pasteStartStep() const; // where a paste goes: selection start, or first step of the visible page
    int getNumStepsForRuler() const { return processorRef.getPattern().getGridSteps(); } // the pattern length or the longest track

    /** Opens the editing menu (the same one as the right-click menu). `param` is the value the range operations act on, if any. */
    void showEditMenu (const juce::PopupMenu::Options&, std::optional<trado::draw::Param> param);

    /** The value the range operations act on when the menu comes from a button: the active value mode, if any. */
    std::optional<trado::draw::Param> activeParam() const noexcept;

    /** Chooses what the cells display and edit. */
    void setMode (EditMode);
    EditMode getMode() const noexcept { return mode; }

    /** The Tracks page (E10.6, layout C): instead of the step cells, every row shows its track's settings in columns aligned with it, and
        all 14 tracks have a row (the hidden ones dimmed). The strips stay; sub-rows and the step selection do not apply. View state only. */
    enum class TrackColumn { level, trackSteps, rate, direction, rotate, choke, noteLength, swing, offset, channel, lock, hide };
    static constexpr int kNumTrackColumns = 12;
    void setTracksPage (bool on);
    bool isTracksPage() const noexcept { return tracksPage; }

    /** Left and right of a column of the Tracks page, measured from the left of the cells area, for a cells area `width` px wide. */
    static juce::Range<float> trackColumnSpan (TrackColumn, float width);
    static const char* trackColumnTitle (TrackColumn);

    /** The list of a list column of the Tracks page (Rate, Choke, Note length) for `voice`, ticked at its value; choosing item `id` is
        applyTrackMenuChoice (one undoable edit). Public for the snapshot tool, which cannot click in a menu. */
    juce::PopupMenu buildTrackValueMenu (int voice, TrackColumn) const;
    void applyTrackMenuChoice (int voice, TrackColumn, int id);

    /** A short message for the status line, for a gesture that did nothing (hiding the last visible track). */
    std::function<void (const juce::String&)> onTransient;

#if TRADO_UI_SNAPSHOT
    /** Bounds of a value of the Tracks page in the grid's coordinates (used by the snapshot tool to synthesise mouse gestures). */
    juce::Rectangle<int> trackValueRectForSnapshot (int voice, TrackColumn c) const { return trackValueBounds (voice, c).toNearestInt(); }
#endif

    /** Moves the playhead frame of every row (or of one); repaints only when it changed. `step` is the absolute step (0..numSteps-1). */
    void setPlayingStep (int step);
    void setPlayingStep (int voice, int step);

    /** one timer tick of the per-track activity dots (reads the processor's counters, fades the dots); repaints only the strips that changed. */
    void tickActivity();

#if TRADO_UI_SNAPSHOT
    /** Lights a track's dot without a running processor (used by the snapshot tool). */
    void setActivityForSnapshot (int voice, float level);
#endif

    /** The selected track gets a highlighted strip. `onVoiceSelected` fires when the user clicks a strip. */
    void setSelectedVoice (int voice);
    int getSelectedVoice() const noexcept { return selectedVoice; }
    std::function<void (int)> onVoiceSelected;

    /** Right click on a row's strip: the editor shows the row menu (rename, icon, piece, insert, delete). A click on the "Add row" strip at the
        end of the list adds a row there. */
    std::function<void (int voice)> onRowMenu;
    std::function<void()> onAddRow;

    /** Shows page `page` (16 steps each). Out-of-range pages are clamped to the pattern length; cancels a gesture in progress. */
    void setPage (int page);
    int getPage() const noexcept { return page; }

    /** Refreshes note / mute / solo widgets and the set of visible rows from the Pattern (e.g. after the host loaded a state). */
    void syncFromPattern();
    void rowsChanged(); // the rows themselves changed (a note map, undoing one): forget what is kept by row place and rebuild

    /** Drummer view: each row header shows the Drummer lock of the selected section between the name and the note, and a
        click on it toggles the lock (not an undoable edit). Off in the Sequencer view, where the header is as before. */
    void setDrummerLocks (bool on);
    std::function<void()> onDrummerLockChanged;

    static constexpr float kPixelsPerRepeat = 14.0f; // vertical drag distance per Note Repeat division
    static constexpr int kVisibleSteps = 16; // columns on screen = one page
    static constexpr int kMinMainRowHeight = 22; // a row never gets thinner: with more rows than fit, the list scrolls
    static constexpr int kAddRowHeight = 18;     // the "Add row" strip at the end of the list (while there is room for one more row)
    static constexpr int kSubRowHeight = 28;  // compact sub-row
    static constexpr int kLaneHeight = 100;   // draw lane

    // Track strip layout (px), left to right. The widths decide the minimum useful window width.
    static constexpr int kPad = 4;
    static constexpr int kGap = 3;
    static constexpr int kExpandWidth = 16;
    static constexpr int kIconWidth = 24;
    static constexpr int kNameWidth = 124; // room for "Snare Rim Shot" or "Floor Tom 2", and, above the strips, for the preset's name beside the wordmark
    static constexpr int kNoteWidth = 44;
    static constexpr int kButtonWidth = 22;
    static constexpr int kLockWidth = 14; // Drummer view: the lock takes this much of the note field
    static constexpr int kHeaderWidth = kPad + kExpandWidth + kIconWidth + kNameWidth + kNoteWidth + 2 * kButtonWidth + kPad + 6 * kGap;

private:
    using Param = trado::draw::Param;

    /** `column` is 0..15 within the visible page; every other `step` below is absolute (page * 16 + column). */
    juce::Rectangle<float> cellBounds (int voice, int column) const;
    juce::Rectangle<int> rowBounds (int voice) const; // main row, in view coordinates (scrolled); empty for a hidden track
    juce::Rectangle<int> subBounds (int voice, int sub) const;
    juce::Rectangle<float> subCellBounds (int voice, int sub, int column) const;

    /** Which row is under y: the track (or -1) and, if it is one of its sub-rows, the index (-1 = the main row). */
    struct RowHit { int voice = -1, sub = -1; };
    RowHit rowAtY (int y) const;
    int voiceAtY (int y) const; // track of the row (main or sub) at y, or -1

    void layoutRows(); // computes the row geometry and places the widgets of the visible rows
    void updateVisibleRows(); // reads the hidden flags; true layout changes call layoutRows()
    juce::Rectangle<int> iconBounds (int voice) const; // clicking it plays the track's test note
    int iconAt (juce::Point<int> p) const; // voice whose icon is under p, or -1
    juce::Rectangle<int> lockBounds (int voice) const; // Drummer view: the lock between the name and the note
    int lockAt (juce::Point<int> p) const; // voice whose Drummer lock is under p (Drummer view only), or -1
    bool stepAtX (int x, int& step) const; // absolute step of the column under x
    bool cellAt (juce::Point<int> p, int& voice, int& step) const; // main rows only
    void paintCell (juce::Point<int> p);
    void commitNote (int voice);

    // Sub-rows.
    void toggleExpanded (int voice);
    void addSubRow (int voice);
    void removeSubRow (int voice, int sub);
    void showSubRowMenu (int voice, int sub);
    void saveView (int voice) const;
    void loadViews();
    void clampScroll();
    void revealTrack (int voice);
    bool subHeaderMouseDown (const juce::MouseEvent&, int voice, int sub);
    void paintSubRow (juce::Graphics&, int voice, int sub, bool audible, juce::Colour colour) const;

    // Tracks page.
    juce::Rectangle<float> trackValueBounds (int voice, TrackColumn) const; // the drawn value box of a column, in view coordinates
    std::optional<TrackColumn> trackColumnAt (int x) const;                // drawn column under x, if any
    void paintTrackRow (juce::Graphics&, int voice, juce::Colour colour) const;
    juce::String trackValueText (int voice, TrackColumn) const;
    bool isTrackValueDefault (int voice, TrackColumn) const;
    void mouseDownTrackValue (const juce::MouseEvent&, int voice, TrackColumn);
    void mouseDragTrackValue (const juce::MouseEvent&);
    void setTrackValueToDefault (int voice, TrackColumn);
    static bool hasTrackDefault (TrackColumn) noexcept; // the columns the double click and "Reset value" put back to default
    void showTrackResetMenu (int voice, TrackColumn);
    void showTrackValueMenu (int voice, TrackColumn);
    juce::String trackHelp (juce::Point<int>, bool dragging) const;
    juce::String trackTooltip (TrackColumn) const;
    juce::String chokeHint (int voice) const; // "cuts OH", "alone in its group" or "cuts nobody"

    /** A hash of everything paint() reads from the Pattern for the rows and page on screen: the editor's timer calls syncFromPattern()
        30 times a second, and it repaints only when this changes (view state such as the page or the mode repaints where it is set). */
    std::uint64_t patternPaintKey() const;
    void repaintStep (int voice, int step); // the cell of an absolute step, when it is on the visible page

    /** fades a cell from the track's length on (it does not sound) and marks where the loop ends. `slot` is the full column cell, `cell` the drawn one. */
    void paintBeyondLength (juce::Graphics&, juce::Rectangle<float> slot, juce::Rectangle<float> cell, juce::Colour colour, int step, int length, float corner) const;

    using SubRow = trado::subrows::Entry;
    using VoiceView = trado::subrows::View;

    /** Row geometry in content coordinates (before scrolling): the main row, then its sub-rows if unfolded. */
    struct RowLayout
    {
        int top = 0, mainHeight = 0, bottom = 0;
        std::array<int, kMaxSubRows> subTop {}, subHeight {};
    };

    struct Row
    {
        explicit Row (trado::icons::Cache& c) : expand (c, trado::IconId::expand) {}

        juce::Label note;
        juce::TextButton mute { "M" };
        juce::TextButton solo { "S" };
        trado::theme::IconButton expand; // unfolds the sub-rows
    };

    /** The value a mode edits (only meaningful in a value mode). */
    Param modeParam() const noexcept;
    bool isValueMode() const noexcept;
    int valueOf (Param, int voice, int step) const;
    void setValue (Param, int voice, int step, int value);
    void markByHand (int voice, int step); // a hit the user made or edited is locked; one they erased is free again

    /** One mouse gesture in a value mode or in a sub-row. A press on a cell is "undecided" until the pointer moves a few
        pixels: mostly horizontal paints / erases steps, mostly vertical edits the value. */
    struct Gesture
    {
        enum class Kind { none, undecided, paint, value, draw, setting }; // setting: a vertical drag on a value of the Tracks page

        Kind kind = Kind::none;
        int voice = -1, step = -1;
        int sub = -1;                 // -1 = a cell of the main row, otherwise the sub-row it was pressed on
        Param param = Param::velocity;
        juce::Point<int> start, last;
        float remainder = 0.0f;       // sub-unit value carried between drag events (fine adjust)
        bool toggleOffOnRelease = false; // a plain click on an "on" step switches it off
        int rampFrom = -1;            // Shift+click: on release without dragging, ramp from this step (the anchor) to `step`
        int lastStep = -1;            // draw lane: the last step written and the raw value there (so a jump leaves no gap)
        float lastRaw = 0.0f;
        TrackColumn column = TrackColumn::level; // the value a `setting` drag changes
        bool dragged = false;         // a `setting` press that moved 3 px or more: a drag, not a click (a click opens the column's menu)
    };

    void mouseDownValue (const juce::MouseEvent&, int voice, int step, int sub, Param);
    void mouseDownLane (const juce::MouseEvent&, int voice, int step, int sub, Param);
    void mouseDragLane (const juce::MouseEvent&);
    /** Two-point ramp: straight line between the values the two steps already have. One edit. */
    void applyRamp (int voice, Param, int fromStep, int toStep);
    bool rampAnchorFor (int voice, Param, int step) const noexcept; // is there a start point on this track / value, on another step?
    void mouseDragValue (const juce::MouseEvent&);
    void paintValueTip (juce::Graphics&) const;
    bool rangeForCommand (trado::range::Range& out) const; // the selection, or the whole track when there is none
    void notifySelection();
    void clampSelection();
    void beginEdit();   // onEditBegin, once per gesture
    void endEdit();     // onEditEnd, if one is open
    void cancelGesture(); // ends the edit and forgets the gesture in progress
    int menuTicket = 0;   // a click on a Tracks value opens its menu after the double-click time; any later press or double-click cancels it

    TradoProcessor& processorRef;
    trado::icons::Cache& icons;
    std::vector<std::unique_ptr<Row>> rows;
    std::array<int, trado::kMaxRows> playingStep; // absolute step per row, -1 = none
    trado::ActivityMeter activity;                  // per-track flash level
    std::array<int, trado::kMaxRows> rowOf;       // visible row index of each voice, -1 = hidden
    std::array<int, trado::kMaxRows> visibleVoices {};
    std::array<std::uint32_t, trado::kMaxRows> expandColours {}; // what each unfold arrow is painted with now
    std::uint64_t shownPaintKey = 0;
    std::array<VoiceView, trado::kMaxRows> views;
    std::array<RowLayout, trado::kMaxRows> layout;
    int contentHeight = 0, scrollY = 0, addRowTop = -1; // addRowTop: content y of the "Add row" strip, or -1 when it is not shown
    juce::Rectangle<int> addRowBounds() const;
    trado::gridscroll::WheelAccumulator wheelAccumulator;
    /** The last step clicked in a value mode or sub-row: the start point of a Shift+click ramp. Forgotten on a mode change. */
    struct Anchor { int voice = -1, step = -1; Param param = Param::velocity; };
    Anchor anchor;
    bool selected = false;
    trado::range::Range selection;
    std::uint32_t randomSeed = 0;
    bool editOpen = false;     // between onEditBegin and onEditEnd
    bool stepPainting = false; // a press on a cell in Step mode is painting
    int numVisible = trado::kMaxRows;
    int selectedVoice = 0;
    int page = 0;
    bool paintValue = false;
    bool drummerLocks = false; // Drummer view: lock column in the row headers
    bool tracksPage = false;
    EditMode mode = EditMode::step;
    Gesture gesture;
};
