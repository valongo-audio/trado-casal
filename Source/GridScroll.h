#pragma once

#include <algorithm>
#include <cmath>

// Vertical scroll decisions of the step grid (no JUCE, tested in tests/test_gridscroll.cpp).
namespace trado::gridscroll
{
/** Largest valid scroll offset for a content of contentH shown in a view of viewH. */
inline int maxScroll (int contentH, int viewH)
{
    return std::max (0, contentH - viewH);
}

inline int clamp (int scroll, int contentH, int viewH)
{
    return std::clamp (scroll, 0, maxScroll (contentH, viewH));
}

/** The smallest scroll change that shows the block [top, bottom) (content coordinates: a track and its unfolded sub-rows).
    If the block is already fully visible nothing moves; if it is taller than the view, its top is kept in view. */
inline int reveal (int scroll, int top, int bottom, int contentH, int viewH)
{
    if (bottom - top >= viewH)
        scroll = top;
    else if (bottom - scroll > viewH)
        scroll = bottom - viewH;
    else if (top - scroll < 0)
        scroll = top;

    return clamp (scroll, contentH, viewH);
}

/** Wheel / trackpad deltas to whole pixels. A smooth trackpad sends many tiny deltas (a fraction of a pixel each), so the
    remainder is carried over instead of being rounded away, which used to swallow slow two-finger scrolls. */
struct WheelAccumulator
{
    static constexpr float kPixelsPerUnit = 240.0f;

    int add (float deltaY, bool reversed)
    {
        carry += (reversed ? -deltaY : deltaY) * kPixelsPerUnit;
        const float whole = std::trunc (carry);
        carry -= whole;
        return -static_cast<int> (whole); // positive wheel = content moves down = scroll offset decreases
    }

    void reset() { carry = 0.0f; }

    float carry = 0.0f;
};

/** Thumb of the scroll bar inside a track of trackH pixels. Returns false when nothing scrolls. */
inline bool thumb (int contentH, int viewH, int scroll, float& thumbY, float& thumbH)
{
    if (contentH <= viewH || viewH <= 0)
        return false;

    const float trackH = static_cast<float> (viewH);
    thumbH = std::max (24.0f, trackH * trackH / static_cast<float> (contentH));
    thumbY = (trackH - thumbH) * static_cast<float> (scroll) / static_cast<float> (std::max (1, contentH - viewH));
    return true;
}
} // namespace trado::gridscroll
