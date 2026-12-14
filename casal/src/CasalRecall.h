#pragma once

// Pattern recall by MIDI: a range of 32 input notes (one per part) picks the part, and the change happens at once, at the
// next step or at the next bar. Pure and allocation-free (audio thread); the processor splits the block at the switch time.
#include <algorithm>
#include <cmath>

namespace casal
{
enum RecallMode { RecallOff = 0, RecallImmediate, RecallNextStep, RecallNextBar, kNumRecallModes };

// What moves the steps: the host clock (the default), each input note (every note plays the next step, so the rhythm is
// yours), or the clock with a note that sends the sequence back to its first step.
enum AdvMode { AdvClock = 0, AdvMidi, AdvReset, kNumAdvModes };

// How the clock follows the host transport: Host uses the DAW ppq directly; Free runs its own counter across
// host loop wraps, resetting to 0 on Stop -> Play and resyncing to host ppq on a manual seek.
enum ClockMode { ClockHost = 0, ClockFree, kNumClockModes };

inline constexpr int kRecallNotes = 32;       // one note per part: the number of parts of a bank (kPatterns, CasalPattern.h)
inline constexpr int kRecallDefaultNote = 0;  // C-2 with C3 = MIDI 60 (Studio Pro, Logic): the range is C-2..G0 = 0..31, below the transpose range C1..C3

// Position in quarter notes where a recall requested at `ppq` takes effect. Grid boundaries are straight (swing ignored), and a
// request exactly on a boundary takes that boundary.
inline double recallSwitchPpq (int mode, double ppq, double stepsPerBeat, double beatsPerBar)
{
    constexpr double eps = 1e-9;
    if (mode == RecallNextStep && stepsPerBeat > 0.0)
        return std::ceil (ppq * stepsPerBeat - eps) / stepsPerBeat;
    if (mode == RecallNextBar && beatsPerBar > 0.0)
        return std::ceil (ppq / beatsPerBar - eps) * beatsPerBar;
    return ppq; // Immediate
}

// Note name with C3 = MIDI 60 (the octave numbering of Studio Pro and Logic): 24 = "C0", 60 = "C3", 0 = "C-2".
inline const char* noteNameBase (int note)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((note % 12) + 12) % 12];
}
inline int noteOctave (int note) { return (note >= 0 ? note / 12 : -((-note + 11) / 12)) - 2; }

// The pattern a note recalls, or -1 when the note is outside the range of kRecallNotes notes starting at `baseNote`.
inline int recallPatternForNote (int note, int baseNote)
{
    return note >= baseNote && note < baseNote + kRecallNotes ? note - baseNote : -1;
}

// Whether an input note advances (MIDI mode) or resets (Reset mode) the sequence: every note that is not already taken by the recall notes
// (while recall is on) or by the transpose / chord follow range (while one of them is on). With those off, every note counts.
inline bool isAdvanceNote (int note, bool recallOn, int recallFirst, bool rangeOn, int rangeLow, int rangeHigh)
{
    if (recallOn && note >= recallFirst && note < recallFirst + kRecallNotes)
        return false;
    return ! (rangeOn && note >= rangeLow && note <= rangeHigh);
}

// Transpose by MIDI: a note in [low, high] transposes the sequence live; the middle note is zero. The last note
// played stays in effect (a latch) until another one in the range replaces it.
inline constexpr int kTransposeDefaultLow = 36, kTransposeDefaultHigh = 60; // C1..C3 with C3 = 60: the middle note is C2 (48)
inline constexpr int kNoTranspose = -1000;

inline int transposeCentre (int low, int high) { return (low + high) / 2; }

// Semitones for an input note, or kNoTranspose when the note is outside the range. Never more than +-24 (the range is clamped).
inline int transposeForNote (int note, int low, int high)
{
    if (note < low || note > high)
        return kNoTranspose;
    return std::clamp (note - transposeCentre (low, high), -24, 24);
}
} // namespace casal
