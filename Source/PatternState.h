#pragma once

#include "DrummerState.h"
#include "KitRow.h"
#include "Pattern.h"
#include "TrackSettings.h"

#include <juce_core/juce_core.h>

#include <vector>

/** Saving and loading a Pattern and its Drummer state for getStateInformation / setStateInformation: one line of UTF-8 XML,
    `<TRADO version="1">`. Every attribute, its range and what it defaults to when absent: docs/SPEC.md §6. The rows (1 to kMaxRows, in grid order)
    are `<ROW>` elements with their own id, name, icon, role and settings (D70), and every part with a groove of its own (pattern rate included, D85) has a `<GROOVE slot>` (D84); the cells of the other parts and every preset name a row by its id,
    not by its place. Loading publishes the cells in one pass and never regenerates them or touches the undo history. An invalid value anywhere, a repeated or out-of-range
    PATTERN slot, or two DRUMMER elements rejects the WHOLE state and leaves the current one untouched. States from version `kMinVersion`..`kVersion` migrate forward step-by-step (D132);
    versions below `kMinVersion` or above `kVersion` are rejected.

    Both functions allocate: call them from the message thread only (which is what hosts do). */
namespace trado::state
{

inline constexpr int kMinVersion = 1; // clean v1 baseline; future schema bumps migrate forward from v1 -> v2 ->...
inline constexpr int kVersion = 3;    // clean v1 baseline (includes rows, per-part groove/rate/recipe, step/track offsets, embedded song styles, multi-role rows, current song, gendensity, and CC lanes); v2 adds `songMode` and the parts' `bars`; v3 adds `linkSend` (Send to Casal)

/** The version of the kits (reset to v1 baseline with rows, roles, icons, and optional per-row channels). */
inline constexpr int kKitVersion = 1;

/** One forward-migration step that transforms a valid `<TRADO>` state XML from `fromVersion` to `fromVersion + 1`.
    Returning false aborts migration and rejects the state. */
using MigrationStep = bool (*) (juce::XmlElement& xml, int fromVersion);

/** Migrates a `<TRADO>` XML document forward step-by-step from its current `version` up to `targetVersion`.
    Rejects documents with a wrong root tag or a version outside `[kMinVersion, targetVersion]`.
    When `step` is nullptr, uses the built-in migration table (v1 -> v2: `songMode` 0, E61.7; v2 -> v3: `linkSend` 1, E61.11). */
bool migrateStateXml (juce::XmlElement& xml, int targetVersion = kVersion, MigrationStep step = nullptr);

/** The longest name a kit may carry (the same as a preset's name, presets::kMaxNameLength). */
inline constexpr int kMaxKitNameLength = 48;

/** Replaces the contents of `dest` with the serialised pattern and Drummer state. */
void write (const Pattern& pattern, const drummer::DrummerState& drummerState, juce::MemoryBlock& dest);

/** Same, without a Drummer state (no DRUMMER element: it loads as the default). */
void write (const Pattern& pattern, juce::MemoryBlock& dest);

/** Loads a pattern and the Drummer state from `data`. Returns false, leaving both untouched, if the data is not a valid state
    (an invalid DRUMMER element or unsupported version included). On success the new cells are published in one pass over the grid; a state without DRUMMER
    resets `drummerState` to the default. When `errorOut` is non-null, receives a concise failure reason on rejection. */
bool read (Pattern& pattern, drummer::DrummerState& drummerState, const void* data, int sizeInBytes, juce::String* errorOut = nullptr);

/** Same, ignoring the Drummer state (it is still validated: an invalid one rejects the state). */
bool read (Pattern& pattern, const void* data, int sizeInBytes);

/** The cells of one row element (the attributes steps, vel, chance, rep, acc, flam, cond, ofs and clk; the id is not read) as Pattern stores them,
    with the very rules the project state is loaded with: an absent attribute gives the defaults. Returns false (`out` unspecified) if a value is invalid.
    The rows of a song (SongFile.h, D94) are read with it, so a song and the project hold cells the same way. */
bool parseRowCells (const juce::XmlElement& row, std::array<std::uint32_t, kMaxSteps>& out);

/** The other way round: writes the cell attributes of a row element for 64 cells as Pattern stores them (steps, vel, chance, rep, acc, flam, cond, ofs when
    the row has one and clk when a cell is locked; the id is not written). A song saves its rows with it (D94), so parseRowCells reads back the very same cells. */
void writeRowCells (juce::XmlElement& row, const std::array<std::uint32_t, kMaxSteps>& raw);

/** The settings of a track as the attributes of a `<ROW>` (rate, dir, rot, choke, len, tracklen, level, swing, offset and lock), the way a song and the
    project carry the settings of an instrument that no row has. Absent attributes are the settings of a new track (`choke` absent: the group of the role,
    kChokeOfRole). Returns false (`out` unspecified) if a value is invalid, with the very ranges the project is read with. */
bool parseTrackSettings (const juce::XmlElement& e, TrackSettings& out);

/** The other way round: sets on `e` the attributes of the settings that are not those of a new track. */
void writeTrackSettings (juce::XmlElement& e, const TrackSettings& s);

/** A kit  is a note map: the rows of a kit (1 to kMaxRows, in grid order) and the output channel.
    `<TRADOKIT version="1" name="..." channel="1"><ROW out="36" name="Kick" icon="kick" role="kick"/>...`. "out" is required (0-127); "name" defaults to
    the label of the role, or "Row n"; "icon" (IconId.h: kick, snare, ..., ride) to the role's, or tomLow; "role" (Roles.h: kick, hat_open, tom3...)
    to none, and a role is on one row at most. "channel" is optional (a kit without it keeps the channel) and "name" is only written by hand in the
    factory kits (a user's kit is named by its file). A kit never touches steps; applying one rearranges the rows (Rows.h planKit). */
void writeKit (const Pattern& pattern, juce::MemoryBlock& dest);

/** A kit as read, before it is applied. */
struct Kit
{
    juce::String name;          // empty when the file carries none
    int channel = 0;            // 1-16, or 0 when the file carries none
    std::vector<KitRow> rows;   // 1..kMaxRows
};

/** Reads a kit without applying it. Returns false (`out` unspecified) if the data is not a valid version-1 kit. The only kit reader: user kits
    and factory kits both go through it. */
bool parseKit (const void* data, int sizeInBytes, Kit& out);

/** Applies a kit (rows and channel) without asking: the rows the kit has no place for go away with their steps (Rows.h planKit says which beforehand).
    Returns false, leaving everything untouched, if the data is not a valid version-1 kit. */
bool readKit (Pattern& pattern, const void* data, int sizeInBytes);

} // namespace trado::state
