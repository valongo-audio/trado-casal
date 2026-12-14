#include "check.h"

#include "RangeOps.h"

#include <map>
#include <vector>

using namespace trado;
using draw::Param;
using range::Range;

namespace
{
/** A bank of values to operate on, one per step. */
struct Bank
{
    std::map<int, int> v;
    int get (int s) const { auto it = v.find (s); return it == v.end() ? -1000 : it->second; }
    auto setter() { return [this] (int s, int value) { v[s] = value; }; }
    auto getter() const { return [this] (int s) { return get (s); }; }
};
} // namespace

TEST (range_normalised_orders_and_clips)
{
    CHECK (range::normalised (5, 2, 16).first == 2 && range::normalised (5, 2, 16).last == 5);
    CHECK (range::normalised (-4, 3, 16).first == 0);
    CHECK (range::normalised (10, 99, 16).last == 15);
    CHECK (range::normalised (40, 99, 16).first == 15 && range::normalised (40, 99, 16).last == 15); // fully outside: one step
    CHECK (range::normalised (2, 2, 16).length() == 1);
    CHECK (range::normalised (2, 5, 16).contains (5) && ! range::normalised (2, 5, 16).contains (6));
}

TEST (range_ramp_up_goes_from_minimum_to_maximum)
{
    Bank b;
    range::ramp (Param::velocity, { 0, 4 }, true, b.setter());
    CHECK (b.v.size() == 5);
    CHECK (b.get (0) == 1 && b.get (4) == 127);
    CHECK (b.get (2) == 64); // 1 + 126 / 2
    for (int s = 1; s <= 4; ++s)
        CHECK (b.get (s) > b.get (s - 1));
}

TEST (range_ramp_down_goes_from_maximum_to_minimum)
{
    Bank b;
    range::ramp (Param::chance, { 3, 7 }, false, b.setter());
    CHECK (b.get (3) == 100 && b.get (7) == 0 && b.get (5) == 50);
    CHECK (b.get (2) == -1000 && b.get (8) == -1000); // nothing outside the range
}

TEST (range_ramp_on_note_repeat_stays_in_1_to_4)
{
    Bank b;
    range::ramp (Param::repeat, { 0, 15 }, true, b.setter());
    CHECK (b.get (0) == 1 && b.get (15) == 4);
    for (const auto& [s, value] : b.v)
        CHECK (value >= 1 && value <= 4);
}

TEST (range_ramp_on_a_single_step_writes_the_end_value)
{
    Bank up, down;
    range::ramp (Param::velocity, { 6, 6 }, true, up.setter());
    range::ramp (Param::velocity, { 6, 6 }, false, down.setter());
    CHECK (up.v.size() == 1 && up.get (6) == 127);
    CHECK (down.v.size() == 1 && down.get (6) == 1);
}

TEST (range_flat_sets_every_step_and_clamps)
{
    Bank b;
    range::flat (Param::velocity, { 2, 5 }, 80, b.setter());
    CHECK (b.v.size() == 4 && b.get (2) == 80 && b.get (5) == 80);

    range::flat (Param::chance, { 0, 1 }, 150, b.setter());
    CHECK (b.get (0) == 100 && b.get (1) == 100);
    range::flat (Param::repeat, { 0, 0 }, 0, b.setter());
    CHECK (b.get (0) == 1);
}

TEST (range_hash_is_deterministic_and_in_0_1)
{
    CHECK (range::hash01 (7, 3, 9) == range::hash01 (7, 3, 9));
    CHECK (range::hash01 (7, 3, 9) != range::hash01 (8, 3, 9));
    CHECK (range::hash01 (7, 3, 9) != range::hash01 (7, 4, 9));
    CHECK (range::hash01 (7, 3, 9) != range::hash01 (7, 3, 10));

    for (std::uint32_t seed = 0; seed < 50; ++seed)
        for (int s = 0; s < 64; ++s)
        {
            const float h = range::hash01 (seed, 5, s);
            CHECK (h >= 0.0f && h < 1.0f);
        }
}

TEST (range_randomise_is_repeatable_stays_in_range_and_varies)
{
    Bank a, b, c;
    range::randomise (Param::velocity, { 0, 31 }, 42, 3, a.setter());
    range::randomise (Param::velocity, { 0, 31 }, 42, 3, b.setter());
    range::randomise (Param::velocity, { 0, 31 }, 43, 3, c.setter());
    CHECK (a.v == b.v);
    CHECK (a.v != c.v);

    int distinct = 0, last = -1;
    for (const auto& [s, value] : a.v)
    {
        CHECK (value >= 1 && value <= 127);
        distinct += value != last;
        last = value;
    }
    CHECK (distinct > 16);

    Bank r;
    range::randomise (Param::repeat, { 0, 63 }, 1, 0, r.setter());
    bool seen[5] {};
    for (const auto& [s, value] : r.v)
    {
        CHECK (value >= 1 && value <= 4);
        seen[value] = true;
    }
    CHECK (seen[1] && seen[2] && seen[3] && seen[4]);
}

TEST (range_nudge_adds_ten_percent_of_the_span_and_clamps)
{
    CHECK (range::nudgeAmount (Param::velocity) == 13);
    CHECK (range::nudgeAmount (Param::chance) == 10);
    CHECK (range::nudgeAmount (Param::repeat) == 1);

    Bank b;
    b.v = { { 0, 100 }, { 1, 120 }, { 2, 5 } };
    range::nudge (Param::velocity, { 0, 2 }, +1, b.getter(), b.setter());
    CHECK (b.get (0) == 113 && b.get (1) == 127 && b.get (2) == 18);
    range::nudge (Param::velocity, { 0, 2 }, -1, b.getter(), b.setter());
    CHECK (b.get (0) == 100 && b.get (1) == 114 && b.get (2) == 5);

    Bank c;
    c.v = { { 0, 95 }, { 1, 4 } };
    range::nudge (Param::chance, { 0, 1 }, +1, c.getter(), c.setter());
    CHECK (c.get (0) == 100 && c.get (1) == 14);
    range::nudge (Param::chance, { 0, 1 }, -1, c.getter(), c.setter());
    range::nudge (Param::chance, { 0, 1 }, -1, c.getter(), c.setter());
    CHECK (c.get (0) == 80 && c.get (1) == 0);

    Bank r;
    r.v = { { 0, 1 }, { 1, 3 }, { 2, 4 } };
    range::nudge (Param::repeat, { 0, 2 }, +1, r.getter(), r.setter());
    CHECK (r.get (0) == 2 && r.get (1) == 4 && r.get (2) == 4);
}

TEST (range_invert_mirrors_inside_the_parameters_range)
{
    Bank b;
    b.v = { { 0, 1 }, { 1, 127 }, { 2, 100 }, { 3, 64 } };
    range::invert (Param::velocity, { 0, 3 }, b.getter(), b.setter());
    CHECK (b.get (0) == 127 && b.get (1) == 1 && b.get (2) == 28 && b.get (3) == 64);

    Bank c;
    c.v = { { 0, 0 }, { 1, 30 }, { 2, 100 } };
    range::invert (Param::chance, { 0, 2 }, c.getter(), c.setter());
    CHECK (c.get (0) == 100 && c.get (1) == 70 && c.get (2) == 0);

    Bank r;
    r.v = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 4 } };
    range::invert (Param::repeat, { 0, 3 }, r.getter(), r.setter());
    CHECK (r.get (0) == 4 && r.get (1) == 3 && r.get (2) == 2 && r.get (3) == 1);

    range::invert (Param::repeat, { 0, 3 }, r.getter(), r.setter()); // twice = identity
    CHECK (r.get (0) == 1 && r.get (3) == 4);
}

TEST (range_operations_only_touch_the_range)
{
    Bank b;
    b.v = { { 4, 50 }, { 5, 50 }, { 6, 50 }, { 7, 50 } };
    range::nudge (Param::chance, { 5, 6 }, +1, b.getter(), b.setter());
    CHECK (b.get (4) == 50 && b.get (5) == 60 && b.get (6) == 60 && b.get (7) == 50);
}
