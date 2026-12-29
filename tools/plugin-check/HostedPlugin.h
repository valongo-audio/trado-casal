#pragma once

// A built VST3 hosted the way a DAW hosts it: a transport, audio and MIDI blocks, parameters and saved state.

#include <juce_audio_processors/juce_audio_processors.h>

#include "HostSim.h"

#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace plugincheck
{
struct Note
{
    double ppq = 0.0;
    int pitch = 0;
    int velocity = 0;
    bool on = false;
};

/** Lets whatever is already queued on the message thread run. It is not a wait. */
inline void dispatchPendingMessages()
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
}

/** Runs `step` and then the message thread (where the plug-ins' timers live) until `done` holds. The limit only turns a
    hang into a failure: nothing is assumed to have happened because time passed. */
template <class Done, class Step>
bool waitFor (Done&& done, Step&& step)
{
    constexpr juce::uint32 kHangLimitMs = 5000; // many times the slowest plug-in timer, even on a busy machine
    constexpr int kSliceMs = 10;                // shorter than any plug-in timer period
    const auto start = juce::Time::getMillisecondCounter();

    while (! done())
    {
        if (juce::Time::getMillisecondCounter() - start > kHangLimitMs)
            return false;

        step();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (kSliceMs);
    }

    return true;
}

class HostedPlugin
{
public:
    static constexpr double kSampleRate = 48000.0;
    static constexpr int kBlockSize = 512;

    hostsim::SimPlayHead transport;

    explicit HostedPlugin (const juce::File& bundle, double sampleRateToUse = kSampleRate, int blockSizeToUse = kBlockSize)
        : sampleRate (sampleRateToUse), blockSize (blockSizeToUse)
    {
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, bundle.getFullPathName());

        if (found.isEmpty())
            throw std::runtime_error (("no VST3 plug-in in " + bundle.getFullPathName()).toStdString());

        juce::String error;
        plugin = format.createInstanceFromDescription (*found[0], sampleRate, blockSize, error);

        if (plugin == nullptr)
            throw std::runtime_error (error.toStdString());

        plugin->setPlayHead (&transport);
        plugin->setNonRealtime (true);
        plugin->prepareToPlay (sampleRate, blockSize);
        dispatchPendingMessages();
    }

    ~HostedPlugin()
    {
        plugin->releaseResources();
        plugin->setPlayHead (nullptr);
    }

    juce::AudioPluginInstance& instance() { return *plugin; }

    // --- Transport and audio -------------------------------------------------------------------------------------------

    /** One block. What the plug-in sends out is recorded, except in a block that feeds it MIDI: the buffer is shared. */
    void processBlock()
    {
        const int channels = juce::jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
        juce::AudioBuffer<float> audio (channels, blockSize);
        audio.clear();
        juce::MidiBuffer midi;
        midi.swapWith (input);
        const bool feeding = ! midi.isEmpty();
        const double ppqPerSample = transport.bpm / 60.0 / sampleRate;

        plugin->processBlock (audio, midi);

        if (! feeding)
            record (midi, ppqPerSample);

        measure (audio);

        if (transport.playing)
            transport.ppq += blockSize * ppqPerSample;
    }

    void processBlocks (int count)
    {
        for (int i = 0; i < count; ++i)
            processBlock();
    }

    /** Processes until the transport has advanced by `beats`. */
    void play (double beats)
    {
        const double end = transport.ppq + beats - 1e-6; // tolerates the rounding of the added block lengths

        while (transport.ppq < end)
            processBlock();
    }

    /** Forgets what was recorded and starts the transport at `ppq`. */
    void start (double ppq)
    {
        clearRecording();
        transport.ppq = ppq;
        transport.playing = true;
    }

    void playFrom (double ppq, double beats)
    {
        start (ppq);
        play (beats);
    }

    /** Stops the transport and runs long enough for the plug-in to release what it holds. */
    void stop()
    {
        constexpr int kReleaseBlocks = 20; // about 0.2 s
        transport.playing = false;
        processBlocks (kReleaseBlocks);
    }

    void sendNoteOn (int note, int velocity)  { input.addEvent (juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (velocity)), 0); }
    void sendNoteOff (int note)               { input.addEvent (juce::MidiMessage::noteOff (1, note), 0); }

    // --- What was heard ------------------------------------------------------------------------------------------------

    void clearRecording()
    {
        notes.clear();
        sounding.clear();
        peak = sumOfSquares = 0.0;
        measuredSamples = 0;
        invalidAudio = false;
    }

    const std::vector<Note>& recordedNotes() const { return notes; }

    int noteOns() const
    {
        int count = 0;

        for (const auto& note : notes)
            count += note.on ? 1 : 0;

        return count;
    }

    /** Note-ons sent that have not had their note-off. */
    int hangingNotes() const
    {
        int count = 0;

        for (const auto& [pitch, held] : sounding)
            count += held;

        return count;
    }

    double rmsDecibels() const
    {
        constexpr double kFloor = -120.0;

        if (measuredSamples == 0)
            return kFloor;

        return juce::Decibels::gainToDecibels (std::sqrt (sumOfSquares / (2.0 * static_cast<double> (measuredSamples))), kFloor);
    }

    double peakGain() const    { return peak; }
    bool hasInvalidAudio() const { return invalidAudio; }

    // --- Controls and state --------------------------------------------------------------------------------------------

    juce::AudioProcessorParameter& parameter (const juce::String& name) const
    {
        for (auto* candidate : plugin->getParameters())
            if (candidate->getName (100) == name)
                return *candidate;

        throw std::runtime_error (("the plug-in has no parameter \"" + name + "\"").toStdString());
    }

    /** As a host does it. The plug-in receives the value in its next block. */
    void set (const juce::String& name, float value) { parameter (name).setValueNotifyingHost (value); }

    /** Blocks with the transport stopped, for the plug-in to take what was set. */
    void deliverControls()
    {
        constexpr int kDeliveryBlocks = 4; // one delivers; the rest let a part change settle
        const bool wasPlaying = transport.playing;
        transport.playing = false;
        processBlocks (kDeliveryBlocks);
        transport.playing = wasPlaying;
        dispatchPendingMessages();
    }

    /** For controls a plug-in applies on its message thread (the XY pad rewrites the part): sets them, then returns once
        the saved state has changed. */
    void setAndAwaitState (const std::vector<std::pair<juce::String, float>>& values)
    {
        const auto before = save();

        for (const auto& [name, value] : values)
            set (name, value);

        deliverControls();

        if (! waitFor ([&] { return save() != before; }, [] {}))
            throw std::runtime_error ("the saved state never changed after moving the XY pad");
    }

    juce::MemoryBlock save()
    {
        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        return state;
    }

    void restore (const juce::MemoryBlock& state)
    {
        plugin->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        dispatchPendingMessages();
    }

private:
    void record (const juce::MidiBuffer& midi, double ppqPerSample)
    {
        for (const auto metadata : midi)
        {
            const auto message = metadata.getMessage();
            const double ppq = transport.ppq + metadata.samplePosition * ppqPerSample;

            if (message.isNoteOn())
            {
                notes.push_back ({ ppq, message.getNoteNumber(), message.getVelocity(), true });
                ++sounding[message.getNoteNumber()];
            }
            else if (message.isNoteOff())
            {
                notes.push_back ({ ppq, message.getNoteNumber(), 0, false });
                auto& held = sounding[message.getNoteNumber()];

                if (held > 0)
                    --held;
            }
            else if (message.isAllNotesOff() || message.isAllSoundOff())
            {
                sounding.clear();
            }
        }
    }

    void measure (const juce::AudioBuffer<float>& audio)
    {
        for (int channel = 0; channel < juce::jmin (2, audio.getNumChannels()); ++channel)
        {
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const double value = audio.getSample (channel, i);

                if (! std::isfinite (value))
                {
                    invalidAudio = true;
                    continue;
                }

                peak = juce::jmax (peak, std::abs (value));
                sumOfSquares += value * value;
            }
        }

        measuredSamples += audio.getNumSamples();
    }

    const double sampleRate;
    const int blockSize;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::MidiBuffer input;
    std::vector<Note> notes;
    std::map<int, int> sounding;
    double peak = 0.0, sumOfSquares = 0.0;
    juce::int64 measuredSamples = 0;
    bool invalidAudio = false;
};
} // namespace plugincheck
