#pragma once

// The row layout of a pattern as plain data: every row with its settings and its cells in every part, and the Drummer locks of the parts.
// Applying a kit, undoing that and (phase 4) adding or removing rows all go through a Layout. No JUCE; message thread only (it allocates and
// writes the pattern's atomics one by one, like loading a state).

#include "DrummerState.h"
#include "KitRow.h"
#include "Pattern.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace trado::rows
{

/** Everything that belongs to one row. A row of a new layout that comes from nowhere is a default RowData with its note, name, icon and roles. */
struct RowData
{
    int id = kNoRowId;
    int note = kUnassignedNote;
    std::string name;
    IconId icon = IconId::tomLow;
    style::RoleList roles; // the main one first

    bool mute = false, solo = false, hidden = false, locked = false;
    int rate = rate::kFollowPattern, direction = direction::kForward, rotation = 0, choke = 0, noteLength = notelen::kFollowGlobal,
        trackLength = tracklen::kFollowPattern, level = level::kDefault, swing = groove::kFollowGlobalSwing,
        offset = nudge::kDefaultMs, // the track's time offset in ms
        channel = trkchan::kFollow; // the track's own MIDI channel, 0 = the instance's

    std::vector<std::uint32_t> cells = std::vector<std::uint32_t> (static_cast<std::size_t> (kNumPatterns * kMaxSteps), cell::kDefault); // [slot * kMaxSteps + step]

    /** Does any part have a step on in this row? */
    bool hasSteps() const noexcept
    {
        return std::any_of (cells.begin(), cells.end(), [] (std::uint32_t c) { return (c & cell::kOnBit) != 0; });
    }
};

struct Layout
{
    std::vector<RowData> rows;                                // the active rows, in grid order
    std::array<std::uint32_t, kNumPatterns> drummerLocks {};  // DrummerState::locks, bit r = rows[r]

    bool operator== (const Layout& o) const noexcept;
};

/** Copies the active rows of `pattern` (and the Drummer locks when `state` is given). */
inline Layout capture (const Pattern& pattern, const drummer::DrummerState* state = nullptr)
{
    Layout layout;

    for (int r = 0, n = pattern.getNumRows(); r < n; ++r)
    {
        RowData d;
        d.id = pattern.getRowId (r);
        d.note = pattern.getNote (r);
        d.name = pattern.getRowName (r);
        d.icon = pattern.getRowIcon (r);
        d.roles = pattern.getRoles (r);
        d.mute = pattern.getMute (r);
        d.solo = pattern.getSolo (r);
        d.hidden = pattern.getHidden (r);
        d.locked = pattern.getLocked (r);
        d.rate = pattern.getTrackRate (r);
        d.direction = pattern.getDirection (r);
        d.rotation = pattern.getRotation (r);
        d.choke = pattern.getChoke (r);
        d.noteLength = pattern.getTrackNoteLength (r);
        d.trackLength = pattern.getTrackLength (r);
        d.level = pattern.getLevel (r);
        d.swing = pattern.getTrackSwing (r);
        d.offset = pattern.getTrackOffset (r);
        d.channel = pattern.getTrackChannel (r);

        for (int slot = 0; slot < kNumPatterns; ++slot)
            for (int s = 0; s < kMaxSteps; ++s)
                d.cells[static_cast<std::size_t> (slot * kMaxSteps + s)] = pattern.getRawAt (slot, r, s);

        layout.rows.push_back (std::move (d));
    }

    if (state != nullptr)
        layout.drummerLocks = state->locks;

    return layout;
}

inline bool Layout::operator== (const Layout& o) const noexcept
{
    if (rows.size() != o.rows.size() || drummerLocks != o.drummerLocks)
        return false;

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto& a = rows[i];
        const auto& b = o.rows[i];

        if (a.id != b.id || a.note != b.note || a.name != b.name || a.icon != b.icon || a.roles != b.roles || a.mute != b.mute || a.solo != b.solo
            || a.hidden != b.hidden || a.locked != b.locked || a.rate != b.rate || a.direction != b.direction || a.rotation != b.rotation || a.choke != b.choke
            || a.noteLength != b.noteLength || a.trackLength != b.trackLength || a.level != b.level || a.swing != b.swing || a.offset != b.offset || a.channel != b.channel
            || a.cells != b.cells)
            return false;
    }

    return true;
}

/** Makes `pattern` look like `layout` (and the Drummer locks, when `state` is given): the number of rows, every row's settings and cells, and the
    reserved rows past them back to a new instance's blank. Selected part, part lengths, groove and everything global stay. 1..kMaxRows rows. */
inline void restore (Pattern& pattern, const Layout& layout, drummer::DrummerState* state = nullptr)
{
    const int n = std::min (static_cast<int> (layout.rows.size()), kMaxRows);

    if (n < 1)
        return;

    for (int r = 0; r < kMaxRows; ++r) // ids and roles are unique: clear them first so the order of the writes does not matter
    {
        pattern.setRowId (r, kNoRowId);
        pattern.setRole (r, Pattern::kNoRole);
    }

    const RowData blank;

    for (int r = 0; r < kMaxRows; ++r)
    {
        const auto& d = r < n ? layout.rows[static_cast<std::size_t> (r)] : blank;
        pattern.setRowId (r, d.id);
        pattern.setNote (r, std::min (std::max (d.note, 0), 127));
        pattern.setRowName (r, d.name);
        pattern.setRowIcon (r, d.icon);
        pattern.setRoles (r, d.roles);
        pattern.setMute (r, d.mute);
        pattern.setSolo (r, d.solo);
        pattern.setHidden (r, d.hidden);
        pattern.setLocked (r, d.locked);
        pattern.setTrackRate (r, d.rate);
        pattern.setDirection (r, d.direction);
        pattern.setRotation (r, d.rotation);
        pattern.setChoke (r, d.choke);
        pattern.setTrackNoteLength (r, d.noteLength);
        pattern.setTrackLength (r, d.trackLength);
        pattern.setLevel (r, d.level);
        pattern.setTrackSwing (r, d.swing);
        pattern.setTrackOffset (r, d.offset);
        pattern.setTrackChannel (r, d.channel);

        for (int slot = 0; slot < kNumPatterns; ++slot)
            for (int s = 0; s < kMaxSteps; ++s)
                pattern.setRawAt (slot, r, s, d.cells[static_cast<std::size_t> (slot * kMaxSteps + s)]);
    }

    pattern.setNumRows (n);

    if (state != nullptr)
        state->locks = layout.drummerLocks;
}

// --- Applying a kit ---------------------------------------------------------------------------------------------------------------

/** What applying a kit would do. */
struct KitPlan
{
    Layout layout;               // the pattern after the kit
    std::vector<int> dropped;    // rows of the pattern now (indices) that the kit does not keep and that hold steps: they would be lost
    int removedEmpty = 0;        // rows that go away without anything in them
    std::vector<int> merged;     // rows of the pattern now that share a role with a row of the kit that another one takes over: their steps go into it
};

inline bool sameNameIgnoringCase (const std::string& a, const std::string& b)
{
    return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (char x, char y) { return std::tolower (static_cast<unsigned char> (x)) == std::tolower (static_cast<unsigned char> (y)); });
}

/** The pattern as the rows of `kit` make it. A row of the kit takes over the pattern's row that carries its main role (its steps, settings, id and
    Drummer locks stay; a row that has it as its main role goes before one that has it among others), or else the row of the first of its other roles that
    has one, or, for a row without a role, the row without one that has the same name; any other kit row is a new, empty one.
    A row of the pattern left over that shares a role with a kit row is MERGED into it, step by step (cell::stronger, in the order of the kit row's
    list; the settings and locks are those of the row that stays, D122). The other rows the kit has no place for are dropped: `dropped` lists those
    that hold steps, so the caller can ask before applying.
    The kit's note, name, icon and roles replace the row's. An id is the row's own, or for a new row the one of its main role's default row (so a
    preset finds "the kick" in any kit), or else the first free one. 1..kMaxRows rows; an empty or longer kit gives an unchanged layout. */
inline KitPlan planKit (const Pattern& pattern, const std::vector<KitRow>& kit, const drummer::DrummerState* state = nullptr)
{
    KitPlan plan;
    plan.layout = capture (pattern, state);

    if (kit.empty() || static_cast<int> (kit.size()) > kMaxRows)
        return plan;

    const auto old = plan.layout;
    std::vector<int> source (kit.size(), -1);
    std::vector<bool> taken (old.rows.size(), false);

    // Every kit row first looks for the row of its main role, and only then for those of its other roles: a kit that splits a row of several roles gives
    // its steps to the row of the main one, whatever the order of the kit.
    const auto take = [&] (std::size_t i, auto&& matches)
    {
        for (std::size_t j = 0; j < old.rows.size() && source[i] < 0; ++j)
            if (! taken[j] && matches (old.rows[j].roles))
            {
                source[i] = static_cast<int> (j);
                taken[j] = true;
            }
    };

    for (std::size_t i = 0; i < kit.size(); ++i) // by main role
        if (! kit[i].roles.empty())
            take (i, [&kit, i] (const style::RoleList& r) { return r.primary() == kit[i].roles.primary(); });

    for (std::size_t i = 0; i < kit.size(); ++i)
        if (! kit[i].roles.empty())
            take (i, [&kit, i] (const style::RoleList& r) { return r.contains (kit[i].roles.primary()); });

    for (std::size_t i = 0; i < kit.size(); ++i) // by its other roles, in order
        for (const int role : kit[i].roles)
            take (i, [role] (const style::RoleList& r) { return r.contains (role); });

    for (std::size_t i = 0; i < kit.size(); ++i) // rows without a role, by name
    {
        if (! kit[i].roles.empty() || source[i] >= 0)
            continue;

        for (std::size_t j = 0; j < old.rows.size(); ++j)
            if (! taken[j] && old.rows[j].roles.empty() && sameNameIgnoringCase (old.rows[j].name, kit[i].name))
            {
                source[i] = static_cast<int> (j);
                taken[j] = true;
                break;
            }
    }

    // The rows left over that share a role with a kit row go into it (the first of their roles the kit has decides which).
    std::vector<std::vector<int>> mergedInto (kit.size());

    for (std::size_t j = 0; j < old.rows.size(); ++j)
        for (const int role : old.rows[j].roles)
        {
            if (taken[j])
                break;

            for (std::size_t i = 0; i < kit.size(); ++i)
                if (source[i] >= 0 && kit[i].roles.contains (role))
                {
                    mergedInto[i].push_back (static_cast<int> (j));
                    plan.merged.push_back (static_cast<int> (j));
                    taken[j] = true;
                    break;
                }
        }

    for (std::size_t j = 0; j < old.rows.size(); ++j)
    {
        if (taken[j])
            continue;

        if (old.rows[j].hasSteps())
            plan.dropped.push_back (static_cast<int> (j));
        else
            ++plan.removedEmpty;
    }

    plan.layout.rows.clear();
    plan.layout.drummerLocks.fill (0);

    for (std::size_t i = 0; i < kit.size(); ++i)
    {
        RowData d;

        if (source[i] >= 0)
        {
            d = old.rows[static_cast<std::size_t> (source[i])];

            for (int slot = 0; slot < kNumPatterns; ++slot)
                if (((old.drummerLocks[static_cast<std::size_t> (slot)] >> source[i]) & 1u) != 0)
                    plan.layout.drummerLocks[static_cast<std::size_t> (slot)] |= 1u << i;
        }

        // The first place in the kit row's list of a role the old row `j` has: the order of the merge.
        const auto place = [&] (int j)
        {
            int first = style::kNumRoles;

            for (const int role : old.rows[static_cast<std::size_t> (j)].roles)
                if (const int at = kit[i].roles.indexOf (role); at >= 0)
                    first = std::min (first, at);

            return first;
        };

        auto& others = mergedInto[i];
        std::stable_sort (others.begin(), others.end(), [&place] (int a, int b) { return place (a) < place (b); });

        for (const int j : others)
            for (std::size_t c = 0; c < d.cells.size(); ++c)
                d.cells[c] = cell::stronger (d.cells[c], old.rows[static_cast<std::size_t> (j)].cells[c]);

        d.note = kit[i].out;
        d.name = kit[i].name;
        d.icon = kit[i].icon;
        d.roles = kit[i].roles;
        d.channel = kit[i].channel; // the kit says where the row's sound is: its own channel, or the instance's

        if (source[i] < 0 && ! kit[i].roles.empty()) // a new row starts in the choke group of its main piece (CH and OH: 1)
            d.choke = style::roleDefaults (kit[i].roles.primary()).choke;

        plan.layout.rows.push_back (std::move (d));
    }

    // Ids of the new rows, once the kept ones are known.
    const auto idInUse = [&plan] (int id)
    {
        return std::any_of (plan.layout.rows.begin(), plan.layout.rows.end(), [id] (const RowData& r) { return r.id == id; });
    };

    for (std::size_t i = 0; i < kit.size(); ++i)
    {
        auto& d = plan.layout.rows[i];

        if (source[i] >= 0)
            continue;

        int id = kNoRowId;

        if (! kit[i].roles.empty())
        {
            const int roleId = style::roleDefaults (kit[i].roles.primary()).id;

            if (! idInUse (roleId))
                id = roleId;
        }

        for (int candidate = kFirstFreeRowId; id == kNoRowId && candidate <= kMaxRowId; ++candidate)
            if (! idInUse (candidate))
                id = candidate;

        d.id = id;
    }

    return plan;
}

// --- Adding and removing rows ------------------------------------------------------------------------------------------------------

/** A new empty row for `layout`: the first free id from kFirstFreeRowId, the note after the highest one the rows play (clamped to 127), no name (the
    grid says "Row n"), the generic icon and no piece. */
inline RowData newRow (const Layout& layout)
{
    RowData d;
    int highest = -1;

    for (const auto& r : layout.rows)
        highest = std::max (highest, r.note);

    d.note = highest < 0 ? kUnassignedNote : std::min (127, highest + 1);

    for (int id = kFirstFreeRowId; id <= kMaxRowId; ++id)
        if (std::none_of (layout.rows.begin(), layout.rows.end(), [id] (const RowData& r) { return r.id == id; }))
        {
            d.id = id;
            break;
        }

    return d;
}

/** Puts `row` at place `index` (0 .. number of rows; later rows move down one place, and with them the Drummer locks). False, nothing changed, if
    the layout is full, the place is out of range or the id is taken. */
inline bool insertRow (Layout& layout, int index, RowData row)
{
    const int n = static_cast<int> (layout.rows.size());

    if (n >= kMaxRows || index < 0 || index > n || ! isValidRowId (row.id)
        || std::any_of (layout.rows.begin(), layout.rows.end(), [&row] (const RowData& r) { return r.id == row.id; }))
        return false;

    for (const int role : row.roles)
        for (auto& r : layout.rows)
            r.roles.remove (role); // a piece is on one row at most

    layout.rows.insert (layout.rows.begin() + index, std::move (row));

    for (auto& mask : layout.drummerLocks)
    {
        const std::uint64_t m = mask;
        const std::uint64_t below = m & ((std::uint64_t { 1 } << index) - 1u);
        mask = static_cast<std::uint32_t> (below | ((m >> index) << (index + 1)));
    }

    return true;
}

/** The row an instrument of a song that no row carries would be: its role or name, its settings, its cells in every part and its Drummer locks. The id is the
    role's usual one when it is free, else the first free one; the note is the destination, so it is the one after the highest, as in a new row. */
inline RowData rowForUnmapped (const Layout& layout, const UnmappedInstrument& u)
{
    RowData d = newRow (layout);
    style::Role role {};
    const bool hasRole = style::roleFromName (u.key, role);

    if (hasRole)
    {
        const auto defaults = style::roleDefaults (role);
        d.roles = static_cast<int> (role);
        d.icon = defaults.icon;
        d.name = defaults.label;

        if (std::none_of (layout.rows.begin(), layout.rows.end(), [&defaults] (const RowData& r) { return r.id == defaults.id; }))
            d.id = defaults.id;
    }
    else
    {
        d.name = u.key.substr (std::char_traits<char>::length (kInstrumentNamePrefix));
    }

    d.rate = u.settings.rate;
    d.direction = u.settings.direction;
    d.rotation = u.settings.rotation;
    d.choke = u.settings.choke == kChokeOfRole ? defaultChokeOf (d.roles.primary()) : u.settings.choke;
    d.noteLength = u.settings.noteLength;
    d.trackLength = u.settings.trackLength;
    d.level = u.settings.level;
    d.swing = u.settings.swing;
    d.offset = u.settings.offset;
    d.locked = u.settings.locked;

    for (const auto& part : u.parts)
        for (int s = 0; s < kMaxSteps; ++s)
            d.cells[static_cast<std::size_t> (part.slot * kMaxSteps + s)] = part.raw[static_cast<std::size_t> (s)];

    return d;
}

/** Takes row `index` out (the rows below move up one place, and with them the Drummer locks). False, nothing changed, if it is the only row or the
    place is out of range. */
inline bool removeRow (Layout& layout, int index)
{
    const int n = static_cast<int> (layout.rows.size());

    if (n <= 1 || index < 0 || index >= n)
        return false;

    layout.rows.erase (layout.rows.begin() + index);

    for (auto& mask : layout.drummerLocks)
    {
        const std::uint64_t m = mask;
        const std::uint64_t below = m & ((std::uint64_t { 1 } << index) - 1u);
        mask = static_cast<std::uint32_t> (below | ((m >> (index + 1)) << index));
    }

    return true;
}

/** Puts the musical track settings of every active row back to a new instance's (bugs 18 and 19): rate, direction, rotation, length and swing follow the pattern or
    sit at their default, and the row is unlocked. What belongs to the instrument's setup stays, like the rows themselves (id, note, name, icon, role): the MIDI
    channel, the level, the choke group, the note length and the offset of each track, and mute, solo and hidden. Message thread only. */
inline void resetTrackSettings (Pattern& pattern)
{
    for (int r = 0, n = pattern.getNumRows(); r < n; ++r)
    {
        pattern.setLocked (r, false);
        pattern.setTrackRate (r, rate::kFollowPattern);
        pattern.setDirection (r, direction::kForward);
        pattern.setRotation (r, 0);
        pattern.setTrackLength (r, tracklen::kFollowPattern);
        pattern.setTrackSwing (r, groove::kFollowGlobalSwing);
    }
}

} // namespace trado::rows
