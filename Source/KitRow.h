#pragma once

// One row of a note map (a kit, D70): the note it plays, its name, its icon, the Drummer roles it carries and, optionally, its MIDI channel. No JUCE.

#include "IconId.h"
#include "Roles.h"

#include <string>

namespace trado
{

struct KitRow
{
    int out = 0;                  // the MIDI note it plays, 0..127
    std::string name;             // the grid label (never empty once read: a row without one is named after its role or its place)
    IconId icon = IconId::tomLow; // one of the row icons (IconId.h)
    style::RoleList roles;        // the Drummer roles it plays, the main one first; empty: a row the Drummer does not play
    int channel = 0;              // the row's own MIDI channel 1..16, or 0 = the instance's output channel

    bool operator== (const KitRow& o) const noexcept { return out == o.out && name == o.name && icon == o.icon && roles == o.roles && channel == o.channel; }
    bool operator!= (const KitRow& o) const noexcept { return ! (*this == o); }
};

} // namespace trado
