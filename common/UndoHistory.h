#pragma once

// A linear undo history with a cursor, for any kind of edit (Trado's list of changed cells, Casal's before / after of a part). Pushing after
// undoing drops the redo branch; the oldest edit is dropped beyond `maxDepth`. No JUCE; message thread only (it allocates). `Edit` needs
// `empty()`: an edit that changed nothing is not recorded.
#include <cstddef>
#include <deque>
#include <utility>

namespace undohistory
{
template <typename Edit>
class History
{
public:
    static constexpr std::size_t kDefaultDepth = 100;

    explicit History (std::size_t maxDepth = kDefaultDepth) : depthLimit (maxDepth > 0 ? maxDepth : 1) {}

    /** Records a finished edit. An empty edit (the gesture changed nothing) is ignored and returns false. */
    bool push (Edit edit)
    {
        if (edit.empty())
            return false;

        edits.erase (edits.begin() + static_cast<std::ptrdiff_t> (cursor), edits.end());
        edits.push_back (std::move (edit));

        if (edits.size() > depthLimit)
            edits.pop_front();

        cursor = edits.size();
        return true;
    }

    bool canUndo() const noexcept { return cursor > 0; }
    bool canRedo() const noexcept { return cursor < edits.size(); }

    /** The edit to revert (the caller applies it backwards), or nullptr. Moves the cursor back. */
    const Edit* undo() noexcept { return canUndo() ? &edits[--cursor] : nullptr; }

    /** The edit to re-apply, or nullptr. Moves the cursor forward. */
    const Edit* redo() noexcept { return canRedo() ? &edits[cursor++] : nullptr; }

    /** Changes every edit in place (`fn (Edit&)`), for something that must not be undone because it did not come from this history; the
        edits it leaves empty are dropped. */
    template <typename Fn>
    void rewrite (Fn&& fn)
    {
        for (std::size_t i = 0; i < edits.size();)
        {
            fn (edits[i]);
            if (! edits[i].empty())
            {
                ++i;
                continue;
            }
            edits.erase (edits.begin() + static_cast<std::ptrdiff_t> (i));
            if (i < cursor)
                --cursor;
        }
    }

    /** How many edits are applied: the next Undo takes edit `position() - 1`, the next Redo edit `position()`. */
    std::size_t position() const noexcept { return cursor; }

    /** An edit by its place, for an owner that keeps several histories in step (Casal's edits of the whole song). */
    Edit& at (std::size_t i) noexcept { return edits[i]; }
    const Edit& at (std::size_t i) const noexcept { return edits[i]; }

    /** Forgets the edits from `first` up to, not including, `last`. */
    void erase (std::size_t first, std::size_t last)
    {
        edits.erase (edits.begin() + static_cast<std::ptrdiff_t> (first), edits.begin() + static_cast<std::ptrdiff_t> (last));
        cursor = cursor >= last ? cursor - (last - first) : cursor > first ? first : cursor;
    }

    void clear() noexcept { edits.clear(); cursor = 0; }

    /** Forgets the edits that were undone (the redo branch), for an edit that was taken back and must not come back with Redo. */
    void discardRedo() noexcept { edits.erase (edits.begin() + static_cast<std::ptrdiff_t> (cursor), edits.end()); }

    std::size_t size() const noexcept { return edits.size(); }
    std::size_t maxDepth() const noexcept { return depthLimit; }

private:
    std::deque<Edit> edits;
    std::size_t cursor = 0; // edits[0..cursor) are applied
    std::size_t depthLimit;
};
} // namespace undohistory
