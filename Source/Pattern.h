#pragma once

#include "CcLanes.h"
#include "DrumMap.h"
#include "Roles.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace trado
{

/** One cell packed into 32 bits so the audio thread reads all of its values with a single atomic load
    (never a half-updated cell). Layout, low bit first:
        bit 0       on
        bits 1-7    velocity 1..127
        bits 8-14   chance 0..100 %
        bits 15-17  repeat 1..4
        bit 18      accent
        bits 19-22  step condition (condition::k*, 0 = always)
        bit 23      flam (a grace note before the hit, SPEC-v2 §12.4)
        bit 24      cell lock (E27.10, D55): the user made or edited this hit by hand; the Drummer and Generate leave the cell alone.
                    The audio thread ignores it: it decodes the cell with the masks above.
        bits 25-31  time offset of the step in ms, signed (E33, D90): 7-bit two's complement, -63..63 (-64 is not valid); all-zero bits = 0 ms,
                    so cell::kDefault and every cell written without it stay valid. Negative = ahead of the grid, positive = laid back.
    pack() never touches the accent, condition, flam, lock and offset bits, so they stay 0 until set by their own setters. */
namespace nudge
{
/** Time offset in ms: the range of the offset of a step (cell bits 25-31) and of a track (Pattern::getTrackOffset). Signed:
    negative plays the note ahead of the grid, positive later. A note's offset is the sum of the two (up to +-126 ms). */
inline constexpr int kMinMs = -63, kMaxMs = 63, kDefaultMs = 0;

constexpr bool isValidMs (int v) noexcept { return v >= kMinMs && v <= kMaxMs; }
} // namespace nudge

namespace cell
{
inline constexpr int kMinVelocity = 1;
inline constexpr int kMaxVelocity = 127;
inline constexpr int kDefaultVelocity = 100;
inline constexpr int kDefaultChance = 100;
inline constexpr int kDefaultRepeat = 1;
inline constexpr int kMinRepeat = 1;
inline constexpr int kMaxRepeat = 4;

inline constexpr std::uint32_t kOnBit = 1u;
inline constexpr int kVelocityShift = 1;
inline constexpr int kChanceShift = 8;
inline constexpr int kRepeatShift = 15;
inline constexpr std::uint32_t kVelocityMask = 0x7fu << kVelocityShift;
inline constexpr std::uint32_t kChanceMask = 0x7fu << kChanceShift;
inline constexpr std::uint32_t kRepeatMask = 0x7u << kRepeatShift;
inline constexpr int kAccentShift = 18;
inline constexpr int kConditionShift = 19;
inline constexpr std::uint32_t kAccentMask = 0x1u << kAccentShift;
inline constexpr std::uint32_t kConditionMask = 0xfu << kConditionShift;
inline constexpr std::uint32_t kReservedMask = kAccentMask | kConditionMask; // bits owned by their own setters, not by pack()
inline constexpr int kFlamShift = 23;
inline constexpr std::uint32_t kFlamMask = 0x1u << kFlamShift; // owned by setFlam, like the reserved ones (kReservedMask keeps its F4 meaning)
inline constexpr int kLockShift = 24;
inline constexpr std::uint32_t kLockMask = 0x1u << kLockShift; // owned by setCellLocked; never changes how the cell sounds
inline constexpr int kOffsetShift = 25;
inline constexpr std::uint32_t kOffsetMask = 0x7fu << kOffsetShift; // owned by setStepOffset; 7-bit two's complement, see packOffset / offsetOf
inline constexpr int kMinChance = 0;
inline constexpr int kMaxChance = 100;

constexpr bool isValidVelocity (int v) noexcept { return v >= kMinVelocity && v <= kMaxVelocity; }

constexpr bool isValidChance (int c) noexcept { return c >= kMinChance && c <= kMaxChance; }

constexpr bool isValidRepeat (int r) noexcept { return r >= kMinRepeat && r <= kMaxRepeat; }

constexpr std::uint32_t pack (bool on, int velocity, int chance, int repeat) noexcept
{
    return (on ? kOnBit : 0u) | (static_cast<std::uint32_t> (velocity) << kVelocityShift)
         | (static_cast<std::uint32_t> (chance) << kChanceShift) | (static_cast<std::uint32_t> (repeat) << kRepeatShift);
}

/** The offset bits for `ms` (-63..63; anything else is cut to 7 bits, the callers validate first). */
constexpr std::uint32_t packOffset (int ms) noexcept { return (static_cast<std::uint32_t> (ms) & 0x7fu) << kOffsetShift; }

/** The offset in ms stored in `bits`, decoded with the mask. The one pattern that is not valid (-64) reads as -63, like a condition out of range reads as Always. */
constexpr int offsetOf (std::uint32_t bits) noexcept
{
    const int raw = static_cast<int> ((bits & kOffsetMask) >> kOffsetShift);
    return raw >= 64 ? std::max (raw - 128, nudge::kMinMs) : raw;
}

/** An off cell holding the default values. */
inline constexpr std::uint32_t kDefault = pack (false, kDefaultVelocity, kDefaultChance, kDefaultRepeat);

/** The cell that stays when two roles of a row have the same step: the one that is on with the higher stored velocity (the accent does not count), whole; in a
    tie, `first` (the role that comes first in the row's list). An off cell never beats an on one, nor a blank one a cell that holds something. */
constexpr std::uint32_t stronger (std::uint32_t first, std::uint32_t second) noexcept
{
    const auto rank = [] (std::uint32_t bits) constexpr noexcept
    {
        return (bits & kOnBit) != 0 ? 2u + ((bits & kVelocityMask) >> kVelocityShift) : (bits != kDefault ? 1u : 0u);
    };

    return rank (second) > rank (first) ? second : first;
}
} // namespace cell

/** Step conditions: a step plays only on some laps of the pattern. Stored in 4 bits of the cell (bits 19-22).
    `a:b` plays on lap a of every b laps. The lap is floor(k / numSteps) with k the track's absolute step counter, so it is
    stateless like chance. (The "Fill" / "not Fill" conditions of F9 were removed with E27.11, D55: a fill is drawn into the pattern.) */
namespace condition
{
inline constexpr int kAlways = 0;
inline constexpr int k1of2 = 1, k2of2 = 2, k1of3 = 3, k2of3 = 4, k3of3 = 5, k1of4 = 6, k2of4 = 7, k3of4 = 8, k4of4 = 9;
inline constexpr int kFirst = 10, kNotFirst = 11;
inline constexpr int kCount = 12;

inline constexpr std::array<const char*, kCount> kLabels { "-", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "1st", "!1st" };
inline constexpr std::array<const char*, kCount> kNames { "Always", "1 of 2", "2 of 2", "1 of 3", "2 of 3", "3 of 3", "1 of 4", "2 of 4", "3 of 4", "4 of 4",
                                                          "First lap", "Not first lap" };

constexpr bool isValid (int c) noexcept { return c >= 0 && c < kCount; }

/** Does a step with condition `c` play on lap `lap` (>= 0)? Pure. An invalid code counts as "always". */
constexpr bool passes (int c, std::int64_t lap) noexcept
{
    switch (c)
    {
        case k1of2: return lap % 2 == 0;
        case k2of2: return lap % 2 == 1;
        case k1of3: return lap % 3 == 0;
        case k2of3: return lap % 3 == 1;
        case k3of3: return lap % 3 == 2;
        case k1of4: return lap % 4 == 0;
        case k2of4: return lap % 4 == 1;
        case k3of4: return lap % 4 == 2;
        case k4of4: return lap % 4 == 3;
        case kFirst: return lap == 0;
        case kNotFirst: return lap != 0;
        default: return true;
    }
}
} // namespace condition

/** Pattern-wide groove settings. Plain integers; the Pattern stores them as atomics. */
namespace groove
{
inline constexpr int kMinSwing = 50, kMaxSwing = 75, kDefaultSwing = 50;      // % of the pair that the first step takes; 50 = straight
inline constexpr int kMaxHumanizeVelocity = 30, kDefaultHumanizeVelocity = 0; // +/- velocity units
inline constexpr int kMaxHumanizeTiming = 20, kDefaultHumanizeTiming = 0;     // ms, only ever late
inline constexpr int kMinAccentVelocity = 1, kMaxAccentVelocity = 127, kDefaultAccentVelocity = 127;
inline constexpr int kFollowGlobalSwing = 0; // track value meaning "use the swing of the part" (Auto, E22.4; per part since D81)
inline constexpr int kMaxBeatEmphasis = 20, kDefaultBeatEmphasis = 0;      // velocity added on the beats; half of it on the off-beat 8ths

constexpr bool isValidSwing (int v) noexcept { return v >= kMinSwing && v <= kMaxSwing; }
constexpr bool isValidTrackSwing (int v) noexcept { return v == kFollowGlobalSwing || isValidSwing (v); }
constexpr bool isValidHumanizeVelocity (int v) noexcept { return v >= 0 && v <= kMaxHumanizeVelocity; }
constexpr bool isValidHumanizeTiming (int v) noexcept { return v >= 0 && v <= kMaxHumanizeTiming; }
constexpr bool isValidAccentVelocity (int v) noexcept { return v >= kMinAccentVelocity && v <= kMaxAccentVelocity; }
constexpr bool isValidBeatEmphasis (int v) noexcept { return v >= 0 && v <= kMaxBeatEmphasis; }

/** Beat emphasis: the velocity added to a note whose NOMINAL time (before swing and humanize) is `slot` of a grid of `slotsPerBeat`
    slots a quarter note (an even number), counted from ppq 0: `amount` on a quarter note, amount / 2 (rounded down) on the 8th between two
    quarters, 0 anywhere else. Pure. */
constexpr int beatEmphasis (std::int64_t slot, int slotsPerBeat, int amount) noexcept
{
    if (amount <= 0 || slotsPerBeat < 2)
        return 0;

    if (slot % slotsPerBeat == 0)
        return amount;

    return slot % (slotsPerBeat / 2) == 0 ? amount / 2 : 0;
}

} // namespace groove

/** Note length: how long a note lasts, as a % of one PART of a step (the step divided by its Note Repeat count).
    The pattern has a global value (default 50 %, the historical "half a part") and every track may override it. */
namespace notelen
{
inline constexpr int kMin = 10, kMax = 100, kDefault = 50;
inline constexpr int kFollowGlobal = 0; // track value meaning "use the note length of the part" (per part since D81)

constexpr bool isValid (int v) noexcept { return v >= kMin && v <= kMax; }
constexpr bool isValidForTrack (int v) noexcept { return v == kFollowGlobal || isValid (v); }
} // namespace notelen

/** Track length: a track may loop over fewer or more steps than the pattern (polymeter). 1..64 steps; 0 means
    "follow the pattern's length" (the default), so old states and the pattern length keep behaving as before. */
namespace tracklen
{
inline constexpr int kFollowPattern = 0;
inline constexpr int kMin = 1, kMax = kMaxSteps;
inline constexpr int kStepsPerPage = 16; // the UI shows the grid in pages of 16 steps

constexpr bool isValid (int v) noexcept { return v >= kMin && v <= kMax; }
constexpr bool isValidForTrack (int v) noexcept { return v == kFollowPattern || isValid (v); }
} // namespace tracklen

/** MIDI input settings. The input channel is 0 (omni: any channel) or 1..16. The base note is where the block of control
    notes starts (mute x kMuteCount, reset, part 1..kNumPatterns: kControlCount notes in all), so it runs from 0 to 127 - kControlCount + 1. */
namespace midiin
{
inline constexpr int kOmni = 0;
inline constexpr int kDefaultChannel = kOmni;
inline constexpr int kDefaultBase = 52; // E2: right above the default pads (36..51), which win over a control note on the same pitch
inline constexpr bool kDefaultEnabled = true;

// Offsets of the control notes inside the block that starts at the base note.
inline constexpr int kMuteFirst = 0;
inline constexpr int kMuteCount = kDefaultRows; // the first rows have a mute note; the rest are reached from the UI or the host only
inline constexpr int kReset = kMuteFirst + kMuteCount; // fixed whatever the number of parts
inline constexpr int kPatternFirst = kReset + 1;
inline constexpr int kControlCount = kPatternFirst + kNumPatterns;

inline constexpr int kMaxBase = 127 - kControlCount + 1;

// Two more notes right after the block: B+47 transposes the output notes down a semitone and B+48 up one. They are not counted in
// kControlCount, so the base range (and a saved base of 80 or 81) stays valid; with such a base they fall past note 127 and cannot be sent.
inline constexpr int kTransposeDown = kControlCount;
inline constexpr int kTransposeUp = kControlCount + 1;
inline constexpr int kBlockCount = kControlCount + 2; // the whole block: control notes and the two transpose notes
inline constexpr int kMaxTranspose = 24;              // the transposition runs from -24 to +24 semitones

constexpr bool isValidChannel (int ch) noexcept { return ch >= kOmni && ch <= 16; }
constexpr bool isValidBase (int note) noexcept { return note >= 0 && note <= kMaxBase; }
} // namespace midiin

/** Track level: scales the velocity of the whole track, in % (0..150, default 100). */
namespace level
{
inline constexpr int kMin = 0, kMax = 150, kDefault = 100;

constexpr bool isValid (int v) noexcept { return v >= kMin && v <= kMax; }

/** The velocity after the track level, rounded to the nearest integer and not yet clamped. 100 % returns `velocity` unchanged. */
constexpr int scale (int velocity, int levelPercent) noexcept { return (velocity * levelPercent + 50) / 100; }
} // namespace level

/** Randomise density: 0..100 %, default 50. Stored in Pattern as a single atomic so the Generate panel, XML state and host parameter share one source of truth. */
namespace gendensity
{
inline constexpr int kMin = 0, kMax = 100, kDefault = 50;

constexpr bool isValid (int v) noexcept { return v >= kMin && v <= kMax; }
} // namespace gendensity

/** Flam: a grace note `time` ms before the hit, at kGracePercent of the hit's velocity. */
namespace flam
{
inline constexpr int kMinMs = 5, kMaxMs = 50, kDefaultMs = 20;
inline constexpr int kGracePercent = 60;

constexpr bool isValidMs (int v) noexcept { return v >= kMinMs && v <= kMaxMs; }
} // namespace flam

/** Playback rate of a track or of a part: the length of one step. An index into a fixed table:
    1/4, 1/8, 1/16, 1/32 and the triplets 1/8T, 1/16T, 1/32T. A track either has its own rate (the same in every part) or follows the
    rate of the part that plays (D81, E31.10: the pattern rate is part of each part's groove). */
namespace rate
{
inline constexpr int kCount = 7;
inline constexpr int kDefault = 2;        // 1/16: a part's default rate (a step = 0.25 ppq)
inline constexpr int kFollowPattern = -1; // track value meaning "use the rate of the part" (shown as "Part")

/** Steps per quarter note. Integers, so slot positions can be computed with a single division. */
inline constexpr std::array<int, kCount> kStepsPerBeat { 1, 2, 4, 8, 3, 6, 12 };
inline constexpr std::array<const char*, kCount> kLabels { "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T", "1/32T" };

constexpr bool isValid (int r) noexcept { return r >= 0 && r < kCount; }
constexpr bool isValidForTrack (int r) noexcept { return r == kFollowPattern || isValid (r); }
constexpr int stepsPerBeat (int r) noexcept { return kStepsPerBeat[static_cast<std::size_t> (isValid (r) ? r : kDefault)]; }
constexpr double stepPpq (int r) noexcept { return 1.0 / stepsPerBeat (r); }
} // namespace rate

/** The groove of one part: the seven values of the Groove panel plus the part's pattern rate (the Rate box of the top
    bar). Every part has its own, and the scheduler plays every note with the groove (and on the step grid) of the part it belongs to. */
namespace groove
{
struct Settings
{
    int swing = kDefaultSwing;
    int humanizeVelocity = kDefaultHumanizeVelocity;
    int humanizeTiming = kDefaultHumanizeTiming;
    int accentVelocity = kDefaultAccentVelocity;
    int beatEmphasis = kDefaultBeatEmphasis;
    int noteLength = notelen::kDefault; // % of a part, for the tracks that follow the part (notelen::kFollowGlobal)
    int flamTime = flam::kDefaultMs;
    int patternRate = rate::kDefault; // the rate of the tracks that follow the part (rate::kFollowPattern)

    bool operator== (const Settings& o) const noexcept
    {
        return swing == o.swing && humanizeVelocity == o.humanizeVelocity && humanizeTiming == o.humanizeTiming && accentVelocity == o.accentVelocity
            && beatEmphasis == o.beatEmphasis && noteLength == o.noteLength && flamTime == o.flamTime && patternRate == o.patternRate;
    }

    bool operator!= (const Settings& o) const noexcept { return ! (*this == o); }
};

constexpr bool isValid (const Settings& g) noexcept
{
    return isValidSwing (g.swing) && isValidHumanizeVelocity (g.humanizeVelocity) && isValidHumanizeTiming (g.humanizeTiming)
        && isValidAccentVelocity (g.accentVelocity) && isValidBeatEmphasis (g.beatEmphasis) && notelen::isValid (g.noteLength) && flam::isValidMs (g.flamTime)
        && rate::isValid (g.patternRate);
}
} // namespace groove

/** Playback direction of a track. */
namespace direction
{
inline constexpr int kForward = 0, kBackward = 1, kPingPong = 2, kRandom = 3;
inline constexpr int kCount = 4;

constexpr bool isValid (int d) noexcept { return d >= 0 && d < kCount; }
} // namespace direction

/** Rotation of a track is stored as 0..kMaxSteps-1 steps to the right (mod 64, which is a multiple of 16, 32 and 64,
    so the same value is right for every pattern length). */
inline constexpr int kMaxRotation = kMaxSteps - 1;

/** When a pattern change (A to D) takes effect while the transport runs. */
namespace patswitch
{
inline constexpr int kBar = 0;        // at the next bar line (the default)
inline constexpr int kPatternEnd = 1; // at the next multiple of the playing pattern's length
inline constexpr int kImmediate = 2;  // now, cutting the notes that still ring
inline constexpr int kCount = 3;
inline constexpr int kDefault = kBar;
inline constexpr std::array<const char*, kCount> kLabels { "Bar", "Part end", "Immediate" };

constexpr bool isValid (int m) noexcept { return m >= 0 && m < kCount; }
} // namespace patswitch

/** Longest name of a pattern (UTF-8 bytes). */
inline constexpr std::size_t kMaxPatternNameBytes = 24;

/** Rows: every row has a stable id (what the saved states and the presets name it by), a name and an icon. The rows of a new instance have the
    General MIDI note of their voice as id; a row with a role takes the id of that role's default row, so a preset finds "the kick" in any kit, and the
    rest take the first free id from kFirstFreeRowId. */
inline constexpr int kNoRowId = 0;
inline constexpr int kMaxRowId = 9999;
inline constexpr int kFirstFreeRowId = style::kFirstLayerRowId + 7; // 200-206 are the default ids of the seven layer roles
inline constexpr std::size_t kMaxRowNameBytes = 16;

constexpr bool isValidRowId (int id) noexcept { return id >= 1 && id <= kMaxRowId; }

/** What the audio thread needs from one cell, decoded from a single load. */
struct CellValue
{
    bool on;
    int velocity;
    int chance; // 0..100 %
    int repeat; // 1..4 notes per step
    bool accent = false; // output only: setCell() leaves the accent bit alone
    int condition = 0;   // output only: setCell() leaves the condition bits alone
    bool flam = false;   // output only: setCell() leaves the flam bit alone
    int offsetMs = 0;    // output only: the step's own time offset, -63..63 ms; setCell() leaves its bits alone
};

/** The step grids: kNumPatterns parts of kMaxRows x kMaxSteps cells, each with its own length, plus the per-track and global settings.

    Two slots matter: the SELECTED one (what the UI shows and edits, and what every accessor without "At" in its name reads and
    writes) and the PLAYING one (owned by the scheduler, which reads only the "...At (slot, ...)" accessors; it follows the selected
    slot at the configured boundary, SPEC-v2 §10.3). Cells, the pattern length and the groove with the pattern rate (D81) belong to the part;
    everything else (notes, mute, solo, the track's own rate, direction, rotation, track length, choke, level...) is shared by every part.

    Threading: the UI thread writes, the audio thread reads. Every cell is an independent
    std::atomic<uint32_t> (lock-free, no allocation), so reads never block. Relaxed ordering is enough:
    cells carry no data dependencies between them, and seeing a half-updated grid for one block
    while a state is being loaded is harmless. Writers are read-modify-write, so changing one value
    of a cell never loses another.

    Out-of-range indices are ignored on write and read as "off", so callers never need to guard. */
class Pattern
{
public:
    Pattern() noexcept
    {
        for (int slot = 0; slot < kNumPatterns; ++slot)
        {
            clearPattern (slot);
            numSteps[static_cast<std::size_t> (slot)].store (kDefaultSteps, std::memory_order_relaxed);
        }

        for (int v = 0; v < kMaxRows; ++v)
        {
            const bool inTable = v < kDefaultRows; // the rows past the table wait for their note until a row is created there
            notes[static_cast<std::size_t> (v)].store (inTable ? kVoices[static_cast<std::size_t> (v)].note : kUnassignedNote, std::memory_order_relaxed);
            trackRates[static_cast<std::size_t> (v)].store (rate::kFollowPattern, std::memory_order_relaxed);
            levels[static_cast<std::size_t> (v)].store (level::kDefault, std::memory_order_relaxed);
            chokes[static_cast<std::size_t> (v)].store (inTable ? kVoices[static_cast<std::size_t> (v)].choke : 0, std::memory_order_relaxed);
            roles[static_cast<std::size_t> (v)] = inTable ? static_cast<int> (style::roleOfRow (v)) : kNoRole;
            rowIds[static_cast<std::size_t> (v)].store (inTable ? kVoices[static_cast<std::size_t> (v)].note : kNoRowId, std::memory_order_relaxed);
            rowIcons[static_cast<std::size_t> (v)].store (static_cast<int> (inTable ? kVoices[static_cast<std::size_t> (v)].icon : IconId::tomLow), std::memory_order_relaxed);

            if (inTable)
                rowNames[static_cast<std::size_t> (v)] = kVoices[static_cast<std::size_t> (v)].label;
        }

        resetCcLanes();
    }

    bool get (int voice, int step) const noexcept
    {
        return inRange (voice, step) && (cells[indexOf (voice, step)].load (std::memory_order_relaxed) & cell::kOnBit) != 0;
    }

    /** Switches a step on or off; its velocity, chance and repeat are kept, so toggling a step back on restores it. */
    void set (int voice, int step, bool on) noexcept
    {
        if (! inRange (voice, step))
            return;

        auto& c = cells[indexOf (voice, step)];

        if (on)
            c.fetch_or (cell::kOnBit, std::memory_order_relaxed);
        else
            c.fetch_and (~cell::kOnBit, std::memory_order_relaxed);
    }

    /** Velocity of a step (also of an off one); the default for out-of-range indices. */
    int getVelocity (int voice, int step) const noexcept
    {
        if (! inRange (voice, step))
            return cell::kDefaultVelocity;

        return static_cast<int> ((cells[indexOf (voice, step)].load (std::memory_order_relaxed) & cell::kVelocityMask) >> cell::kVelocityShift);
    }

    /** Accepts 1..127. Returns false (and changes nothing) for any other value or index. */
    bool setVelocity (int voice, int step, int velocity) noexcept
    {
        if (! inRange (voice, step) || ! cell::isValidVelocity (velocity))
            return false;

        auto& c = cells[indexOf (voice, step)];
        auto old = c.load (std::memory_order_relaxed);

        while (! c.compare_exchange_weak (old, (old & ~cell::kVelocityMask) | (static_cast<std::uint32_t> (velocity) << cell::kVelocityShift),
                                          std::memory_order_relaxed))
        {
        }

        return true;
    }

    /** Chance (0..100 %) of a step, also of an off one; 100 for out-of-range indices. */
    int getChance (int voice, int step) const noexcept
    {
        if (! inRange (voice, step))
            return cell::kDefaultChance;

        return static_cast<int> ((cells[indexOf (voice, step)].load (std::memory_order_relaxed) & cell::kChanceMask) >> cell::kChanceShift);
    }

    /** Accepts 0..100. Returns false (and changes nothing) for any other value or index. */
    bool setChance (int voice, int step, int chance) noexcept
    {
        if (! inRange (voice, step) || ! cell::isValidChance (chance))
            return false;

        auto& c = cells[indexOf (voice, step)];
        auto old = c.load (std::memory_order_relaxed);

        while (! c.compare_exchange_weak (old, (old & ~cell::kChanceMask) | (static_cast<std::uint32_t> (chance) << cell::kChanceShift),
                                          std::memory_order_relaxed))
        {
        }

        return true;
    }

    /** Note Repeat of a step (also of an off one): how many equal parts the step is split into, 1..4; 1 for out-of-range indices. */
    int getRepeat (int voice, int step) const noexcept
    {
        if (! inRange (voice, step))
            return cell::kDefaultRepeat;

        return static_cast<int> ((cells[indexOf (voice, step)].load (std::memory_order_relaxed) & cell::kRepeatMask) >> cell::kRepeatShift);
    }

    /** Accepts 1..4. Returns false (and changes nothing) for any other value or index. */
    bool setRepeat (int voice, int step, int repeat) noexcept
    {
        if (! inRange (voice, step) || ! cell::isValidRepeat (repeat))
            return false;

        auto& c = cells[indexOf (voice, step)];
        auto old = c.load (std::memory_order_relaxed);

        while (! c.compare_exchange_weak (old, (old & ~cell::kRepeatMask) | (static_cast<std::uint32_t> (repeat) << cell::kRepeatShift),
                                          std::memory_order_relaxed))
        {
        }

        return true;
    }

    /** On flag, velocity, chance, repeat, accent, condition, flam and step offset from one atomic load of the selected pattern. */
    CellValue getCell (int voice, int step) const noexcept { return getCellAt (getSelectedPattern(), voice, step); }

    /** Flam of a step (also of an off one); false for out-of-range indices. */
    bool getFlam (int voice, int step) const noexcept
    {
        return inRange (voice, step) && (cells[indexOf (voice, step)].load (std::memory_order_relaxed) & cell::kFlamMask) != 0;
    }

    /** Sets or clears the flam bit only; every other bit of the cell is kept. */
    void setFlam (int voice, int step, bool on) noexcept
    {
        if (! inRange (voice, step))
            return;

        auto& c = cells[indexOf (voice, step)];

        if (on)
            c.fetch_or (cell::kFlamMask, std::memory_order_relaxed);
        else
            c.fetch_and (~cell::kFlamMask, std::memory_order_relaxed);
    }

    /** Time offset of a step in ms: -63..63, 0 by default; also of an off step; 0 for out-of-range indices. */
    int getStepOffsetAt (int slot, int voice, int step) const noexcept { return cell::offsetOf (getRawAt (slot, voice, step)); }

    int getStepOffset (int voice, int step) const noexcept { return getStepOffsetAt (getSelectedPattern(), voice, step); }

    /** Sets the offset of a step of `slot` and keeps every other bit of the cell (it also works on an off cell). Accepts -63..63; returns false
        (and changes nothing) for any other value, index or slot. */
    bool setStepOffsetAt (int slot, int voice, int step, int ms) noexcept
    {
        if (! isValidPatternSlot (slot) || ! inRange (voice, step) || ! nudge::isValidMs (ms))
            return false;

        auto& c = cells[indexAt (slot, voice, step)];
        auto old = c.load (std::memory_order_relaxed);

        while (! c.compare_exchange_weak (old, (old & ~cell::kOffsetMask) | cell::packOffset (ms), std::memory_order_relaxed))
        {
        }

        return true;
    }

    bool setStepOffset (int voice, int step, int ms) noexcept { return setStepOffsetAt (getSelectedPattern(), voice, step, ms); }

    /** Is the cell locked ? A locked cell is one the user made or edited by hand: the Drummer and Generate skip it. Message thread only. */
    bool getCellLockedAt (int slot, int voice, int step) const noexcept
    {
        return (getRawAt (slot, voice, step) & cell::kLockMask) != 0;
    }

    bool getCellLocked (int voice, int step) const noexcept { return getCellLockedAt (getSelectedPattern(), voice, step); }

    /** Sets or clears the lock bit of a cell in `slot` only; every other bit is kept. */
    void setCellLockedAt (int slot, int voice, int step, bool on) noexcept
    {
        if (! isValidPatternSlot (slot) || ! inRange (voice, step))
            return;

        auto& c = cells[indexAt (slot, voice, step)];

        if (on)
            c.fetch_or (cell::kLockMask, std::memory_order_relaxed);
        else
            c.fetch_and (~cell::kLockMask, std::memory_order_relaxed);
    }

    void setCellLocked (int voice, int step, bool on) noexcept { setCellLockedAt (getSelectedPattern(), voice, step, on); }

    /** Accent of a step (also of an off one); false for out-of-range indices. */
    bool getAccent (int voice, int step) const noexcept
    {
        return inRange (voice, step) && (cells[indexOf (voice, step)].load (std::memory_order_relaxed) & cell::kAccentMask) != 0;
    }

    /** Sets or clears the accent bit only; every other bit of the cell is kept. */
    void setAccent (int voice, int step, bool on) noexcept
    {
        if (! inRange (voice, step))
            return;

        auto& c = cells[indexOf (voice, step)];

        if (on)
            c.fetch_or (cell::kAccentMask, std::memory_order_relaxed);
        else
            c.fetch_and (~cell::kAccentMask, std::memory_order_relaxed);
    }

    /** Condition of a step (also of an off one): condition::kAlways for out-of-range indices. A stored code beyond the table reads as kAlways. */
    int getCondition (int voice, int step) const noexcept
    {
        return inRange (voice, step) ? sanitisedCondition (cells[indexOf (voice, step)].load (std::memory_order_relaxed)) : condition::kAlways;
    }

    /** Accepts 0..condition::kCount-1. Returns false (and changes nothing) for any other value or index. Every other bit is kept. */
    bool setCondition (int voice, int step, int c) noexcept
    {
        if (! inRange (voice, step) || ! condition::isValid (c))
            return false;

        auto& cellRef = cells[indexOf (voice, step)];
        auto old = cellRef.load (std::memory_order_relaxed);

        while (! cellRef.compare_exchange_weak (old, (old & ~cell::kConditionMask) | (static_cast<std::uint32_t> (c) << cell::kConditionShift),
                                                std::memory_order_relaxed))
        {
        }

        return true;
    }

    /** The whole cell as stored, reserved bits included (what undo snapshots). kDefault for out-of-range indices. */
    std::uint32_t getRaw (int voice, int step) const noexcept
    {
        return getRawAt (getSelectedPattern(), voice, step);
    }

    /** Stores a whole cell in one write (undo / redo). Out-of-range indices are ignored. The caller passes bits that came from getRaw. */
    void setRaw (int voice, int step, std::uint32_t bits) noexcept
    {
        setRawAt (getSelectedPattern(), voice, step, bits);
    }

    /** Sets on / velocity / chance / repeat of a cell in one atomic write, keeping every other bit (the reserved ones) as they are.
        Returns false (and changes nothing) if any value is out of range. Used by paste, clear and the range operations. */
    bool setCell (int voice, int step, const CellValue& v) noexcept
    {
        if (! inRange (voice, step) || ! cell::isValidVelocity (v.velocity) || ! cell::isValidChance (v.chance) || ! cell::isValidRepeat (v.repeat))
            return false;

        constexpr std::uint32_t mask = cell::kOnBit | cell::kVelocityMask | cell::kChanceMask | cell::kRepeatMask;
        auto& c = cells[indexOf (voice, step)];
        auto old = c.load (std::memory_order_relaxed);

        while (! c.compare_exchange_weak (old, (old & ~mask) | cell::pack (v.on, v.velocity, v.chance, v.repeat), std::memory_order_relaxed))
        {
        }

        return true;
    }

    /** Switches every cell of the selected pattern off and restores the default values. Does not change the length. */
    void clear() noexcept { clearPattern (getSelectedPattern()); }

    /** Length of the selected pattern. */
    int getNumSteps() const noexcept { return getNumStepsAt (getSelectedPattern()); }

    /** Accepts 16, 32 or 64. Returns false (and changes nothing) for any other value. Sets the selected pattern's length. */
    bool setNumSteps (int n) noexcept { return setNumStepsAt (getSelectedPattern(), n); }

    // --- Patterns A..D  --------------------------------------------------------------------
    // The explicit-slot accessors are what the scheduler (playing slot), the state and the presets use. Invalid slots read as
    // an empty default and are ignored on write.

    /** The pattern the UI shows and edits (0 = A). */
    int getSelectedPattern() const noexcept { return selected.load (std::memory_order_relaxed); }

    /** Accepts 0..kNumPatterns-1. Returns false (and changes nothing) otherwise. Does not move the playing slot: the scheduler follows it at the boundary. */
    bool setSelectedPattern (int slot) noexcept
    {
        if (! isValidPatternSlot (slot))
            return false;

        selected.store (slot, std::memory_order_relaxed);
        return true;
    }

    /** How many parts exist: slots 0..getNumParts()-1. The storage always holds kNumPatterns. A new instance starts with
        kDefaultParts. The UI and the MIDI part notes only reach existing parts; the model itself accepts any valid slot. */
    int getNumParts() const noexcept { return numParts.load (std::memory_order_relaxed); }

    bool setNumParts (int n) noexcept
    {
        if (n < 1 || n > kNumPatterns)
            return false;

        numParts.store (n, std::memory_order_relaxed);
        return true;
    }

    /** How many rows are active: rows 0..getNumRows()-1. The storage always holds kMaxRows, so the audio thread never allocates; it walks
        only the active rows. A new instance starts with kDefaultRows. The accessors take any row of the storage (0..kMaxRows-1), active or not:
        a row past getNumRows() keeps its values but nothing plays it, and it does not count for solo, the grid width or "has steps". */
    int getNumRows() const noexcept { return numRows.load (std::memory_order_relaxed); }

    bool setNumRows (int n) noexcept
    {
        if (n < 1 || n > kMaxRows)
            return false;

        numRows.store (n, std::memory_order_relaxed);
        return true;
    }

    /** The whole cell as stored in pattern `slot`; cell::kDefault for invalid indices. */
    std::uint32_t getRawAt (int slot, int voice, int step) const noexcept
    {
        return inRange (voice, step) && isValidPatternSlot (slot) ? cells[indexAt (slot, voice, step)].load (std::memory_order_relaxed) : cell::kDefault;
    }

    void setRawAt (int slot, int voice, int step, std::uint32_t bits) noexcept
    {
        if (inRange (voice, step) && isValidPatternSlot (slot))
            cells[indexAt (slot, voice, step)].store (bits, std::memory_order_relaxed);
    }

    /** One load of pattern `slot`'s cell, decoded: what the scheduler reads. */
    CellValue getCellAt (int slot, int voice, int step) const noexcept
    {
        return decode (getRawAt (slot, voice, step));
    }

    int getNumStepsAt (int slot) const noexcept
    {
        return isValidPatternSlot (slot) ? numSteps[static_cast<std::size_t> (slot)].load (std::memory_order_relaxed) : kDefaultSteps;
    }

    bool setNumStepsAt (int slot, int n) noexcept
    {
        if (! isValidPatternSlot (slot) || ! isValidNumSteps (n))
            return false;

        numSteps[static_cast<std::size_t> (slot)].store (n, std::memory_order_relaxed);
        return true;
    }

    /** The length the track loops over in pattern `slot`: its own, or that pattern's when it follows. */
    int getEffectiveLengthAt (int slot, int voice) const noexcept
    {
        const int n = getTrackLength (voice);
        return n == tracklen::kFollowPattern ? getNumStepsAt (slot) : n;
    }

    /** Every cell of pattern `slot` off with the default values; its length is kept. */
    void clearPattern (int slot) noexcept
    {
        if (! isValidPatternSlot (slot))
            return;

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                cells[indexAt (slot, v, s)].store (cell::kDefault, std::memory_order_relaxed);
    }

    /** Copies the cells and the length of `from` over `to`. Both names stay. A no-op for equal or invalid slots. */
    void copyPattern (int from, int to) noexcept
    {
        if (from == to || ! isValidPatternSlot (from) || ! isValidPatternSlot (to))
            return;

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                setRawAt (to, v, s, getRawAt (from, v, s));

        setNumStepsAt (to, getNumStepsAt (from));
    }

    /** True when any step of an active row of pattern `slot` is on (what the UI marks with a dot on the pattern's button). */
    bool hasSteps (int slot) const noexcept
    {
        if (! isValidPatternSlot (slot))
            return false;

        for (int v = 0, n = getNumRows(); v < n; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                if ((cells[indexAt (slot, v, s)].load (std::memory_order_relaxed) & cell::kOnBit) != 0)
                    return true;

        return false;
    }

    /** Name of a pattern (UTF-8, empty = unnamed). Message thread only: it allocates and the audio thread never reads it. */
    const std::string& getPatternName (int slot) const noexcept
    {
        static const std::string empty;
        return isValidPatternSlot (slot) ? names[static_cast<std::size_t> (slot)] : empty;
    }

    /** Stores the name cut to kMaxPatternNameBytes at a character boundary, and without control characters. Message thread only. */
    void setPatternName (int slot, std::string name)
    {
        if (! isValidPatternSlot (slot))
            return;

        name.erase (std::remove_if (name.begin(), name.end(), [] (char c) { return static_cast<unsigned char> (c) < 0x20 || c == 0x7f; }), name.end());

        if (name.size() > kMaxPatternNameBytes)
        {
            std::size_t cut = kMaxPatternNameBytes;

            while (cut > 0 && (static_cast<unsigned char> (name[cut]) & 0xc0) == 0x80) // do not split a UTF-8 sequence
                --cut;

            name.resize (cut);
        }

        names[static_cast<std::size_t> (slot)] = std::move (name);
    }

    int getSwitchMode() const noexcept { return switchMode.load (std::memory_order_relaxed); }
    bool setSwitchMode (int mode) noexcept { return patswitch::isValid (mode) && (switchMode.store (mode, std::memory_order_relaxed), true); }

    /** Song mode: at the end of a part the next one is selected (after the last, the first). Global, saved in the state; the
        audio thread reads it. Off (Loop) by default. */
    bool getSongMode() const noexcept { return songMode.load (std::memory_order_relaxed); }
    void setSongMode (bool on) noexcept { songMode.store (on, std::memory_order_relaxed); }

    /** Send to Casal: whether this instance writes its part changes to the Link mailbox that the Casal instances follow. On by
        default; off silences every Casal at once and Trado's own Song mode keeps going. Global, saved in the state. Any thread. */
    bool getSendToCasal() const noexcept { return sendToCasal.load (std::memory_order_relaxed); }
    void setSendToCasal (bool on) noexcept { sendToCasal.store (on, std::memory_order_relaxed); }

    /** The bars part `slot` lasts in Song mode, 1..64; 0 = its natural length (its steps at its pattern rate). Any thread. */
    int getPartBarsAt (int slot) const noexcept
    {
        return isValidPatternSlot (slot) ? partBars[static_cast<std::size_t> (slot)].load (std::memory_order_relaxed) : 0;
    }

    /** Accepts 0 (natural) or 1..64; returns false (and changes nothing) otherwise. */
    bool setPartBarsAt (int slot, int bars) noexcept
    {
        if (! isValidPatternSlot (slot) || bars < 0 || bars > kMaxPartBars)
            return false;

        partBars[static_cast<std::size_t> (slot)].store (bars, std::memory_order_relaxed);
        return true;
    }

    static constexpr int kMaxPartBars = 64;

    /** The MIDI note a voice (row) plays. Starts as the GM note from the voice table; the user can reassign it. */
    int getNote (int voice) const noexcept
    {
        return voiceInRange (voice) ? notes[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : -1;
    }

    /** Accepts 0..127. Returns false (and changes nothing) for any other value. */
    bool setNote (int voice, int note) noexcept
    {
        if (! voiceInRange (voice) || note < 0 || note > 127)
            return false;

        notes[static_cast<std::size_t> (voice)].store (note, std::memory_order_relaxed);
        return true;
    }

    bool getMute (int voice) const noexcept { return voiceInRange (voice) && mutes[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed); }
    bool getSolo (int voice) const noexcept { return voiceInRange (voice) && solos[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed); }

    void setMute (int voice, bool on) noexcept { if (voiceInRange (voice)) mutes[static_cast<std::size_t> (voice)].store (on, std::memory_order_relaxed); }
    void setSolo (int voice, bool on) noexcept { if (voiceInRange (voice)) solos[static_cast<std::size_t> (voice)].store (on, std::memory_order_relaxed); }

    bool anySolo() const noexcept
    {
        for (int v = 0, n = getNumRows(); v < n; ++v)
            if (getSolo (v))
                return true;

        return false;
    }

    /** With any solo active only soloed voices sound; otherwise every voice that is not muted does.
        Pass anySolo() so a block computes it once. */
    bool isAudible (int voice, bool anySoloActive) const noexcept
    {
        return anySoloActive ? getSolo (voice) : ! getMute (voice);
    }

    // --- Row id, name and icon  ---------------------------------------------------------------------------------
    // Message thread only: the audio thread plays notes and never asks what a row is.

    /** The stable id of the row, or kNoRowId for a reserved row nobody has created yet. */
    int getRowId (int row) const noexcept { return voiceInRange (row) ? rowIds[static_cast<std::size_t> (row)].load (std::memory_order_relaxed) : kNoRowId; }

    /** kNoRowId or 1..kMaxRowId, and not the id of another row. Returns false (and changes nothing) otherwise. */
    bool setRowId (int row, int id) noexcept
    {
        if (! voiceInRange (row) || (id != kNoRowId && ! isValidRowId (id)))
            return false;

        for (int r = 0; r < kMaxRows; ++r)
            if (r != row && id != kNoRowId && getRowId (r) == id)
                return false;

        rowIds[static_cast<std::size_t> (row)].store (id, std::memory_order_relaxed);
        return true;
    }

    /** The active row with this id, or -1. */
    int findRowById (int id) const noexcept
    {
        for (int row = 0, n = getNumRows(); row < n; ++row)
            if (id != kNoRowId && getRowId (row) == id)
                return row;

        return -1;
    }

    /** The first id from kFirstFreeRowId that no row of the storage has. */
    int freeRowId() const noexcept
    {
        for (int id = kFirstFreeRowId; id <= kMaxRowId; ++id)
        {
            bool used = false;

            for (int row = 0; row < kMaxRows && ! used; ++row)
                used = getRowId (row) == id;

            if (! used)
                return id;
        }

        return kNoRowId;
    }

    /** The name of the row as stored (empty = none: the UI says "Row n"). */
    const std::string& getRowName (int row) const noexcept
    {
        static const std::string empty;
        return voiceInRange (row) ? rowNames[static_cast<std::size_t> (row)] : empty;
    }

    /** Stores the name without control characters, cut to kMaxRowNameBytes at a character boundary. */
    void setRowName (int row, std::string name)
    {
        if (! voiceInRange (row))
            return;

        name.erase (std::remove_if (name.begin(), name.end(), [] (char c) { return static_cast<unsigned char> (c) < 0x20 || c == 0x7f; }), name.end());

        if (name.size() > kMaxRowNameBytes)
        {
            std::size_t cut = kMaxRowNameBytes;

            while (cut > 0 && (static_cast<unsigned char> (name[cut]) & 0xc0) == 0x80)
                --cut;

            name.resize (cut);
        }

        rowNames[static_cast<std::size_t> (row)] = std::move (name);
    }

    /** The label the UI shows for a row: its name, or "Row n". */
    std::string getRowLabel (int row) const
    {
        const auto& name = getRowName (row);
        return name.empty() ? "Row " + std::to_string (row + 1) : name;
    }

    IconId getRowIcon (int row) const noexcept
    {
        return voiceInRange (row) ? static_cast<IconId> (rowIcons[static_cast<std::size_t> (row)].load (std::memory_order_relaxed)) : IconId::tomLow;
    }

    bool setRowIcon (int row, IconId icon) noexcept
    {
        if (! voiceInRange (row) || ! isRowIcon (icon))
            return false;

        rowIcons[static_cast<std::size_t> (row)].store (static_cast<int> (icon), std::memory_order_relaxed);
        return true;
    }

    // --- Roles  -----------------------------------------------------------------------------------------------
    // A row may carry roles of the Drummer (style::Role; several since D122, the first one is the main one) and the Drummer writes only the rows that do;
    // a role is on one row at most. Read and written by the message thread only (the audio thread plays notes and never asks what a row is).

    static constexpr int kNoRole = style::RoleList::kNone;

    /** The main role (index of style::Role) of the row, or kNoRole. */
    int getRole (int row) const noexcept { return getRoles (row).primary(); }

    /** Every role the row carries, the main one first (empty for none or an invalid row). */
    const style::RoleList& getRoles (int row) const noexcept
    {
        static constexpr style::RoleList none {};
        return voiceInRange (row) ? roles[static_cast<std::size_t> (row)] : none;
    }

    /** Leaves the row with this role only: kNoRole or 0..style::kNumRoles-1. The role leaves the row that had it. Returns false (and changes nothing) for
        any other value or row. */
    bool setRole (int row, int role) noexcept
    {
        if (role != kNoRole && (role < 0 || role >= style::kNumRoles))
            return false;

        return setRoles (row, role);
    }

    /** Leaves the row with these roles, which leave the rows that had them (a row that loses its main role keeps the others). False for an invalid row. */
    bool setRoles (int row, const style::RoleList& list) noexcept
    {
        if (! voiceInRange (row))
            return false;

        const auto copy = list; // it may be the list of a row this clears

        for (auto& r : roles)
            for (const int role : copy)
                r.remove (role);

        roles[static_cast<std::size_t> (row)] = copy;
        return true;
    }

    /** The choke group a row starts in: that of the row of its main role in a new instance (CH and OH share group 1), or none. */
    int getDefaultChoke (int row) const noexcept
    {
        const int role = getRole (row);
        return role == kNoRole ? 0 : style::roleDefaults (role).choke;
    }

    /** The active row that carries `role` (as its main one or not), or -1. */
    int getRowOfRole (int role) const noexcept
    {
        for (int row = 0, n = getNumRows(); row < n; ++row)
            if (getRoles (row).contains (role))
                return row;

        return -1;
    }

    int getRowOfRole (style::Role role) const noexcept { return getRowOfRole (static_cast<int> (role)); }

    /** Bit r = the active row r carries a role: the rows the Drummer plays. */
    std::uint32_t getRoleRows() const noexcept
    {
        std::uint32_t mask = 0;

        for (int row = 0, n = getNumRows(); row < n; ++row)
            if (getRole (row) != kNoRole)
                mask |= 1u << row;

        return mask;
    }

    // --- Rate, direction, rotation and visibility  ---------------------------------------------
    // Plain atomics written by the UI and read by the audio thread, like mute and solo. Out-of-range values are
    // rejected (the setters return false and change nothing).
    // The pattern rate is per part, stored with the part's groove: the accessors without "At" read and write the SELECTED part
    // (the Rate box of the top bar); the scheduler reads "...At (slot)" by the part of every step.

    int getPatternRateAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::patternRate, rate::kDefault); }
    bool setPatternRateAt (int slot, int r) noexcept { return rate::isValid (r) && grooveStore (slot, &PartGroove::patternRate, r); }

    int getPatternRate() const noexcept { return getPatternRateAt (getSelectedPattern()); }
    bool setPatternRate (int r) noexcept { return setPatternRateAt (getSelectedPattern(), r); }

    /** The track's own rate, or rate::kFollowPattern (the default). */
    int getTrackRate (int voice) const noexcept
    {
        return voiceInRange (voice) ? trackRates[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : rate::kFollowPattern;
    }

    bool setTrackRate (int voice, int r) noexcept
    {
        if (! voiceInRange (voice) || ! rate::isValidForTrack (r))
            return false;

        trackRates[static_cast<std::size_t> (voice)].store (r, std::memory_order_relaxed);
        return true;
    }

    /** The rate the track really plays at in part `slot` (its own, the same in every part, or that part's when it follows). */
    int getEffectiveRateAt (int slot, int voice) const noexcept
    {
        const int r = getTrackRate (voice);
        return r == rate::kFollowPattern ? getPatternRateAt (slot) : r;
    }

    /** The same in the selected part. */
    int getEffectiveRate (int voice) const noexcept { return getEffectiveRateAt (getSelectedPattern(), voice); }

    int getDirection (int voice) const noexcept
    {
        return voiceInRange (voice) ? directions[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : direction::kForward;
    }

    bool setDirection (int voice, int d) noexcept
    {
        if (! voiceInRange (voice) || ! direction::isValid (d))
            return false;

        directions[static_cast<std::size_t> (voice)].store (d, std::memory_order_relaxed);
        return true;
    }

    /** The track's own length in steps (1..64), or tracklen::kFollowPattern (0, the default). */
    int getTrackLength (int voice) const noexcept
    {
        return voiceInRange (voice) ? trackLengths[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : tracklen::kFollowPattern;
    }

    bool setTrackLength (int voice, int n) noexcept
    {
        if (! voiceInRange (voice) || ! tracklen::isValidForTrack (n))
            return false;

        trackLengths[static_cast<std::size_t> (voice)].store (n, std::memory_order_relaxed);
        return true;
    }

    /** The length the track really loops over: its own, or the pattern's when it follows. Always 1..64. */
    int getEffectiveLength (int voice) const noexcept
    {
        const int n = getTrackLength (voice);
        return n == tracklen::kFollowPattern ? getNumSteps() : n;
    }

    /** Columns the UI has to offer: the pattern length or the longest track, whichever is larger, rounded up to whole pages of 16. */
    int getGridSteps() const noexcept
    {
        int longest = getNumSteps();

        for (int v = 0, n = getNumRows(); v < n; ++v)
            longest = std::max (longest, getEffectiveLength (v));

        return (longest + tracklen::kStepsPerPage - 1) / tracklen::kStepsPerPage * tracklen::kStepsPerPage;
    }

    /** Columns the CC page has to offer: the selected part length or the longest CC lane, rounded up to whole pages of 16. */
    int getCcGridSteps() const noexcept
    {
        const int slot = getSelectedPattern();
        int longest = getNumStepsAt (slot);

        for (int lane = 0; lane < cc::kNumLanes; ++lane)
            longest = std::max (longest, getEffectiveCcLengthAt (slot, lane));

        return (longest + tracklen::kStepsPerPage - 1) / tracklen::kStepsPerPage * tracklen::kStepsPerPage;
    }

    /** Steps the track's data is shifted to the right, 0..63. */
    int getRotation (int voice) const noexcept
    {
        return voiceInRange (voice) ? rotations[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : 0;
    }

    bool setRotation (int voice, int r) noexcept
    {
        if (! voiceInRange (voice) || r < 0 || r > kMaxRotation)
            return false;

        rotations[static_cast<std::size_t> (voice)].store (r, std::memory_order_relaxed);
        return true;
    }

    /** Shifts the track by `delta` steps (negative = left), wrapping modulo 64, or modulo the track's own length when it has one
        (so a track of 5 steps goes round after 5 presses, not 64). Message thread only (read-modify-write). */
    void rotate (int voice, int delta) noexcept
    {
        if (! voiceInRange (voice))
            return;

        const int own = getTrackLength (voice);
        const int m = own == tracklen::kFollowPattern ? kMaxSteps : own;
        setRotation (voice, (((getRotation (voice) % m) + delta) % m + m) % m);
    }

    /** View only: a hidden track keeps sounding. */
    bool getHidden (int voice) const noexcept { return voiceInRange (voice) && hidden[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed); }
    void setHidden (int voice, bool on) noexcept { if (voiceInRange (voice)) hidden[static_cast<std::size_t> (voice)].store (on, std::memory_order_relaxed); }

    // --- Groove (SPEC-v2 §10.1, F8; per part since D81 / E31.8) ----------------------------------------------------------
    // Every part has its own seven values and its pattern rate (groove::Settings; the rate's accessors are with the track rates). The accessors without "At" read and write the SELECTED part, which is what
    // the Groove panel edits; the scheduler reads the "...At (slot)" ones, by the part of every note. Out-of-range slots read the defaults
    // and ignore writes. Each setter accepts its own range and returns false (changing nothing) for any other value or slot.

    int getSwingAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::swing, groove::kDefaultSwing); }
    int getHumanizeVelocityAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::humanizeVelocity, groove::kDefaultHumanizeVelocity); }
    int getHumanizeTimingAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::humanizeTiming, groove::kDefaultHumanizeTiming); }
    int getAccentVelocityAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::accentVelocity, groove::kDefaultAccentVelocity); }
    int getBeatEmphasisAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::beatEmphasis, groove::kDefaultBeatEmphasis); }
    int getNoteLengthAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::noteLength, notelen::kDefault); }
    int getFlamTimeAt (int slot) const noexcept { return grooveLoad (slot, &PartGroove::flamTime, flam::kDefaultMs); }

    bool setSwingAt (int slot, int v) noexcept { return groove::isValidSwing (v) && grooveStore (slot, &PartGroove::swing, v); }
    bool setHumanizeVelocityAt (int slot, int v) noexcept { return groove::isValidHumanizeVelocity (v) && grooveStore (slot, &PartGroove::humanizeVelocity, v); }
    bool setHumanizeTimingAt (int slot, int v) noexcept { return groove::isValidHumanizeTiming (v) && grooveStore (slot, &PartGroove::humanizeTiming, v); }
    bool setAccentVelocityAt (int slot, int v) noexcept { return groove::isValidAccentVelocity (v) && grooveStore (slot, &PartGroove::accentVelocity, v); }
    bool setBeatEmphasisAt (int slot, int v) noexcept { return groove::isValidBeatEmphasis (v) && grooveStore (slot, &PartGroove::beatEmphasis, v); }
    bool setNoteLengthAt (int slot, int v) noexcept { return notelen::isValid (v) && grooveStore (slot, &PartGroove::noteLength, v); }
    bool setFlamTimeAt (int slot, int ms) noexcept { return flam::isValidMs (ms) && grooveStore (slot, &PartGroove::flamTime, ms); }

    int getSwing() const noexcept { return getSwingAt (getSelectedPattern()); }
    int getHumanizeVelocity() const noexcept { return getHumanizeVelocityAt (getSelectedPattern()); }
    int getHumanizeTiming() const noexcept { return getHumanizeTimingAt (getSelectedPattern()); }
    int getAccentVelocity() const noexcept { return getAccentVelocityAt (getSelectedPattern()); }
    int getBeatEmphasis() const noexcept { return getBeatEmphasisAt (getSelectedPattern()); }

    bool setSwing (int v) noexcept { return setSwingAt (getSelectedPattern(), v); }
    bool setHumanizeVelocity (int v) noexcept { return setHumanizeVelocityAt (getSelectedPattern(), v); }
    bool setHumanizeTiming (int v) noexcept { return setHumanizeTimingAt (getSelectedPattern(), v); }
    bool setAccentVelocity (int v) noexcept { return setAccentVelocityAt (getSelectedPattern(), v); }
    bool setBeatEmphasis (int v) noexcept { return setBeatEmphasisAt (getSelectedPattern(), v); }

    /** The seven values and the pattern rate of part `slot` (the defaults for an invalid slot). */
    groove::Settings getGrooveAt (int slot) const noexcept
    {
        return { getSwingAt (slot), getHumanizeVelocityAt (slot), getHumanizeTimingAt (slot), getAccentVelocityAt (slot),
                 getBeatEmphasisAt (slot), getNoteLengthAt (slot), getFlamTimeAt (slot), getPatternRateAt (slot) };
    }

    groove::Settings getGroove() const noexcept { return getGrooveAt (getSelectedPattern()); }

    /** Writes all the values of part `slot` (the seven and the pattern rate); false (and nothing written) when the slot or any value is invalid. */
    bool setGrooveAt (int slot, const groove::Settings& g) noexcept
    {
        if (! isValidPatternSlot (slot) || ! groove::isValid (g))
            return false;

        setSwingAt (slot, g.swing);
        setHumanizeVelocityAt (slot, g.humanizeVelocity);
        setHumanizeTimingAt (slot, g.humanizeTiming);
        setAccentVelocityAt (slot, g.accentVelocity);
        setBeatEmphasisAt (slot, g.beatEmphasis);
        setNoteLengthAt (slot, g.noteLength);
        setFlamTimeAt (slot, g.flamTime);
        setPatternRateAt (slot, g.patternRate);
        return true;
    }

    bool setGroove (const groove::Settings& g) noexcept { return setGrooveAt (getSelectedPattern(), g); }

    /** The track's own swing (50..75 %), or groove::kFollowGlobalSwing (0, Auto: the default). E22.4. */
    int getTrackSwing (int voice) const noexcept
    {
        return voiceInRange (voice) ? trackSwings[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : groove::kFollowGlobalSwing;
    }

    bool setTrackSwing (int voice, int v) noexcept
    {
        if (! voiceInRange (voice) || ! groove::isValidTrackSwing (v))
            return false;

        trackSwings[static_cast<std::size_t> (voice)].store (v, std::memory_order_relaxed);
        return true;
    }

    /** The track's own MIDI channel: 0 = follow the instance's output channel (setMidiChannel), 1..16 = its own; the same in every part. */
    int getTrackChannel (int voice) const noexcept
    {
        return voiceInRange (voice) ? trackChannels[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : trkchan::kFollow;
    }

    bool setTrackChannel (int voice, int ch) noexcept
    {
        if (! voiceInRange (voice) || ! trkchan::isValid (ch))
            return false;

        trackChannels[static_cast<std::size_t> (voice)].store (ch, std::memory_order_relaxed);
        return true;
    }

    /** The channel the track's notes go out on: its own, or the instance's output channel. Always 1..16. */
    int getVoiceChannel (int voice) const noexcept
    {
        const int own = getTrackChannel (voice);
        return own != trkchan::kFollow ? own : getMidiChannel();
    }

    /** The track's own time offset in ms: -63..63, 0 by default, the same in every part. A note plays at its step's offset plus this one. */
    int getTrackOffset (int voice) const noexcept
    {
        return voiceInRange (voice) ? trackOffsets[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : nudge::kDefaultMs;
    }

    /** Accepts -63..63. Returns false (and changes nothing) for any other value or row. */
    bool setTrackOffset (int voice, int ms) noexcept
    {
        if (! voiceInRange (voice) || ! nudge::isValidMs (ms))
            return false;

        trackOffsets[static_cast<std::size_t> (voice)].store (ms, std::memory_order_relaxed);
        return true;
    }

    /** The swing the track really plays in part `slot` (its own, or that part's in Auto). */
    int getEffectiveSwingAt (int slot, int voice) const noexcept
    {
        const int v = getTrackSwing (voice);
        return v == groove::kFollowGlobalSwing ? getSwingAt (slot) : v;
    }

    /** The same in the selected part. */
    int getEffectiveSwing (int voice) const noexcept { return getEffectiveSwingAt (getSelectedPattern(), voice); }

    // --- Track lock  --------------------------------------------------------------------

    /** A locked track is skipped by the generators (euclidean, randomise, variation). Hand edits are never blocked. Saved in the state. */
    bool getLocked (int voice) const noexcept { return voiceInRange (voice) && locks[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed); }
    void setLocked (int voice, bool on) noexcept { if (voiceInRange (voice)) locks[static_cast<std::size_t> (voice)].store (on, std::memory_order_relaxed); }

    /** Choke group of a track: 0 = none, 1..kMaxChokeGroup. Defaults come from the voice table (CH and OH in group 1). */
    int getChoke (int voice) const noexcept { return voiceInRange (voice) ? chokes[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : 0; }

    bool setChoke (int voice, int group) noexcept
    {
        if (! voiceInRange (voice) || ! isValidChokeGroup (group))
            return false;

        chokes[static_cast<std::size_t> (voice)].store (group, std::memory_order_relaxed);
        return true;
    }

    /** Note length of the selected part in % of a part of a step (10..100, default 50); per part (getNoteLengthAt), see the groove. */
    int getNoteLength() const noexcept { return getNoteLengthAt (getSelectedPattern()); }
    bool setNoteLength (int v) noexcept { return setNoteLengthAt (getSelectedPattern(), v); }

    /** The track's own note length, or notelen::kFollowGlobal (0, the default). */
    int getTrackNoteLength (int voice) const noexcept
    {
        return voiceInRange (voice) ? trackNoteLengths[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : notelen::kFollowGlobal;
    }

    bool setTrackNoteLength (int voice, int v) noexcept
    {
        if (! voiceInRange (voice) || ! notelen::isValidForTrack (v))
            return false;

        trackNoteLengths[static_cast<std::size_t> (voice)].store (v, std::memory_order_relaxed);
        return true;
    }

    /** The note length the track really uses in part `slot` (its own, or that part's when it follows). */
    int getEffectiveNoteLengthAt (int slot, int voice) const noexcept
    {
        const int v = getTrackNoteLength (voice);
        return v == notelen::kFollowGlobal ? getNoteLengthAt (slot) : v;
    }

    /** The same in the selected part. */
    int getEffectiveNoteLength (int voice) const noexcept { return getEffectiveNoteLengthAt (getSelectedPattern(), voice); }

    /** Track level in % of the velocity: 0..150, default 100. */
    int getLevel (int voice) const noexcept { return voiceInRange (voice) ? levels[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : level::kDefault; }

    bool setLevel (int voice, int percent) noexcept
    {
        if (! voiceInRange (voice) || ! level::isValid (percent))
            return false;

        levels[static_cast<std::size_t> (voice)].store (percent, std::memory_order_relaxed);
        return true;
    }

    /** Flam time of the selected part in ms: 5..50, default 20; per part (getFlamTimeAt), see the groove. */
    int getFlamTime() const noexcept { return getFlamTimeAt (getSelectedPattern()); }
    bool setFlamTime (int ms) noexcept { return setFlamTimeAt (getSelectedPattern(), ms); }

    // --- Host sync; saved in the state ----------------------------------------------------------------------------

    /** On: the sequencer plays while the host plays. Off: it stays silent on the host's Play (test notes and pads still sound). */
    bool getHostSync() const noexcept { return hostSync.load (std::memory_order_relaxed); }
    void setHostSync (bool on) noexcept { hostSync.store (on, std::memory_order_relaxed); }

    // --- Generate density; saved in the state (v15) -------------------------------------------------------

    int getGenerateDensity() const noexcept { return generateDensity.load (std::memory_order_relaxed); }
    bool setGenerateDensity (int v) noexcept { return gendensity::isValid (v) && (generateDensity.store (v, std::memory_order_relaxed), true); }

    // --- Drummer Pad XY atomics: audio-thread host automation writes here; message-thread DrummerService reads ---

    float getPadX() const noexcept { return padX.load (std::memory_order_relaxed); }
    float getPadY() const noexcept { return padY.load (std::memory_order_relaxed); }

    void setPadX (float v) noexcept
    {
        padX.store (clampUnitFloat (v), std::memory_order_relaxed);
        padGeneration.fetch_add (1, std::memory_order_release);
    }

    void setPadY (float v) noexcept
    {
        padY.store (clampUnitFloat (v), std::memory_order_relaxed);
        padGeneration.fetch_add (1, std::memory_order_release);
    }

    /** Updates Pad XY atomics from the message thread (state load, part switch, recipe change) without triggering automation rewrite. */
    void syncPadAtomics (double x, double y) noexcept
    {
        padX.store (clampUnitFloat (static_cast<float> (x)), std::memory_order_relaxed);
        padY.store (clampUnitFloat (static_cast<float> (y)), std::memory_order_relaxed);
    }

    unsigned getPadGeneration() const noexcept { return padGeneration.load (std::memory_order_acquire); }

    // --- CC automation lanes: up to 4 global lanes with per-part 0..127 step values ------------------------

    bool getCcEnabled (int lane) const noexcept
    {
        return cc::isValidLane (lane) && ccLanes[static_cast<std::size_t> (lane)].enabled.load (std::memory_order_relaxed);
    }

    void setCcEnabled (int lane, bool on) noexcept
    {
        if (cc::isValidLane (lane))
            ccLanes[static_cast<std::size_t> (lane)].enabled.store (on, std::memory_order_relaxed);
    }

    int getCcNumber (int lane) const noexcept
    {
        return cc::isValidLane (lane) ? ccLanes[static_cast<std::size_t> (lane)].ccNumber.load (std::memory_order_relaxed) : 1;
    }

    bool setCcNumber (int lane, int number) noexcept
    {
        if (! cc::isValidLane (lane) || ! cc::isValidNumber (number))
            return false;

        ccLanes[static_cast<std::size_t> (lane)].ccNumber.store (number, std::memory_order_relaxed);
        return true;
    }

    /** 0 = follow global MIDI channel, 1..16 = own channel. */
    int getCcChannel (int lane) const noexcept
    {
        return cc::isValidLane (lane) ? ccLanes[static_cast<std::size_t> (lane)].channel.load (std::memory_order_relaxed) : cc::kFollowGlobalChannel;
    }

    bool setCcChannel (int lane, int ch) noexcept
    {
        if (! cc::isValidLane (lane) || ! cc::isValidChannel (ch))
            return false;

        ccLanes[static_cast<std::size_t> (lane)].channel.store (ch, std::memory_order_relaxed);
        return true;
    }

    /** Always 1..16: the lane's own channel, or the global output channel when 0. */
    int getEffectiveCcChannel (int lane) const noexcept
    {
        const int own = getCcChannel (lane);
        return own != cc::kFollowGlobalChannel ? own : getMidiChannel();
    }

    cc::Mode getCcMode (int lane) const noexcept
    {
        return cc::isValidLane (lane)
                   ? static_cast<cc::Mode> (ccLanes[static_cast<std::size_t> (lane)].mode.load (std::memory_order_relaxed))
                   : cc::Mode::latch;
    }

    bool setCcMode (int lane, cc::Mode m) noexcept
    {
        if (! cc::isValidLane (lane) || ! cc::isValidMode (static_cast<int> (m)))
            return false;

        ccLanes[static_cast<std::size_t> (lane)].mode.store (static_cast<int> (m), std::memory_order_relaxed);
        return true;
    }

    /** 0 = follow part length, 1..64 = independent length for this CC lane. */
    int getCcLength (int lane) const noexcept
    {
        return cc::isValidLane (lane) ? ccLanes[static_cast<std::size_t> (lane)].length.load (std::memory_order_relaxed) : cc::kFollowPartLength;
    }

    bool setCcLength (int lane, int n) noexcept
    {
        if (! cc::isValidLane (lane) || ! cc::isValidLength (n))
            return false;

        ccLanes[static_cast<std::size_t> (lane)].length.store (n, std::memory_order_relaxed);
        return true;
    }

    /** Effective loop length in steps for lane `lane` in part `slot` (1..64). */
    int getEffectiveCcLengthAt (int slot, int lane) const noexcept
    {
        const int own = getCcLength (lane);
        return own == cc::kFollowPartLength ? getNumStepsAt (slot) : own;
    }

    cc::LaneConfig getCcLaneConfig (int lane) const noexcept
    {
        if (! cc::isValidLane (lane))
            return {};

        return { getCcEnabled (lane), getCcNumber (lane), getCcChannel (lane), getCcMode (lane), getCcLength (lane) };
    }

    bool setCcLaneConfig (int lane, const cc::LaneConfig& cfg) noexcept
    {
        if (! cc::isValidLane (lane) || ! cc::isValidConfig (cfg))
            return false;

        setCcEnabled (lane, cfg.enabled);
        setCcNumber (lane, cfg.ccNumber);
        setCcChannel (lane, cfg.channel);
        setCcMode (lane, cfg.mode);
        setCcLength (lane, cfg.length);
        return true;
    }

    int getCcValueAt (int slot, int lane, int step) const noexcept
    {
        if (! isValidPatternSlot (slot) || ! cc::isValidLane (lane) || step < 0 || step >= kMaxSteps)
            return cc::kDefaultValue;

        return static_cast<int> (ccValues[ccIndexAt (slot, lane, step)].load (std::memory_order_relaxed));
    }

    bool setCcValueAt (int slot, int lane, int step, int value) noexcept
    {
        if (! isValidPatternSlot (slot) || ! cc::isValidLane (lane) || step < 0 || step >= kMaxSteps || ! cc::isValidValue (value))
            return false;

        ccValues[ccIndexAt (slot, lane, step)].store (static_cast<std::uint8_t> (value), std::memory_order_relaxed);
        return true;
    }

    int getCcValue (int lane, int step) const noexcept { return getCcValueAt (getSelectedPattern(), lane, step); }
    bool setCcValue (int lane, int step, int value) noexcept { return setCcValueAt (getSelectedPattern(), lane, step, value); }

    bool hasCcDataAt (int slot, int lane) const noexcept
    {
        if (! isValidPatternSlot (slot) || ! cc::isValidLane (lane))
            return false;

        for (int s = 0; s < kMaxSteps; ++s)
            if (getCcValueAt (slot, lane, s) != cc::kDefaultValue)
                return true;

        return false;
    }

    bool hasAnyCcDataAt (int slot) const noexcept
    {
        for (int l = 0; l < cc::kNumLanes; ++l)
            if (hasCcDataAt (slot, l))
                return true;

        return false;
    }

    void clearCcAt (int slot) noexcept
    {
        if (! isValidPatternSlot (slot))
            return;

        for (int l = 0; l < cc::kNumLanes; ++l)
            for (int s = 0; s < kMaxSteps; ++s)
                ccValues[ccIndexAt (slot, l, s)].store (static_cast<std::uint8_t> (cc::kDefaultValue), std::memory_order_relaxed);
    }

    void copyCc (int from, int to) noexcept
    {
        if (from == to || ! isValidPatternSlot (from) || ! isValidPatternSlot (to))
            return;

        for (int l = 0; l < cc::kNumLanes; ++l)
            for (int s = 0; s < kMaxSteps; ++s)
                setCcValueAt (to, l, s, getCcValueAt (from, l, s));
    }

    void swapCc (int a, int b) noexcept
    {
        if (a == b || ! isValidPatternSlot (a) || ! isValidPatternSlot (b))
            return;

        for (int l = 0; l < cc::kNumLanes; ++l)
            for (int s = 0; s < kMaxSteps; ++s)
            {
                const int va = getCcValueAt (a, l, s);
                setCcValueAt (a, l, s, getCcValueAt (b, l, s));
                setCcValueAt (b, l, s, va);
            }
    }

    void resetCcLanes() noexcept
    {
        for (int l = 0; l < cc::kNumLanes; ++l)
            setCcLaneConfig (l, cc::defaultConfig (l));

        for (int slot = 0; slot < kNumPatterns; ++slot)
            clearCcAt (slot);
    }

    // --- MIDI input settings; saved in the state ---------------------------------------------------

    bool getInputEnabled() const noexcept { return inputEnabled.load (std::memory_order_relaxed); }
    void setInputEnabled (bool on) noexcept { inputEnabled.store (on, std::memory_order_relaxed); }

    /** 0 = omni (any channel), 1..16. */
    int getInputChannel() const noexcept { return inputChannel.load (std::memory_order_relaxed); }
    bool setInputChannel (int ch) noexcept { return midiin::isValidChannel (ch) && (inputChannel.store (ch, std::memory_order_relaxed), true); }

    /** First note of the control block, 0..midiin::kMaxBase. */
    int getInputBase() const noexcept { return inputBase.load (std::memory_order_relaxed); }
    bool setInputBase (int note) noexcept { return midiin::isValidBase (note) && (inputBase.store (note, std::memory_order_relaxed), true); }

    /** The transposition, in semitones, of the notes the sequencer plays (the two transpose notes of the control block move it by one; E11.3, D140).
        -midiin::kMaxTranspose..+midiin::kMaxTranspose; a value outside is clamped. Not saved: a project always opens at 0. Written by the audio thread. */
    int getTranspose() const noexcept { return transpose.load (std::memory_order_relaxed); }
    void setTranspose (int semitones) noexcept
    {
        transpose.store (std::min (midiin::kMaxTranspose, std::max (-midiin::kMaxTranspose, semitones)), std::memory_order_relaxed);
    }

    int getMidiChannel() const noexcept { return midiChannel.load (std::memory_order_relaxed); }

    /** Accepts 1..16. Returns false (and changes nothing) for any other value. */
    bool setMidiChannel (int ch) noexcept
    {
        if (! isValidMidiChannel (ch))
            return false;

        midiChannel.store (ch, std::memory_order_relaxed);
        return true;
    }

private:
    static constexpr bool voiceInRange (int voice) noexcept { return voice >= 0 && voice < kMaxRows; }

    static constexpr bool inRange (int voice, int step) noexcept
    {
        return voice >= 0 && voice < kMaxRows && step >= 0 && step < kMaxSteps;
    }

    static constexpr int sanitisedCondition (std::uint32_t bits) noexcept
    {
        const int c = static_cast<int> ((bits & cell::kConditionMask) >> cell::kConditionShift);
        return condition::isValid (c) ? c : condition::kAlways;
    }

    static constexpr std::size_t indexAt (int slot, int voice, int step) noexcept
    {
        return static_cast<std::size_t> ((slot * kMaxRows + voice) * kMaxSteps + step);
    }

    static constexpr std::size_t ccIndexAt (int slot, int lane, int step) noexcept
    {
        return static_cast<std::size_t> ((slot * cc::kNumLanes + lane) * kMaxSteps + step);
    }

    struct CcLaneAtomics
    {
        std::atomic<bool> enabled { false };
        std::atomic<int> ccNumber { 1 };
        std::atomic<int> channel { cc::kFollowGlobalChannel };
        std::atomic<int> mode { static_cast<int> (cc::Mode::latch) };
        std::atomic<int> length { cc::kFollowPartLength };
    };

    /** Index into the selected pattern's cells. */
    std::size_t indexOf (int voice, int step) const noexcept { return indexAt (getSelectedPattern(), voice, step); }

    /** The groove of one part as atomics (written by the UI, read by the audio thread). */
    struct PartGroove
    {
        std::atomic<int> swing { groove::kDefaultSwing };
        std::atomic<int> humanizeVelocity { groove::kDefaultHumanizeVelocity };
        std::atomic<int> humanizeTiming { groove::kDefaultHumanizeTiming };
        std::atomic<int> accentVelocity { groove::kDefaultAccentVelocity };
        std::atomic<int> beatEmphasis { groove::kDefaultBeatEmphasis };
        std::atomic<int> noteLength { notelen::kDefault };
        std::atomic<int> flamTime { flam::kDefaultMs };
        std::atomic<int> patternRate { rate::kDefault };
    };

    int grooveLoad (int slot, std::atomic<int> PartGroove::*member, int fallback) const noexcept
    {
        return isValidPatternSlot (slot) ? (grooves[static_cast<std::size_t> (slot)].*member).load (std::memory_order_relaxed) : fallback;
    }

    bool grooveStore (int slot, std::atomic<int> PartGroove::*member, int v) noexcept
    {
        if (! isValidPatternSlot (slot))
            return false;

        (grooves[static_cast<std::size_t> (slot)].*member).store (v, std::memory_order_relaxed);
        return true;
    }

    static CellValue decode (std::uint32_t bits) noexcept
    {
        return { (bits & cell::kOnBit) != 0, static_cast<int> ((bits & cell::kVelocityMask) >> cell::kVelocityShift),
                 static_cast<int> ((bits & cell::kChanceMask) >> cell::kChanceShift),
                 static_cast<int> ((bits & cell::kRepeatMask) >> cell::kRepeatShift), (bits & cell::kAccentMask) != 0,
                 sanitisedCondition (bits), (bits & cell::kFlamMask) != 0, cell::offsetOf (bits) };
    }

    std::array<std::atomic<std::uint32_t>, static_cast<std::size_t> (kNumPatterns* kMaxRows* kMaxSteps)> cells;
    std::array<std::atomic<int>, static_cast<std::size_t> (kNumPatterns)> numSteps;
    std::array<std::string, static_cast<std::size_t> (kNumPatterns)> names {}; // message thread only
    std::atomic<int> selected { 0 };
    std::atomic<int> numParts { kDefaultParts };
    std::atomic<int> numRows { kDefaultRows };
    std::atomic<int> switchMode { patswitch::kDefault };
    std::atomic<bool> songMode { false };
    std::atomic<bool> sendToCasal { true };
    std::array<std::atomic<int>, static_cast<std::size_t> (kNumPatterns)> partBars {};
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> notes;
    std::array<style::RoleList, static_cast<std::size_t> (kMaxRows)> roles {}; // message thread only
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> rowIds;   // message thread only
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> rowIcons; // IconId; message thread only
    std::array<std::string, static_cast<std::size_t> (kMaxRows)> rowNames {};   // message thread only
    std::array<std::atomic<bool>, static_cast<std::size_t> (kMaxRows)> mutes {};
    std::array<std::atomic<bool>, static_cast<std::size_t> (kMaxRows)> solos {};
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> trackRates;
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> directions {};
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> rotations {};
    std::array<std::atomic<bool>, static_cast<std::size_t> (kMaxRows)> hidden {};
    std::array<std::atomic<bool>, static_cast<std::size_t> (kMaxRows)> locks {};
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> chokes {};
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> trackNoteLengths {};
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> trackLengths {}; // 0 = follow the pattern
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> levels;
    std::array<PartGroove, static_cast<std::size_t> (kNumPatterns)> grooves {}; // one groove (and pattern rate) per part
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> trackSwings {}; // 0 = follow the part's swing
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> trackChannels {}; // 0 = follow the output channel, 1..16
    std::array<std::atomic<int>, static_cast<std::size_t> (kMaxRows)> trackOffsets {}; // ms, -63..63, 0 = none; common to every part
    std::atomic<int> midiChannel { kMidiChannel };
    std::atomic<bool> hostSync { true };
    std::atomic<int> generateDensity { gendensity::kDefault };
    std::atomic<float> padX { 0.5f };
    std::atomic<float> padY { 0.5f };
    std::atomic<unsigned> padGeneration { 0 };
    std::atomic<bool> inputEnabled { midiin::kDefaultEnabled };
    std::atomic<int> inputChannel { midiin::kDefaultChannel };
    std::atomic<int> inputBase { midiin::kDefaultBase };
    std::atomic<int> transpose { 0 };
    std::array<CcLaneAtomics, static_cast<std::size_t> (cc::kNumLanes)> ccLanes {};
    std::array<std::atomic<std::uint8_t>, static_cast<std::size_t> (kNumPatterns * cc::kNumLanes * kMaxSteps)> ccValues {};

    static float clampUnitFloat (float v) noexcept
    {
        return (v != v) ? 0.5f : (v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v));
    }

    // The audio thread must never block: every atomic type has to be lock-free on this platform.
    static_assert (std::atomic<std::uint32_t>::is_always_lock_free, "std::atomic<uint32_t> must be lock-free");
    static_assert (std::atomic<std::uint8_t>::is_always_lock_free, "std::atomic<uint8_t> must be lock-free");
    static_assert (std::atomic<bool>::is_always_lock_free, "std::atomic<bool> must be lock-free");
    static_assert (std::atomic<int>::is_always_lock_free, "std::atomic<int> must be lock-free");
    static_assert (std::atomic<float>::is_always_lock_free, "std::atomic<float> must be lock-free");
    static_assert (std::atomic<unsigned>::is_always_lock_free, "std::atomic<unsigned> must be lock-free");
};

} // namespace trado
