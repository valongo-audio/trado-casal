#pragma once

// Undo and redo of the parts: one history per part (pattern slot), so Undo only walks back what was done in the part
// that is shown, like the parts of a Trado song. The generic stack is common/UndoHistory.h (Trado's too). An edit is the part before
// and after: Casal has no single place where edits start (cells, menus, Generate, Randomize, Import .mid, progressions...), so instead of
// marking each gesture the editor calls `settle` often and a change that stays still for one call, with no mouse button down, is ONE edit.
// A drag, a Randomize or an import is therefore one step. Pure, message thread only (it allocates).
#include "CasalPattern.h"
#include "UndoHistory.h"

namespace casal
{
// What an edit changes in a part: its lanes and settings, and its recipe (moving the pad is an edit too).
struct PartState
{
    Snapshot snap;
    Recipe recipe;
    bool operator== (const PartState& o) const { return snap == o.snap && recipe == o.recipe; }
    bool operator!= (const PartState& o) const { return ! (*this == o); }
};

struct PartEdit
{
    PartState before, after;
    bool empty() const { return before == after; }
};

class PartHistory
{
public:
    static constexpr std::size_t kDepth = 100;

    PartHistory() { for (auto& s : stacks) s = undohistory::History<PartEdit> (kDepth); }

    /** The history knows these as the state of every part: after the project, a song or a state was loaded, nothing before it can be undone. */
    void reset (const std::array<PartState, kPatterns>& now)
    {
        for (int i = 0; i < kPatterns; ++i)
        {
            stacks[(size_t) i].clear();
            committed[(size_t) i] = lastSeen[(size_t) i] = now[(size_t) i];
        }
    }

    /** Looks at part `slot` as it is now. While `gestureOpen` (a mouse button is down) nothing is recorded. A change seen twice in a row
        (it stopped moving) becomes one edit; returns true when one was recorded. */
    bool settle (int slot, const PartState& now, bool gestureOpen)
    {
        auto& seen = lastSeen[(size_t) slot];
        const bool moving = now != seen;
        seen = now;
        if (gestureOpen || moving || now == committed[(size_t) slot])
            return false;
        const bool recorded = stacks[(size_t) slot].push ({ committed[(size_t) slot], now });
        committed[(size_t) slot] = now;
        return recorded;
    }

    bool canUndo (int slot) const { return stacks[(size_t) slot].canUndo() || pending (slot); }
    bool canRedo (int slot) const { return stacks[(size_t) slot].canRedo(); }

    /** The part as it was before its last edit (a change not settled yet counts as the edit), or nullptr. The caller loads it into the part. */
    const PartState* undo (int slot, const PartState& now)
    {
        settle (slot, now, false);
        settle (slot, now, false); // a change still moving becomes an edit now: the user asked for Undo
        const auto* edit = stacks[(size_t) slot].undo();
        if (edit == nullptr)
            return nullptr;
        committed[(size_t) slot] = lastSeen[(size_t) slot] = edit->before;
        return &edit->before;
    }

    const PartState* redo (int slot)
    {
        const auto* edit = stacks[(size_t) slot].redo();
        if (edit == nullptr)
            return nullptr;
        committed[(size_t) slot] = lastSeen[(size_t) slot] = edit->after;
        return &edit->after;
    }

    /** Writes something that is not an edit of this history into every state it keeps of part `slot` (`fn (PartState&)`): what another
        instance sent (the live harmony, C98), so that Undo and Redo never bring the old value back. An edit that was only that is gone. */
    template <typename Fn>
    void rewrite (int slot, Fn&& fn)
    {
        fn (committed[(size_t) slot]);
        fn (lastSeen[(size_t) slot]);
        stacks[(size_t) slot].rewrite ([&] (PartEdit& e)
        {
            fn (e.before);
            fn (e.after);
        });
    }

    /** Structural part-slot operations: keep every part's undo stack aligned when a part is inserted, removed or swapped. */
    void insertSlot (int at, const PartState& initial)
    {
        if (at < 0 || at >= kPatterns)
            return;
        for (int i = kPatterns - 1; i > at; --i)
        {
            stacks[(size_t) i] = std::move (stacks[(size_t) (i - 1)]);
            committed[(size_t) i] = committed[(size_t) (i - 1)];
            lastSeen[(size_t) i] = lastSeen[(size_t) (i - 1)];
        }
        stacks[(size_t) at] = undohistory::History<PartEdit> (kDepth);
        committed[(size_t) at] = lastSeen[(size_t) at] = initial;
    }

    void removeSlot (int at, const PartState& tailState)
    {
        if (at < 0 || at >= kPatterns)
            return;
        for (int i = at; i + 1 < kPatterns; ++i)
        {
            stacks[(size_t) i] = std::move (stacks[(size_t) (i + 1)]);
            committed[(size_t) i] = committed[(size_t) (i + 1)];
            lastSeen[(size_t) i] = lastSeen[(size_t) (i + 1)];
        }
        stacks[(size_t) (kPatterns - 1)] = undohistory::History<PartEdit> (kDepth);
        committed[(size_t) (kPatterns - 1)] = lastSeen[(size_t) (kPatterns - 1)] = tailState;
    }

    void swapSlots (int a, int b)
    {
        if (a < 0 || a >= kPatterns || b < 0 || b >= kPatterns || a == b)
            return;
        std::swap (stacks[(size_t) a], stacks[(size_t) b]);
        std::swap (committed[(size_t) a], committed[(size_t) b]);
        std::swap (lastSeen[(size_t) a], lastSeen[(size_t) b]);
    }

    /** Updates the settled baseline of `slot` without pushing an undo step (used for host Pad XY automation, C112). */
    void syncCommitted (int slot, const PartState& now)
    {
        if (slot >= 0 && slot < kPatterns)
            committed[(size_t) slot] = lastSeen[(size_t) slot] = now;
    }

    std::size_t size (int slot) const { return stacks[(size_t) slot].size(); }

private:
    bool pending (int slot) const { return lastSeen[(size_t) slot] != committed[(size_t) slot]; }

    std::array<undohistory::History<PartEdit>, kPatterns> stacks;
    std::array<PartState, kPatterns> committed, lastSeen;
};
} // namespace casal
