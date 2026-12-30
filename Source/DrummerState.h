#pragma once

// The Drummer's saved settings (SPEC-v3 §3.3, §3.5 and §6, decisions 48, 55 and 81). No JUCE.
// Every part keeps its own recipe: style, pad X and Y, seed, kit pieces and their manners. A part whose recipe has no style is a MANUAL
// part (made with the sequencer, or never given a style): it has no recipe and is saved with its cells only. Each part also keeps its Fills
// wheel and its Drummer lock; the Advanced fold is one for the whole instance. It is saved as the optional <DRUMMER .../> element of the
// project state and of a song (PatternState.h). Loading it never writes cells: only a gesture does (§3.4).
// Threads: message thread only. It holds std::strings, so the audio thread never reads it (the Drummer writes cells with Pattern::setRawAt).

#include "DrumMap.h"
#include "Roles.h"
#include "SongMetaFields.h"
#include "TrackSettings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace trado::drummer
{

/** The limits and validators the recipe and the whole state share. */
struct DrummerLimits
{
    /** Same grammar as a style's `id`: [a-z0-9_-], at most 64 characters. */
    static constexpr std::size_t kMaxStyleIdLength = 64;

    static constexpr double kDefaultComplexity = 0.5;
    static constexpr double kDefaultIntensity = 0.5;
    static constexpr double kDefaultFills = 0.0;
    static constexpr std::uint64_t kDefaultSeed = 1;

    /** A piece's manner (§3.2.1): -kMannerLimit .. +kMannerLimit, 0 = follow the pad. */
    static constexpr double kMannerLimit = 0.5;

    /** Bit i = style::Piece i (Roles.h order: kick, snare, clap, rim, hihat, ride, crash, toms). */
    static constexpr std::uint32_t kAllPieces = (1u << style::kNumPieces) - 1u;

    /** Bit i = grid row i (the row the lock shows on), not the role. Every reserved row (kMaxRows). */
    static constexpr std::uint32_t kAllRows = kMaxRows >= 32 ? 0xffffffffu : (1u << kMaxRows) - 1u;

    static bool isValidStyleId (const std::string& id) noexcept
    {
        if (id.size() > kMaxStyleIdLength)
            return false;

        for (char c : id)
            if (! ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
                return false;

        return true; // empty = no style
    }

    static bool isValidUnit (double v) noexcept { return std::isfinite (v) && v >= 0.0 && v <= 1.0; }
    static bool isValidManner (double v) noexcept { return std::isfinite (v) && v >= -kMannerLimit && v <= kMannerLimit; }
    static bool isValidPieceMask (std::uint32_t mask) noexcept { return (mask & ~kAllPieces) == 0; }
    static bool isValidLockMask (std::uint32_t mask) noexcept { return (mask & ~kAllRows) == 0; }

    /** Exact equality of two values (no tolerance: a saved state reads back bit-exact). Written without == for -Wfloat-equal. */
    static bool sameValue (double a, double b) noexcept { return ! (a < b) && ! (b < a); }
};

/** The recipe of one part: what the pad writes into it. Without a style the part is manual (hasStyle() false). */
struct Recipe : DrummerLimits
{
    /** The id of the chosen style; empty = none (a manual part). A well-formed id that is not in the library is valid: it is kept, and the
        panel shows it as unavailable (the library is not checked here). */
    std::string style;

    double complexity = kDefaultComplexity; // pad X, 0..1 (Simple <-> Complex)
    double intensity = kDefaultIntensity;   // pad Y, 0..1 (Soft <-> Hard)
    std::uint64_t seed = kDefaultSeed;      // any 64-bit value (the dice draws a new one)

    /** Kit pieces that are on. Default none: no style is chosen yet, and choosing one turns every piece it has material for on. */
    std::uint32_t pieces = 0;

    std::array<double, static_cast<std::size_t> (style::kNumPieces)> manners {}; // indexed by style::Piece

    bool hasStyle() const noexcept { return ! style.empty(); }

    /** Every field in range (the seed always is). */
    bool isValid() const noexcept
    {
        if (! isValidStyleId (style) || ! isValidUnit (complexity) || ! isValidUnit (intensity) || ! isValidPieceMask (pieces))
            return false;

        for (double m : manners)
            if (! isValidManner (m))
                return false;

        return true;
    }

    /** Every field at its default (what a manual part normally holds; such a recipe is not saved). */
    bool isDefault() const noexcept { return *this == Recipe {}; }

    // Out-of-range pieces read as off / 0 and are ignored on write.

    bool isPieceOn (style::Piece p) const noexcept { return pieceIndexOk (p) && (pieces >> static_cast<int> (p)) & 1u; }

    void setPieceOn (style::Piece p, bool on) noexcept
    {
        if (pieceIndexOk (p))
            pieces = on ? (pieces | (1u << static_cast<int> (p))) : (pieces & ~(1u << static_cast<int> (p)));
    }

    double getManner (style::Piece p) const noexcept { return pieceIndexOk (p) ? manners[static_cast<std::size_t> (p)] : 0.0; }

    /** Clamps to +-kMannerLimit. */
    void setManner (style::Piece p, double m) noexcept
    {
        if (pieceIndexOk (p))
            manners[static_cast<std::size_t> (p)] = std::isfinite (m) ? (m < -kMannerLimit ? -kMannerLimit : (m > kMannerLimit ? kMannerLimit : m)) : 0.0;
    }

    friend bool operator== (const Recipe& a, const Recipe& b) noexcept
    {
        if (! (a.style == b.style && sameValue (a.complexity, b.complexity) && sameValue (a.intensity, b.intensity) && a.seed == b.seed
               && a.pieces == b.pieces))
            return false;

        for (std::size_t i = 0; i < a.manners.size(); ++i)
            if (! sameValue (a.manners[i], b.manners[i]))
                return false;

        return true;
    }

    friend bool operator!= (const Recipe& a, const Recipe& b) noexcept { return ! (a == b); }

private:
    static bool pieceIndexOk (style::Piece p) noexcept { return static_cast<int> (p) >= 0 && static_cast<int> (p) < style::kNumPieces; }
};

struct DrummerState : DrummerLimits
{
    /** The recipe of each part, by slot. A part beyond getNumParts() holds the default (Parts.h blanks it). */
    std::array<Recipe, static_cast<std::size_t> (kNumPatterns)> recipes {};

    bool advanced = false; // the Advanced fold is open (one for the whole instance)

    /** Fills wheel of each part: 0 = none, up to 0.33 a beat, 0.66 half a bar, above a whole bar. A fill is part of what the pad
        writes into that part, so each part keeps its own. */
    std::array<double, static_cast<std::size_t> (kNumPatterns)> fills {};

    /** Drummer lock of each part, a mask of grid rows. Not part of undo (§3.5). */
    std::array<std::uint32_t, static_cast<std::size_t> (kNumPatterns)> locks {};

    /** The song's own styles: the text of each (compact JSON, a valid schema 1 style, each id once), as a song carried them or as
        the saved state keeps them. They belong to this song, not to the library: the panel adds them on top of it, and inside the song one wins over
        a factory or user style with the same id. Saved in the DRUMMER element (<STYLE>), so a project and a song carry them; no undo step. */
    std::vector<std::string> songStyles;

    /** The ids of the song's styles that came in a song file: a saved song always carries them, used or not, so they can be picked later from the
        style window. The copies made during a session (choosing, the live preview) are saved only when some part uses them. Each id is one of `songStyles`. */
    std::vector<std::string> keptStyles;

    /** The instruments of the song that no row of this instance carries: they do not sound, they are kept (cells of every part, settings and
        Drummer locks) and written back when the song is saved. Part operations move their cells with the part (Parts.h). */
    std::vector<UnmappedInstrument> unmapped;

    /** The song the project holds (bugs 10, 20 and 25): the one it came from or was last saved as, saved in the project. It names the project's content,
        it is not part of it: left out of == (and of isDefault). */
    struct CurrentSong
    {
        std::string name;                   // empty = none (a new project, New song)
        bool factory = false;               // a factory one is never overwritten
        std::uint64_t savedFingerprint = 0; // what the project held when it was loaded or saved: a different one = unsaved changes
        bool unfiled = false;               // sent by Pazo over Link: no file holds it yet, whatever files have its name
        songfile::SongMeta meta {};         // what the song says about itself: a song sent over Link has no file to read it from
        std::string file {};                // full path of the file it was opened from or saved to (empty = none): what Save writes

        /** Save writes over the song's own file without asking; otherwise it asks where (Save as). */
        bool savesToItsFile() const noexcept { return ! file.empty() && ! factory && ! unfiled; }
    };

    CurrentSong song;

    // --- Recipes by part --------------------------------------------------------------------------------------------------------

    /** The recipe of part `slot`. An invalid slot reads as a manual part (the default recipe). */
    const Recipe& recipe (int slot) const noexcept
    {
        static const Recipe none {};
        return isValidPatternSlot (slot) ? recipes[static_cast<std::size_t> (slot)] : none;
    }

    /** The recipe of part `slot`, to change it. An invalid slot gives a scratch recipe reset to the default: what is written there is lost. */
    Recipe& recipe (int slot) noexcept
    {
        if (isValidPatternSlot (slot))
            return recipes[static_cast<std::size_t> (slot)];

        scratch = Recipe {};
        return scratch;
    }

    /** Part `slot` has a recipe (a style); false = a manual part, or an invalid slot. */
    bool hasRecipe (int slot) const noexcept { return recipe (slot).hasStyle(); }

    // --- Validation -------------------------------------------------------------------------------------------------------------

    /** Every field in range (the seeds always are). */
    bool isValid() const noexcept
    {
        for (const auto& r : recipes)
            if (! r.isValid())
                return false;

        for (double f : fills)
            if (! isValidUnit (f))
                return false;

        for (auto mask : locks)
            if (! isValidLockMask (mask))
                return false;

        return true;
    }

    /** Every field at its default (the state a project saved without a DRUMMER element loads with). */
    bool isDefault() const noexcept { return *this == DrummerState {}; }

    // --- Locks (out-of-range indices read as off and are ignored on write) ------------------------------------------------------

    bool isLocked (int slot, int row) const noexcept
    {
        return isValidPatternSlot (slot) && row >= 0 && row < kMaxRows && (locks[static_cast<std::size_t> (slot)] >> row) & 1u;
    }

    void setLocked (int slot, int row, bool locked) noexcept
    {
        if (! isValidPatternSlot (slot) || row < 0 || row >= kMaxRows)
            return;

        auto& mask = locks[static_cast<std::size_t> (slot)];
        mask = locked ? (mask | (1u << row)) : (mask & ~(1u << row));
    }

    // --- The unmapped instruments by part  -------------------------------------------------------------------------

    /** Forgets what the unmapped instruments hold in part `slot` (its cells and its Drummer lock), and the ones that are left with nothing. */
    void blankUnmapped (int slot)
    {
        if (! isValidPatternSlot (slot))
            return;

        for (auto& u : unmapped)
        {
            u.lockedParts &= ~(1u << slot);
            u.parts.erase (std::remove_if (u.parts.begin(), u.parts.end(), [slot] (const UnmappedInstrument::PartCells& c) { return c.slot == slot; }), u.parts.end());
        }

        pruneUnmapped();
    }

    /** What the unmapped instruments hold in part `from`, as part `to` (which is blanked first). */
    void copyUnmapped (int from, int to)
    {
        if (from == to || ! isValidPatternSlot (from) || ! isValidPatternSlot (to))
            return;

        blankUnmapped (to);

        for (auto& u : unmapped)
        {
            if ((u.lockedParts >> from) & 1u)
                u.lockedParts |= 1u << to;

            for (const auto& c : u.parts)
                if (c.slot == from)
                {
                    auto copy = c;
                    copy.slot = to;
                    u.parts.push_back (copy);
                    break;
                }

            std::sort (u.parts.begin(), u.parts.end(), [] (const UnmappedInstrument::PartCells& a, const UnmappedInstrument::PartCells& b) { return a.slot < b.slot; });
        }
    }

    /** Parts `a` and `b` trade what the unmapped instruments hold in them. */
    void swapUnmapped (int a, int b)
    {
        if (a == b || ! isValidPatternSlot (a) || ! isValidPatternSlot (b))
            return;

        for (auto& u : unmapped)
        {
            const bool la = (u.lockedParts >> a) & 1u, lb = (u.lockedParts >> b) & 1u;
            u.lockedParts = (u.lockedParts & ~((1u << a) | (1u << b))) | (lb ? 1u << a : 0u) | (la ? 1u << b : 0u);

            for (auto& c : u.parts)
                c.slot = c.slot == a ? b : c.slot == b ? a : c.slot;

            std::sort (u.parts.begin(), u.parts.end(), [] (const UnmappedInstrument::PartCells& x, const UnmappedInstrument::PartCells& y) { return x.slot < y.slot; });
        }
    }

    /** Drops the unmapped instruments that hold nothing and have the settings of a new track. */
    void pruneUnmapped()
    {
        unmapped.erase (std::remove_if (unmapped.begin(), unmapped.end(), [] (const UnmappedInstrument& u) { return u.parts.empty() && u.lockedParts == 0 && u.settings == TrackSettings {}; }),
                        unmapped.end());
    }

    /** The scratch recipe is not part of the state. */
    friend bool operator== (const DrummerState& a, const DrummerState& b) noexcept
    {
        if (! (a.recipes == b.recipes && a.advanced == b.advanced && a.locks == b.locks && a.songStyles == b.songStyles && a.keptStyles == b.keptStyles && a.unmapped == b.unmapped))
            return false;

        for (std::size_t i = 0; i < a.fills.size(); ++i)
            if (! sameValue (a.fills[i], b.fills[i]))
                return false;

        return true;
    }

    friend bool operator!= (const DrummerState& a, const DrummerState& b) noexcept { return ! (a == b); }

private:
    Recipe scratch; // what recipe() hands out for an invalid slot
};

} // namespace trado::drummer
