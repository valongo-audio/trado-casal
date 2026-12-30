#pragma once

// Exporting a pattern or song as standard MIDI (docs/CASAL.md §4 bis, C21). Runs the same engine the plugin plays, offline, from ppq 0.
// A whole song keeps one engine and the global step across its parts, like Song mode (C1, C135).
// Message thread only (allocates). The file uses the instance's Transpose parameter and the transposition played by MIDI, excludes the
// rest of the live input (chords held with Chord follow, recall) and Track offset (C55), and is bounded to [0, end) by Transport::offlineEnd.
#include "CasalCycle.h"
#include "CasalEngine.h"
#include "CasalSong.h"
#include "SongAdvance.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace casal
{
inline constexpr int kExportPpqn = 480;

// Bars of one part when exporting a song, as Song mode counts them live (songBars, C120, C135): the part's own `bars`  if it has
// them (`explicitBars` > 0), else the length of its chord lane rounded up to whole bars of `beatsPerBar` (1..64). The polyrhythmic cycle of
// the lanes does not stretch it: live, the part changes at the end of the chord lane and the lanes go on with the global step.
inline int defaultPartBars (const Snapshot& s, int beatsPerBar = 4, int explicitBars = 0)
{
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    return songadvance::partBars (explicitBars, chordCycleBeats (s), (double) beatsPerBar);
}

// What an instance adds to the part when it plays it (the Transport fields processBlock fills from the bank), as far as the file keeps it:
// the Track offset stays out.
struct PlaySettings
{
    int bendRange = 2, slideMode = 0, portaTime = 40;
    int transpose = 0; // the host Transpose parameter plus the transposition played by MIDI, in semitones

    static PlaySettings of (const BankSnapshot& b, int midiTranspose = 0)
    {
        return { b.bendRange, b.slideMode, b.portaTime, b.hostTranspose + midiTranspose };
    }
};

// The track of a multitrack export that this instance plays: it is rendered from the live bank with the instance's library, as it
// sounds (pinned voice, Transpose parameter), not from the song file, which keeps neither.
struct LiveTrack
{
    int index = -1; // the song track; -1 = none
    const PatternBank* bank = nullptr;
    const ChordShapes* shapes = nullptr; // the instance's tables (the bank's voicing, strum and passing indices point there)
    int midiTranspose = 0;               // the transposition played by MIDI, in semitones
};

namespace detail
{
struct RenderPart
{
    const Pattern* pattern;
    int bars;
};

// Render a track from ppq 0, keeping the engine's held notes, controllers and global clock across part boundaries. Only the end of
// the complete render is bounded (Transport::offlineEnd) and closes the transport, as in Song mode (C135, E77.2).
inline double renderPartsInto (const std::vector<RenderPart>& parts, const ChordShapes& shapes, int beatsPerBar, double bpm,
                               const PlaySettings& play, juce::MidiMessageSequence& notes)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 512;
    int totalBars = 0;
    for (const auto& part : parts)
        totalBars += part.bars;

    const double beats = (double) totalBars * beatsPerBar;
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    const long long totalSamples = (long long) std::ceil (beats / beatsPerSample);
    const double endTick = beats * kExportPpqn;
    const auto tickAt = [&] (long long sample) { return std::min (endTick, std::round ((double) sample * beatsPerSample * kExportPpqn)); };

    const auto add = [&] (const Event& e, long long sample)
    {
        const double t = tickAt (sample);
        const int ch = std::clamp (e.channel, 1, 16);
        if (e.bend)
            notes.addEvent (juce::MidiMessage::pitchWheel (ch, e.note), t);
        else if (e.cc)
            notes.addEvent (juce::MidiMessage::controllerEvent (ch, e.note, e.velocity), t);
        else if (e.on)
            notes.addEvent (juce::MidiMessage::noteOn (ch, e.note, (juce::uint8) std::clamp (e.velocity, 1, 127)), t);
        else
            notes.addEvent (juce::MidiMessage::noteOff (ch, e.note), t);
    };

    Engine engine;
    std::array<Event, Engine::kMaxEvents> scratch {};
    Transport t;
    t.playing = true;
    t.bpm = bpm;
    t.bendRange = play.bendRange;
    t.slideMode = play.slideMode;
    t.portaTime = play.portaTime;
    t.transpose = play.transpose;
    t.offlineEnd = beats;

    long long done = 0;
    double partEnd = 0.0;
    for (size_t part = 0; part < parts.size(); ++part)
    {
        partEnd += (double) parts[part].bars * beatsPerBar;
        // processBlockWithRecall switches at the sample at or just before the bar line. Keep the 512-sample block grid
        // across the split, and derive every boundary from the absolute PPQ so fractional samples do not accumulate drift.
        const long long partEndSample = part + 1 == parts.size() ? totalSamples
                                      : (long long) std::floor (partEnd / beatsPerSample + 1e-6);
        while (done < partEndSample)
        {
            t.ppq = (double) done * beatsPerSample;
            const int n = (int) std::min<long long> (block - done % block, partEndSample - done);
            const int count = engine.process (*parts[part].pattern, shapes, t, sampleRate, n, scratch.data());
            for (int i = 0; i < count; ++i)
                add (scratch[(size_t) i], done + scratch[(size_t) i].sample);
            done += n;
        }
    }

    Transport stopped;
    const int count = engine.process (*parts.back().pattern, shapes, stopped, sampleRate, block, scratch.data());
    for (int i = 0; i < count; ++i)
        add (scratch[(size_t) i], totalSamples);

    return endTick;
}

inline double renderSongInto (const PatternBank& bank, const ChordShapes& shapes, const std::vector<int>& partBars,
                              int beatsPerBar, double bpm, const PlaySettings& play, juce::MidiMessageSequence& notes)
{
    std::vector<RenderPart> parts;
    parts.reserve (partBars.size());
    for (size_t i = 0; i < partBars.size(); ++i)
        parts.push_back ({ &bank.slot ((int) i), partBars[i] });
    return renderPartsInto (parts, shapes, beatsPerBar, bpm, play, notes);
}

inline int usedPartCountForSong (const LoadedSong& song)
{
    int count = 1;
    for (int i = 0; i < kPatterns; ++i)
        if (! song.partNames[(size_t) i].empty())
            count = std::max (count, i + 1);
    for (size_t t = 0; t < song.tracks.size(); ++t)
        count = std::max (count, usedPartCount (instanceBank (song, (int) t)));
    return std::clamp (count, 1, kPatterns);
}
} // namespace detail

// `bars` of `beatsPerBar` quarter notes at `bpm`. One format-0 file, as Trado's: a single named track with the tempo, the time signature
// and the notes. `transpose` is the instance's Transpose parameter (the editor passes the bank's).
inline juce::MidiFile exportMidi (const Pattern& pattern, const ChordShapes& shapes, int bars, int beatsPerBar = 4, double bpm = 120.0, int bendRange = 2,
                                  int slideMode = 0, int portaTime = 40, int transpose = 0, const std::string& trackName = "Casal")
{
    bars = std::clamp (bars, 1, 256);
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    bpm = std::clamp (bpm, 20.0, 400.0);

    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, juce::String::fromUTF8 (trackName.empty() ? "Casal" : trackName.c_str())), 0.0);
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (beatsPerBar, 4), 0.0);

    const double end = detail::renderPartsInto ({ { &pattern, bars } }, shapes, beatsPerBar, bpm, { bendRange, slideMode, portaTime, transpose }, track);
    track.addEvent (juce::MidiMessage::endOfTrack(), end);
    track.sort();
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (kExportPpqn);
    file.addTrack (track);
    return file;
}

// Whole-song sequential MIDI export for one bank (this track, all used parts in sequence, C114), with the bank's Transpose parameter.
// `barsPerPart == 0` uses each part's own `bars` if it has them, else its natural length (defaultPartBars); > 0 uses that fixed bar count for every part.
// Format-0 file (single track with track name, tempo, time signature, part Marker meta-events, and sequential notes/CC/bend), matching Trado and
// single-part export so dropping onto a DAW instrument track lands as one clean clip without prompting to split tracks.
inline juce::MidiFile exportSongMidi (const PatternBank& bank, const ChordShapes& shapes, int barsPerPart = 0, int beatsPerBar = 4, double bpm = 120.0,
                                      int midiTranspose = 0)
{
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    bpm = std::clamp (bpm, 20.0, 400.0);

    const auto snap = bank.snapshot();
    const int numParts = std::clamp (usedPartCount (snap), 1, kPatterns);

    juce::MidiMessageSequence track;
    const std::string trackLabel = snap.link.track.empty() ? "Casal" : snap.link.track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, juce::String::fromUTF8 (trackLabel.c_str())), 0.0);
    track.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (beatsPerBar, 4), 0.0);

    std::vector<int> partBars;
    partBars.reserve ((size_t) numParts);
    double cursor = 0.0;
    for (int part = 0; part < numParts; ++part)
    {
        const int bars = barsPerPart > 0 ? std::clamp (barsPerPart, 1, 64) : defaultPartBars (snap.patterns[(size_t) part], beatsPerBar, snap.bars[(size_t) part]);
        const auto marker = snap.names[(size_t) part].empty()
                                ? ("Part " + juce::String (part + 1))
                                : juce::String::fromUTF8 (snap.names[(size_t) part].c_str());
        track.addEvent (juce::MidiMessage::textMetaEvent (6, marker), cursor);
        partBars.push_back (bars);
        cursor += (double) bars * beatsPerBar * kExportPpqn;
    }

    const double end = detail::renderSongInto (bank, shapes, partBars, beatsPerBar, bpm, PlaySettings::of (snap, midiTranspose), track);
    track.addEvent (juce::MidiMessage::endOfTrack(), end);
    track.sort();
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (kExportPpqn);
    file.addTrack (track);
    return file;
}

namespace detail
{
inline std::vector<int> songPartBars (const LoadedSong& song, const std::vector<BankSnapshot>& trackSnaps, int numParts, int barsPerPart, int beatsPerBar)
{
    std::vector<int> partBars ((size_t) numParts, 1);
    for (int part = 0; part < numParts; ++part)
    {
        if (barsPerPart > 0)
        {
            partBars[(size_t) part] = std::clamp (barsPerPart, 1, 64);
        }
        else
        {
            int maxBars = 1;
            for (const auto& ts : trackSnaps)
                maxBars = std::max (maxBars, defaultPartBars (ts.patterns[(size_t) part], beatsPerBar, 0));
            const int own = song.partBars[(size_t) part]; // the song's bars of the part  come before the natural length
            partBars[(size_t) part] = own >= songadvance::kMinBars && own <= songadvance::kMaxBars ? own : maxBars;
        }
    }
    return partBars;
}
} // namespace detail

// Single-track whole-song Format-0 MIDI export for track `trackIndex` of a LoadedSong, aligned to the exact same part bar lengths as
// `exportMultiTrackSongMidi`. If `trackIndex == live.index`, renders from `live.bank` / `live.shapes` with host Transpose & pinned voice.
inline juce::MidiFile exportSongTrackMidi (const LoadedSong& song, int trackIndex, int barsPerPart = 0, int beatsPerBar = 4, double bpm = 120.0,
                                           LiveTrack live = {})
{
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    bpm = std::clamp (bpm, 20.0, 400.0);

    const auto& shapes = song.library != nullptr ? song.library->shapes : factoryShapes();
    const int numTracks = (int) song.tracks.size();
    const int numParts = detail::usedPartCountForSong (song);

    if (numTracks <= 0 || trackIndex < 0 || trackIndex >= numTracks)
    {
        juce::MidiFile empty;
        empty.setTicksPerQuarterNote (kExportPpqn);
        return empty;
    }

    if (live.bank == nullptr || live.index < 0 || live.index >= numTracks)
        live = {};
    std::vector<BankSnapshot> trackSnaps;
    trackSnaps.reserve ((size_t) numTracks);
    for (int t = 0; t < numTracks; ++t)
        trackSnaps.push_back (t == live.index ? live.bank->snapshot() : instanceBank (song, t));

    const auto partBars = detail::songPartBars (song, trackSnaps, numParts, barsPerPart, beatsPerBar);

    const bool isLive = trackIndex == live.index;
    const auto tempBank = std::make_unique<PatternBank>(); // 120 KB: not on the stack
    if (! isLive)
        tempBank->load (trackSnaps[(size_t) trackIndex]);
    const PatternBank& source = isLive ? *live.bank : *tempBank;
    const auto& trackShapes = isLive && live.shapes != nullptr ? *live.shapes : shapes;
    const auto& ts = trackSnaps[(size_t) trackIndex];
    const auto play = isLive ? PlaySettings::of (ts, live.midiTranspose) : PlaySettings { ts.bendRange, ts.slideMode, ts.portaTime, 0 };

    juce::MidiMessageSequence trackSeq;
    const std::string trackName = song.tracks[(size_t) trackIndex].name.empty()
                                      ? ("Track " + std::to_string (trackIndex + 1))
                                      : song.tracks[(size_t) trackIndex].name;
    trackSeq.addEvent (juce::MidiMessage::textMetaEvent (3, juce::String::fromUTF8 (trackName.c_str())), 0.0);
    trackSeq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
    trackSeq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (beatsPerBar, 4), 0.0);

    double cursor = 0.0;
    for (int part = 0; part < numParts; ++part)
    {
        const auto marker = song.partNames[(size_t) part].empty()
                                ? ("Part " + juce::String (part + 1))
                                : juce::String::fromUTF8 (song.partNames[(size_t) part].c_str());
        trackSeq.addEvent (juce::MidiMessage::textMetaEvent (6, marker), cursor);
        cursor += (double) partBars[(size_t) part] * beatsPerBar * kExportPpqn;
    }

    const double end = detail::renderSongInto (source, trackShapes, partBars, beatsPerBar, bpm, play, trackSeq);
    trackSeq.addEvent (juce::MidiMessage::endOfTrack(), end);
    trackSeq.sort();
    trackSeq.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (kExportPpqn);
    file.addTrack (trackSeq);
    return file;
}

// Total bars for a single-bank whole song export.
inline int totalSongBars (const BankSnapshot& snap, int barsPerPart = 0, int beatsPerBar = 4)
{
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    const int numParts = std::clamp (usedPartCount (snap), 1, kPatterns);
    int total = 0;
    for (int part = 0; part < numParts; ++part)
        total += barsPerPart > 0 ? std::clamp (barsPerPart, 1, 64) : defaultPartBars (snap.patterns[(size_t) part], beatsPerBar, snap.bars[(size_t) part]);
    return total;
}

// Total bars for a multitrack song export (aligned across all tracks).
inline int totalMultiTrackSongBars (const LoadedSong& song, int barsPerPart = 0, int beatsPerBar = 4, LiveTrack live = {})
{
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    const int numTracks = (int) song.tracks.size();
    const int numParts = detail::usedPartCountForSong (song);
    if (live.bank == nullptr || live.index < 0 || live.index >= numTracks)
        live = {};
    std::vector<BankSnapshot> trackSnaps;
    trackSnaps.reserve ((size_t) numTracks);
    for (int t = 0; t < numTracks; ++t)
        trackSnaps.push_back (t == live.index ? live.bank->snapshot() : instanceBank (song, t));
    int total = 0;
    for (int b : detail::songPartBars (song, trackSnaps, numParts, barsPerPart, beatsPerBar))
        total += b;
    return total;
}

// Smart MIDI file stems (no extension) for Casal exports and drags.
inline juce::String partMidiFileStem (const juce::String& songName, const juce::String& trackName, int slot, const std::string& partName, int bars)
{
    const auto song = songName.trim().isEmpty() ? juce::String ("Casal") : songName.trim();
    const auto track = trackName.trim();
    const auto number = juce::String (slot + 1).paddedLeft ('0', 2);
    const auto part = juce::String::fromUTF8 (partName.c_str()).trim();
    const int safeBars = std::max (bars, 1);
    juce::String stem = song;
    if (track.isNotEmpty())
        stem += " - " + track;
    stem += " - " + number + (part.isEmpty() ? juce::String() : " " + part) + " (" + juce::String (safeBars) + "b)";
    return juce::File::createLegalFileName (stem);
}

inline juce::String trackSongMidiFileStem (const juce::String& songName, const juce::String& trackName, int totalBars)
{
    const auto song = songName.trim().isEmpty() ? juce::String ("Casal") : songName.trim();
    const auto track = trackName.trim().isEmpty() ? juce::String ("Track") : trackName.trim();
    return juce::File::createLegalFileName (song + " - " + track + " (" + juce::String (std::max (totalBars, 1)) + "b)");
}

inline juce::String allTracksMidiFileStem (const juce::String& songName, int totalBars)
{
    const auto song = songName.trim().isEmpty() ? juce::String ("Casal") : songName.trim();
    return juce::File::createLegalFileName (song + " - All tracks (" + juce::String (std::max (totalBars, 1)) + "b)");
}

// Multitrack whole-song sequential MIDI export across all tracks of a LoadedSong.
// Track 0 = conductor (tempo, time signature, part Marker meta-events); Tracks 1..T = one named track per song track,
// all aligned to the exact same part bar lengths (when `barsPerPart == 0`: the song's `bars` of the part, else the longest natural length
// across the tracks). `live` names the track this
// instance plays: that one comes from its live bank; the others from the song, without Transpose parameter or pinned voice.
inline juce::MidiFile exportMultiTrackSongMidi (const LoadedSong& song, int barsPerPart = 0, int beatsPerBar = 4, double bpm = 120.0, LiveTrack live = {})
{
    beatsPerBar = std::clamp (beatsPerBar, 1, 16);
    bpm = std::clamp (bpm, 20.0, 400.0);

    const auto& shapes = song.library != nullptr ? song.library->shapes : factoryShapes();
    const int numTracks = (int) song.tracks.size();
    const int numParts = detail::usedPartCountForSong (song);

    if (live.bank == nullptr || live.index < 0 || live.index >= numTracks)
        live = {};
    std::vector<BankSnapshot> trackSnaps;
    trackSnaps.reserve ((size_t) numTracks);
    for (int t = 0; t < numTracks; ++t)
        trackSnaps.push_back (t == live.index ? live.bank->snapshot() : instanceBank (song, t));

    // Align every track to the same bar length for each part.
    const auto partBars = detail::songPartBars (song, trackSnaps, numParts, barsPerPart, beatsPerBar);

    juce::MidiMessageSequence conductor;
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (beatsPerBar, 4), 0.0);

    double totalEnd = 0.0;
    for (int part = 0; part < numParts; ++part)
    {
        const auto marker = song.partNames[(size_t) part].empty()
                                ? ("Part " + juce::String (part + 1))
                                : juce::String::fromUTF8 (song.partNames[(size_t) part].c_str());
        conductor.addEvent (juce::MidiMessage::textMetaEvent (6, marker), totalEnd);
        totalEnd += (double) partBars[(size_t) part] * beatsPerBar * kExportPpqn;
    }
    conductor.addEvent (juce::MidiMessage::endOfTrack(), totalEnd);

    juce::MidiFile file;
    file.setTicksPerQuarterNote (kExportPpqn);
    file.addTrack (conductor);

    for (int t = 0; t < numTracks; ++t)
    {
        const bool isLive = t == live.index;
        const auto tempBank = std::make_unique<PatternBank>(); // 120 KB: not on the stack
        if (! isLive)
            tempBank->load (trackSnaps[(size_t) t]);
        const PatternBank& source = isLive ? *live.bank : *tempBank;
        const auto& trackShapes = isLive && live.shapes != nullptr ? *live.shapes : shapes;
        const auto& ts = trackSnaps[(size_t) t];
        const auto play = isLive ? PlaySettings::of (ts, live.midiTranspose) : PlaySettings { ts.bendRange, ts.slideMode, ts.portaTime, 0 };

        juce::MidiMessageSequence trackSeq;
        const std::string trackName = song.tracks[(size_t) t].name.empty()
                                          ? ("Track " + std::to_string (t + 1))
                                          : song.tracks[(size_t) t].name;
        trackSeq.addEvent (juce::MidiMessage::textMetaEvent (3, juce::String::fromUTF8 (trackName.c_str())), 0.0);

        const double end = detail::renderSongInto (source, trackShapes, partBars, beatsPerBar, bpm, play, trackSeq);
        trackSeq.addEvent (juce::MidiMessage::endOfTrack(), end);
        trackSeq.sort();
        trackSeq.updateMatchedPairs();
        file.addTrack (trackSeq);
    }

    return file;
}

// Writes the file (message thread), creating its folder if it is missing. One track is a format-0 file (the part), several a format-1 file.
// False if it could not be written.
inline bool writeMidiFile (const juce::MidiFile& midi, const juce::File& file)
{
    if (! file.getParentDirectory().createDirectory())
        return false;
    juce::TemporaryFile temp (file);
    if (auto out = temp.getFile().createOutputStream())
    {
        if (midi.writeTo (*out, midi.getNumTracks() == 1 ? 0 : 1))
        {
            out.reset(); // flush before the rename
            return temp.overwriteTargetFileWithTemporary();
        }
    }
    return false;
}
} // namespace casal
