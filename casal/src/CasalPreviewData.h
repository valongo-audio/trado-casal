#pragma once

// The live preview of the browsers of Casal: a copy of the part with the highlighted option applied, and what that copy plays over its
// first steps, taken from the real engine run offline (as CasalExport.h does). Pure, no JUCE; the editor builds it on the message thread, after 80 ms
// without the pointed row changing, and draws it in the LIVE PATTERN format. It never touches the part: the copy is a `Snapshot` by value.
#include "CasalChordEdit.h"
#include "CasalEngine.h"
#include "CasalProgressions.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace casal::ui
{
/** What a browser option changes in the copy of the part. */
enum class PreviewOption { Progression, Key, Length, Shape, Voicing, Strum, Passing, ChordType, ChordLength };

/** Puts option `index` of the list (the row of the browser) into the copy `s`, as the editor writes it. `cell`: the chord of the lane that Type and Length of one chord
    change. */
inline void applyPreviewOption (Snapshot& s, PreviewOption option, int index, const ProgressionTable* progressions = nullptr, int cell = 0)
{
    const auto at = (size_t) std::clamp (cell, 0, kMaxChords - 1);
    switch (option)
    {
        case PreviewOption::Progression:
            if (progressions != nullptr && index >= 0 && index < progressions->size())
                applyProgressionCells (s, progressions->items[(size_t) index]);
            break;
        case PreviewOption::Key:    s.root = std::clamp (index / kNumModes, 0, 11); s.mode = std::clamp (index % kNumModes, 0, kNumModes - 1); break;
        case PreviewOption::Length: s.stepsPerChord = std::clamp (index + 1, 1, kMaxStepsPerChord); break;
        case PreviewOption::Shape:  chordedit::setDefaultType (s, index); break;
        case PreviewOption::Voicing: s.voicing = std::max (index, 0); break;
        case PreviewOption::Strum:  s.strum = std::max (index, 0); break;
        case PreviewOption::Passing: s.passing = std::max (index, 0); break;
        case PreviewOption::ChordType:   s.chordQuality[at] = (uint8_t) std::clamp (index, 0, kMaxQualities); break;
        case PreviewOption::ChordLength: s.chordSteps[at] = (uint8_t) std::clamp (index, 0, kMaxStepsPerChord); break;
    }
}

/** The steps (0 < step < `steps`) where a chord of the lane begins, for the guides of the preview. */
inline std::vector<int> chordMarks (const Snapshot& s, int steps)
{
    std::vector<int> marks;
    const int length = std::max (s.chordLength, 1);
    int pos = 0;
    for (int i = 0; i < 64 && pos < steps; ++i)
    {
        const int n = s.chordSteps[(size_t) (i % length)];
        pos += n > 0 ? n : std::max (s.stepsPerChord, 1);
        if (pos > 0 && pos < steps)
            marks.push_back (pos);
    }
    return marks;
}

struct ChordEntry
{
    int step = 0; // where it enters, in steps from the start of the phrase
    int cell = 0; // its block in the chord lane
};

/** The chords that enter in the first `steps` of the phrase, each at the step its block begins (the durations of the blocks before it added up).
    The lane starts again after its last block; a block with the same chord as the one sounding does not enter again. */
inline std::vector<ChordEntry> chordEntries (const Snapshot& s, int steps)
{
    std::vector<ChordEntry> entries;
    const int length = std::max (s.chordLength, 1);
    for (int i = 0, pos = 0; pos < steps; ++i)
    {
        const int cell = i % length;
        const bool sounding = ! entries.empty() && s.chordDegree[(size_t) entries.back().cell] == s.chordDegree[(size_t) cell]
                              && s.chordQuality[(size_t) entries.back().cell] == s.chordQuality[(size_t) cell];
        if (! sounding)
            entries.push_back ({ pos, cell });
        const int n = s.chordSteps[(size_t) cell];
        pos += n > 0 ? n : std::max (s.stepsPerChord, 1);
    }
    return entries;
}

struct PreviewNote
{
    float step = 0.0f;      // where the note starts, in steps (a strum puts it after the step it belongs to)
    int note = 60;          // MIDI note
    bool passing = false;   // it belongs to a passing chord
};

struct PreviewData
{
    bool valid = false;
    Snapshot snap;                      // the copy of the part, with the option applied
    int steps = 1;                      // the steps shown: the longest of Gate and Pitch A, up to 32
    std::vector<int> marks;             // where a chord begins
    std::vector<PreviewNote> notes;     // what the engine plays over `steps` (note-ons only)
    int lo = 60, hi = 72;               // the range of the notes (at least an octave)
};

/** Runs the copy `s` through the real engine for its first `steps` and gathers the notes. Humanize and swing are left out: the preview shows the grid. */
inline PreviewData buildPreview (Snapshot s, const ChordShapes& shapes)
{
    s.swing = 50;
    s.humanizeTime = 0;
    s.humanizeVelocity = 0;

    PreviewData d;
    d.snap = s;
    d.steps = std::clamp (std::max (s.length[Gate], s.length[PitchA]), 1, kMaxSteps);
    d.marks = chordMarks (s, d.steps);

    auto pattern = std::make_unique<Pattern>();
    pattern->load (s);

    constexpr double sampleRate = 48000.0, bpm = 120.0;
    constexpr int block = 512;
    const double spb = stepsPerBeat (s.rate);
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    const long long total = (long long) std::ceil ((double) d.steps / spb / beatsPerSample);

    Engine engine;
    std::array<Event, Engine::kMaxEvents> out {};
    for (long long done = 0; done < total; done += block)
    {
        Transport t;
        t.playing = true;
        t.bpm = bpm;
        t.ppq = (double) done * beatsPerSample;
        const int n = (int) std::min<long long> (block, total - done);
        const int count = engine.process (*pattern, shapes, t, sampleRate, n, out.data());
        for (int i = 0; i < count; ++i)
        {
            const auto& e = out[(size_t) i];
            if (! e.on || e.cc || e.bend)
                continue;
            const double at = (t.ppq + (double) e.sample * beatsPerSample) * spb;
            if (at >= (double) d.steps)
                continue;
            // The step the note belongs to: the last one at or before it where the Gate plays (a strum never passes the next sounding step).
            long long k = (long long) std::floor (at + 1e-4);
            while (k > 0 && pattern->step (Gate, laneStepIndex (*pattern, Gate, k)) == 0)
                --k;
            Chord passing;
            d.notes.push_back ({ (float) at, e.note, passingChordAt (*pattern, shapes, k, passing) });
        }
    }
    if (! d.notes.empty())
    {
        d.lo = d.hi = d.notes.front().note;
        for (const auto& n : d.notes)
            d.lo = std::min (d.lo, n.note), d.hi = std::max (d.hi, n.note);
    }
    if (d.hi - d.lo < 11)
    {
        const int mid = (d.lo + d.hi) / 2;
        d.lo = mid - 6;
        d.hi = mid + 5;
    }
    d.valid = true;
    return d;
}
} // namespace casal::ui
