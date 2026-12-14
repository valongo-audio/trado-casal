#include "check.h"

#include "RangeOps.h"
#include "SubRows.h"
#include "TrackColumns.h"
#include "ValueDraw.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

// Time offset UI: the edit logic behind the Offset sub-row (a fourth draw::Param, bipolar), the packed sub-row view that now
// holds four sub-rows, and the Tracks page columns with Offset between Swing and Lock. Everything here is pure; the grid itself is in the snapshot.

using namespace trado;
using draw::Param;

namespace
{
using Writes = std::vector<std::pair<int, int>>; // (step, value)

struct Bank
{
    std::array<int, 64> values {};

    auto getter() { return [this] (int s) { return values[static_cast<std::size_t> (s)]; }; }
    auto setter() { return [this] (int s, int v) { values[static_cast<std::size_t> (s)] = v; }; }
};
} // namespace

TEST (offset_param_has_the_nudge_range_and_is_the_only_bipolar_value)
{
    CHECK (draw::kNumParams == 4);
    CHECK (draw::minOf (Param::offset) == nudge::kMinMs && nudge::kMinMs == -63);
    CHECK (draw::maxOf (Param::offset) == nudge::kMaxMs && nudge::kMaxMs == 63);
    CHECK (draw::defaultOf (Param::offset) == 0);
    CHECK (draw::isBipolar (Param::offset));
    CHECK (! draw::isBipolar (Param::velocity) && ! draw::isBipolar (Param::chance) && ! draw::isBipolar (Param::repeat));

    CHECK (draw::quantise (Param::offset, 100.0f) == 63);
    CHECK (draw::quantise (Param::offset, -100.0f) == -63);
    CHECK (draw::quantise (Param::offset, -0.4f) == 0);
    CHECK (draw::quantise (Param::offset, -12.6f) == -13);
}

TEST (offset_lane_reads_top_later_middle_zero_bottom_earlier)
{
    CHECK (draw::valueFromHeight (Param::offset, 0.0f, 100.0f) == 63);
    CHECK (draw::valueFromHeight (Param::offset, 50.0f, 100.0f) == 0);
    CHECK (draw::valueFromHeight (Param::offset, 100.0f, 100.0f) == -63);
    CHECK (draw::valueFromHeight (Param::offset, -40.0f, 100.0f) == 63);  // above the lane
    CHECK (draw::valueFromHeight (Param::offset, 500.0f, 100.0f) == -63); // below it
    CHECK (draw::valueFromHeight (Param::offset, 10.0f, 0.0f) == 0);      // degenerate lane: the default, not the minimum
    CHECK (draw::fractionOf (Param::offset, 0) == 0.5f);
    CHECK (draw::fractionOf (Param::offset, 63) == 1.0f && draw::fractionOf (Param::offset, -63) == 0.0f);

    for (int v = -63; v <= 63; ++v) // the bar ends where the cursor reads that value
        CHECK (draw::valueFromHeight (Param::offset, 100.0f * (1.0f - draw::fractionOf (Param::offset, v)), 100.0f) == v);

    // The other values keep their scale (bottom = 0, bar height = value / max).
    CHECK (draw::valueFromHeight (Param::velocity, 50.0f, 100.0f) == 64);
    CHECK (draw::fractionOf (Param::chance, 50) == 0.5f);
}

TEST (offset_ramp_and_stroke_cross_zero_in_a_straight_line)
{
    Writes w;
    draw::fillRamp (Param::offset, 0, -30, 6, 30, 16, [&] (int s, int v) { w.emplace_back (s, v); });
    CHECK ((w == Writes { { 0, -30 }, { 1, -20 }, { 2, -10 }, { 3, 0 }, { 4, 10 }, { 5, 20 }, { 6, 30 } }));

    Writes stroke; // a stroke that goes past both ends of the lane stays inside -63..63
    draw::fillLine (Param::offset, 2, -500.0f, 5, 500.0f, 16, [&] (int s, int v) { stroke.emplace_back (s, v); });
    CHECK (stroke.size() == 4 && stroke.front().second == -63 && stroke.back().second == 63);

    for (const auto& e : stroke)
        CHECK (e.second >= -63 && e.second <= 63);
}

TEST (offset_write_changes_the_step_offset_bits_and_nothing_else)
{
    Pattern p;
    p.set (2, 5, true);
    p.setVelocity (2, 5, 90);
    p.setChance (2, 5, 70);
    p.setRepeat (2, 5, 3);
    p.setAccent (2, 5, true);
    p.setFlam (2, 5, true);
    p.setCondition (2, 5, 3);
    p.setCellLocked (2, 5, true);
    const auto before = p.getRaw (2, 5);

    draw::write (p, Param::offset, 2, 5, 12);
    CHECK (draw::read (p, Param::offset, 2, 5) == 12 && p.getStepOffset (2, 5) == 12);
    CHECK ((p.getRaw (2, 5) & ~cell::kOffsetMask) == (before & ~cell::kOffsetMask));

    draw::write (p, Param::offset, 2, 5, -35);
    CHECK (p.getStepOffset (2, 5) == -35);
    CHECK ((p.getRaw (2, 5) & ~cell::kOffsetMask) == (before & ~cell::kOffsetMask));

    const auto withOffset = p.getRaw (2, 5);
    draw::write (p, Param::offset, 2, 5, 64); // out of range: refused, the cell is untouched
    draw::write (p, Param::offset, 2, 5, -64);
    CHECK (p.getRaw (2, 5) == withOffset);

    // The other values do not touch the offset.
    draw::write (p, Param::velocity, 2, 5, 20);
    draw::write (p, Param::chance, 2, 5, 40);
    draw::write (p, Param::repeat, 2, 5, 2);
    CHECK (p.getStepOffset (2, 5) == -35);
    CHECK (draw::read (p, Param::velocity, 2, 5) == 20 && draw::read (p, Param::chance, 2, 5) == 40 && draw::read (p, Param::repeat, 2, 5) == 2);

    // An off step takes an offset too and stays off; the neighbours keep 0.
    draw::write (p, Param::offset, 2, 6, 7);
    CHECK (! p.get (2, 6) && p.getStepOffset (2, 6) == 7);
    CHECK (p.getStepOffset (2, 4) == 0 && p.getStepOffset (1, 5) == 0 && p.getStepOffset (3, 5) == 0);
    CHECK (p.getTrackOffset (2) == 0); // the step's offset is not the track's
}

TEST (offset_paint_stroke_writes_only_offsets_into_the_pattern)
{
    Pattern p;

    for (int s = 0; s < 16; ++s)
        p.setVelocity (0, s, 50 + s);

    std::array<std::uint32_t, 16> before {};

    for (int s = 0; s < 16; ++s)
        before[static_cast<std::size_t> (s)] = p.getRaw (0, s);

    draw::fillLine (Param::offset, 4, 20.0f, 8, -20.0f, p.getGridSteps(), [&] (int s, int v) { draw::write (p, Param::offset, 0, s, v); });

    CHECK (p.getStepOffset (0, 4) == 20 && p.getStepOffset (0, 6) == 0 && p.getStepOffset (0, 8) == -20);

    for (int s = 0; s < 16; ++s)
    {
        CHECK ((p.getRaw (0, s) & ~cell::kOffsetMask) == (before[static_cast<std::size_t> (s)] & ~cell::kOffsetMask));

        if (s < 4 || s > 8)
            CHECK (p.getStepOffset (0, s) == 0);
    }
}

TEST (offset_range_operations_work_in_ms)
{
    CHECK (range::nudgeAmount (Param::offset) == 6);

    Bank b;
    range::ramp (Param::offset, { 0, 6 }, true, b.setter());
    CHECK (b.values[0] == -63 && b.values[3] == 0 && b.values[6] == 63);

    range::invert (Param::offset, { 0, 6 }, b.getter(), b.setter()); // later <-> earlier
    CHECK (b.values[0] == 63 && b.values[3] == 0 && b.values[6] == -63);

    Bank n;
    n.values[0] = 60;
    n.values[1] = 0;
    n.values[2] = -60;
    range::nudge (Param::offset, { 0, 2 }, +1, n.getter(), n.setter());
    CHECK (n.values[0] == 63 && n.values[1] == 6 && n.values[2] == -54);
    range::nudge (Param::offset, { 0, 2 }, -1, n.getter(), n.setter());
    range::nudge (Param::offset, { 0, 2 }, -1, n.getter(), n.setter());
    CHECK (n.values[0] == 51 && n.values[1] == -6 && n.values[2] == -63);

    Bank f;
    range::flat (Param::offset, { 2, 4 }, -90, f.setter());
    CHECK (f.values[2] == -63 && f.values[4] == -63 && f.values[5] == 0);

    Bank r;
    range::randomise (Param::offset, { 0, 63 }, 9, 1, r.setter());
    bool early = false, late = false;

    for (int v : r.values)
    {
        CHECK (v >= -63 && v <= 63);
        early = early || v < 0;
        late = late || v > 0;
    }

    CHECK (early && late); // the whole span, both sides of the grid
}

TEST (subrows_pack_holds_four_subrows_and_round_trips_every_order)
{
    std::array<int, 4> order { 0, 1, 2, 3 };
    int checked = 0;

    do
    {
        for (int count = 0; count <= 4; ++count)
            for (int tall = 0; tall < 16; ++tall)
                for (int expanded = 0; expanded < 2; ++expanded)
                {
                    subrows::View view;
                    view.count = count;
                    view.expanded = expanded != 0 && count > 0;

                    for (int i = 0; i < count; ++i)
                        view.sub[static_cast<std::size_t> (i)] = { static_cast<Param> (order[static_cast<std::size_t> (i)]), ((tall >> i) & 1) != 0 };

                    const auto back = subrows::unpack (subrows::pack (view));
                    bool same = back.count == view.count && back.expanded == view.expanded;

                    for (int i = 0; i < count; ++i)
                        same = same && back.sub[static_cast<std::size_t> (i)].param == view.sub[static_cast<std::size_t> (i)].param
                               && back.sub[static_cast<std::size_t> (i)].tall == view.sub[static_cast<std::size_t> (i)].tall;

                    CHECK (same);
                    ++checked;
                }
    } while (std::next_permutation (order.begin(), order.end()));

    CHECK (checked == 24 * 5 * 16 * 2);
    CHECK (subrows::kMax == 4);

    // Four sub-rows with Offset last as a tall lane: count 4 needs the third count bit.
    subrows::View full;
    full.count = 4;
    full.expanded = true;
    full.sub = { subrows::Entry { Param::velocity, false }, subrows::Entry { Param::chance, false }, subrows::Entry { Param::repeat, false },
                 subrows::Entry { Param::offset, true } };
    const auto bits = subrows::pack (full);
    CHECK ((bits & subrows::kCountMask) == 4u && (bits & subrows::kExpandedBit) != 0);
    const auto back = subrows::unpack (bits);
    CHECK (back.count == 4 && back.indexOf (Param::offset) == 3 && back.sub[3].tall && back.expanded);
}

TEST (subrows_unpack_skips_corrupt_and_repeated_entries)
{
    CHECK (subrows::unpack (0).count == 0 && ! subrows::unpack (0).expanded);

    // Two sub-rows, both Chance: the repeat is dropped.
    const std::uint32_t twice = 2u | subrows::kExpandedBit | (1u << subrows::kFirstShift) | (1u << (subrows::kFirstShift + subrows::kFieldBits));
    const auto v = subrows::unpack (twice);
    CHECK (v.count == 1 && v.sub[0].param == Param::chance && v.expanded);

    // A count of 7 (more than there are values) reads at most four.
    std::uint32_t seven = 7u;

    for (int i = 0; i < 4; ++i)
        seven |= static_cast<std::uint32_t> (3 - i) << (subrows::kFirstShift + subrows::kFieldBits * i);

    const auto w = subrows::unpack (seven);
    CHECK (w.count == 4 && w.sub[0].param == Param::offset && w.sub[3].param == Param::velocity);

    // Unfolded with no sub-rows left: folded.
    CHECK (! subrows::unpack (subrows::kExpandedBit).expanded);

    // pack clips a count out of range instead of spilling into the flag.
    subrows::View bad;
    bad.count = 9;
    CHECK ((subrows::pack (bad) & subrows::kCountMask) == 4u);
}

TEST (track_columns_put_offset_and_channel_between_swing_and_lock_and_fit_the_width)
{
    CHECK (trackcols::kCount == 12);
    CHECK (trackcols::offset == trackcols::swing + 1 && trackcols::channel == trackcols::offset + 1 && trackcols::lock == trackcols::channel + 1); // E37
    CHECK (std::strcmp (trackcols::kTitles[trackcols::channel], "Chan") == 0);
    CHECK (std::strcmp (trackcols::kTitles[trackcols::offset], "Offset") == 0);
    CHECK (std::strcmp (trackcols::kTitles[trackcols::swing], "Swing") == 0 && std::strcmp (trackcols::kTitles[trackcols::lock], "Lock") == 0);

    for (const float width : { 640.0f, 676.0f, 766.0f, 900.0f, 1400.0f })
    {
        float previousEnd = -1.0f;

        for (int i = 0; i < trackcols::kCount; ++i)
        {
            const auto s = trackcols::span (i, width);
            CHECK (s.end > s.start);
            CHECK (s.start > previousEnd); // in order, with a gap, never overlapping
            CHECK (s.start >= 0.0f && s.end <= width);
            previousEnd = s.end;
        }

        CHECK (previousEnd >= width * 0.99f); // the table spans the cells area, as before (it ended at 762 of 766)
    }

    // At the default width every gap is 6 px and Offset is wide enough for "-63 ms".
    for (int i = 1; i < trackcols::kCount; ++i)
        CHECK (trackcols::kX[i] == trackcols::kX[i - 1] + trackcols::kW[i - 1] + 6.0f);

    CHECK (trackcols::span (trackcols::hide, trackcols::kDesignWidth).end == 762.0f);
    CHECK (trackcols::kW[trackcols::offset] >= 56.0f && trackcols::kW[trackcols::channel] >= 44.0f);
}
