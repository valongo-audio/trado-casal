#include "check.h"

#include "Roles.h"

#include <string>

using namespace trado;
using namespace trado::style;

TEST (roles_map_to_the_expected_rows)
{
    Role r {};

    CHECK (roleFromName ("kick", r) && roleRow (r) == 0);
    CHECK (roleFromName ("snare", r) && roleRow (r) == 1);
    CHECK (roleFromName ("rim", r) && roleRow (r) == 2);
    CHECK (roleFromName ("clap", r) && roleRow (r) == 3);
    CHECK (roleFromName ("hat", r) && roleRow (r) == 4 && std::string (kVoices[4].label) == "CH");
    CHECK (roleFromName ("hat_open", r) && roleRow (r) == 5 && std::string (kVoices[5].label) == "OH");
    CHECK (roleFromName ("ride", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Ride");
    CHECK (roleFromName ("crash", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Crash");
    CHECK (roleFromName ("tom1", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Tom H");
    CHECK (roleFromName ("tom2", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Tom HM");
    CHECK (roleFromName ("tom3", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Tom LM");
    CHECK (roleFromName ("tom4", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Tom L");
    CHECK (roleFromName ("tom5", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Tom HF");
    CHECK (roleFromName ("tom6", r) && std::string (kVoices[static_cast<std::size_t> (roleRow (r))].label) == "Tom LF");
}

TEST (roles_are_a_bijection_with_the_rows)
{
    bool rowSeen[kDefaultRows] = {};

    for (int i = 0; i < kNumDrumRoles; ++i)
    {
        const auto role = static_cast<Role> (i);
        const int row = roleRow (role);

        CHECK (row >= 0 && row < kDefaultRows);
        CHECK (! rowSeen[row]);
        rowSeen[row] = true;
        CHECK (roleOfRow (row) == role);

        Role back {};
        CHECK (roleFromName (roleName (role), back) && back == role);
    }

    Role cowbell {};

    // The layers  have no row in a new instance, a default id of their own (200-206) and a name that parses.
    for (int i = kNumDrumRoles; i < kNumRoles; ++i)
    {
        const auto role = static_cast<Role> (i);
        Role back {};
        CHECK (roleRow (role) == -1 && roleDefaults (role).id == kFirstLayerRowId + (i - kNumDrumRoles));
        CHECK (roleFromName (roleName (role), back) && back == role);
    }

    CHECK (kNumRoles == 21);
    CHECK (roleFromName ("cowbell", cowbell) && cowbell == Role::cowbell && static_cast<int> (cowbell) == kNumRoles - 1 && roleDefaults (cowbell).id == 206 && roleDefaults (cowbell).choke == 0
           && roleDefaults (cowbell).icon == IconId::rimshot && std::string (roleDefaults (cowbell).label) == "Cowbell" && pieceOfRole (cowbell) == Piece::perc); // D136
}

TEST (unknown_role_names_are_rejected_without_touching_the_output)
{
    Role r = Role::ride;

    CHECK (! roleFromName ("", r));
    CHECK (! roleFromName ("Kick", r));
    CHECK (! roleFromName ("tom7", r));
    CHECK (! roleFromName ("tom0", r));
    CHECK (! roleFromName ("hihat", r)); // a piece, not a role
    CHECK (! roleFromName ("hat ", r));
    CHECK (r == Role::ride);
}

TEST (hand_roles_are_everything_but_the_kick)
{
    int hands = 0;

    for (int i = 0; i < kNumRoles; ++i)
        hands += isHandRole (static_cast<Role> (i)) ? 1 : 0;

    CHECK (hands == kNumRoles - 1);
    CHECK (! isHandRole (Role::kick));
    CHECK (isHandRole (Role::hat) && isHandRole (Role::tom6));
}

TEST (pieces_group_the_roles)
{
    Piece p {};

    CHECK (pieceFromName ("hihat", p) && p == Piece::hihat);
    CHECK (pieceRoleMask (Piece::hihat) == (roleBit (Role::hat) | roleBit (Role::hatOpen) | roleBit (Role::shaker)));
    CHECK (pieceFromName ("toms", p) && p == Piece::toms);
    CHECK (pieceRoleMask (Piece::toms)
           == (roleBit (Role::tom1) | roleBit (Role::tom2) | roleBit (Role::tom3) | roleBit (Role::tom4) | roleBit (Role::tom5) | roleBit (Role::tom6)));
    CHECK (pieceRoleMask (Piece::kick) == (roleBit (Role::kick) | roleBit (Role::kickSub)));
    CHECK (pieceRoleMask (Piece::snare) == (roleBit (Role::snare) | roleBit (Role::snareAlt)));
    CHECK (pieceRoleMask (Piece::clap) == (roleBit (Role::clap) | roleBit (Role::clapRoom) | roleBit (Role::clapClick)));
    CHECK (pieceFromName ("perc", p) && p == Piece::perc && pieceRoleMask (Piece::perc) == (roleBit (Role::perc) | roleBit (Role::cowbell)));
    CHECK (pieceRoleMask (Piece::ride) == roleBit (Role::ride));
    CHECK (! pieceFromName ("hat", p));
    CHECK (! pieceFromName ("tom1", p));
    CHECK (! pieceFromName ("", p));

    // Every role belongs to exactly one piece.
    std::uint32_t all = 0;
    int total = 0;

    for (int i = 0; i < kNumPieces; ++i)
    {
        const auto mask = pieceRoleMask (static_cast<Piece> (i));
        CHECK ((all & mask) == 0);
        all |= mask;

        for (int b = 0; b < kNumRoles; ++b)
            total += (mask >> b) & 1u;
    }

    CHECK (all == (1u << kNumRoles) - 1u);
    CHECK (total == kNumRoles);
}
