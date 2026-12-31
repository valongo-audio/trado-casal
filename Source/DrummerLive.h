#pragma once

// Drummer live writing. No JUCE; message thread only (it allocates: plans, notices,
// the undo edit). The panel (DrummerPanel.h) turns the mouse into calls to these functions; everything that decides what is written,
// when and into which section lives here so it can be tested without a window.
//
// - The panel's state is the processor's DrummerState: a gesture changes the recipe of its part first and then asks for a write.
// - A gesture (dragging the pad, a wheel or the manner, switching a piece, choosing a style, the dice) is one LiveGesture: it pins the
//   section (pattern slot) it starts in, writes at most kWriteRateHz times per second while it lasts (the rest are left pending and
//   the panel's timer flushes them), always writes the final state on release, and records ONE undo edit in that section's history.
// - Only cells that differ are written (writePlan), into the pinned slot, never into protected rows, and numSteps is never changed.
// - Nothing is written when the view opens or a project loads: only a gesture writes.
// - A gesture begun with the DrummerState records the recipe of its part too: undoing it gives back the cells and the recipe.
// - A manual part (no recipe) starts one when the pad is dragged on it, copied from the last recipe a gesture used (startRecipe).

#include "Drummer.h"
#include "DrummerLocks.h"
#include "DrummerState.h"
#include "DrummerWrite.h"
#include "Pattern.h"
#include "Undo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace trado::drummer::live
{

// --- Pad <-> controls ----------------------------------------------------------------------------------------------------------

/** A point of the XY pad: x = complexity (Simple 0 .. Complex 1, left to right), y = intensity (Soft 0 .. Hard 1, bottom to top). */
struct PadPoint
{
    double x = 0.5, y = 0.5;
};

inline double clampUnit (double v) noexcept { return std::isfinite (v) ? std::clamp (v, 0.0, 1.0) : 0.5; }

/** The pad point under a pixel of a pad `width` x `height` (origin top-left, y grows downwards). Outside the pad clamps to its edge. */
inline PadPoint padFromPixels (double px, double py, double width, double height) noexcept
{
    if (! (width > 0.0) || ! (height > 0.0))
        return {};

    return { clampUnit (px / width), clampUnit (1.0 - py / height) };
}

/** The pixel of a pad point (inverse of padFromPixels for points inside the pad). */
inline void pixelsFromPad (PadPoint p, double width, double height, double& px, double& py) noexcept
{
    px = clampUnit (p.x) * width;
    py = (1.0 - clampUnit (p.y)) * height;
}

// --- From the saved state and the pattern to the generator's input ---------------------------------------------------------------

/** The generator's controls of part `slot`: the pad, pieces and manners of its recipe  and its Fills wheel. A piece is on
    only if the recipe says so; a piece without material in the style stays silent (the generator reports it). */
inline Controls controlsFrom (const DrummerState& state, int slot = 0)
{
    const auto& recipe = state.recipe (slot);
    Controls c;
    c.complexity = clampUnit (recipe.complexity);
    c.intensity = clampUnit (recipe.intensity);
    c.fills = isValidPatternSlot (slot) ? clampUnit (state.fills[static_cast<std::size_t> (slot)]) : 0.0;

    for (int p = 0; p < style::kNumPieces; ++p)
    {
        const auto piece = static_cast<style::Piece> (p);
        c.piece (piece).on = recipe.isPieceOn (piece);
        c.piece (piece).manner = recipe.getManner (piece);
    }

    return c;
}

/** Choosing a style for a part (3.2) sets its recipe: the style's id, the pad at its `start`, every piece the style has material for on (a
    complete kit; start.pieces no longer limits it), every manner centred. The seed is not part of the style and stays; so do the part's Fills
    wheel and Drummer lock, which live outside the recipe. */
inline void chooseStyle (Recipe& recipe, const style::Style& st)
{
    const auto start = startControls (st);
    const auto available = style::piecesWithMaterial (st);
    recipe.style = st.id;
    recipe.complexity = clampUnit (start.complexity);
    recipe.intensity = clampUnit (start.intensity);
    recipe.pieces = 0;

    for (int p = 0; p < style::kNumPieces; ++p)
    {
        const auto piece = static_cast<style::Piece> (p);
        recipe.setPieceOn (piece, (available & (1u << p)) != 0);
        recipe.setManner (piece, 0.0);
    }
}

/** Choosing a style also sets the choke groups it declares (the tracks of the roles of each group share one group; a role the
    style does not name is left alone, and so is a role no row carries). Each style group gets the first group number (1..kMaxChokeGroup) that no unnamed track is
    already using, instead of always starting from 1: a user who had, say, Crash and Ride sharing group 1 keeps them apart from
    the style's hats, which would otherwise land in that same group and have the closed hat cut the crash. The style is the one
    that knows which sounds cut each other. */
inline void applyStyleChoke (Pattern& pattern, const style::Style& st)
{
    std::uint32_t namedRows = 0;

    for (const auto& names : st.choke)
        for (const auto& name : names)
            if (style::Role role {}; style::roleFromName (name, role))
                if (const int row = pattern.getRowOfRole (role); row >= 0)
                    namedRows |= 1u << row;

    std::array<bool, kMaxChokeGroup + 1> taken {}; // index 0 unused

    for (int row = 0, numRows = pattern.getNumRows(); row < numRows; ++row)
        if ((namedRows & (1u << row)) == 0)
            if (const int g = pattern.getChoke (row); g >= 1 && g <= kMaxChokeGroup)
                taken[static_cast<std::size_t> (g)] = true;

    int candidate = 1;

    std::array<int, static_cast<std::size_t> (kMaxRows)> place {}; // the place in the row's list of the role that gave it its group
    place.fill (style::kNumRoles);

    for (const auto& names : st.choke)
    {
        while (candidate <= kMaxChokeGroup && taken[static_cast<std::size_t> (candidate)])
            ++candidate;

        if (candidate > kMaxChokeGroup)
            break;

        const int group = candidate++;

        for (const auto& name : names)
        {
            style::Role role {};

            if (style::roleFromName (name, role))
                if (const int row = pattern.getRowOfRole (role); row >= 0)
                    if (const int at = pattern.getRoles (row).indexOf (static_cast<int> (role)); at <= place[static_cast<std::size_t> (row)])
                    {
                        place[static_cast<std::size_t> (row)] = at; // a row of several roles: the first of them the style names decides
                        pattern.setChoke (row, group);
                    }
        }
    }
}

/** A seed for the dice: a new value, different from `current`, derived from it and from `entropy` (the panel passes a clock reading). */
inline std::uint64_t nextSeed (std::uint64_t current, std::uint64_t entropy) noexcept
{
    auto s = hash::combine (hash::salt (current, "dice"), entropy);
    return s == current ? s + 1 : s;
}

/** The rows the Drummer must not touch in section `slot` (3.5): the Drummer lock of that section or the Generate lock (DrummerLocks.h). */
inline std::uint32_t protectedRows (const Pattern& pattern, int slot, const DrummerState& state) noexcept
{
    return locks::protectedRows (pattern, slot, state);
}

/** The guides of section `slot` (5.6): the roles of every protected row, with its cells as they are in that slot (velocity, 0 = off). A row of
    several roles protects them all: its hits are the main role's, and the others are silent (D122). A protected row with no hits is a decided silence, not a guide; the generator tells them apart. A row without a role is not the
    generator's business. */
inline Guides guidesFrom (const Pattern& pattern, int slot, std::uint32_t rows) noexcept
{
    Guides g;

    for (int row = 0, numRows = pattern.getNumRows(); row < numRows; ++row)
    {
        const int role = pattern.getRole (row);

        if ((rows & (1u << row)) == 0 || role == Pattern::kNoRole)
            continue;

        for (const int r : pattern.getRoles (row))
            g.protect (static_cast<style::Role> (r));

        for (int step = 0; step < kMaxSteps; ++step)
        {
            const auto bits = pattern.getRawAt (slot, row, step);

            if ((bits & cell::kOnBit) != 0)
            {
                const auto v = static_cast<int> ((bits & cell::kVelocityMask) >> cell::kVelocityShift);
                g.velocity[static_cast<std::size_t> (role)][static_cast<std::size_t> (step)] = static_cast<std::uint8_t> (std::clamp (v, 1, 127));
            }
        }
    }

    return g;
}

/** What the generator needs to warn about (5.9, 3.6), read from the pattern: whether CH and OH share a choke group, and the track
    settings of 3.6 that are not at their default (the notices themselves are shown by E4.7). The pattern rate is the one of part `slot`
    (E31.10: every part has its own), the part the Drummer writes or shows. */
inline Context contextFrom (const Pattern& pattern, int slot)
{
    Context c;
    const int ch = pattern.getRowOfRole (style::Role::hat), oh = pattern.getRowOfRole (style::Role::hatOpen);
    c.chokeShared = ch < 0 || oh < 0 || ch == oh || (pattern.getChoke (ch) != 0 && pattern.getChoke (ch) == pattern.getChoke (oh)); // nothing to warn about without both

    for (int row = 0, numRows = pattern.getNumRows(); row < numRows; ++row)
    {
        const int role = pattern.getRole (row);

        if (role == Pattern::kNoRole)
            continue;

        if (const int r = pattern.getRotation (row); r != 0)
            c.trackSettings.push_back ({ row, role, TrackSetting::rotation, r });
        if (const int d = pattern.getDirection (row); d != direction::kForward)
            c.trackSettings.push_back ({ row, role, TrackSetting::direction, d });
        if (const int n = pattern.getTrackLength (row); n != tracklen::kFollowPattern)
            c.trackSettings.push_back ({ row, role, TrackSetting::length, n });
        if (const int r = pattern.getTrackRate (row); r != rate::kFollowPattern)
            c.trackSettings.push_back ({ row, role, TrackSetting::rate, r });
    }

    if (const int r = pattern.getPatternRateAt (slot); r != rate::kDefault)
        c.trackSettings.push_back ({ -1, -1, TrackSetting::patternRate, r });

    return c;
}

/** The same for the selected part. */
inline Context contextFrom (const Pattern& pattern) { return contextFrom (pattern, pattern.getSelectedPattern()); }

/** The phrase lengths the generator understands (3.4: the phrase is the pattern's length). Pattern only accepts these today; any
    other length is refused by the live writer (it writes nothing and the panel says why) rather than generating the wrong phrase. */
constexpr bool isSupportedLength (int numSteps) noexcept { return isDrummerLength (numSteps); }

// --- Frequency limit -----------------------------------------------------------------------------------------------------------

/** At most `hz` writes per second, with an injected clock (seconds, any origin, non-decreasing). The first request is always ready. */
class RateLimiter
{
public:
    explicit RateLimiter (int hz = kWriteRateHz) noexcept : interval (hz > 0 ? 1.0 / hz : 0.0) {}

    bool ready (double now) const noexcept { return ! hasWritten || now - last >= interval - 1e-9; }
    void mark (double now) noexcept { last = now; hasWritten = true; }
    void reset() noexcept { hasWritten = false; }

private:
    double interval;
    double last = 0.0;
    bool hasWritten = false;
};

// --- One gesture -----------------------------------------------------------------------------------------------------------------

/** Why the last write did not happen (or `ok`). */
enum class WriteStatus
{
    ok,
    noGesture,          // no gesture open
    noStyle,            // the part has no style (a manual part), or its style is not in the library
    unsupportedLength,  // the section's length is not 16, 32 or 64 (nothing is written)
    pending             // throttled: the write waits for the next tick or for the release
};

/** One gesture of the panel, pinned to the section it starts in. begin() writes nothing; update() writes now or leaves
    the write pending (at most kWriteRateHz writes per second); tick() flushes a pending write once the interval has passed; end()
    always writes the final state and records the gesture as one edit in its section's history (undo::SectionGesture). If the selected
    pattern changes while the gesture lasts (MIDI input, D43), the gesture keeps writing into its own section. */
class LiveGesture
{
public:
    explicit LiveGesture (int hz = kWriteRateHz) noexcept : limiter (hz) {}

    /** Opens a gesture in `slot` (the selected pattern when `slot` < 0). A gesture already open is dropped without recording. This form
        records only the pattern: a change of the recipe is not undone with it. */
    void begin (const Pattern& pattern, int slot = -1) { open (pattern, nullptr, slot); }

    /** Opens a gesture that also remembers the recipe of its part, so the edit end() records restores it (Cmd+Z of a Drummer gesture
        gives back the cells and the recipe). Change the recipe AFTER this call: what changed before it is not part of the gesture. */
    void begin (const Pattern& pattern, const DrummerState& state, int slot = -1) { open (pattern, &state, slot); }

    void setGroove (Pattern& p, undo::GrooveField field, int value) { gesture.setGroove (p, field, value); }
    bool isOpen() const noexcept { return gesture.isOpen(); }
    int slot() const noexcept { return gesture.slot(); }
    bool isPending() const noexcept { return pendingWrite; }

    /** The state changed: writes the plan now if the limit allows, otherwise leaves it pending. `st` is the chosen style (nullptr = none
        or not available). Returns the cells written. */
    int update (Pattern& pattern, const style::Style* st, const DrummerState& state, double now, std::uint32_t extraProtectedRows = 0)
    {
        if (! gesture.isOpen())
            return fail (WriteStatus::noGesture);

        if (! limiter.ready (now))
        {
            pendingWrite = true;
            status = WriteStatus::pending;
            return 0;
        }

        limiter.mark (now);
        return write (pattern, st, state, extraProtectedRows);
    }

    /** Timer: writes a pending request once the interval has passed. */
    int tick (Pattern& pattern, const style::Style* st, const DrummerState& state, double now, std::uint32_t extraProtectedRows = 0)
    {
        if (! gesture.isOpen() || ! pendingWrite || ! limiter.ready (now))
            return 0;

        limiter.mark (now);
        return write (pattern, st, state, extraProtectedRows);
    }

    /** Release: writes the final state (whatever the limiter says; only differing cells, so usually few or none), then records the
        whole gesture as one edit of its section. `extraProtectedRows` adds to the section's own locks for this write only (E10.2:
        regenerating a single piece protects every other row). Returns true if an edit was recorded. */
    bool end (Pattern& pattern, const style::Style* st, const DrummerState& state, undo::SectionStacks& stacks, std::uint32_t extraProtectedRows = 0)
    {
        if (! gesture.isOpen())
            return false;

        write (pattern, st, state, extraProtectedRows);
        std::uint32_t editedRows = 0;
        return gesture.end (pattern, stacks, editedRows, &state);
    }

    /** Drops the gesture without recording it (what was written stays written). */
    void cancel() noexcept
    {
        gesture.cancel();
        pendingWrite = false;
    }

    WriteStatus lastStatus() const noexcept { return status; }
    int lastWritten() const noexcept { return written; }
    bool hasPlan() const noexcept { return planValid; }
    const DrumPlan& lastPlan() const noexcept { return plan; }

private:
    void open (const Pattern& pattern, const DrummerState* state, int slot)
    {
        gesture.begin (pattern, slot < 0 ? pattern.getSelectedPattern() : slot, state);
        limiter.reset();
        pendingWrite = false;
        status = gesture.isOpen() ? WriteStatus::ok : WriteStatus::noGesture;
    }

    int fail (WriteStatus why) noexcept
    {
        status = why;
        written = 0;
        return 0;
    }

    int write (Pattern& pattern, const style::Style* st, const DrummerState& state, std::uint32_t extraProtectedRows = 0)
    {
        pendingWrite = false;
        const int s = gesture.slot();

        if (st == nullptr || ! state.hasRecipe (s)) // a manual part  has nothing to generate from
            return fail (WriteStatus::noStyle);

        const int length = pattern.getNumStepsAt (s);

        if (! isSupportedLength (length))
            return fail (WriteStatus::unsupportedLength);

        const auto rows = protectedRows (pattern, s, state) | extraProtectedRows;
        plan = generate (*st, controlsFrom (state, s), state.recipe (s).seed, guidesFrom (pattern, s, rows), length, contextFrom (pattern, s));
        planValid = true;
        written = writePlan (pattern, plan, rows, s);
        status = WriteStatus::ok;
        return written;
    }

    undo::SectionGesture gesture;
    RateLimiter limiter;
    DrumPlan plan;
    bool planValid = false, pendingWrite = false;
    WriteStatus status = WriteStatus::noGesture;
    int written = 0;
};

/** A gesture with no duration (a click on a piece, a style, the dice): begin, write, end. Returns true if an edit was recorded. */
inline bool oneShot (LiveGesture& g, Pattern& pattern, const style::Style* st, const DrummerState& state, undo::SectionStacks& stacks,
                      std::uint32_t extraProtectedRows = 0)
{
    g.begin (pattern, state);
    return g.end (pattern, st, state, stacks, extraProtectedRows);
}

// --- A manual part starts a recipe ------------------------------------------------------------------------------------------------

/** The recipe a manual part `slot` starts from when the pad is dragged on it: a copy of `lastUsed`, the recipe the last Drummer
    gesture used (the editor keeps it for the session, never in the project), when it has a style `available` says yes to; otherwise the
    recipe of the nearest other part (of the first `numParts`) with an available style, the earlier one first at the same distance. Empty
    (no style) when there is none: the pad then waits for a style to be chosen. The pad position of the copy is what the drag replaces. */
template <typename Available>
Recipe startRecipe (const DrummerState& state, int slot, int numParts, const Recipe* lastUsed, Available&& available)
{
    if (lastUsed != nullptr && lastUsed->hasStyle() && available (lastUsed->style))
        return *lastUsed;

    for (int d = 1; d < numParts; ++d)
        for (const int other : { slot - d, slot + d })
            if (other >= 0 && other < numParts && state.hasRecipe (other) && available (state.recipe (other).style))
                return state.recipe (other);

    return {};
}

/** Browsing styles in the style window: the gesture stays open from the moment the window opens, every style looked at is chosen
    (chooseStyle into the recipe of the gesture's part, its choke groups) and written at once, and closing with Done records ONE undo edit for
    the whole visit (g.end). */
inline void previewStyle (Pattern& pattern, Recipe& recipe, const style::Style& st)
{
    chooseStyle (recipe, st);
    applyStyleChoke (pattern, st);
}

/** Closing the window with Esc: ends the gesture, takes the edit it recorded back (so the cells, the choke groups and the track settings
    are as they were) and drops it from the redo branch, and gives the part of the gesture's recipe that choosing a style changes (the style,
    the pad, the pieces and the ways) back from `saved`. Nothing stays in the history. */
inline void revertStyleSession (LiveGesture& g, Pattern& pattern, const style::Style* st, DrummerState& state, const DrummerState& saved,
                                undo::SectionStacks& stacks)
{
    const int slot = g.slot();

    if (g.end (pattern, st, state, stacks) && undo::undoSection (pattern, stacks, slot, &state))
        stacks[static_cast<std::size_t> (slot)].discardRedo();

    auto& recipe = state.recipe (slot);
    const auto& before = saved.recipe (slot);
    recipe.style = before.style;
    recipe.complexity = before.complexity;
    recipe.intensity = before.intensity;
    recipe.pieces = before.pieces;
    recipe.manners = before.manners;
}

} // namespace trado::drummer::live
