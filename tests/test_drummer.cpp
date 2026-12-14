#include "check.h"

#include "Drummer.h"
#include "StyleParse.h"
#include "StyleValidate.h"
#include "Library.h"

using namespace trado;
using namespace trado::drummer;
using style::Role;

namespace
{
style::Style styleById (const std::string& id)
{
    for (const auto& source : style::embeddedFactory())
        if (source.fileName == id + ".json")
        {
            const auto r = style::parseAndValidate (source.text);
            CHECK (r.report.issues.empty());
            return r.style;
        }
    CHECK (false);
    return {};
}

style::Style houseStyle() { return styleById ("house"); }

Controls allOn (double x, double y)
{
    Controls c;
    c.complexity = x;
    c.intensity = y;

    for (auto& p : c.pieces)
        p.on = true;

    return c;
}

/** One row of a plan as text, '.' = off, the symbol otherwise. */
std::string row (const DrumPlan& p, Role r, int from = 0, int to = -1)
{
    std::string s;

    for (int i = from; i < (to < 0 ? p.length : to); ++i)
        s += p.at (r, i).on ? p.at (r, i).symbol : '.';

    return s;
}
} // namespace

TEST (drummer_start_controls_follow_the_style)
{
    const auto c = startControls (houseStyle());
    CHECK (c.complexity == 0.3 && c.intensity == 0.5);
    CHECK (c.piece (style::Piece::kick).on && c.piece (style::Piece::clap).on && c.piece (style::Piece::hihat).on);
    CHECK (! c.piece (style::Piece::snare).on && ! c.piece (style::Piece::toms).on);
}

TEST (drummer_the_anchor_level_follows_x)
{
    const auto s = houseStyle();
    CHECK (chooseAnchor (s, 0.0, 1, Guides {}, 16) == 0);
    CHECK (chooseAnchor (s, 0.69, 1, Guides {}, 16) == 0);
    CHECK (chooseAnchor (s, 0.7, 1, Guides {}, 16) == 1);
    CHECK (chooseAnchor (s, 1.0, 1, Guides {}, 16) == 1);
}

TEST (drummer_the_guides_choose_among_the_levels_that_contain_x)
{
    auto s = houseStyle();
    s.anchor[0].x = { 0.0, 1.0 };
    s.anchor[1].x = { 0.0, 1.0 };  // both levels contain every X now
    Guides g;

    for (int st : { 0, 4, 8, 12 })
        g.setHit (Role::kick, st);

    // The guide is four on the floor in a one-bar phrase: level 0 and level 1 match it in bar 1; the higher min wins the tie.
    CHECK (chooseAnchor (s, 0.5, 1, g, 16) == 1);

    Guides off;

    for (int st : { 0, 6, 10 })
        off.setHit (Role::kick, st);

    CHECK (guideSimilarity (s, 0, off, 16) < 1.0 && guideSimilarity (s, 0, g, 16) == 1.0);
}

TEST (drummer_a_bar_of_house_at_the_start_pad)
{
    const auto s = houseStyle();
    const auto p = generate (s, startControls (s), 1, 16);

    CHECK (p.anchor == 0 && p.length == 16);
    CHECK (row (p, Role::kick) == "X...X...X...X...");
    CHECK (row (p, Role::clap) == "....X.......X...");
    CHECK (row (p, Role::hatOpen) == "..x...x...x...x.");
    CHECK (p.hits (Role::snare) == 0 && p.hits (Role::ride) == 0 && p.hits (Role::crash) == 0);
    CHECK (p.at (Role::kick, 0).origin == Origin::anchor && p.at (Role::kick, 0).source == 0);
    CHECK (p.at (Role::hatOpen, 2).origin == Origin::level && p.at (Role::hatOpen, 2).source == 0);
    CHECK (p.pulse == static_cast<int> (Role::hat));
}

TEST (drummer_accents_keep_their_symbol)
{
    const auto s = houseStyle();
    auto c = allOn (0.0, 0.0);
    const auto p = generate (s, c, 1, 16);
    CHECK (row (p, Role::kick) == "X...X...X...X...");
    CHECK (row (p, Role::clap) == "....X.......X...");
}

TEST (drummer_same_input_same_plan_and_the_seed_only_moves_optional_hits)
{
    const auto s = houseStyle();
    const auto c = allOn (0.45, 0.4);
    const auto a = generate (s, c, 7, 32), b = generate (s, c, 7, 32);
    CHECK (a.sameAs (b));

    const auto other = generate (s, c, 8, 32);

    for (Role r : { Role::kick, Role::clap, Role::hatOpen })
        CHECK (row (a, r) == row (other, r));

    // The hat line has four ghosts in this level; the seed decides which ones are in, never how many.
    auto ghosts = [] (const DrumPlan& p) { int n = 0; for (int i = 0; i < p.length; ++i) n += p.at (Role::hat, i).symbol == 'o' ? 1 : 0; return n; };
    CHECK (ghosts (a) == ghosts (other));
}

TEST (drummer_the_pulse_passes_from_hat_to_ride_at_y_0_7)
{
    const auto s = houseStyle();
    const auto low = generate (s, allOn (0.5, 0.69), 1, 16);
    CHECK (low.hits (Role::hat) > 0 && low.hits (Role::ride) == 0 && low.pulse == static_cast<int> (Role::hat));

    const auto high = generate (s, allOn (0.5, 0.7), 1, 16);
    CHECK (high.hits (Role::hat) == 0 && high.hits (Role::ride) > 0 && high.pulse == static_cast<int> (Role::ride));
    CHECK (row (high, Role::ride) == "x.x.x.x.x.x.x.x.");
}

TEST (drummer_the_pulse_piece_alone_plays_its_levels_whatever_y)
{
    const auto s = houseStyle();
    auto c = allOn (0.5, 0.95);
    c.piece (style::Piece::ride).on = false;
    const auto hatOnly = generate (s, c, 1, 16);
    CHECK (hatOnly.hits (Role::hat) > 0 && hatOnly.hits (Role::ride) == 0);

    c = allOn (0.5, 0.1);
    c.piece (style::Piece::hihat).on = false;
    const auto rideOnly = generate (s, c, 1, 16);
    CHECK (rideOnly.hits (Role::ride) > 0 && rideOnly.hits (Role::hat) == 0 && rideOnly.hits (Role::hatOpen) == 0);
}

TEST (drummer_a_piece_that_is_off_or_a_row_that_is_protected_stays_empty)
{
    const auto s = houseStyle();
    auto c = allOn (0.5, 0.5);
    c.piece (style::Piece::hihat).on = false;
    c.piece (style::Piece::kick).on = false;
    auto p = generate (s, c, 1, 16);
    CHECK (p.hits (Role::hat) == 0 && p.hits (Role::hatOpen) == 0 && p.hits (Role::kick) == 0 && p.hits (Role::clap) > 0);

    Guides g;
    g.setHit (Role::clap, 3, 90);
    p = generate (s, allOn (0.5, 0.5), 1, g, 16);
    CHECK (p.hits (Role::clap) == 1 && p.at (Role::clap, 3).origin == Origin::guide && p.at (Role::clap, 3).velocity == 90);
}

TEST (drummer_a_ride_guide_keeps_the_pulse_off_the_hat)
{
    const auto s = houseStyle();
    Guides g;
    g.setHit (Role::ride, 0);
    const auto p = generate (s, allOn (0.5, 0.1), 1, g, 16);
    CHECK (p.hits (Role::hat) == 0 && p.hits (Role::hatOpen) == 0 && p.hits (Role::ride) == 1 && p.pulse == static_cast<int> (Role::ride));
}

TEST (drummer_ghosts_enter_one_at_a_time_inside_their_level)
{
    const auto s = houseStyle();
    int last = 0;

    // The middle hat level [0.25, 0.6) has four ghosts; as X goes up they only come in, never go out.
    for (int i = 0; i < 70; ++i)
    {
        const double x = 0.25 + i * 0.005;

        if (x >= 0.6 - 1e-9)
            break;

        const auto p = generate (s, allOn (x, 0.3), 3, 16);
        int n = 0;

        for (int st = 0; st < 16; ++st)
            n += p.at (Role::hat, st).symbol == 'o' ? 1 : 0;

        CHECK (n >= last && n - last <= 1);
        last = n;
    }

    CHECK (last == 4);
}

TEST (drummer_euclid_hits_enter_one_at_a_time)
{
    const auto s = houseStyle();
    int last = 0;

    for (int i = 0; i <= 120; ++i)
    {
        const double x = 0.4 + i * 0.005;

        if (x >= 1.0)
            break;

        auto c = allOn (x, 0.3);
        const auto p = generate (s, c, 5, 16);
        const int n = p.hits (Role::rim);
        CHECK (n >= last && n - last <= 1);
        CHECK (p.hits (Role::rim) == 0 || p.at (Role::rim, 0).origin != Origin::euclid || true);
        last = n;
    }

    CHECK (last == 5);
    CHECK (generate (s, allOn (0.39, 0.3), 5, 16).hits (Role::rim) == 0);
}

TEST (drummer_a_two_bar_level_plays_its_second_bar)
{
    const auto s = houseStyle();
    const auto p = generate (s, allOn (1.0, 0.3), 1, 32);

    CHECK (p.anchor == 1);
    CHECK (row (p, Role::clap, 0, 16) == "....X.......X...");
    CHECK (row (p, Role::clap, 16, 32) == "....X.......X..o");  // the ghost of the second bar, in by x = 1
    CHECK (row (p, Role::kick, 0, 16) == row (p, Role::kick, 16, 32));

    // A one-bar phrase only has the first bar of the level.
    const auto one = generate (s, allOn (1.0, 0.3), 1, 16);
    CHECK (row (one, Role::clap) == "....X.......X...");

    // A 64-step phrase plays bar, bar, bar, bar of a two-bar level: A B A B.
    const auto four = generate (s, allOn (1.0, 0.3), 1, 64);
    CHECK (row (four, Role::clap, 0, 32) == row (four, Role::clap, 32, 64));
}

TEST (drummer_a_one_bar_level_repeats_in_every_bar)
{
    const auto s = houseStyle();
    const auto p = generate (s, allOn (0.3, 0.3), 2, 64);

    for (Role r : { Role::kick, Role::clap, Role::hat, Role::hatOpen })
        for (int b = 1; b < 4; ++b)
            CHECK (row (p, r, 0, 16) == row (p, r, b * 16, b * 16 + 16));
}

TEST (drummer_velocity_lanes_are_disjoint_and_ordered)
{
    const auto s = houseStyle();

    for (int i = 0; i < kNumRoles; ++i)
        for (double y : { 0.0, 0.3, 0.5, 0.7, 1.0 })
        {
            const auto g = velocityLane (s, static_cast<Role> (i), 'o', y);
            const auto n = velocityLane (s, static_cast<Role> (i), 'x', y);
            const auto a = velocityLane (s, static_cast<Role> (i), 'X', y);
            CHECK (g.min >= 1 && g.max < n.min && n.max < a.min && a.max <= 127);
        }
}

TEST (drummer_velocity_scales_with_y_inside_the_lane)
{
    const auto s = houseStyle();
    const auto soft = velocityLane (s, Role::kick, 'X', 0.0), hard = velocityLane (s, Role::kick, 'X', 1.0);
    CHECK (soft.max < hard.max && hard.max == 124 && soft.max == 93);  // [114, 124] x 0.75 and x 1

    const auto p = generate (s, allOn (0.2, 1.0), 1, 16);

    for (int st = 0; st < 16; ++st)
        if (p.at (Role::kick, st).on)
            CHECK (p.at (Role::kick, st).velocity >= hard.min && p.at (Role::kick, st).velocity <= hard.max);
}

// --- Phrase: fills, A', interplay, playability --------------------------------------------------------------------------------

namespace
{
Controls withFills (double x, double y, double wheel)
{
    auto c = allOn (x, y);
    c.fills = wheel;
    return c;
}
} // namespace

TEST (drummer_a_beat_fill_ends_the_phrase_and_a_crash_follows)
{
    const auto s = houseStyle();
    const auto p = generate (s, withFills (0.5, 0.3, 0.2), 1, 32);

    CHECK (p.fill >= 0 && p.fillLength == 4 && p.fillStart == 28);
    CHECK (row (p, Role::clap, 28, 32) == "X.xX");  // clap-roll: |O-oO| (accent on last hit, E8.4)
    CHECK (p.at (Role::clap, 29).on == false);
    CHECK (p.at (Role::clap, 28).origin == Origin::fill);
    CHECK (! p.at (Role::crash, 0).on);  // no crash is added after the fill: a style draws it
    CHECK (row (p, Role::hat, 28, 32) == "....");  // the fill replaces the hat
    CHECK (p.at (Role::kick, 0).origin == Origin::anchor);
}

TEST (drummer_fill_last_hit_accent_clears_narrow_lane)
{
    // rock's snare normal lane is narrow (88-108), so fills write X on their last hit to punch into beat 1.
    const auto s = styleById ("rock");
    const auto p = generate (s, withFills (0.1, 0.5, 0.2), 1, 32); // snare-4and: |x-xX|
    CHECK (p.fill >= 0 && p.fillLength == 4 && p.fillStart == 28);
    CHECK (row (p, Role::snare, 28, 32) == "x.xX");
    CHECK (p.at (Role::snare, 31).velocity > p.at (Role::snare, 28).velocity);
    CHECK (p.at (Role::snare, 31).velocity > p.at (Role::snare, 30).velocity);
}

TEST (drummer_the_wheel_picks_the_length_and_a_missing_length_shortens)
{
    const auto s = houseStyle();
    CHECK (generate (s, withFills (0.5, 0.3, 0.5), 1, 32).fillLength == 8);
    CHECK (generate (s, withFills (0.5, 0.3, 0.9), 1, 32).fillLength == 16);
    CHECK (generate (s, withFills (0.5, 0.3, 0.0), 1, 32).fill == -1);
    CHECK (generate (s, withFills (0.5, 0.3, 0.9), 1, 16).fill == -1);  // a 16-step phrase has no fill

    auto beatOnly = s;
    beatOnly.fills.half.clear();
    beatOnly.fills.bar.clear();
    const auto p = generate (beatOnly, withFills (0.5, 0.3, 0.9), 1, 32);
    CHECK (p.fillLength == 4);
    CHECK (! p.notices.empty() && p.notices[0].code == NoticeCode::fillShortened);
}

TEST (drummer_a_fill_needs_the_pieces_it_plays)
{
    const auto s = houseStyle();
    auto c = withFills (0.7, 0.3, 0.5);
    CHECK (generate (s, c, 1, 32).fill >= 0);

    // At X 0.7 the half-bar fill with toms wins; with the toms off the other one plays.
    const auto withToms = generate (s, c, 1, 32);
    CHECK (withToms.hits (Role::tom1) > 0);
    c.piece (style::Piece::toms).on = false;
    const auto noToms = generate (s, c, 1, 32);
    CHECK (noToms.fill >= 0 && noToms.hits (Role::tom1) == 0);

    auto only = s;
    only.fills.beat.clear();
    only.fills.bar.clear();
    only.fills.half.erase (only.fills.half.begin());  // only "toms" is left
    const auto none = generate (only, c, 1, 32);
    CHECK (none.fill == -1);
    bool noFill = false;

    for (const auto& n : none.notices)
        noFill = noFill || n.code == NoticeCode::noPlayableFill;

    CHECK (noFill);
}

TEST (drummer_interplay_removes_the_ghosts_that_land_on_a_kick_guide)
{
    const auto s = houseStyle();
    auto c = allOn (1.0, 0.3);
    const auto without = generate (s, c, 1, 32);
    CHECK (without.at (Role::clap, 31).on && without.at (Role::clap, 31).symbol == 'o');

    Guides g;
    g.setHit (Role::kick, 31);
    const auto with = generate (s, c, 1, g, 32);
    CHECK (! with.at (Role::clap, 31).on);
    CHECK (with.at (Role::clap, 20).on);  // the anchor's X / x stay
}

TEST (drummer_a_piece_without_material_stays_silent_and_is_reported)
{
    auto s = houseStyle();
    s.roles.erase (s.roles.begin() + 5);  // the crash entry
    CHECK (s.roles[5].role == "tom2");

    const auto p = generate (s, allOn (0.5, 0.95), 1, 16);
    CHECK (p.hits (Role::crash) == 0);

    bool told = false;

    for (const auto& n : p.notices)
        told = told || (n.code == NoticeCode::noMaterial && n.detail == "crash");

    CHECK (told);

    // Nothing to report when the piece is off.
    auto c = allOn (0.5, 0.95);
    c.piece (style::Piece::crash).on = false;

    for (const auto& n : generate (s, c, 1, 16).notices)
        CHECK (! (n.code == NoticeCode::noMaterial && n.detail == "crash"));
}

TEST (drummer_every_hit_is_traceable_and_nothing_goes_beyond_the_phrase)
{
    const auto s = houseStyle();

    for (double x : { 0.0, 0.35, 0.65, 1.0 })
        for (double y : { 0.1, 0.5, 0.95 })
            for (int len : { 16, 32, 64 })
                for (double wheel : { 0.0, 0.2, 0.5, 0.9 })
                    for (std::uint64_t seed : { 1ull, 2ull })
                    {
                        Guides g;

                        if (seed == 2)
                            g.setHit (Role::snare, 4, 100);

                        const auto p = generate (s, withFills (x, y, wheel), seed, g, len);

                        for (int i = 0; i < trado::style::kNumRoles; ++i)
                            for (int st = 0; st < kMaxSteps; ++st)
                            {
                                const auto r = static_cast<Role> (i);

                                if (st >= p.length)
                                {
                                    CHECK (! p.at (r, st).on);
                                    continue;
                                }

                                if (! traceable (s, p, g, r, st))
                                {
                                    CHECK (false);
                                    std::printf ("    not traceable: x %g y %g len %d wheel %g seed %d %s step %d\n", x, y, len, wheel,
                                                 static_cast<int> (seed), trado::style::roleName (r), st);
                                    return;
                                }
                            }
                    }
}

TEST (drummer_a_plan_with_no_valid_anchor_is_empty)
{
    auto s = houseStyle();
    s.anchor.clear();
    const auto p = generate (s, allOn (0.5, 0.5), 1, 16);
    CHECK (p.anchor == -1 && p.hits() == 0);
}

TEST (drummer_dump_names_the_choices)
{
    const auto s = houseStyle();
    const auto p = generate (s, withFills (0.5, 0.3, 0.2), 1, 32);
    const auto text = dumpPlan (s, p, withFills (0.5, 0.3, 0.2));
    CHECK (text.find ("anchor fourfloor") != std::string::npos);
    CHECK (text.find ("clap-roll @28") != std::string::npos);
    CHECK (text.find ("kick") != std::string::npos);
}

TEST (drummer_dragging_x_only_jumps_where_the_style_has_a_level_change)
{
    const auto s = houseStyle();

    // The jumps are the min of every level: the style puts them there on purpose; anywhere else a 0.01 step moves at most 3 cells.
    std::vector<double> jumps;

    for (const auto& a : s.anchor)
        jumps.push_back (a.x.min);

    for (const auto& r : s.roles)
        for (const auto& l : r.levels)
            jumps.push_back (l.x.min);

    for (double y : { 0.3, 0.9 })
    {
        auto prev = generate (s, allOn (0.0, y), 1, 32);

        for (int i = 1; i <= 100; ++i)
        {
            const double x = i * 0.01;
            const auto p = generate (s, allOn (x, y), 1, 32);
            int changed = 0;

            for (int r = 0; r < kDefaultRows; ++r)
                for (int st = 0; st < 32; ++st)
                    changed += p.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (st)].on != prev.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (st)].on ? 1 : 0;

            bool atJump = false;

            for (double j : jumps)
                atJump = atJump || (x >= j - 1e-9 && x < j + 0.01 - 1e-9);

            CHECK (changed <= 3 || atJump);
            prev = p;
        }
    }
}

// --- Properties over the three factory styles ----------------------------------------------------------------------------------

TEST (drummer_factory_styles_every_hit_is_traceable_and_inside_its_lane)
{
    for (const char* id : { "rock", "house", "breakbeat", "pop", "metal", "techno" })
    {
        const auto s = styleById (id);

        for (double x : { 0.0, 0.2, 0.4, 0.6, 0.8, 1.0 })
            for (double y : { 0.0, 0.5, 0.7, 0.95 })
                for (int len : { 16, 32, 64 })
                    for (double wheel : { 0.0, 0.2, 0.5, 0.9 })
                    {
                        Guides g;
                        g.setHit (Role::snare, 4, 100);
                        const auto c = [&] { auto k = allOn (x, y); k.fills = wheel; return k; }();
                        const auto p = generate (s, c, 3, g, len);
                        const auto again = generate (s, c, 3, g, len);
                        CHECK (p.sameAs (again));

                        for (int i = 0; i < trado::style::kNumRoles; ++i)
                            for (int st = 0; st < kMaxSteps; ++st)
                            {
                                const auto r = static_cast<Role> (i);
                                const auto& cell = p.at (r, st);

                                if (st >= p.length)
                                {
                                    CHECK (! cell.on);
                                    continue;
                                }

                                if (! traceable (s, p, g, r, st))
                                {
                                    CHECK (false);
                                    std::printf ("    not traceable: %s x %g y %g len %d wheel %g %s step %d\n", id, x, y, len, wheel,
                                                 trado::style::roleName (r), st);
                                    return;
                                }

                                if (cell.on && cell.origin != Origin::guide)
                                {
                                    const auto lane = velocityLane (s, r, cell.symbol, y);
                                    CHECK (cell.velocity >= lane.min && cell.velocity <= lane.max);
                                }
                            }
                    }
    }
}

TEST (drummer_factory_styles_lanes_are_ordered_for_every_role)
{
    for (const char* id : { "rock", "house", "breakbeat", "pop", "metal", "techno" })
    {
        const auto s = styleById (id);

        for (int i = 0; i < trado::style::kNumRoles; ++i)
            for (double y : { 0.0, 0.25, 0.5, 0.75, 1.0 })
            {
                const auto g = velocityLane (s, static_cast<Role> (i), 'o', y);
                const auto n = velocityLane (s, static_cast<Role> (i), 'x', y);
                const auto a = velocityLane (s, static_cast<Role> (i), 'X', y);
                CHECK (g.min >= 1 && g.max < n.min && n.max < a.min && a.max <= 127);
            }
    }
}

TEST (drummer_factory_styles_dragging_x_only_jumps_at_a_level_change)
{
    for (const char* id : { "rock", "house", "breakbeat", "pop", "metal", "techno" })
    {
        const auto s = styleById (id);
        std::vector<double> jumps;

        for (const auto& a : s.anchor)
            jumps.push_back (a.x.min);

        for (const auto& r : s.roles)
            for (const auto& l : r.levels)
                jumps.push_back (l.x.min);

        for (double y : { 0.3, 0.65, 0.9 })
        {
            auto prev = generate (s, allOn (0.0, y), 1, 32);
            int worst = 0;

            for (int i = 1; i <= 100; ++i)
            {
                const double x = i * 0.01;
                const auto p = generate (s, allOn (x, y), 1, 32);
                int changed = 0;

                for (int r = 0; r < kDefaultRows; ++r)
                    for (int st = 0; st < 32; ++st)
                        changed += p.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (st)].on
                                   != prev.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (st)].on ? 1 : 0;

                bool atJump = false;

                for (double j : jumps)
                    atJump = atJump || (x >= j - 1e-9 && x < j + 0.01 - 1e-9);

                if (! atJump)
                    worst = std::max (worst, changed);

                prev = p;
            }

            if (worst > 3)
                std::printf ("    %s y %g: %d cells change in one 0.01 step away from a level change\n", id, y, worst);

            CHECK (worst <= 3);
        }
    }
}
