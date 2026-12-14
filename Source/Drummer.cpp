#include "Drummer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace trado::drummer
{

using hash::combine;
using hash::roleSeed;
using hash::salt;
using style::Style;

namespace
{
constexpr double kEps = style::kRangeEpsilon;
constexpr int kKeys = 2 * kBarSteps;  // a level has one or two bars: key = bar * 16 + step
constexpr int kBar = kBarSteps;

std::size_t idx (int i) noexcept { return static_cast<std::size_t> (i); }
Role roleAt (int i) noexcept { return static_cast<Role> (i); }
int validLength (int length) noexcept { return isDrummerLength (length) ? length : kDefaultSteps; }
bool hasRole (std::uint32_t mask, Role r) noexcept { return (mask & style::roleBit (r)) != 0; }

char symbolOf (style::Hit h) noexcept
{
    switch (h)
    {
        case style::Hit::accent: return 'X';
        case style::Hit::normal: return 'x';
        case style::Hit::ghost:  return 'o';
        case style::Hit::none:   break;
    }

    return '.';
}

/** One step of a bar or phrase while the plan is being built. */
struct Cell
{
    char symbol = '.';
    Origin origin = Origin::none;
    std::int16_t source = -1;

    bool on() const noexcept { return symbol != '.'; }
};

using Bar = std::array<std::array<Cell, kBar>, kNumRoles>;
using Phrase = std::array<std::array<Cell, kMaxSteps>, kNumRoles>;

/** A role plays on the grid if its piece is on and its row is not protected. */
bool plays (const Controls& controls, const Guides& guides, Role r) noexcept
{
    return controls.isOn (r) && ! guides.isProtected (r);
}

// --- The style, compiled ------------------------------------------------------------------------------------------------------
//
// Every tab line is decoded once into a canonical 32-key form (two bars; a one-bar level repeats), so the generator never touches
// text again. A role's "lines" are its levels: for an anchor role, one per anchor level (the level's line for that role, or silence);
// for any other role, its own levels in file order.

struct Level
{
    style::Span x;
    std::optional<style::Span> y;
    double weight = 1.0;
    std::array<char, kKeys> sym {};  // '.', X, x or o
    int bars = 1;
    bool euclid = false;
    std::string key;                 // what the stable key hashes: the tab text or the euclidean rhythm

    Level() { sym.fill ('.'); }

    bool any() const noexcept { return std::any_of (sym.begin(), sym.end(), [] (char c) { return c != '.'; }); }
};

struct Compiled
{
    std::array<std::vector<Level>, kNumRoles> lines;
    std::uint32_t anchorRoles = 0;
    int anchorLevels = 0;
};

bool decodeLine (const std::string& text, Level& out)
{
    const auto d = style::decodePattern (text);

    if (! d.ok() || d.value.bars < 1 || d.value.bars > style::kMaxBars)
        return false;

    out.bars = d.value.bars;

    for (int k = 0; k < kKeys; ++k)
        out.sym[idx (k)] = symbolOf (d.value.steps[idx (k % (d.value.bars * kBar))]);

    out.key = text;
    return true;
}

Compiled compile (const Style& style)
{
    Compiled c;
    c.anchorLevels = static_cast<int> (style.anchor.size());

    for (const auto& a : style.anchor)
        for (const auto& line : a.pattern)
        {
            Role r {};

            if (style::roleFromName (line.role, r))
                c.anchorRoles |= style::roleBit (r);
        }

    for (int i = 0; i < kNumRoles; ++i)
    {
        if (! hasRole (c.anchorRoles, roleAt (i)))
            continue;

        for (const auto& a : style.anchor)
        {
            Level l;
            l.x = a.x;

            for (const auto& line : a.pattern)
                if (line.role == style::roleName (roleAt (i)))
                    decodeLine (line.text, l);

            c.lines[idx (i)].push_back (std::move (l));
        }
    }

    for (const auto& entry : style.roles)
    {
        Role r {};

        if (! style::roleFromName (entry.role, r) || hasRole (c.anchorRoles, r))
            continue;

        for (const auto& rl : entry.levels)
        {
            Level l;
            l.x = rl.x;
            l.y = rl.y;
            l.weight = rl.weight;
            bool ok = false;

            if (rl.pattern)
            {
                ok = decodeLine (*rl.pattern, l);
            }
            else if (rl.euclid && rl.euclid->steps >= 1 && rl.euclid->steps <= kBar)
            {
                const auto d = style::expandEuclid (*rl.euclid, style::hitOfName (rl.hit), 1);
                l.bars = 1;
                l.euclid = true;

                for (int k = 0; k < kKeys; ++k)
                    l.sym[idx (k)] = symbolOf (d.steps[idx (k % kBar)]);

                l.key = "euclid:" + std::to_string (rl.euclid->hits) + "/" + std::to_string (rl.euclid->steps) + "/"
                      + std::to_string (rl.euclid->rotation) + rl.hit;
                ok = true;
            }

            if (! ok)
            {
                l = Level();  // keep the index: a level that does not decode is silence that never wins... see pick()
                l.x = { 2.0, 2.0 };
            }

            c.lines[idx (static_cast<int> (r))].push_back (std::move (l));
        }
    }

    return c;
}

// --- Choosing a level -----------------------------------------------------------------------------------------------------------

/** The level of `levels` for a point of the pad: among those that contain c (and y, if the level gives one and `useY`), the highest
    x.min; alternatives (the same x.min) go to the highest stable key. -1 if none. */
int pick (const std::vector<Level>& levels, double c, double y, bool useY, std::uint64_t seed)
{
    double bestMin = -1.0;

    auto matches = [&] (const Level& l) { return l.x.contains (c) && (! useY || ! l.y || l.y->contains (y)); };

    for (const auto& l : levels)
        if (matches (l))
            bestMin = std::max (bestMin, l.x.min);

    int best = -1;
    double bestKey = 0.0;

    for (int i = 0; i < static_cast<int> (levels.size()); ++i)
    {
        const auto& l = levels[idx (i)];

        if (! matches (l) || bestMin - l.x.min > kEps)
            continue;

        const double key = stableKey (salt (salt (seed, "level"), l.key), l.weight);

        if (best < 0 || key > bestKey)
            best = i, bestKey = key;
    }

    return best;
}

// --- Optional hits: ghosts and euclidean hits enter one at a time ----------------------------------------------------------
//
// Threshold scheme (decisions 46 and 47): each optional hit has a fixed threshold t inside the X range of the level that
// owns it and sounds when c >= t. Positions come from the material only; the seed decides which step takes which position.
//  - A ghost on (role, key) belongs to the level with the lowest x.min that has a ghost there, so it keeps its threshold in the
//    levels above (a level that keeps writing it never loses it as X goes up; a level that drops it is the author's choice).
//  - The jumps (every level's min and max, 0 and 1) cut the axis into segments; each segment spreads its slots evenly.

constexpr double kNoThreshold = 2.0;

struct Thresholds
{
    std::array<std::array<double, kKeys>, kNumRoles> ghost {};
    std::array<std::vector<std::array<double, kBar>>, kNumRoles> euclid {};
};

/** The thresholds of the roles [firstRole, endRole): the walls and the slots are shared only among those roles. The generator schedules the drum roles and the layers
    (D111) apart, so drawing a layer in a style never moves a hit of the kit. */
Thresholds scheduleThresholds (const Compiled& comp, std::uint64_t seed, int firstRole, int endRole)
{
    struct Element
    {
        style::Span span;
        std::vector<int> steps;
        std::uint64_t keySeed = 0;
        int role = -1;
        int level = -1;
        bool euclid = false;
        std::vector<double> slots;
    };

    std::vector<Element> elements;

    for (int i = firstRole; i < endRole; ++i)
    {
        const auto& lines = comp.lines[idx (i)];
        std::vector<std::pair<int, int>> owned;  // (owner level, key)

        for (int k = 0; k < kKeys; ++k)
        {
            int owner = -1;

            for (int li = 0; li < static_cast<int> (lines.size()); ++li)
            {
                const auto& l = lines[idx (li)];

                if (l.euclid || l.sym[idx (k)] != 'o' || (k >= kBar && l.bars < 2))
                    continue;

                if (owner < 0 || l.x.min < lines[idx (owner)].x.min - kEps)
                    owner = li;
            }

            if (owner >= 0)
                owned.push_back ({ owner, k });
        }

        std::vector<int> owners;

        for (const auto& o : owned)
            if (std::find (owners.begin(), owners.end(), o.first) == owners.end())
                owners.push_back (o.first);

        for (int owner : owners)
        {
            Element e;
            e.span = lines[idx (owner)].x;
            e.keySeed = salt (roleSeed (seed, roleAt (i)), "ghost");
            e.role = i;
            e.level = owner;

            for (const auto& o : owned)
                if (o.first == owner)
                    e.steps.push_back (o.second);

            elements.push_back (std::move (e));
        }

        for (int li = 0; li < static_cast<int> (lines.size()); ++li)
        {
            const auto& l = lines[idx (li)];

            if (! l.euclid)
                continue;

            Element e;
            e.span = l.x;
            e.keySeed = salt (salt (roleSeed (seed, roleAt (i)), "euclid"), l.key);
            e.role = i;
            e.level = li;
            e.euclid = true;

            for (int p = 0; p < kBar; ++p)
                if (l.sym[idx (p)] != '.')
                    e.steps.push_back (p);

            elements.push_back (std::move (e));
        }
    }

    std::stable_sort (elements.begin(), elements.end(), [] (const Element& a, const Element& b)
                      {
                          const double wa = a.span.max - a.span.min, wb = b.span.max - b.span.min;
                          return wa < wb - kEps || (std::abs (wa - wb) <= kEps && a.span.min < b.span.min - kEps);
                      });

    std::vector<double> walls { 0.0, 1.0 };

    for (int i = firstRole; i < endRole; ++i)
        for (const auto& l : comp.lines[idx (i)])
            if (l.x.min <= 1.0)
            {
                walls.push_back (l.x.min);
                walls.push_back (l.x.max);
            }

    std::sort (walls.begin(), walls.end());
    walls.erase (std::unique (walls.begin(), walls.end(), [] (double a, double b) { return std::abs (a - b) <= kEps; }), walls.end());

    struct Segment
    {
        double lo, hi;
        int count = 0;
    };

    std::vector<Segment> segments;

    for (std::size_t j = 1; j < walls.size(); ++j)
        segments.push_back ({ walls[j - 1], walls[j] });

    struct Slot
    {
        int element, k, segment;
        double lo, hi;
    };

    std::vector<Slot> slots;
    std::size_t most = 0;

    for (const auto& e : elements)
        most = std::max (most, e.steps.size());

    for (std::size_t k = 0; k < most; ++k)
        for (int ei = 0; ei < static_cast<int> (elements.size()); ++ei)
        {
            const auto& e = elements[idx (ei)];

            if (k >= e.steps.size())
                continue;

            int best = -1;
            double room = -1.0;

            for (int si = 0; si < static_cast<int> (segments.size()); ++si)
            {
                const auto& s = segments[idx (si)];

                if (std::min (e.span.max, s.hi) - std::max (e.span.min, s.lo) <= kEps)
                    continue;

                const double r = (s.hi - s.lo) / (s.count + 1);

                if (r > room + kEps)
                    best = si, room = r;
            }

            if (best < 0)
                best = 0;

            auto& s = segments[idx (best)];
            ++s.count;
            slots.push_back ({ ei, static_cast<int> (k), best, std::max (e.span.min, s.lo), std::min (e.span.max, s.hi) });
        }

    for (int si = 0; si < static_cast<int> (segments.size()); ++si)
    {
        const auto& s = segments[idx (si)];
        std::vector<const Slot*> in;

        for (const auto& sl : slots)
        {
            if (sl.segment != si)
                continue;

            if (sl.hi - sl.lo <= kEps)
                elements[idx (sl.element)].slots.push_back (sl.lo);
            else
                in.push_back (&sl);
        }

        if (in.empty())
            continue;

        std::vector<double> pos (in.size());

        auto place = [&] (double d)
        {
            std::vector<bool> done (in.size(), false);
            double t = s.lo + 0.5 * d;

            for (std::size_t n = 0; n < in.size(); ++n)
            {
                int picked = -1;
                double nextLo = 2.0;

                for (std::size_t j = 0; j < in.size(); ++j)
                {
                    if (done[j])
                        continue;

                    nextLo = std::min (nextLo, in[j]->lo);

                    if (in[j]->lo <= t + kEps
                        && (picked < 0 || in[j]->hi < in[idx (picked)]->hi - kEps
                            || (std::abs (in[j]->hi - in[idx (picked)]->hi) <= kEps && in[j]->k < in[idx (picked)]->k)))
                        picked = static_cast<int> (j);
                }

                if (picked < 0)
                {
                    t = nextLo;
                    --n;
                    continue;
                }

                if (t > std::min (in[idx (picked)]->hi, s.hi - 0.5 * d) + kEps)
                    return false;

                pos[idx (picked)] = t;
                done[idx (picked)] = true;
                t += d;
            }

            return true;
        };

        double lo = 0.0, hi = s.hi - s.lo;

        for (int iter = 0; iter < 20; ++iter)
        {
            const double mid = 0.5 * (lo + hi);
            (place (mid) ? lo : hi) = mid;
        }

        place (lo);

        for (std::size_t j = 0; j < in.size(); ++j)
            elements[idx (in[j]->element)].slots.push_back (pos[j]);
    }

    Thresholds th;

    for (auto& row : th.ghost)
        row.fill (kNoThreshold);

    for (int i = 0; i < kNumRoles; ++i)
    {
        th.euclid[idx (i)].resize (comp.lines[idx (i)].size());

        for (auto& row : th.euclid[idx (i)])
            row.fill (kNoThreshold);
    }

    for (auto& e : elements)
    {
        std::sort (e.slots.begin(), e.slots.end());
        auto order = e.steps;
        std::sort (order.begin(), order.end(), [&] (int a, int b)
                   {
                       const auto ka = combine (e.keySeed, static_cast<std::uint64_t> (a));
                       const auto kb = combine (e.keySeed, static_cast<std::uint64_t> (b));
                       return ka != kb ? ka < kb : a < b;
                   });

        for (std::size_t k = 0; k < order.size() && k < e.slots.size(); ++k)
        {
            if (e.euclid)
                th.euclid[idx (e.role)][idx (e.level)][idx (order[k])] = e.slots[k];
            else
                th.ghost[idx (e.role)][idx (order[k])] = e.slots[k];
        }
    }

    return th;
}

/** The thresholds of every role: the kit's and the layers' are scheduled apart (see scheduleThresholds). */
Thresholds scheduleThresholds (const Compiled& comp, std::uint64_t seed)
{
    auto th = scheduleThresholds (comp, seed, 0, style::kNumDrumRoles);
    const auto layers = scheduleThresholds (comp, seed, style::kNumDrumRoles, kNumRoles);

    for (int i = style::kNumDrumRoles; i < kNumRoles; ++i)
    {
        th.ghost[idx (i)] = layers.ghost[idx (i)];
        th.euclid[idx (i)] = layers.euclid[idx (i)];
    }

    return th;
}

/** Bar `levelBar` (0 or 1) of `level` as cells: its X and x always, its ghosts and euclidean hits from their threshold on. */
std::array<Cell, kBar> playLevelBar (const Level& level, int levelIndex, Role r, bool anchor, int levelBar, double c, const Thresholds& th)
{
    std::array<Cell, kBar> out {};
    const auto origin = anchor ? Origin::anchor : level.euclid ? Origin::euclid : Origin::level;

    for (int p = 0; p < kBar; ++p)
    {
        const int key = levelBar * kBar + p;
        const char ch = level.sym[idx (key)];

        if (ch == '.')
            continue;

        if (level.euclid)
        {
            if (c < th.euclid[idx (static_cast<int> (r))][idx (levelIndex)][idx (p)] - kEps)
                continue;
        }
        else if (ch == 'o' && c < th.ghost[idx (static_cast<int> (r))][idx (key)] - kEps)
        {
            continue;
        }

        out[idx (p)] = { ch, origin, static_cast<std::int16_t> (levelIndex) };
    }

    return out;
}

// --- What each role plays ------------------------------------------------------------------------------------------------------

struct Choice
{
    int anchor = -1;
    std::array<int, kNumRoles> level {};
    int pulse = -1;

    Choice()
    {
        level.fill (-1);
    }
};

double roleC (const Controls& controls, Role r) noexcept { return roleComplexity (controls, r); }

Choice chooseLevels (const Compiled& comp, int anchor, const Controls& controls, const Guides& guides, double y, std::uint64_t seed, int length)
{
    Choice ch;
    ch.anchor = anchor;

    const bool hatOn = controls.piece (Piece::hihat).on, rideOn = controls.piece (Piece::ride).on;
    const bool hatGuide = guides.isGuide (Role::hat, length), rideGuide = guides.isGuide (Role::ride, length);

    for (int i = 0; i < kNumRoles; ++i)
    {
        const auto r = roleAt (i);

        if (! plays (controls, guides, r))
            continue;

        const auto& lines = comp.lines[idx (i)];

        if (hasRole (comp.anchorRoles, r))
        {
            if (anchor >= 0 && anchor < static_cast<int> (lines.size()) && lines[idx (anchor)].any())
                ch.level[idx (i)] = anchor;

            continue;
        }

        // A pulse guide keeps the pulse: the generator never adds a second one over yours.
        if ((r == Role::ride && hatGuide && ! rideGuide) || ((r == Role::hat || r == Role::hatOpen) && rideGuide && ! hatGuide))
            continue;

        const double c = roleC (controls, r);
        const auto rs = roleSeed (seed, r);
        int lv = pick (lines, c, y, true, rs);

        // The piece that carries the pulse alone plays its levels even where the style gives it none at this Y.
        const bool alone = (r == Role::hat || r == Role::hatOpen) ? ! rideOn : r == Role::ride ? ! hatOn : false;

        if (lv < 0 && alone)
            lv = pick (lines, c, y, false, rs);

        ch.level[idx (i)] = lv;
    }

    const bool hatSounds = ch.level[idx (static_cast<int> (Role::hat))] >= 0 || hatGuide;
    const bool rideSounds = ch.level[idx (static_cast<int> (Role::ride))] >= 0 || rideGuide;

    ch.pulse = hatSounds ? static_cast<int> (Role::hat) : rideSounds ? static_cast<int> (Role::ride) : -1;
    return ch;
}

/** Bar A of the phrase: what every role plays in its first bar. */
Bar buildBar (const Compiled& comp, const Choice& ch, const Controls& controls, const Thresholds& th, int levelBar)
{
    Bar bar {};

    for (int i = 0; i < kNumRoles; ++i)
    {
        const int lv = ch.level[idx (i)];

        if (lv < 0)
            continue;

        const auto r = roleAt (i);
        const auto& level = comp.lines[idx (i)][idx (lv)];
        bar[idx (i)] = playLevelBar (level, lv, r, hasRole (comp.anchorRoles, r), levelBar % level.bars, roleC (controls, r), th);
    }

    return bar;
}


// --- Phrase: fills and interplay -----------------------------------------------------------------------------

const std::vector<style::FillOption>& fillsOfLength (const Style& style, int len) noexcept
{
    return len == 4 ? style.fills.beat : len == 8 ? style.fills.half : style.fills.bar;
}

/** The symbols of a fill line ('.', X, x, o), or an empty text if it does not decode to `len` steps. */
std::string fillSymbols (const std::string& text, int len)
{
    const auto d = style::decodePattern (text, len);
    std::string out;

    if (! d.ok() || d.value.bars != 1)
        return out;

    for (const auto h : d.value.steps)
        out += symbolOf (h);

    return out;
}

bool hasHit (const std::string& symbols) noexcept
{
    return std::any_of (symbols.begin(), symbols.end(), [] (char c) { return c != '.'; });
}

/** A fill is a candidate only if every role it plays belongs to a piece that is on. A protected row does not disqualify it. */
bool fillPlayable (const style::FillOption& f, int len, const Controls& controls)
{
    for (const auto& line : f.pattern)
    {
        Role r {};

        if (hasHit (fillSymbols (line.text, len)) && (! style::roleFromName (line.role, r) || ! controls.isOn (r)))
            return false;
    }

    return true;
}

/** The fill of the length the wheel asks for, else the longest shorter one; among those that contain X (and Y, if the fill gives one) and can be played, the highest
    x.min, then the stable key. Returns (index in its list, length) or (-1, 0). */
std::pair<int, int> chooseFill (const Style& style, const Controls& controls, double x, double y, std::uint64_t seed, int wanted)
{
    const auto fillSeed = salt (seed, "fill");

    for (int len : { 16, 8, 4 })
    {
        if (len > wanted)
            continue;

        const auto& list = fillsOfLength (style, len);
        int best = -1;
        double bestKey = 0.0;

        for (int f = 0; f < static_cast<int> (list.size()); ++f)
        {
            const auto& fill = list[idx (f)];

            if (! fill.x.contains (x) || (fill.y && ! fill.y->contains (y)) || ! fillPlayable (fill, len, controls))
                continue;

            const double key = stableKey (salt (fillSeed, fill.id), fill.weight);
            const double bestMin = best >= 0 ? list[idx (best)].x.min : -1.0;

            if (best < 0 || fill.x.min > bestMin + kEps || (std::abs (fill.x.min - bestMin) <= kEps && key > bestKey))
                best = f, bestKey = key;
        }

        if (best >= 0)
            return { best, len };
    }

    return { -1, 0 };
}

/** The fill replaces every role on its steps, except the protected rows. The pulse and anything else that should go on playing
    is drawn in the fill itself. */
void applyFill (const Style& style, int fillIndex, int len, const Controls& controls, const Guides& guides, int length, Phrase& phrase)
{
    const auto& fill = fillsOfLength (style, len)[idx (fillIndex)];
    const int start = length - len;

    for (int i = 0; i < kNumRoles; ++i)
        if (! guides.isProtected (roleAt (i)))
            for (int st = start; st < length; ++st)
                phrase[idx (i)][idx (st)] = {};

    for (const auto& line : fill.pattern)
    {
        Role r {};

        if (! style::roleFromName (line.role, r) || ! plays (controls, guides, r))
            continue;

        const auto symbols = fillSymbols (line.text, len);

        for (int k = 0; k < len && k < static_cast<int> (symbols.size()); ++k)
        {
            if (symbols[idx (k)] == '.')
                continue;

            phrase[idx (static_cast<int> (r))][idx (start + k)] = { symbols[idx (k)], Origin::fill, static_cast<std::int16_t> (fillIndex) };
        }
    }
}

/** Interplay: on the steps where the kick guide plays, the optional hits (ghosts and euclidean hits) of snare, clap and rim are
    removed, so a ghost never lands on your kick. It is about your guide, not about the style. The anchor's X / x are never
    optional; the fill is a unit and stays. */
void applyInterplay (const Guides& guides, int length, Phrase& phrase)
{
    if (! guides.isGuide (Role::kick, length))
        return;

    const auto& kick = guides.velocity[idx (static_cast<int> (Role::kick))];

    for (int s = 0; s < length; ++s)
    {
        if (kick[idx (s)] == 0)
            continue;

        for (Role r : { Role::snare, Role::clap, Role::rim })
        {
            auto& h = phrase[idx (static_cast<int> (r))][idx (s)];
            const bool optional = h.origin == Origin::euclid || (h.symbol == 'o' && (h.origin == Origin::anchor || h.origin == Origin::level));

            if (h.on() && optional)
                h = {};
        }
    }
}

} // namespace

// --- Small pieces of the API ----------------------------------------------------------------------------------------------------

int DrumPlan::hits (Role r) const noexcept
{
    int n = 0;

    for (int s = 0; s < length; ++s)
        n += at (r, s).on ? 1 : 0;

    return n;
}

int DrumPlan::hits() const noexcept
{
    int n = 0;

    for (int i = 0; i < kNumRoles; ++i)
        n += hits (roleAt (i));

    return n;
}

bool DrumPlan::sameAs (const DrumPlan& o) const noexcept
{
    return length == o.length && rows == o.rows && anchor == o.anchor && level == o.level && fill == o.fill && fillLength == o.fillLength
        && fillStart == o.fillStart && pulse == o.pulse;
}

Controls startControls (const Style& style, double fills)
{
    Controls c;
    c.complexity = style.start.x;
    c.intensity = style.start.y;
    c.fills = fills;
    const auto on = style::startPieces (style);

    for (int p = 0; p < kNumPieces; ++p)
        c.pieces[idx (p)].on = (on & (1u << p)) != 0;

    return c;
}

int fillStepsForWheel (double wheel) noexcept
{
    if (wheel <= 0.0)
        return 0;

    return wheel <= kFillsBeatMax ? 4 : wheel <= kFillsHalfMax ? 8 : 16;
}

double stableKey (std::uint64_t h, double weight) noexcept
{
    return std::log (hash::unit (h)) / (weight > 0.0 ? weight : 1.0);
}

double roleComplexity (const Controls& controls, Role r) noexcept
{
    const double manner = std::clamp (controls.isOn (r) ? controls.piece (style::pieceOfRole (r)).manner : 0.0, -kMannerRange, kMannerRange);
    return std::clamp (controls.complexity + manner, 0.0, 1.0);
}

const char* originName (Origin o) noexcept
{
    switch (o)
    {
        case Origin::none:   return "none";
        case Origin::anchor: return "anchor";
        case Origin::level:  return "level";
        case Origin::euclid: return "euclid";
        case Origin::fill:   return "fill";
        case Origin::guide:  return "guide";
    }

    return "none";
}

void Guides::protect (Role r) noexcept
{
    protectedRoles |= style::roleBit (r);
}

void Guides::setHit (Role r, int step, std::uint8_t vel) noexcept
{
    protect (r);

    if (step >= 0 && step < kMaxSteps)
        velocity[idx (static_cast<int> (r))][idx (step)] = vel;
}

bool Guides::isGuide (Role r, int length) const noexcept
{
    if (! isProtected (r))
        return false;

    const auto& cells = velocity[idx (static_cast<int> (r))];
    const int n = std::clamp (length, 0, kMaxSteps);
    return std::any_of (cells.begin(), cells.begin() + n, [] (std::uint8_t v) { return v > 0; });
}

std::uint32_t playableRoles (const Style& style)
{
    return style::rolesWithMaterial (style);
}

// --- Anchor ---------------------------------------------------------------------------------------------------------------------

double guideSimilarity (const Style& style, int anchorLevel, const Guides& guides, int length)
{
    if (anchorLevel < 0 || anchorLevel >= static_cast<int> (style.anchor.size()))
        return 0.0;

    const auto comp = compile (style);
    const int len = validLength (length);
    double sum = 0.0;
    int n = 0;

    for (int i = 0; i < kNumRoles; ++i)
    {
        const auto r = roleAt (i);

        if (! guides.isGuide (r, len))
            continue;

        const auto& lines = comp.lines[idx (i)];
        const Level* line = hasRole (comp.anchorRoles, r) && anchorLevel < static_cast<int> (lines.size()) ? &lines[idx (anchorLevel)] : nullptr;
        const auto& cells = guides.velocity[idx (static_cast<int> (r))];

        for (int bar = 0; bar < len / kBar; ++bar)
        {
            int both = 0, either = 0;

            for (int p = 0; p < kBar; ++p)
            {
                const bool inGuide = cells[idx (bar * kBar + p)] > 0;
                const bool inLine = line != nullptr && line->sym[idx ((bar % line->bars) * kBar + p)] != '.';
                both += inGuide && inLine ? 1 : 0;
                either += inGuide || inLine ? 1 : 0;
            }

            sum += either > 0 ? both / static_cast<double> (either) : 1.0;
            ++n;
        }
    }

    return n > 0 ? sum / n : 0.0;
}

int chooseAnchor (const Style& style, double x, std::uint64_t seed, const Guides& guides, int length)
{
    int best = -1;
    double bestKey = 0.0, bestLike = 0.0;
    const auto anchorSeed = salt (seed, "anchor");

    for (int i = 0; i < static_cast<int> (style.anchor.size()); ++i)
    {
        const auto& a = style.anchor[idx (i)];

        if (! a.x.contains (x))
            continue;

        const double key = stableKey (salt (anchorSeed, a.id), a.weight);
        const double like = guideSimilarity (style, i, guides, length);

        if (best < 0)
        {
            best = i, bestKey = key, bestLike = like;
            continue;
        }

        const double bestMin = style.anchor[idx (best)].x.min;
        const bool likeTie = std::abs (like - bestLike) <= kEps;

        if (like > bestLike + kEps || (likeTie && (a.x.min > bestMin + kEps || (std::abs (a.x.min - bestMin) <= kEps && key > bestKey))))
            best = i, bestKey = key, bestLike = like;
    }

    return best;
}

// --- Velocity -------------------------------------------------------------------------------------------------------------------

namespace
{
int symbolIndex (char symbol) noexcept { return symbol == 'o' ? 0 : symbol == 'x' ? 1 : 2; }

void sweepLanes (std::array<style::VelSpan, 3>& l) noexcept
{
    for (int k = 0; k < 3; ++k)
    {
        auto& s = l[idx (k)];
        const int bottom = k == 0 ? 1 : l[idx (k - 1)].max + 1;
        const int ceiling = 125 + k;
        s.min = std::clamp (std::max (s.min, bottom), 1 + k, ceiling);
        s.max = std::clamp (s.max, s.min, ceiling);
    }
}
} // namespace

style::VelSpan velocityLane (const Style& style, Role r, char symbol, double intensity)
{
    std::array<style::VelSpan, 3> l {};

    for (char s : { 'o', 'x', 'X' })
        l[idx (symbolIndex (s))] = style::resolveVelocity (style, style::roleName (r), s);

    for (int k = 0; k < 2; ++k)
    {
        auto& lo = l[idx (k)];
        auto& hi = l[idx (k + 1)];

        if (lo.max >= hi.min)
        {
            const int mid = (lo.max + hi.min) / 2;
            lo.max = mid;
            hi.min = mid + 1;
        }
    }

    sweepLanes (l);

    const double y = std::clamp (intensity, 0.0, 1.0);
    const double f = style.dynamics.yScaleLow + (style.dynamics.yScaleHigh - style.dynamics.yScaleLow) * y;

    for (auto& s : l)
    {
        s.min = static_cast<int> (std::lround (s.min * f));
        s.max = static_cast<int> (std::lround (s.max * f));
    }

    sweepLanes (l);
    return l[idx (symbolIndex (symbol))];
}

std::uint8_t velocity (const Style& style, Role r, char symbol, int barStep, std::uint64_t seedOfRole, double intensity)
{
    const auto lane = velocityLane (style, r, symbol, intensity);
    const int lo = lane.min, hi = lane.max, w = hi - lo;
    const int p = ((barStep % kBar) + kBar) % kBar;

    int bandLo = lo, bandHi = hi;

    if (w > 0)
    {
        const int split = lo + (w + 1) / 2;

        if (p % 4 == 0)
            bandLo = split;
        else if (p % 2 == 0)
            bandLo = lo + w / 4, bandHi = hi - w / 4;
        else
            bandHi = split - 1;
    }

    const double u = hash::unit (combine (salt (seedOfRole, "velocity"), static_cast<std::uint64_t> (p)));
    const int v = std::min (bandHi, bandLo + static_cast<int> (u * (bandHi - bandLo + 1)));

    return static_cast<std::uint8_t> (std::clamp (v, lo, hi));
}

// --- The generator --------------------------------------------------------------------------------------------------------------

DrumPlan generate (const Style& style, const Controls& controls, std::uint64_t seed, int length)
{
    return generate (style, controls, seed, Guides {}, length);
}

DrumPlan generate (const Style& style, const Controls& controls, std::uint64_t seed, const Guides& guides, int length, const Context& context)
{
    auto plan = generate (style, controls, seed, guides, length);

    for (const auto& w : context.trackSettings)
    {
        if (w.row < 0)
        {
            if (w.setting == TrackSetting::patternRate && plan.hits() > 0)
                plan.notices.push_back ({ NoticeCode::trackSetting, "pattern", w });

            continue;
        }

        if (w.role < 0 || w.role >= kNumRoles || w.setting == TrackSetting::patternRate)
            continue;

        const auto r = static_cast<Role> (w.role);

        if (! guides.isProtected (r) && plan.hits (r) > 0)
            plan.notices.push_back ({ NoticeCode::trackSetting, style::roleName (r), w });
    }

    return plan;
}

DrumPlan generate (const Style& style, const Controls& controls, std::uint64_t seed, const Guides& guides, int length)
{
    DrumPlan plan;
    plan.length = validLength (length);
    plan.level.fill (-1);

    const double x = std::clamp (controls.complexity, 0.0, 1.0);
    const double y = std::clamp (controls.intensity, 0.0, 1.0);

    plan.anchor = chooseAnchor (style, x, seed, guides, plan.length);

    Phrase phrase {};

    if (plan.anchor >= 0)
    {
        const auto comp = compile (style);
        const auto th = scheduleThresholds (comp, seed);
        const auto ch = chooseLevels (comp, plan.anchor, controls, guides, y, seed, plan.length);
        plan.level = ch.level;
        plan.pulse = ch.pulse;

        // Form: every bar plays the next bar of its level (a one-bar level repeats, a two-bar level alternates); the fill
        // replaces the end of the phrase.
        for (int b = 0; b < plan.length / kBar; ++b)
        {
            const auto bar = buildBar (comp, ch, controls, th, b);

            for (int i = 0; i < kNumRoles; ++i)
                for (int p = 0; p < kBar; ++p)
                    phrase[idx (i)][idx (b * kBar + p)] = bar[idx (i)][idx (p)];
        }

        const int wanted = plan.length >= 32 ? fillStepsForWheel (controls.fills) : 0;
        bool anyFill = false;

        for (int len : { 4, 8, 16 })
            anyFill = anyFill || ! fillsOfLength (style, len).empty();

        if (wanted > 0)
        {
            const auto [fill, len] = chooseFill (style, controls, x, y, seed, wanted);

            if (fill >= 0)
            {
                plan.fill = fill;
                plan.fillLength = len;
                plan.fillStart = plan.length - len;
                applyFill (style, fill, len, controls, guides, plan.length, phrase);

                if (len < wanted)
                    plan.notices.push_back ({ NoticeCode::fillShortened, fillsOfLength (style, len)[idx (fill)].id });
            }
            else if (anyFill)
            {
                plan.notices.push_back ({ NoticeCode::noPlayableFill, {} });
            }
        }

        applyInterplay (guides, plan.length, phrase);

        // A piece that is on but has no material in the style stays silent: the panel says so.
        const auto material = style::piecesWithMaterial (style);

        for (int pc = 0; pc < kNumPieces; ++pc)
        {
            const auto piece = static_cast<Piece> (pc);
            const auto rows = style::pieceRoleMask (piece);
            bool allProtected = true;

            for (int i = 0; i < kNumRoles; ++i)
                allProtected = allProtected && ((rows & (1u << i)) == 0 || guides.isProtected (roleAt (i)));

            if (controls.piece (piece).on && (material & (1u << pc)) == 0 && ! allProtected)
                plan.notices.push_back ({ NoticeCode::noMaterial, style::pieceName (piece) });
        }
    }

    // Velocities of the generated rows; the protected rows keep what they hold.
    for (int i = 0; i < kNumRoles; ++i)
    {
        const auto r = roleAt (i);
        const auto rs = roleSeed (seed, r);
        auto& row = plan.rows[idx (static_cast<int> (r))];

        if (guides.isProtected (r))
        {
            for (int s = 0; s < plan.length; ++s)
                if (const auto v = guides.velocity[idx (static_cast<int> (r))][idx (s)]; v > 0)
                    row[idx (s)] = { true, v, 'x', Origin::guide, -1 };

            continue;
        }

        for (int s = 0; s < plan.length; ++s)
        {
            const auto& h = phrase[idx (i)][idx (s)];

            if (! h.on())
                continue;

            row[idx (s)] = { true, velocity (style, r, h.symbol, s, rs, y), h.symbol, h.origin, h.source,
                             static_cast<std::int8_t> (style::resolveFeel (style, style::roleName (r), h.symbol)),
                             static_cast<std::uint8_t> (style::resolveRepeat (style, style::roleName (r), h.symbol)),
                             static_cast<std::uint8_t> (style::resolveChance (style, style::roleName (r), h.symbol)),
                             style::resolveFlam (style, style::roleName (r), h.symbol) };
        }
    }

    return plan;
}

// --- Traceability ---------------------------------------------------------------------------------------------------------------

bool traceable (const Style& style, const DrumPlan& plan, const Guides& guides, Role r, int step)
{
    if (step < 0 || step >= plan.length)
        return false;

    const auto& c = plan.at (r, step);

    if (! c.on)
        return c.origin == Origin::none;

    const auto comp = compile (style);
    const int bar = step / kBar, p = step % kBar;
    const int ri = static_cast<int> (r);
    const bool fillStep = plan.fillStart >= 0 && step >= plan.fillStart;
    const auto& list = fillsOfLength (style, plan.fillLength);
    const bool hasFill = plan.fill >= 0 && plan.fill < static_cast<int> (list.size());
    const bool inFill = fillStep;

    switch (c.origin)
    {
        case Origin::none:
            return false;

        case Origin::guide:
            return guides.isProtected (r) && guides.velocity[idx (static_cast<int> (r))][idx (step)] == c.velocity;

        case Origin::anchor:
        {
            const auto& lines = comp.lines[idx (ri)];

            if (inFill || ! hasRole (comp.anchorRoles, r) || c.source != plan.anchor || c.source < 0 || c.source >= static_cast<int> (lines.size()))
                return false;

            const auto& l = lines[idx (c.source)];
            return l.sym[idx ((bar % l.bars) * kBar + p)] == c.symbol;
        }

        case Origin::level:
        case Origin::euclid:
        {
            const auto& lines = comp.lines[idx (ri)];
            const int expected = plan.level[idx (ri)];

            if (inFill || hasRole (comp.anchorRoles, r) || c.source != expected || c.source < 0 || c.source >= static_cast<int> (lines.size()))
                return false;

            const auto& l = lines[idx (c.source)];
            return l.euclid == (c.origin == Origin::euclid) && l.sym[idx ((bar % l.bars) * kBar + p)] == c.symbol;
        }

        case Origin::fill:
        {
            if (! inFill || ! hasFill || c.source != plan.fill)
                return false;

            for (const auto& line : list[idx (plan.fill)].pattern)
                if (line.role == style::roleName (r))
                {
                    const auto symbols = fillSymbols (line.text, plan.fillLength);
                    return step - plan.fillStart < static_cast<int> (symbols.size()) && symbols[idx (step - plan.fillStart)] == c.symbol;
                }

            return false;
        }

    }

    return false;
}

// --- ASCII view ----------------------------------------------------------------------------------------------------------------

std::string dumpPlan (const Style& style, const DrumPlan& plan, const Controls& controls)
{
    std::string out;
    char buf[160];

    const auto anchorId = plan.anchor >= 0 ? style.anchor[idx (plan.anchor)].id : std::string ("-");
    std::string fillId = "-";

    if (plan.fill >= 0)
        fillId = fillsOfLength (style, plan.fillLength)[idx (plan.fill)].id + " @" + std::to_string (plan.fillStart);

    std::string pulse = plan.pulse >= 0 ? style::roleName (roleAt (plan.pulse)) : "-";

    std::snprintf (buf, sizeof buf, "  anchor %s   fill %s   pulse %s   hits %d\n", anchorId.c_str(), fillId.c_str(), pulse.c_str(), plan.hits());
    out += buf;
    out += "            ";

    for (int b = 0; b < plan.length / kBar; ++b)
        out += b == 0 ? "0   4   8   12  " : "|0   4   8   12  ";

    out += "\n";

    for (int rowIndex = 0; rowIndex < kNumRoles; ++rowIndex) // in the order of the voice table
    {
        const auto r = style::roleOfRow (rowIndex);
        const auto& cells = plan.rows[idx (static_cast<int> (r))];
        int smin[3] = { 128, 128, 128 }, smax[3] = { 0, 0, 0 };  // per symbol: X, x, o
        bool guide = false, any = false;

        for (int s = 0; s < plan.length; ++s)
        {
            const auto& c = cells[idx (s)];

            if (! c.on)
                continue;

            any = true;
            guide = guide || c.origin == Origin::guide;
            const int k = c.symbol == 'X' ? 0 : c.symbol == 'x' ? 1 : 2;
            smin[k] = std::min (smin[k], static_cast<int> (c.velocity));
            smax[k] = std::max (smax[k], static_cast<int> (c.velocity));
        }

        if (! any && ! controls.isOn (r))
            continue;

        std::snprintf (buf, sizeof buf, "  %-9s ", style::roleName (r));
        out += buf;

        for (int s = 0; s < plan.length; ++s)
        {
            if (s > 0 && s % kBar == 0)
                out += '|';

            out += cells[idx (s)].on ? cells[idx (s)].symbol : '.';
        }

        if (guide)
            out += "  guide";

        for (int k = 0; k < 3 && ! guide; ++k)
        {
            if (smax[k] == 0)
                continue;

            std::snprintf (buf, sizeof buf, "  %c %d-%d", "Xxo"[k], smin[k], smax[k]);
            out += buf;
        }

        out += '\n';
    }

    return out;
}

} // namespace trado::drummer
