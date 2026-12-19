#pragma once

#include "DrummerState.h"
#include "NoteMaps.h"
#include "PatternState.h"
#include "PresetList.h"
#include "SongLists.h"
#include "Pattern.h"

#include <juce_core/juce_core.h>

/** The files around songs, kits and the last note map. A song  is the only preset: 1 to 32 parts in one `.tradosong` JSON file, named by its file
    name without the extension; the library is a folder of them (SongLibrary.h lists, reads and saves them), and "Load file..." / "Save file..." read and
    write one anywhere. Here: the folder, the extension, the safe write and the names. Message thread only: every function here does file I/O and
    allocates, processBlock never calls them. */
namespace trado::presets
{

inline constexpr int kMaxNameLength = 48;
inline constexpr juce::int64 kMaxFileBytes = 1 << 20; // a kit is about 2 KB; anything bigger is not ours
inline constexpr const char* kSongExtension = ".tradosong";

/** Writes `block` to `target` through a temporary file beside it (creating the folder), so a failure never leaves a half-written file. Songs and kits are
    saved with it. */
bool writeFileAtomically (const juce::File& target, const juce::MemoryBlock& block);

/** ~/Library/Application Support/Valongo Audio/Trado on macOS: the folders of songs and kits and the last note map live here. */
juce::File baseDirectory();

/** Turns what the user typed into a safe file name: path separators and the characters that file systems reject are removed, control
    characters too, the ends are trimmed, leading dots are dropped (no hidden files, no "..") and the length is cut. Empty if nothing is left. */
juce::String sanitiseName (const juce::String& typed);

// --- Songs: the folder and the extension of the library, one.tradosong per song -----------------------------

/** ~/Library/Application Support/Valongo Audio/Trado/Songs on macOS. Not created until the first save. */
juce::File defaultSongDirectory();

/** Has `file` the.tradosong extension (what dropping a file on the window loads as a song, E32.8)? */
bool isSongFile (const juce::File& file);

/** `file` with the .tradosong extension (added when it has another one or none), what "Save file..." writes to. */
juce::File withSongExtension (const juce::File& file);

/** The files of the retired preset formats that are still on disk: the *.xml of `songDir` and of its sibling folder "Presets" (the presets of
    one part). They are not read; the Presets panel says that they were left out. */
int countRetiredPresets (const juce::File& songDir);

// --- Kits: the note map and the channel, their own folder ------------------------------------------------------------------

/** ~/Library/Application Support/Valongo Audio/Trado/Kits on macOS. Not created until the first save. */
juce::File defaultKitDirectory();

/** The names of the kits (*.xml) in `dir`, sorted case-insensitively. Empty when the folder does not exist. */
juce::StringArray listKits (const juce::File& dir);

/** Deletes kit `name` of `dir`. False if there was none. */
bool removeKit (const juce::File& dir, const juce::String& name);

/** Writes the rows (note, name, icon and role of each) and the output channel as kit `name`, like saveSong(). */
bool saveKit (const Pattern& pattern, const juce::File& dir, const juce::String& name);

/** Applies kit `name` (rows and channel) without asking: the rows it has no place for go away. False (nothing changed) if it is missing or invalid. */
bool loadKit (Pattern& pattern, const juce::File& dir, const juce::String& name);

/** Reads kit `name` of `dir` without applying it. False if it is missing or invalid. */
bool parseKitFile (const juce::File& dir, const juce::String& name, trado::state::Kit& out);

/** The kits in `dir` as maps, to compare the current notes with (notemap::matchingName). */
std::vector<notemap::Factory> userMaps (const juce::File& dir);

// --- The last note map chosen: every new instance starts with it -------------------------------------------------------------

struct LastNoteMap
{
    bool user = false; // a kit of yours (in the kit folder) or a factory map
    juce::String name; // empty: none chosen yet
};

/** ~/Library/Application Support/Valongo Audio/Trado/LastNoteMap.xml on macOS. */
juce::File defaultLastNoteMapFile();

/** Remembers `last` (`<TRADOLASTMAP version="1" kind="factory|user" name="..."/>`). False if the file cannot be written. */
bool saveLastNoteMap (const juce::File& file, const LastNoteMap& last);

/** The map remembered in `file`; an empty name when there is none or the file is not ours. */
LastNoteMap loadLastNoteMap (const juce::File& file);

/** Applies `last`: a factory map's rows, or kit `last.name` from `kitDir` (rows and channel). False, nothing changed, if it no longer exists. */
bool applyLastNoteMap (Pattern& pattern, const LastNoteMap& last, const juce::File& kitDir);

// --- The interface zoom: every new instance starts with the last one chosen ----------------------------------------------------

/** The size of the editor as it was last closed in any instance, in its unzoomed points, with the bottom panel open (a new instance
    starts like that). WindowSize.xml, next to Zoom.xml. 0 x 0 = none saved, or a file that cannot be read. */
struct WindowSize
{
    int width = 0, height = 0;
};

juce::File defaultWindowSizeFile();
bool saveWindowSize (const juce::File& file, WindowSize size);
WindowSize loadWindowSize (const juce::File& file);

/** ~/Library/Application Support/Valongo Audio/Trado/Zoom.xml on macOS. */
juce::File defaultZoomFile();

/** Remembers `percent` (`<TRADOZOOM version="1" percent="125"/>`). False if the file cannot be written. */
bool saveZoom (const juce::File& file, int percent);

/** View.xml, next to Zoom.xml: the view a new instance starts in (`<TRADOVIEW version="1" mode="drummer"/>`). */
juce::File defaultViewFile();
bool saveDrummerView (const juce::File& file, bool drummer);

/** False only if the file says `sequencer`: without a file, or with one that cannot be read, a new instance starts in Drummer. */
bool loadDrummerView (const juce::File& file);

/** SongLists.xml inside the song folder: the favourites and lists of songs (bug 22). A missing or bad file gives no favourites and no lists. */
juce::File songListsFile (const juce::File& songDirectory);
bool saveSongLists (const juce::File& file, const trado::songlists::Lists& lists);
trado::songlists::Lists loadSongLists (const juce::File& file);

/** ~/Library/Application Support/Valongo Audio/Trado/PresetsView.xml: the Presets window's search, ticked tags and sort (bug 21). A missing or bad file gives the default view. */
juce::File defaultPresetsViewFile();
bool savePresetsView (const juce::File& file, const trado::presetlist::View& view);
trado::presetlist::View loadPresetsView (const juce::File& file);

/** The zoom remembered in `file` (100, 125 or 150); 0 when there is none or the file is not ours. */
int loadZoom (const juce::File& file);

} // namespace trado::presets
