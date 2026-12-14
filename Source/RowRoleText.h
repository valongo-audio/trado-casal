#pragma once

#include "Roles.h"

#include <string>

// The words the UI says about the roles of a grid row: the small text under the row name and the lines of the Piece submenu of the row menu. Pure text,
// no JUCE, so the rules are tested. A row of one role (or none) reads as before there were several: no "main" and no warning.

namespace trado::style
{
/** The strip text of a row: every role, the main one first, as their short labels separated by ", " ("tom 6, 5": a label that is "<word> <number>" after one with
    the same word drops the word). "" for a row without roles; the caller says "no piece". */
inline std::string rolesStripText (const RoleList& roles)
{
    std::string out, previousWord;

    for (const int role : roles)
    {
        std::string label = kRoleShortLabels[static_cast<std::size_t> (role)];
        const auto space = label.rfind (' ');
        const bool numbered = space != std::string::npos && space + 1 < label.size() && label.find_first_not_of ("0123456789", space + 1) == std::string::npos;
        const std::string word = numbered ? label.substr (0, space) : std::string();

        if (numbered && word == previousWord)
            label = label.substr (space + 1);

        out += (out.empty() ? "" : ", ") + label;
        previousWord = word;
    }

    return out;
}

/** The first line of the Piece submenu: what choosing a piece does to a row that has several. "" when the row has fewer than two (the list is the same as for a
    row of one piece). */
inline std::string rolesMenuWarning (const RoleList& roles)
{
    return roles.size() < 2 ? std::string() : "Plays " + std::to_string (roles.size()) + " pieces: choosing one leaves only it";
}

/** The mark at the right of a piece in the Piece submenu: "main" for the main role of a row that has several, "" for any other (and for the only role of a row). */
inline const char* roleMenuMark (const RoleList& roles, int role) noexcept
{
    return roles.size() >= 2 && roles.primary() == role ? "main" : "";
}
} // namespace trado::style
