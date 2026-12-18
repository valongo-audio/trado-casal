#pragma once

// Drummer: the musical generator. No JUCE.
//
// Pure function of its input: a validated style (Style.h, schema 1), the controls of the panel (pad X/Y, the eight kit pieces, the
// Fills wheel), a seed, the guides (the protected rows of the section) and the phrase length -> a DrumPlan (14 rows x 64 steps: on,
// velocity, origin) plus notices. Same input => same plan, bit for bit. It never touches Pattern: DrummerWrite.h writes the plan
// into the selected section. Message thread only (it allocates). Never called from processBlock.
//
// A style draws everything it does in its patterns and in the X / Y ranges they are valid for; the generator adds no musical rule
// of its own beyond the ones below.

#include "DrumMap.h"
#include "Roles.h"
#include "Style.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace trado::drummer
{

using style::Piece;
using style::Role;
using style::kNumPieces;
using style::kNumRoles;

// --- Constants: covered by tests, tunable after the ear audits ---------------------------------------------------------------------

/** A piece's manner is added to the pad's X for that piece only, within +-kMannerRange (3.2.1). */
inline constexpr double kMannerRange = 0.5;

/** Fills wheel: 0 = no fills; up to kFillsBeatMax a beat; up to kFillsHalfMax half a bar; above, a whole bar. */
inline constexpr double kFillsBeatMax = 0.33;
inline constexpr double kFillsHalfMax = 0.66;

/** Most plan writes per second while a gesture lasts (3.4). */
inline constexpr int kWriteRateHz = 30;

/** One 4/4 bar of 1/16 steps: levels and the phrase are bars. */
inline constexpr int kBarSteps = style::kBarSteps;

// --- Hash: stable across runs and platforms, never std::hash ------------------------------------------------------

namespace hash
{
/** splitmix64's finaliser. */
constexpr std::uint64_t mix (std::uint64_t z) noexcept
{
    z += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

/** FNV-1a 64 of a text (ids, role names, salts). */
constexpr std::uint64_t text (std::string_view s) noexcept
{
    std::uint64_t h = 0xcbf29ce484222325ull;

    for (char c : s)
    {
        h ^= static_cast<std::uint8_t> (c);
        h *= 0x100000001b3ull;
    }

    return h;
}

/** Folds a number into a hash. Order matters: combine (combine (h, a), b) != combine (combine (h, b), a). */
constexpr std::uint64_t combine (std::uint64_t h, std::uint64_t v) noexcept { return mix (h ^ mix (v)); }

/** Folds a text (a salt, an id) into a hash. */
constexpr std::uint64_t salt (std::uint64_t h, std::string_view s) noexcept { return combine (h, text (s)); }

/** A hash as a number in (0, 1), never 0 or 1. */
constexpr double unit (std::uint64_t h) noexcept
{
    return (static_cast<double> (h >> 12) + 0.5) * (1.0 / 4503599627370496.0);  // 52 bits: the largest value is 1 - 2^-53
}

/** The seed of a role, hash(seed, role) of SPEC-v3 5: keyed by the role's JSON name, so it does not depend on enum order. */
constexpr std::uint64_t roleSeed (std::uint64_t seed, Role r) noexcept
{
    return salt (salt (seed, "role"), style::roleName (r));
}
} // namespace hash

// --- Input ----------------------------------------------------------------------------------------------------------------------

struct PieceSetting
{
    bool on = false;
    double manner = 0.0;  // -0.5 .. +0.5, added to X for this piece only
};

/** What the panel holds. */
struct Controls
{
    double complexity = 0.5;  // X: Simple <-> Complex
    double intensity = 0.5;   // Y: Soft <-> Hard
    std::array<PieceSetting, kNumPieces> pieces {};
    double fills = 0.0;       // the Fills wheel, 0 .. 1

    PieceSetting& piece (Piece p) noexcept { return pieces[static_cast<std::size_t> (p)]; }
    const PieceSetting& piece (Piece p) const noexcept { return pieces[static_cast<std::size_t> (p)]; }
    bool isOn (Role r) const noexcept { return piece (style::pieceOfRole (r)).on; }
};

/** The controls a style starts with (3.2): the pad at `start`, the pieces of start.pieces on, every manner centred.
    The Fills wheel is not part of the style and keeps `fills`. */
Controls startControls (const style::Style& style, double fills = 0.0);

/** The protected roles of the section  and what they hold. A protected role is never written; a protected role with hits
    is a guide (5.6). The generator speaks roles, not grid rows (D70): live::guidesFrom turns the protected rows of the pattern into this. */
struct Guides
{
    std::uint32_t protectedRoles = 0;  // bit = Role: its row has the Drummer lock of the section or the Generate lock
    std::array<std::array<std::uint8_t, kMaxSteps>, kNumRoles> velocity {};  // by Role: the cells of the protected rows; 0 = off

    bool isProtected (Role r) const noexcept { return (protectedRoles & style::roleBit (r)) != 0; }

    /** Protects `r` (with no hits until setHit adds them). */
    void protect (Role r) noexcept;
    /** Protects the row of `r` and puts a hit of velocity `vel` (1-127) on `step`. */
    void setHit (Role r, int step, std::uint8_t vel = 100) noexcept;

    /** A guide: protected and with at least one hit in the first `length` steps. */
    bool isGuide (Role r, int length) const noexcept;
};

/** A track setting the Drummer does not correct: it writes in step space (step n = column n) and assumes rate 1/16.
    E4 reads the settings that are not at their default from Pattern and passes them in; the generator never reads Pattern. */
enum class TrackSetting : std::uint8_t
{
    rotation,     // the track is rotated (value = steps)
    direction,    // the track does not play forwards (value = direction index as Pattern stores it)
    length,       // the track has its own length (F10; value = steps)
    rate,         // the track has its own rate (value = rate index as Pattern stores it)
    patternRate   // the rate of the part being written is not 1/16 (row = -1; value = rate index)
};

struct TrackSettingsWarning
{
    int row = -1;   // grid row of the pattern (what the panel names); -1 for patternRate
    int role = -1;  // style::Role of that row (what the generator reasons about); -1 for patternRate
    TrackSetting setting = TrackSetting::rotation;
    int value = 0;
};

/** What the generator needs to know about the plugin besides the panel (5.9, 3.6). E4 fills it from Pattern. */
struct Context
{
    bool chokeShared = true;                          // CH and OH share a choke group
    std::vector<TrackSettingsWarning> trackSettings;  // the settings of 3.6 that are not at their default
};

// --- Output ---------------------------------------------------------------------------------------------------------------------

/** Where a hit of the plan comes from (every hit is traceable). */
enum class Origin : std::uint8_t
{
    none,    // the cell is off
    anchor,  // the anchor level (source = its index)
    level,   // a tab level of the role (source = its index in the role's list)
    euclid,  // a euclidean level of the role (source = its index in the role's list)
    fill,    // the fill (source = its index in the list of its length)
    guide    // a hit of a protected row, copied as it is (source = -1)
};

const char* originName (Origin o) noexcept;

/** Roles the style gives material to (anchor, levels, fills): the roles the generator can write. */
std::uint32_t playableRoles (const style::Style& style);

struct PlanCell
{
    bool on = false;
    std::uint8_t velocity = 0;   // 1-127 when on, 0 when off
    char symbol = '.';           // X, x or o of the material ('x' for guide hits), '.' when off
    Origin origin = Origin::none;
    std::int16_t source = -1;
    std::int8_t offsetMs = 0;    // the style's feel for this hit (-30..30); 0 for a guide hit and for a style without feel
    std::uint8_t repeat = 1;     // the style's Note Repeat (1-4), D100; 1 for a guide hit and for a style without one
    std::uint8_t chance = 100;   // the style's chance in % (1-100), D100
    bool flam = false;           // the style's flam, D100

    bool operator== (const PlanCell& o) const noexcept
    {
        return on == o.on && velocity == o.velocity && symbol == o.symbol && origin == o.origin && source == o.source && offsetMs == o.offsetMs && repeat == o.repeat && chance == o.chance && flam == o.flam;
    }
    bool operator!= (const PlanCell& o) const noexcept { return ! (*this == o); }
};

/** Something the panel may show. "Style not available" is the panel's: it has no style to generate with. */
enum class NoticeCode
{
    fillShortened,   // no playable fill of the wheel's length: a shorter one is used (detail = its id)
    noPlayableFill,  // the wheel asks for a fill but none can be played with the pieces on at this X, Y
    chokeNotShared,  // the plan plays hat and hat_open but CH and OH do not share a choke group: warned, not forced
    trackSetting,    // a row the plan writes (or the pattern) has a setting of 3.6 (track; detail = role name, or "pattern")
    noMaterial       // a piece that is on has no material in the style: it stays silent (detail = piece name)
};

struct Notice
{
    NoticeCode code;
    std::string detail;
    TrackSettingsWarning track {};  // trackSetting only: the input it comes from
};

/** The section the generator wants. Rows beyond `length` are off. Protected rows hold the guides as they are. */
struct DrumPlan
{
    int length = kDefaultSteps;
    std::array<std::array<PlanCell, kMaxSteps>, kNumRoles> rows {};  // by Role; writePlan puts each in the row that carries the role

    // What was chosen (for tests, the audit tool and the panel).
    int anchor = -1;                       // index in style.anchor; -1 = none (invalid style)
    std::array<int, kNumRoles> level {};   // per Role: for an anchor role the anchor level, else its index in the role's list; -1 = silent
    int fill = -1;                         // index in the list of its length; -1 = the phrase has no fill
    int fillLength = 0;                    // 4, 8 or 16 when there is a fill
    int fillStart = -1;                    // first step of the fill (it always ends on the last step of the phrase)
    int pulse = -1;                        // Role carrying the pulse (hat or ride), or -1

    std::vector<Notice> notices;

    const PlanCell& at (Role r, int step) const noexcept { return rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (step)]; }
    PlanCell& at (Role r, int step) noexcept { return rows[static_cast<std::size_t> (r)][static_cast<std::size_t> (step)]; }

    int hits (Role r) const noexcept;  // hits of a role in the phrase
    int hits() const noexcept;         // all hits in the phrase

    /** Same cells and same choices (notices are not compared). */
    bool sameAs (const DrumPlan& o) const noexcept;
};

// --- The generator ----------------------------------------------------------------------------------------------------------

/** The plan for `style` (validated), `controls`, `seed`, `guides` and a phrase of `length` steps (16, 32 or 64; anything else is
    treated as 16). Deterministic. */
DrumPlan generate (const style::Style& style, const Controls& controls, std::uint64_t seed, const Guides& guides, int length);

/** The same with the context: the notices also warn about the track settings of the rows the plan writes. The cells do not
    depend on the context. */
DrumPlan generate (const style::Style& style, const Controls& controls, std::uint64_t seed, const Guides& guides, int length,
               const Context& context);

/** Convenience: no guides. */
DrumPlan generate (const style::Style& style, const Controls& controls, std::uint64_t seed, int length);

// --- The rules, exposed for tests and tools -----------------------------------------------------------------------------------

/** The anchor level for X (and the guides): among the levels that contain X, the most alike to the guides (Jaccard, averaged over
    every guide and bar of the phrase; 0 without guides), then the highest x.min, then the stable key. -1 if none. */
int chooseAnchor (const style::Style& style, double x, std::uint64_t seed, const Guides& guides, int length);

/** How alike an anchor level is to the guides. 0 when there is no guide. */
double guideSimilarity (const style::Style& style, int anchorLevel, const Guides& guides, int length);

/** c = clamp (X + manner of the role's piece, 0, 1). The manner is clamped to +-kMannerRange first. */
double roleComplexity (const Controls& controls, Role r) noexcept;

/** The stable key of a choice among alternatives: u^(1/weight) with u = unit(h), compared as log(u) / weight (same order). Higher wins. */
double stableKey (std::uint64_t h, double weight) noexcept;

/** Steps of the fill the wheel asks for: 0 (no fills), 4, 8 or 16. */
int fillStepsForWheel (double wheel) noexcept;

/** The velocity lane of a symbol (X, x or o) for a role at intensity Y: the style's range (the role's own, else the default, else the
    general one), made disjoint from the other two symbols of the role, scaled by the style's y_scale and kept disjoint after
    rounding. For any role and Y: lane(o).max < lane(x).min and lane(x).max < lane(X).min, all inside 1-127. */
style::VelSpan velocityLane (const style::Style& style, Role r, char symbol, double intensity);

/** Velocity of a hit inside the lane of its symbol (band of the bar position, then hash), clamped to the lane. */
std::uint8_t velocity (const style::Style& style, Role r, char symbol, int barStep, std::uint64_t roleSeed, double intensity);

/** True when the hit of `r` on `step` can be traced back to what made it: the anchor level, the role's level (its tab or euclid),
    the fill or the guide. An off cell is trivially traceable. */
bool traceable (const style::Style& style, const DrumPlan& plan, const Guides& guides, Role r, int step);

/** ASCII view of a plan for review. */
std::string dumpPlan (const style::Style& style, const DrumPlan& plan, const Controls& controls);

} // namespace trado::drummer
