#pragma once

// Readouts and voice scope shared by Compose and Lanes. No editor or host dependencies.
#include "CasalCycle.h"
#include "CasalHarmony.h"

namespace casal::ui
{
inline bool chordsAreHeard (const Snapshot& s)
{
    return s.voiceMode == VoiceChord || s.pitchMode[0] == PitchChord || s.pitchMode[1] == PitchChord;
}

// These lanes are stored and editable, but Smooth chooses their inversion automatically.
inline bool laneIsAutomatic (const Snapshot& played, int lane)
{
    return played.voiceMode == VoiceChord && played.voiceLeading && (lane == PitchA || lane == ProbAB || lane == PitchB);
}

struct LoopCut { int cell = 0; long long step = 0; };

// The first step the host loop cannot reach, with the chord that would play there.
inline LoopCut loopCut (const Snapshot& s, double endPpq)
{
    const auto step = (long long) std::floor (std::max (0.0, endPpq) * stepsPerBeat (s.rate) + 1e-6);
    auto rest = step % std::max (1LL, chordCycleSteps (s));
    int cell = 0;
    while (cell < s.chordLength - 1)
    {
        const int length = s.chordSteps[(size_t) cell] > 0 ? s.chordSteps[(size_t) cell] : s.stepsPerChord;
        if (rest < length) break;
        rest -= length;
        ++cell;
    }
    return { cell, step };
}

inline void setVoiceScope (PatternBank& bank, PatternBank::LockState scope)
{
    auto voice = bank.current().playedVoice();
    voice.on = true;
    if (scope == PatternBank::LockState::Open)
    {
        bank.setPinnedVoice ({});
        bank.setVoiceLock ({});
    }
    else
    {
        bank.setVoiceLock (voice);
        bank.setPinnedVoice (scope == PatternBank::LockState::Pinned ? voice : VoiceLock {});
    }
}
} // namespace casal::ui
