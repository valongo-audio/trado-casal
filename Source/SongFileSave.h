#pragma once

// Saving the current song. No JUCE; message thread only (it allocates).
//
// songFromPattern() turns the parts of a Pattern and its Drummer state into the parts of a song (SongFile), in order. Saving asks nothing: each part is
// saved with the configuration it has.
// - A part with a recipe whose style the song carries is saved as its RECIPE (style, pad X and Y, pieces, ways (only the ones off centre), seed and fill:
//   the zone of its Fills wheel) AND its ROWS: the song keeps the result, so a later change of the generator or of the catalogue cannot change it,
//   and the recipe stays to go on moving the pad. Loading it takes the rows and keeps the recipe.
// - A part with a recipe whose style the song does not carry is saved as its rows alone (a recipe can only name a style of the song, D119.1).
// - A manual part (no recipe) is saved as its ROWS: the cells of every row that holds anything but the default cell, by row id, exactly as the cells are
//   stored (cell locks and time offsets included).
// - Any part also carries the Drummer locks (row ids) and the exact Fills wheel when the wheel is not the one its fill name gives back.
// An instrument the song kept apart because the kit had no row for it, and that a row carries now (the map changed after loading), goes in that row's steps, lock and
// settings: a song names each instrument once.
// Nothing of the rows themselves (notes, names, choke, track settings) goes into a song file.
// savedCount() says what the status line reports after a save: how many parts went as a recipe alone (only a hand-written song has them), as a recipe with its
// rows and as rows.

#include "DrummerBatch.h"
#include "DrummerState.h"
#include "Pattern.h"
#include "SongFile.h"
#include "SongFileValidate.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace trado::songfile
{

/** The fill name of a Fills wheel: the zone the generator reads (Drummer.cpp fillStepsForWheel). */
inline std::string fillNameOf (double wheel)
{
    const auto f = wheel <= 0.0 ? Fill::none : wheel <= drummer::kFillsBeatMax ? Fill::beat : wheel <= drummer::kFillsHalfMax ? Fill::half : Fill::bar;
    return kFillNames[static_cast<std::size_t> (f)];
}

/** The groove of a part as a song writes it (the rate by its label). */
inline GrooveSpec grooveSpecOf (const groove::Settings& s)
{
    GrooveSpec g;
    g.swing = s.swing;
    g.humanizeVelocity = s.humanizeVelocity;
    g.humanizeTiming = s.humanizeTiming;
    g.accentVelocity = s.accentVelocity;
    g.beatEmphasis = s.beatEmphasis;
    g.noteLength = s.noteLength;
    g.flamTime = s.flamTime;
    g.rate = rate::kLabels[static_cast<std::size_t> (rate::isValid (s.patternRate) ? s.patternRate : rate::kDefault)];
    return g;
}

/** The recipe of a part as a song writes it. */
inline RecipeSpec recipeSpecOf (const drummer::Recipe& r, double fills)
{
    RecipeSpec spec;
    spec.style = r.style;
    spec.x = r.complexity;
    spec.y = r.intensity;
    spec.seed = r.seed;
    spec.fill = fillNameOf (fills);
    std::vector<std::string> pieces;

    for (int p = 0; p < style::kNumPieces; ++p)
    {
        const auto piece = static_cast<style::Piece> (p);

        if (r.isPieceOn (piece))
            pieces.emplace_back (style::pieceName (piece));

        if (const double m = r.getManner (piece); m < 0.0 || m > 0.0)
            spec.ways.emplace_back (style::pieceName (piece), m);
    }

    spec.pieces = std::move (pieces);
    return spec;
}

/** The instrument of row `row` as a song names it: its main role (the steps of its other roles are in it already, D122), or "name:" and its name for a row without one (a nameless row is called "Row <id>"). */
inline std::string instrumentKeyOf (const Pattern& pattern, int row)
{
    if (const int role = pattern.getRole (row); role >= 0 && role < style::kNumRoles)
        return style::roleName (static_cast<style::Role> (role));

    auto name = pattern.getRowName (row);

    if (name.empty())
        name = "Row " + std::to_string (pattern.getRowId (row));

    return std::string (kNamePrefix) + name;
}

/** The key of every active row, each one once in the song: two rows without a role and with the same name (or one that is called like an unmapped instrument)
    get a number after the name, so the song stays valid. `taken` are the keys the unmapped instruments already use. */
inline std::vector<std::string> instrumentKeysOf (const Pattern& pattern, std::vector<std::string> taken)
{
    std::vector<std::string> keys;

    const auto lower = [] (std::string k)
    {
        for (auto& c : k)
            c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

        return k;
    };

    std::set<std::string> used;

    for (const auto& k : taken)
        used.insert (lower (k));

    for (int r = 0; r < pattern.getNumRows(); ++r)
    {
        auto key = instrumentKeyOf (pattern, r);

        for (int n = 2; used.count (lower (key)) != 0 && n < 100; ++n)
        {
            const auto suffix = " " + std::to_string (n);
            auto base = key.substr (0, std::min (key.size(), std::char_traits<char>::length (kNamePrefix) + kMaxRowNameBytes - suffix.size()));
            key = base + suffix;
        }

        used.insert (lower (key));
        keys.push_back (std::move (key));
    }

    return keys;
}

/** The row of the pattern that now carries each unmapped instrument of the state (-1 = still none), resolved as loading a song does. The map can change after a
    song is loaded and give a row to an instrument that was kept apart (bug 23); a song names every instrument once, so saving folds it into that row. */
inline std::vector<int> rowsOfUnmapped (const Pattern& pattern, const drummer::DrummerState& state)
{
    const auto rows = drummer::batch::rowsOf (pattern);
    std::vector<int> found;

    for (const auto& u : state.unmapped)
        found.push_back (rows.rowOfInstrument (u.key));

    return found;
}

/** The instruments of `slot` that hold anything but the default cell, as rows of a song: the rows of the pattern (by their key) and the unmapped instruments of
    the song (D119.4). */
inline std::vector<RowCells> rowsOfPart (const Pattern& pattern, const drummer::DrummerState& state, const std::vector<std::string>& keys,
                                         const std::vector<int>& unmappedRow, int slot)
{
    std::vector<RowCells> rows;

    for (int r = 0; r < pattern.getNumRows(); ++r)
    {
        RowCells row;
        row.instrument = keys[static_cast<std::size_t> (r)];
        row.hasInstrument = true;
        bool any = false;

        for (int s = 0; s < kMaxSteps; ++s)
        {
            row.raw[static_cast<std::size_t> (s)] = pattern.getRawAt (slot, r, s);
            any = any || row.raw[static_cast<std::size_t> (s)] != cell::kDefault;
        }

        for (std::size_t i = 0; i < state.unmapped.size(); ++i) // the instruments that now have this row meet in it (cell::stronger, the row's own cells first)
            if (unmappedRow[i] == r)
                for (const auto& c : state.unmapped[i].parts)
                    if (c.slot == slot)
                        for (int s = 0; s < kMaxSteps; ++s)
                        {
                            auto& raw = row.raw[static_cast<std::size_t> (s)];
                            raw = cell::stronger (raw, c.raw[static_cast<std::size_t> (s)]);
                            any = any || raw != cell::kDefault;
                        }

        if (any)
            rows.push_back (row);
    }

    for (std::size_t i = 0; i < state.unmapped.size(); ++i)
        for (const auto& c : state.unmapped[i].parts)
            if (unmappedRow[i] < 0 && c.slot == slot)
            {
                const auto& u = state.unmapped[i];
                RowCells row;
                row.instrument = u.key;
                row.hasInstrument = true;
                row.raw = c.raw;
                rows.push_back (row);
            }

    return rows;
}

/** The parts `firstSlot` .. `firstSlot + numSlots - 1` of the song (all of them by default) as a song called `name` (cut to kMaxNameBytes at a
    character boundary by the caller; see SongLibrary's saveSongFile). `own` is the song's styles to carry (E34.4, D119): the caller picks them. */
inline SongFile songFromPattern (const Pattern& pattern, const drummer::DrummerState& state, const std::string& name,
                                std::vector<EmbeddedStyle> own = {}, int firstSlot = 0, int numSlots = -1)
{
    SongFile t;
    t.schema = kSchema;
    t.type = kType;
    t.name = name;
    t.styles = std::move (own);                          // the song's own styles that a recipe part names (the caller picks them)
    const StyleLookup styles = embeddedLookup (t); // a recipe resolves against the song's styles only
    const int last = numSlots < 0 ? pattern.getNumParts() : std::min (pattern.getNumParts(), firstSlot + numSlots);

    // The instruments: a key for each row, and the track settings that are not a new track's. Those of an instrument no row carries are kept.
    const auto unmappedRow = rowsOfUnmapped (pattern, state); // the ones a row carries now are folded into it: they are not kept apart (bug 23)
    std::vector<std::string> unmappedKeys;

    for (std::size_t i = 0; i < state.unmapped.size(); ++i)
        if (unmappedRow[i] < 0)
            unmappedKeys.push_back (state.unmapped[i].key);

    const auto keys = instrumentKeysOf (pattern, unmappedKeys);

    for (int r = 0; r < pattern.getNumRows(); ++r)
    {
        auto settings = trackSettingsOf (pattern, r);

        for (std::size_t i = 0; i < state.unmapped.size() && settings == TrackSettings {}; ++i) // a row with the settings of a new track takes those of the instrument folded in
            if (unmappedRow[i] == r)
                settings = state.unmapped[i].settings;

        if (settings != TrackSettings {})
            t.instruments.push_back ({ keys[static_cast<std::size_t> (r)], true, settings });
    }

    for (std::size_t i = 0; i < state.unmapped.size(); ++i)
        if (unmappedRow[i] < 0 && state.unmapped[i].settings != TrackSettings {})
            t.instruments.push_back ({ state.unmapped[i].key, true, state.unmapped[i].settings });

    for (int slot = firstSlot; slot < last; ++slot)
    {
        PartSpec part;
        part.name = pattern.getPatternName (slot);
        part.length = pattern.getNumStepsAt (slot);
        part.hasLength = true;
        part.groove = grooveSpecOf (pattern.getGrooveAt (slot));
        part.bars = pattern.getPartBarsAt (slot); // Song mode: 0 = natural, not written
        part.hasBars = part.bars > 0;

        const auto& recipe = state.recipe (slot);
        const double wheel = state.fills[static_cast<std::size_t> (slot)];

        for (int r = 0; r < pattern.getNumRows(); ++r)
        {
            bool locked = state.isLocked (slot, r);

            for (std::size_t i = 0; i < state.unmapped.size(); ++i) // a lock on an instrument folded into the row locks the row
                locked = locked || (unmappedRow[i] == r && ((state.unmapped[i].lockedParts >> slot) & 1u) != 0);

            if (locked)
                part.locks.push_back (keys[static_cast<std::size_t> (r)]);
        }

        for (std::size_t i = 0; i < state.unmapped.size(); ++i)
            if (unmappedRow[i] < 0 && ((state.unmapped[i].lockedParts >> slot) & 1u) != 0)
                part.locks.push_back (state.unmapped[i].key);

        if (const double canonical = fillWheel (fillOfWheel (wheel)); wheel < canonical || wheel > canonical)
            part.fillsWheel = wheel; // a wheel the fill name does not give back

        // A part with a recipe the song carries goes as its recipe AND its rows: the song keeps the result, so a later change of the generator or of the
        // catalogue cannot change it; the recipe is there to go on moving the pad. A recipe whose style the song does not carry could not be read back:
        // the part goes as its rows alone.
        if (recipe.hasStyle() && isDrummerLength (part.length) && styles && styles (recipe.style) != nullptr) // another length is rows only
            part.recipe = recipeSpecOf (recipe, wheel);

        part.rows = rowsOfPart (pattern, state, keys, unmappedRow, slot);

        t.parts.push_back (std::move (part));
    }

    return t;
}

/** What a saved song holds, for the status line (E32.5, D88 point 5, D94). */
struct SavedCount
{
    int recipeParts = 0;                // a recipe alone: the Drummer writes them on load
    int editedParts = 0;                // a recipe and rows: the part has steps the recipe does not give back
    int manualParts = 0;                // rows alone
    std::vector<int> editedSlots;       // the places (0-based, in the song) of the edited parts
};

/** Counts the parts of a song `t` by what they carry. */
inline SavedCount savedCount (const SongFile& t)
{
    SavedCount count;

    for (std::size_t i = 0; i < t.parts.size(); ++i)
    {
        const auto& p = t.parts[i];

        if (p.recipe && p.rows)
        {
            ++count.editedParts;
            count.editedSlots.push_back (static_cast<int> (i));
        }
        else if (p.recipe)
        {
            ++count.recipeParts;
        }
        else
        {
            ++count.manualParts;
        }
    }

    return count;
}

} // namespace trado::songfile
