#pragma once

// The songs the Presets panel lists: the factory ones embedded in the binary (songs/factory/*.json,
// cmake/GenerateFactorySongs.cmake) and the user's, `<name>.tradosong` files (JSON, the one song format) in the song folder (…/Trado/Songs/).
// Message thread only: file I/O and allocation; processBlock never calls it.

#include "DrummerState.h"
#include "Library.h"
#include "Pattern.h"
#include "StyleReport.h"
#include "SongFile.h"
#include "SongFileValidate.h"
#include "SongMeta.h"

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace trado::songfile
{

inline constexpr const char* kSongExtension = ".tradosong"; // the one extension of a song file (presets::kSongExtension)
inline constexpr juce::int64 kMaxSongFileBytes = 4 << 20; // 32 manual parts of 32 rows stay near 1 MB

struct SongEntry
{
    SongFile value;                      // valid against the library it was loaded with
    bool fromUser = false;               // a .tradosong of the song folder; false = embedded (factory)
    std::string fileName;                // the factory entry's file name, or the user file's name
    std::string displayName;             // what the list shows: the song's name for a factory one, the file name without the extension for a user one
    juce::File file;                     // the user file (juce::File() for a factory one)
    std::vector<style::Issue> warnings;  // non-fatal findings
};

struct DiscardedSong
{
    std::string fileName;
    bool fromUser = false;
    juce::File file;      // the user file (juce::File() for a factory one)
    std::string reason;   // the first error (path: message), or why the file could not be read
};

struct SongLibrary
{
    std::vector<SongEntry> songs;      // valid ones, factory and user, sorted by name (case-insensitive), the factory one first on a tie
    std::vector<DiscardedSong> discarded;  // invalid ones, with the reason: never loaded, never a crash
};

/** The songs embedded from songs/factory (empty when that folder has none). */
std::vector<style::SourceText> embeddedFactory();

/** Builds the list: every `factory` text, then every *.tradosong directly inside `userDir` (absent folder = factory only; hidden files and
    files over kMaxSongFileBytes are discarded), each parsed and validated (a recipe resolves against the song's own styles only, D119). Never creates `userDir`. */
SongLibrary loadSongs (const std::vector<style::SourceText>& factory, const juce::File& userDir);

/** The factory songs parsed and validated the first time it is called, once per process, plus the user's in `userDir`. */
SongLibrary loadSongs (const juce::File& userDir);

// --- Saving the song as a song  -----------------------------------------------------------------------------------------

/** What the user typed as a song's name, made safe as a file name (presets::sanitiseName) and cut to kMaxNameBytes of UTF-8 at a character
    boundary. Empty if nothing usable is left. */
std::string songNameFrom (const juce::String& typed);

/** The file of song `name` in `dir` (songNameFrom + .tradosong), or juce::File() when the name is unusable. */
juce::File songFile (const juce::File& dir, const juce::String& name);

/** Writes `t` (SongFileWrite.h) as `<t.name>.tradosong` in `dir`, creating the folder; one of that name is replaced. Written to a temporary
    file and moved over, like a song. False when the name is unusable or the write fails. */
bool saveSongFile (const SongFile& t, const juce::File& dir);

/** Writes `t` (SongFileWrite.h) to `file` itself ("Save file…"), anywhere, the same safe way. False if it cannot be written. */
bool writeSongFile (const SongFile& t, const juce::File& file);

struct SavedCount;

/** The styles of the user a saved song may embed: the Drummer panel's library and the folder its user files live in. A recipe that
    uses one of them (a style of `Styles/`, one that replaces a factory id included) carries it in `styles`, so the song needs nothing installed. Without a
    library nothing is embedded. */
struct UserStyles
{
    const style::Library* library = nullptr;
    juce::File dir;
};

/** The whole song (SongFileSave.h songFromPattern; the song embeds the styles its recipes use and the ones it came with, D119) saved as song `typedName` in `dir`. When it is saved
    and `count` is given, it gets what went in (SongFileSave.h savedCount): recipe and manual parts and the recipe parts that will not come back
    as they are. */
bool saveSong (const Pattern& pattern, const drummer::DrummerState& state, const juce::File& dir,
                         const juce::String& typedName, SavedCount* count = nullptr, const UserStyles& user = {}, const SongMeta* meta = nullptr);

/** Part `slot` alone as a song of one part called `typedName` in `dir` ("Save part as song"): its recipe or rows, locks, wheel and groove, and the
    song's own style it uses, if any. False for an unusable name or a slot that is not a part. */
bool savePartAsSong (const Pattern& pattern, const drummer::DrummerState& state, int slot, const juce::File& dir,
                     const juce::String& typedName, SavedCount* count = nullptr, const UserStyles& user = {}, const SongMeta* meta = nullptr);

/** The whole song to `file` itself ("Save file…"), named after the file. False if the name is unusable or the write fails. */
bool saveSongToFile (const Pattern& pattern, const drummer::DrummerState& state, const juce::File& file, SavedCount* count = nullptr,
                     const UserStyles& user = {}, const SongMeta* meta = nullptr);

/** The whole song as the text of a song file, named `name` (Pazo's live snapshot, E78.5, D144): what "Save file…" would write, without writing it. */
std::string songText (const Pattern& pattern, const drummer::DrummerState& state, const std::string& name, const UserStyles& user = {}, const SongMeta* meta = nullptr);

} // namespace trado::songfile
