#pragma once

// The settings of a track that change the notes it plays and travel with a song: rate, direction, rotation, own
// length, swing, track lock, offset, level, note length and choke. The note and the channel do not: they are the destination. A `TrackSettings` is a value of
// those, read from a row of the pattern, applied to one, and stored by an unmapped instrument. No JUCE.

#include "Pattern.h"
#include "Roles.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace trado
{

/** An instrument of a song: the role of a row ("kick", "hat_open", "kick_sub"... the 20 of Roles.h) or, for a row without one, "name:" and its name
    ("name:Cowbell", matched without regard to case). A song does not carry the kit: when it is loaded each instrument goes to the row of this instance that has that
    role or name, and one without a row is kept apart (DrummerState::unmapped). */
inline constexpr const char* kInstrumentNamePrefix = "name:";

/** Is `key` an instrument: one of the 21 roles, or "name:" and 1..kMaxRowNameBytes bytes without control characters? */
inline bool isInstrumentKey (const std::string& key)
{
    if (key.rfind (kInstrumentNamePrefix, 0) == 0)
    {
        const auto name = key.substr (std::char_traits<char>::length (kInstrumentNamePrefix));

        if (name.empty() || name.size() > kMaxRowNameBytes)
            return false;

        return std::none_of (name.begin(), name.end(), [] (char c) { return static_cast<unsigned char> (c) < 32 || c == 127; });
    }

    style::Role r {};
    return style::roleFromName (key, r);
}

/** `choke` of a settings value that does not say: the default group of the instrument's role (hat and open hat share group 1) or none for a row without a role. */
inline constexpr int kChokeOfRole = -1;

struct TrackSettings
{
    int rate = rate::kFollowPattern;
    int direction = direction::kForward;
    int rotation = 0;
    int choke = kChokeOfRole;
    int noteLength = notelen::kFollowGlobal;
    int trackLength = tracklen::kFollowPattern;
    int level = level::kDefault;
    int swing = groove::kFollowGlobalSwing;
    int offset = nudge::kDefaultMs;
    bool locked = false;

    friend bool operator== (const TrackSettings& a, const TrackSettings& b) noexcept
    {
        return a.rate == b.rate && a.direction == b.direction && a.rotation == b.rotation && a.choke == b.choke && a.noteLength == b.noteLength
               && a.trackLength == b.trackLength && a.level == b.level && a.swing == b.swing && a.offset == b.offset && a.locked == b.locked;
    }

    friend bool operator!= (const TrackSettings& a, const TrackSettings& b) noexcept { return ! (a == b); }
};

/** The choke group a row with this role starts with (0 for no role). */
inline int defaultChokeOf (int role) noexcept
{
    return role >= 0 && role < style::kNumRoles ? style::roleDefaults (role).choke : 0;
}

/** The settings of row `row` as they are, with the choke group in `choke` unless it is the one of the row's role, which is written as "of the role" (so a song
    carries what is not the usual and nothing else). */
inline TrackSettings trackSettingsOf (const Pattern& pattern, int row) noexcept
{
    TrackSettings s;
    s.rate = pattern.getTrackRate (row);
    s.direction = pattern.getDirection (row);
    s.rotation = pattern.getRotation (row);
    s.choke = pattern.getChoke (row) == defaultChokeOf (pattern.getRole (row)) ? kChokeOfRole : pattern.getChoke (row);
    s.noteLength = pattern.getTrackNoteLength (row);
    s.trackLength = pattern.getTrackLength (row);
    s.level = pattern.getLevel (row);
    s.swing = pattern.getTrackSwing (row);
    s.offset = pattern.getTrackOffset (row);
    s.locked = pattern.getLocked (row);
    return s;
}

/** Puts `s` on row `row` (a `choke` of kChokeOfRole becomes the group of the row's role). */
inline void applyTrackSettings (Pattern& pattern, int row, const TrackSettings& s) noexcept
{
    pattern.setTrackRate (row, s.rate);
    pattern.setDirection (row, s.direction);
    pattern.setRotation (row, s.rotation);
    pattern.setChoke (row, s.choke == kChokeOfRole ? defaultChokeOf (pattern.getRole (row)) : s.choke);
    pattern.setTrackNoteLength (row, s.noteLength);
    pattern.setTrackLength (row, s.trackLength);
    pattern.setLevel (row, s.level);
    pattern.setTrackSwing (row, s.swing);
    pattern.setTrackOffset (row, s.offset);
    pattern.setLocked (row, s.locked);
}

/** An instrument of a song that no row of this instance carries: it does not sound, and it is kept with its settings and its cells in every part, so
    that opening and saving a song on a small kit does not make it poorer. `key` is the instrument as the song names it: a role ("hat_open") or "name:Cowbell". */
struct UnmappedInstrument
{
    std::string key;
    TrackSettings settings;
    std::uint32_t lockedParts = 0; // the parts whose Drummer lock covers it, a bit per part

    struct PartCells
    {
        int slot = 0;
        std::array<std::uint32_t, kMaxSteps> raw {};
    };

    std::vector<PartCells> parts; // only the parts where it has something, by slot

    friend bool operator== (const UnmappedInstrument& a, const UnmappedInstrument& b) noexcept
    {
        if (a.key != b.key || a.settings != b.settings || a.lockedParts != b.lockedParts || a.parts.size() != b.parts.size())
            return false;

        for (std::size_t i = 0; i < a.parts.size(); ++i)
            if (a.parts[i].slot != b.parts[i].slot || a.parts[i].raw != b.parts[i].raw)
                return false;

        return true;
    }

    friend bool operator!= (const UnmappedInstrument& a, const UnmappedInstrument& b) noexcept { return ! (a == b); }
};

} // namespace trado
