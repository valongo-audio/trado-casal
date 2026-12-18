#pragma once

#include <algorithm>
#include <atomic>

// The width of the editor window: 1640 by default, 1260 when the screen is narrower, and the user's own between 1260 and 2000
// (remembered like the height, outside the saved state). Pure; the editor gives it the screen it opens on.
namespace casal::windowsize
{
constexpr int kMinWidth = 1260, kDefaultWidth = 1640, kMaxWidth = 2000;

#if CASAL_UI_SNAPSHOT
// A screen width the tools can force (the snapshot tool draws the same size on any Mac); 0 = ask the desktop.
inline std::atomic<int> screenWidthOverride { 0 };
#endif

// The width the editor opens with. `remembered` is the width the user chose last time (0 = none); `screenWidth` is the usable width of the
// screen (0 = not known: assume it is wide enough).
inline int startWidth (int remembered, int screenWidth)
{
    const int room = screenWidth > 0 ? std::max (kMinWidth, std::min (kMaxWidth, screenWidth)) : kMaxWidth;
    if (remembered >= kMinWidth)
        return std::min (std::min (remembered, kMaxWidth), room);
    return screenWidth > 0 && screenWidth < kDefaultWidth ? kMinWidth : kDefaultWidth;
}
} // namespace casal::windowsize
