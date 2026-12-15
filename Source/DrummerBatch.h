#pragma once

// The batch writer of songs. No JUCE; message thread only (it allocates: plans, names, the result).
//
// plan() turns a VALIDATED song (SongFileValidate.h), the style library (a lookup) and the rows of the instance (their ids and roles) into
// everything every part will hold: cells by grid row, length, name, groove, Drummer recipe and Fills wheel. It is a pure function: the same
// song, library and rows give the same result, bit for bit (the only randomness is the generator's, keyed by each part's fixed seed).
// write() puts a result into a Pattern and a DrummerState; it is the whole of "apply a song" (E32.3 adds the confirmation and the UI around it):
//
// - Every part is REPLACED (decision 1 of 03-11): the song's parts in its order, the other slots blank, part 1 selected.
// - A recipe part keeps its recipe and Fills, and its cells are what the Drummer writes with them with no guides and no locks: only rows that carry a
//   role, the plan's velocity, every other cell value at its default (DrummerWrite.h cellBits). A row without a role stays empty, as in a new part.
//   Regenerating the part with its recipe (a gesture, DrummerLive.h) gives the same cells.
// - A part with rows, with or without a recipe, copies its cells as they are (cell locks and time offsets included), each row into the
//   row of the instance that carries its instrument (one without a row is kept apart; one the part does not mention stays empty). Instruments that share
//   a row  meet there step by step (cell::stronger).
//   With a recipe too, the recipe is KEPT, not written: the Drummer panel shows it and the next gesture regenerates from it. A recipe whose style is
//   not in the library is kept as it is and the plan says so in `warnings`; the cells are the rows', so it sounds the same. Without a recipe the part
//   is manual.
// - A part's Drummer locks (row ids) become its lock mask. In a part that only has a recipe the Drummer does not write the locked rows (they stay
//   empty): a lock protects a row from the generator. The Fills wheel is `fillsWheel` when given, else the one the recipe's fill stands for.
// - The song's own styles  are the song's: the previous song's go away with its parts.
// - Locks are the song's: every Drummer lock the previous parts had is cleared, then each part gets its own (none when it names none). The Generate lock of a row is not a guide here, since the part it would guide is gone.
// - Every undo history is cleared; applying is not undoable (decision 2 of 03-11). Track settings (notes, choke, rates of the rows) are not touched.

#include "Drummer.h"
#include "DrummerLive.h"
#include "DrummerState.h"
#include "DrummerWrite.h"
#include "Parts.h"
#include "Pattern.h"
#include "StyleParse.h"
#include "SongFile.h"
#include "SongStyles.h"
#include "SongFileValidate.h"
#include "Undo.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace trado::drummer::batch
{

/** The rows of the instance a song is written for: what decides where each cell goes (the instrument of a manual part, the role for a recipe part, D119.4). */
struct Rows
{
    int count = 0;
    std::array<int, kMaxRows> id {};    // Pattern::getRowId
    std::array<style::RoleList, kMaxRows> roles {}; // Pattern::getRoles (empty = none)
    std::array<std::string, kMaxRows> name {}; // Pattern::getRowName

    friend bool operator== (const Rows& a, const Rows& b) noexcept
    {
        if (a.count != b.count)
            return false;

        for (int r = 0; r < a.count; ++r)
            if (a.id[static_cast<std::size_t> (r)] != b.id[static_cast<std::size_t> (r)] || a.roles[static_cast<std::size_t> (r)] != b.roles[static_cast<std::size_t> (r)]
                || a.name[static_cast<std::size_t> (r)] != b.name[static_cast<std::size_t> (r)])
                return false;

        return true;
    }

    friend bool operator!= (const Rows& a, const Rows& b) noexcept { return ! (a == b); }

    /** The row with this id, or -1. */
    int rowOfId (int rowId) const noexcept
    {
        for (int r = 0; r < count; ++r)
            if (id[static_cast<std::size_t> (r)] == rowId)
                return r;

        return -1;
    }

    /** The row that carries an instrument of a song, or -1: for a role ("kick"), the row with that role among its own; for "name:Cowbell", the first row without
        a role whose name is that, without regard to case. */
    int rowOfInstrument (const std::string& key) const noexcept
    {
        if (key.rfind (songfile::kNamePrefix, 0) == 0)
        {
            const auto wanted = key.substr (std::char_traits<char>::length (songfile::kNamePrefix));

            for (int r = 0; r < count; ++r)
                if (roles[static_cast<std::size_t> (r)].empty() && sameName (name[static_cast<std::size_t> (r)], wanted))
                    return r;

            return -1;
        }

        style::Role wanted {};

        if (! style::roleFromName (key, wanted))
            return -1;

        for (int r = 0; r < count; ++r)
            if (roles[static_cast<std::size_t> (r)].contains (static_cast<int> (wanted)))
                return r;

        return -1;
    }

    /** The place of an instrument of row `r` in the row's list of roles: 0 for the main one, and for a row without roles. */
    int placeOfInstrument (int r, const std::string& key) const noexcept
    {
        style::Role wanted {};
        return style::roleFromName (key, wanted) ? std::max (0, roles[static_cast<std::size_t> (r)].indexOf (static_cast<int> (wanted))) : 0;
    }

    static bool sameName (const std::string& a, const std::string& b) noexcept
    {
        return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (char x, char y) { return std::tolower (static_cast<unsigned char> (x)) == std::tolower (static_cast<unsigned char> (y)); });
    }
};

inline Rows rowsOf (const Pattern& pattern)
{
    Rows rows;
    rows.count = pattern.getNumRows();

    for (int r = 0; r < rows.count; ++r)
    {
        rows.id[static_cast<std::size_t> (r)] = pattern.getRowId (r);
        rows.roles[static_cast<std::size_t> (r)] = pattern.getRoles (r);
        rows.name[static_cast<std::size_t> (r)] = pattern.getRowName (r);
    }

    return rows;
}

/** The cells of one part, by grid row (of Rows) and step, as Pattern stores them. */
using Cells = std::array<std::array<std::uint32_t, kMaxSteps>, kMaxRows>;

inline Cells emptyCells() noexcept
{
    Cells c {};

    for (auto& row : c)
        row.fill (cell::kDefault);

    return c;
}

/** Everything one part of the song will hold. write() copies it as it is: it needs no logic of its own. */
struct PartPlan
{
    std::string name;
    int length = kDefaultSteps;      // 1..64 (16, 32 or 64 when there is a recipe)
    groove::Settings groove;         // with the part's pattern rate
    Recipe recipe;                   // no style = a manual part
    double fills = 0.0;              // the Fills wheel of the part (`fillsWheel`, or songfile::fillWheel of the recipe's fill)
    int bars = 0;                    // the bars in Song mode; 0 = natural
    std::uint32_t locks = 0;         // the Drummer lock mask, a bit per grid row (DrummerState::locks)
    Cells cells = emptyCells();

    bool isManual() const noexcept { return ! recipe.hasStyle(); }

    /** Cells that are on (in every row and step). */
    int hits() const noexcept
    {
        int n = 0;

        for (const auto& row : cells)
            for (auto bits : row)
                n += (bits & cell::kOnBit) != 0 ? 1 : 0;

        return n;
    }
};

struct BatchResult
{
    Rows rows;                    // the rows it was planned for: write() refuses a pattern whose rows differ
    std::vector<PartPlan> parts;  // in the song's order, 1 to 32
    std::vector<std::string> songStyles;  // the song's own styles (their JSON text, D91): write() makes them the song's
    std::vector<std::string> keptStyles;  // their ids: the styles of a song file are always saved again
    std::vector<std::string> warnings;    // findings that do not stop the plan
    std::array<TrackSettings, kMaxRows> settings {};   // what the song says about the track of each row (a new track's when it says nothing, D119.5)
    std::vector<UnmappedInstrument> unmapped;          // the instruments of the song that no row of `rows` carries, with their cells by part
    std::string error;            // why nothing was planned (empty = ok); a validated song never has one unless the library changed

    bool ok() const noexcept { return error.empty() && ! parts.empty(); }
};

/** The recipe a song's recipe stands for (`st` is its style): what choosing the style gives (live::chooseStyle: its start X and Y, every piece
    with material, every way centred), then what the song says on top, and the song's seed. */
inline Recipe recipeOf (const songfile::RecipeSpec& spec, const style::Style& st)
{
    Recipe r;
    live::chooseStyle (r, st);

    if (spec.x)
        r.complexity = live::clampUnit (*spec.x);

    if (spec.y)
        r.intensity = live::clampUnit (*spec.y);

    if (spec.pieces)
    {
        r.pieces = 0;

        for (const auto& name : *spec.pieces)
            if (style::Piece p {}; style::pieceFromName (name, p))
                r.setPieceOn (p, true);
    }

    for (const auto& [name, way] : spec.ways)
        if (style::Piece p {}; style::pieceFromName (name, p))
            r.setManner (p, way);

    r.seed = spec.seed;
    return r;
}

/** The plan the Drummer writes for a recipe part: what a gesture would generate on a part of `length` steps with this recipe and wheel and no
    protected rows (controlsFrom, no guides). */
inline DrumPlan generateFor (const style::Style& st, const Recipe& recipe, double fills, int length)
{
    DrummerState scratch;
    scratch.recipe (0) = recipe;
    scratch.fills[0] = fills;
    return generate (st, live::controlsFrom (scratch, 0), recipe.seed, Guides {}, length);
}

/** The unmapped instrument with this key in `result` (a name without regard to case), added when it is not there yet. */
inline UnmappedInstrument& unmappedFor (BatchResult& result, const std::string& key)
{
    for (auto& u : result.unmapped)
        if (Rows::sameName (u.key, key))
            return u;

    result.unmapped.push_back ({});
    result.unmapped.back().key = key;
    return result.unmapped.back();
}

/** Plans every part of `t` (validated) for `rows`. Pure and deterministic. A recipe finds its style among the song's own and nowhere else.
    On a problem a validated song cannot have (no parts, more than 32, a bad length, a part with a recipe whose style the song does not carry, a part with
    neither a recipe nor rows) it returns no parts and says why in `error`.
    Link contract (a push is planned by this function): a part with `rows` is copied as it is and its recipe is only kept, so a client that changes a
    recipe (or a style the part uses) drops that part's `rows` for the Drummer to run again; the unlocked rows are then written and a locked row is
    left empty, so with `locks` the client sends every row itself (the locked ones as they are, the others regenerated by the client). */
inline BatchResult plan (const songfile::SongFile& t, const Rows& rows)
{
    const auto styles = songfile::embeddedLookup (t);

    BatchResult result;
    result.rows = rows;

    // The track settings the song gives its instruments: to the row that carries each, or kept with the instrument that has none.
    // A row of several roles takes those of the first of its roles the song names.
    std::array<int, static_cast<std::size_t> (kMaxRows)> settingsPlace {};
    settingsPlace.fill (style::kNumRoles);

    for (const auto& spec : t.instruments)
    {
        if (const int r = rows.rowOfInstrument (spec.instrument); r >= 0)
        {
            if (const int at = rows.placeOfInstrument (r, spec.instrument); at <= settingsPlace[static_cast<std::size_t> (r)])
            {
                settingsPlace[static_cast<std::size_t> (r)] = at;
                result.settings[static_cast<std::size_t> (r)] = spec.settings;
            }
        }
        else
            unmappedFor (result, spec.instrument).settings = spec.settings;
    }

    for (const auto& e : t.styles)
    {
        result.songStyles.push_back (e.json);
        result.keptStyles.push_back (e.style.id);
    }

    if (t.parts.empty() || t.parts.size() > static_cast<std::size_t> (songfile::kMaxParts))
    {
        result.error = "a song has 1 to 32 parts";
        return result;
    }

    result.parts.reserve (t.parts.size());

    for (std::size_t i = 0; i < t.parts.size(); ++i)
    {
        const auto& spec = t.parts[i];
        const auto where = "part " + std::to_string (i + 1) + ": ";

        if (! isValidNumSteps (spec.length))
        {
            result.error = where + "the length is not 1 to 64 steps";
            break;
        }

        PartPlan part;
        part.name = spec.name;
        part.length = spec.length;
        part.groove = songfile::settingsOf (spec.groove);
        part.bars = spec.hasBars ? spec.bars : 0;
        const int slot = static_cast<int> (i);

        const style::Style* st = spec.recipe && styles ? styles (spec.recipe->style) : nullptr;

        if (spec.recipe && st == nullptr)
        {
            result.error = where + "the style \"" + spec.recipe->style + "\" is not one of the song's styles";
            break;
        }

        if (! spec.recipe && ! spec.rows)
        {
            result.error = where + "a part has neither a recipe nor rows";
            break;
        }

        if (spec.recipe)
        {
            songfile::Fill fill {};
            songfile::fillFromName (spec.recipe->fill, fill); // a validated song has a known name; an unknown one reads as none
            part.fills = songfile::fillWheel (fill);

            part.recipe = recipeOf (*spec.recipe, *st);
        }

        if (spec.fillsWheel)
            part.fills = *spec.fillsWheel;

        for (const auto& key : spec.locks)
        {
            if (const int r = rows.rowOfInstrument (key); r >= 0)
                part.locks |= 1u << r;
            else
                unmappedFor (result, key).lockedParts |= 1u << slot;
        }

        if (spec.rows)
        {
            // The rows of the song by the place of their role in the list of the row they go to: that is the order their steps meet in.
            std::vector<std::pair<int, const songfile::RowCells*>> mapped;

            for (const auto& row : *spec.rows)
            {
                if (const int r = rows.rowOfInstrument (row.instrument); r >= 0)
                    mapped.emplace_back (rows.placeOfInstrument (r, row.instrument), &row);
                else
                    unmappedFor (result, row.instrument).parts.push_back ({ slot, row.raw }); // no row here: kept apart, it does not sound
            }

            std::stable_sort (mapped.begin(), mapped.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

            for (const auto& entry : mapped)
            {
                const auto* row = entry.second;
                auto& cells = part.cells[static_cast<std::size_t> (rows.rowOfInstrument (row->instrument))];

                for (std::size_t s = 0; s < cells.size(); ++s)
                    cells[s] = cell::stronger (cells[s], row->raw[s]);
            }
        }
        else
        {
            const auto drum = generateFor (*st, part.recipe, part.fills, part.length);

            for (int r = 0; r < rows.count; ++r)
            {
                const auto& roles = rows.roles[static_cast<std::size_t> (r)];

                if (roles.empty())
                    continue; // the Drummer never writes a row without a role

                if ((part.locks >> r) & 1u)
                    continue; // a locked row is not the generator's to write

                for (int s = 0; s < part.length; ++s)
                    part.cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)] = cellBits (drum, roles, s);
            }
        }

        result.parts.push_back (std::move (part));
    }

    if (! result.error.empty())
    {
        result.parts.clear();
        result.songStyles.clear();
        result.keptStyles.clear();
        result.unmapped.clear();
        result.warnings.clear();
    }

    return result;
}

/** Applies `result` to the song: replaces every part (cells, length, name, groove with its rate, recipe, Fills, Drummer locks; the slots past the
    song blank), sets the number of parts, selects part 1 and clears every undo history. The Advanced fold and every track setting stay.
    Returns false and changes nothing if the result has an error or was planned for other rows than the pattern has now. Not undoable. */
inline bool write (const BatchResult& result, Pattern& pattern, DrummerState& state, undo::SectionStacks& stacks)
{
    if (! result.ok() || result.parts.size() > static_cast<std::size_t> (kNumPatterns) || result.rows != rowsOf (pattern))
        return false;

    for (int slot = 0; slot < kNumPatterns; ++slot)
        parts::blankPart (pattern, state, stacks, slot); // cells, 16 steps, no name, default groove, no recipe, no lock, wheel 0, no history

    for (std::size_t i = 0; i < result.parts.size(); ++i)
    {
        const int slot = static_cast<int> (i);
        const auto& part = result.parts[i];

        for (int r = 0; r < result.rows.count; ++r)
            for (int s = 0; s < kMaxSteps; ++s)
                pattern.setRawAt (slot, r, s, part.cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)]);

        pattern.setNumStepsAt (slot, part.length);
        pattern.setPatternName (slot, part.name);
        pattern.setGrooveAt (slot, part.groove);
        pattern.setPartBarsAt (slot, part.bars);
        state.recipe (slot) = part.recipe;
        state.fills[i] = part.fills;
        state.locks[i] = part.locks;
    }

    state.songStyles = result.songStyles; // the song's own styles: the song's (none when it carries none)
    state.keptStyles = result.keptStyles;
    state.unmapped = result.unmapped;     // the instruments of the song without a row here

    // The track settings of the song: every row takes its instrument's, or a new track's when the song does not list it. The note and the channel stay.
    for (int r = 0; r < result.rows.count; ++r)
        applyTrackSettings (pattern, r, result.settings[static_cast<std::size_t> (r)]);

    pattern.setNumParts (static_cast<int> (result.parts.size()));
    pattern.setSelectedPattern (0);
    return true;
}

/** Applies the ONE part of `result` to part `slot` of the song ("Replace part N", E35.7): its cells, length, groove with its rate, recipe, Drummer locks
    and Fills wheel. The name of that part, the other parts, the number of parts, the Advanced fold and every track setting stay. The song's own styles
    (D91) the part brings are added to the song's (one with the same id is replaced). Returns false and changes nothing if the result has an error, has
    more or fewer than one part, was planned for other rows than the pattern has now, or `slot` is not a part of the song. The caller records the undo step. */
inline bool writeIntoPart (const BatchResult& result, Pattern& pattern, DrummerState& state, int slot)
{
    if (! result.ok() || result.parts.size() != 1 || result.rows != rowsOf (pattern) || slot < 0 || slot >= pattern.getNumParts())
        return false;

    const auto& part = result.parts.front();

    for (int r = 0; r < result.rows.count; ++r)
        for (int s = 0; s < kMaxSteps; ++s)
            pattern.setRawAt (slot, r, s, part.cells[static_cast<std::size_t> (r)][static_cast<std::size_t> (s)]);

    pattern.setNumStepsAt (slot, part.length);
    pattern.setGrooveAt (slot, part.groove);
    if (part.bars > 0) // a part song that says its bars brings them; one that does not keeps the part's
        pattern.setPartBarsAt (slot, part.bars);
    state.recipe (slot) = part.recipe;
    state.fills[static_cast<std::size_t> (slot)] = part.fills;
    state.locks[static_cast<std::size_t> (slot)] = part.locks;

    // The instruments of the part without a row here are kept apart; a part song does not touch the track settings (they are common to every part).
    state.blankUnmapped (slot);

    for (const auto& in : result.unmapped)
    {
        auto it = std::find_if (state.unmapped.begin(), state.unmapped.end(), [&in] (const UnmappedInstrument& u) { return Rows::sameName (u.key, in.key); });

        if (it == state.unmapped.end())
        {
            state.unmapped.push_back ({});
            it = state.unmapped.end() - 1;
            it->key = in.key;
            it->settings = in.settings;
        }

        if (in.lockedParts & 1u)
            it->lockedParts |= 1u << slot;

        for (const auto& c : in.parts)
            if (c.slot == 0)
                it->parts.push_back ({ slot, c.raw });

        std::sort (it->parts.begin(), it->parts.end(), [] (const UnmappedInstrument::PartCells& a, const UnmappedInstrument::PartCells& b) { return a.slot < b.slot; });
    }

    state.pruneUnmapped();

    // The styles the part brings go into the song's: the same id with the same content is reused, with other content the part takes a suffixed copy,
    // so no other part of the song changes style.
    for (const auto& text : result.songStyles)
    {
        const auto id = style::parseStyle (text).style.id;
        const auto key = songstyles::adopt (state, id, text);

        if (state.recipe (slot).style == id)
            state.recipe (slot).style = key;

        if (std::find (state.keptStyles.begin(), state.keptStyles.end(), key) == state.keptStyles.end())
            state.keptStyles.push_back (key);
    }

    return true;
}

} // namespace trado::drummer::batch
