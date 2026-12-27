#include "StyleValidate.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

namespace trado::style
{

namespace
{
std::string num (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%g", v);
    return buf;
}

std::string quote (const std::string& s) { return "\"" + s + "\""; }

std::string at (const std::string& base, int i) { return base + "[" + std::to_string (i) + "]"; }

bool validId (const std::string& id)
{
    if (id.empty() || id.size() > kMaxIdLength)
        return false;

    return std::all_of (id.begin(), id.end(), [] (char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
}

bool validTag (const std::string& tag)
{
    if (tag.empty() || tag.size() > kMaxTagLength)
        return false;

    return std::all_of (tag.begin(), tag.end(), [] (char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

/** Half-open, so min < max. Written so that NaN fails every test. */
bool validSpan (const Span& s) { return s.min >= 0.0 && s.max <= 1.0 && s.min < s.max; }

/** A decoded line of a known role, ready for the playability checks. */
struct Line
{
    Role role;
    const Decoded* steps;
};

struct Validator
{
    Validator (const Style& s, Report& r) : style (s), report (r) {}

    const Style& style;
    Report& report;
    std::vector<std::uint32_t> chokeMasks;  // groups with every role known

    // Decoded lines, filled while the sections are checked and read by the playability sampling.
    std::vector<std::vector<std::pair<Role, Decoded>>> anchorLines;                 // [level]
    std::vector<std::vector<std::optional<Decoded>>> roleLines;                     // [role entry][level]
    std::vector<Role> roleOfEntry;
    std::vector<bool> roleEntryKnown;

    // --- Small checks ------------------------------------------------------------------------------------------------

    void checkId (const std::string& path, const std::string& id, std::set<std::string>* seen)
    {
        if (id.empty())
            report.error (Code::missingId, path, "missing id");
        else if (! validId (id))
            report.error (Code::badId, path, "invalid id " + quote (id) + ": only a-z, 0-9, _ and -, 1 to 64 characters");
        else if (seen != nullptr && ! seen->insert (id).second)
            report.error (Code::duplicateId, path, "duplicate id " + quote (id));
    }

    void checkSpan (const std::string& path, const Span& s, const char* what)
    {
        if (! validSpan (s))
            report.error (Code::badRange, path, std::string (what) + " [" + num (s.min) + ", " + num (s.max) + "] is invalid: must be between 0 and 1 with min < max");
    }

    void checkWeight (const std::string& path, double w)
    {
        if (! (w > 0.0))
            report.error (Code::badWeight, path, "invalid weight " + num (w) + ": must be greater than 0");
    }

    void checkVel (const std::string& path, const VelSpan& v)
    {
        if (v.min < 1 || v.max > 127 || v.min > v.max)
            report.error (Code::badVelocity, path, "invalid velocity [" + std::to_string (v.min) + ", " + std::to_string (v.max) + "]: must be between 1 and 127 with min <= max");
    }

    bool checkRole (const std::string& path, const std::string& name, Role& role)
    {
        if (roleFromName (name, role))
            return true;

        report.error (Code::unknownRole, path, "unknown role " + quote (name));
        return false;
    }

    /** Decodes a tab line and reports what is wrong with it. Returns true if it decoded. */
    bool decode (const std::string& path, const std::string& text, int barLength, int maxBars, Decoded& out)
    {
        const auto r = decodePattern (text, barLength);

        switch (r.problem)
        {
            case PatternProblem::none:
                if (r.value.bars > maxBars)
                {
                    report.error (Code::badLength, path, "has " + std::to_string (r.value.bars) + " bars; maximum is " + std::to_string (maxBars));
                    return false;
                }

                out = r.value;
                return true;
            case PatternProblem::noDelimiters:
                report.error (Code::badPattern, path, "pattern must start and end with |");
                break;
            case PatternProblem::emptyBar:
                report.error (Code::badPattern, path, "bar " + std::to_string (r.bar + 1) + " is empty");
                break;
            case PatternProblem::badChar:
                report.error (Code::badChar, path, "invalid character " + quote (std::string (1, r.badChar)) + " in bar " + std::to_string (r.bar + 1) + ": only - g O o X x");
                break;
            case PatternProblem::badBarLength:
                report.error (Code::badLength, path, "bar " + std::to_string (r.bar + 1) + " has " + std::to_string (r.found) + " steps; expected " + std::to_string (barLength));
                break;
        }

        return false;
    }

    // --- Top level ---------------------------------------------------------------------------------------------------

    void checkHeader()
    {
        checkId ("id", style.id, nullptr);

        if (style.name.empty())
            report.error (Code::missingName, "name", "missing name");

        if (style.tags.size() > kMaxTags)
            report.error (Code::badTag, "tags", std::to_string (style.tags.size()) + " tags: maximum is " + std::to_string (kMaxTags));

        std::set<std::string> seen;

        for (std::size_t i = 0; i < style.tags.size(); ++i)
        {
            const auto& t = style.tags[i];

            if (! validTag (t))
                report.error (Code::badTag, at ("tags", static_cast<int> (i)), "invalid tag " + quote (t) + ": only a-z, 0-9 and -, 1 to 24 characters");
            else if (! seen.insert (t).second)
                report.error (Code::badTag, at ("tags", static_cast<int> (i)), "duplicate tag " + quote (t));
        }
    }

    void checkSettings()
    {
        auto inRange = [&] (const std::optional<int>& v, int lo, int hi, const char* path)
        {
            if (v && (*v < lo || *v > hi))
                report.error (Code::badGrooveSetting, path, "value " + std::to_string (*v) + " out of range: " + std::to_string (lo) + " to " + std::to_string (hi));
        };

        inRange (style.suggested.swing, 50, 75, "suggested.swing");
        inRange (style.suggested.humanizeVelocity, 0, 30, "suggested.humanize_velocity");
        inRange (style.suggested.humanizeTiming, 0, 20, "suggested.humanize_timing_ms");

        if (! (style.start.x >= 0.0 && style.start.x <= 1.0))
            report.error (Code::badStart, "start.x", "value " + num (style.start.x) + " out of range: 0 to 1");

        if (! (style.start.y >= 0.0 && style.start.y <= 1.0))
            report.error (Code::badStart, "start.y", "value " + num (style.start.y) + " out of range: 0 to 1");
    }

    void checkChoke()
    {
        std::uint32_t used = 0;

        for (std::size_t g = 0; g < style.choke.size(); ++g)
        {
            const auto path = at ("choke", static_cast<int> (g));
            const auto& group = style.choke[g];
            std::uint32_t mask = 0;
            bool allKnown = true;

            if (group.size() < 2)
                report.error (Code::badChoke, path, "a choke group needs at least two roles");

            for (std::size_t i = 0; i < group.size(); ++i)
            {
                Role role {};

                if (! checkRole (at (path, static_cast<int> (i)), group[i], role))
                {
                    allKnown = false;
                    continue;
                }

                if ((mask & roleBit (role)) != 0)
                    report.error (Code::badChoke, at (path, static_cast<int> (i)), "duplicate role " + quote (group[i]) + " in choke group");
                else if ((used & roleBit (role)) != 0)
                    report.error (Code::badChoke, at (path, static_cast<int> (i)), "role " + quote (group[i]) + " is already in another choke group");

                mask |= roleBit (role);
            }

            used |= mask;

            if (allKnown && group.size() >= 2)
                chokeMasks.push_back (mask);
        }
    }

    void checkDynamics()
    {
        const auto& d = style.dynamics;

        for (const auto& [value, path] : { std::pair { d.yScaleLow, "dynamics.y_scale[0]" }, std::pair { d.yScaleHigh, "dynamics.y_scale[1]" } })
            if (! (value > 0.0 && value <= 1.5))
                report.error (Code::badRule, path, "factor " + num (value) + " out of range: greater than 0 and up to 1.5");

        auto symbols = [&] (const std::string& path, const SymbolRanges& r)
        {
            if (r.strong) checkVel (path + ".accent", *r.strong);
            if (r.normal) checkVel (path + ".normal", *r.normal);
            if (r.ghost)  checkVel (path + ".ghost", *r.ghost);
        };

        symbols ("dynamics.default", d.byDefault);

        for (const auto& entry : d.roles)
        {
            Role role {};
            const auto path = "dynamics.roles." + entry.first;
            checkRole (path, entry.first, role);
            symbols (path, entry.second);
        }
    }

    void checkFeel()
    {
        auto symbols = [&] (const std::string& path, const SymbolShifts& r)
        {
            auto one = [&] (const char* name, const std::optional<int>& v)
            {
                if (v && (*v < -kMaxFeelMs || *v > kMaxFeelMs))
                    report.error (Code::badGrooveSetting, path + "." + name,
                                  "value " + std::to_string (*v) + " out of range: " + std::to_string (-kMaxFeelMs) + " to " + std::to_string (kMaxFeelMs) + " ms");
            };

            one ("accent", r.strong);
            one ("normal", r.normal);
            one ("ghost", r.ghost);
        };

        symbols ("feel.default", style.feel.byDefault);

        // Roles of one choke group should sit at the same time: when one cuts the other on the same step, a different shift lets the cut one sound
        // for a few ms before it.
        for (const auto mask : chokeMasks)
        {
            std::vector<Role> members;

            for (int i = 0; i < kNumRoles; ++i)
                if ((mask & roleBit (static_cast<Role> (i))) != 0)
                    members.push_back (static_cast<Role> (i));

            for (const char symbol : { 'X', 'x', 'o' })
            {
                const int first = resolveFeel (style, roleName (members.front()), symbol);
                bool same = true;

                for (const auto r : members)
                    same = same && resolveFeel (style, roleName (r), symbol) == first;

                if (! same)
                {
                    report.warning (Code::chokeFeelDiffers, "feel", std::string ("roles in the same choke group (") + roleName (members.front()) + ", " + roleName (members.back())
                                    + ") have different feel for " + (symbol == 'X' ? "accent" : symbol == 'x' ? "normal" : "ghost") + ": give them the same value");
                    break;
                }
            }
        }

        for (const auto& entry : style.feel.roles)
        {
            Role role {};
            const auto path = "feel.roles." + entry.first;
            checkRole (path, entry.first, role);
            symbols (path, entry.second);
        }
    }

    /** `repeat`, `flam` and `chance`: ranges and role names. */
    void checkCellAttributes()
    {
        auto ranged = [&] (const char* key, const ByRole<int>& attr, int lo, int hi, const char* unit)
        {
            auto symbols = [&] (const std::string& path, const Symbols<int>& r)
            {
                auto one = [&] (const char* name, const std::optional<int>& v)
                {
                    if (v && (*v < lo || *v > hi))
                        report.error (Code::badGrooveSetting, path + "." + name,
                                      "value " + std::to_string (*v) + " out of range: " + std::to_string (lo) + " to " + std::to_string (hi) + unit);
                };

                one ("accent", r.strong);
                one ("normal", r.normal);
                one ("ghost", r.ghost);
            };

            symbols (std::string (key) + ".default", attr.byDefault);

            for (const auto& entry : attr.roles)
            {
                Role role {};
                const auto path = std::string (key) + ".roles." + entry.first;
                checkRole (path, entry.first, role);
                symbols (path, entry.second);
            }
        };

        ranged ("repeat", style.repeat, kMinStyleRepeat, kMaxStyleRepeat, "");
        ranged ("chance", style.chance, kMinStyleChance, kMaxStyleChance, " %");

        for (const auto& entry : style.flam.roles)
        {
            Role role {};
            checkRole ("flam.roles." + entry.first, entry.first, role);
        }
    }

    void checkStartPieces()
    {
        if (! style.start.pieces)
            return;

        const auto material = piecesWithMaterial (style);

        for (std::size_t i = 0; i < style.start.pieces->size(); ++i)
        {
            const auto& name = (*style.start.pieces)[i];
            const auto path = at ("start.pieces", static_cast<int> (i));
            Piece piece {};

            if (! pieceFromName (name, piece))
                report.error (Code::unknownPiece, path, "unknown piece " + quote (name));
            else if (((material >> static_cast<int> (piece)) & 1u) == 0)
                report.error (Code::pieceWithoutMaterial, path, "style has no material to play " + quote (name));
        }
    }

    // --- Anchor ------------------------------------------------------------------------------------------------------

    void checkAnchor()
    {
        anchorLines.resize (style.anchor.size());

        if (style.anchor.empty())
        {
            report.error (Code::noAnchor, "anchor", "style needs at least one anchor level");
            return;
        }

        std::set<std::string> ids;

        for (std::size_t li = 0; li < style.anchor.size(); ++li)
        {
            const auto& level = style.anchor[li];
            const auto path = at ("anchor", static_cast<int> (li));
            checkId (path + ".id", level.id, &ids);
            checkSpan (path + ".x", level.x, "x");
            checkWeight (path + ".weight", level.weight);

            bool hasKick = false, hasBackbeat = false;
            int bars = -1;
            bool mismatch = false;

            for (const auto& line : level.pattern)
            {
                const auto linePath = path + ".pattern." + line.role;
                Role role {};

                if (! checkRole (linePath, line.role, role))
                    continue;

                if (! isAnchorRole (role))
                {
                    report.error (Code::anchorRole, linePath, "anchor only allows kick, snare, clap, and rim");
                    continue;
                }

                Decoded d;

                if (! decode (linePath, line.text, kBarSteps, kMaxBars, d))
                    continue;

                const bool any = std::any_of (d.steps.begin(), d.steps.end(), [] (Hit h) { return h != Hit::none; });
                hasKick = hasKick || (role == Role::kick && any);
                hasBackbeat = hasBackbeat || (role != Role::kick && any); // the anchor only holds kick, snare, clap and rim

                if (bars < 0)
                    bars = d.bars;
                else if (bars != d.bars)
                    mismatch = true;

                anchorLines[li].emplace_back (role, std::move (d));
            }

            if (mismatch)
                report.error (Code::barCountMismatch, path + ".pattern", "roles in an anchor level must have the same number of bars");

            if (! hasKick)
                report.error (Code::missingKick, path + ".pattern", "anchor level has no kick hits");

            if (! hasBackbeat)
                report.error (Code::missingBackbeat, path + ".pattern", "anchor level has no snare, clap, or rim hits");
        }

        // Alternatives (the same x.min) are one step of the pad: only distinct X ranges make the groove jump.
        std::vector<double> steps;

        for (const auto& level : style.anchor)
            if (std::none_of (steps.begin(), steps.end(), [&level] (double m) { return std::abs (m - level.x.min) < 1.0e-9; }))
                steps.push_back (level.x.min);

        if (static_cast<int> (steps.size()) > kMaxAnchorLevels)
            report.warning (Code::tooManyLevels, "anchor", std::to_string (steps.size()) + " anchor steps: more than " + std::to_string (kMaxAnchorLevels) + " causes the groove to jump when dragging the pad");

        checkCoverage();
    }

    /** Half-open levels cover [0, 1] if, sorted by min, each starts at or before where the previous ones reach. */
    void checkCoverage()
    {
        std::vector<Span> spans;

        for (const auto& l : style.anchor)
            if (validSpan (l.x))
                spans.push_back (l.x);

        if (spans.size() != style.anchor.size())
            return;  // a bad range was reported already

        std::sort (spans.begin(), spans.end(), [] (const Span& a, const Span& b) { return a.min < b.min; });
        double reach = 0.0;

        for (const auto& s : spans)
        {
            if (s.min - reach > kRangeEpsilon)
            {
                report.error (Code::coverageGap, "anchor", "no anchor level covers X from " + num (reach) + " to " + num (s.min));
                return;
            }

            reach = std::max (reach, s.max);
        }

        if (1.0 - reach > kRangeEpsilon)
            report.error (Code::coverageGap, "anchor", "no anchor level covers X from " + num (reach) + " to 1");
    }

    // --- Roles -------------------------------------------------------------------------------------------------------

    void checkRoles()
    {
        roleLines.resize (style.roles.size());
        roleOfEntry.assign (style.roles.size(), Role::kick);
        roleEntryKnown.assign (style.roles.size(), false);

        std::uint32_t inAnchor = 0;

        for (const auto& level : style.anchor)
            for (const auto& line : level.pattern)
            {
                Role r {};

                if (roleFromName (line.role, r))
                    inAnchor |= roleBit (r);
            }

        for (std::size_t ri = 0; ri < style.roles.size(); ++ri)
        {
            const auto& entry = style.roles[ri];
            const auto path = "roles." + entry.role;
            Role role {};

            const bool known = checkRole (path, entry.role, role);
            roleEntryKnown[ri] = known;
            roleOfEntry[ri] = role;

            if (known && (inAnchor & roleBit (role)) != 0)
                report.error (Code::anchorRole, path, "role " + quote (entry.role) + " is already in anchor: it cannot have its own levels");

            roleLines[ri].resize (entry.levels.size());

            for (std::size_t li = 0; li < entry.levels.size(); ++li)
                checkRoleLevel (at (path, static_cast<int> (li)), entry.levels[li], roleLines[ri][li]);
        }
    }

    void checkRoleLevel (const std::string& path, const RoleLevel& l, std::optional<Decoded>& decoded)
    {
        checkSpan (path + ".x", l.x, "x");

        if (l.y)
            checkSpan (path + ".y", *l.y, "y");

        checkWeight (path + ".weight", l.weight);

        if (l.hit != "accent" && l.hit != "normal" && l.hit != "ghost")
            report.error (Code::badLevel, path + ".hit", "unknown hit " + quote (l.hit) + ": accent, normal, or ghost");

        if (l.pattern.has_value() == l.euclid.has_value())
        {
            report.error (Code::badLevel, path, "a level must have either pattern or euclid, not both");
            return;
        }

        if (l.pattern)
        {
            Decoded d;

            if (decode (path + ".pattern", *l.pattern, kBarSteps, kMaxBars, d))
                decoded = std::move (d);

            return;
        }

        const auto& e = *l.euclid;
        const auto here = path + ".euclid";

        if (e.steps < 1 || e.steps > kBarSteps)
            report.error (Code::badEuclid, here + ".steps", "steps " + std::to_string (e.steps) + " out of range: 1 to 16");
        else if (e.hits < 0 || e.hits > e.steps)
            report.error (Code::badEuclid, here + ".hits", "hits " + std::to_string (e.hits) + " out of range: 0 to steps");
        else if (e.rotation < 0 || e.rotation >= kBarSteps)
            report.error (Code::badEuclid, here + ".rotation", "rotation " + std::to_string (e.rotation) + " out of range: 0 to 15");
        else
            decoded = expandEuclid (e, hitOfName (l.hit), 1);
    }

    // --- Fills -------------------------------------------------------------------------------------------------------

    /** Decoded lines of the fill options, kept for the choke check. */
    std::vector<std::vector<std::pair<Role, Decoded>>> fillLines;
    std::vector<std::string> fillPaths;

    void checkFills (const std::vector<FillOption>& options, const char* key, int steps)
    {
        std::set<std::string> ids;

        for (std::size_t i = 0; i < options.size(); ++i)
        {
            const auto& f = options[i];
            const auto path = at (std::string ("fills.") + key, static_cast<int> (i));
            checkId (path + ".id", f.id, &ids);
            checkSpan (path + ".x", f.x, "x");

            if (f.y)
                checkSpan (path + ".y", *f.y, "y");

            checkWeight (path + ".weight", f.weight);

            if (f.pattern.empty())
                report.error (Code::badPattern, path + ".pattern", "fill has no pattern lines");

            std::vector<std::pair<Role, Decoded>> lines;

            for (const auto& line : f.pattern)
            {
                const auto linePath = path + ".pattern." + line.role;
                Role role {};
                Decoded d;

                if (checkRole (linePath, line.role, role) && decode (linePath, line.text, steps, 1, d))
                    lines.emplace_back (role, std::move (d));
            }

            fillLines.push_back (std::move (lines));
            fillPaths.push_back (path);
        }
    }

    // --- Choke -------------------------------------------------------------------------------------------------

    /** First step where a role set puts two roles of one choke group together, or -1. */
    struct StepProblem
    {
        int choke = -1;
        std::size_t group = 0;
    };

    StepProblem scan (const std::vector<Line>& lines) const
    {
        StepProblem p;
        int bars = 1;

        for (const auto& l : lines)
            bars = std::max (bars, l.steps->bars);

        for (int s = 0; s < bars * kBarSteps; ++s)
        {
            const int pos = s % kBarSteps, bar = s / kBarSteps;
            std::uint32_t hitting = 0;

            for (const auto& l : lines)
            {
                const int idx = (bar % l.steps->bars) * kBarSteps + pos;

                if (l.steps->steps[static_cast<std::size_t> (idx)] != Hit::none)
                    hitting |= roleBit (l.role);
            }

            if (p.choke < 0)
            {
                for (std::size_t g = 0; g < chokeMasks.size(); ++g)
                {
                    if (std::bitset<32> (hitting & chokeMasks[g]).count() > 1)
                    {
                        p.choke = s;
                        p.group = g;
                        break;
                    }
                }
            }
        }

        return p;
    }

    void checkChokeConflicts()
    {
        bool chokeReported = false;

        auto report1 = [&] (const StepProblem& p, const std::string& where)
        {
            if (p.choke >= 0 && ! chokeReported)
            {
                chokeReported = true;
                std::string names;

                for (const auto& r : style.choke[p.group])
                    names += (names.empty() ? "" : ", ") + r;

                report.error (Code::chokeConflict, where, "roles in the same choke group (" + names + ") collide on step " + std::to_string (p.choke + 1));
            }
        };

        // Fills: each option on its own.
        for (std::size_t i = 0; i < fillLines.size(); ++i)
        {
            std::vector<Line> lines;

            for (const auto& [role, d] : fillLines[i])
                lines.push_back ({ role, &d });

            report1 (scan (lines), fillPaths[i]);
        }

        // Grooves: the anchor and every role at a grid of the pad; each alternative is tried.
        const int n = static_cast<int> (std::lround (1.0 / kCheckStep));

        for (int xi = 0; xi <= n; ++xi)
        {
            for (int yi = 0; yi <= n; ++yi)
            {
                const double x = xi * kCheckStep, y = yi * kCheckStep;
                const auto anchor = eligibleAnchor (style.anchor, x);

                std::vector<std::vector<int>> picks;

                for (std::size_t ri = 0; ri < style.roles.size(); ++ri)
                    picks.push_back (roleEntryKnown[ri] ? eligibleLevels (style.roles[ri].levels, x, y) : std::vector<int>());

                std::size_t alternatives = anchor.size();

                for (const auto& p : picks)
                    alternatives = std::max (alternatives, p.size());

                for (std::size_t alt = 0; alt < alternatives; ++alt)
                {
                    std::vector<Line> lines;

                    if (! anchor.empty())
                        for (const auto& [role, d] : anchorLines[static_cast<std::size_t> (anchor[alt % anchor.size()])])
                            lines.push_back ({ role, &d });

                    for (std::size_t ri = 0; ri < picks.size(); ++ri)
                    {
                        if (picks[ri].empty())
                            continue;

                        const auto& d = roleLines[ri][static_cast<std::size_t> (picks[ri][alt % picks[ri].size()])];

                        if (d)
                            lines.push_back ({ roleOfEntry[ri], &*d });
                    }

                    report1 (scan (lines), "X " + num (x) + ", Y " + num (y));
                }
            }
        }
    }

    void run()
    {
        checkHeader();
        checkSettings();
        checkChoke();
        checkDynamics();
        checkFeel();
        checkCellAttributes();
        checkAnchor();
        checkRoles();
        checkStartPieces();
        checkFills (style.fills.beat, "beat", 4);
        checkFills (style.fills.half, "half", 8);
        checkFills (style.fills.bar, "bar", 16);
        checkChokeConflicts();
    }
};
} // namespace

void validate (const Style& style, Report& report)
{
    if (style.schema != kSchema)
    {
        report.error (Code::unsupportedSchema, "schema", "unsupported schema " + std::to_string (style.schema) + ": this reader expects " + std::to_string (kSchema));
        return;
    }

    if (style.type == "profile")
    {
        report.error (Code::reservedType, "type", "type \"profile\" is reserved for v4");
        return;
    }

    if (style.type != "style")
    {
        report.error (Code::unsupportedType, "type", "unsupported type " + quote (style.type) + ": expected \"style\"");
        return;
    }

    Validator (style, report).run();
}

} // namespace trado::style
