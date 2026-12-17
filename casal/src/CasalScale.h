#pragma once

// Scales and degree -> MIDI note. Pure, no JUCE: shared by the engine, the editor and the tests.
#include <algorithm>

namespace casal
{
inline constexpr int kNumModes = 34;
inline constexpr int kBaseNote = 48; // C3 (Logic naming C2... the plugin names it by number only): degree 0 of root C

struct ScaleDef
{
    const char* name;
    int size;
    int semis[12];
    int flatTonics = -1; // bit n: with tonic n the scale is written with flats; -1 = the key signature of the relative major decides
};

inline const ScaleDef& scaleDef (int mode)
{
    static constexpr ScaleDef table[kNumModes] = {
        { "Major",            7,  { 0, 2, 4, 5, 7, 9, 11 } },
        { "Natural minor",    7,  { 0, 2, 3, 5, 7, 8, 10 } },
        { "Harmonic minor",   7,  { 0, 2, 3, 5, 7, 8, 11 } },
        { "Melodic minor",    7,  { 0, 2, 3, 5, 7, 9, 11 } },
        { "Dorian",           7,  { 0, 2, 3, 5, 7, 9, 10 } },
        { "Phrygian",         7,  { 0, 1, 3, 5, 7, 8, 10 } },
        { "Lydian",           7,  { 0, 2, 4, 6, 7, 9, 11 } },
        { "Mixolydian",       7,  { 0, 2, 4, 5, 7, 9, 10 } },
        { "Locrian",          7,  { 0, 1, 3, 5, 6, 8, 10 } },
        { "Major pentatonic", 5,  { 0, 2, 4, 7, 9 } },
        { "Minor pentatonic", 5,  { 0, 3, 5, 7, 10 } },
        { "Blues",            6,  { 0, 3, 5, 6, 7, 10 } },
        { "Whole tone",       6,  { 0, 2, 4, 6, 8, 10 } },
        { "Chromatic",        12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        // The index is saved in the plug-in state: new scales go at the end.
        { "Harmonic major",        7,  { 0, 2, 4, 5, 7, 8, 11 }, 0x52b },
        { "Double harmonic major", 7,  { 0, 1, 4, 5, 7, 8, 11 }, 0x5ad },
        { "Hungarian minor",       7,  { 0, 2, 3, 6, 7, 8, 11 }, 0x52b },
        { "Neapolitan minor",      7,  { 0, 1, 3, 5, 7, 8, 11 }, 0x6ad },
        { "Neapolitan major",      7,  { 0, 1, 3, 5, 7, 9, 11 }, 0x5ad },
        { "Phrygian dominant",     7,  { 0, 1, 4, 5, 7, 8, 10 }, 0x6ad },
        { "Dorian b2",             7,  { 0, 1, 3, 5, 7, 9, 10 }, 0x6ad },
        { "Dorian #4",             7,  { 0, 2, 3, 6, 7, 9, 10 }, 0x52b },
        { "Lydian augmented",      7,  { 0, 2, 4, 6, 8, 9, 11 }, 0x54a },
        { "Lydian dominant",       7,  { 0, 2, 4, 6, 7, 9, 10 }, 0x52a },
        { "Mixolydian b6",         7,  { 0, 2, 4, 5, 7, 8, 10 }, 0x5a9 },
        { "Locrian #2",            7,  { 0, 2, 3, 5, 6, 8, 10 }, 0x6a5 },
        { "Altered",               7,  { 0, 1, 3, 4, 6, 8, 10 }, 0xab5 },
        { "Whole-half diminished", 8,  { 0, 2, 3, 5, 6, 8, 9, 11 }, 0x52b },
        { "Half-whole diminished", 8,  { 0, 1, 3, 4, 6, 7, 9, 10 }, 0x5a9 },
        { "Augmented",             6,  { 0, 3, 4, 7, 8, 11 }, 0x5a9 },
        { "Major blues",           6,  { 0, 2, 3, 4, 7, 9 }, 0x5ab },
        { "Hirajoshi",             5,  { 0, 2, 3, 7, 8 }, 0x4ad },
        { "In-sen",                5,  { 0, 1, 5, 7, 10 }, 0x6a5 },
        { "Iwato",                 5,  { 0, 1, 5, 6, 10 }, 0x7ad },
    };
    return table[std::clamp (mode, 0, kNumModes - 1)];
}

// The tonic as semitones from kBaseNote: C to F go up (0..5), F# to B go down (-6..-1), so a change of key keeps the register instead of
// climbing almost an octave (B is one semitone under C, not eleven over it). Any whole number of octaves in `root` is kept as it is.
inline constexpr int rootSemitones (int root) { return root % 12 >= 6 ? root - 12 : root; }

// A degree beyond the scale size climbs an octave per `size` degrees.
inline int degreeToSemitones (int mode, int degree)
{
    const auto& s = scaleDef (mode);
    degree = std::max (degree, 0);
    return (degree / s.size) * 12 + s.semis[degree % s.size];
}

inline int noteFor (int root, int mode, int degree)
{
    return std::clamp (kBaseNote + rootSemitones (root) + degreeToSemitones (mode, degree), 0, 127);
}

// True when the pitch class (0-11, absolute) belongs to the scale rooted at `root`.
inline bool inScale (int root, int mode, int pitchClass)
{
    const auto& s = scaleDef (mode);
    const int rel = ((pitchClass - root) % 12 + 12) % 12;
    for (int i = 0; i < s.size; ++i)
        if (s.semis[i] == rel)
            return true;
    return false;
}
} // namespace casal
