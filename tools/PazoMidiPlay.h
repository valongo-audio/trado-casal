#pragma once

// The play loop of pazo-midi, over an adapter that knows one plugin. Include the processor's header first.

#include "HostSim.h"
#include "PazoMidi.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace pazomidi
{
template <class Adapter>
Failure play (const Request& request, Rendered& out)
{
    auto sim = std::make_unique<hostsim::HostSimulator<typename Adapter::Processor>> (kSampleRate);
    auto& processor = sim->processor;

    if (auto failure = Adapter::load (processor, request))
        return failure;

    const double beatsPerBar = request.timeSigNum * 4.0 / request.timeSigDen;
    const bool songMode = Adapter::songMode (processor);
    if (songMode)
        Adapter::selectPart (processor, 0); // a pass of the song starts at part 1

    const int first = songMode ? 0 : Adapter::activePart (processor);
    const int last = songMode ? Adapter::numParts (processor) - 1 : first;
    int passBars = 0;

    for (int i = first; i <= last; ++i)
    {
        auto name = Adapter::partName (processor, i);
        if (name.isEmpty())
            name = "Part " + juce::String (i + 1);
        const int bars = songMode ? Adapter::songBars (processor, i, beatsPerBar) : Adapter::naturalBars (processor, i, beatsPerBar);
        out.parts.push_back ({ i + 1, name, bars });
        passBars += bars;
    }

    Adapter::beforePlay (processor);

    const double samplesPerQuarter = kSampleRate * 60.0 / request.bpm;
    out.trackName = Adapter::trackName (processor);
    out.bars = request.bars > 0 ? request.bars : passBars;
    out.lengthSamples = std::llround (out.bars * beatsPerBar * samplesPerQuarter);

    auto& head = sim->playHead;
    head.bpm = request.bpm;
    head.timeSigNum = request.timeSigNum;
    head.timeSigDen = request.timeSigDen;

    bool stopped = false;
    const auto sink = [&out, &stopped] (std::int64_t sample, const std::uint8_t* data, int numBytes)
    {
        out.events.push_back ({ sample, stopped, { data, data + numBytes } });
    };

    int playing = -1;
    head.playing = true;

    while (sim->totalSamples < out.lengthSamples)
    {
        const auto start = sim->totalSamples;
        const int n = static_cast<int> (std::min<std::int64_t> (kBlockSize, out.lengthSamples - start));
        head.ppq = static_cast<double> (start) / samplesPerQuarter; // from the sample count, as a DAW: no accumulated drift
        sim->runBlock (n, sink);

        const int now = Adapter::playingPart (processor);
        if (now >= 0 && now != playing)
        {
            const auto at = playing < 0 ? std::int64_t { 0 }
                                        : std::clamp<std::int64_t> (std::llround (Adapter::switchPpq (processor) * samplesPerQuarter), start, start + n);
            auto name = Adapter::partName (processor, now);
            out.markers.push_back ({ at, name.isEmpty() ? "Part " + juce::String (now + 1) : name });
            playing = now;
        }
    }

    stopped = true; // as pressing stop in the DAW: what still sounds ends
    head.playing = false;
    head.ppq = static_cast<double> (out.lengthSamples) / samplesPerQuarter;
    sim->runBlock (kBlockSize, sink);
    return {};
}
} // namespace pazomidi
