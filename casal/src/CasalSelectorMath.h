#pragma once

// What ◀ ▶ of a selector (CasalSelector.h, E65.2) do on a list: pure, so it is tested without a window.
namespace casal::ui
{
/** The index ◀ ▶ lead to: `count` items with ids 1..count, wrapping at both ends; nothing selected goes to the first (▶) or the last (◀). */
inline int steppedId (int current, int count, int direction)
{
    if (count <= 0)
        return 0;
    if (current < 1 || current > count)
        return direction > 0 ? 1 : count;
    return ((current - 1 + direction) % count + count) % count + 1;
}
} // namespace casal::ui
