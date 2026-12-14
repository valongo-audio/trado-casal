#include "check.h"

#include "ValueDraw.h"

#include <utility>
#include <vector>

using namespace trado;
using draw::Param;

namespace
{
using Writes = std::vector<std::pair<int, int>>; // (step, value)

Writes line (Param p, int s0, float v0, int s1, float v1, int numSteps = 16)
{
    Writes out;
    draw::fillLine (p, s0, v0, s1, v1, numSteps, [&] (int s, int v) { out.emplace_back (s, v); });
    return out;
}
} // namespace

TEST (draw_height_to_value_hits_the_extremes_per_parameter)
{
    // Top of the lane = maximum, bottom = minimum, for each parameter.
    CHECK (draw::valueFromHeight (Param::velocity, 0.0f, 100.0f) == 127);
    CHECK (draw::valueFromHeight (Param::velocity, 100.0f, 100.0f) == 1);
    CHECK (draw::valueFromHeight (Param::chance, 0.0f, 100.0f) == 100);
    CHECK (draw::valueFromHeight (Param::chance, 100.0f, 100.0f) == 0);
    CHECK (draw::valueFromHeight (Param::repeat, 0.0f, 100.0f) == 4);
    CHECK (draw::valueFromHeight (Param::repeat, 100.0f, 100.0f) == 1);
}

TEST (draw_height_outside_the_lane_is_clamped)
{
    CHECK (draw::valueFromHeight (Param::velocity, -50.0f, 100.0f) == 127);
    CHECK (draw::valueFromHeight (Param::velocity, 400.0f, 100.0f) == 1);
    CHECK (draw::valueFromHeight (Param::chance, -1.0f, 100.0f) == 100);
    CHECK (draw::valueFromHeight (Param::chance, 1000.0f, 100.0f) == 0);
    CHECK (draw::valueFromHeight (Param::velocity, 10.0f, 0.0f) == 1); // degenerate lane
}

TEST (draw_height_midpoint_values)
{
    CHECK (draw::valueFromHeight (Param::chance, 50.0f, 100.0f) == 50);
    CHECK (draw::valueFromHeight (Param::velocity, 50.0f, 100.0f) == 64); // 63.5 rounds up
    CHECK (draw::valueFromHeight (Param::chance, 75.0f, 100.0f) == 25);
}

TEST (draw_repeat_is_quantised_to_1_4)
{
    // Lane 100 px: value = round((1 - y/100) * 4), floored at 1.
    CHECK (draw::valueFromHeight (Param::repeat, 90.0f, 100.0f) == 1);  // 0.4 -> 0 -> 1
    CHECK (draw::valueFromHeight (Param::repeat, 70.0f, 100.0f) == 1);  // 1.2 -> 1
    CHECK (draw::valueFromHeight (Param::repeat, 50.0f, 100.0f) == 2);  // 2.0
    CHECK (draw::valueFromHeight (Param::repeat, 40.0f, 100.0f) == 2);  // 2.4
    CHECK (draw::valueFromHeight (Param::repeat, 30.0f, 100.0f) == 3);  // 2.8
    CHECK (draw::valueFromHeight (Param::repeat, 10.0f, 100.0f) == 4);  // 3.6

    for (int y = -10; y <= 110; ++y)
    {
        const int v = draw::valueFromHeight (Param::repeat, static_cast<float> (y), 100.0f);
        CHECK (v >= 1 && v <= 4);
    }
}

TEST (draw_quantise_clamps_to_the_cell_limits)
{
    CHECK (draw::quantise (Param::velocity, -5.0f) == 1);
    CHECK (draw::quantise (Param::velocity, 300.0f) == 127);
    CHECK (draw::quantise (Param::chance, -5.0f) == 0);
    CHECK (draw::quantise (Param::chance, 130.0f) == 100);
    CHECK (draw::quantise (Param::repeat, 9.0f) == 4);
    CHECK (draw::quantise (Param::repeat, 0.2f) == 1);
    CHECK (draw::quantise (Param::repeat, 2.5f) == 3);
}

TEST (draw_fraction_matches_the_bar_scale)
{
    CHECK (draw::fractionOf (Param::velocity, 127) == 1.0f);
    CHECK (draw::fractionOf (Param::chance, 50) == 0.5f);
    CHECK (draw::fractionOf (Param::repeat, 2) == 0.5f);

    // A value drawn at the height of its own bar comes back unchanged.
    for (auto p : { Param::velocity, Param::chance, Param::repeat })
        for (int v = draw::minOf (p); v <= draw::maxOf (p); ++v)
            CHECK (draw::valueFromHeight (p, 100.0f * (1.0f - draw::fractionOf (p, v)), 100.0f) == v);
}

TEST (draw_line_between_two_steps_includes_both_ends_and_no_gaps)
{
    const auto w = line (Param::chance, 2, 0.0f, 6, 100.0f);
    CHECK (w.size() == 5);
    CHECK (w[0] == std::make_pair (2, 0));
    CHECK (w[1] == std::make_pair (3, 25));
    CHECK (w[2] == std::make_pair (4, 50));
    CHECK (w[3] == std::make_pair (5, 75));
    CHECK (w[4] == std::make_pair (6, 100));
}

TEST (draw_line_in_reverse_order_gives_the_same_result)
{
    const auto fwd = line (Param::velocity, 3, 20.0f, 11, 100.0f);
    const auto rev = line (Param::velocity, 11, 100.0f, 3, 20.0f);
    CHECK (fwd == rev);
    CHECK (fwd.size() == 9);
    CHECK (fwd.front().first == 3 && fwd.back().first == 11);
    CHECK (fwd.front().second == 20 && fwd.back().second == 100);

    // Falling line: values never increase.
    const auto down = line (Param::velocity, 0, 120.0f, 15, 10.0f);
    for (size_t i = 1; i < down.size(); ++i)
        CHECK (down[i].second <= down[i - 1].second && down[i].first == down[i - 1].first + 1);
}

TEST (draw_line_across_a_big_mouse_jump_leaves_no_hole)
{
    const auto w = line (Param::velocity, 0, 1.0f, 15, 127.0f);
    CHECK (w.size() == 16);

    for (size_t i = 0; i < w.size(); ++i)
        CHECK (w[i].first == static_cast<int> (i));

    CHECK (w[0].second == 1 && w[15].second == 127);
}

TEST (draw_line_of_a_single_step_writes_just_that_step)
{
    const auto w = line (Param::velocity, 5, 40.0f, 5, 90.0f);
    CHECK (w.size() == 1);
    CHECK (w[0] == std::make_pair (5, 90));

    Writes r;
    draw::fillRamp (Param::chance, 7, 30, 7, 30, 16, [&] (int s, int v) { r.emplace_back (s, v); });
    CHECK (r.size() == 1 && r[0] == std::make_pair (7, 30));
}

TEST (draw_line_is_clamped_to_the_pattern_length)
{
    const auto w = line (Param::chance, 14, 0.0f, 20, 100.0f, 16); // 16 steps: only 14 and 15 exist
    CHECK (w.size() == 2);
    CHECK (w[0].first == 14 && w[1].first == 15);

    CHECK (line (Param::chance, -3, 10.0f, -1, 20.0f, 16).empty());
    CHECK (line (Param::chance, 0, 10.0f, 3, 20.0f, 0).empty());

    const auto neg = line (Param::chance, -2, 0.0f, 2, 100.0f, 16); // starts before the first step
    CHECK (neg.size() == 3 && neg.front().first == 0);
    CHECK (neg.front().second == 50); // the line keeps its slope: step 0 is half way
}

TEST (draw_ramp_uses_the_end_values_and_keeps_them)
{
    Writes w;
    draw::fillRamp (Param::velocity, 0, 20, 4, 100, 16, [&] (int s, int v) { w.emplace_back (s, v); });
    CHECK (w.size() == 5);
    CHECK (w[0].second == 20 && w[1].second == 40 && w[2].second == 60 && w[3].second == 80 && w[4].second == 100);

    Writes inv; // from a later step back to an earlier one
    draw::fillRamp (Param::velocity, 4, 100, 0, 20, 16, [&] (int s, int v) { inv.emplace_back (s, v); });
    CHECK (inv == w);
}

TEST (draw_ramp_of_repeat_quantises_and_stays_in_range)
{
    Writes w;
    draw::fillRamp (Param::repeat, 0, 1, 6, 4, 16, [&] (int s, int v) { w.emplace_back (s, v); });
    CHECK (w.size() == 7);
    CHECK (w.front().second == 1 && w.back().second == 4);

    for (size_t i = 0; i < w.size(); ++i)
    {
        CHECK (w[i].second >= 1 && w[i].second <= 4);
        if (i > 0)
            CHECK (w[i].second >= w[i - 1].second);
    }

    // 1, 1.5, 2, 2.5, 3, 3.5, 4 -> round half away from zero.
    CHECK (w[1].second == 2 && w[2].second == 2 && w[3].second == 3 && w[5].second == 4);
}

TEST (draw_ramp_limits_per_parameter)
{
    Writes w;
    draw::fillRamp (Param::chance, 0, 0, 10, 100, 16, [&] (int s, int v) { w.emplace_back (s, v); });
    CHECK (w.front().second == 0 && w.back().second == 100);

    Writes u;
    draw::fillLine (Param::velocity, 0, -50.0f, 4, 500.0f, 16, [&] (int s, int v) { u.emplace_back (s, v); });
    CHECK (u.front().second == 1 && u.back().second == 127);

    for (const auto& e : u)
        CHECK (e.second >= 1 && e.second <= 127);
}

TEST (draw_defaults_match_the_cell_defaults)
{
    CHECK (draw::defaultOf (Param::velocity) == cell::kDefaultVelocity);
    CHECK (draw::defaultOf (Param::chance) == cell::kDefaultChance);
    CHECK (draw::defaultOf (Param::repeat) == cell::kDefaultRepeat);
}

TEST (draw_line_writes_into_a_pattern_including_steps_that_are_off)
{
    Pattern pattern;
    CHECK (! pattern.get (0, 3));
    draw::fillLine (Param::velocity, 2, 10.0f, 5, 100.0f, pattern.getNumSteps(),
                    [&] (int s, int v) { pattern.setVelocity (0, s, v); });
    CHECK (pattern.getVelocity (0, 2) == 10);
    CHECK (pattern.getVelocity (0, 5) == 100);
    CHECK (pattern.getVelocity (0, 3) == 40 && pattern.getVelocity (0, 4) == 70);
    CHECK (! pattern.get (0, 3) && ! pattern.get (0, 4)); // the on/off state is untouched
}
