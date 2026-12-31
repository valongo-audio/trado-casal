#pragma once

// Undo and redo of the parts: one history per part (pattern slot), so Undo only walks back what was done in the part
// that is shown, like the parts of a Trado song. The generic stack is common/UndoHistory.h (Trado's too). An edit is the part before
// and after: Casal has no single place where edits start (cells, menus, Generate, Randomize, Import .mid, progressions...), so instead of
// marking each gesture the editor calls `settle` often and a change that stays still for one call, with no mouse button down, is ONE edit.
// A drag, a Randomize or an import is therefore one step. Pure, message thread only (it allocates).
//
// A change of key of the whole song (C153) is one edit that every part has in its history, with the same number: undoing or redoing it in one
// part does it in all. It only moves the key, so what was done later in another part stays, and still has its own Undo.
#include "CasalPattern.h"
#include "CasalSongKey.h"
#include "UndoHistory.h"

#include <set>
#include <vector>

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
    unsigned song = 0;         // 0 = an edit of this part; else the change of key of the whole song it belongs to
    SongKey keyFrom, keyTo;    // of that change, in this part (it may be none: the part was in the new key already)
    bool empty() const { return song == 0 && before == after; }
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
        const bool recorded = push (slot, { committed[(size_t) slot], now });
        committed[(size_t) slot] = now;
        return recorded;
    }

    /** The song changed key: `keys` is the key of every part from now on. One edit, in the history of every part. Settle every part first, so
        that what was being edited stays before it. Returns false when no part changes. */
    bool recordSong (const SongKeys& keys)
    {
        bool changes = false;
        for (int i = 0; i < kPatterns; ++i)
            changes = changes || keyOf (committed[(size_t) i].snap) != keys[(size_t) i];
        if (! changes)
            return false;
        const unsigned id = ++songEdits;
        for (int i = 0; i < kPatterns; ++i)
        {
            PartEdit e { committed[(size_t) i], committed[(size_t) i], id, keyOf (committed[(size_t) i].snap), keys[(size_t) i] };
            setKeyOf (e.after.snap, e.keyTo);
            push (i, std::move (e));
            setKeyOf (committed[(size_t) i].snap, keys[(size_t) i]);
            setKeyOf (lastSeen[(size_t) i].snap, keys[(size_t) i]);
        }
        return true;
    }

    /** What the history knows as the state of a part now: after `undo` or `redo`, what the part must be. */
    const PartState& state (int slot) const { return committed[(size_t) slot]; }

    /** The other parts whose key the last `undo` or `redo` moved: a change of the whole song. */
    const std::vector<int>& otherParts() const { return others; }

    bool canUndo (int slot) const { return stacks[(size_t) slot].canUndo() || pending (slot); }
    bool canRedo (int slot) const { return stacks[(size_t) slot].canRedo(); }

    /** The part as it was before its last edit (a change not settled yet counts as the edit), or nullptr. The caller loads it into the part,
        and the key of each of `otherParts` into theirs. */
    const PartState* undo (int slot, const PartState& now)
    {
        others.clear();
        settle (slot, now, false);
        settle (slot, now, false); // a change still moving becomes an edit now: the user asked for Undo
        auto& stack = stacks[(size_t) slot];
        if (! stack.canUndo())
            return nullptr;
        if (const auto song = stack.at (stack.position() - 1).song; song != 0)
            undoSong (song, slot);
        else
            committed[(size_t) slot] = lastSeen[(size_t) slot] = stack.undo()->before;
        return &committed[(size_t) slot];
    }

    const PartState* redo (int slot)
    {
        others.clear();
        auto& stack = stacks[(size_t) slot];
        if (! stack.canRedo())
            return nullptr;
        if (const auto song = stack.at (stack.position()).song; song != 0)
            redoSong (song, slot);
        else
            committed[(size_t) slot] = lastSeen[(size_t) slot] = stack.redo()->after;
        return &committed[(size_t) slot];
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
            const auto had = keyOf (e.after.snap);
            fn (e.before);
            fn (e.after);
            if (e.song != 0 && keyOf (e.after.snap) == keyOf (e.before.snap) && keyOf (e.after.snap) != had)
                e.keyFrom = e.keyTo = keyOf (e.after.snap); // the key that came rules in this part: Redo does not move it either
        });
    }

    /** After `rewrite` with keys that came from another instance: a change of the whole song that no longer moves any of the parts in use
        is gone, so Undo never spends a step on nothing. */
    void dropSpentSongEdits (const std::array<bool, kPatterns>& used)
    {
        std::set<unsigned> all, alive;
        for (int i = 0; i < kPatterns; ++i)
            for (std::size_t k = 0; k < stacks[(size_t) i].size(); ++k)
                if (const auto& e = stacks[(size_t) i].at (k); e.song != 0)
                {
                    all.insert (e.song);
                    if (used[(size_t) i] && moves (e))
                        alive.insert (e.song);
                }
        for (const auto song : all)
            if (alive.count (song) == 0)
                for (auto& stack : stacks)
                    if (const int at = find (stack, song); at >= 0)
                        stack.erase ((std::size_t) at, (std::size_t) at + 1);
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
    using Stack = undohistory::History<PartEdit>;

    static int find (const Stack& stack, unsigned song)
    {
        for (std::size_t k = 0; k < stack.size(); ++k)
            if (stack.at (k).song == song)
                return (int) k;
        return -1;
    }

    static bool moves (const PartEdit& e) { return keyOf (e.before.snap) != keyOf (e.after.snap); }

    // Records an edit. The song edits that go with it (the oldest one beyond the depth, or those that were waiting to be redone) go in every part.
    bool push (int slot, PartEdit edit)
    {
        if (edit.empty())
            return false;
        auto& stack = stacks[(size_t) slot];
        std::vector<unsigned> gone;
        for (std::size_t k = stack.position(); k < stack.size(); ++k)
            gone.push_back (stack.at (k).song);
        if (stack.position() == stack.maxDepth())
            gone.push_back (stack.at (0).song);
        const bool recorded = stack.push (std::move (edit));
        for (const auto song : gone)
            forget (song);
        return recorded;
    }

    // A song edit that one part has lost: the others lose it too, with what cannot be reached without it (older edits, or later redos).
    void forget (unsigned song)
    {
        if (song == 0)
            return;
        for (auto& stack : stacks)
        {
            const int at = find (stack, song);
            if (at < 0)
                continue;
            const bool applied = (std::size_t) at < stack.position();
            const std::size_t first = applied ? 0 : (std::size_t) at, last = applied ? (std::size_t) at + 1 : stack.size();
            std::vector<unsigned> also;
            for (std::size_t k = first; k < last; ++k)
                if (stack.at (k).song != song)
                    also.push_back (stack.at (k).song);
            stack.erase (first, last);
            for (const auto other : also)
                forget (other);
        }
    }

    // [song, edit] -> [edit, song]: the same two edits in the other order. The edit keeps what it did and happens in the old key; a key the
    // user chose in that part after the song's stays, and then the song edit does nothing there.
    static void moveLater (PartEdit& song, PartEdit& edit)
    {
        const auto from = keyOf (song.before.snap), to = keyOf (song.after.snap);
        if (from != to)
        {
            setKeyOf (edit.before.snap, from);
            const bool ownKey = keyOf (edit.after.snap) != to;
            song.after = edit.after;
            if (! ownKey)
                setKeyOf (edit.after.snap, from);
        }
        else
            song.after = edit.after;
        song.before = edit.after;
        std::swap (song, edit);
    }

    // [edit, song] -> [song, edit]: back to the song edit first.
    static void moveEarlier (PartEdit& edit, PartEdit& song)
    {
        const bool acts = keyOf (edit.before.snap) == song.keyFrom;
        const bool ownKey = keyOf (edit.after.snap) != keyOf (edit.before.snap);
        song.before = song.after = edit.before;
        if (acts)
        {
            setKeyOf (song.after.snap, song.keyTo);
            if (! ownKey)
                setKeyOf (edit.after.snap, song.keyTo);
        }
        edit.before = song.after;
        std::swap (edit, song);
    }

    void undoSong (unsigned song, int slot)
    {
        for (int i = 0; i < kPatterns; ++i)
        {
            auto& stack = stacks[(size_t) i];
            const int at = find (stack, song);
            if (at < 0 || (std::size_t) at >= stack.position())
                continue;
            for (auto k = (std::size_t) at; k + 1 < stack.position(); ++k)
                moveLater (stack.at (k), stack.at (k + 1));
            const auto* edit = stack.undo();
            applyKey (i, slot, *edit, edit->before);
        }
    }

    void redoSong (unsigned song, int slot)
    {
        for (int i = 0; i < kPatterns; ++i)
        {
            auto& stack = stacks[(size_t) i];
            const int at = find (stack, song);
            if (at < 0 || (std::size_t) at < stack.position())
                continue;
            for (auto k = (std::size_t) at; k > stack.position(); --k)
                moveEarlier (stack.at (k - 1), stack.at (k));
            const auto* edit = stack.redo();
            applyKey (i, slot, *edit, edit->after);
        }
    }

    // Only the key moves: what the generator or the host wrote since (syncCommitted) stays.
    void applyKey (int i, int slot, const PartEdit& edit, const PartState& target)
    {
        if (! moves (edit))
            return;
        setKeyOf (committed[(size_t) i].snap, keyOf (target.snap));
        setKeyOf (lastSeen[(size_t) i].snap, keyOf (target.snap));
        if (i != slot)
            others.push_back (i);
    }

    bool pending (int slot) const { return lastSeen[(size_t) slot] != committed[(size_t) slot]; }

    std::array<Stack, kPatterns> stacks;
    std::array<PartState, kPatterns> committed, lastSeen;
    std::vector<int> others;
    unsigned songEdits = 0;
};
} // namespace casal
