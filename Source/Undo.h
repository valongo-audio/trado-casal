#pragma once

// Undo / redo as pure data: an edit is the list of values a gesture really changed, found by comparing a snapshot
// taken when the gesture began with the pattern when it ended. No JUCE; message thread only (it allocates).
// Covers the cells (all bits, reserved ones included) and the per-track note, rotation, rate, direction, choke group, note length, level, length, swing, MIDI channel  and time offset (E33; the step offset is in the cell bits). It does not cover
// mute / solo, visibility or the pattern length. Explicit part groove writes use Kind::partGroove, not snapshot differences. A change of the ROWS themselves (applying a note map: which rows exist, their
// names, icons, roles, ids, and every part's cells with them, D70) is one Change of kind `rows` that holds the whole layout before and after.
// Cells belong to one pattern slot; the per-track settings are shared by every part. capture / diff / apply take the slot explicitly; the
// overloads without one use the slot selected at the moment of the call (the behaviour before SPEC-v3 §3.4). A gesture that must stay in the
// section it started in (the Drummer, decision 48) uses SectionGesture, which pins the slot at begin(). A Drummer gesture also records the
// recipe of its part when it changed (Kind::recipe, D81): undoing it gives the part its cells AND its recipe back.

#include "Pattern.h"
#include "GrooveFields.h"
#include "Rows.h"
#include "UndoHistory.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace trado::undo
{

enum class Kind : std::uint8_t
{
    cell, note, rotation, rate, direction, choke, noteLength, level, trackLength, swing, offset, channel, rows, rowInfo, recipe,
    ccValue, ccEnabled, ccNumber, ccChannel, ccMode, ccLength, partGroove
};

/** The layout of the rows before and after a change of rows (Rows.h): undoing restores the first, redoing the second. */
struct RowsChange
{
    rows::Layout before, after;
};

/** The name, icon and pieces of a row: what renaming a row, changing its icon or giving it a piece changes (a piece taken from another row changes
    that row too, so an edit lists every row it touched). */
struct RowInfo
{
    int row = 0;
    std::string name;
    IconId icon = IconId::tomLow;
    style::RoleList roles;

    bool operator== (const RowInfo& o) const noexcept { return row == o.row && name == o.name && icon == o.icon && roles == o.roles; }
};

struct RowInfoChange
{
    std::vector<RowInfo> before, after;
};

/** The Drummer recipe of the edit's part before and after a gesture. */
struct RecipeChange
{
    drummer::Recipe before, after;
};

/** One value that changed. `step` is only used by cells. Track rates and offsets are stored as the int's bit pattern (-1 = follow the pattern for a rate; an offset in ms is signed). */
struct Change
{
    Kind kind;
    int voice;
    int step;
    std::uint32_t before, after;
    std::shared_ptr<const RowsChange> rowsChange {};       // kind rows only
    std::shared_ptr<const RowInfoChange> rowInfoChange {}; // kind rowInfo only
    std::shared_ptr<const RecipeChange> recipeChange {};   // kind recipe only
};

using Edit = std::vector<Change>;

/** Everything an edit can change, copied (about 4.2 KB: cheap enough to take once per gesture). */
struct Snapshot
{
    std::array<std::uint32_t, static_cast<std::size_t> (kMaxRows* kMaxSteps)> cells {};
    std::array<int, static_cast<std::size_t> (kMaxRows)> notes {}, rotations {}, rates {}, directions {}, chokes {}, noteLengths {}, levels {}, trackLengths {}, swings {}, offsets {}, channels {};
    std::array<std::uint8_t, static_cast<std::size_t> (cc::kNumLanes * kMaxSteps)> ccValues {};
    std::array<bool, static_cast<std::size_t> (cc::kNumLanes)> ccEnabled {};
    std::array<int, static_cast<std::size_t> (cc::kNumLanes)> ccNumber {}, ccChannel {}, ccMode {}, ccLength {};
};

/** Copies the cells of pattern `slot`, CC lanes of `slot`, and the per-track / global CC settings. An invalid slot reads as empty cells. */
inline void capture (const Pattern& pattern, int slot, Snapshot& out)
{
    for (int v = 0; v < kMaxRows; ++v)
    {
        const auto i = static_cast<std::size_t> (v);

        for (int s = 0; s < kMaxSteps; ++s)
            out.cells[static_cast<std::size_t> (v * kMaxSteps + s)] = pattern.getRawAt (slot, v, s);

        out.notes[i] = pattern.getNote (v);
        out.rotations[i] = pattern.getRotation (v);
        out.rates[i] = pattern.getTrackRate (v);
        out.directions[i] = pattern.getDirection (v);
        out.chokes[i] = pattern.getChoke (v);
        out.noteLengths[i] = pattern.getTrackNoteLength (v);
        out.levels[i] = pattern.getLevel (v);
        out.trackLengths[i] = pattern.getTrackLength (v);
        out.swings[i] = pattern.getTrackSwing (v);
        out.offsets[i] = pattern.getTrackOffset (v);
        out.channels[i] = pattern.getTrackChannel (v);
    }

    for (int lane = 0; lane < cc::kNumLanes; ++lane)
    {
        const auto i = static_cast<std::size_t> (lane);
        out.ccEnabled[i] = pattern.getCcEnabled (lane);
        out.ccNumber[i] = pattern.getCcNumber (lane);
        out.ccChannel[i] = pattern.getCcChannel (lane);
        out.ccMode[i] = static_cast<int> (pattern.getCcMode (lane));
        out.ccLength[i] = pattern.getCcLength (lane);

        for (int s = 0; s < kMaxSteps; ++s)
            out.ccValues[static_cast<std::size_t> (lane * kMaxSteps + s)] = static_cast<std::uint8_t> (pattern.getCcValueAt (slot, lane, s));
    }
}

/** capture() of the pattern selected now. */
inline void capture (const Pattern& pattern, Snapshot& out) { capture (pattern, pattern.getSelectedPattern(), out); }

/** The changes needed to go from `before` (a capture of `slot`) to pattern `slot` as it is now (empty when nothing changed). */
inline Edit diff (const Snapshot& before, const Pattern& now, int slot)
{
    Edit edit;

    auto scalar = [&] (Kind kind, int voice, int was, int is)
    {
        if (was != is)
            edit.push_back ({ kind, voice, 0, static_cast<std::uint32_t> (was), static_cast<std::uint32_t> (is) });
    };

    for (int v = 0; v < kMaxRows; ++v)
    {
        const auto i = static_cast<std::size_t> (v);

        for (int s = 0; s < kMaxSteps; ++s)
        {
            const auto was = before.cells[static_cast<std::size_t> (v * kMaxSteps + s)];
            const auto is = now.getRawAt (slot, v, s);

            if (was != is)
                edit.push_back ({ Kind::cell, v, s, was, is });
        }

        scalar (Kind::note, v, before.notes[i], now.getNote (v));
        scalar (Kind::rotation, v, before.rotations[i], now.getRotation (v));
        scalar (Kind::rate, v, before.rates[i], now.getTrackRate (v));
        scalar (Kind::direction, v, before.directions[i], now.getDirection (v));
        scalar (Kind::choke, v, before.chokes[i], now.getChoke (v));
        scalar (Kind::noteLength, v, before.noteLengths[i], now.getTrackNoteLength (v));
        scalar (Kind::level, v, before.levels[i], now.getLevel (v));
        scalar (Kind::trackLength, v, before.trackLengths[i], now.getTrackLength (v));
        scalar (Kind::swing, v, before.swings[i], now.getTrackSwing (v));
        scalar (Kind::offset, v, before.offsets[i], now.getTrackOffset (v));
        scalar (Kind::channel, v, before.channels[i], now.getTrackChannel (v));
    }

    for (int lane = 0; lane < cc::kNumLanes; ++lane)
    {
        const auto i = static_cast<std::size_t> (lane);
        scalar (Kind::ccEnabled, lane, before.ccEnabled[i] ? 1 : 0, now.getCcEnabled (lane) ? 1 : 0);
        scalar (Kind::ccNumber, lane, before.ccNumber[i], now.getCcNumber (lane));
        scalar (Kind::ccChannel, lane, before.ccChannel[i], now.getCcChannel (lane));
        scalar (Kind::ccMode, lane, before.ccMode[i], static_cast<int> (now.getCcMode (lane)));
        scalar (Kind::ccLength, lane, before.ccLength[i], now.getCcLength (lane));

        for (int s = 0; s < kMaxSteps; ++s)
        {
            const auto was = static_cast<std::uint32_t> (before.ccValues[static_cast<std::size_t> (lane * kMaxSteps + s)]);
            const auto is = static_cast<std::uint32_t> (now.getCcValueAt (slot, lane, s));

            if (was != is)
                edit.push_back ({ Kind::ccValue, lane, s, was, is });
        }
    }

    return edit;
}

/** diff() against the pattern selected now. */
inline Edit diff (const Snapshot& before, const Pattern& now) { return diff (before, now, now.getSelectedPattern()); }

/** The rows whose cells an edit changes (bit r = row r); track settings do not count. */
inline std::uint32_t cellRows (const Edit& edit) noexcept
{
    std::uint32_t rows = 0;

    for (const auto& c : edit)
        if (c.kind == Kind::cell && c.voice >= 0 && c.voice < kMaxRows)
            rows |= 1u << c.voice;

    return rows;
}

/** An edit that changes the rows themselves: `before` and `after` are captures (rows::capture) taken around the change. */
inline Edit rowsEdit (rows::Layout before, rows::Layout after)
{
    Edit edit;
    edit.push_back ({ Kind::rows, 0, 0, 0, 0, std::make_shared<const RowsChange> (RowsChange { std::move (before), std::move (after) }) });
    return edit;
}

/** An edit of the names, icons and pieces of some rows. */
inline Edit rowInfoEdit (std::vector<RowInfo> before, std::vector<RowInfo> after)
{
    Edit edit;
    edit.push_back ({ Kind::rowInfo, 0, 0, 0, 0, nullptr, std::make_shared<const RowInfoChange> (RowInfoChange { std::move (before), std::move (after) }) });
    return edit;
}

/** The change of the recipe of the edit's part, from `before` to `after`. */
inline Change recipeEdit (drummer::Recipe before, drummer::Recipe after)
{
    return { Kind::recipe, 0, 0, 0, 0, nullptr, nullptr, std::make_shared<const RecipeChange> (RecipeChange { std::move (before), std::move (after) }) };
}

/** The name, icon and pieces of row `row` as the pattern has them. */
inline RowInfo rowInfoOf (const Pattern& pattern, int row)
{
    return { row, pattern.getRowName (row), pattern.getRowIcon (row), pattern.getRoles (row) };
}

/** Writes `infos` to the pattern: the pieces first all taken away, then given, so a piece moving from one row to another never clashes. */
inline void applyRowInfos (Pattern& pattern, const std::vector<RowInfo>& infos)
{
    for (const auto& i : infos)
        pattern.setRole (i.row, Pattern::kNoRole);

    for (const auto& i : infos)
    {
        pattern.setRowName (i.row, i.name);
        pattern.setRowIcon (i.row, i.icon);
        pattern.setRoles (i.row, i.roles);
    }
}

/** Does the edit change which rows exist? Such an edit makes every other part's history meaningless (they name rows by place). */
inline bool changesRows (const Edit& edit) noexcept
{
    return std::any_of (edit.begin(), edit.end(), [] (const Change& c) { return c.kind == Kind::rows; });
}

/** Writes the old values (`undo` true) or the new ones back: cells into pattern `slot` (ignored if the slot is invalid), track settings into
    the shared ones. Plain atomic stores: the audio thread only reads. A change of rows restores the whole layout (and the Drummer locks when
    `drummerState` is given); a change of recipe restores the recipe of part `slot` (only when `drummerState` is given). */
inline void apply (Pattern& pattern, int slot, const Edit& edit, bool undo, drummer::DrummerState* drummerState = nullptr)
{
    for (const auto& c : edit)
    {
        const auto value = undo ? c.before : c.after;

        switch (c.kind)
        {
            case Kind::partGroove: writeGroove (pattern, slot, static_cast<GrooveField> (c.voice), static_cast<int> (value)); break;
            case Kind::cell:      pattern.setRawAt (slot, c.voice, c.step, value); break;
            case Kind::note:      pattern.setNote (c.voice, static_cast<int> (value)); break;
            case Kind::rotation:  pattern.setRotation (c.voice, static_cast<int> (value)); break;
            case Kind::rate:      pattern.setTrackRate (c.voice, static_cast<int> (value)); break;
            case Kind::direction: pattern.setDirection (c.voice, static_cast<int> (value)); break;
            case Kind::choke:     pattern.setChoke (c.voice, static_cast<int> (value)); break;
            case Kind::noteLength: pattern.setTrackNoteLength (c.voice, static_cast<int> (value)); break;
            case Kind::level:     pattern.setLevel (c.voice, static_cast<int> (value)); break;
            case Kind::trackLength: pattern.setTrackLength (c.voice, static_cast<int> (value)); break;
            case Kind::swing:     pattern.setTrackSwing (c.voice, static_cast<int> (value)); break;
            case Kind::offset:    pattern.setTrackOffset (c.voice, static_cast<int> (value)); break;
            case Kind::channel:   pattern.setTrackChannel (c.voice, static_cast<int> (value)); break;
            case Kind::rows:
                if (c.rowsChange != nullptr)
                    rows::restore (pattern, undo ? c.rowsChange->before : c.rowsChange->after, drummerState);
                break;

            case Kind::rowInfo:
                if (c.rowInfoChange != nullptr)
                    applyRowInfos (pattern, undo ? c.rowInfoChange->before : c.rowInfoChange->after);
                break;

            case Kind::recipe:
                if (c.recipeChange != nullptr && drummerState != nullptr && isValidPatternSlot (slot))
                    drummerState->recipe (slot) = undo ? c.recipeChange->before : c.recipeChange->after;
                break;

            case Kind::ccValue:   pattern.setCcValueAt (slot, c.voice, c.step, static_cast<int> (value)); break;
            case Kind::ccEnabled: pattern.setCcEnabled (c.voice, value != 0); break;
            case Kind::ccNumber:  pattern.setCcNumber (c.voice, static_cast<int> (value)); break;
            case Kind::ccChannel: pattern.setCcChannel (c.voice, static_cast<int> (value)); break;
            case Kind::ccMode:    pattern.setCcMode (c.voice, static_cast<cc::Mode> (value)); break;
            case Kind::ccLength:  pattern.setCcLength (c.voice, static_cast<int> (value)); break;
        }
    }
}

/** apply() to the pattern selected now. */
inline void apply (Pattern& pattern, const Edit& edit, bool undo, drummer::DrummerState* drummerState = nullptr)
{
    apply (pattern, pattern.getSelectedPattern(), edit, undo, drummerState);
}

/** Linear history with a cursor (the generic part lives in common/UndoHistory.h, shared with Casal): the edit is the list of Changes of a gesture. */
using UndoStack = ::undohistory::History<Edit>;

/** One history per pattern slot (decision 40): the same type as TradoProcessor::EditorMemory::undoStacks. */
using SectionStacks = std::array<UndoStack, static_cast<std::size_t> (kNumPatterns)>;

/** Whether the undo history must be cleared because the host loaded a state: true when `stateLoads` (bumped by every
    setStateInformation call, any thread) differs from `clearedAt` (its value when the history was last emptied). Pure so the
    decision can be tested without an editor; the caller is expected to clear the stacks and then set `clearedAt = stateLoads`.
    Catches a load that happened while the editor window was closed, since nothing else resets `clearedAt` in that case. */
inline bool historyStale (unsigned stateLoads, unsigned clearedAt) noexcept { return stateLoads != clearedAt; }

/** Empties the history of every part but `slot`: after the rows changed they name rows that are not there any more. */
inline void clearOtherSections (SectionStacks& stacks, int slot) noexcept
{
    for (int s = 0; s < kNumPatterns; ++s)
        if (s != slot)
            stacks[static_cast<std::size_t> (s)].clear();
}

/** Undoes the last edit of section `slot` in that slot, whichever pattern is selected. False if there is nothing to undo or the slot is invalid. */
inline bool undoSection (Pattern& pattern, SectionStacks& stacks, int slot, drummer::DrummerState* drummerState = nullptr)
{
    if (! isValidPatternSlot (slot))
        return false;

    const auto* edit = stacks[static_cast<std::size_t> (slot)].undo();

    if (edit != nullptr)
    {
        apply (pattern, slot, *edit, true, drummerState);

        if (changesRows (*edit))
            clearOtherSections (stacks, slot);
    }

    return edit != nullptr;
}

/** Redoes the next edit of section `slot` in that slot. False if there is nothing to redo or the slot is invalid. */
inline bool redoSection (Pattern& pattern, SectionStacks& stacks, int slot, drummer::DrummerState* drummerState = nullptr)
{
    if (! isValidPatternSlot (slot))
        return false;

    const auto* edit = stacks[static_cast<std::size_t> (slot)].redo();

    if (edit != nullptr)
    {
        apply (pattern, slot, *edit, false, drummerState);

        if (changesRows (*edit))
            clearOtherSections (stacks, slot);
    }

    return edit != nullptr;
}

/** A gesture pinned to the section (pattern slot) it started in: if the selected pattern changes while it lasts
    (MIDI input, D43), the gesture keeps its slot, and end() records the edit of THAT slot in THAT slot's history. The writer is expected to
    write with setRawAt (slot (), ...). Message thread only (end() allocates). */
class SectionGesture
{
public:
    /** Starts a gesture in `slot` (an invalid slot leaves no gesture open). A gesture already open is dropped without recording. With
        `drummerState`, the recipe of that part is remembered too, and end() records it when it changed (a Drummer gesture, D81). */
    void begin (const Pattern& pattern, int slot, const drummer::DrummerState* drummerState = nullptr)
    {
        section = isValidPatternSlot (slot) ? slot : -1;
        explicitGroove.clear();
        tracksRecipe = section >= 0 && drummerState != nullptr;

        if (section >= 0)
            capture (pattern, section, before);

        if (tracksRecipe)
            recipeBefore = drummerState->recipe (section);
    }

    /** A style gesture may write groove as well as cells. Record only those explicit writes, never automation. */
    void setGroove (Pattern& pattern, GrooveField field, int value)
    {
        if (! isOpen()) return;
        const int was = grooveValue (pattern.getGrooveAt (section), field);
        if (was == value || ! writeGroove (pattern, section, field, value)) return;
        const auto found = std::find_if (explicitGroove.begin(), explicitGroove.end(), [=] (const Change& c) { return c.voice == static_cast<int> (field); });
        if (found != explicitGroove.end()) found->after = static_cast<std::uint32_t> (value);
        else explicitGroove.push_back ({ Kind::partGroove, static_cast<int> (field), 0,
                                        static_cast<std::uint32_t> (was), static_cast<std::uint32_t> (value) });
    }

    /** Starts a gesture in the pattern selected now. */
    void begin (const Pattern& pattern) { begin (pattern, pattern.getSelectedPattern()); }

    bool isOpen() const noexcept { return section >= 0; }

    /** The pinned slot, or -1 when no gesture is open. */
    int slot() const noexcept { return section; }

    /** Ends the gesture: pushes the changes of the pinned slot onto that slot's history. Returns true if an edit was recorded (false if nothing
        changed or no gesture was open). */
    bool end (const Pattern& pattern, SectionStacks& stacks)
    {
        std::uint32_t ignored = 0;
        return end (pattern, stacks, ignored);
    }

    /** end(), also telling which rows' cells the gesture changed (cellRows of the edit; 0 when nothing changed). The Drummer view uses it
        to lock the rows edited by hand (SPEC-v3 §3.5). */
    bool end (const Pattern& pattern, SectionStacks& stacks, std::uint32_t& editedRows, const drummer::DrummerState* drummerState = nullptr)
    {
        editedRows = 0;

        if (section < 0)
            return false;

        const int s = section;
        section = -1;
        auto edit = diff (before, pattern, s);
        editedRows = cellRows (edit);
        for (const auto& change : explicitGroove)
            if (change.before != change.after) edit.push_back (change);
        explicitGroove.clear();

        // A Drummer gesture: the recipe of the part as it was at begin() and as it is now, when they differ.
        if (tracksRecipe && drummerState != nullptr && drummerState->recipe (s) != recipeBefore)
            edit.push_back (recipeEdit (recipeBefore, drummerState->recipe (s)));

        return stacks[static_cast<std::size_t> (s)].push (std::move (edit));
    }

    /** Drops the gesture without recording it. */
    void cancel() noexcept { section = -1; explicitGroove.clear(); }

private:
    int section = -1;
    Snapshot before;
    Edit explicitGroove;
    bool tracksRecipe = false;
    drummer::Recipe recipeBefore; // the part's recipe at begin(), when the gesture tracks it
};

} // namespace trado::undo
