#pragma once

// Import.mid (docs/CASAL.md §4 bis, C37): the notes of the user's own MIDI file become Gate, Pitch A, Length and Velocity of a pattern,
// in degrees of the scale the pattern already has. Pure (no editor), message thread (it allocates). The key and the chord lane are
// never touched, as with the generator. Locked cells are not kept: importing is an explicit replacement of the figure.
//   - The grid is the pattern's rate: a step is `ppq / stepsPerBeat` ticks. A note belongs to the nearest step; one that is more than
//     a quarter of a step away from it is counted as "off the grid" (it is still imported, quantised).
//   - One note per step (the melody lane is mono): with several notes in a step the highest stays.
//   - The loop is the notes' length rounded up to whole bars, at most 32 steps; notes after that are left out.
//   - A pitch that is not in the scale goes to the nearest degree below it. The line is moved up whole octaves if it would be under
//     degree 0, and clamped to the 24 degrees a cell holds; both are reported.
#include "CasalFigures.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace casal::midiimport
{
struct Report
{
    int notes = 0;          // note-ons in the file
    int used = 0;           // notes that ended up in the pattern
    int outOfScale = 0;     // moved to the degree below
    int offGrid = 0;        // more than a quarter of a step from the grid
    int chordNotes = 0;     // lower notes of a step that already had one
    int beyond = 0;         // after the 32 steps (or the loop) and left out
    int octavesUp = 0;      // the whole line was moved up this many octaves
    int clamped = 0;        // above the highest degree
    int steps = 0;          // length of the lanes written
    int bars = 0;
};

struct Result
{
    bool ok = false;
    juce::String error;
    Snapshot snapshot;
    Report report;
};

// What to tell the user before writing anything (the editor shows it in a dialog).
inline juce::String describe (const Report& r, int rate)
{
    static const char* const rates[kNumRates] = { "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T" };
    juce::String s;
    s << r.used << " of " << r.notes << " notes become " << r.steps << " steps (" << r.bars << (r.bars == 1 ? " bar" : " bars") << " at "
      << rates[std::clamp (rate, 0, kNumRates - 1)] << ").\n";
    const auto line = [&] (int n, const juce::String& text) { if (n > 0) s << "\n- " << n << " " << text; };
    line (r.outOfScale, "outside the scale: moved to the nearest degree below.");
    line (r.offGrid, "off the grid by more than a quarter of a step: quantised.");
    line (r.chordNotes, "played together with a higher note: left out (one note per step).");
    line (r.beyond, "after the first 32 steps: left out.");
    line (r.octavesUp, "octave(s) up: the line was under the lowest degree.");
    line (r.clamped, "above the highest degree: lowered to it.");
    s << "\n\nThe key and the chord lane stay as they are. Gate, Pitch A, Length and Velocity are replaced.";
    return s;
}

// `base` supplies the key, the scale, the rate and everything the import does not write.
inline Result importMidi (const juce::MidiFile& file, const Snapshot& base)
{
    Result out;
    const int ppq = file.getTimeFormat();
    if (ppq <= 0)
        return out.error = "SMPTE time is not supported; the file needs ticks per quarter note.", out;

    struct Note { double start, end; int pitch, velocity; };
    std::vector<Note> notes;
    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*file.getTrack (t));
        seq.updateMatchedPairs();
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto* e = seq.getEventPointer (i);
            if (! e->message.isNoteOn())
                continue;
            const double start = e->message.getTimeStamp();
            const double end = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : start + ppq / 4.0;
            notes.push_back ({ start, std::max (end, start), e->message.getNoteNumber(), e->message.getVelocity() });
        }
    }
    out.report.notes = (int) notes.size();
    if (notes.empty())
        return out.error = "The file has no notes.", out;

    const double stepTicks = (double) ppq / stepsPerBeat (base.rate);
    const int perBar = std::max (1, (int) std::lround (stepsPerBeat (base.rate) * 4.0));
    const auto& scale = scaleDef (base.mode);

    // Which step each note belongs to, and the loop length.
    struct Placed { int step; Note note; };
    std::vector<Placed> placed;
    int lastStep = 0;
    for (const auto& n : notes)
    {
        const double exact = n.start / stepTicks;
        const int step = (int) std::lround (exact);
        if (std::abs (exact - (double) step) > 0.25)
            ++out.report.offGrid;
        placed.push_back ({ step, n });
        lastStep = std::max (lastStep, step);
    }
    int span = ((lastStep + 1 + perBar - 1) / perBar) * perBar;
    if (span > kMaxSteps)
        span = std::max (1, (kMaxSteps / perBar) * perBar);
    if (span > kMaxSteps || span < 1)
        span = kMaxSteps;

    // One note per step: the highest.
    std::vector<const Placed*> chosen ((size_t) span, nullptr);
    for (const auto& p : placed)
    {
        if (p.step >= span)
        {
            ++out.report.beyond;
            continue;
        }
        auto& slot = chosen[(size_t) p.step];
        if (slot == nullptr)
            slot = &p;
        else
        {
            ++out.report.chordNotes;
            if (p.note.pitch > slot->note.pitch)
                slot = &p;
        }
    }

    // Pitch -> degree (octave * size + index of the scale note at or below the pitch class).
    const int rootNote = kBaseNote + rootSemitones (base.root);
    const auto degreeOf = [&] (int pitch, bool& inKey)
    {
        const int rel = pitch - rootNote;
        const int octave = (int) std::floor (rel / 12.0);
        const int pc = rel - octave * 12;
        int index = 0;
        inKey = false;
        for (int i = 0; i < scale.size; ++i)
            if (scale.semis[i] <= pc)
            {
                index = i;
                inKey = scale.semis[i] == pc;
            }
        return octave * scale.size + index;
    };
    std::vector<int> degrees ((size_t) span, 0);
    int lowest = 1 << 30;
    for (int i = 0; i < span; ++i)
        if (chosen[(size_t) i] != nullptr)
        {
            bool inKey = false;
            degrees[(size_t) i] = degreeOf (chosen[(size_t) i]->note.pitch, inKey);
            lowest = std::min (lowest, degrees[(size_t) i]);
            out.report.outOfScale += inKey ? 0 : 1;
        }
    int shift = 0;
    if (lowest < 0)
    {
        shift = (-lowest + scale.size - 1) / scale.size; // whole octaves, in degrees
        out.report.octavesUp = shift;
    }

    const int maxDegree = std::min (kMaxDegree, laneMax (PitchA));
    Figure f;
    f.pitchMode = { PitchScale, PitchScale };
    for (int l : { (int) Gate, (int) PitchA, (int) Length, (int) Velocity })
    {
        f.set[(size_t) l] = true;
        f.length[(size_t) l] = span;
        f.steps[(size_t) l].fill ((uint8_t) laneNeutral (l));
    }
    for (int i = 0; i < span; ++i)
    {
        const auto* p = chosen[(size_t) i];
        if (p == nullptr)
        {
            f.steps[Gate][(size_t) i] = 0;
            continue;
        }
        ++out.report.used;
        int d = degrees[(size_t) i] + shift * scale.size;
        if (d > maxDegree)
            d = maxDegree, ++out.report.clamped;
        f.steps[Gate][(size_t) i] = 1;
        f.steps[PitchA][(size_t) i] = (uint8_t) d;
        const double durSteps = (p->note.end - p->note.start) / stepTicks;
        f.steps[Length][(size_t) i] = (uint8_t) std::clamp ((int) std::lround (durSteps * 100.0), laneMin (Length), laneMax (Length));
        f.steps[Velocity][(size_t) i] = (uint8_t) std::clamp (p->note.velocity, laneMin (Velocity), laneMax (Velocity));
    }

    out.snapshot = base;
    applyFigure (out.snapshot, f);
    out.report.steps = span;
    out.report.bars = std::max (1, span / perBar);
    out.ok = out.snapshot.valid();
    if (! out.ok)
        out.error = "The imported pattern is not valid.";
    return out;
}

// Reads a .mid file from disk.
inline Result importMidiFile (const juce::File& path, const Snapshot& base)
{
    juce::FileInputStream in (path);
    juce::MidiFile file;
    Result bad;
    if (! in.openedOk() || ! file.readFrom (in))
        return bad.error = "That file is not a MIDI file.", bad;
    return importMidi (file, base);
}
} // namespace casal::midiimport
