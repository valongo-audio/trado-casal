#pragma once

#include "Undo.h"

namespace trado::undo
{
/** An explicit UI transaction. Only set() records values, never a diff of the live atomics:
    automation of another field during a drag, or automation without a UI gesture, stays out of history.
    Message thread only. The history belongs to the edited part. Apply to all parts records one step in each destination. */
class GrooveGesture
{
public:
    void begin (int slot) { cancel(); section = isValidPatternSlot (slot) ? slot : -1; }
    bool isOpen() const noexcept { return section >= 0; }
    int slot() const noexcept { return section; }
    void cancel() { section = -1; edit.clear(); }

    bool set (Pattern& p, GrooveField field, int value)
    {
        if (! isOpen()) return false;
        const int target = section;
        const int before = grooveValue (p.getGrooveAt (target), field);
        if (before == value || ! writeGroove (p, target, field, value)) return false;
        const auto found = std::find_if (edit.begin(), edit.end(), [=] (const Change& c)
        {
            return c.voice == static_cast<int> (field);
        });
        if (found != edit.end()) found->after = static_cast<std::uint32_t> (value);
        else edit.push_back ({ Kind::partGroove, static_cast<int> (field), 0,
                               static_cast<std::uint32_t> (before), static_cast<std::uint32_t> (value) });
        return true;
    }

    void setAll (Pattern& p, const groove::Settings& values)
    {
        for (int f = 0; f < 8; ++f)
        {
            const auto field = static_cast<GrooveField> (f);
            set (p, field, grooveValue (values, field));
        }
    }

    /** `joinPrevious`: the edit continues the last one (one scroll of the wheel), if that was the same field and nothing came in between. */
    bool end (SectionStacks& stacks, bool joinPrevious = false)
    {
        if (! isOpen()) return false;
        const int source = section;
        section = -1;
        edit.erase (std::remove_if (edit.begin(), edit.end(), [] (const Change& c) { return c.before == c.after; }), edit.end());
        auto& stack = stacks[static_cast<std::size_t> (source)];
        if (joinPrevious && edit.size() == 1 && stack.canUndo() && ! stack.canRedo())
        {
            const auto last = stack.position() - 1;
            auto& previous = stack.at (last);
            if (previous.size() == 1 && previous[0].kind == Kind::partGroove && previous[0].voice == edit[0].voice
                && previous[0].after == edit[0].before)
            {
                previous[0].after = edit[0].after;
                if (previous[0].before == previous[0].after) stack.erase (last, last + 1);
                edit.clear();
                return true;
            }
        }
        const bool changed = stack.push (std::move (edit));
        edit.clear();
        return changed;
    }

private:
    int section = -1;
    Edit edit;
};
} // namespace trado::undo
