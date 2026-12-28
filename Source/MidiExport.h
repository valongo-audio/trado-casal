#pragma once

#include "OfflineRender.h"

#include "DrumMap.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

/** Writes a rendered pattern as a standard MIDI file. Message thread only: it allocates and does file I/O,
    so processBlock never touches it. The musical content comes from trado::offline::render (the real scheduler); this only
    serialises it. */
namespace trado::midiexport
{

struct FileOptions
{
    int channel = 1;               // 1..16 (the pattern's MIDI channel)
    std::array<int, static_cast<std::size_t> (kMaxRows)> voiceChannels {}; // a track's own channel 1..16; 0 = `channel`
    double bpm = 120.0;            // tempo meta event
    int ticksPerQuarter = 960;     // must match the render
    double beatsPerBar = 4.0;      // time signature meta event (4/4 when not a whole number of quarters)
    juce::String trackName { "Trado" };
};

/** The channel of every track as the pattern has it now (its own, or the pattern's). */
inline void setChannels (FileOptions& options, const Pattern& pattern)
{
    options.channel = pattern.getMidiChannel();

    for (int v = 0; v < kMaxRows; ++v)
        options.voiceChannels[static_cast<std::size_t> (v)] = pattern.getTrackChannel (v);
}

/** Format 0: tempo, time signature, track name, the notes (noteOn with the velocity, noteOff) and the end of track. */
juce::MidiFile build (const trado::offline::Result&, const FileOptions&);

/** Writes it next to `file` first and then moves it over, so an existing file is never left half-written. False if it could not be written. */
bool write (const trado::offline::Result&, const FileOptions&, const juce::File& file);

/** The file name (no extension) of part `slot`: "<Song> - 02 Chorus (8b)", or "<Song> - 03 (2b)" when unnamed.
    Empty `songName` falls back to "Trado". Characters a file name cannot have are replaced. */
juce::String partFileStem (const juce::String& songName, int slot, const std::string& name, int bars);

/** The file name (no extension) of the whole song: "<Song> - Drums (32b)". Empty `songName` falls back to "Trado". */
juce::String songFileStem (const juce::String& songName, int totalBars);

/** Total bars across parts 1 .. getNumParts(). When `barsPerPart == 0`, each part uses `songmode::songBars(pattern, slot, beatsPerBar)`. */
int totalSongBars (const trado::Pattern& pattern, int barsPerPart = 0, double beatsPerBar = 4.0);

/** Writes one .mid per part (1 .. getNumParts()) into `dir` (created if needed), each rendered for its own Song Mode bars (`barsPerPart == 0`)
    or a fixed `barsPerPart > 0` at `bpm` and `beatsPerBar`, with swing, humanize, chance, conditions and the rest included. Works on a copy of
    the pattern so the live one is not touched. Returns how many files were written. */
int writeAllParts (const trado::Pattern& pattern, int barsPerPart, double bpm, const juce::File& dir, bool includeMuted = false,
                   double beatsPerBar = 4.0, const juce::String& songName = {});

/** One pass of the song into one format-0 MIDI file, as Song mode plays it from bar 1 (`offline::renderSong`), using each part's real
    Song Mode bars (`barsPerPart == 0`) or a fixed `barsPerPart > 0`, with part Marker meta-events at each boundary, per-track MIDI
    channels, and paired noteOn/noteOff. Works on a copy so the live pattern is untouched (D131). */
juce::MidiFile buildSong (const trado::Pattern& pattern, int barsPerPart, double bpm, bool includeMuted = false,
                          double beatsPerBar = 4.0, const juce::String& songName = {});

/** Atomic file writer for `buildSong`. False if the file could not be written. */
bool writeSong (const trado::Pattern& pattern, int barsPerPart, double bpm, const juce::File& file, bool includeMuted = false,
                double beatsPerBar = 4.0, const juce::String& songName = {});

} // namespace trado::midiexport
