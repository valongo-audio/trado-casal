#pragma once

// Songs, schema 1 (D132 clean v1 reset; E32.1, E34.3, E35.2, E39, docs/SONGS.md, D86, D91, D94, D119): the in-memory model of a song file (`.tradosong`, JSON). No JUCE.
// A song is an ordered list of 1 to 32 parts. Each part has an optional name, a length of 1 to 64 steps (16, 32 or 64 with a recipe), an optional groove and at least one of
// two things: a RECIPE (a style by id, pad X and Y, pieces, the eight ways, a fill and a seed: the Drummer writes it once) and/or ROWS (its cells by
// instrument, read with the very rules of a <ROW> of a song, PatternState.h). Only a recipe: the Drummer writes the part when the song is loaded. Rows,
// with or without a recipe: they are loaded as they are and the recipe, if any, is kept. Optional too: the Drummer locks (row ids) and the exact
// Fills wheel. Applying a song replaces every part;
// DrummerBatch.h turns a validated song into the cells of every part. Names, the style id, the fill and the rate stay as found in the file so
// the validator can report them (SongFileValidate.h). A song may carry styles of its own: they belong to the song, are validated
// with the rules of the factory ones and win over a library style with the same id.

#include "Drummer.h"
#include "DrummerState.h"
#include "Pattern.h"
#include "Style.h"
#include "TrackSettings.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace trado::songfile
{

inline constexpr int kSchema = 1;
inline constexpr int kMinEnergy = 1, kMaxEnergy = 5; // how intense the song is overall (1 calm … 5 intense), 0 = not given
inline constexpr int kMinBpm = 30, kMaxBpm = 300; // the song's own tempo, only to find and show it (0 = not given)
inline constexpr const char* kType = "song";
inline constexpr int kMaxParts = kNumPatterns;          // 32
inline constexpr std::size_t kMaxNameBytes = 48;        // the song's name: as long as a preset's name
inline constexpr std::size_t kMaxPartNameBytes = kMaxPatternNameBytes; // a part's name: what Pattern keeps (24)
inline constexpr std::uint64_t kMaxNumberSeed = (1ull << 53) - 1; // a larger seed is written as a text: JSON numbers are exact only up to 2^53

/** The four choices of the Fills buttons (DrummerWidgets.cpp FillsButtons::valueOf). */
enum class Fill { none, beat, half, bar };

inline constexpr std::array<const char*, 4> kFillNames { "none", "beat", "half", "bar" };

inline bool fillFromName (std::string_view name, Fill& out) noexcept
{
    for (std::size_t i = 0; i < kFillNames.size(); ++i)
        if (name == kFillNames[i])
        {
            out = static_cast<Fill> (i);
            return true;
        }

    return false;
}

/** The fill a Fills wheel stands for: the zone the generator reads (Drummer.cpp fillStepsForWheel). The other way round of fillWheel. */
inline Fill fillOfWheel (double wheel) noexcept
{
    return wheel <= 0.0 ? Fill::none : wheel <= drummer::kFillsBeatMax ? Fill::beat : wheel <= drummer::kFillsHalfMax ? Fill::half : Fill::bar;
}

/** The Fills wheel a fill stands for: the values the Fills buttons write (0, the end of the beat zone, the end of the half zone, 1). */
inline double fillWheel (Fill f) noexcept
{
    switch (f)
    {
        case Fill::beat: return drummer::kFillsBeatMax;
        case Fill::half: return drummer::kFillsHalfMax;
        case Fill::bar:  return 1.0;
        case Fill::none: break;
    }

    return 0.0;
}

/** What the Drummer writes into a recipe part. Absent values take what choosing the style gives (live::chooseStyle): its start X and Y, every
    piece it has material for (D71) and every way centred. */
struct RecipeSpec
{
    std::string style;                                  // a style id of the library (required)
    std::optional<double> x, y;                         // pad X (Simple .. Complex) and Y (Soft .. Hard), 0..1
    std::optional<std::vector<std::string>> pieces;     // piece names (Roles.h kPieceNames) that are on
    std::vector<std::pair<std::string, double>> ways;   // piece name -> way (manner), -0.5..0.5; a piece not named is centred
    std::uint64_t seed = drummer::DrummerLimits::kDefaultSeed;
    std::string fill = "none";                          // none | beat | half | bar
};

/** The groove of a part (groove::Settings with the rate as its label). Absent values take the defaults of a new part. */
struct GrooveSpec
{
    int swing = groove::kDefaultSwing;
    int humanizeVelocity = groove::kDefaultHumanizeVelocity;
    int humanizeTiming = groove::kDefaultHumanizeTiming;
    int accentVelocity = groove::kDefaultAccentVelocity;
    int beatEmphasis = groove::kDefaultBeatEmphasis;
    int noteLength = notelen::kDefault;
    int flamTime = flam::kDefaultMs;
    std::string rate = rate::kLabels[static_cast<std::size_t> (rate::kDefault)];
};

/** An instrument of a song is named by `trado::isInstrumentKey` (TrackSettings.h): a role ("kick", "hat_open"...) or "name:" and the name of a row without one. */
inline constexpr const char* kNamePrefix = kInstrumentNamePrefix;

/** One instrument of a part, with its 64 cells as Pattern stores them, read by the parser with state::parseRowCells (the rules of a <ROW> of a song). */
struct RowCells
{
    std::string instrument;
    bool hasInstrument = false;  // absent: the parser reports it
    std::array<std::uint32_t, kMaxSteps> raw {};

    RowCells() { raw.fill (cell::kDefault); }
};

/** The settings of one instrument's track that travel with the song: the very attributes of a <ROW> (rate, dir, rot, choke, len, tracklen, level, swing,
    offset and lock). An instrument the song does not list has the settings of a new track. */
struct InstrumentSpec
{
    std::string instrument;
    bool hasInstrument = false;
    TrackSettings settings;
};

struct PartSpec
{
    std::string name;
    int length = 0;                                 // required: 1..64 steps (16, 32 or 64 = 1, 2 or 4 bars of 4/4 at 1/16; a recipe needs one of those; 12 = 3/4 or 6/8, 20 = 5/4)
    bool hasLength = false;                         // absent: the parser reports it
    std::optional<RecipeSpec> recipe;               // the Drummer recipe: written once on load when there are no rows, kept when there are
    std::optional<std::vector<RowCells>> rows;      // the cells as they are: at least one of recipe and rows
    std::vector<std::string> locks;                 // the instruments the Drummer must not write over (DrummerState::locks), each once
    std::optional<double> fillsWheel;               // the exact Fills wheel, 0..1; absent: the one the recipe's fill stands for
    int bars = 0;                                   // how many bars the part lasts in Song mode, 1..64; absent (0): its natural length
    bool hasBars = false;                           // `bars` was in the file (then it must be 1..64)
    GrooveSpec groove;

    bool isManual() const noexcept { return rows.has_value() && ! recipe.has_value(); }
};

/** A style that travels inside the song. `json` is the style as the parser read it, compact: what the writer puts back and what
    a saved song keeps (E34.4); `style` is that text parsed. Valid songs only hold styles that passed style::validate. */
struct EmbeddedStyle
{
    std::string json;
    style::Style style;
};

struct SongFile
{
    int schema = 0;          // 0 = absent
    std::string type;        // "song"
    std::string name;
    std::string description;
    std::string use;         // what the song is for (one tag: background, live, dance, rehearsal, video…; the list filters by it), empty = absent
    int energy = 0;          // kMinEnergy..kMaxEnergy, 0 = absent; the list shows and filters by it
    int bpm = 0;             // the tempo the song was made for (kMinBpm..kMaxBpm), 0 = absent; the list shows and filters by it, loading it does not change the host tempo
    std::vector<std::string> tags;  // the same grammar as a style's tags (genre for the filter); no effect on what is written
    std::vector<EmbeddedStyle> styles;  // the song's own styles (any number, each id once); a recipe names one of them and nothing else
    std::vector<InstrumentSpec> instruments; // the track settings of the instruments (each once)
    std::vector<PartSpec> parts;
};

/** The rate index of a label ("1/16", "1/8T"...), or -1. */
inline int rateFromLabel (std::string_view label) noexcept
{
    for (int r = 0; r < rate::kCount; ++r)
        if (label == rate::kLabels[static_cast<std::size_t> (r)])
            return r;

    return -1;
}

/** The groove a valid spec stands for. */
inline groove::Settings settingsOf (const GrooveSpec& g) noexcept
{
    groove::Settings s;
    s.swing = g.swing;
    s.humanizeVelocity = g.humanizeVelocity;
    s.humanizeTiming = g.humanizeTiming;
    s.accentVelocity = g.accentVelocity;
    s.beatEmphasis = g.beatEmphasis;
    s.noteLength = g.noteLength;
    s.flamTime = g.flamTime;
    const int r = rateFromLabel (g.rate);
    s.patternRate = r >= 0 ? r : rate::kDefault;
    return s;
}

} // namespace trado::songfile
