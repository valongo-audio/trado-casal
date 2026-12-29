#pragma once

// What keeps a run away from the user's session, shared by the checker and the library inserted into it.

namespace plugincheck
{
// Every version of the Link segment name starts like this (common/LinkBus.h).
inline constexpr char kLinkNamePrefix[] = "/valink";

// Plug-ins under test meet on "<prefix><pid>" instead.
inline constexpr char kIsolatedPrefix[] = "/vltst.";

// Exported by the inserted library, so that the checker can tell that it is in place.
inline constexpr char kIsolationSymbol[] = "pluginCheckIsolation";
} // namespace plugincheck
