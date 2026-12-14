#include "Style.h"

#include "Generate.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace trado::style
{

DecodeResult decodePattern (std::string_view text, int barLength)
{
    DecodeResult r;
    std::string clean;
    clean.reserve (text.size());

    for (const char c : text)
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
            clean += c;

    if (clean.size() < 2 || clean.front() != '|' || clean.back() != '|')
    {
        r.problem = PatternProblem::noDelimiters;
        return r;
    }

    int bar = 0;
    int inBar = 0;

    for (std::size_t i = 1; i < clean.size(); ++i)
    {
        const char c = clean[i];

        if (c == '|')
        {
            if (inBar == 0)
            {
                r.problem = PatternProblem::emptyBar;
                r.bar = bar;
                return r;
            }

            if (inBar != barLength)
            {
                r.problem = PatternProblem::badBarLength;
                r.bar = bar;
                r.found = inBar;
                return r;
            }

            ++bar;
            inBar = 0;
            continue;
        }

        Hit h = Hit::none;

        switch (c)
        {
            case '-': break;
            case 'g': h = Hit::ghost; break;
            case 'O':
            case 'X': h = Hit::accent; break;
            case 'o':
            case 'x': h = Hit::normal; break;
            default:
                r.problem = PatternProblem::badChar;
                r.bar = bar;
                r.badChar = c;
                return r;
        }

        r.value.steps.push_back (h);
        ++inBar;
    }

    r.value.bars = bar;
    return r;
}

Hit hitOfName (std::string_view name) noexcept
{
    return name == "accent" ? Hit::accent : name == "ghost" ? Hit::ghost : Hit::normal;
}

Decoded expandEuclid (const Euclid& e, Hit hit, int bars)
{
    Decoded d;
    d.bars = bars;
    d.steps.assign (static_cast<std::size_t> (bars * kBarSteps), Hit::none);

    gen::euclid::Bits bits {};
    gen::euclid::rhythm (e.hits, e.steps, e.rotation, bits);

    if (e.steps < 1)
        return d;

    for (std::size_t i = 0; i < d.steps.size(); ++i)
        if (bits[i % static_cast<std::size_t> (e.steps)])
            d.steps[i] = hit;

    return d;
}

namespace
{
template <typename Levels, typename Matches>
std::vector<int> eligible (const Levels& levels, Matches&& matches)
{
    double best = -1.0;

    for (const auto& l : levels)
        if (matches (l))
            best = std::max (best, l.x.min);

    std::vector<int> out;

    for (std::size_t i = 0; i < levels.size(); ++i)
        if (matches (levels[i]) && best - levels[i].x.min <= kRangeEpsilon)
            out.push_back (static_cast<int> (i));

    return out;
}
} // namespace

std::vector<int> eligibleAnchor (const std::vector<AnchorLevel>& levels, double x)
{
    return eligible (levels, [x] (const AnchorLevel& l) { return l.x.contains (x); });
}

std::vector<int> eligibleLevels (const std::vector<RoleLevel>& levels, double x, double y)
{
    return eligible (levels, [x, y] (const RoleLevel& l) { return l.x.contains (x) && (! l.y || l.y->contains (y)); });
}

std::vector<int> eligibleFills (const std::vector<FillOption>& options, double x, double y)
{
    return eligible (options, [x, y] (const FillOption& f) { return f.x.contains (x) && (! f.y || f.y->contains (y)); });
}

namespace
{
/** True if the tab has any character that is not a bar line, a rest or a space (a bad one counts: the validator reports it). */
bool textHasHits (const std::string& text)
{
    return std::any_of (text.begin(), text.end(), [] (char c) { return c != '|' && c != '-' && c != ' '; });
}
} // namespace

std::uint32_t rolesWithMaterial (const Style& style)
{
    std::uint32_t mask = 0;

    auto add = [&mask] (const std::string& name)
    {
        Role r {};

        if (roleFromName (name, r))
            mask |= roleBit (r);
    };

    auto addTexts = [&add] (const std::vector<RoleText>& lines)
    {
        for (const auto& l : lines)
            if (textHasHits (l.text))
                add (l.role);
    };

    for (const auto& a : style.anchor)
        addTexts (a.pattern);

    for (const auto& r : style.roles)
    {
        for (const auto& l : r.levels)
        {
            if (l.euclid ? l.euclid->hits > 0 : l.pattern && textHasHits (*l.pattern))
                add (r.role);
        }
    }

    for (const auto* list : { &style.fills.beat, &style.fills.half, &style.fills.bar })
        for (const auto& f : *list)
            addTexts (f.pattern);

    return mask;
}

std::uint32_t piecesWithMaterial (const Style& style)
{
    const auto roles = rolesWithMaterial (style);
    std::uint32_t mask = 0;

    for (int p = 0; p < kNumPieces; ++p)
        if ((roles & pieceRoleMask (static_cast<Piece> (p))) != 0)
            mask |= 1u << p;

    return mask;
}

std::uint32_t startPieces (const Style& style)
{
    if (! style.start.pieces)
        return piecesWithMaterial (style);

    std::uint32_t mask = 0;

    for (const auto& name : *style.start.pieces)
    {
        Piece p {};

        if (pieceFromName (name, p))
            mask |= 1u << static_cast<int> (p);
    }

    return mask;
}

VelSpan resolveVelocity (const Style& style, std::string_view roleName, char symbol)
{
    auto pick = [symbol] (const SymbolRanges& r) -> const std::optional<VelSpan>&
    {
        return symbol == 'X' ? r.strong : symbol == 'x' ? r.normal : r.ghost;
    };

    for (const auto& entry : style.dynamics.roles)
        if (entry.first == roleName && pick (entry.second))
            return *pick (entry.second);

    if (pick (style.dynamics.byDefault))
        return *pick (style.dynamics.byDefault);

    return symbol == 'X' ? kDefaultStrong : symbol == 'x' ? kDefaultNormal : kDefaultGhost;
}

std::string feelSummary (const Style& style)
{
    auto signedMs = [] (int v)
    {
        return v > 0 ? "+" + std::to_string (v) : v < 0 ? std::string ("\xe2\x88\x92") + std::to_string (-v) : std::string ("0");
    };

    // "accent +7, normal +6 ms", or "+12 ms" when every value given is the same; empty when none is given.
    auto describe = [&] (const SymbolShifts& s)
    {
        std::vector<std::pair<const char*, int>> given;

        if (s.strong) given.emplace_back ("accent", *s.strong);
        if (s.normal) given.emplace_back ("normal", *s.normal);
        if (s.ghost)  given.emplace_back ("ghost", *s.ghost);

        if (given.empty())
            return std::string();

        const bool same = std::all_of (given.begin(), given.end(), [&] (const auto& g) { return g.second == given.front().second; });
        std::string out;

        if (same && given.size() > 1)
            return signedMs (given.front().second) + " ms";

        for (std::size_t i = 0; i < given.size(); ++i)
            out += (i > 0 ? ", " : "") + std::string (given[i].first) + " " + signedMs (given[i].second);

        return out + " ms";
    };

    const std::string sep = " \xc2\xb7 ";
    std::string out;

    auto add = [&] (const std::string& label, const std::string& what)
    {
        if (what.empty())
            return;

        out += (out.empty() ? "" : sep) + label + " " + what;
    };

    // One value keeps its symbol in the text ("others ghost +4 ms"); several equal values are one ("snare +12 ms").
    add ("others", describe (style.feel.byDefault));

    for (const auto& entry : style.feel.roles)
        add (entry.first, describe (entry.second));

    return out.empty() ? "on the grid" : out;
}

int resolveFeel (const Style& style, std::string_view roleName, char symbol)
{
    return style.feel.resolve (roleName, symbol).value_or (0);
}

int resolveRepeat (const Style& style, std::string_view roleName, char symbol)
{
    return style.repeat.resolve (roleName, symbol).value_or (1);
}

int resolveChance (const Style& style, std::string_view roleName, char symbol)
{
    return style.chance.resolve (roleName, symbol).value_or (100);
}

bool resolveFlam (const Style& style, std::string_view roleName, char symbol)
{
    return style.flam.resolve (roleName, symbol).value_or (false);
}

} // namespace trado::style
