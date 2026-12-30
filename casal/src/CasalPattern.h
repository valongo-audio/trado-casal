#pragma once

// Casal pattern model. Pure C++ (no JUCE): read by the audio thread, written by the UI thread.
// One cell = one std::atomic<uint8_t>; every lane has its own length (1-32). Fixed arrays, no allocation.
#include "CasalRecall.h"
#include "CasalScale.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>

namespace casal
{
inline constexpr int kMaxSteps = 32;
inline constexpr int kLanes = 17;
inline constexpr int kCcLanes = 3;
inline constexpr int kMaxDegree = 24; // two octaves of a 12-note scale; larger scales are clamped at the cell

// The first four lanes are always on; the other seven can be hidden (phase 5). A hidden lane is not evaluated and the engine
// uses its neutral value instead (laneNeutral).
enum Lane { Gate = 0, PitchA, ProbAB, PitchB, Hold, Slide, Length, Ratchet, Chance, Octave, Transpose, Velocity,
             Offset, Bend, Cc1, Cc2, Cc3 };
inline constexpr bool isFixedLane (int lane) { return lane <= PitchB; }
inline constexpr bool isCcLane (int lane) { return lane >= Cc1 && lane <= Cc3; }
// Controller number of a CC lane: 0..127, or kCcOff (128): the lane sends nothing. A new lane starts Off, so turning it on never moves anything
// in the synth by surprise (a lane left at 0 on CC 11 silenced the instrument, C83); each pattern can choose a number.
inline constexpr int kCcOff = 128;
inline constexpr int kDefaultCc[kCcLanes] = { kCcOff, kCcOff, kCcOff };

// Chord lane (docs/CASAL.md §4 bis). Not one of the uint8 step lanes: each cell holds a degree and a quality.
inline constexpr int kMaxQualities = 64;      // size of the quality table (CasalChords.h); a quality cell indexes into it (the audio reads these tables, so they keep a fixed cap)
inline constexpr int kMaxChordNotes = 8;
inline constexpr int kMaxVoicings = 64, kMaxStrums = 64, kMaxPassing = 64; // sizes of the voicing, strum and passing tables
inline constexpr int kMaxVoices = 8;                                      // notes of a chord that can sound at once
inline constexpr int kMaxChords = 64;         // chord lane length 1-64
inline constexpr int kMaxStepsPerChord = 64;  // 1-64 steps per chord; a cell with 0 steps uses the lane's stepsPerChord
inline constexpr int kMaxChordDegree = 11;       // diatonic root degree of the scale (12 = the largest scale)
inline constexpr int kChromaticDegreeBase = 12;  // 12..23 = chromatic root offset (0..11 semitones above key tonic; modal interchange / secondary dominants, C113)
inline constexpr int kMaxChordDegreeCell = 23;   // full range of chordDegree cell: 0..11 diatonic, 12..23 chromatic
inline constexpr bool isChromaticDegree (int degree) noexcept { return degree >= kChromaticDegreeBase && degree <= kMaxChordDegreeCell; }
inline constexpr int chromaticDegree (int semitonesFromTonic) noexcept { return kChromaticDegreeBase + ((semitonesFromTonic % 12 + 12) % 12); }
inline constexpr int chromaticSemitones (int degree) noexcept { return degree - kChromaticDegreeBase; }
// Quality cell: 0 = Auto, n = entry n-1 of the quality table (1..kMaxQualities).
enum Harmonize { Diatonic = 0, FixedShape, kNumHarmonize };
enum PitchMode { PitchScale = 0, PitchChord, kNumPitchModes };

// Voice (docs/CASAL.md §4 bis): Mono plays one note per step; Chord plays the whole chord with the pattern's voicing, inside a
// register. The voicing, strum and passing chord are indices into the data tables (voicings.json, strums.json, passing.json).
enum VoiceMode { VoiceMono = 0, VoiceChord, kNumVoiceModes };
inline constexpr int kDefaultRegisterLow = 48, kDefaultRegisterHigh = 72; // C2..C4 with C3 = 60

// Humanize (C55, as Trado's Groove): per part, 0 = off. Timing delays every step by 0..kMaxHumanizeTime ms (only late, so the grid never
// goes ahead of the host); velocity adds +/- 0..kMaxHumanizeVelocity. Both are a stateless hash of the step and the seed: same bar, same result.
inline constexpr int kMaxHumanizeTime = 20, kMaxHumanizeVelocity = 30;
// Offset lane: a step's notes move by -63..+63 ms (the cell holds 0..126, neutral 63). Whatever the offset and the humanize say, a note
// never moves more than just under half the gap to its neighbours, so two notes never cross (the engine clamps it).
inline constexpr int kMaxOffsetMs = 63;
// Live host Transpose parameter: instance-level semitone transposition (-24..+24), added on top of MIDI transpose.
inline constexpr int kMinHostTranspose = -24, kMaxHostTranspose = 24;

// Cell value ranges (one uint8 per cell). Octave and Transpose are stored with an offset so the cell stays unsigned:
// Octave -2..+2 is 0..4 (neutral 2), Transpose -24..+24 semitones is 0..48 (neutral 24).
inline constexpr int laneMax (int lane)
{
    switch (lane)
    {
        case Gate: case Hold: case Slide: return 1;
        case ProbAB: case Chance: case Length: return 100;
        case Ratchet: return 8;
        case Octave: return 4;
        case Transpose: return 48;
        case Offset: return 2 * kMaxOffsetMs;
        case Bend: return 126;
        case Velocity: case Cc1: case Cc2: case Cc3: return 127;
        default: return kMaxDegree;
    }
}
inline constexpr int laneMin (int lane) { return lane == Length ? 5 : lane == Ratchet || lane == Velocity ? 1 : 0; }
// What a hidden lane evaluates to, and what a new cell holds. Length 80 % is the fixed gate of the MVP (C1, C8).
inline constexpr int laneNeutral (int lane)
{
    switch (lane)
    {
        case Length: return 80;
        case Ratchet: return 1;
        case Chance: return 100;
        case Octave: return 2;
        case Transpose: return 24;
        case Offset: return kMaxOffsetMs;
        case Bend: return 63; // the pitch bend lane: 0..126, 63 = centre; its full scale is the bend range of Settings
        case Velocity: return 100;
        default: return 0;
    }
}

// How each lane walks its steps: a lane reads step `(global step + rotation)` through its direction. Rotation is -31..+31.
enum LaneDirection { DirForward = 0, DirReverse, DirPingPong, DirRandom, kNumDirections };
inline constexpr int kMaxRotation = kMaxSteps - 1;

// Speed of a lane against the steps: -2..+2 = divided by 4, by 2, as the steps, times 2, times 4. Only the lanes that modulate have one
// (the Gate, Hold, Slide, Length, Ratchet and Chance belong to the step that sounds).
inline constexpr int kMaxRateShift = 2;
inline constexpr bool canRateLane (int lane)
{
    return lane == PitchA || lane == ProbAB || lane == PitchB || lane == Octave || lane == Transpose || lane == Velocity || lane == Offset || lane == Bend
        || (lane >= Cc1 && lane <= Cc3);
}

enum Rate { Rate4 = 0, Rate8, Rate16, Rate32, Rate8T, Rate16T, kNumRates };
inline constexpr double stepsPerBeat (int rate)
{
    constexpr double table[kNumRates] = { 1.0, 2.0, 4.0, 8.0, 3.0, 6.0 };
    return table[std::clamp (rate, 0, kNumRates - 1)];
}

// Default weight of Gate step `i` when a figure gives none: the metric position at the given rate (a bar is four beats): the downbeat
// is a fixed hit, then the beats, then the half beats, then the rest.
inline int defaultStepWeight (int rate, int i)
{
    const int perBeat = std::max (1, (int) std::lround (stepsPerBeat (rate)));
    const int p = i % (perBeat * 4);
    if (p == 0)
        return 100;
    if (p % perBeat == 0)
        return p == 2 * perBeat ? 90 : 80;
    if (perBeat % 2 == 0 && p % (perBeat / 2) == 0)
        return 55;
    return 30;
}

// Plain copy of everything saved: the state code validates one of these whole before touching the live pattern.
struct Snapshot
{
    std::array<int, kLanes> length {};
    std::array<std::array<uint8_t, kMaxSteps>, kLanes> steps {};
    std::array<bool, kLanes> laneOn {};  // the four fixed lanes are always on
    std::array<int, kCcLanes> ccNumber { kDefaultCc[0], kDefaultCc[1], kDefaultCc[2] }; // controller number of Cc1..Cc3
    std::array<uint32_t, kLanes> locks {}; // cell locks, bit i = step i (UI only: Randomize and Reset skip a locked cell)
    int root = 0, mode = 1, rate = Rate16, swing = 50, velocity = 100, channel = 1;
    int humanizeTime = 0, humanizeVelocity = 0;
    std::array<int, kLanes> direction {}, rotation {}, rateShift {}; // per lane: how it walks its steps  and how fast; forward, 0 and 0 = as before
    uint32_t seed = 1;

    // Harmony: chord lane, how a degree becomes a chord, and how Pitch A / Pitch B read their value.
    int chordLength = 4, stepsPerChord = 16;
    std::array<uint8_t, kMaxChords> chordDegree {}, chordQuality {};
    std::array<uint8_t, kMaxChords> chordSteps {}; // per chord: 0 = stepsPerChord, else 1-64
    int harmonize = Diatonic;
    int shape = 0; // FixedShape: quality table index used by the cells set to Auto

    // Chord voice: mono or chord, the voicing (table index), the register in MIDI notes, voice leading on or off, the strum and the
    // passing chord (0 = none, n = table entry n-1).
    int voiceMode = VoiceMono, voicing = 0, registerLow = kDefaultRegisterLow, registerHigh = kDefaultRegisterHigh;
    bool voiceLeading = true;
    int strum = 0, passing = 0;
    std::array<int, 2> pitchMode { PitchScale, PitchScale }; // [0] = Pitch A, [1] = Pitch B

    // Everything compared, for the undo history: an edit that left the snapshot as it was is not an edit.
    bool operator== (const Snapshot& o) const
    {
        return length == o.length && steps == o.steps && laneOn == o.laneOn && ccNumber == o.ccNumber && locks == o.locks && root == o.root && mode == o.mode
            && direction == o.direction && rotation == o.rotation && rateShift == o.rateShift && rate == o.rate && swing == o.swing && humanizeTime == o.humanizeTime && humanizeVelocity == o.humanizeVelocity && velocity == o.velocity && channel == o.channel && seed == o.seed && chordLength == o.chordLength
            && stepsPerChord == o.stepsPerChord && chordDegree == o.chordDegree && chordQuality == o.chordQuality && chordSteps == o.chordSteps
            && harmonize == o.harmonize && shape == o.shape && voiceMode == o.voiceMode && voicing == o.voicing && registerLow == o.registerLow
            && registerHigh == o.registerHigh && voiceLeading == o.voiceLeading && strum == o.strum && passing == o.passing && pitchMode == o.pitchMode;
    }
    bool operator!= (const Snapshot& o) const { return ! (*this == o); }

    Snapshot()
    {
        for (int l = 0; l < kLanes; ++l)
        {
            steps[(size_t) l].fill ((uint8_t) laneNeutral (l));
            laneOn[(size_t) l] = isFixedLane (l);
        }
    }

    bool valid() const
    {
        for (int n : ccNumber)
            if (n < 0 || n > kCcOff)
                return false;
        if (voiceMode < 0 || voiceMode >= kNumVoiceModes || voicing < 0 || voicing >= kMaxVoicings || registerLow < 0 || registerHigh > 127
            || registerLow >= registerHigh || strum < 0 || strum > kMaxStrums || passing < 0 || passing > kMaxPassing)
            return false;
        if (chordLength < 1 || chordLength > kMaxChords || stepsPerChord < 1 || stepsPerChord > kMaxStepsPerChord
            || harmonize < 0 || harmonize >= kNumHarmonize || shape < 0 || shape >= kMaxQualities)
            return false;
        for (int i = 0; i < kMaxChords; ++i)
            if (chordDegree[(size_t) i] > kMaxChordDegreeCell || chordQuality[(size_t) i] > kMaxQualities || chordSteps[(size_t) i] > kMaxStepsPerChord)
                return false;
        for (int m : pitchMode)
            if (m < 0 || m >= kNumPitchModes)
                return false;

        for (int l = 0; l < kLanes; ++l)
        {
            if (length[(size_t) l] < 1 || length[(size_t) l] > kMaxSteps)
                return false;
            for (auto v : steps[(size_t) l])
                if (v < laneMin (l) || v > laneMax (l))
                    return false;
            if (isFixedLane (l) && ! laneOn[(size_t) l])
                return false;
            if (direction[(size_t) l] < 0 || direction[(size_t) l] >= kNumDirections || rotation[(size_t) l] < -kMaxRotation || rotation[(size_t) l] > kMaxRotation
                || rateShift[(size_t) l] < -kMaxRateShift || rateShift[(size_t) l] > kMaxRateShift || (rateShift[(size_t) l] != 0 && ! canRateLane (l)))
                return false;
        }
        return root >= 0 && root < 12 && mode >= 0 && mode < kNumModes && rate >= 0 && rate < kNumRates
            && swing >= 50 && swing <= 75 && humanizeTime >= 0 && humanizeTime <= kMaxHumanizeTime && humanizeVelocity >= 0
            && humanizeVelocity <= kMaxHumanizeVelocity && velocity >= 1 && velocity <= 127 && channel >= 1 && channel <= 16;
    }
};

// Pure edits on a Snapshot's chord lane: degree, quality and per-chord steps always move together.
// All four respect 1 <= chordLength <= kMaxChords and leave `s` untouched when returning false.
inline bool insertChord (Snapshot& s, int at, uint8_t degree = 0, uint8_t quality = 0, uint8_t steps = 0)
{
    if (s.chordLength < 1 || s.chordLength >= kMaxChords || at < 0 || at > s.chordLength)
        return false;
    for (int i = s.chordLength; i > at; --i)
    {
        s.chordDegree[(size_t) i]  = s.chordDegree[(size_t) (i - 1)];
        s.chordQuality[(size_t) i] = s.chordQuality[(size_t) (i - 1)];
        s.chordSteps[(size_t) i]   = s.chordSteps[(size_t) (i - 1)];
    }
    s.chordDegree[(size_t) at]  = (uint8_t) std::clamp ((int) degree,  0, kMaxChordDegreeCell);
    s.chordQuality[(size_t) at] = (uint8_t) std::clamp ((int) quality, 0, kMaxQualities);
    s.chordSteps[(size_t) at]   = (uint8_t) std::clamp ((int) steps,   0, kMaxStepsPerChord);
    ++s.chordLength;
    return true;
}

inline bool removeChord (Snapshot& s, int index)
{
    if (s.chordLength <= 1 || s.chordLength > kMaxChords || index < 0 || index >= s.chordLength)
        return false;
    for (int i = index; i + 1 < s.chordLength; ++i)
    {
        s.chordDegree[(size_t) i]  = s.chordDegree[(size_t) (i + 1)];
        s.chordQuality[(size_t) i] = s.chordQuality[(size_t) (i + 1)];
        s.chordSteps[(size_t) i]   = s.chordSteps[(size_t) (i + 1)];
    }
    --s.chordLength;
    s.chordDegree[(size_t) s.chordLength]  = 0;
    s.chordQuality[(size_t) s.chordLength] = 0;
    s.chordSteps[(size_t) s.chordLength]   = 0;
    return true;
}

// Inserts a contiguous copy of cells [from, from + count) right after that span.
inline bool duplicateChords (Snapshot& s, int from, int count)
{
    if (count < 1 || from < 0 || s.chordLength < 1 || s.chordLength > kMaxChords
        || from + count > s.chordLength || s.chordLength + count > kMaxChords)
        return false;
    const int insertAt = from + count;
    for (int i = s.chordLength - 1; i >= insertAt; --i)
    {
        s.chordDegree[(size_t) (i + count)]  = s.chordDegree[(size_t) i];
        s.chordQuality[(size_t) (i + count)] = s.chordQuality[(size_t) i];
        s.chordSteps[(size_t) (i + count)]   = s.chordSteps[(size_t) i];
    }
    for (int k = 0; k < count; ++k)
    {
        s.chordDegree[(size_t) (insertAt + k)]  = s.chordDegree[(size_t) (from + k)];
        s.chordQuality[(size_t) (insertAt + k)] = s.chordQuality[(size_t) (from + k)];
        s.chordSteps[(size_t) (insertAt + k)]   = s.chordSteps[(size_t) (from + k)];
    }
    s.chordLength += count;
    return true;
}

inline bool moveChord (Snapshot& s, int from, int to)
{
    if (s.chordLength < 1 || s.chordLength > kMaxChords
        || from < 0 || from >= s.chordLength || to < 0 || to >= s.chordLength || from == to)
        return false;
    const uint8_t d = s.chordDegree[(size_t) from];
    const uint8_t q = s.chordQuality[(size_t) from];
    const uint8_t st = s.chordSteps[(size_t) from];
    if (from < to)
    {
        for (int i = from; i < to; ++i)
        {
            s.chordDegree[(size_t) i]  = s.chordDegree[(size_t) (i + 1)];
            s.chordQuality[(size_t) i] = s.chordQuality[(size_t) (i + 1)];
            s.chordSteps[(size_t) i]   = s.chordSteps[(size_t) (i + 1)];
        }
    }
    else
    {
        for (int i = from; i > to; --i)
        {
            s.chordDegree[(size_t) i]  = s.chordDegree[(size_t) (i - 1)];
            s.chordQuality[(size_t) i] = s.chordQuality[(size_t) (i - 1)];
            s.chordSteps[(size_t) i]   = s.chordSteps[(size_t) (i - 1)];
        }
    }
    s.chordDegree[(size_t) to]  = d;
    s.chordQuality[(size_t) to] = q;
    s.chordSteps[(size_t) to]   = st;
    return true;
}

// The Voice lock of an instance: one voice for the 32 parts of its track. `pitchA` is part of it because *Play as* is the voice
// mode plus the mode of Pitch A. Closed, every part plays this and keeps its own underneath. It travels to the audio thread packed
// in one atomic, so a range is never read half written; an open lock packs to 0.
struct VoiceLock
{
    bool on = false;
    int voiceMode = VoiceMono, voicing = 0, registerLow = kDefaultRegisterLow, registerHigh = kDefaultRegisterHigh;
    bool voiceLeading = true;
    int strum = 0, passing = 0;
    int pitchA = PitchScale;

    // Two open locks are the same one, whatever they were left holding.
    bool operator== (const VoiceLock& o) const { return pack() == o.pack(); }
    bool operator!= (const VoiceLock& o) const { return ! (*this == o); }

    // The voice a part has, as a lock (open).
    static VoiceLock of (const Snapshot& s)
    {
        return { false, s.voiceMode, s.voicing, s.registerLow, s.registerHigh, s.voiceLeading, s.strum, s.passing, s.pitchMode[0] };
    }

    // What a part plays: its snapshot with the voice of a closed lock on top.
    void applyTo (Snapshot& s) const
    {
        if (! on)
            return;
        s.voiceMode = voiceMode; s.voicing = voicing; s.registerLow = registerLow; s.registerHigh = registerHigh;
        s.voiceLeading = voiceLeading; s.strum = strum; s.passing = passing; s.pitchMode[0] = pitchA;
    }

    bool valid() const
    {
        return ! on
               || (voiceMode >= 0 && voiceMode < kNumVoiceModes && voicing >= 0 && voicing < kMaxVoicings && registerLow >= 0 && registerHigh <= 127
                   && registerLow < registerHigh && strum >= 0 && strum <= kMaxStrums && passing >= 0 && passing <= kMaxPassing && pitchA >= 0
                   && pitchA < kNumPitchModes);
    }

    uint64_t pack() const
    {
        if (! on)
            return 0;
        const auto bits = [] (int v, int shift) { return (uint64_t) (v & 0xff) << shift; };
        return 1u | bits (voiceMode, 8) | bits (voicing, 16) | bits (registerLow, 24) | bits (registerHigh, 32) | bits (strum, 40) | bits (passing, 48)
               | ((uint64_t) (pitchA & 0x0f) << 56) | ((uint64_t) (voiceLeading ? 1 : 0) << 60);
    }

    static VoiceLock unpack (uint64_t v)
    {
        if (v == 0)
            return {};
        const auto byte = [v] (int shift) { return (int) ((v >> shift) & 0xff); };
        return { true, byte (8), byte (16), byte (24), byte (32), ((v >> 60) & 1u) != 0, byte (40), byte (48), (int) ((v >> 56) & 0x0f) };
    }
};
static_assert (kMaxVoicings <= 255 && kMaxStrums <= 255 && kMaxPassing <= 255, "VoiceLock packs each of them in a byte");

// Everything one part holds, one atomic per value. A Pattern keeps three of them (see Pattern).
struct PatternStore
{
    std::array<std::array<std::atomic<uint8_t>, kMaxSteps>, kLanes> cells {};
    std::array<std::atomic<int>, kLanes> lengths {};
    std::array<std::atomic<bool>, kLanes> shown {};
    std::array<std::atomic<int>, kCcLanes> ccNumbers { { { kDefaultCc[0] }, { kDefaultCc[1] }, { kDefaultCc[2] } } };
    std::array<std::atomic<uint32_t>, kLanes> lockBits {};
    std::array<std::atomic<int>, kLanes> directions {}, rotations {}, rateShifts {};
    std::atomic<int> root { 0 }, mode { 1 }, rate { Rate16 }, swing { 50 }, velocity { 100 }, channel { 1 };
    std::atomic<int> humanizeTimeValue { 0 }, humanizeVelocityValue { 0 };
    std::atomic<uint32_t> seed { 1 };
    std::array<std::atomic<uint8_t>, kMaxChords> chordDeg {}, chordQual {}, chordStp {};
    std::atomic<int> chordLen { 4 }, perChord { 16 }, harmonizeMode { Diatonic }, shapeQuality { 0 };
    std::array<std::atomic<int>, 2> pitchModes {};
    std::atomic<int> voiceModeValue { VoiceMono }, voicingValue { 0 }, registerLowValue { kDefaultRegisterLow },
                     registerHighValue { kDefaultRegisterHigh }, strumValue { 0 }, passingValue { 0 };
    std::atomic<bool> voiceLeadingValue { true };
};

// The reading and writing API of a part, written once over whichever PatternStore `D::store()` names (Pattern: the published one,
// PatternWriter: the one being filled, PatternView: the one an audio block pinned). Setters and `load` write that store.
template <class D>
class PatternApi
{
public:

    // A cleared pattern: no steps, every lane at its neutral value, one chord (I, Auto), the default scale and clock.
    static Snapshot emptySnapshot()
    {
        Snapshot s;
        s.length.fill (16);
        s.chordLength = 1;
        return s;
    }

    // True when the pattern would play at least one step (a Gate cell on inside its length).
    bool hasNotes() const
    {
        for (int i = 0; i < length (Gate); ++i)
            if (step (Gate, i) != 0)
                return true;
        return false;
    }

    static Snapshot defaultSnapshot()
    {
        Snapshot s;
        s.length.fill (16);
        s.length[PitchB] = 12;
        constexpr uint8_t gate[16] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1 };
        constexpr uint8_t pa[16]   = { 0, 2, 4, 2, 5, 4, 2, 0, 3, 4, 6, 4, 2, 4, 7, 4 };
        constexpr uint8_t pb[12]   = { 7, 9, 11, 9, 7, 4, 5, 7, 9, 12, 11, 9 };
        for (int i = 0; i < 16; ++i)
        {
            s.steps[Gate][(size_t) i] = gate[i];
            s.steps[PitchA][(size_t) i] = pa[i];
            s.steps[ProbAB][(size_t) i] = (uint8_t) (i % 4 == 3 ? 50 : 0);
        }
        for (int i = 0; i < 12; ++i)
            s.steps[PitchB][(size_t) i] = pb[i];
        constexpr uint8_t degrees[4] = { 0, 4, 5, 3 }; // I V vi IV, all Auto; no sound change while the pitch modes are Scale
        for (int i = 0; i < 4; ++i)
            s.chordDegree[(size_t) i] = degrees[i];
        return s;
    }

    // Default part 1 for File -> New song (and a fresh plugin instance): demo lanes in C Natural minor, Play as Chords, i-bVI-bIII-bVII.
    static Snapshot newSongSnapshot()
    {
        auto s = defaultSnapshot();
        s.voiceMode = VoiceChord;
        constexpr uint8_t degrees[4] = { 0, 5, 2, 6 }; // i-bVI-bIII-bVII, all Auto
        for (int i = 0; i < 4; ++i)
            s.chordDegree[(size_t) i] = degrees[i];
        return s;
    }

    int step (int lane, int i) const { return S().cells[(size_t) lane][(size_t) i].load (std::memory_order_relaxed); }
    void setStep (int lane, int i, int v)
    {
        S().cells[(size_t) lane][(size_t) i].store ((uint8_t) std::clamp (v, laneMin (lane), laneMax (lane)), std::memory_order_relaxed);
    }

    int length (int lane) const { return S().lengths[(size_t) lane].load (std::memory_order_relaxed); }
    void setLength (int lane, int n) { S().lengths[(size_t) lane].store (std::clamp (n, 1, kMaxSteps), std::memory_order_relaxed); }

    // Fixed lanes are always on; setting them is ignored.
    bool laneOn (int lane) const { return isFixedLane (lane) || S().shown[(size_t) lane].load (std::memory_order_relaxed); }
    void setLaneOn (int lane, bool on) { if (! isFixedLane (lane)) S().shown[(size_t) lane].store (on, std::memory_order_relaxed); }

    // Controller number of a CC lane (Cc1..Cc3).
    int ccNumber (int lane) const { return S().ccNumbers[(size_t) (lane - Cc1)].load (std::memory_order_relaxed); }
    void setCcNumber (int lane, int n) { S().ccNumbers[(size_t) (lane - Cc1)].store (std::clamp (n, 0, kCcOff), std::memory_order_relaxed); }

    // Cell locks (like D55 in Trado): a locked cell survives Randomize and Reset of its lane. Only the UI thread uses them.
    bool locked (int lane, int i) const { return (S().lockBits[(size_t) lane].load (std::memory_order_relaxed) >> i) & 1u; }
    void setLocked (int lane, int i, bool on)
    {
        auto& bits = S().lockBits[(size_t) lane];
        if (on) bits.fetch_or (1u << i, std::memory_order_relaxed);
        else    bits.fetch_and (~(1u << i), std::memory_order_relaxed);
    }
    int lockedCount (int lane) const
    {
        int n = 0;
        for (int i = 0; i < kMaxSteps; ++i)
            n += locked (lane, i) ? 1 : 0;
        return n;
    }

    int chordDegree (int i) const { return S().chordDeg[(size_t) i].load (std::memory_order_relaxed); }
    int chordQuality (int i) const { return S().chordQual[(size_t) i].load (std::memory_order_relaxed); }
    void setChord (int i, int degree, int quality)
    {
        S().chordDeg[(size_t) i].store ((uint8_t) std::clamp (degree, 0, kMaxChordDegreeCell), std::memory_order_relaxed);
        S().chordQual[(size_t) i].store ((uint8_t) std::clamp (quality, 0, kMaxQualities), std::memory_order_relaxed);
    }
    // Steps of chord cell `i`: 0 = the lane's stepsPerChord (the default), else 1-64.
    int chordSteps (int i) const { return S().chordStp[(size_t) i].load (std::memory_order_relaxed); }
    void setChordSteps (int i, int n) { S().chordStp[(size_t) i].store ((uint8_t) std::clamp (n, 0, kMaxStepsPerChord), std::memory_order_relaxed); }
    int chordLength() const { return S().chordLen.load (std::memory_order_relaxed); }
    void setChordLength (int n) { S().chordLen.store (std::clamp (n, 1, kMaxChords), std::memory_order_relaxed); }
    int stepsPerChord() const { return S().perChord.load (std::memory_order_relaxed); }
    void setStepsPerChord (int n) { S().perChord.store (std::clamp (n, 1, kMaxStepsPerChord), std::memory_order_relaxed); }
    int getHarmonize() const { return S().harmonizeMode.load (std::memory_order_relaxed); }
    void setHarmonize (int v) { S().harmonizeMode.store (std::clamp (v, 0, kNumHarmonize - 1), std::memory_order_relaxed); }
    int getShape() const { return S().shapeQuality.load (std::memory_order_relaxed); }
    void setShape (int v) { S().shapeQuality.store (std::clamp (v, 0, kMaxQualities - 1), std::memory_order_relaxed); }
    // The mode a pitch lane is read with: of Pitch A, the one of a closed Voice lock.
    int getPitchMode (int pitchLane) const
    {
        if (pitchLane != PitchB)
            if (const auto l = closedLock(); l.on)
                return l.pitchA;
        return ownPitchMode (pitchLane);
    }
    void setPitchMode (int pitchLane, int v) // the part's own (see editPitchMode)
    {
        S().pitchModes[pitchLane == PitchB ? 1 : 0].store (std::clamp (v, 0, kNumPitchModes - 1), std::memory_order_relaxed);
    }

    // The voice that is heard: the part's own, or the one of a closed Voice lock. The setters write the part's own (what a load, a
    // style or the generator give it); an edit by hand goes through editVoice, which writes whichever is heard.
    int getVoiceMode() const { return playedVoice().voiceMode; }
    void setVoiceMode (int v) { S().voiceModeValue.store (std::clamp (v, 0, kNumVoiceModes - 1), std::memory_order_relaxed); }
    int getVoicing() const { return playedVoice().voicing; }
    void setVoicing (int v) { S().voicingValue.store (std::clamp (v, 0, kMaxVoicings - 1), std::memory_order_relaxed); }
    int getRegisterLow() const { return playedVoice().registerLow; }
    int getRegisterHigh() const { return playedVoice().registerHigh; }
    void setRegister (int low, int high) // the register always spans at least one note
    {
        low = std::clamp (low, 0, 126);
        S().registerLowValue.store (low, std::memory_order_relaxed);
        S().registerHighValue.store (std::clamp (high, low + 1, 127), std::memory_order_relaxed);
    }
    bool getVoiceLeading() const { return playedVoice().voiceLeading; }
    void setVoiceLeading (bool v) { S().voiceLeadingValue.store (v, std::memory_order_relaxed); }
    int getStrum() const { return playedVoice().strum; }
    void setStrum (int v) { S().strumValue.store (std::clamp (v, 0, kMaxStrums), std::memory_order_relaxed); }
    // Lock-free strum update targeting whichever voice is currently heard (pinned, locked or own; C112).
    void setPlayedStrum (int v) noexcept
    {
        const int clamped = std::clamp (v, 0, kMaxStrums);
        auto updateLocked = [clamped] (std::atomic<uint64_t>* cell) noexcept -> bool
        {
            if (cell == nullptr)
                return false;
            const uint64_t cur = cell->load (std::memory_order_relaxed);
            if (cur == 0)
                return false;
            const uint64_t next = (cur & ~(uint64_t { 0xff } << 40)) | ((uint64_t) (clamped & 0xff) << 40);
            cell->store (next, std::memory_order_relaxed);
            return true;
        };
        if (updateLocked (voicePinCell) || updateLocked (voiceLockCell))
            return;
        setStrum (clamped);
    }
    int getPassing() const { return playedVoice().passing; }
    void setPassing (int v) { S().passingValue.store (std::clamp (v, 0, kMaxPassing), std::memory_order_relaxed); }

    // The cells of the bank this part obeys: the song's Voice lock and the pinned voice over it (nullptr = a part on its own).
    void followVoiceLock (std::atomic<uint64_t>* song, std::atomic<uint64_t>* pin)
    {
        voiceLockCell = song;
        voicePinCell = pin;
    }

    VoiceLock playedVoice() const
    {
        if (const auto l = closedLock(); l.on)
            return l;
        return { false, S().voiceModeValue.load (std::memory_order_relaxed), S().voicingValue.load (std::memory_order_relaxed),
                 S().registerLowValue.load (std::memory_order_relaxed), S().registerHighValue.load (std::memory_order_relaxed),
                 S().voiceLeadingValue.load (std::memory_order_relaxed), S().strumValue.load (std::memory_order_relaxed),
                 S().passingValue.load (std::memory_order_relaxed), ownPitchMode (PitchA) };
    }

    // Message thread. An edit of the Voice row by hand: `change (VoiceLock&)` gets what is heard and the result goes to the closed lock,
    // or to the part.
    template <typename Change>
    void editVoice (Change&& change)
    {
        auto v = playedVoice();
        change (v);
        if (v.on)
        {
            v.voiceMode = std::clamp (v.voiceMode, 0, kNumVoiceModes - 1);
            v.registerLow = std::clamp (v.registerLow, 0, 126);
            v.registerHigh = std::clamp (v.registerHigh, v.registerLow + 1, 127);
            v.voicing = std::clamp (v.voicing, 0, kMaxVoicings - 1);
            v.strum = std::clamp (v.strum, 0, kMaxStrums);
            v.passing = std::clamp (v.passing, 0, kMaxPassing);
            auto* cell = packedLock (voicePinCell) != 0 ? voicePinCell : voiceLockCell;
            cell->store (v.pack(), std::memory_order_relaxed);
            return;
        }
        setVoiceMode (v.voiceMode); setVoicing (v.voicing); setRegister (v.registerLow, v.registerHigh);
        setVoiceLeading (v.voiceLeading); setStrum (v.strum); setPassing (v.passing); setPitchMode (PitchA, v.pitchA);
    }

    // The Scale / Chord button of a pitch lane: Pitch A is part of the Voice lock, Pitch B is not.
    void editPitchMode (int pitchLane, int v)
    {
        if (pitchLane == PitchB)
            setPitchMode (PitchB, v);
        else
            editVoice ([v] (VoiceLock& voice) { voice.pitchA = std::clamp (v, 0, kNumPitchModes - 1); });
    }

    int getRoot() const { return S().root.load (std::memory_order_relaxed); }
    int getMode() const { return S().mode.load (std::memory_order_relaxed); }
    int getRate() const { return S().rate.load (std::memory_order_relaxed); }
    int getSwing() const { return S().swing.load (std::memory_order_relaxed); }
    int getDirection (int lane) const { return S().directions[(size_t) lane].load (std::memory_order_relaxed); }
    int getRateShift (int lane) const { return S().rateShifts[(size_t) lane].load (std::memory_order_relaxed); }
    void setRateShift (int lane, int v) { S().rateShifts[(size_t) lane].store (canRateLane (lane) ? std::clamp (v, -kMaxRateShift, kMaxRateShift) : 0, std::memory_order_relaxed); }
    int getRotation (int lane) const { return S().rotations[(size_t) lane].load (std::memory_order_relaxed); }
    void setDirection (int lane, int v) { S().directions[(size_t) lane].store (std::clamp (v, 0, kNumDirections - 1), std::memory_order_relaxed); }
    void setRotation (int lane, int v) { S().rotations[(size_t) lane].store (std::clamp (v, -kMaxRotation, kMaxRotation), std::memory_order_relaxed); }
    int getHumanizeTime() const { return S().humanizeTimeValue.load (std::memory_order_relaxed); }
    int getHumanizeVelocity() const { return S().humanizeVelocityValue.load (std::memory_order_relaxed); }
    int getVelocity() const { return S().velocity.load (std::memory_order_relaxed); }
    int getChannel() const { return S().channel.load (std::memory_order_relaxed); }
    uint32_t getSeed() const { return S().seed.load (std::memory_order_relaxed); }

    void setRoot (int v) { S().root.store (std::clamp (v, 0, 11), std::memory_order_relaxed); }
    void setMode (int v) { S().mode.store (std::clamp (v, 0, kNumModes - 1), std::memory_order_relaxed); }
    void setRate (int v) { S().rate.store (std::clamp (v, 0, kNumRates - 1), std::memory_order_relaxed); }
    void setSwing (int v) { S().swing.store (std::clamp (v, 50, 75), std::memory_order_relaxed); }
    void setHumanizeTime (int v) { S().humanizeTimeValue.store (std::clamp (v, 0, kMaxHumanizeTime), std::memory_order_relaxed); }
    void setHumanizeVelocity (int v) { S().humanizeVelocityValue.store (std::clamp (v, 0, kMaxHumanizeVelocity), std::memory_order_relaxed); }
    void setVelocity (int v) { S().velocity.store (std::clamp (v, 1, 127), std::memory_order_relaxed); }
    void setChannel (int v) { S().channel.store (std::clamp (v, 1, 16), std::memory_order_relaxed); }
    void setSeed (uint32_t v) { S().seed.store (v, std::memory_order_relaxed); }

    Snapshot snapshot() const
    {
        Snapshot s;
        for (int l = 0; l < kLanes; ++l)
        {
            s.length[(size_t) l] = length (l);
            for (int i = 0; i < kMaxSteps; ++i)
                s.steps[(size_t) l][(size_t) i] = (uint8_t) step (l, i);
            s.laneOn[(size_t) l] = laneOn (l);
            s.locks[(size_t) l] = S().lockBits[(size_t) l].load (std::memory_order_relaxed);
            s.direction[(size_t) l] = getDirection (l);
            s.rotation[(size_t) l] = getRotation (l);
            s.rateShift[(size_t) l] = getRateShift (l);
        }
        for (int c = 0; c < kCcLanes; ++c)
            s.ccNumber[(size_t) c] = ccNumber (Cc1 + c);
        s.root = getRoot(); s.mode = getMode(); s.rate = getRate(); s.swing = getSwing();
        s.humanizeTime = getHumanizeTime(); s.humanizeVelocity = getHumanizeVelocity();
        s.velocity = getVelocity(); s.channel = getChannel(); s.seed = getSeed();
        s.chordLength = chordLength(); s.stepsPerChord = stepsPerChord();
        for (int i = 0; i < kMaxChords; ++i)
        {
            s.chordDegree[(size_t) i] = (uint8_t) chordDegree (i);
            s.chordQuality[(size_t) i] = (uint8_t) chordQuality (i);
            s.chordSteps[(size_t) i] = (uint8_t) chordSteps (i);
        }
        s.harmonize = getHarmonize(); s.shape = getShape();
        s.voiceMode = S().voiceModeValue.load (std::memory_order_relaxed); s.voicing = S().voicingValue.load (std::memory_order_relaxed);
        s.registerLow = S().registerLowValue.load (std::memory_order_relaxed); s.registerHigh = S().registerHighValue.load (std::memory_order_relaxed);
        s.voiceLeading = S().voiceLeadingValue.load (std::memory_order_relaxed); s.strum = S().strumValue.load (std::memory_order_relaxed);
        s.passing = S().passingValue.load (std::memory_order_relaxed);
        s.pitchMode = { ownPitchMode (PitchA), ownPitchMode (PitchB) };
        return s;
    }

    // The snapshot as it is heard (a closed Voice lock on top of the part's own voice).
    Snapshot playedSnapshot() const
    {
        auto s = snapshot();
        closedLock().applyTo (s);
        return s;
    }

    void load (const Snapshot& s)
    {
        for (int l = 0; l < kLanes; ++l)
        {
            setLength (l, s.length[(size_t) l]);
            setLaneOn (l, s.laneOn[(size_t) l]);
            S().lockBits[(size_t) l].store (s.locks[(size_t) l], std::memory_order_relaxed);
            setDirection (l, s.direction[(size_t) l]);
            setRotation (l, s.rotation[(size_t) l]);
            setRateShift (l, s.rateShift[(size_t) l]);
            for (int i = 0; i < kMaxSteps; ++i)
                setStep (l, i, s.steps[(size_t) l][(size_t) i]);
        }
        for (int c = 0; c < kCcLanes; ++c)
            setCcNumber (Cc1 + c, s.ccNumber[(size_t) c]);
        setRoot (s.root); setMode (s.mode); setRate (s.rate); setSwing (s.swing);
        setHumanizeTime (s.humanizeTime); setHumanizeVelocity (s.humanizeVelocity);
        setVelocity (s.velocity); setChannel (s.channel); setSeed (s.seed);
        setChordLength (s.chordLength); setStepsPerChord (s.stepsPerChord);
        for (int i = 0; i < kMaxChords; ++i)
        {
            setChord (i, s.chordDegree[(size_t) i], s.chordQuality[(size_t) i]);
            setChordSteps (i, s.chordSteps[(size_t) i]);
        }
        setHarmonize (s.harmonize); setShape (s.shape);
        setVoiceMode (s.voiceMode); setVoicing (s.voicing); setRegister (s.registerLow, s.registerHigh);
        setVoiceLeading (s.voiceLeading); setStrum (s.strum); setPassing (s.passing);
        setPitchMode (PitchA, s.pitchMode[0]); setPitchMode (PitchB, s.pitchMode[1]);
    }

private:
    static uint64_t packedLock (const std::atomic<uint64_t>* cell) { return cell != nullptr ? cell->load (std::memory_order_relaxed) : 0; }
    VoiceLock closedLock() const // the pinned voice wins over the song's lock; an open one packs to 0
    {
        const auto pin = packedLock (voicePinCell);
        return VoiceLock::unpack (pin != 0 ? pin : packedLock (voiceLockCell));
    }
    int ownPitchMode (int pitchLane) const { return S().pitchModes[pitchLane == PitchB ? 1 : 0].load (std::memory_order_relaxed); }


protected:
    std::atomic<uint64_t>* voiceLockCell = nullptr;
    std::atomic<uint64_t>* voicePinCell = nullptr;

private:
    PatternStore& S() const { return static_cast<const D&> (*this).store(); }
};

class PatternView;

// A part the audio thread can read while the editor rewrites it. The part keeps three copies of its values. The editor's
// single-value setters write the published one, as before (one atomic each cannot tear). `load` fills a copy nobody is reading and
// publishes it with one release store of the index, so a block that starts after it sees the whole new part and one that started before
// keeps the whole old one. The audio thread takes a copy at the start of a block with `pin()` (acquire) and lets it go at the end.
// Three copies, not two: with two, a writer with no pause would rewrite the very copy the block in flight is reading.
class Pattern : public PatternApi<Pattern>
{
public:
    static constexpr int kCopies = 3;

    Pattern() { Pattern::load (defaultSnapshot()); }

    // The copy the editor reads and edits: the one published last.
    PatternStore& store() const { return stores[(size_t) published.load (std::memory_order_acquire)]; }

    // Message thread (writers are serialised; a block in flight is never touched). Waits, without a lock the audio thread could meet,
    // only if every spare copy is pinned, which needs two readers other than the one of the audio thread.
    void load (const Snapshot& s);

    // Audio thread (any reader): the copy as it is at this moment, whole, until the view goes out of scope. No allocation, no lock.
    PatternView pin() const;

    // A part that waits for its boundary. Message thread: fills a spare copy with `s` and keeps it aside without publishing
    // it (a later `load` never picks it); a second call replaces it. Any thread: `publishPrepared` publishes it with one store and returns
    // false if nothing was kept (no allocation, no lock: the audio thread calls it at the bar line); `dropPrepared` forgets it.
    void prepare (const Snapshot& s);
    // One caller at a time (the stage that armed it decides who). The index is published before the copy stops being kept, so a writer
    // that sees it free also sees it published and never rewrites it.
    bool publishPrepared() noexcept
    {
        const int r = reserved.load (std::memory_order_seq_cst);
        if (r < 0)
            return false;
        published.store (r, std::memory_order_seq_cst);
        reserved.store (-1, std::memory_order_seq_cst);
        return true;
    }
    void dropPrepared() noexcept { reserved.store (-1, std::memory_order_release); }
    bool hasPrepared() const noexcept { return reserved.load (std::memory_order_acquire) >= 0; }

private:
    friend class PatternView;
    int spareCopy (int current) const;
    mutable std::array<PatternStore, kCopies> stores;
    std::atomic<int> published { 0 };
    std::atomic<int> reserved { -1 }; // the copy `prepare` filled, -1 none
    mutable std::array<std::atomic<int>, kCopies> readers {};
    std::mutex writers;
};

// The copy `load` fills: the full API over one fixed store.
class PatternWriter : public PatternApi<PatternWriter>
{
public:
    PatternWriter (PatternStore& target, std::atomic<uint64_t>* song, std::atomic<uint64_t>* pin) : target (target)
    {
        voiceLockCell = song;
        voicePinCell = pin;
    }
    PatternStore& store() const { return target; }

private:
    PatternStore& target;
};

// A pinned copy of a part: what the engine reads during one block. Read-only in use (take it as const).
class PatternView : public PatternApi<PatternView>
{
public:
    PatternView (const PatternView&) = delete;
    PatternView& operator= (const PatternView&) = delete;
    ~PatternView() { owner.readers[(size_t) index].fetch_sub (1, std::memory_order_release); }
    PatternStore& store() const { return owner.stores[(size_t) index]; }

private:
    friend class Pattern;
    explicit PatternView (const Pattern& p) : owner (p)
    {
        voiceLockCell = p.voiceLockCell;
        voicePinCell = p.voicePinCell;
        for (;;)
        {
            const int i = owner.published.load (std::memory_order_acquire);
            owner.readers[(size_t) i].fetch_add (1, std::memory_order_seq_cst); // announce, then check it is still the published one
            if (owner.published.load (std::memory_order_seq_cst) == i)
            {
                index = i;
                return;
            }
            owner.readers[(size_t) i].fetch_sub (1, std::memory_order_release); // a load published meanwhile: it may be rewriting `i`
        }
    }
    const Pattern& owner;
    int index = 0;
};

inline PatternView Pattern::pin() const { return PatternView (*this); }

// A copy that is neither published, nor kept by `prepare`, nor pinned. Call it with `writers` held.
inline int Pattern::spareCopy (int current) const
{
    for (;;)
    {
        const int kept = reserved.load (std::memory_order_seq_cst);
        const int now = published.load (std::memory_order_seq_cst); // publishPrepared may have published `kept` since `current` was read
        for (int i = 0; i < kCopies; ++i)
            if (i != current && i != now && i != kept && readers[(size_t) i].load (std::memory_order_seq_cst) == 0)
                return i;
        std::this_thread::yield();
    }
}

inline void Pattern::load (const Snapshot& s)
{
    const std::lock_guard<std::mutex> guard (writers);
    const int current = published.load (std::memory_order_seq_cst);
    const int spare = spareCopy (current);
    PatternWriter (stores[(size_t) spare], voiceLockCell, voicePinCell).PatternApi<PatternWriter>::load (s);
    published.store (spare, std::memory_order_seq_cst); // the release: everything written above is visible to whoever reads `spare` next
}

inline void Pattern::prepare (const Snapshot& s)
{
    const std::lock_guard<std::mutex> guard (writers);
    reserved.store (-1, std::memory_order_seq_cst); // the one kept before (if any) is free again
    const int spare = spareCopy (published.load (std::memory_order_seq_cst));
    PatternWriter (stores[(size_t) spare], voiceLockCell, voicePinCell).PatternApi<PatternWriter>::load (s);
    reserved.store (spare, std::memory_order_seq_cst);
}


// The 32 patterns (parts) of one instance, all live: the audio thread plays `current()` and can change `active` at
// an exact step or bar boundary without copying anything. The editor always shows and edits the active pattern. Host Sync (D68
// pattern) is global, not per pattern: the parameter lives in the processor and this atomic is its value.
inline constexpr int kPatterns = kRecallNotes; // the parts of a bank: 32, one recall note each

// The id of a synth profile: [a-z0-9-], 1..32 characters; "" = no profile (Generic). A profile file is named after it.
inline constexpr int kMaxSynthProfileId = 32;
inline bool validSynthProfileId (const std::string& id, bool allowEmpty)
{
    if (id.empty())
        return allowEmpty;
    if (id.size() > (size_t) kMaxSynthProfileId)
        return false;
    for (const char c : id)
        if (! ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return false;
    return true;
}

// The name of a part (a pattern slot): up to 32 bytes of text without control characters; "" = not named (the strip shows the number).
inline constexpr int kMaxPartName = 32;
inline bool validPartName (const std::string& name)
{
    if (name.size() > (size_t) kMaxPartName)
        return false;
    for (const unsigned char c : name)
        if (c < 0x20 || c == 0x7f)
            return false;
    return true;
}

// The recipe of a part: the style, the seed and the point of the X/Y pad that wrote its figure and voice. The generator is its only
// writer; hand edits do not clear it (the lanes drift from it and moving the pad writes them again, the locked cells staying). An empty
// style means the part has none (drawn by hand, imported). UI and files only: the audio never reads it.
inline constexpr int kMaxRecipeStyle = 64;
struct Recipe
{
    std::string style;
    uint32_t seed = 1;
    int x = 50, y = 50;

    bool has() const { return ! style.empty(); }
    bool operator== (const Recipe& o) const { return style == o.style && seed == o.seed && x == o.x && y == o.y; }
    bool operator!= (const Recipe& o) const { return ! (*this == o); }
    bool valid() const
    {
        if (style.size() > (size_t) kMaxRecipeStyle || seed > 2147483647u || x < 0 || x > 100 || y < 0 || y > 100)
            return false;
        for (const unsigned char c : style)
            if (c < 0x21 || c == 0x7f) // an id is plain text without spaces
                return false;
        return true;
    }
};

inline Recipe makeRecipe (std::string style, uint32_t seed, int x, int y) { return Recipe { std::move (style), seed, x, y }; }

// Where this instance's track lives: a song file and the name of the track it plays. Empty path = no song. Message thread only.
inline constexpr int kMaxSongPath = 1024;
inline constexpr int kMaxSongHeader = 16384;
struct SongLink
{
    std::string path, track;
    bool ownHarmony = false; // the track keeps its own chord lanes instead of the song's common ones
    std::string name {};     // the name the song's button and the File menu show; kept in the project, so it survives a reopen
    std::string factory {};  // the id of the factory song it came from (it has no file): its tracks can be read again after a reopen
    std::string header {};   // the rest of what the song says about itself (JSON: key, bpm...), for a reopened song with no file to read
    bool operator== (const SongLink& o) const { return path == o.path && track == o.track && ownHarmony == o.ownHarmony && name == o.name && factory == o.factory && header == o.header; }
    bool valid() const
    {
        return path.size() <= (size_t) kMaxSongPath && validPartName (track) && (path.empty() || ! track.empty()) && name.size() <= (size_t) kMaxSongPath
               && factory.size() <= (size_t) kMaxSongPath && (! track.empty() || (name.empty() && factory.empty() && header.empty())) && (path.empty() || factory.empty())
               && header.size() <= (size_t) kMaxSongHeader;
    }
};

struct BankSnapshot
{
    std::array<Snapshot, kPatterns> patterns;
    std::array<std::string, kPatterns> names;                         // part names; UI only
    std::array<Recipe, kPatterns> recipes;                            // the recipe of each part; UI only
    VoiceLock voiceLock;                                              // one voice for every part of the track
    VoiceLock pinnedVoice;                                            // the instance's, over any song's lock; no song keeps it
    SongLink link;                                                    // the song file and track of this instance; UI only
    std::string wantedTrack;                                          // the track the user chose; outlives songs without it
    std::string synthProfile;                                         // the id of the synth profile of the instance; "" = Generic. Outside.casalsong
    int active = 0;
    bool sync = true;
    bool muted = false;                                               // host-automatable instance mute: flushes held notes cleanly
    int hostTranspose = 0;                                            // host-automatable live transpose in semitones, -24..+24
    int recallMode = RecallNextBar, recallNote = kRecallDefaultNote; // recall by MIDI: when it changes and the first of the 32 notes
    bool transposeOn = false;                                         // Transpose by MIDI: a note in [low, high] transposes live
    bool followOn = false;                                            // Chord follow: two or more held notes of the range are the chord
    bool bindOn = false;                                              // MIDI Bind: white keys trigger Chord Palette pads with 1 finger
    int transposeLow = kTransposeDefaultLow, transposeHigh = kTransposeDefaultHigh;
    int advMode = AdvClock;                                           // what moves the steps: the clock, each input note, or a reset note
    int clockMode = ClockHost;                                        // how the clock follows the host: Host or Free; instance setting
    int trackOffset = 0;                                              // every note of this instance moves by this many ms, -63..+63
    int slideMode = 0, portaTime = 40;                                // how Slide glides: 0 pitch bend, 1 portamento by CC 65 and 5; the portamento time sent
    int bendRange = 2;                                                // the pitch bend range of the synth in semitones, 1..24: what Slide needs to reach the next note
    bool linkOn = true;                                               // Link: follow the song and part of the other instances; UI only
    bool songMode = false;                                            // Song mode: at the end of a part the next one plays; instance setting
    bool followTrado = true;                                          // Follow Trado: the part changes a Trado sends count (needs Link on); instance setting
    std::array<int, kPatterns> bars {};                               // the bars of each part in the song, 1..64; 0 = its natural length

    bool valid() const
    {
        for (const auto& n : names)
            if (! validPartName (n))
                return false;
        for (const auto& r : recipes)
            if (! r.valid())
                return false;
        if (! validSynthProfileId (synthProfile, true) || ! validPartName (wantedTrack) || ! link.valid() || ! voiceLock.valid() || ! pinnedVoice.valid())
            return false;
        if (active < 0 || active >= kPatterns || hostTranspose < kMinHostTranspose || hostTranspose > kMaxHostTranspose
            || recallMode < 0 || recallMode >= kNumRecallModes || advMode < 0 || advMode >= kNumAdvModes || clockMode < 0 || clockMode >= kNumClockModes || trackOffset < -kMaxOffsetMs || trackOffset > kMaxOffsetMs || bendRange < 1 || bendRange > 24 || slideMode < 0 || slideMode > 1 || portaTime < 0 || portaTime > 127
            || recallNote < 0 || recallNote > 127 - (kRecallNotes - 1) || transposeLow < 0 || transposeHigh > 127 || transposeLow > transposeHigh)
            return false;
        for (const auto& s : patterns)
            if (! s.valid())
                return false;
        for (const int n : bars)
            if (n != 0 && (n < 1 || n > 64))
                return false;
        return true;
    }
};

// Whether two banks hold the same work: the 32 patterns, the part names and the Voice lock (what a song file keeps; the instance's MIDI
// settings and the recipes' texts are not part of it). Used to know whether a track has changes that were not saved.
inline bool sameWork (const BankSnapshot& a, const BankSnapshot& b)
{
    return a.patterns == b.patterns && a.names == b.names && a.voiceLock == b.voiceLock && a.bars == b.bars;
}

// Pure part-list operations on a BankSnapshot. Respect 1 <= count <= kPatterns (32) and leave `b` untouched on false.
inline bool snapshotHasNotes (const Snapshot& s)
{
    for (int i = 0; i < s.length[Gate]; ++i)
        if (s.steps[Gate][(size_t) i] != 0)
            return true;
    return false;
}

inline int usedPartCount (const BankSnapshot& b)
{
    int count = std::clamp (b.active, 0, kPatterns - 1) + 1;
    for (int i = 0; i < kPatterns; ++i)
        if (! b.names[(size_t) i].empty() || snapshotHasNotes (b.patterns[(size_t) i]))
            count = std::max (count, i + 1);
    return count;
}

template <typename T>
inline void insertSlotInArray (std::array<T, kPatterns>& a, int at, T value)
{
    if (at < 0 || at >= kPatterns)
        return;
    for (int i = kPatterns - 1; i > at; --i)
        a[(size_t) i] = std::move (a[(size_t) (i - 1)]);
    a[(size_t) at] = std::move (value);
}

template <typename T>
inline void removeSlotInArray (std::array<T, kPatterns>& a, int at, T tailValue)
{
    if (at < 0 || at >= kPatterns)
        return;
    for (int i = at; i + 1 < kPatterns; ++i)
        a[(size_t) i] = std::move (a[(size_t) (i + 1)]);
    a[(size_t) (kPatterns - 1)] = std::move (tailValue);
}

inline bool addPart (BankSnapshot& b, int afterSlot, int totalCount = -1)
{
    const int count = totalCount > 0 ? std::min (totalCount, kPatterns) : usedPartCount (b);
    if (count >= kPatterns || afterSlot < 0 || afterSlot >= count)
        return false;
    const int at = afterSlot + 1;
    auto fresh = Pattern::emptySnapshot();
    fresh.root = b.patterns[(size_t) afterSlot].root;
    fresh.mode = b.patterns[(size_t) afterSlot].mode;
    fresh.channel = b.patterns[(size_t) afterSlot].channel;
    insertSlotInArray (b.patterns, at, fresh);
    insertSlotInArray (b.names, at, std::string());
    insertSlotInArray (b.recipes, at, Recipe {});
    insertSlotInArray (b.bars, at, 0);
    b.active = at;
    return true;
}

inline bool duplicatePart (BankSnapshot& b, int slot, int totalCount = -1)
{
    const int count = totalCount > 0 ? std::min (totalCount, kPatterns) : usedPartCount (b);
    if (count >= kPatterns || slot < 0 || slot >= count)
        return false;
    const int at = slot + 1;
    insertSlotInArray (b.patterns, at, b.patterns[(size_t) slot]);
    insertSlotInArray (b.names, at, b.names[(size_t) slot]);
    insertSlotInArray (b.recipes, at, b.recipes[(size_t) slot]);
    insertSlotInArray (b.bars, at, b.bars[(size_t) slot]);
    b.active = at;
    return true;
}

inline bool deletePart (BankSnapshot& b, int slot, int totalCount = -1)
{
    const int count = totalCount > 0 ? std::min (totalCount, kPatterns) : usedPartCount (b);
    if (count <= 1 || slot < 0 || slot >= count)
        return false;
    auto tail = Pattern::emptySnapshot();
    tail.channel = b.patterns[(size_t) slot].channel;
    removeSlotInArray (b.patterns, slot, tail);
    removeSlotInArray (b.names, slot, std::string());
    removeSlotInArray (b.recipes, slot, Recipe {});
    removeSlotInArray (b.bars, slot, 0);
    if (b.active > slot)
        --b.active;
    else if (b.active >= count - 1)
        b.active = std::max (0, count - 2);
    return true;
}

inline bool movePart (BankSnapshot& b, int slot, int direction, int totalCount = -1)
{
    if (direction != -1 && direction != 1)
        return false;
    const int count = totalCount > 0 ? std::min (totalCount, kPatterns) : usedPartCount (b);
    const int dst = slot + direction;
    if (slot < 0 || slot >= count || dst < 0 || dst >= count)
        return false;
    std::swap (b.patterns[(size_t) slot], b.patterns[(size_t) dst]);
    std::swap (b.names[(size_t) slot], b.names[(size_t) dst]);
    std::swap (b.recipes[(size_t) slot], b.recipes[(size_t) dst]);
    std::swap (b.bars[(size_t) slot], b.bars[(size_t) dst]);
    if (b.active == slot)
        b.active = dst;
    else if (b.active == dst)
        b.active = slot;
    return true;
}

class PatternBank
{
public:
    PatternBank()
    {
        for (auto& s : slots)
            s.followVoiceLock (&voiceLockValue, &voicePinValue);
        slots[0].load (Pattern::defaultSnapshot()); // the first pattern has the demo melody, the other eleven are empty
        for (size_t i = 1; i < slots.size(); ++i)
            slots[i].load (Pattern::emptySnapshot());
    }

    Pattern& slot (int i) { return slots[(size_t) std::clamp (i, 0, kPatterns - 1)]; }
    const Pattern& slot (int i) const { return slots[(size_t) std::clamp (i, 0, kPatterns - 1)]; }
    Pattern& current() { return slot (getActive()); }
    const Pattern& current() const { return slot (getActive()); }

    int getActive() const { return active.load (std::memory_order_relaxed); }
    void setActive (int i) { active.store (std::clamp (i, 0, kPatterns - 1), std::memory_order_relaxed); }

    bool getSync() const { return sync.load (std::memory_order_relaxed); }
    void setSync (bool v) { sync.store (v, std::memory_order_relaxed); }

    bool getMuted() const noexcept { return mutedValue.load (std::memory_order_relaxed); }
    void setMuted (bool v) noexcept { mutedValue.store (v, std::memory_order_relaxed); }

    int getHostTranspose() const noexcept { return hostTransposeValue.load (std::memory_order_relaxed); }
    void setHostTranspose (int v) noexcept { hostTransposeValue.store (std::clamp (v, kMinHostTranspose, kMaxHostTranspose), std::memory_order_relaxed); }

    // Host-automatable Generate Pad X/Y (0..1) over lock-free atomics (C112, mirrors Trado D129).
    float getPadX() const noexcept { return padXValue.load (std::memory_order_relaxed); }
    float getPadY() const noexcept { return padYValue.load (std::memory_order_relaxed); }
    void setPadX (float v) noexcept
    {
        const float clamped = (v != v) ? 0.5f : std::clamp (v, 0.0f, 1.0f);
        padXValue.store (clamped, std::memory_order_relaxed);
        padGen.fetch_add (1, std::memory_order_release);
    }
    void setPadY (float v) noexcept
    {
        const float clamped = (v != v) ? 0.5f : std::clamp (v, 0.0f, 1.0f);
        padYValue.store (clamped, std::memory_order_relaxed);
        padGen.fetch_add (1, std::memory_order_release);
    }
    void syncPadAtomics (int x0_100, int y0_100) noexcept
    {
        padXValue.store (static_cast<float> (std::clamp (x0_100, 0, 100)) * 0.01f, std::memory_order_relaxed);
        padYValue.store (static_cast<float> (std::clamp (y0_100, 0, 100)) * 0.01f, std::memory_order_relaxed);
    }
    unsigned getPadGeneration() const noexcept { return padGen.load (std::memory_order_acquire); }

    int getRecallMode() const { return recallModeValue.load (std::memory_order_relaxed); }
    void setRecallMode (int v) { recallModeValue.store (std::clamp (v, 0, kNumRecallModes - 1), std::memory_order_relaxed); }
    int getRecallNote() const { return recallNoteValue.load (std::memory_order_relaxed); }
    void setRecallNote (int v) { recallNoteValue.store (std::clamp (v, 0, 127 - (kRecallNotes - 1)), std::memory_order_relaxed); }

    int getSlideMode() const { return slideModeValue.load (std::memory_order_relaxed); }
    void setSlideMode (int v) { slideModeValue.store (std::clamp (v, 0, 1), std::memory_order_relaxed); }
    int getPortaTime() const { return portaTimeValue.load (std::memory_order_relaxed); }
    void setPortaTime (int v) { portaTimeValue.store (std::clamp (v, 0, 127), std::memory_order_relaxed); }
    int getBendRange() const { return bendRangeValue.load (std::memory_order_relaxed); }
    void setBendRange (int v) { bendRangeValue.store (std::clamp (v, 1, 24), std::memory_order_relaxed); }
    int getTrackOffset() const { return trackOffsetValue.load (std::memory_order_relaxed); }
    void setTrackOffset (int v) { trackOffsetValue.store (std::clamp (v, -kMaxOffsetMs, kMaxOffsetMs), std::memory_order_relaxed); }
    bool getTransposeOn() const { return transposeOnValue.load (std::memory_order_relaxed); }
    void setTransposeOn (bool v) { transposeOnValue.store (v, std::memory_order_relaxed); }
    bool getFollowOn() const { return followOnValue.load (std::memory_order_relaxed); }
    void setFollowOn (bool v) { followOnValue.store (v, std::memory_order_relaxed); }
    bool getBindOn() const { return bindOnValue.load (std::memory_order_relaxed); }
    void setBindOn (bool v) { bindOnValue.store (v, std::memory_order_relaxed); }
    int getTransposeLow() const { return transposeLowValue.load (std::memory_order_relaxed); }
    int getTransposeHigh() const { return transposeHighValue.load (std::memory_order_relaxed); }
    void setTransposeRange (int low, int high)
    {
        low = std::clamp (low, 0, 127);
        transposeLowValue.store (low, std::memory_order_relaxed);
        transposeHighValue.store (std::clamp (high, low, 127), std::memory_order_relaxed);
    }

    bool getLinkOn() const { return linkOnValue.load (std::memory_order_relaxed); }
    void setLinkOn (bool v) { linkOnValue.store (v, std::memory_order_relaxed); }

    // Follow Trado: with Link on, whether the part changes a Trado sends are followed. On by default. Any thread.
    bool getFollowTrado() const { return followTradoValue.load (std::memory_order_relaxed); }
    void setFollowTrado (bool v) { followTradoValue.store (v, std::memory_order_relaxed); }

    // Song mode: the instance's switch, and the bars of each part in the song (0 = its natural length). Any thread.
    bool getSongMode() const { return songModeValue.load (std::memory_order_relaxed); }
    void setSongMode (bool v) { songModeValue.store (v, std::memory_order_relaxed); }
    int partBars (int i) const { return partBarsValue[(size_t) std::clamp (i, 0, kPatterns - 1)].load (std::memory_order_relaxed); }
    void setPartBars (int i, int n) { partBarsValue[(size_t) std::clamp (i, 0, kPatterns - 1)].store (n >= 1 && n <= 64 ? n : 0, std::memory_order_relaxed); }

    int getAdvMode() const { return advModeValue.load (std::memory_order_relaxed); }
    void setAdvMode (int v) { advModeValue.store (std::clamp (v, 0, kNumAdvModes - 1), std::memory_order_relaxed); }

    int getClockMode() const { return clockModeValue.load (std::memory_order_relaxed); }
    void setClockMode (int v) { clockModeValue.store (std::clamp (v, 0, kNumClockModes - 1), std::memory_order_relaxed); }

    VoiceLock voiceLock() const { return VoiceLock::unpack (voiceLockValue.load (std::memory_order_relaxed)); }
    void setVoiceLock (const VoiceLock& v) { voiceLockValue.store (v.pack(), std::memory_order_relaxed); }

    VoiceLock pinnedVoice() const { return VoiceLock::unpack (voicePinValue.load (std::memory_order_relaxed)); }
    void setPinnedVoice (const VoiceLock& v) { voicePinValue.store (v.pack(), std::memory_order_relaxed); }

    // The three states of the padlock, one click after another: open -> locked in the song -> pinned -> open.
    enum class LockState { Open, InSong, Pinned };
    LockState lockState() const { return pinnedVoice().on ? LockState::Pinned : voiceLock().on ? LockState::InSong : LockState::Open; }
    void cycleVoiceLock()
    {
        switch (lockState())
        {
            case LockState::Open: toggleVoiceLock(); break;
            case LockState::InSong: setPinnedVoice (voiceLock()); break; // the song keeps its lock underneath
            case LockState::Pinned: setPinnedVoice ({}); setVoiceLock ({}); break;
        }
    }

    // The padlock: closing it takes the voice of the part that is shown; opening it gives every part its own back.
    void toggleVoiceLock()
    {
        VoiceLock v;
        if (! voiceLock().on)
        {
            v = current().playedVoice();
            v.on = true;
        }
        setVoiceLock (v);
    }

    BankSnapshot snapshot() const
    {
        BankSnapshot b;
        b.voiceLock = voiceLock();
        b.pinnedVoice = pinnedVoice();
        for (int i = 0; i < kPatterns; ++i)
            b.patterns[(size_t) i] = slot (i).snapshot();
        b.active = getActive();
        b.sync = getSync();
        b.muted = getMuted();
        b.hostTranspose = getHostTranspose();
        b.recallMode = getRecallMode();
        b.recallNote = getRecallNote();
        b.transposeOn = getTransposeOn();
        b.followOn = getFollowOn();
        b.bindOn = getBindOn();
        b.transposeLow = getTransposeLow();
        b.transposeHigh = getTransposeHigh();
        b.advMode = getAdvMode();
        b.clockMode = getClockMode();
        b.trackOffset = getTrackOffset();
        b.bendRange = getBendRange();
        b.slideMode = getSlideMode();
        b.portaTime = getPortaTime();
        b.linkOn = getLinkOn();
        b.songMode = getSongMode();
        b.followTrado = getFollowTrado();
        for (int i = 0; i < kPatterns; ++i)
            b.bars[(size_t) i] = partBars (i);
        b.names = partNames;
        b.recipes = partRecipes;
        b.link = songLink;
        b.wantedTrack = wantedTrack;
        b.synthProfile = synthProfile;
        return b;
    }

    // Part names and the song link are for the editor and the state only: the audio thread never reads them (message thread).
    const std::string& partName (int i) const { return partNames[(size_t) std::clamp (i, 0, kPatterns - 1)]; }
    void setPartName (int i, std::string name) { partNames[(size_t) std::clamp (i, 0, kPatterns - 1)] = std::move (name); }
    const Recipe& recipe (int i) const { return partRecipes[(size_t) std::clamp (i, 0, kPatterns - 1)]; }
    void setRecipe (int i, Recipe r) { partRecipes[(size_t) std::clamp (i, 0, kPatterns - 1)] = std::move (r); }
    const SongLink& getSongLink() const { return songLink; }
    void setSongLink (SongLink l) { songLink = std::move (l); }
    const std::string& getWantedTrack() const { return wantedTrack; }
    void setWantedTrack (std::string name) { wantedTrack = std::move (name); }
    // The synth profile id of the instance. Message thread only; the audio never reads it. Setting it does not apply the profile (`casal::synth::apply` does).
    const std::string& getSynthProfile() const { return synthProfile; }
    void setSynthProfile (std::string id) { synthProfile = std::move (id); }
    // The name a newly loaded song is searched for: the chosen track, else the one that plays.
    const std::string& preferredTrack() const { return wantedTrack.empty() ? songLink.track : wantedTrack; }

    void load (const BankSnapshot& b)
    {
        for (int i = 0; i < kPatterns; ++i)
            slot (i).load (b.patterns[(size_t) i]);
        setActive (b.active);
        setSync (b.sync);
        setMuted (b.muted);
        setHostTranspose (b.hostTranspose);
        setRecallMode (b.recallMode);
        setRecallNote (b.recallNote);
        setTransposeOn (b.transposeOn);
        setFollowOn (b.followOn);
        setBindOn (b.bindOn);
        setTransposeRange (b.transposeLow, b.transposeHigh);
        setAdvMode (b.advMode);
        setClockMode (b.clockMode);
        setTrackOffset (b.trackOffset);
        setBendRange (b.bendRange);
        setSlideMode (b.slideMode);
        setPortaTime (b.portaTime);
        setLinkOn (b.linkOn);
        setSongMode (b.songMode);
        setFollowTrado (b.followTrado);
        for (int i = 0; i < kPatterns; ++i)
            setPartBars (i, b.bars[(size_t) i]);
        setVoiceLock (b.voiceLock);
        setPinnedVoice (b.pinnedVoice);
        partNames = b.names;
        partRecipes = b.recipes;
        songLink = b.link;
        wantedTrack = b.wantedTrack;
        synthProfile = b.synthProfile;
    }

private:
    std::atomic<uint64_t> voiceLockValue { 0 }, voicePinValue { 0 };
    std::array<Pattern, kPatterns> slots;
    std::array<std::string, kPatterns> partNames;
    std::array<Recipe, kPatterns> partRecipes;
    SongLink songLink;
    std::string wantedTrack;
    std::string synthProfile;
    std::atomic<int> active { 0 };
    std::atomic<bool> sync { true };
    std::atomic<bool> mutedValue { false };
    std::atomic<int> hostTransposeValue { 0 };
    std::atomic<float> padXValue { 0.5f }, padYValue { 0.5f };
    std::atomic<unsigned> padGen { 0 };
    std::atomic<int> recallModeValue { RecallNextBar }, recallNoteValue { kRecallDefaultNote };
    std::atomic<bool> transposeOnValue { false }, followOnValue { false }, bindOnValue { false };
    std::atomic<int> transposeLowValue { kTransposeDefaultLow }, transposeHighValue { kTransposeDefaultHigh };
    std::atomic<int> advModeValue { AdvClock };
    std::atomic<int> clockModeValue { ClockHost };
    std::atomic<int> trackOffsetValue { 0 }, bendRangeValue { 2 }, slideModeValue { 0 }, portaTimeValue { 40 };
    std::atomic<bool> linkOnValue { true };
    std::atomic<bool> songModeValue { false };
    std::atomic<bool> followTradoValue { true };
    std::array<std::atomic<int>, kPatterns> partBarsValue {};
};

// A PatternBank is 120 KB and a BankSnapshot 40 KB, and a Windows thread has 1 MB of stack: a function that needs a bank of
// its own keeps it on the heap. `new BankSnapshot (...)` builds the snapshot there, without a copy on the caller's stack.
inline std::unique_ptr<BankSnapshot> snapshotOnHeap (const PatternBank& bank)
{
    return std::unique_ptr<BankSnapshot> (new BankSnapshot (bank.snapshot()));
}

// The bank of a new instance.
inline std::unique_ptr<BankSnapshot> newBankSnapshot()
{
    const auto bank = std::make_unique<PatternBank>();
    return snapshotOnHeap (*bank);
}

// UI thread only. Randomizes one lane over all 32 cells, skipping the locked ones; it never touches the key or the chord lane.
// Musical rules (the same weights the generator uses, C35):
//   Gate: a step plays when its metric weight (defaultStepWeight, by the rate) + `density` + a little noise reaches 100, so the
//     downbeats are almost always there and the weak steps come and go.
//   Pitch A and B: the strong steps (weight 80 or more) land on chord tones (chord note indices or scale degrees 0 2 4 7, as the lane
//     reads them); the weak steps move by one or two degrees from the previous note, so the line has a contour. Always inside the scale.
//   Velocity: accents on the strong steps.
//   Transpose: now and then an octave up or down. The caller then runs keepTiesAfterRoll (CasalTies.h): a tie stays one note.
// The other lanes are as random as before. `density` is 0-100 (the Gate's chance of a weak step).
inline void randomizeLane (Pattern& p, int lane, std::mt19937& rng, int density = 55)
{
    const int degrees = std::min (kMaxDegree, scaleDef (p.getMode()).size * 2 - 1);
    const int rate = p.getRate();
    const bool chordReads = (lane == PitchA || lane == PitchB) && p.getPitchMode (lane) == PitchChord;
    const int tones[] = { 0, 2, 4, 7 }, chordTones[] = { 0, 1, 2, 3 };
    int previous = 0;
    for (int i = 0; i < kMaxSteps; ++i)
    {
        const auto chance = [&] (int percent) { return std::uniform_int_distribution<int> (0, 99) (rng) < percent; };
        const int weight = defaultStepWeight (rate, i);
        if (p.locked (lane, i))
        {
            if (lane == PitchA || lane == PitchB)
                previous = p.step (lane, i);
            continue;
        }
        int v = 0;
        if (lane == Gate)
            v = weight + density + std::uniform_int_distribution<int> (-25, 25) (rng) >= 100 ? 1 : 0;
        else if (lane == PitchA || lane == PitchB)
        {
            if (weight >= 80)
                v = (chordReads ? chordTones : tones)[std::uniform_int_distribution<int> (0, 3) (rng)];
            else
                v = previous + std::uniform_int_distribution<int> (-2, 2) (rng);
            v = std::clamp (v, 0, degrees);
            previous = v;
        }
        else if (lane == Velocity)
            v = weight >= 80 ? std::uniform_int_distribution<int> (100, 122) (rng) : std::uniform_int_distribution<int> (60, 95) (rng);
        else if (lane == ProbAB)
            v = chance (65) ? 0 : 25 * std::uniform_int_distribution<int> (1, 4) (rng);
        else if (lane == Hold)
            v = chance (20) ? 1 : 0;
        else if (lane == Length)
            v = std::uniform_int_distribution<int> (30, 100) (rng);
        else if (lane == Ratchet)
            v = chance (75) ? 1 : std::uniform_int_distribution<int> (2, 4) (rng);
        else if (lane == Chance)
            v = chance (60) ? 100 : 25 * std::uniform_int_distribution<int> (1, 3) (rng);
        else if (lane == Octave)
            v = chance (70) ? laneNeutral (lane) : std::uniform_int_distribution<int> (1, 3) (rng);
        else if (lane == Transpose)
            v = chance (70) ? laneNeutral (lane) : laneNeutral (lane) + (chance (50) ? 12 : -12); // octaves only: the notes come from the harmony
        else if (lane == Offset)
            v = chance (60) ? laneNeutral (lane) : laneNeutral (lane) + std::uniform_int_distribution<int> (-15, 15) (rng);
        else if (isCcLane (lane))
            v = std::uniform_int_distribution<int> (0, 127) (rng);
        else
            v = std::uniform_int_distribution<int> (0, degrees) (rng);
        p.setStep (lane, i, v);
    }
}

// UI thread only. Puts every unlocked cell of a lane back to its neutral value (Gate and Hold: off; pitches: degree 0).
inline void resetLane (Pattern& p, int lane)
{
    for (int i = 0; i < kMaxSteps; ++i)
        if (! p.locked (lane, i))
            p.setStep (lane, i, laneNeutral (lane));
}

// "Play as": how the part plays, as one choice instead of two settings. It is not a role: it is the voice and the mode of Pitch A,
// which the file already saves, so it is read from them (a part drawn by hand or loaded from a song shows the right one) and nothing new is stored.
enum PlayAs { PlayChords = 0, PlayArpeggio, PlayNotes, kNumPlayAs };

inline int playAsOf (int voiceMode, int pitchAMode) noexcept
{
    return voiceMode == VoiceChord ? PlayChords : pitchAMode == PitchChord ? PlayArpeggio : PlayNotes;
}

// Chords: the whole chord on every step (Pitch A is left as it is: with this voice it picks the inversion). Arpeggio: one note per step, Pitch A reading
// chord notes. Notes: one note per step, Pitch A reading scale degrees.
inline void setPlayAs (Pattern& p, int playAs)
{
    p.editVoice ([playAs] (VoiceLock& v)
    {
        v.voiceMode = playAs == PlayChords ? VoiceChord : VoiceMono;
        if (playAs == PlayArpeggio)
            v.pitchA = PitchChord;
        else if (playAs == PlayNotes)
            v.pitchA = PitchScale;
    });
}
} // namespace casal
