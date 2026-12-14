// the pure model of the song bar, common/SongBar.h: kinds, states, widths with a readable floor, hit test, scroll.
#include "check.h"
#include "SongBar.h"

#include <cmath>

namespace
{
using namespace songbar;

float sumWidths (const Layout& l)
{
    float s = 0.0f;
    for (const auto& slot : l.slots)
        s += slot.width;
    return s;
}

bool near (float a, float b, float eps = 0.01f) { return std::fabs (a - b) <= eps; }
} // namespace

TEST (songbar_kind_from_name)
{
    CHECK (kindFromName ("Intro") == Kind::neutral);
    CHECK (kindFromName ("outro") == Kind::neutral);
    CHECK (kindFromName ("Count-In") == Kind::neutral);
    CHECK (kindFromName ("Stop") == Kind::neutral);
    CHECK (kindFromName ("Verse") == Kind::verse);
    CHECK (kindFromName ("Verse 2") == Kind::verse);
    CHECK (kindFromName ("CHORUS 3") == Kind::chorus);
    CHECK (kindFromName ("Hook A") == Kind::chorus);
    CHECK (kindFromName ("Bridge") == Kind::other);
    CHECK (kindFromName ("Fill") == Kind::other);
    CHECK (kindFromName ("7 Tom Break") == Kind::other);
    CHECK (kindFromName ("Breakdown of Chorus") == Kind::other); // what a part is derived as wins over the part it comes from
    CHECK (kindFromName ("Fill from Chorus") == Kind::other);
    CHECK (kindFromName ("Break / Stop") == Kind::other);
    CHECK (kindFromName ("Solo") == Kind::verse); // anything else
    CHECK (kindFromName ("") == Kind::verse);
}

TEST (songbar_flags_are_independent)
{
    const Status s { 2, 2, 3, 0.5f };
    CHECK (flagsOf (s, 0) == 0);
    CHECK (flagsOf (s, 2) == (kSelected | kPlaying));
    CHECK (flagsOf (s, 3) == kWaiting);
    CHECK (flagsOf (Status {}, 0) == 0);
    CHECK ((flagsOf (Status { 1, 0, 1, 0.0f }, 1) & kSelected) != 0);
    CHECK ((flagsOf (Status { 1, 0, 1, 0.0f }, 1) & kWaiting) != 0);
    CHECK ((flagsOf (Status { 1, 0, 1, 0.0f }, 1) & kPlaying) == 0);
}

TEST (songbar_progress_labels_and_insert)
{
    CHECK (near (progressOf (0.0, 8), 0.0f));
    CHECK (near (progressOf (4.0, 8), 0.5f));
    CHECK (near (progressOf (9.0, 8), 1.0f));
    CHECK (near (progressOf (-1.0, 8), 0.0f));
    CHECK (near (progressOf (1.0, 0), 1.0f)); // 0 bars counts as 1
    CHECK (barsLabel (1) == "1 bar");
    CHECK (barsLabel (8) == "8 bars");
    CHECK (insertIndex (2, 7) == 3); // behind the chosen one
    CHECK (insertIndex (6, 7) == 7);
    CHECK (insertIndex (-1, 7) == 7);
    CHECK (insertIndex (9, 7) == 7);
    CHECK (insertIndex (-1, 0) == 0);
    CHECK (totalBars ({ 4, 8, 8, 8, 4, 8, 4 }) == 44);
    CHECK (totalBars ({ 0, -3 }) == 2);
}

// The mock-up's Casal song in its 1x width (1210 - 105 - 32 - 75 - 15 = about 983 px for the blocks): proportional, filling the width.
TEST (songbar_layout_fills_and_is_proportional)
{
    const std::vector<int> bars { 4, 8, 8, 8, 4, 8, 4 };
    const auto l = layoutBlocks (bars, 980.0f, 5.0f, 60.0f);
    CHECK (l.slots.size() == bars.size());
    CHECK (! l.overflows);
    CHECK (near (l.contentWidth, 980.0f, 0.05f));
    CHECK (near (sumWidths (l) + 5.0f * 6.0f, 980.0f, 0.05f));
    CHECK (near (l.slots[1].width, l.slots[2].width));        // same bars, same width
    CHECK (near (l.slots[1].width, 2.0f * l.slots[0].width)); // double bars, double width
    CHECK (near (l.slots[0].x, 0.0f));
    for (std::size_t i = 1; i < l.slots.size(); ++i)
        CHECK (near (l.slots[i].x, l.slots[i - 1].right() + 5.0f));
}

// A 1-bar part next to 8-bar ones takes the floor and the others give up that much, still in proportion among themselves.
TEST (songbar_layout_floor_for_short_parts)
{
    const std::vector<int> bars { 1, 4, 8, 8, 1, 8, 8, 4 };
    const auto l = layoutBlocks (bars, 800.0f, 5.0f, 75.0f);
    CHECK (! l.overflows);
    CHECK (near (l.contentWidth, 800.0f, 0.05f));
    CHECK (near (l.slots[0].width, 75.0f));
    CHECK (near (l.slots[4].width, 75.0f));
    for (const auto& s : l.slots)
        CHECK (s.width >= 75.0f - 0.01f);
    CHECK (near (l.slots[1].width, 75.0f)); // 4 bars would get 73 px: also at the floor
    CHECK (near (l.slots[2].width, 116.25f)); // (765 - 4 * 75) / 32 bars * 8
    CHECK (near (l.slots[2].width, l.slots[3].width));
}

// Fixing one block at the floor can push the next one below it: the loop repeats until none is.
TEST (songbar_layout_floor_cascades)
{
    // 205 px of room for 9 bars: 1 bar gets 22.8 (floor), then the 3-bar part gets 3 * 18.1 = 54 (floor too), and the 5 bars get what is left.
    const auto l = layoutBlocks ({ 1, 3, 5 }, 215.0f, 5.0f, 60.0f);
    CHECK (! l.overflows);
    CHECK (near (l.slots[0].width, 60.0f));
    CHECK (near (l.slots[1].width, 60.0f));
    CHECK (near (l.slots[2].width, 85.0f));
    CHECK (near (l.contentWidth, 215.0f, 0.05f));
}

TEST (songbar_layout_overflow)
{
    const std::vector<int> bars { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    const auto l = layoutBlocks (bars, 400.0f, 5.0f, 60.0f);
    CHECK (l.overflows);
    for (const auto& s : l.slots)
        CHECK (near (s.width, 60.0f));
    CHECK (near (l.contentWidth, 10.0f * 60.0f + 9.0f * 5.0f));
}

TEST (songbar_layout_edges)
{
    CHECK (layoutBlocks ({}, 500.0f, 5.0f, 60.0f).slots.empty());
    CHECK (layoutBlocks ({}, 500.0f, 5.0f, 60.0f).contentWidth == 0.0f);

    const auto one = layoutBlocks ({ 8 }, 500.0f, 5.0f, 60.0f);
    CHECK (one.slots.size() == 1 && near (one.slots[0].width, 500.0f) && ! one.overflows);

    const auto zero = layoutBlocks ({ 0, -2 }, 205.0f, 5.0f, 60.0f); // bars below 1 count as 1
    CHECK (near (zero.slots[0].width, 100.0f) && near (zero.slots[1].width, 100.0f));

    const auto none = layoutBlocks ({ 4, 4 }, 0.0f, 5.0f, 60.0f); // no room at all
    CHECK (none.overflows && near (none.slots[0].width, 60.0f));

    const auto tight = layoutBlocks ({ 1, 1, 1 }, 181.0f, 0.0f, 60.0f);
    CHECK (near (tight.slots[0].width, 60.333f, 0.05f));
}

TEST (songbar_hit_test)
{
    const auto l = layoutBlocks ({ 4, 8, 4 }, 410.0f, 5.0f, 40.0f); // 100, 200, 100
    CHECK (near (l.slots[1].x, 105.0f));
    CHECK (blockAt (l, 0.0f, 5.0f) == 0);
    CHECK (blockAt (l, 99.9f, 5.0f) == 0);
    CHECK (blockAt (l, 102.0f, 5.0f) == -1); // in the gap
    CHECK (blockAt (l, 105.0f, 5.0f) == 1);
    CHECK (blockAt (l, 304.0f, 5.0f) == 1);
    CHECK (blockAt (l, 404.0f, 5.0f) == 2);
    CHECK (blockAt (l, 410.0f, 5.0f) == -1);
    CHECK (blockAt (l, -1.0f, 5.0f) == -1);
    CHECK (blockAt (Layout {}, 3.0f, 5.0f) == -1);
}

TEST (songbar_scroll_reveals_a_block)
{
    const auto l = layoutBlocks ({ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, 300.0f, 5.0f, 60.0f); // 10 x 60 + 45 = 645
    CHECK (l.overflows && near (l.contentWidth, 645.0f));
    CHECK (near (scrollToReveal (l, 0, 300.0f, 0.0f), 0.0f));
    CHECK (near (scrollToReveal (l, 9, 300.0f, 0.0f), 345.0f)); // the last one's right edge at the view's
    CHECK (near (scrollToReveal (l, 4, 300.0f, 0.0f), 4 * 65.0f + 60.0f - 300.0f)); // 20
    CHECK (near (scrollToReveal (l, 4, 300.0f, 100.0f), 100.0f));                    // already inside: no move
    CHECK (near (scrollToReveal (l, 0, 300.0f, 345.0f), 0.0f));
    CHECK (near (scrollToReveal (l, -1, 300.0f, 9999.0f), 345.0f)); // no block: only clamps
    CHECK (near (scrollToReveal (l, 99, 300.0f, -5.0f), 0.0f));

    const auto fits = layoutBlocks ({ 4, 4 }, 300.0f, 5.0f, 60.0f);
    CHECK (near (scrollToReveal (fits, 1, 300.0f, 50.0f), 0.0f));
}

TEST (songbar_narrow_blocks)
{
    CHECK (isNarrow (60.0f));
    CHECK (isNarrow (87.9f));
    CHECK (! isNarrow (88.0f));
    CHECK (! isNarrow (300.0f));
}

// --- the repeats of a part ---

TEST (songbar_repeats_of_a_part)
{
    CHECK (repeatsOf (8, 2) == 4);
    CHECK (repeatsOf (4, 2) == 2);
    CHECK (repeatsOf (64, 2) == 32);
    CHECK (repeatsOf (2, 2) == 0);  // x1: no label
    CHECK (repeatsOf (1, 1) == 0);
    CHECK (repeatsOf (6, 4) == 0);  // does not divide: no label
    CHECK (repeatsOf (8, 3) == 0);
    CHECK (repeatsOf (3, 4) == 0);  // shorter than its pattern
    CHECK (repeatsOf (8, 0) == 0);  // natural unknown
    CHECK (repeatsOf (9, 3) == 3);
}

TEST (songbar_repeat_choices_fit_in_64_bars)
{
    const auto two = repeatChoices (2);
    CHECK (two.size() == 6);
    CHECK (two[0].times == 1 && two[0].bars == 2);
    CHECK (two[5].times == 32 && two[5].bars == 64);

    const auto four = repeatChoices (4);
    CHECK (four.size() == 5); // x32 would be 128
    CHECK (four.back().times == 16 && four.back().bars == 64);

    const auto three = repeatChoices (3);
    CHECK (three.size() == 5); // 3, 6, 12, 24, 48
    CHECK (three.back().bars == 48);

    CHECK (repeatChoices (64).size() == 1);
    CHECK (repeatChoices (0).size() == 6); // an unknown length counts as one bar
    CHECK (repeatChoices (1).back().bars == 32);
}

TEST (songbar_repeat_stores_natural_as_zero)
{
    CHECK (barsToStore ({ 1, 2 }) == 0);
    CHECK (barsToStore ({ 4, 8 }) == 8);
}

TEST (songbar_parse_bars_typed_by_the_user)
{
    CHECK (parseBars ("6") == 6);
    CHECK (parseBars (" 12 ") == 12);
    CHECK (parseBars ("64") == 64);
    CHECK (parseBars ("1") == 1);
    CHECK (parseBars ("0") == 0);
    CHECK (parseBars ("65") == 0);
    CHECK (parseBars ("") == 0);
    CHECK (parseBars ("4x") == 0);
    CHECK (parseBars ("-3") == 0);
    CHECK (parseBars ("007") == 0); // longer than two digits
    CHECK (parseBars ("1.5") == 0);
}

TEST (songbar_repeat_labels)
{
    CHECK (repeatLabel (4) == "\xc3\x97" "4");
    CHECK (loopLabel (2) == "2-bar loop");
    CHECK (loopLabel (1) == "1-bar loop");
}
