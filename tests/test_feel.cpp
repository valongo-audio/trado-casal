#include "check.h"

#include "DrummerWrite.h"
#include "Library.h"
#include "StyleParse.h"
#include "StyleValidate.h"

// The style's feel: a time shift per role and symbol that the Drummer writes as the step offset of the cell.

using namespace trado;

namespace
{
std::string rockText()
{
    for (const auto& s : style::embeddedFactory())
        if (s.fileName == "rock.json")
            return s.text;

    CHECK (false);
    return {};
}

/** The text of rock.json with `feel` as its first member. */
std::string withFeel (const std::string& feel)
{
    auto text = rockText();
    const auto brace = text.find ('{');
    CHECK (brace != std::string::npos);
    text.insert (brace + 1, "\"feel\": " + feel + ",");
    return text;
}

const char* kFeel = R"({ "default": { "ghost": 4 }, "roles": { "snare": { "accent": 7, "normal": 6 }, "hat": { "normal": -3 }, "hat_open": { "normal": -3 } } })";

style::Style rockWithFeel()
{
    const auto r = style::parseAndValidate (withFeel (kFeel));
    CHECK (r.report.issues.empty());
    return r.style;
}

drummer::DrumPlan planOf (const style::Style& st)
{
    auto c = drummer::startControls (st, 0.0);
    c.complexity = 0.8;
    c.intensity = 0.6;
    return drummer::generate (st, c, 1234, 16);
}
} // namespace

TEST (feel_is_read_and_resolved_by_role_then_default_then_zero)
{
    const auto st = rockWithFeel();
    CHECK (style::resolveFeel (st, "snare", 'X') == 7);
    CHECK (style::resolveFeel (st, "snare", 'x') == 6);
    CHECK (style::resolveFeel (st, "snare", 'o') == 4);   // the role gives no ghost: the default's
    CHECK (style::resolveFeel (st, "hat", 'x') == -3);
    CHECK (style::resolveFeel (st, "hat", 'X') == 0);     // neither the role nor the default give an accent
    CHECK (style::resolveFeel (st, "kick", 'x') == 0);
    CHECK (style::resolveFeel (style::parseAndValidate (rockText()).style, "snare", 'x') == 0); // no feel block
}

TEST (feel_out_of_range_or_unknown_role_is_rejected_and_an_unknown_key_warns)
{
    auto bad = [] (const char* feel, style::Code code)
    {
        const auto r = style::parseAndValidate (withFeel (feel));
        return r.parsed && ! r.report.ok() && r.report.has (code);
    };

    CHECK (bad (R"({ "roles": { "snare": { "normal": 31 } } })", style::Code::badGrooveSetting));
    CHECK (bad (R"({ "roles": { "snare": { "normal": -31 } } })", style::Code::badGrooveSetting));
    CHECK (bad (R"({ "default": { "ghost": 99 } })", style::Code::badGrooveSetting));
    CHECK (bad (R"({ "roles": { "maracas": { "normal": 2 } } })", style::Code::unknownRole));
    CHECK (bad (R"({ "roles": { "snare": 5 } })", style::Code::wrongType));
    CHECK (bad (R"({ "roles": { "snare": { "normal": 2.5 } } })", style::Code::wrongType));

    CHECK (style::parseAndValidate (withFeel (R"({ "roles": { "snare": { "normal": 30 } }, "default": { "accent": -30 } })")).report.issues.empty());
    CHECK (! style::parseAndValidate (withFeel (R"({ "late": 5 })")).report.issues.empty()); // unknown key: reported, not silent
}

TEST (feel_reaches_the_plan_cells_by_symbol)
{
    const auto st = rockWithFeel();
    const auto plan = planOf(st);
    int seen = 0;

    for (int r = 0; r < style::kNumRoles; ++r)
        for (int s = 0; s < plan.length; ++s)
        {
            const auto& c = plan.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];

            if (! c.on)
                continue;

            CHECK (c.offsetMs == style::resolveFeel (st, style::roleName (static_cast<style::Role> (r)), c.symbol));
            ++seen;
        }

    CHECK (seen > 0);
    CHECK (plan.at (style::Role::snare, 4).on); // the backbeat is there at this X and Y
    CHECK (plan.at (style::Role::snare, 4).offsetMs != 0);

    // The style without feel writes nothing but the grid, and the plans differ only in the offsets.
    const auto flat = planOf (style::parseAndValidate (rockText()).style);

    for (int r = 0; r < style::kNumRoles; ++r)
        for (int s = 0; s < plan.length; ++s)
        {
            const auto& a = plan.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];
            const auto& b = flat.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];
            CHECK (a.on == b.on && a.velocity == b.velocity && a.symbol == b.symbol);
            CHECK (b.offsetMs == 0);
        }
}

TEST (feel_is_written_as_the_step_offset_and_a_second_write_changes_nothing)
{
    const auto st = rockWithFeel();
    const auto plan = planOf (st);
    Pattern p;
    CHECK (drummer::writePlan (p, plan) > 0);

    int checked = 0;

    for (int row = 0; row < p.getNumRows(); ++row)
    {
        const int role = p.getRole (row);

        if (role == Pattern::kNoRole)
            continue;

        for (int s = 0; s < plan.length; ++s)
        {
            const auto& c = plan.rows[static_cast<std::size_t> (role)][static_cast<std::size_t> (s)];

            if (c.on)
            {
                CHECK (p.getStepOffset (row, s) == c.offsetMs);
                ++checked;
            }
            else
            {
                CHECK (p.getStepOffset (row, s) == 0);
            }
        }
    }

    CHECK (checked > 0);
    CHECK (drummer::writePlan (p, plan) == 0);

    // A style without feel erases the offsets again (the Drummer owns the cell).
    CHECK (drummer::writePlan (p, planOf (style::parseAndValidate (rockText()).style)) > 0);

    for (int row = 0; row < p.getNumRows(); ++row)
        for (int s = 0; s < plan.length; ++s)
            CHECK (p.getStepOffset (row, s) == 0);
}

TEST (feel_summary_is_what_the_style_window_shows)
{
    CHECK (style::feelSummary (style::parseAndValidate (rockText()).style) == "on the grid");

    // default ghost 4; snare accent 7 and normal 6 (different); hat normal -3 (one value keeps its symbol).
    CHECK (style::feelSummary (rockWithFeel()) == "others ghost +4 ms \xc2\xb7 snare accent +7, normal +6 ms \xc2\xb7 hat normal \xe2\x88\x92" "3 ms \xc2\xb7 hat_open normal \xe2\x88\x92" "3 ms");

    const auto equal = style::parseAndValidate (withFeel (R"({ "roles": { "snare": { "accent": 12, "normal": 12 }, "kick": { "normal": 0 } } })")).style;
    CHECK (style::feelSummary (equal) == "snare +12 ms \xc2\xb7 kick normal 0 ms");

    // a block with nothing in it is the grid
    CHECK (style::feelSummary (style::parseAndValidate (withFeel ("{}")).style) == "on the grid");
}

TEST (feel_warns_when_the_roles_of_a_choke_group_differ)
{
    // rock.json chokes hat and hat_open.
    auto issues = [] (const char* feel)
    {
        return style::parseAndValidate (withFeel (feel));
    };

    const auto differ = issues (R"({ "roles": { "hat": { "normal": -3 } } })");
    CHECK (differ.report.ok());                                      // a warning, the style still loads
    CHECK (differ.report.has (style::Code::chokeFeelDiffers));

    const auto same = issues (R"({ "roles": { "hat": { "normal": -3 }, "hat_open": { "normal": -3 } } })");
    CHECK (same.report.issues.empty());

    // a role outside any choke group moves alone without a word, and the default counts for both members
    CHECK (issues (R"({ "default": { "normal": 4 }, "roles": { "snare": { "normal": 9 } } })").report.issues.empty());
    CHECK (issues (R"({ "roles": { "hat": { "normal": 4 }, "hat_open": { "accent": 2 } } })").report.has (style::Code::chokeFeelDiffers));
}
