#include "check.h"
#include "GridScroll.h"

using namespace trado::gridscroll;

TEST (gridscroll_clamp_and_max)
{
    CHECK (maxScroll (400, 460) == 0);
    CHECK (maxScroll (488, 460) == 28);
    CHECK (clamp (50, 488, 460) == 28);
    CHECK (clamp (-5, 488, 460) == 0);
}

TEST (gridscroll_reveal_last_track_with_subrow)
{
    // 14 rows of 33 px (462) plus one 28 px sub-row under the last: the last block is [429, 490) in a 462 px view.
    CHECK (reveal (0, 429, 490, 490, 462) == 28);
    // Already visible: nothing moves.
    CHECK (reveal (28, 429, 490, 490, 462) == 28);
    // Scrolled past the top of a block above: scroll back up the minimum.
    CHECK (reveal (28, 10, 43, 490, 462) == 10);
    CHECK (reveal (0, 10, 43, 490, 462) == 0);
}

TEST (gridscroll_reveal_block_taller_than_view)
{
    CHECK (reveal (0, 100, 600, 800, 300) == 100);
    CHECK (reveal (700, 100, 600, 800, 300) == 100);
    CHECK (reveal (0, 700, 800, 800, 300) == 500);
}

TEST (gridscroll_wheel_accumulates_small_smooth_deltas)
{
    WheelAccumulator w;
    int total = 0;

    for (int i = 0; i < 100; ++i)
        total += w.add (0.002f, false); // 0.48 px each: plain rounding gave 0 forever
    CHECK (total == -48 || total == -47);
    CHECK (WheelAccumulator().add (0.5f, true) == 120);
    CHECK (WheelAccumulator().add (0.5f, false) == -120);
}

TEST (gridscroll_thumb)
{
    float y = 0, h = 0;
    CHECK (! thumb (400, 400, 0, y, h));
    CHECK (thumb (800, 400, 0, y, h));
    CHECK (h == 200.0f && y == 0.0f);
    CHECK (thumb (800, 400, 400, y, h));
    CHECK (y == 200.0f);
}
