#pragma once

// Drummer: the 21 roles of a style (14 of the drum kit, 7 layers) and the 9 kit pieces that group them. No JUCE.
// A role is a piece of the kit a style talks about. A grid row may carry roles (Pattern::getRoles, D70; several since D122) and then the Drummer writes
// them there; a row without a role is never touched by the Drummer. The row a role has in a new instance is the one of DrumMap.h's kVoices (RoleInfo::row).

#include "DrumMap.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace trado::style
{

enum class Role : int
{
    kick, snare, rim, clap, hat, hatOpen, ride, crash, tom1, tom2, tom3, tom4, tom5, tom6,
    // the layers. They have no row in a new instance: a kit (or the row menu) gives them one.
    kickSub, snareAlt, clapRoom, clapClick, shaker, perc,
    // added at the end (only new roles go at the end, songs name them). The cowbell has the row id 206, the choke group 0 and the piece perc.
    cowbell
};

inline constexpr int kNumRoles = 21;
/** The first 14 roles are the rows of kVoices; the rest (the layers) have none. */
inline constexpr int kNumDrumRoles = 14;

struct RoleInfo
{
    const char* name; // as written in the JSON
    int row;          // the row of kVoices that carries it in a new instance (-1 for a layer: a new instance has no row for it)
    int note;         // GM note that row must have (checked at compile time; -1 for a layer)
};

/** Indexed by Role. tom1 is the highest tom (Tom H), tom6 the lowest (Tom LF). */
inline constexpr std::array<RoleInfo, kNumRoles> kRoles { {
    { "kick",     0,  36 },
    { "snare",    1,  38 },
    { "rim",      2,  37 },
    { "clap",     3,  39 },
    { "hat",      4,  42 },  // CH
    { "hat_open", 5,  46 },  // OH
    { "ride",     13, 51 },
    { "crash",    12, 49 },
    { "tom1",     11, 50 },  // Tom H
    { "tom2",     10, 48 },  // Tom HM
    { "tom3",     9,  47 },  // Tom LM
    { "tom4",     8,  45 },  // Tom L
    { "tom5",     7,  43 },  // Tom HF
    { "tom6",     6,  41 },  // Tom LF
    { "kick_sub",   -1, -1 },
    { "snare_alt",  -1, -1 },
    { "clap_room",  -1, -1 },
    { "clap_click", -1, -1 },
    { "shaker",     -1, -1 },
    { "perc",       -1, -1 },
    { "cowbell",    -1, -1 },
} };

/** What a row that carries a role starts with. The first row id the layers take is kFirstLayerRowId (Pattern.h keeps the free ids above them). */
inline constexpr int kFirstLayerRowId = 200;

struct RoleDefaults
{
    int id;           // the row id a row of this role takes when it is created (the GM note of the drum roles; 200-206 for the layers)
    int choke;        // its starting choke group
    IconId icon;
    const char* label;
};

constexpr RoleDefaults roleDefaults (Role r) noexcept
{
    const auto& info = kRoles[static_cast<std::size_t> (r)];

    if (info.row >= 0)
    {
        const auto& v = kVoices[static_cast<std::size_t> (info.row)];
        return { v.note, v.choke, v.icon, v.label };
    }

    switch (r)
    {
        case Role::kickSub:   return { kFirstLayerRowId + 0, 0, IconId::kick, "Kick Sub" };
        case Role::snareAlt:  return { kFirstLayerRowId + 1, 0, IconId::snare, "Snare Alt" };
        case Role::clapRoom:  return { kFirstLayerRowId + 2, 0, IconId::clap, "Clap Room" };
        case Role::clapClick: return { kFirstLayerRowId + 3, 0, IconId::clap, "Clap Click" };
        case Role::shaker:    return { kFirstLayerRowId + 4, 0, IconId::hatClosed, "Shaker" };
        case Role::cowbell:   return { kFirstLayerRowId + 6, 0, IconId::rimshot, "Cowbell" };
        default:              return { kFirstLayerRowId + 5, 0, IconId::rimshot, "Percussion" };
    }
}
constexpr RoleDefaults roleDefaults (int role) noexcept { return roleDefaults (static_cast<Role> (role)); }

namespace detail
{
constexpr bool rolesMatchDrumMap() noexcept
{
    static_assert (kDefaultRows == kNumDrumRoles, "one drum role per grid row of a new instance");
    std::array<bool, kDefaultRows> seen {};

    for (int i = 0; i < kNumDrumRoles; ++i)
    {
        const auto& r = kRoles[static_cast<std::size_t> (i)];

        if (r.row < 0 || r.row >= kDefaultRows || seen[static_cast<std::size_t> (r.row)]
            || kVoices[static_cast<std::size_t> (r.row)].note != r.note)
            return false;

        seen[static_cast<std::size_t> (r.row)] = true;
    }

    return true;
}
} // namespace detail

static_assert (detail::rolesMatchDrumMap(), "Roles.h and DrumMap.h kVoices disagree (row or note)");

constexpr const RoleInfo& roleInfo (Role r) noexcept { return kRoles[static_cast<std::size_t> (r)]; }
constexpr const char* roleName (Role r) noexcept { return roleInfo (r).name; }
constexpr int roleRow (Role r) noexcept { return roleInfo (r).row; }

/** The role the row `row` of kVoices carries in a new instance (rows are a permutation of the drum roles). */
constexpr Role roleOfRow (int row) noexcept
{
    for (int i = 0; i < kNumDrumRoles; ++i)
        if (kRoles[static_cast<std::size_t> (i)].row == row)
            return static_cast<Role> (i);

    return Role::kick;
}

/** The row of each role in a new instance (-1 for a layer), indexed by Role. */
constexpr std::array<int, kNumRoles> defaultRoleRows() noexcept
{
    std::array<int, kNumRoles> rows {};

    for (int i = 0; i < kNumRoles; ++i)
        rows[static_cast<std::size_t> (i)] = kRoles[static_cast<std::size_t> (i)].row;

    return rows;
}

/** What the strip of a grid row says about its piece (small, under the name) and what the row menu lists. Indexed by Role. */
inline constexpr std::array<const char*, kNumRoles> kRoleShortLabels { "kick", "snare", "rim", "clap", "hat", "hat open", "ride", "crash",
                                                                       "tom 1", "tom 2", "tom 3", "tom 4", "tom 5", "tom 6",
                                                                       "kick sub", "snare alt", "clap room", "clap click", "shaker", "perc", "cowbell" };
inline constexpr std::array<const char*, kNumRoles> kRoleMenuLabels { "Kick", "Snare", "Rim", "Clap", "Closed hat", "Open hat", "Ride", "Crash",
                                                                      "Tom 1 (highest)", "Tom 2", "Tom 3", "Tom 4", "Tom 5", "Tom 6 (lowest)",
                                                                      "Kick Sub", "Snare Alt", "Clap Room", "Clap Click", "Shaker", "Percussion", "Cowbell" };

/** Parses a JSON role name. Returns false (and leaves `out` alone) for an unknown name. */
constexpr bool roleFromName (std::string_view name, Role& out) noexcept
{
    for (int i = 0; i < kNumRoles; ++i)
    {
        if (name == kRoles[static_cast<std::size_t> (i)].name)
        {
            out = static_cast<Role> (i);
            return true;
        }
    }

    return false;
}

/** The roles of a row, in order: the first one is the MAIN role, which gives the row its default name, icon, choke group and id and is the key its
    instrument has in a song. Each role once. An int is a list of that one role, or an empty list when it is not a role (-1: none). */
class RoleList
{
public:
    static constexpr int kNone = -1;

    constexpr RoleList() noexcept = default;
    constexpr RoleList (int role) noexcept { add (role); } // implicit: a row of one role is written like before there were several

    constexpr bool empty() const noexcept { return count == 0; }
    constexpr int size() const noexcept { return count; }
    constexpr int operator[] (int index) const noexcept { return items[static_cast<std::size_t> (index)]; }
    constexpr const std::int8_t* begin() const noexcept { return items.data(); }
    constexpr const std::int8_t* end() const noexcept { return items.data() + count; }

    /** The main role, or kNone. */
    constexpr int primary() const noexcept { return count > 0 ? items[0] : kNone; }

    /** The place of `role` in the list (0 = the main one), or -1. */
    constexpr int indexOf (int role) const noexcept
    {
        for (int i = 0; i < count; ++i)
            if (items[static_cast<std::size_t> (i)] == role)
                return i;

        return -1;
    }

    constexpr bool contains (int role) const noexcept { return indexOf (role) >= 0; }

    /** Adds `role` at the end. False (nothing changed) if it is not a role or is there already. */
    constexpr bool add (int role) noexcept
    {
        if (role < 0 || role >= kNumRoles || contains (role))
            return false;

        items[static_cast<std::size_t> (count++)] = static_cast<std::int8_t> (role);
        return true;
    }

    /** Takes `role` out; the ones after it move up (the next one becomes the main role when it was the first). */
    constexpr void remove (int role) noexcept
    {
        const int at = indexOf (role);

        if (at < 0)
            return;

        for (int i = at; i + 1 < count; ++i)
            items[static_cast<std::size_t> (i)] = items[static_cast<std::size_t> (i + 1)];

        --count;
    }

    /** Bit i = Role i is in the list. */
    constexpr std::uint32_t mask() const noexcept
    {
        std::uint32_t m = 0;

        for (int i = 0; i < count; ++i)
            m |= 1u << items[static_cast<std::size_t> (i)];

        return m;
    }

    friend constexpr bool operator== (const RoleList& a, const RoleList& b) noexcept
    {
        if (a.count != b.count)
            return false;

        for (int i = 0; i < a.count; ++i)
            if (a[i] != b[i])
                return false;

        return true;
    }

    friend constexpr bool operator!= (const RoleList& a, const RoleList& b) noexcept { return ! (a == b); }

private:
    std::array<std::int8_t, kNumRoles> items {};
    int count = 0;
};

/** The roles as a kit and a project write them: the names separated by one space, the main one first ("tom6 tom5"; "" for none). */
inline std::string roleNames (const RoleList& roles)
{
    std::string out;

    for (const int role : roles)
        out += (out.empty() ? "" : " ") + std::string (roleName (static_cast<Role> (role)));

    return out;
}

/** Parses a list as roleNames writes it. False (`out` unspecified) for an empty text, a name that is not a role, a repeated one or a space too many. */
constexpr bool rolesFromNames (std::string_view text, RoleList& out) noexcept
{
    out = {};

    while (true)
    {
        const auto space = text.find (' ');
        Role role {};

        if (! roleFromName (text.substr (0, space), role) || ! out.add (static_cast<int> (role)))
            return false;

        if (space == std::string_view::npos)
            return true;

        text.remove_prefix (space + 1);
    }
}

/** Hand roles are all of them but the kick (SPEC-v3 M5: the kick does not count for playability). */
constexpr bool isHandRole (Role r) noexcept { return r != Role::kick; }

// --- Pieces  -------------------------------------------------------------------------------------------

enum class Piece : int { kick, snare, clap, rim, hihat, ride, crash, toms, perc };

inline constexpr int kNumPieces = 9;

inline constexpr std::array<const char*, kNumPieces> kPieceNames { "kick", "snare", "clap", "rim", "hihat", "ride", "crash", "toms", "perc" };

constexpr const char* pieceName (Piece p) noexcept { return kPieceNames[static_cast<std::size_t> (p)]; }

constexpr bool pieceFromName (std::string_view name, Piece& out) noexcept
{
    for (int i = 0; i < kNumPieces; ++i)
    {
        if (name == kPieceNames[static_cast<std::size_t> (i)])
        {
            out = static_cast<Piece> (i);
            return true;
        }
    }

    return false;
}

constexpr Piece pieceOfRole (Role r) noexcept
{
    switch (r)
    {
        case Role::kick:
        case Role::kickSub:   return Piece::kick;
        case Role::snare:
        case Role::snareAlt:  return Piece::snare;
        case Role::clap:
        case Role::clapRoom:
        case Role::clapClick: return Piece::clap;
        case Role::perc:
        case Role::cowbell:   return Piece::perc;
        case Role::rim:     return Piece::rim;
        case Role::hat:
        case Role::hatOpen:
        case Role::shaker:  return Piece::hihat;
        case Role::ride:    return Piece::ride;
        case Role::crash:   return Piece::crash;
        case Role::tom1:
        case Role::tom2:
        case Role::tom3:
        case Role::tom4:
        case Role::tom5:
        case Role::tom6:    return Piece::toms;
    }

    return Piece::toms;
}

/** Bit i set = Role i belongs to the piece. */
constexpr std::uint32_t pieceRoleMask (Piece p) noexcept
{
    std::uint32_t mask = 0;

    for (int i = 0; i < kNumRoles; ++i)
        if (pieceOfRole (static_cast<Role> (i)) == p)
            mask |= 1u << i;

    return mask;
}

constexpr std::uint32_t roleBit (Role r) noexcept { return 1u << static_cast<int> (r); }

} // namespace trado::style
