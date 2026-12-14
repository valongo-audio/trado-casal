#pragma once

// A host without a DAW: a play head, an audio buffer and a pre-reserved MidiBuffer around a real processor.
// Shared by the processor tests and pazo-midi. Include the processor's header first.
// processBlock() here allocates only what the capture vector or the sink allocate.

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace hostsim
{
class SimPlayHead : public juce::AudioPlayHead
{
public:
    bool playing = false;
    double ppq = 0.0;
    double bpm = 120.0;
    int timeSigNum = 4;
    int timeSigDen = 4;
    bool hasPpq = true;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (bpm);
        info.setTimeSignature (TimeSignature { timeSigNum, timeSigDen });

        if (hasPpq)
            info.setPpqPosition (ppq);

        return info;
    }
};

/** A note or CC, decoded for assertions. */
struct CapturedEvent
{
    std::int64_t sample = 0;
    int channel = 0;
    int kind = 0; // 0 = off, 1 = on, 2 = cc
    int data1 = 0;
    int data2 = 0;

    bool operator== (const CapturedEvent& o) const noexcept
    {
        return sample == o.sample && channel == o.channel && kind == o.kind && data1 == o.data1 && data2 == o.data2;
    }
};

inline std::string formatDump (const std::vector<CapturedEvent>& events)
{
    std::ostringstream ss;

    for (const auto& e : events)
    {
        const char* tag = e.kind == 1 ? "on" : e.kind == 0 ? "off" : "cc";
        ss << e.sample << " ch" << e.channel << ' ' << tag << ' ' << e.data1 << ' ' << e.data2 << '\n';
    }

    return ss.str();
}

template <class Processor>
struct HostSimulator
{
    static constexpr int kMaxBlock = 4096;
    static constexpr std::size_t kMidiReserveBytes = 32768;

    Processor processor;
    SimPlayHead playHead;
    juce::AudioBuffer<float> audio { 2, kMaxBlock };
    juce::MidiBuffer midi;
    double sampleRate = 48000.0;
    std::int64_t totalSamples = 0;

    explicit HostSimulator (double sr = 48000.0) : sampleRate (sr)
    {
        processor.setPlayHead (&playHead);
        processor.setRateAndBufferSizeDetails (sampleRate, kMaxBlock); // as a host: Casal reads getSampleRate()
        processor.prepareToPlay (sampleRate, kMaxBlock);
        midi.ensureSize (kMidiReserveBytes);
    }

    ~HostSimulator()
    {
        processor.setPlayHead (nullptr);
    }

    juce::AudioProcessorParameter* findParam (const char* id)
    {
        for (auto* p : processor.getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (withId->paramID == id)
                    return p;

        return nullptr;
    }

    /** One block; `sink (sample, bytes, numBytes)` gets every message of the MIDI output, in order, with its absolute sample. */
    template <class Sink>
    void runBlock (int numSamples, Sink&& sink)
    {
        juce::AudioBuffer<float> view (audio.getArrayOfWritePointers(), audio.getNumChannels(), numSamples);
        processor.processBlock (view, midi);

        for (const auto meta : midi)
            sink (totalSamples + meta.samplePosition, meta.data, meta.numBytes);

        if (playHead.playing)
            playHead.ppq += numSamples * playHead.bpm / 60.0 / sampleRate;

        totalSamples += numSamples;
        midi.clear();
    }

    void processBlock (int numSamples, std::vector<CapturedEvent>* capture = nullptr)
    {
        runBlock (numSamples, [capture] (std::int64_t sample, const std::uint8_t* data, int numBytes)
        {
            if (capture == nullptr || numBytes < 3)
                return;

            const int status = data[0] & 0xf0;
            const int ch = (data[0] & 0x0f) + 1;
            const int d1 = data[1] & 0x7f;
            const int d2 = data[2] & 0x7f;

            if (status == 0x90 && d2 > 0)
                capture->push_back ({ sample, ch, 1, d1, d2 });
            else if (status == 0x80 || (status == 0x90 && d2 == 0))
                capture->push_back ({ sample, ch, 0, d1, 0 });
            else if (status == 0xb0)
                capture->push_back ({ sample, ch, 2, d1, d2 });
        });
    }
};
} // namespace hostsim
