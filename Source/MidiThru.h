#pragma once

// The incoming MIDI of one block, on a juce::MidiBuffer (processBlock; F14, D67). Apart from MidiInput.h because it needs JUCE's buffer.

#include "MidiInput.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace trado::midiin
{

/** Bytes a juce::MidiBuffer stores per event besides the MIDI data: the sample position and the size. */
inline constexpr int kMidiBufferHeaderBytes = static_cast<int> (sizeof (juce::int32) + sizeof (juce::uint16));

/** Reads the block's input. With `inputOn`, note on/off events go to the router (pads and control notes) and the buffer is cleared: the
    input is consumed. With `passUnused` too (the MIDI FX, D67), what the router did not use (other notes, controllers...) is put back in
    order and at its sample, so it reaches the instrument; `scratch` holds it meanwhile and needs `scratchBytes` reserved (ensureSize):
    past them the rest of the block's unused input is dropped instead of growing the buffer. Without `inputOn` the buffer is left as the
    host gave it. Returns how many events came in.

    No allocation once `scratch` is reserved: clear() keeps the storage (clearQuick) and what is put back never outgrows what was there.
    The raw bytes are read (a MidiMessage copy allocates for a sysex). */
inline unsigned readInput (juce::MidiBuffer& midi, juce::MidiBuffer& scratch, int scratchBytes, bool inputOn, bool passUnused,
                           Router& router, Pattern& pattern, PadList& pads) noexcept
{
    unsigned seen = 0;
    int kept = 0; // bytes in scratch

    for (const auto meta : midi)
    {
        ++seen;

        if (! inputOn)
            continue;

        const int status = meta.numBytes >= 3 ? meta.data[0] & 0xf0 : 0;
        bool used = false;

        if (status == 0x90 || status == 0x80)
        {
            const int velocity = meta.data[2];
            used = router.handle ({ meta.samplePosition, (meta.data[0] & 0x0f) + 1, meta.data[1] & 0x7f, velocity, status == 0x90 && velocity > 0 },
                                  pattern, pads);
        }

        const int cost = kMidiBufferHeaderBytes + meta.numBytes;

        if (passUnused && ! used && kept + cost <= scratchBytes)
        {
            scratch.addEvent (meta.data, meta.numBytes, meta.samplePosition);
            kept += cost;
        }
    }

    if (inputOn)
    {
        midi.clear();

        if (passUnused)
        {
            for (const auto meta : scratch)
                midi.addEvent (meta.data, meta.numBytes, meta.samplePosition);

            scratch.clear();
        }
    }

    return seen;
}

} // namespace trado::midiin
