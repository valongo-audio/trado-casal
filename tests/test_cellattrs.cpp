#include "check.h"

#include "DrummerWrite.h"
#include "Library.h"
#include "StyleParse.h"
#include "StyleValidate.h"

// The cell attributes a style may write besides the velocity: Note Repeat, flam and chance, per role and symbol like `feel`.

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

std::string withMembers (const std::string& members)
{
    auto text = rockText();
    const auto brace = text.find ('{');
    CHECK (brace != std::string::npos);
    text.insert (brace + 1, members + ",");
    return text;
}

const char* kAttrs = R"("repeat": { "default": { "ghost": 2 }, "roles": { "snare": { "accent": 3 } } },
                        "flam": { "roles": { "snare": { "accent": true, "normal": false } } },
                        "chance": { "default": { "ghost": 60 }, "roles": { "hat": { "normal": 85 } } })";

style::Style rockWithAttrs()
{
    const auto r = style::parseAndValidate (withMembers (kAttrs));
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

TEST (cellattrs_resolve_by_role_then_default_then_the_plain_cell)
{
    const auto st = rockWithAttrs();
    CHECK (style::resolveRepeat (st, "snare", 'X') == 3);
    CHECK (style::resolveRepeat (st, "snare", 'o') == 2);   // the role gives no ghost: the default's
    CHECK (style::resolveRepeat (st, "kick", 'x') == 1);    // nothing: the plain cell
    CHECK (style::resolveFlam (st, "snare", 'X') && ! style::resolveFlam (st, "snare", 'x') && ! style::resolveFlam (st, "hat", 'X'));
    CHECK (style::resolveChance (st, "hat", 'x') == 85);
    CHECK (style::resolveChance (st, "kick", 'o') == 60);
    CHECK (style::resolveChance (st, "kick", 'x') == 100);

    const auto plain = style::parseAndValidate (rockText()).style;
    CHECK (style::resolveRepeat (plain, "snare", 'X') == 1 && ! style::resolveFlam (plain, "snare", 'X') && style::resolveChance (plain, "snare", 'o') == 100);
}

TEST (cellattrs_out_of_range_wrong_type_or_unknown_role_is_rejected)
{
    auto bad = [] (const char* members, style::Code code)
    {
        const auto r = style::parseAndValidate (withMembers (members));
        return r.parsed && ! r.report.ok() && r.report.has (code);
    };

    CHECK (bad (R"("repeat": { "default": { "ghost": 5 } })", style::Code::badGrooveSetting));
    CHECK (bad (R"("repeat": { "default": { "ghost": 0 } })", style::Code::badGrooveSetting));
    CHECK (bad (R"("chance": { "roles": { "snare": { "normal": 0 } } })", style::Code::badGrooveSetting));
    CHECK (bad (R"("chance": { "roles": { "snare": { "normal": 101 } } })", style::Code::badGrooveSetting));
    CHECK (bad (R"("repeat": { "roles": { "maracas": { "normal": 2 } } })", style::Code::unknownRole));
    CHECK (bad (R"("flam": { "roles": { "maracas": { "normal": true } } })", style::Code::unknownRole));
    CHECK (bad (R"("flam": { "roles": { "snare": { "normal": 1 } } })", style::Code::wrongType));
    CHECK (bad (R"("chance": { "roles": { "snare": { "normal": "half" } } })", style::Code::wrongType));
    CHECK (! style::parseAndValidate (withMembers (R"("flam": { "late": true })")).report.issues.empty()); // unknown key: reported

    CHECK (style::parseAndValidate (withMembers (R"("repeat": { "default": { "accent": 4, "normal": 1 } }, "chance": { "default": { "ghost": 1 } })")).report.issues.empty());
}

TEST (cellattrs_reach_the_plan_cells_and_the_stored_cell)
{
    const auto st = rockWithAttrs();
    const auto plan = planOf (st);
    int checked = 0;

    for (int r = 0; r < style::kNumRoles; ++r)
        for (int s = 0; s < plan.length; ++s)
        {
            const auto& c = plan.rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)];

            if (! c.on)
                continue;

            const auto role = style::roleName (static_cast<style::Role> (r));
            CHECK (c.repeat == style::resolveRepeat (st, role, c.symbol));
            CHECK (c.chance == style::resolveChance (st, role, c.symbol));
            CHECK (c.flam == style::resolveFlam (st, role, c.symbol));
            ++checked;
        }

    CHECK (checked > 0);

    Pattern p;
    CHECK (drummer::writePlan (p, plan) > 0);
    int attrCells = 0;

    for (int row = 0; row < p.getNumRows(); ++row)
    {
        const int role = p.getRole (row);

        if (role == Pattern::kNoRole)
            continue;

        for (int s = 0; s < plan.length; ++s)
        {
            const auto& c = plan.rows[static_cast<std::size_t> (role)][static_cast<std::size_t> (s)];

            if (! c.on)
                continue;

            CHECK (p.getRepeat (row, s) == c.repeat && p.getChance (row, s) == c.chance && p.getFlam (row, s) == c.flam);
            attrCells += (c.repeat > 1 || c.chance < 100 || c.flam) ? 1 : 0;
        }
    }

    CHECK (attrCells > 0);
    CHECK (drummer::writePlan (p, plan) == 0); // a second write changes nothing

    // A style without them writes the plain cell again, over whatever was there.
    CHECK (drummer::writePlan (p, planOf (style::parseAndValidate (rockText()).style)) > 0);

    for (int row = 0; row < p.getNumRows(); ++row)
        for (int s = 0; s < plan.length; ++s)
            CHECK (p.getRepeat (row, s) == 1 && p.getChance (row, s) >= 0 && ! p.getFlam (row, s));
}
