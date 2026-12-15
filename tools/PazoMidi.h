#pragma once

// pazo-midi's core: plays a real Trado or Casal processor in the host simulator and keeps what comes out
// of its MIDI output. One translation unit per plugin (both define createPluginFilter) gives renderTrado() / renderCasal().

#include <juce_core/juce_core.h>

#include <cstdint>
#include <vector>

namespace pazomidi
{
inline constexpr int kContract = 1;
inline constexpr double kSampleRate = 48000.0;
inline constexpr int kBlockSize = 512;
inline constexpr int kTicksPerQuarter = 960;

enum Exit { exitOk = 0, exitInput = 1, exitUsage = 2, exitIo = 3, exitRender = 4 };

struct Request
{
    juce::String plugin;           // "trado" or "casal"
    juce::File state, song, kit;   // `state` or `song` (render, info); `style` is info's alone
    juce::File style;              // a standalone style file: checked by the plugin's own parser, nothing is played
    juce::String track;            // Casal's --track (a name or a 1-based number); empty = the first
    double bpm = 120.0;
    int timeSigNum = 4, timeSigDen = 4;
    int bars = 0;                  // 0 = one pass of the song (Song mode) or the natural length of the active part
};

struct Event
{
    std::int64_t sample = 0;
    bool stopped = false;          // from the final block with the transport stopped
    std::vector<std::uint8_t> bytes;
};

struct Part
{
    int index = 0;                 // 1-based
    juce::String name;             // "Part N" when the part has none
    int bars = 0;
};

struct Marker
{
    std::int64_t sample = 0;
    juce::String name;
};

struct Rendered
{
    juce::String trackName;
    std::vector<Part> parts;       // the parts of one pass: all of them in Song mode, else the active one
    std::vector<Marker> markers;   // where each part really comes in
    std::vector<Event> events;     // in emission order
    int bars = 0;
    std::int64_t lengthSamples = 0;
};

struct Failure
{
    int exit = exitOk;
    juce::String code, message;
    explicit operator bool() const { return exit != exitOk; }
};

inline Failure rejected (const juce::String& message) { return { exitInput, "invalid_input", message }; }

// What `info --style` says about a style the plugin accepts.
struct StyleInfo
{
    juce::String id, name;
    std::vector<juce::String> warnings;
};

Failure renderTrado (const Request&, Rendered&);
Failure renderCasal (const Request&, Rendered&);

// A standalone style file against the parser and validator the plugin itself uses; rejected() with the first error if the plugin would not take it.
Failure checkStyleTrado (const juce::File&, StyleInfo&);
Failure checkStyleCasal (const juce::File&, StyleInfo&);
} // namespace pazomidi
