#pragma once

// How a pitch class is written on screen. Display only: the JSON files and the state keep the sharp names (CasalNames.h).
// A key with flats in its signature (F, Bb, Eb, Ab, Db major and their relative minors) writes Bb, not A#; so does Eb minor, and every other
// key writes sharps (G# minor).
#include "CasalScale.h"

namespace casal
{
// True when the notes of the key are better written with flats (Cm has Ab and Bb, not G# and A#).
inline bool prefersFlats (int root, int mode)
{
    const auto& s = scaleDef (mode);
    if (s.flatTonics >= 0)
        return (s.flatTonics >> (((root % 12) + 12) % 12)) & 1;
    bool minorThird = false, majorThird = false;
    for (int i = 0; i < s.size; ++i)
    {
        minorThird = minorThird || s.semis[i] == 3;
        majorThird = majorThird || s.semis[i] == 4;
    }
    const bool minorScale = minorThird && ! majorThird;
    if (minorScale && s.semis[1] != 1 && (((root % 12) + 12) % 12) == 3)
        return true; // Eb minor, not D# minor (with the flat second of Phrygian or Locrian the signature is of sharps)
    const int major = (((root + (minorScale ? 3 : 0)) % 12) + 12) % 12; // the relative major decides
    return major == 5 || major == 10 || major == 3 || major == 8 || major == 1;
}

inline const char* pitchClassName (int pc, bool flats)
{
    static const char* const sharp[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* const flat[12]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    const int i = ((pc % 12) + 12) % 12;
    return flats ? flat[i] : sharp[i];
}

// The tonic of a key as its chords are spelled: Db major but C# minor (the same rule as prefersFlats). Without a scale, the usual DAW spelling.
inline const char* tonicName (int root, int mode) { return pitchClassName (root, prefersFlats (root, mode)); }
inline const char* tonicName (int root) { return pitchClassName (root, ((root % 12) + 12) % 12 != 6); } // F#, not Gb
} // namespace casal
