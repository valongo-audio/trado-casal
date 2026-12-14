#include "MidiImport.h"

#include "MidiImportFile.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace trado::midiimport
{

bool readFile (const juce::File& file, std::vector<Note>& notes, double& lengthBeats)
{
    notes.clear();
    lengthBeats = 0.0;

    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return false;

    juce::FileInputStream in (file);
    juce::MidiFile midi;

    if (! in.openedOk() || ! midi.readFrom (in))
        return false;

    const int ticks = midi.getTimeFormat();

    if (ticks <= 0) // SMPTE time: not a musical grid
        return false;

    double lastTick = 0.0;

    for (int t = 0; t < midi.getNumTracks(); ++t)
    {
        const auto* track = midi.getTrack (t);

        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& m = track->getEventPointer (i)->message;
            lastTick = juce::jmax (lastTick, m.getTimeStamp());

            if (m.isNoteOn() && m.getVelocity() > 0)
                notes.push_back ({ m.getTimeStamp() / ticks, m.getNoteNumber(), m.getVelocity() });
        }
    }

    lengthBeats = lastTick / ticks;
    return ! notes.empty();
}

Outcome importInto (Pattern& pattern, int slot, const juce::File& file)
{
    Outcome out;
    std::vector<Note> notes;
    double lengthBeats = 0.0;

    if (! readFile (file, notes, lengthBeats))
        return out;

    out.read = true;
    out.grid = quantise (pattern, notes, lengthBeats);

    if (out.grid.hits > 0)
        out.written = write (pattern, out.grid, slot);

    return out;
}

} // namespace trado::midiimport
