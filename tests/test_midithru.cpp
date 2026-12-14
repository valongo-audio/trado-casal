#include "check.h"

#include "MidiThru.h"

#include <vector>

// The block's MIDI input on a juce::MidiBuffer (midiin::readInput, F14 and D67): the VST3 consumes it, the MIDI FX passes on what it
// does not use.

using namespace trado;
using namespace trado::midiin;

namespace
{
constexpr int kScratch = 4096;
constexpr int kFree = 30; // below the pads (36..51) and the control notes (base 52 on)

struct Ev
{
    int sample, b0, b1, b2;
};

std::vector<Ev> contents (const juce::MidiBuffer& midi)
{
    std::vector<Ev> out;

    for (const auto meta : midi)
        out.push_back ({ meta.samplePosition, meta.data[0], meta.numBytes > 1 ? meta.data[1] : -1, meta.numBytes > 2 ? meta.data[2] : -1 });

    return out;
}

/** BD's note (36) at 10, a controller at 5, a note that is neither a pad nor a control note (kFree) on and off, the control note that mutes BD (base 52) at 30. */
juce::MidiBuffer block()
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 7, 90), 5);
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, juce::uint8 (100)), 10);
    midi.addEvent (juce::MidiMessage::noteOn (1, kFree, juce::uint8 (80)), 20);
    midi.addEvent (juce::MidiMessage::noteOn (1, kDefaultBase, juce::uint8 (90)), 30);
    midi.addEvent (juce::MidiMessage::noteOff (1, kFree), 40);
    return midi;
}

struct Rig
{
    Pattern pattern;
    Router router;
    PadList pads;
    juce::MidiBuffer scratch;

    Rig() { scratch.ensureSize (kScratch); }

    unsigned read (juce::MidiBuffer& midi, bool inputOn, bool passUnused, int scratchBytes = kScratch)
    {
        pads.count = 0;
        return readInput (midi, scratch, scratchBytes, inputOn, passUnused, router, pattern, pads);
    }
};
} // namespace

TEST (midithru_vst3_consumes_the_whole_input_when_it_is_on)
{
    Rig r;
    auto midi = block();
    CHECK (r.read (midi, true, false) == 5);
    CHECK (midi.isEmpty());
    CHECK (r.pads.count == 1 && r.pads.hits[0].voice == 0 && r.pads.hits[0].offset == 10 && r.pads.hits[0].velocity == 100);
    CHECK (r.pattern.getMute (0)); // the control note did its job
}

TEST (midithru_input_off_leaves_the_buffer_as_the_host_gave_it)
{
    for (const bool passUnused : { false, true })
    {
        Rig r;
        auto midi = block();
        const auto before = contents (midi);
        CHECK (r.read (midi, false, passUnused) == 5);
        const auto after = contents (midi);
        CHECK (after.size() == before.size());

        for (std::size_t i = 0; i < after.size() && i < before.size(); ++i)
            CHECK (after[i].sample == before[i].sample && after[i].b0 == before[i].b0 && after[i].b1 == before[i].b1 && after[i].b2 == before[i].b2);

        CHECK (r.pads.count == 0 && ! r.pattern.getMute (0));
    }
}

TEST (midithru_midi_fx_passes_on_what_it_does_not_use_in_order_and_at_its_sample)
{
    Rig r;
    auto midi = block();
    CHECK (r.read (midi, true, true) == 5);
    const auto out = contents (midi);
    CHECK (out.size() == 3);

    if (out.size() == 3)
    {
        CHECK (out[0].sample == 5 && out[0].b0 == 0xb0 && out[0].b1 == 7 && out[0].b2 == 90);
        CHECK (out[1].sample == 20 && out[1].b0 == 0x90 && out[1].b1 == kFree && out[1].b2 == 80);
        CHECK (out[2].sample == 40 && out[2].b0 == 0x80 && out[2].b1 == kFree);
    }

    CHECK (r.pads.count == 1 && r.pattern.getMute (0)); // the pad and the control note were used, not passed on
    CHECK (r.scratch.isEmpty());
}

TEST (midithru_midi_fx_drops_the_unused_input_past_the_reserve)
{
    Rig r;
    auto midi = block();
    // Room for the controller and the first unused note only (3 data bytes each).
    r.read (midi, true, true, 2 * (kMidiBufferHeaderBytes + 3));
    const auto out = contents (midi);
    CHECK (out.size() == 2 && out[0].b0 == 0xb0 && out[1].b1 == kFree && out[1].b0 == 0x90);
}

TEST (midithru_a_disabled_or_other_channel_input_passes_everything_on_in_the_midi_fx)
{
    Rig r;
    r.pattern.setInputChannel (2); // the block is on channel 1: the router uses nothing
    auto midi = block();
    r.read (midi, true, true);
    CHECK (contents (midi).size() == 5 && r.pads.count == 0 && ! r.pattern.getMute (0));
}
