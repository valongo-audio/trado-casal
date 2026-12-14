#pragma once

// Chord resolution (docs/CASAL.md §4 bis). Pure, no JUCE, no allocation: runs on the audio thread. It knows no chord names:
// a quality is a row of intervals in a ChordShapes table (copied from the parsed chords.json), and "diatonic" stacks thirds
// inside the scale. Everything returns plain numbers in fixed arrays.
#include "CasalPattern.h"

#include <algorithm>
#include <array>

namespace casal
{
// Stateless dice: a hash of an absolute position, a salt and the pattern's seed (the engine's roll, the strum shuffle and the
// passing-chord decision are all this, so the same bar always sounds the same).
inline uint64_t hash64 (long long step, int lane, uint32_t seed)
{
    uint64_t x = (uint64_t) step * 0x9E3779B97F4A7C15ull ^ (uint64_t) (lane + 1) * 0xBF58476D1CE4E5B9ull ^ (uint64_t) seed * 0x94D049BB133111EBull;
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27; x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return x;
}
// Voicings, strums and passing chords as plain numbers (docs/CASAL.md §4 bis), built from voicings.json, strums.json and passing.json
// by the message thread and only read by the audio thread (they live inside ChordShapes).
inline constexpr int kMaxStrumMs = 250;       // longest delay of a strummed note
inline constexpr int kMaxPassingSteps = 8;    // a passing chord lasts at most this many steps

struct VoicingShapes
{
    int size = 0;
    std::array<int, kMaxVoicings> count {};
    std::array<std::array<int8_t, kMaxVoices>, kMaxVoicings> index {}; // chord note indices; i = note (i mod n) plus (i div n) octaves
};

enum StrumOrder { StrumUp = 0, StrumDown, StrumAlternate, StrumRandom, kNumStrumOrders };
struct StrumShapes
{
    int size = 0;
    std::array<int, kMaxStrums> order {};
    std::array<std::array<int16_t, kMaxVoices>, kMaxStrums> offsetMs {};   // delay of the n-th note played
    std::array<std::array<int8_t, kMaxVoices>, kMaxStrums> velocity {};    // velocity delta of the n-th note played
};

enum PassingMode { PassDegrees = 0, PassSemitones };
struct PassingShapes
{
    int size = 0;
    std::array<int, kMaxPassing> steps {};    // how many last steps of a chord it takes
    std::array<int, kMaxPassing> mode {};     // PassDegrees: shift in scale degrees; PassSemitones: shift of the root in semitones
    std::array<int, kMaxPassing> amount {};
    std::array<int, kMaxPassing> quality {};  // -1 = the target chord's own quality cell, 0 = Auto, n = quality table entry n-1
    std::array<int, kMaxPassing> chance {};   // 1-100: how often it plays when its steps come
};

// Plain numbers of the quality table, immutable once the processor has built it (message thread).
struct ChordShapes
{
    int size = 0;
    std::array<int, kMaxQualities> count {};
    std::array<std::array<int8_t, kMaxChordNotes>, kMaxQualities> intervals {};
    VoicingShapes voicings;
    StrumShapes strums;
    PassingShapes passing;
};

struct Chord
{
    int count = 0;
    int root = 0;                                  // absolute semitone of the chord root (before clamping to MIDI)
    std::array<int, kMaxChordNotes> offset {};     // semitones above the root, ascending, first is 0
};

// Degree to semitones above the root, also for negative degrees (a passing chord a degree below the tonic is the 7th of the octave below).
inline int degreeSemitonesSigned (int mode, int degree)
{
    const auto& sc = scaleDef (mode);
    int octave = degree / sc.size, rem = degree % sc.size;
    if (rem < 0) { rem += sc.size; --octave; }
    return octave * 12 + sc.semis[rem];
}

// Semitones above the key's tonic for a chord cell's degree: 0..11 = diatonic scale degree, 12..23 = chromatic semitone offset.
inline int chordRootSemitones (int mode, int degree)
{
    return isChromaticDegree (degree) ? chromaticSemitones (degree) : degreeSemitonesSigned (mode, degree);
}

// The chord of one lane cell. `quality` is the cell value: 0 = Auto, n = shapes entry n-1.
//   Auto, Diatonic (scale degree): the scale's own triad (root, third, fifth stacked in scale degrees).
//   Auto, Diatonic (chromatic):    a major triad built on the chromatic root (bVII, bVI, bIII, bII...).
//   Auto, FixedShape:              the pattern's `shape` quality moved in parallel to the root.
// A quality index outside the table falls back to Auto, so a state written for a bigger table never reads out of bounds.
inline Chord resolveChord (const ChordShapes& shapes, int rootNote, int mode, int degree, int quality, int harmonize, int shape)
{
    Chord c;
    c.root = kBaseNote + rootSemitones (rootNote) + chordRootSemitones (mode, degree);

    int entry = quality - 1;                           // -1 = Auto
    if (entry < 0 && harmonize == FixedShape)
        entry = shape;
    if (entry >= 0 && entry < shapes.size)
    {
        c.count = shapes.count[(size_t) entry];
        for (int i = 0; i < c.count; ++i)
            c.offset[(size_t) i] = shapes.intervals[(size_t) entry][(size_t) i];
        return c;
    }

    if (isChromaticDegree (degree))
    {
        c.count = 3;
        c.offset[0] = 0;
        c.offset[1] = 4;
        c.offset[2] = 7;
        return c;
    }

    c.count = 3;
    for (int i = 0; i < c.count; ++i)
        c.offset[(size_t) i] = degreeSemitonesSigned (mode, degree + 2 * i) - degreeSemitonesSigned (mode, degree);
    return c;
}

// Note `index` of the chord: index i = chord note (i mod n) plus (i / n) octaves. Clamped to MIDI range.
inline int chordNote (const Chord& c, int index)
{
    const int n = std::max (c.count, 1), i = std::max (index, 0);
    return std::clamp (c.root + c.offset[(size_t) (i % n)] + 12 * (i / n), 0, 127);
}

// Note `index` of the chord without clamping: index i = chord note (i mod n) plus (i div n) octaves, floor division, so a negative
// index goes below the root (a drop voicing uses them). The caller clamps to the MIDI range.
inline int chordNoteIndex (const Chord& c, int index)
{
    const int n = std::max (c.count, 1);
    int octave = index / n, rem = index % n;
    if (rem < 0) { rem += n; --octave; }
    return c.root + c.offset[(size_t) rem] + 12 * octave;
}

// The notes of a chord voiced as a voicing: its indices shifted by `inversion` (the pitch lane: 1 = first inversion), then the whole
// set moved by octaves to sit inside the register [low, high] (the octave with the least overflow; the closest to the written one
// on a tie). Ascending, no repeated note, at most kMaxVoices. A voicing index outside the table is the plain chord.
struct Voicing
{
    int count = 0;
    std::array<int, kMaxVoices> note {};
};

inline void sortUnique (Voicing& v)
{
    std::sort (v.note.begin(), v.note.begin() + v.count);
    v.count = (int) (std::unique (v.note.begin(), v.note.begin() + v.count) - v.note.begin());
}

inline Voicing voiceChord (const Chord& c, const VoicingShapes& vs, int voicing, int inversion)
{
    Voicing v;
    if (voicing >= 0 && voicing < vs.size)
    {
        v.count = vs.count[(size_t) voicing];
        for (int i = 0; i < v.count; ++i)
            v.note[(size_t) i] = chordNoteIndex (c, vs.index[(size_t) voicing][(size_t) i] + inversion);
    }
    else
    {
        v.count = std::min (c.count, kMaxVoices);
        for (int i = 0; i < v.count; ++i)
            v.note[(size_t) i] = chordNoteIndex (c, i + inversion);
    }
    sortUnique (v);
    return v;
}

// One note moved by whole octaves into the register [low, high] (the octave with the least overflow, the closest to the written one on a tie):
// what the Range does to the mono voices (Notes and Arpeggio, C91). The chord voice fits its whole voicing instead, see fitRegister.
inline int foldIntoRegister (int note, int low, int high)
{
    int best = note, bestOver = 1 << 30;
    for (int o = -8; o <= 8; ++o)
    {
        const int n = note + 12 * o;
        const int over = std::max (0, low - n) + std::max (0, n - high);
        if (over < bestOver || (over == bestOver && std::abs (o) < std::abs ((best - note) / 12)))
        {
            bestOver = over;
            best = n;
        }
    }
    return best;
}

// Moves a voicing by whole octaves into the register [low, high]; returns the shift in semitones.
inline int fitRegister (const Voicing& v, int low, int high)
{
    int best = 0, bestOver = 1 << 30;
    for (int o = -8; o <= 8; ++o)
    {
        const int lo = v.note[0] + 12 * o, hi = v.note[(size_t) (v.count - 1)] + 12 * o;
        const int over = std::max (0, low - lo) + std::max (0, hi - high);
        if (over < bestOver || (over == bestOver && std::abs (o) < std::abs (best / 12)))
        {
            bestOver = over;
            best = 12 * o;
        }
    }
    return best;
}

// Voice leading (docs/CASAL.md §4 bis, the algorithm of the Voicing Toolkit): among the inversions of the voicing that fit the register
// (every inversion at every octave that keeps all notes inside it), take the one with the most notes in common with the previous
// chord; on a tie the least total movement (each note to its nearest previous note); on a tie the lowest bass. Without a previous
// chord that is simply the lowest bass. If nothing fits the register, the candidates with the least overflow compete.
inline constexpr int kLeadSlack = 3; // how much further out of the register a chord may go so as not to repeat the previous voicing

inline Voicing leadVoicing (const Chord& c, const VoicingShapes& vs, int voicing, int low, int high, const Voicing* previous,
                            bool mustDiffer = false)
{
    struct Candidate { Voicing v; int overflow; };
    constexpr int kMaxCandidates = 8 * 20;
    std::array<Candidate, kMaxCandidates> list {};
    int n = 0, bestOverflow = 1 << 30;

    for (int inversion = 0; inversion < std::max (c.count, 1) && n < kMaxCandidates; ++inversion)
    {
        const auto base = voiceChord (c, vs, voicing, inversion);
        const int lo = base.note[0], hi = base.note[(size_t) (base.count - 1)];
        // Octave shifts that keep every note inside [low, high]: ceil((low - lo) / 12) .. floor((high - hi) / 12).
        const auto floorDiv = [] (int x, int y) { return x / y - ((x % y != 0) && ((x < 0) != (y < 0)) ? 1 : 0); };
        const int first = -floorDiv (lo - low, 12);  // smallest octave shift o with lo + 12 o >= low
        const int lastShift = floorDiv (high - hi, 12); // largest o with hi + 12 o <= high
        if (first <= lastShift)
        {
            for (int o = first; o <= lastShift && n < kMaxCandidates; ++o)
            {
                Candidate cand { base, 0 };
                for (int i = 0; i < cand.v.count; ++i)
                    cand.v.note[(size_t) i] += 12 * o;
                list[(size_t) n++] = cand;
                bestOverflow = 0;
            }
        }
        else
        {
            Candidate cand { base, 0 };
            const int move = fitRegister (base, low, high);
            for (int i = 0; i < cand.v.count; ++i)
                cand.v.note[(size_t) i] += move;
            cand.overflow = std::max (0, low - cand.v.note[0]) + std::max (0, cand.v.note[(size_t) (cand.v.count - 1)] - high);
            list[(size_t) n++] = cand;
            bestOverflow = std::min (bestOverflow, cand.overflow);
        }
    }

    // A different chord must be heard as one: two chords that share most of their notes can have an inversion that is
    // note for note the previous voicing, and the most common notes would pick it. Those are left out when another candidate sticks
    // out of the register at most kLeadSlack semitones more than the best one.
    const auto repeats = [previous] (const Voicing& v)
    { return v.count == previous->count && std::equal (v.note.begin(), v.note.begin() + v.count, previous->note.begin()); };
    int allowed = bestOverflow;
    bool avoidRepeat = false;
    if (mustDiffer && previous != nullptr)
    {
        int fresh = 1 << 30;
        for (int i = 0; i < n; ++i)
            if (! repeats (list[(size_t) i].v))
                fresh = std::min (fresh, list[(size_t) i].overflow);
        avoidRepeat = fresh <= bestOverflow + kLeadSlack;
        if (avoidRepeat)
            allowed = fresh;
    }

    int best = -1, bestCommon = -1, bestMove = 1 << 30;
    for (int i = 0; i < n; ++i)
    {
        const auto& cand = list[(size_t) i];
        if (cand.overflow != allowed || (avoidRepeat && repeats (cand.v)))
            continue;
        int common = 0, move = 0;
        if (previous != nullptr && previous->count > 0)
            for (int a = 0; a < cand.v.count; ++a)
            {
                int nearest = 1 << 30;
                for (int b = 0; b < previous->count; ++b)
                {
                    nearest = std::min (nearest, std::abs (cand.v.note[(size_t) a] - previous->note[(size_t) b]));
                    common += cand.v.note[(size_t) a] == previous->note[(size_t) b] ? 1 : 0;
                }
                move += nearest;
            }
        const bool better = best < 0 || common > bestCommon || (common == bestCommon && (move < bestMove
                            || (move == bestMove && cand.v.note[0] < list[(size_t) best].v.note[0])));
        if (better)
        {
            best = i;
            bestCommon = common;
            bestMove = move;
        }
    }
    return best >= 0 ? list[(size_t) best].v : Voicing {};
}

// Where the chord lane is at absolute global step `k`: chord cells last their own `steps`, or the lane's stepsPerChord when a cell has none.
// `index` counts chords absolutely (pass x length + cell), so it keeps counting across repetitions of the progression. At most 64 additions, no
// state: the same step always gives the same answer (a jump, a repeated bar or an export agree).
struct ChordSpan
{
    long long index = 0; // absolute chord number
    int cell = 0;        // its cell in the lane
    int pos = 0;         // steps into the chord
    int len = 1;         // steps the chord lasts
};

template <typename P>
inline int chordCellSteps (const P& p, int cell)
{
    const int n = p.chordSteps (cell);
    return n > 0 ? n : std::max (p.stepsPerChord(), 1);
}

// Steps of one pass of the progression: the sum of its chords' steps.
template <typename P>
inline long long chordLaneSteps (const P& p)
{
    long long total = 0;
    for (int c = 0, n = p.chordLength(); c < n; ++c)
        total += chordCellSteps (p, c);
    return std::max (total, 1ll);
}

template <typename P>
inline ChordSpan chordSpanAt (const P& p, long long k)
{
    const int length = std::max (p.chordLength(), 1);
    const long long total = chordLaneSteps (p);
    long long pass = k / total, rest = k % total;
    if (rest < 0)
        rest += total, --pass;
    int cell = 0;
    while (cell < length - 1 && rest >= chordCellSteps (p, cell))
        rest -= chordCellSteps (p, cell++);
    return { pass * length + cell, cell, (int) rest, chordCellSteps (p, cell) };
}

// The chord of cell `m` of the progression counted in absolute chords (m = step / steps per chord), as the chord lane has it.
template <typename P>
inline Chord baseChordAt (const P& p, const ChordShapes& shapes, long long m)
{
    const int length = p.chordLength();
    const int cell = (int) (((m % length) + length) % length);
    return resolveChord (shapes, p.getRoot(), p.getMode(), p.chordDegree (cell), p.chordQuality (cell), p.getHarmonize(), p.getShape());
}

// The notes of a chord as a set of pitch classes (bit 0 = C): two chords with the same set are the same harmony.
inline unsigned chordPitchClasses (const Chord& c)
{
    unsigned set = 0;
    for (int i = 0; i < c.count; ++i)
        set |= 1u << ((c.root + c.offset[(size_t) i]) % 12);
    return set;
}

// The voicing of absolute chord `m` with voice leading. It chains from the first chord of the current pass of the progression
// (whose voicing has no previous chord), so it depends only on where we are: a jump, a repeated bar or an export sound the same.
template <typename P>
inline Voicing leadChain (const P& p, const ChordShapes& shapes, long long m)
{
    const int length = p.chordLength();
    const long long m0 = m - (((m % length) + length) % length);
    Voicing v;
    unsigned before = 0;
    bool have = false;
    for (long long i = m0; i <= m; ++i)
    {
        const auto chord = baseChordAt (p, shapes, i);
        const auto set = chordPitchClasses (chord);
        if (! have || set != before) // the same notes again: the hands do not move
            v = leadVoicing (chord, shapes.voicings, p.getVoicing(), p.getRegisterLow(), p.getRegisterHigh(), have ? &v : nullptr, have);
        before = set;
        have = true;
    }
    return v;
}

// A passing chord (docs/CASAL.md §4 bis): in the last N steps of a chord, another chord is played, computed from the NEXT chord by the
// rule of the pattern's passing table entry. Whether it plays is decided once per chord by a hash of the chord's number, the seed and
// the rule's chance, so all its steps agree and a repeated bar sounds the same. Returns false when there is none at this step.
template <typename P>
inline bool passingChordAt (const P& p, const ChordShapes& shapes, long long k, Chord& out)
{
    const int rule = p.getPassing() - 1;
    if (rule < 0 || rule >= shapes.passing.size)
        return false;
    const auto span = chordSpanAt (p, k);
    const long long m = span.index;
    const int steps = std::min (shapes.passing.steps[(size_t) rule], span.len);
    if (span.pos < span.len - steps || (int) ((hash64 (m, 30, p.getSeed()) >> 11) % 100) >= shapes.passing.chance[(size_t) rule])
        return false;

    const int length = p.chordLength();
    const int cell = (span.cell + 1) % length; // the next chord
    const int degree = p.chordDegree (cell), quality = p.chordQuality (cell);
    const int ruleQuality = shapes.passing.quality[(size_t) rule], amount = shapes.passing.amount[(size_t) rule];

    if (shapes.passing.mode[(size_t) rule] == PassDegrees)
    {
        // A scale degree off the next chord's: its own quality ("same"), the diatonic one (Auto) or the table's.
        int baseDegree = degree;
        if (isChromaticDegree (degree))
        {
            const auto& sc = scaleDef (p.getMode());
            const int semi = chromaticSemitones (degree);
            baseDegree = 0;
            for (int d = 0; d < sc.size; ++d)
                if (sc.semis[d] <= semi)
                    baseDegree = d;
        }
        out = resolveChord (shapes, p.getRoot(), p.getMode(), baseDegree + amount, ruleQuality < 0 ? quality : ruleQuality, p.getHarmonize(), p.getShape());
        return true;
    }
    // Semitones: the next chord's root moved by `amount`; its quality is the next chord's ("same" or Auto) or the table's.
    out = resolveChord (shapes, p.getRoot(), p.getMode(), degree, ruleQuality > 0 ? ruleQuality : quality, p.getHarmonize(), p.getShape());
    out.root = std::clamp (out.root + amount, 0, 127);
    return true;
}

// The chord playing at absolute global step `k`: the chord cell the lane is in (chordSpanAt), or the
// passing chord in the last steps of it when the pattern has one.
template <typename P>
inline Chord chordAtStep (const P& p, const ChordShapes& shapes, long long k)
{
    Chord passing;
    if (passingChordAt (p, shapes, k, passing))
        return passing;
    const int cell = chordSpanAt (p, k).cell;
    return resolveChord (shapes, p.getRoot(), p.getMode(), p.chordDegree (cell), p.chordQuality (cell), p.getHarmonize(), p.getShape());
}
} // namespace casal
