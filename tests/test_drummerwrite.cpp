#include "check.h"

#include "DrummerWrite.h"
#include "Library.h"
#include "StyleParse.h"

// Writing a DrumPlan into a pattern.

using namespace trado;

namespace
{
style::Style rock()
{
    for (const auto& s : style::embeddedFactory())
        if (s.fileName == "rock.json") // the generic one: the converted libraries have rock styles too
            return style::parseAndValidate (s.text).style;

    return {};
}

drummer::DrumPlan planFor (double x, double y, std::uint64_t seed, int length)
{
    const auto st = rock();
    auto c = drummer::startControls (st, 0.5);
    c.complexity = x;
    c.intensity = y;
    return drummer::generate (st, c, seed, length);
}

/** Junk in every cell, so "whatever was there is erased" means something. */
void messy (Pattern& p)
{
    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < kMaxSteps; ++s)
        {
            p.set (v, s, true);
            p.setVelocity (v, s, 33);
            p.setChance (v, s, 40);
            p.setRepeat (v, s, 3);
            p.setAccent (v, s, true);
            p.setFlam (v, s, true);
            p.setCondition (v, s, 1);
        }
}
} // namespace

TEST (writeplan_cell_is_the_drummers)
{
    Pattern p;
    p.setNumSteps (64);
    messy (p);
    const auto plan = planFor (0.5, 0.5, 1, 64);
    CHECK (plan.hits() > 0);
    CHECK (drummer::writePlan (p, plan) > 0);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 0; s < 64; ++s)
        {
            const auto& pc = plan.rows[static_cast<std::size_t> (p.getRole (v))][static_cast<std::size_t> (s)]; // the role of the row
            const auto raw = p.getRawAt (0, v, s);

            if (pc.on)
                CHECK (raw == cell::pack (true, pc.velocity, 100, 1));
            else
                CHECK (raw == cell::kDefault);
        }
}

TEST (writeplan_protected_rows_untouched)
{
    Pattern p, ref;
    p.setNumSteps (64);
    ref.setNumSteps (64);
    messy (p);
    messy (ref);
    drummer::writePlan (p, planFor (0.8, 0.8, 2, 64), (1u << 0) | (1u << 5));

    for (int s = 0; s < 64; ++s)
    {
        CHECK (p.getRawAt (0, 0, s) == ref.getRawAt (0, 0, s));
        CHECK (p.getRawAt (0, 5, s) == ref.getRawAt (0, 5, s));
    }

    CHECK (p.getRawAt (0, 1, 0) != ref.getRawAt (0, 1, 0));
}

TEST (writeplan_only_writes_different_and_is_idempotent)
{
    Pattern p;
    p.setNumSteps (64);
    const auto plan = planFor (0.5, 0.3, 3, 64);
    CHECK (drummer::writePlan (p, plan) == plan.hits()); // started empty: only the hits differ from kDefault
    CHECK (drummer::writePlan (p, plan) == 0);

    const auto other = planFor (0.5, 0.8, 3, 64);
    CHECK (drummer::writePlan (p, other) <= other.hits() + plan.hits());
    CHECK (drummer::writePlan (p, other) == 0);
}

TEST (writeplan_keeps_num_steps_and_clears_beyond_plan)
{
    Pattern p;
    p.setNumSteps (64);
    messy (p);
    drummer::writePlan (p, planFor (0.5, 0.5, 1, 16));
    CHECK (p.getNumSteps() == 64);

    for (int v = 0; v < kDefaultRows; ++v)
        for (int s = 16; s < 64; ++s)
            CHECK (p.getRawAt (0, v, s) == cell::kDefault);

    Pattern q; // a shorter pattern: nothing past numSteps is touched
    q.setNumSteps (16);
    messy (q);
    const auto before = q.getRawAt (0, 0, 40);
    drummer::writePlan (q, planFor (0.5, 0.5, 1, 64));
    CHECK (q.getNumSteps() == 16);
    CHECK (q.getRawAt (0, 0, 40) == before);
}

TEST (writeplan_other_slot)
{
    Pattern p;
    p.setNumStepsAt (2, 64);
    const auto plan = planFor (0.5, 0.5, 1, 64);
    CHECK (drummer::writePlan (p, plan, 0, 2) == plan.hits());
    CHECK (p.getRawAt (0, 0, 0) == cell::kDefault);
    CHECK (drummer::writePlan (p, plan, 0, kNumPatterns) == 0);
}
