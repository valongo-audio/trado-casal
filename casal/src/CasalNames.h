#pragma once

// The names a JSON file uses for Casal's enums (lane keys, rates, roots, pitch modes, harmonization, voices): shared by the preset
// file and by the figure and style tables. Message thread only; plain constants.
#include "CasalPattern.h"

namespace casal::preset
{
inline const char* const kLaneKeys[kLanes] = { "gate", "pitchA", "probAB", "pitchB", "hold", "slide", "length", "ratchet", "chance", "octave", "transpose", "velocity", "offset", "bend", "cc1", "cc2", "cc3" };
// The speed of a lane against the steps: index - 2 is the shift.
inline const char* const kLaneRates[5] = { "/4", "/2", "x1", "x2", "x4" };
inline const char* const kDirections[kNumDirections] = { "forward", "reverse", "pingpong", "random" };
inline const char* const kRates[kNumRates] = { "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T" };
inline const char* const kRoots[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
// The scale names (scaleDef (m).name) as an array, to read them like the other enums.
inline const std::array<const char*, kNumModes>& kScales()
{
    static const auto names = [] { std::array<const char*, kNumModes> a {}; for (int m = 0; m < kNumModes; ++m) a[(size_t) m] = scaleDef (m).name; return a; }();
    return names;
}
inline const char* const kPitchModes[kNumPitchModes] = { "scale", "chord" };
inline const char* const kHarmonize[kNumHarmonize] = { "diatonic", "fixedShape" };
inline const char* const kVoices[kNumVoiceModes] = { "mono", "chord" };
} // namespace casal::preset
