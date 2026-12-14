#pragma once

// Runs the built pazo-midi and reads what it wrote.

#include <juce_audio_basics/juce_audio_basics.h>

#include <memory>
#include <vector>

namespace pazorun
{
struct Run
{
    int exit = -1;
    juce::var json; // the one object on stdout
};

inline Run run (const juce::StringArray& args)
{
    juce::StringArray command { PAZO_MIDI_BIN };
    command.addArray (args);
    juce::ChildProcess process;
    Run r;
    if (process.start (command, juce::ChildProcess::wantStdOut))
    {
        const auto out = process.readAllProcessOutput();
        process.waitForProcessToFinish (60000);
        r.exit = static_cast<int> (process.getExitCode());
        r.json = juce::JSON::parse (out);
    }
    return r;
}

struct TempDir
{
    juce::File dir = juce::File::createTempFile ("pazo-midi");
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File operator() (const juce::String& name) const { return dir.getChildFile (name); }
};

struct Smf
{
    bool ok = false;
    int format = -1, ticksPerQuarter = 0;
    juce::MidiMessageSequence track;

    std::vector<std::pair<double, juce::String>> markers() const
    {
        std::vector<std::pair<double, juce::String>> out;
        for (const auto* e : track)
            if (e->message.isTextMetaEvent() && e->message.getMetaEventType() == 6)
                out.emplace_back (e->message.getTimeStamp(), e->message.getTextFromTextMetaEvent());
        return out;
    }

    std::vector<juce::MidiMessage> noteOns() const
    {
        std::vector<juce::MidiMessage> out;
        for (const auto* e : track)
            if (e->message.isNoteOn())
                out.push_back (e->message);
        return out;
    }

    // Every note-on has its note-off.
    bool paired() const
    {
        int held[17][128] = {};
        for (const auto* e : track)
        {
            const auto& m = e->message;
            if (m.isNoteOn())
                ++held[m.getChannel()][m.getNoteNumber()];
            else if (m.isNoteOff() && held[m.getChannel()][m.getNoteNumber()] > 0)
                --held[m.getChannel()][m.getNoteNumber()];
        }
        for (const auto& channel : held)
            for (int n : channel)
                if (n != 0)
                    return false;
        return true;
    }
};

inline Smf readSmf (const juce::File& file)
{
    Smf smf;
    juce::FileInputStream stream (file);
    juce::MidiFile midi;
    if (stream.openedOk() && midi.readFrom (stream, false, &smf.format) && midi.getNumTracks() == 1)
    {
        smf.ok = true;
        smf.ticksPerQuarter = midi.getTimeFormat();
        smf.track = *midi.getTrack (0);
    }
    return smf;
}
} // namespace pazorun
