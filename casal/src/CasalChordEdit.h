#pragma once

// What the Harmony block offers and does on the chord lane, pure: the types of a chord at one click in its Edit row, their short names, the default
// type of the lane (In key, or one type for every chord) as one list, and where an added chord goes. Message thread only.
#include "CasalChords.h"
#include "CasalPattern.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <vector>

namespace casal::chordedit
{
/** The short name of a type on a button: "maj7", "m9", "sus4". A type that a song brought has its own suffix, or its id when it has none. */
inline std::string shortName (const Quality& q)
{
    static const char* const kNamed[] = { "maj", "min", "dim", "aug", "power", "m6", "m7", "m9", "m11", "madd9", "mmaj7", "m7b5", "dim7" };
    for (const auto* id : kNamed)
        if (q.id == id)
            return q.id;
    return q.suffix.empty() ? q.id : q.suffix;
}

/** The types of one click for chord `cell`, as values of the lane (table index + 1): the most used ones of its family (major, minor or
    diminished), and its own when it is another. A chord with no third (sus4, power) stays in the family of its degree. */
inline std::vector<int> commonTypes (const Snapshot& s, int cell, const QualityTable& table)
{
    std::vector<int> out;
    if (cell < 0 || cell >= s.chordLength)
        return out;
    const int degree = s.chordDegree[(size_t) cell], own = s.chordQuality[(size_t) cell];
    const auto shapes = table.shapes();
    const auto hasThird = [] (const Chord& c) { return c.count > 1 && (c.offset[1] == 3 || c.offset[1] == 4); };
    auto chord = resolveChord (shapes, s.root, s.mode, degree, own, s.harmonize, s.shape);
    if (! hasThird (chord))
        chord = resolveChord (shapes, s.root, s.mode, degree, 0, Diatonic, 0);

    static const char* const kMajor[] = { "maj", "maj7", "7", "add9", "sus4" };
    static const char* const kMinor[] = { "min", "m7", "m9", "madd9", "sus4" };
    static const char* const kDim[] = { "dim", "m7b5", "dim7", "min" };
    const bool minor = chord.count > 1 && chord.offset[1] == 3, dim = minor && chord.count > 2 && chord.offset[2] == 6;
    const auto take = [&] (const char* const* ids, size_t n)
    {
        for (size_t i = 0; i < n; ++i)
            if (const int q = table.indexOf (ids[i]); q >= 0)
                out.push_back (q + 1);
    };
    if (dim)
        take (kDim, std::size (kDim));
    else if (minor)
        take (kMinor, std::size (kMinor));
    else
        take (kMajor, std::size (kMajor));
    if (own > 0 && std::find (out.begin(), out.end(), own) == out.end())
        out.push_back (own);
    return out;
}

/** The default type as one list: 0 = In key (each degree its own chord), 1..size = that type of the table for every chord. */
inline int defaultType (const Snapshot& s) { return s.harmonize == FixedShape ? s.shape + 1 : 0; }

inline void setDefaultType (Snapshot& s, int index)
{
    s.harmonize = index > 0 ? FixedShape : Diatonic;
    if (index > 0) // In key keeps the last shape: it is what a song made before says
        s.shape = std::clamp (index - 1, 0, kMaxQualities - 1);
}

/** ◀ ▶ over that list, round and round. */
inline int steppedDefaultType (int index, int tableSize, int direction)
{
    const int n = std::max (tableSize, 0) + 1;
    return ((index + direction) % n + n) % n;
}

/** Turns the lane one place: +1 puts the last chord first. */
inline bool rotateChords (Snapshot& s, int direction)
{
    const int len = s.chordLength;
    if (len <= 1 || len > kMaxChords)
        return false;
    const auto by = ((direction % len) + len) % len;
    const auto turn = [&] (auto& cells) { std::rotate (cells.begin(), cells.begin() + (len - by) % len, cells.begin() + len); };
    turn (s.chordDegree);
    turn (s.chordQuality);
    turn (s.chordSteps);
    return true;
}
} // namespace casal::chordedit
