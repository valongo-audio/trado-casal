#pragma once

#include "MidiImport.h"

#include <juce_core/juce_core.h>

namespace trado::midiimport
{

inline constexpr juce::int64 kMaxFileBytes = 4 << 20; // a drum loop is a few KB; anything bigger is not what this imports

/** Reads a standard MIDI file (any format, any channel; every track is merged) into the notes of its note-ons and its length in quarter notes
    (the last event of any kind). False, with nothing read, if the file is missing, too big, not a MIDI file, in SMPTE time or has no notes. */
bool readFile (const juce::File& file, std::vector<Note>& notes, double& lengthBeats);

/** readFile + quantise + write into part `slot`. Returns the grid it wrote (hits = 0 and unmapped/truncated tell why when nothing came out),
    or an empty optional if the file could not be read. */
struct Outcome
{
    bool read = false;
    Grid grid;
    int written = 0;
};

Outcome importInto (Pattern& pattern, int slot, const juce::File& file);

} // namespace trado::midiimport
