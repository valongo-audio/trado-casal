#pragma once

// Capturing a progression (docs/CASAL.md §4 bis, C20): from the notes held at one moment to a cell of the chord lane (scale degree and
// quality), and from a list of such cells to the lane. Message thread only (reads the quality table). Pure functions, no state:
// the part that listens to the MIDI input and the UI that starts and stops a capture come later.
// Unlike chord follow (C16, which plays the held notes as they are and recognizes nothing), capture has to name the chord, because
// the lane stores a degree and a quality; the names come from chords.json, nothing is programmed here.
#include "CasalChords.h"

#include <optional>

namespace casal
{
struct DetectedChord
{
    int degree = 0;  // degree of the scale (0-11) of the chord's root
    int quality = 0; // lane quality cell: 0 = Auto (the diatonic triad of that degree), n = entry n-1 of chords.json
    bool operator== (const DetectedChord& o) const { return degree == o.degree && quality == o.quality; }
};

namespace capture
{
inline uint16_t rotateMask (uint16_t mask, int by) // pitch-class set moved down by `by` semitones (a chord seen from another root)
{
    by = ((by % 12) + 12) % 12;
    return (uint16_t) (((mask >> by) | (mask << (12 - by))) & 0xFFF);
}

inline uint16_t qualityMask (const Quality& q)
{
    uint16_t m = 0;
    for (int i = 0; i < q.count; ++i)
        m = (uint16_t) (m | (1 << (q.intervals[(size_t) i] % 12)));
    return m;
}

// Degree of the scale (rooted at `root`) that sits on pitch class `pc`, or -1 if the scale has no such note.
inline int degreeOf (int root, int mode, int pc)
{
    const auto& scale = scaleDef (mode);
    const int rel = ((pc - root) % 12 + 12) % 12;
    for (int d = 0; d < scale.size; ++d)
        if (scale.semis[d] == rel)
            return d;
    return -1;
}

// The pitch classes of the diatonic triad on `degree` (grado, +2, +4), as the lane's Auto plays it.
inline uint16_t autoTriadMask (int mode, int degree)
{
    uint16_t m = 0;
    const int base = degreeToSemitones (mode, degree);
    for (int step : { 0, 2, 4 })
        m = (uint16_t) (m | (1 << ((degreeToSemitones (mode, degree + step) - base + 1200) % 12)));
    return m;
}
} // namespace capture

// Names the chord made by `notes` (MIDI note numbers, any order, octaves and repeats allowed) in the scale rooted at `root`.
// The root is the lowest note's pitch class if a quality fits from there; otherwise the first note of the set that makes a known
// quality (an inversion). nullopt when fewer than two pitch classes are held, no quality of the table matches exactly, or the chord's
// root is not a note of the scale (the lane stores degrees: use the Chromatic scale to capture those).
inline std::optional<DetectedChord> detectChord (const int* notes, int count, int root, int mode, const QualityTable& qualities)
{
    if (count < 2)
        return std::nullopt;
    uint16_t held = 0;
    int bass = notes[0];
    for (int i = 0; i < count; ++i)
    {
        held = (uint16_t) (held | (1 << (((notes[i] % 12) + 12) % 12)));
        bass = std::min (bass, notes[i]);
    }
    if ((held & (held - 1)) == 0) // a single pitch class
        return std::nullopt;

    const int bassPc = ((bass % 12) + 12) % 12;
    // Pass 1: prefer a diatonic root belonging to the scale (preserves inversions whose diatonic root exists).
    for (int attempt = 0; attempt < 12; ++attempt)
    {
        const int pc = attempt == 0 ? bassPc : (bassPc + attempt) % 12; // the bass first, then upwards: a stable order
        if (! (held & (1 << pc)))
            continue;
        const auto seen = capture::rotateMask (held, pc);
        for (int q = 0; q < qualities.size; ++q)
        {
            if (capture::qualityMask (qualities.items[(size_t) q]) != seen)
                continue;
            const int degree = capture::degreeOf (root, mode, pc);
            if (degree < 0)
                continue; // this reading puts the root off the scale; another diatonic root may fit
            const bool isAuto = capture::autoTriadMask (mode, degree) == seen && qualities.items[(size_t) q].count == 3;
            return DetectedChord { degree, isAuto ? 0 : q + 1 };
        }
    }
    // Pass 2: recognize borrowed / chromatic chord roots (e.g. bVII, bVI, bII, secondary dominants).
    for (int attempt = 0; attempt < 12; ++attempt)
    {
        const int pc = attempt == 0 ? bassPc : (bassPc + attempt) % 12;
        if (! (held & (1 << pc)))
            continue;
        const auto seen = capture::rotateMask (held, pc);
        for (int q = 0; q < qualities.size; ++q)
        {
            if (capture::qualityMask (qualities.items[(size_t) q]) != seen)
                continue;
            const int semi = ((pc - root) % 12 + 12) % 12;
            return DetectedChord { chromaticDegree (semi), q + 1 };
        }
    }
    return std::nullopt;
}

// Writes captured chords into the snapshot's chord lane (the first kMaxChords, at least one) with `stepsPerChord` steps each, and
// returns how many were written. Does not touch anything else: the figure and the scale stay as they were.
inline int applyCapturedProgression (Snapshot& s, const DetectedChord* chords, int count, int stepsPerChord)
{
    const int n = std::clamp (count, 0, kMaxChords);
    if (n == 0)
        return 0;
    s.chordDegree.fill (0);
    s.chordQuality.fill (0);
    s.chordSteps.fill (0); // every captured chord lasts stepsPerChord
    for (int i = 0; i < n; ++i)
    {
        s.chordDegree[(size_t) i] = (uint8_t) chords[i].degree;
        s.chordQuality[(size_t) i] = (uint8_t) chords[i].quality;
    }
    s.chordLength = n;
    s.stepsPerChord = std::clamp (stepsPerChord, 1, kMaxStepsPerChord);
    return n;
}

// Turns a stream of input notes into chords: a chord starts with the first note pressed while none is held and closes when the
// last held note is released, so staggered attacks and notes let go one at a time still make one chord. The chord is every note pressed
// in between (any octave) named by detectChord. Message thread only; no state beyond two 128-bit sets.
class CaptureSession
{
public:
    struct Result
    {
        bool closed = false;                 // a chord just ended
        std::optional<DetectedChord> chord;  // its name, if it has one (a single note or a cluster does not)
    };

    void reset() { held = current = {}; }
    bool anyHeld() const { return held[0] != 0 || held[1] != 0; }

    Result note (int n, bool on, int root, int mode, const QualityTable& qualities)
    {
        Result r;
        if (n < 0 || n > 127)
            return r;
        if (on)
        {
            if (! anyHeld())
                current = {}; // a new chord
            set (held, n, true);
            set (current, n, true);
            return r;
        }
        if (! get (held, n))
            return r;
        set (held, n, false);
        if (anyHeld())
            return r;

        std::array<int, 128> notes {};
        int count = 0;
        for (int i = 0; i < 128; ++i)
            if (get (current, i))
                notes[(size_t) count++] = i;
        r.closed = true;
        r.chord = detectChord (notes.data(), count, root, mode, qualities);
        current = {};
        return r;
    }

private:
    using Set = std::array<uint64_t, 2>;
    static bool get (const Set& s, int n) { return (s[(size_t) (n >> 6)] >> (n & 63)) & 1u; }
    static void set (Set& s, int n, bool on)
    {
        auto& word = s[(size_t) (n >> 6)];
        const uint64_t bit = uint64_t (1) << (n & 63);
        word = on ? (word | bit) : (word & ~bit);
    }

    Set held {}, current {};
};
} // namespace casal

