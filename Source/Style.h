#pragma once

// Drummer styles, schema 1: the in-memory model of a style file. No JUCE.
// A style is a set of ASCII drum tabs: the anchor (kick + backbeat) by complexity level, every other role by level of X and
// optionally Y, fills by length (also by X and Y) and the choke groups. There are no rules or attributes for musical behaviour:
// everything a style does is drawn in its patterns and in the X / Y ranges they are valid for.
// Names (roles, pieces) and pattern texts stay as found in the file so the validator can report them; decode them with
// decodePattern() and resolve roles with Roles.h once the style has validated.

#include "Roles.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace trado::style
{

inline constexpr int kSchema = 1;
inline constexpr std::size_t kMaxIdLength = 64;
inline constexpr std::size_t kMaxTags = 12;       // tags only describe a style for the style window's search
inline constexpr std::size_t kMaxTagLength = 24;

/** Closed MIDI velocity interval. */
struct VelSpan
{
    int min = 1;
    int max = 127;
};

/** Velocity ranges of the three symbols (strong = accent, normal, ghost); an absent one falls back (see resolveVelocity). */
struct SymbolRanges
{
    std::optional<VelSpan> strong, normal, ghost;
};

/** General velocity ranges used where a style does not define its own. */
inline constexpr VelSpan kDefaultStrong { 100, 127 };
inline constexpr VelSpan kDefaultNormal { 70, 100 };
inline constexpr VelSpan kDefaultGhost { 25, 50 };

/** Time shift in ms of the three symbols (strong = accent, normal, ghost); positive plays late, negative early. An absent one falls back
    (see resolveFeel). The Drummer writes it as the step offset of the cell (E33), so it is exactly what the user can edit afterwards. */
template <class T>
struct Symbols
{
    std::optional<T> strong, normal, ghost;
};

using SymbolShifts = Symbols<int>;

/** A value per symbol, as a default and per role (the shape of `feel`, `repeat`, `flam` and `chance`): the role's own, else the default's, else absent. */
template <class T>
struct ByRole
{
    Symbols<T> byDefault;
    std::vector<std::pair<std::string, Symbols<T>>> roles;

    /** The value for `roleName` and `symbol` (X, x or o), if any. */
    std::optional<T> resolve (std::string_view roleName, char symbol) const
    {
        auto pick = [symbol] (const Symbols<T>& s) -> const std::optional<T>& { return symbol == 'X' ? s.strong : symbol == 'x' ? s.normal : s.ghost; };

        for (const auto& entry : roles)
            if (entry.first == roleName && pick (entry.second))
                return pick (entry.second);

        return pick (byDefault);
    }
};

/** Ranges of the cell attributes a style may write. Note Repeat 1-4 hits per step, chance 1-100 %, flam on or off. */
inline constexpr int kMinStyleRepeat = 1;
inline constexpr int kMaxStyleRepeat = 4;
inline constexpr int kMinStyleChance = 1;
inline constexpr int kMaxStyleChance = 100;

/** Range of a style's feel shift in ms, either side. Smaller than the cell's own (+-63) so the track offset and the humanize still fit. */
inline constexpr int kMaxFeelMs = 30;

/** Roles whose hits are the anchor of a style (kick plus the backbeat). */
constexpr bool isAnchorRole (Role r) noexcept
{
    return r == Role::kick || r == Role::snare || r == Role::clap || r == Role::rim;
}
inline constexpr int kBarSteps = 16;         // one 4/4 bar of 1/16 steps
inline constexpr int kMaxBars = 2;           // a level has one or two bars
inline constexpr int kMaxAnchorLevels = 4;   // more is a warning: every level change is an audible jump

/** Half-open interval [min, max) of a 0-1 control; a range ending at 1 includes the 1. So at Y = 0.7 a level [0, 0.7] is out
    and a level [0.7, 1] is in. */
struct Span
{
    double min = 0.0;
    double max = 1.0;

    bool contains (double v) const noexcept { return v >= min && (v < max || (max >= 1.0 && v <= 1.0)); }
};

/** Tolerance when comparing range ends, so 0.1 + 0.2 and 0.3 count as the same value. */
inline constexpr double kRangeEpsilon = 1e-9;

struct RoleText
{
    std::string role;
    std::string text;  // an ASCII tab line, see decodePattern
};

struct Euclid
{
    int hits = 0;
    int steps = 16;
    int rotation = 0;
};

struct AnchorLevel
{
    std::string id;
    Span x;
    double weight = 1.0;  // alternatives (levels with the same x.min) are drawn by weight
    std::vector<RoleText> pattern;
};

/** One level of a role: a tab line or a euclidean rhythm, valid for a range of X and optionally of Y. */
struct RoleLevel
{
    Span x;
    std::optional<Span> y;
    std::optional<std::string> pattern;
    std::optional<Euclid> euclid;
    std::string hit = "normal";  // accent | normal | ghost: what every euclid hit is
    double weight = 1.0;         // alternatives (same x.min) are drawn by weight
};

struct RoleLevels
{
    std::string role;
    std::vector<RoleLevel> levels;
};

struct FillOption
{
    std::string id;
    Span x;
    std::optional<Span> y;
    double weight = 1.0;
    std::vector<RoleText> pattern;
};

struct Style
{
    int schema = 0;          // 0 = absent
    std::string type;        // "style" ("profile" is reserved for v4)
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> tags;  // lower-case words for searching (genre, tempo, feel); no effect on what the style plays

    struct Start
    {
        double x = 0.5;
        double y = 0.5;
        std::optional<std::vector<std::string>> pieces;  // absent = every piece the style has material for
    } start;

    struct Suggested
    {
        std::optional<int> swing;             // 50-75
        std::optional<int> humanizeVelocity;  // 0-30
        std::optional<int> humanizeTiming;    // 0-20 ms
    } suggested;

    std::vector<std::vector<std::string>> choke;  // groups of roles that cut each other

    struct Dynamics
    {
        double yScaleLow = 0.75;      // velocity factor at Y = 0 and at Y = 1 (the generator's old fixed 0.75 + 0.25 Y)
        double yScaleHigh = 1.0;
        SymbolRanges byDefault;       // strong = accent, normal, ghost
        std::vector<std::pair<std::string, SymbolRanges>> roles;
    } dynamics;

    /** Where in time the hits of each role sit (optional; absent = on the grid): `default` per symbol and `roles` per role, like dynamics. */
    ByRole<int> feel;

    /** Cell attributes the Drummer writes besides the velocity (D100; all optional, absent = the plain cell): Note Repeat (1-4), chance (1-100 %) and flam. */
    ByRole<int> repeat;
    ByRole<int> chance;
    ByRole<bool> flam;

    std::vector<AnchorLevel> anchor;
    std::vector<RoleLevels> roles;

    struct Fills
    {
        std::vector<FillOption> beat, half, bar;  // 4, 8 and 16 steps
    } fills;

};

// --- Patterns -------------------------------------------------------------------------------------------------------

enum class Hit : std::uint8_t { none, normal, accent, ghost };

/** A decoded tab line: `bars` bars of equal length, bar after bar. */
struct Decoded
{
    std::vector<Hit> steps;
    int bars = 0;
};

enum class PatternProblem { none, noDelimiters, emptyBar, badChar, badBarLength };

struct DecodeResult
{
    Decoded value;
    PatternProblem problem = PatternProblem::none;
    int bar = 0;       // bar (0-based) of the problem
    char badChar = 0;  // the offending character, for badChar
    int found = 0;     // characters found, for badBarLength

    bool ok() const noexcept { return problem == PatternProblem::none; }
};

/** Decodes an ASCII drum tab: `|` opens, closes and separates bars; spaces are ignored. `-` silence, `g` ghost, upper case
    (`O`, `X`) accent, lower case (`o`, `x`) normal; the validator accepts either letter in any role. Every bar must have
    `barLength` characters (16, or 4 and 8 in fills). Pure; never throws. */
DecodeResult decodePattern (std::string_view text, int barLength = kBarSteps);

/** The steps of a euclidean level over `bars` bars of 16 steps (the rhythm of `steps` steps repeats). */
Decoded expandEuclid (const Euclid& e, Hit hit, int bars);

/** The hit a level's `hit` name means; normal for an unknown name. */
Hit hitOfName (std::string_view name) noexcept;

// --- Selecting levels -----------------------------------------------------------------------------------------------

/** Indices of the alternatives for a point of the pad: among the levels that contain x (and y, if the level gives one)
    those with the highest x.min; several share it = alternatives, the die chooses (weight). Empty if none contains it. */
std::vector<int> eligibleAnchor (const std::vector<AnchorLevel>& levels, double x);
std::vector<int> eligibleLevels (const std::vector<RoleLevel>& levels, double x, double y);
std::vector<int> eligibleFills (const std::vector<FillOption>& options, double x, double y);

// --- Derived data ---------------------------------------------------------------------------------------------------

/** Bit i set = Role i has material: it appears in an anchor level, has a role level, or is in a fill. */
std::uint32_t rolesWithMaterial (const Style& style);

/** Bit i set = Piece i has material. */
std::uint32_t piecesWithMaterial (const Style& style);

/** Pieces switched on when the style is chosen: start.pieces if given, otherwise every piece with material.
    Unknown names are ignored. */
std::uint32_t startPieces (const Style& style);

/** General velocity ranges (X strong 100-127, x normal 70-100, o ghost 25-50) where a style has none: the role's own range, else
    the style's default, else the general one. `symbol` is X, x or o. */
VelSpan resolveVelocity (const Style& style, std::string_view roleName, char symbol);

/** A short UTF-8 summary of the style's feel for the style window, "on the grid" when it has none: segments joined by " · ", the default's
    first ("others ghost +4 ms"), then each role in file order ("snare +12 ms", or "snare accent +7, normal +6 ms" when its values differ). Negative
    values use the minus sign (U+2212). */
std::string feelSummary (const Style& style);

/** The time shift in ms of a hit of `roleName` with `symbol` (X, x or o): the role's own value for that symbol, else the default's, else 0. */
int resolveFeel (const Style& style, std::string_view roleName, char symbol);

/** The Note Repeat (1 when the style gives none), the chance in % (100 when none) and the flam (false when none) of a hit of `roleName` with `symbol`. */
int resolveRepeat (const Style& style, std::string_view roleName, char symbol);
int resolveChance (const Style& style, std::string_view roleName, char symbol);
bool resolveFlam (const Style& style, std::string_view roleName, char symbol);

} // namespace trado::style
