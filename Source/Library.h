#pragma once

#include "Style.h"
#include "StyleReport.h"

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

/** The Drummer style library: factory styles embedded in the binary plus the user folder
    ~/Library/Application Support/Valongo Audio/Trado/Styles/ (*.style and *.json, sub-folders included). Message thread only (file I/O, allocation); never called from processBlock.
    The folder is never created by the plugin. */
namespace trado::style
{

inline constexpr juce::int64 kMaxStyleFileBytes = 256 * 1024;

/** One style text as the loader receives it (a factory entry, or what the loader read from a user file). */
struct SourceText
{
    std::string fileName;         // a user file: its path inside the styles folder, with `/`
    std::string text;
};

struct LibraryEntry
{
    Style style;
    bool fromUser = false;
    bool fromSong = false;        // one of the song's own styles (DrummerState::songStyles, D91): it belongs to the loaded song
    std::string fileName;
    std::string text;             // the JSON the style was read from, as it came (what choosing it copies into the song)
    std::vector<Issue> warnings;  // non-fatal findings of the file
};

struct Discarded
{
    std::string fileName;
    bool fromUser = false;
    std::string reason;           // first error (path: message), or why the file could not be read
    std::vector<Issue> issues;    // the whole report, when the file was parsed
};

struct Library
{
    std::vector<LibraryEntry> styles;    // valid styles, sorted by name (case-insensitive), then id
    std::vector<Discarded> discarded;    // rejected files, with the reason
    std::vector<std::string> notices;    // e.g. a user style replacing a factory one

    const LibraryEntry* find (const std::string& id) const;
};

/** ~/Library/Application Support/Valongo Audio/Trado/Styles on macOS. */
juce::File defaultUserDirectory();

/** The styles embedded from the styles folder (empty when that folder has none). */
std::vector<SourceText> embeddedFactory();

/** Builds the library: `factory` first, then every *.style and *.json file inside `userDir` and its sub-folders, in the order of their relative paths, which
    name them (absent or empty folder = factory only; other files and hidden files and folders are ignored; files over kMaxStyleFileBytes are discarded). A valid user style with the id of an
    earlier one replaces it (notice); an invalid one is discarded and the earlier one stays. Never creates `userDir`. */
Library loadLibrary (const std::vector<SourceText>& factory, const juce::File& userDir);

/** The embedded factory styles alone, parsed and validated the first time it is called (once per process). What the factory songs are
    checked against (D86: a factory song only names factory styles). */
const Library& factoryLibrary();

/** `text` as the compact JSON a song carries a style as; `text` itself if it is not JSON. Message thread only. */
std::string compactStyleText (const std::string& text);

/** The text of the embedded factory style `id` in that form: what choosing a factory style copies into the song. Empty if there is no such factory style. */
std::string factoryStyleText (const std::string& id);

/** `lib` with the song's own styles on top: each text is parsed and validated as a style file; a valid one replaces the style with its
    id (factory or user: inside the song the embedded one wins, with a notice) or is added, and the list is sorted again. An invalid text is
    discarded with its reason (a saved state never holds one, since reading it rejects the state). */
void addSongStyles (Library& lib, const std::vector<std::string>& texts);

/** loadLibrary (embeddedFactory(), defaultUserDirectory()), with the embedded styles parsed and validated only the first time (factoryLibrary). */
Library loadLibrary();

} // namespace trado::style
