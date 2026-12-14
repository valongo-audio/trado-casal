#include "check.h"

// Test-only access to the raw cell words (bit 18 is the accent; bits 19..22 hold the step condition).
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#define private public
#include "Pattern.h"
#undef private

using namespace trado;

TEST (setters_do_not_touch_the_reserved_bits_18_to_22)
{
    Pattern p;
    constexpr std::uint32_t kReserved = cell::kReservedMask;
    CHECK (kReserved == (0x1fu << 18));

    for (int v : { 0, kDefaultRows - 1 })
        for (int s : { 0, 15, kMaxSteps - 1 })
        {
            const auto idx = static_cast<std::size_t> (v * kMaxSteps + s);
            p.cells[idx].fetch_or (kReserved);

            p.set (v, s, true);
            p.setVelocity (v, s, 127);
            p.setChance (v, s, 0);
            p.setRepeat (v, s, 4);
            CHECK ((p.cells[idx].load() & kReserved) == kReserved);

            p.set (v, s, false);
            p.setVelocity (v, s, 1);
            p.setChance (v, s, 100);
            p.setRepeat (v, s, 1);
            CHECK ((p.cells[idx].load() & kReserved) == kReserved);

            // Rejected values change nothing either.
            CHECK (! p.setVelocity (v, s, 128));
            CHECK (! p.setChance (v, s, 101));
            CHECK (! p.setRepeat (v, s, 5));
            CHECK ((p.cells[idx].load() & kReserved) == kReserved);

            // And the other direction: with the reserved bits clear, the setters do not set them.
            p.cells[idx].fetch_and (~kReserved);
            p.set (v, s, true);
            p.setVelocity (v, s, 127);
            p.setChance (v, s, 100);
            p.setRepeat (v, s, 4);
            CHECK ((p.cells[idx].load() & kReserved) == 0);
        }
}

TEST (accent_bit_has_its_own_setter_and_the_other_setters_leave_it_alone)
{
    Pattern p;

    for (int v : { 0, kDefaultRows - 1 })
        for (int s : { 0, 15, kMaxSteps - 1 })
        {
            const auto idx = static_cast<std::size_t> (v * kMaxSteps + s);
            CHECK (! p.getAccent (v, s));
            CHECK (! p.getCell (v, s).accent);

            p.set (v, s, true);
            p.setVelocity (v, s, 77);
            p.setChance (v, s, 33);
            p.setRepeat (v, s, 3);
            const auto others = p.cells[idx].load() & ~cell::kAccentMask;

            p.setAccent (v, s, true);
            CHECK (p.getAccent (v, s) && p.getCell (v, s).accent);
            CHECK ((p.cells[idx].load() & cell::kAccentMask) == cell::kAccentMask);
            CHECK ((p.cells[idx].load() & ~cell::kAccentMask) == others); // only bit 18 moved

            // The accent survives the other setters, including switching the step off.
            p.set (v, s, false);
            p.setVelocity (v, s, 1);
            p.setChance (v, s, 0);
            p.setRepeat (v, s, 4);
            p.setCell (v, s, { true, 55, 66, 2 });
            CHECK (p.getAccent (v, s));
            CHECK (p.getVelocity (v, s) == 55 && p.getChance (v, s) == 66 && p.getRepeat (v, s) == 2 && p.get (v, s));

            p.setAccent (v, s, false);
            CHECK (! p.getAccent (v, s));
            CHECK (p.getVelocity (v, s) == 55 && p.get (v, s)); // clearing it moves nothing else
        }

    // Out-of-range indices are ignored; clear() resets the accent with the rest of the cell.
    p.setAccent (-1, 0, true);
    p.setAccent (0, kMaxSteps, true);
    CHECK (! p.getAccent (-1, 0) && ! p.getAccent (0, kMaxSteps));
    p.setAccent (2, 2, true);
    p.clear();
    CHECK (! p.getAccent (2, 2));
}

TEST (groove_settings_have_defaults_ranges_and_reject_invalid_values)
{
    Pattern p;
    CHECK (p.getSwing() == 50 && p.getHumanizeVelocity() == 0 && p.getHumanizeTiming() == 0 && p.getAccentVelocity() == 127);

    CHECK (p.setSwing (75) && p.getSwing() == 75);
    CHECK (p.setSwing (50) && p.setSwing (66) && p.getSwing() == 66);
    CHECK (! p.setSwing (49) && ! p.setSwing (76) && p.getSwing() == 66);

    CHECK (p.setHumanizeVelocity (30) && p.getHumanizeVelocity() == 30);
    CHECK (! p.setHumanizeVelocity (31) && ! p.setHumanizeVelocity (-1) && p.getHumanizeVelocity() == 30);

    CHECK (p.setHumanizeTiming (20) && p.getHumanizeTiming() == 20);
    CHECK (! p.setHumanizeTiming (21) && ! p.setHumanizeTiming (-1) && p.getHumanizeTiming() == 20);

    CHECK (p.setAccentVelocity (1) && p.setAccentVelocity (110) && p.getAccentVelocity() == 110);
    CHECK (! p.setAccentVelocity (0) && ! p.setAccentVelocity (128) && p.getAccentVelocity() == 110);

    const auto g = p.getGroove();
    CHECK (g.swing == 66 && g.humanizeVelocity == 30 && g.humanizeTiming == 20 && g.accentVelocity == 110);

    p.clear(); // the groove belongs to the pattern settings, not to the cells
    CHECK (p.getSwing() == 66);
}

TEST (condition_bits_have_their_own_setter_and_the_other_setters_leave_them_alone)
{
    Pattern p;
    CHECK (condition::kCount <= 16); // fits the 4 bits

    for (int v : { 0, kDefaultRows - 1 })
        for (int s : { 0, 15, kMaxSteps - 1 })
        {
            const auto idx = static_cast<std::size_t> (v * kMaxSteps + s);
            CHECK (p.getCondition (v, s) == condition::kAlways);
            CHECK (p.getCell (v, s).condition == condition::kAlways);

            p.set (v, s, true);
            p.setVelocity (v, s, 77);
            p.setChance (v, s, 33);
            p.setRepeat (v, s, 3);
            p.setAccent (v, s, true);
            const auto others = p.cells[idx].load() & ~cell::kConditionMask;

            for (int c = 0; c < condition::kCount; ++c)
            {
                CHECK (p.setCondition (v, s, c));
                CHECK (p.getCondition (v, s) == c && p.getCell (v, s).condition == c);
                CHECK ((p.cells[idx].load() & ~cell::kConditionMask) == others); // only bits 19-22 moved
                CHECK ((p.cells[idx].load() & cell::kConditionMask) == (static_cast<std::uint32_t> (c) << cell::kConditionShift));
            }

            // The condition survives the other setters, including switching the step off and setCell (paste).
            p.setCondition (v, s, condition::k3of4);
            p.set (v, s, false);
            p.setVelocity (v, s, 1);
            p.setChance (v, s, 0);
            p.setRepeat (v, s, 4);
            p.setAccent (v, s, false);
            p.setCell (v, s, { true, 55, 66, 2 });
            CHECK (p.getCondition (v, s) == condition::k3of4);
            CHECK (p.getVelocity (v, s) == 55 && p.getChance (v, s) == 66 && p.getRepeat (v, s) == 2 && p.get (v, s) && ! p.getAccent (v, s));

            // Rejected values change nothing.
            CHECK (! p.setCondition (v, s, condition::kCount) && ! p.setCondition (v, s, -1));
            CHECK (p.getCondition (v, s) == condition::k3of4);
        }

    // Out-of-range indices are ignored; clear() resets the condition with the rest of the cell.
    CHECK (! p.setCondition (-1, 0, 1) && ! p.setCondition (0, kMaxSteps, 1) && ! p.setCondition (kMaxRows, 0, 1));
    CHECK (p.getCondition (-1, 0) == condition::kAlways && p.getCondition (0, kMaxSteps) == condition::kAlways);
    p.setCondition (2, 2, condition::kFirst);
    p.clear();
    CHECK (p.getCondition (2, 2) == condition::kAlways);
}

TEST (a_stored_condition_code_beyond_the_table_reads_as_always)
{
    Pattern p;
    p.cells[0].fetch_or (15u << cell::kConditionShift);
    CHECK (p.getCondition (0, 0) == condition::kAlways && p.getCell (0, 0).condition == condition::kAlways);
}

TEST (condition_passes_follows_the_lap)
{
    using namespace condition;
    CHECK (passes (kAlways, 0) && passes (kAlways, 7));

    // a:b plays on lap a (1-based) of every b laps.
    struct Row { int c, period, index; };
    for (const Row r : { Row { k1of2, 2, 0 }, Row { k2of2, 2, 1 }, Row { k1of3, 3, 0 }, Row { k2of3, 3, 1 }, Row { k3of3, 3, 2 },
                         Row { k1of4, 4, 0 }, Row { k2of4, 4, 1 }, Row { k3of4, 4, 2 }, Row { k4of4, 4, 3 } })
        for (int lap = 0; lap < 24; ++lap)
            CHECK (passes (r.c, lap) == (lap % r.period == r.index));

    CHECK (passes (kFirst, 0) && ! passes (kFirst, 1) && ! passes (kFirst, 8));
    CHECK (! passes (kNotFirst, 0) && passes (kNotFirst, 1) && passes (kNotFirst, 8));
    CHECK (kCount == 12 && passes (12, 0)); // the removed Fill codes  read as "always"

    for (int c = 0; c < kCount; ++c)
        CHECK (kLabels[static_cast<std::size_t> (c)] != nullptr && kNames[static_cast<std::size_t> (c)] != nullptr);
}

TEST (track_lock_is_a_plain_atomic_with_range_checks)
{
    Pattern p;

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (! p.getLocked (v));

    p.setLocked (3, true);
    CHECK (p.getLocked (3) && ! p.getLocked (2) && ! p.getLocked (4));
    p.setLocked (-1, true);
    p.setLocked (kMaxRows, true);
    CHECK (! p.getLocked (-1) && ! p.getLocked (kMaxRows));

    p.clear(); // the lock is a track setting, not a cell
    CHECK (p.getLocked (3));
}

TEST (flam_bit_23_has_its_own_setter_and_the_other_setters_leave_it_alone)
{
    Pattern p;
    CHECK (cell::kFlamMask == (1u << 23));
    CHECK ((cell::kFlamMask & cell::kReservedMask) == 0 && (cell::kFlamMask & (cell::kVelocityMask | cell::kChanceMask | cell::kRepeatMask | cell::kOnBit)) == 0);

    for (int v : { 0, kDefaultRows - 1 })
        for (int s : { 0, 15, kMaxSteps - 1 })
        {
            const auto idx = static_cast<std::size_t> (v * kMaxSteps + s);
            CHECK (! p.getFlam (v, s) && ! p.getCell (v, s).flam);

            p.set (v, s, true);
            p.setVelocity (v, s, 77);
            p.setChance (v, s, 33);
            p.setRepeat (v, s, 3);
            p.setAccent (v, s, true);
            p.setCondition (v, s, condition::k2of3);
            const auto others = p.cells[idx].load() & ~cell::kFlamMask;

            p.setFlam (v, s, true);
            CHECK (p.getFlam (v, s) && p.getCell (v, s).flam);
            CHECK ((p.cells[idx].load() & ~cell::kFlamMask) == others); // only bit 23 moved
            CHECK ((p.cells[idx].load() & cell::kFlamMask) == cell::kFlamMask);

            // Every other setter keeps it, including switching off and setCell (paste, clear, range operations).
            p.set (v, s, false);
            p.setVelocity (v, s, 1);
            p.setChance (v, s, 0);
            p.setRepeat (v, s, 4);
            p.setAccent (v, s, false);
            p.setCondition (v, s, condition::k3of4);
            p.setCell (v, s, { true, 55, 66, 2 });
            CHECK (p.getFlam (v, s));
            CHECK (! p.setVelocity (v, s, 128) && ! p.setChance (v, s, 101) && ! p.setRepeat (v, s, 5) && ! p.setCondition (v, s, 99));
            CHECK (p.getFlam (v, s));

            // And the flam setter keeps the others.
            p.setFlam (v, s, false);
            CHECK (! p.getFlam (v, s));
            CHECK (p.get (v, s) && p.getVelocity (v, s) == 55 && p.getChance (v, s) == 66 && p.getRepeat (v, s) == 2 && ! p.getAccent (v, s)
                   && p.getCondition (v, s) == condition::k3of4);

            // With the bit clear, the other setters do not set it.
            p.set (v, s, false);
            p.setVelocity (v, s, 127);
            p.setCell (v, s, { true, 90, 100, 1 });
            p.setCondition (v, s, 13);
            p.setAccent (v, s, true);
            CHECK ((p.cells[idx].load() & cell::kFlamMask) == 0);
        }

    CHECK (p.getFlam (-1, 0) == false && p.getFlam (0, kMaxSteps) == false);
    p.setFlam (-1, 0, true);
    p.setFlam (kMaxRows, 0, true);
    p.setFlam (2, 2, true);
    p.clear();
    CHECK (! p.getFlam (2, 2)); // clear() resets the whole cell
}

TEST (level_and_flam_time_have_defaults_and_ranges)
{
    Pattern p;
    CHECK (p.getFlamTime() == 20);

    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (p.getLevel (v) == 100);

    CHECK (p.setLevel (3, 0) && p.getLevel (3) == 0 && p.setLevel (3, 150) && p.getLevel (3) == 150 && p.getLevel (4) == 100);
    CHECK (! p.setLevel (3, -1) && ! p.setLevel (3, 151) && p.getLevel (3) == 150);
    CHECK (! p.setLevel (kMaxRows, 50) && p.getLevel (kMaxRows) == 100);

    CHECK (p.setFlamTime (5) && p.getFlamTime() == 5 && p.setFlamTime (50) && p.getFlamTime() == 50);
    CHECK (! p.setFlamTime (4) && ! p.setFlamTime (51) && ! p.setFlamTime (0) && p.getFlamTime() == 50);

    // scale(): 100 % is the identity, rounds to nearest, never reads outside the integers.
    for (int v = 1; v <= 127; ++v)
        CHECK (level::scale (v, 100) == v);

    CHECK (level::scale (100, 150) == 150 && level::scale (100, 0) == 0 && level::scale (101, 50) == 51 && level::scale (99, 50) == 50);

    p.clear(); // level and flam time belong to the pattern settings, not to the cells
    CHECK (p.getLevel (3) == 150 && p.getFlamTime() == 50);
}
