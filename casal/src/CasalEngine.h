#pragma once

// Casal engine (audio thread, docs/CASAL.md §3). No JUCE, no allocation, no locks: it reads the pattern atomics and writes
// into a caller-owned fixed array. Positions come from the host ppq (absolute time, no phase origin); lane step = global step
// modulo the lane's own length; the chord lane has its own length and steps per chord, so lanes of different lengths drift apart (the polyrhythm). One voice: mono, or a whole chord of up to 8 notes with the pattern's voicing (Ratchet repeats it inside the step, Hold ties it to the next step); the step decides Gate, Chance, A or B, pitch, Octave, Transpose, Velocity and Length; every
// noteOn is paired with a noteOff (next step, gate end, stop, jump or a changed transport).
#include "CasalHarmony.h"
#include "CasalLaneIndex.h"
#include "CasalPattern.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace casal
{
struct Event
{
    int sample = 0;
    bool on = false;
    int note = 0;
    int velocity = 0;
    int channel = 1;
    bool cc = false; // a controller change instead of a note: `note` is the controller number, `velocity` its value
    bool bend = false; // a pitch bend instead of a note: `note` is the 14-bit value, 0..16383 with 8192 = centre
};

inline constexpr int kBendCentre = 8192;

struct Transport
{
    bool playing = false;
    double ppq = 0.0;
    double bpm = 120.0;
    int transpose = 0; // live transposition in semitones (Transpose by MIDI), added after the scale
    bool follow = false; // Chord follow: held input notes are the chord and replace the chord lane (and passing chords)
    Chord followChord;
    // Reset mode: the global step that is step 0 of the pattern. Steps before it are skipped (they belong to the sequence that was
    // reset) and every lane, dice and chord counts from it. 0 = the host clock as it is.
    long long origin = 0;
    // MIDI advance: play only this step of the pattern (a position in the pattern, origin 0), straight (no swing) and without ties,
    // from `ppq` = step / steps per beat. The block is then as long as the step and its strum need: every event is relative to its start.
    long long onlyStep = -1;
    // Track offset: every note of the instance moves by this many ms (-63..+63), on top of the lane and the humanize. Off in MIDI advance.
    int trackOffset = 0;
    // Slide: the pitch bend range of the synth in semitones (1-24); a glide of more than this reaches only the end of the range.
    int bendRange = 2;
    // How a Slide glides: 0 = a pitch bend sweep, 1 = the synth's portamento (CC 65 on while the glide lasts, CC 5 = portaTime).
    int slideMode = 0, portaTime = 40;
    // Offline render (MIDI export, C135): > 0 plays only [0, offlineEnd) quarter notes from ppq 0: no step whose slot is at or past it (not even
    // one a negative offset would bring forward), no note, CC, bend or glide at or past it, and a repetition a negative offset moves before 0
    // starts at 0 with its length kept (as Trado's offline render, D92). 0 = live: nothing changes.
    double offlineEnd = 0.0;
};

// Deterministic dice: a hash of the absolute step, the lane and the seed (no state), 0-99.
inline int roll (long long step, int lane, uint32_t seed) { return (int) ((hash64 (step, lane, seed) >> 11) % 100); }

inline long long floorMod (long long a, long long m) { return ((a % m) + m) % m; }
inline long long floorDiv (long long a, long long b) { return (a - floorMod (a, b)) / b; }

class Engine
{
public:
    static constexpr int kMaxEvents = 256; // a ratchet of 8 on a chord of 8 notes is 128 events in one step
    // Block and segment boundaries are floating-point positions that may differ by an ulp; a step this close to a boundary belongs
    // to the block that starts there (window [start - eps, end - eps)), whichever way the rounding went.
    static constexpr double kEps = 1e-9;

    void reset() { heldCount = 0; wasPlaying = false; bendDirty = false; portaOn = false; lastBend = -1; forgetControllers(); }

    // Fills `out` (capacity kMaxEvents) with the events of this block, in time order; returns how many.
    int process (const Pattern& part, const ChordShapes& shapes, const Transport& t, double sampleRate, int numSamples, Event* out)
    {
        const auto p = part.pin(); // the part as it is at the start of the block: a load that lands during it waits for the next one
        int count = 0;
        // Every noteOn that went out is closed here, and an off is never dropped: noteOns stop when kMaxVoices events of room are left.
        // `resetControllers`: a stop or a jump also puts the pitch bend and the portamento back; the end of a note alone does not (a Slide ties
        // notes, and the Pitch bend lane keeps its value across them).
        const auto closeHeld = [&] (int sample, bool resetControllers = false)
        {
            for (int i = 0; i < heldCount; ++i)
                if (count < kMaxEvents)
                    out[count++] = { sample, false, heldNote[(size_t) i], 0, heldChannel };
            heldCount = 0;
            if (resetControllers && portaOn && count < kMaxEvents)
            {
                out[count++] = { sample, false, 65, 0, heldChannel, true }; // the portamento goes off with the note that ended its glide
                portaOn = false;
            }
            if (resetControllers && bendDirty && count < kMaxEvents) // a glide was cut short (stop, jump, a new chord): the pitch bend goes back to the centre
            {
                out[count++] = { sample, false, kBendCentre, 0, heldChannel, false, true };
                bendDirty = false;
            }
        };

        if (! t.playing || t.ppq < 0.0 || t.bpm <= 0.0 || sampleRate <= 0.0 || numSamples <= 0)
        {
            closeHeld (0, true);
            wasPlaying = false;
            return count;
        }

        const double ppqPerSample = t.bpm / 60.0 / sampleRate;
        const double start = t.ppq;
        const double end = start + numSamples * ppqPerSample;
        const bool bounded = t.offlineEnd > 0.0; // an offline render of [0, offlineEnd)
        const double windowEnd = bounded ? std::min (end, t.offlineEnd) : end;

        const bool single = t.onlyStep >= 0; // a trigger from MIDI advance: not part of a stream, no jumps to detect
        // Start of playback or a jump (loop, locate): the sounding notes end at once.
        if (! single && (! wasPlaying || std::abs (start - lastEnd) > 0.01))
        {
            closeHeld (0, true);
            forgetControllers(); // after a start or a jump every CC lane sends its value again at its first step
        }
        if (! single)
        {
            wasPlaying = true;
            lastEnd = end;
        }

        const double spb = stepsPerBeat (p.getRate());
        const double stepLen = 1.0 / spb;
        const double shift = single ? 0.0 : (p.getSwing() - 50) / 50.0 * stepLen; // odd steps are late: 50 % straight .. 75 % hard
        const int root = p.getRoot(), mode = p.getMode();
        const uint32_t seed = p.getSeed();
        const int channel = p.getChannel();
        const bool chordVoice = p.getVoiceMode() == VoiceChord;

        const auto sampleOf = [&] (double ppq)
        {
            return std::clamp ((int) std::floor ((ppq - start) / ppqPerSample), 0, numSamples - 1);
        };
        const auto inWindow = [&] (double ppq) { return ppq >= start - kEps && ppq < windowEnd - kEps; };

        // A strummed chord starts its later notes after the step: look back far enough to find the steps they belong to.
        // Humanize and the Offset lane  move notes off the grid; both are off in MIDI advance (the step is played straight, like swing).
        // A note can move later (humanize, positive offset) or earlier (negative offset), so the look-back and the look-ahead both grow.
        const int humanTime = single ? 0 : p.getHumanizeTime(), humanVelocity = single ? 0 : p.getHumanizeVelocity();
        const bool offsetOn = ! single && p.laneOn (Offset);
        const int trackMs = single ? 0 : std::clamp (t.trackOffset, -kMaxOffsetMs, kMaxOffsetMs);
        const double msToPpq = t.bpm / 60.0 / 1000.0;
        const double earlyMax = ((offsetOn ? kMaxOffsetMs : 0) + std::max (0, -trackMs)) * msToPpq;
        const double humanMaxPpq = (humanTime + (offsetOn ? kMaxOffsetMs : 0) + std::max (0, trackMs)) * msToPpq;
        const double maxDelay = (chordVoice ? strumMaxDelayPpq (p, shapes, t.bpm) : 0.0) + humanMaxPpq;
        const long long first = single ? t.onlyStep : std::max (0LL, (long long) std::floor ((start - maxDelay) * spb) - 1);
        const long long last = single ? t.onlyStep : (long long) std::floor ((end + earlyMax) * spb) + 1;

        // The distance between two consecutive repetitions of step s (what Ratchet divides), and how far repetition jj of step s moves off
        // its slot: the humanize delay plus the step's Offset, never more than just under half the gap to the repetition before or after
        // it, so notes keep their order and a noteOff can never come before its noteOn. Stateless: the same in every block.
        const auto gapOf = [&] (long long s) { return (stepLen + ((s & 1) ? -shift : shift)) / laneValue (p, Ratchet, s); };
        const auto shiftOf = [&] (long long s, int jj)
        {
            if (humanTime == 0 && ! offsetOn && trackMs == 0)
                return 0.0;
            const double room = 0.49 * std::min (gapOf (s), jj > 0 ? gapOf (s) : gapOf (s - 1));
            const double lagMs = humanTime > 0 ? (double) (hash64 (s * 16 + jj, kLanes + 1, seed) % (uint64_t) (humanTime + 1)) : 0.0;
            const double offsetMs = offsetOn ? (double) (laneValue (p, Offset, s) - laneNeutral (Offset)) : 0.0;
            return std::clamp ((lagMs + offsetMs + trackMs) * msToPpq, -room, room);
        };

        for (long long k = first; k <= last; ++k)
        {
            // k is the global step (time); kp is the step of the pattern (what every lane, dice and chord reads), counted from the reset.
            const long long kp = k - t.origin;
            if (kp < 0)
                continue;
            // Swing delays the odd steps, so an even step lasts stepLen + shift and an odd one stepLen - shift: the span of a
            // step is what Ratchet divides and Length is a fraction of.
            const double stepAt = (double) k * stepLen + ((kp & 1) ? shift : 0.0);
            const double span = stepLen + ((kp & 1) ? -shift : shift);
            if (bounded && stepAt >= t.offlineEnd - kEps) // a step of the bar after the render: none of it, even brought forward by an offset
                continue;
            // CC lanes: at the start of each step, independent of Gate and Chance, a lane that is shown sends its
            // value when it differs from the last one it sent (or its controller number changed): no flood of equal messages.
            if (inWindow (stepAt))
                for (int c = 0; c < kCcLanes; ++c)
                {
                    const int lane = Cc1 + c;
                    if (! p.laneOn (lane) || p.ccNumber (lane) == kCcOff) // Off: this lane sends nothing
                        continue;
                    const int number = p.ccNumber (lane), value = laneValue (p, lane, kp);
                    if ((value != lastCc[(size_t) c] || number != lastCcNumber[(size_t) c]) && count < kMaxEvents)
                    {
                        out[count++] = { sampleOf (stepAt), false, number, value, channel, true };
                        lastCc[(size_t) c] = value;
                        lastCcNumber[(size_t) c] = number;
                    }
                }

            // The Pitch bend lane, like a CC lane: at the start of each step, when its value changes, one pitch bend (63 = centre; full scale is the
            // bend range of the synth). Do not combine it with Slide in pitch bend mode: the two would bend the same note.
            if (inWindow (stepAt) && p.laneOn (Bend) && ! single)
            {
                const int value = laneValue (p, Bend, kp);
                if (value != lastBend && count < kMaxEvents)
                {
                    const int bendNote = std::clamp (kBendCentre + (int) std::lround ((value - laneNeutral (Bend)) * (double) kBendCentre / laneNeutral (Bend)), 0, 16383);
                    out[count++] = { sampleOf (stepAt), false, bendNote, 0, channel, false, true };
                    lastBend = value;
                    bendDirty = value != laneNeutral (Bend);
                }
            }

            if (stepAt - earlyMax >= end - kEps || stepAt + span <= start - kEps - maxDelay || ! stepSounds (p, kp, seed))
                continue;

            const bool useB = p.step (ProbAB, laneStepIndex (p, ProbAB, kp)) > roll (kp, ProbAB, seed);
            const int lane = useB ? PitchB : PitchA;
            const int value = p.step (lane, laneStepIndex (p, lane, kp));

            // Octave and Transpose (lane, then the live transposition from MIDI) move every note of the step the same way.
            const int adjust = 12 * (laneValue (p, Octave, kp) - laneNeutral (Octave))
                             + laneValue (p, Transpose, kp) - laneNeutral (Transpose) + t.transpose;

            // The mono note of any step (used by Slide to know where the glide goes): same rules as the line below.
            const auto monoNote = [&] (long long kk)
            {
                const bool b = p.step (ProbAB, laneStepIndex (p, ProbAB, kk)) > roll (kk, ProbAB, seed);
                const int ln = b ? PitchB : PitchA;
                const int v = p.step (ln, laneStepIndex (p, ln, kk));
                const int adj = 12 * (laneValue (p, Octave, kk) - laneNeutral (Octave)) + laneValue (p, Transpose, kk) - laneNeutral (Transpose) + t.transpose;
                const int pitch = p.getPitchMode (ln) == PitchChord ? chordNote (t.follow ? t.followChord : chordAtStep (p, shapes, kk), v) : noteFor (root, mode, v);
                // The Range folds the written note into the register first; the Octave lane and Transpose move it after.
                // The default register (C2-C4) leaves a mono line as written: only a range the user moved folds it.
                const int low = p.getRegisterLow(), high = p.getRegisterHigh();
                const bool rangeSet = low != kDefaultRegisterLow || high != kDefaultRegisterHigh;
                return std::clamp ((rangeSet ? foldIntoRegister (pitch, low, high) : pitch) + adj, 0, 127);
            };

            // The notes of this step. Mono: Pitch A / B read their value as a scale degree or as a note of the chord playing at
            // this step. Chord: the chord at this step voiced with the pattern's voicing; the pitch lane is the inversion.
            Voicing notes;
            if (chordVoice)
            {
                notes = voicesAt (p, shapes, t, kp, value);
                for (int i = 0; i < notes.count; ++i)
                    notes.note[(size_t) i] = std::clamp (notes.note[(size_t) i] + adjust, 0, 127);
                sortUnique (notes); // clamping can make two notes the same
            }
            else
            {
                notes.count = 1;
                notes.note[0] = monoNote (kp);
            }

            const int velocity = p.laneOn (Velocity) ? laneValue (p, Velocity, kp) : p.getVelocity();
            const double gate = laneValue (p, Length, kp) / 100.0;
            const int ratchet = laneValue (p, Ratchet, kp);
            const double sub = span / ratchet;

            // Hold: the last repetition of this step is tied to the next step when that one sounds; and this step's first
            // repetition continues the previous step's notes when that one was tied (legato, no gap between the two).
            // Slide (C61, mono only) is a Hold that also glides: the note is tied to the next one and a pitch bend sweeps from its pitch to the
            // next note's during the second half of the step, then goes back to the centre as the next note starts (a legato synth plays them
            // as one voice). It needs one note per step (no Ratchet) and the next note to be another pitch.
            const auto slides = [&] (long long kk) { return ! single && ! chordVoice && laneValue (p, Slide, kk) != 0; };
            const bool tiesOut = ! single && (laneValue (p, Hold, kp) != 0 || slides (kp)) && stepSounds (p, kp + 1, seed);
            const bool tiedIn = ! single && kp > 0 && (laneValue (p, Hold, kp - 1) != 0 || slides (kp - 1)) && stepSounds (p, kp - 1, seed);
            const auto glideSemitones = [&] (long long kk) // the distance the slide of step kk covers, 0 = none
            {
                if (! slides (kk) || ! stepSounds (p, kk, seed) || ! stepSounds (p, kk + 1, seed) || laneValue (p, Ratchet, kk) != 1)
                    return 0;
                return monoNote (kk + 1) - monoNote (kk);
            };
            const int glide = glideSemitones (kp);
            const int bendRange = std::clamp (t.bendRange, 1, 24);
            const auto bendValue = [&] (double fraction)
            {
                return std::clamp (kBendCentre + (int) std::lround (glide * fraction * kBendCentre / bendRange), 0, 16383);
            };

            for (int j = 0; j < ratchet; ++j)
            {
                // Humanize and Offset: `lag` moves the whole repetition (all the notes of the chord and their end), see shiftOf. The humanize
                // delay and the velocity jitter are a stateless hash of the step, the repetition and the seed, so the same bar always sounds the same.
                const double lag = shiftOf (kp, j);
                const int jitter = humanVelocity > 0 ? (int) (hash64 (kp * 16 + j, kLanes + 2, seed) % (uint64_t) (2 * humanVelocity + 1)) - humanVelocity : 0;
                const int repVelocity = std::clamp (velocity + jitter, 1, 127);
                // Offline, a repetition a negative offset would move before ppq 0 starts at 0 instead of being lost.
                const double at = bounded ? std::max (0.0, stepAt + j * sub + lag) : stepAt + j * sub + lag;

                // The glide of this step: bend events between the middle of the step and the start of the next note.
                // Portamento (slide mode 1): the synth does the glide. CC 5 sets its time and CC 65 turns it on right after the note that starts the slide.
                const bool portaStart = glide != 0 && j == 0 && t.slideMode == 1 && ! portaOn;
                if (glide != 0 && j == 0 && t.slideMode != 1)
                {
                    const double nextAt = (double) (k + 1) * stepLen + (((kp + 1) & 1) ? shift : 0.0) + shiftOf (kp + 1, 0);
                    const double rampFrom = std::max (at, nextAt - 0.5 * span);
                    constexpr int kRamp = 6;
                    for (int r = 1; r < kRamp; ++r)
                    {
                        const double when = rampFrom + (nextAt - rampFrom) * r / kRamp;
                        if (inWindow (when) && count < kMaxEvents - kMaxVoices)
                        {
                            out[count++] = { sampleOf (when), false, bendValue ((double) r / kRamp), 0, channel, false, true };
                            bendDirty = true;
                        }
                    }
                }

                // A tied note does not end at its gate: it waits for the next step (one step of grace in case that step was
                // edited away meanwhile, so a note can never hang).
                const double noteEnd = (j == ratchet - 1 && tiesOut) ? ((double) (k + 1) * stepLen + stepLen + shift) : at + sub * gate;

                // When each note of the chord starts: all at `at`, or spread by the strum (never past the end of the note).
                std::array<double, kMaxVoices> onset {};
                std::array<int, kMaxVoices> noteVelocity {};
                strumVoices (p, shapes, kp, j, notes, repVelocity, std::min (noteEnd - at, std::max (gapOf (kp) + (j == ratchet - 1 ? shiftOf (kp + 1, 0) : shiftOf (kp, j + 1)) - lag, 0.0)) * 0.9, t.bpm, at, onset, noteVelocity);

                double firstOnset = onset[0];
                for (int i = 1; i < notes.count; ++i)
                    firstOnset = std::min (firstOnset, onset[(size_t) i]);
                bool anyInWindow = false;
                for (int i = 0; i < notes.count; ++i)
                    anyInWindow = anyInWindow || inWindow (onset[(size_t) i]);
                if (! anyInWindow)
                    continue;

                const bool triggerNow = inWindow (firstOnset); // the moment the previous chord ends and this one begins
                std::array<bool, kMaxVoices> started {};

                if (triggerNow)
                {
                    const int triggerSample = sampleOf (firstOnset);
                    if (j == 0 && tiedIn && heldCount > 0)
                    {
                        // Legato: the new notes start, then the held notes that are not part of the new chord end, in the same
                        // sample. A note in both just goes on: no noteOff and no new noteOn.
                        for (int i = 0; i < notes.count; ++i)
                        {
                            const int n = notes.note[(size_t) i];
                            if (isHeld (n))
                                started[(size_t) i] = true;
                            else if (onset[(size_t) i] <= firstOnset && count < kMaxEvents - kMaxVoices)
                            {
                                out[count++] = { triggerSample, true, n, noteVelocity[(size_t) i], channel };
                                started[(size_t) i] = true;
                                pendingHeld[(size_t) pendingCount++] = n;
                            }
                        }
                        for (int h = heldCount - 1; h >= 0; --h)
                        {
                            bool keep = false;
                            for (int i = 0; i < notes.count; ++i)
                                keep = keep || notes.note[(size_t) i] == heldNote[(size_t) h];
                            if (! keep && count < kMaxEvents)
                            {
                                out[count++] = { triggerSample, false, heldNote[(size_t) h], 0, heldChannel };
                                heldNote[(size_t) h] = heldNote[(size_t) --heldCount];
                            }
                        }
                        for (int i = 0; i < pendingCount; ++i)
                            heldNote[(size_t) heldCount++] = pendingHeld[(size_t) i];
                        pendingCount = 0;
                        if (kp > 0 && glideSemitones (kp - 1) != 0 && count < kMaxEvents - 1) // the note this glide was going to has begun
                        {
                            if (t.slideMode == 1)
                            {
                                if (glide == 0 && portaOn) // portamento off again, unless this note slides on
                                {
                                    out[count++] = { triggerSample, false, 65, 0, channel, true };
                                    portaOn = false;
                                }
                            }
                            else
                            {
                                out[count++] = { triggerSample, false, kBendCentre, 0, channel, false, true }; // the bend returns to the centre
                                bendDirty = false;
                            }
                        }
                        heldChannel = channel;
                        offPpq = noteEnd;
                    }
                    else
                    {
                        // The previous chord ends at its gate end, or here if the gate would overlap this one.
                        closeHeld (offPpq <= firstOnset ? sampleOf (offPpq) : triggerSample);
                        offPpq = noteEnd;
                    }
                }

                for (int i = 0; i < notes.count; ++i)
                {
                    const int n = notes.note[(size_t) i];
                    if (started[(size_t) i] || ! inWindow (onset[(size_t) i]) || isHeld (n) || heldCount >= kMaxVoices
                        || count >= kMaxEvents - kMaxVoices)
                        continue;
                    out[count++] = { sampleOf (onset[(size_t) i]), true, n, noteVelocity[(size_t) i], channel };
                    heldNote[(size_t) heldCount++] = n;
                    heldChannel = channel;
                    if (! triggerNow && offPpq < onset[(size_t) i]) // a late note of a chord that began in an earlier block
                        offPpq = noteEnd;
                }

                if (portaStart && inWindow (firstOnset) && count < kMaxEvents - 2)
                {
                    out[count++] = { sampleOf (firstOnset), false, 5, std::clamp (t.portaTime, 0, 127), channel, true };
                    out[count++] = { sampleOf (firstOnset), false, 65, 127, channel, true };
                    portaOn = true;
                }
            }
        }

        if (heldCount > 0 && offPpq < end)
            closeHeld (sampleOf (offPpq));

        return count;
    }

private:
    // Value of a lane at global step k; a hidden lane is not read and gives its neutral value.
    static int laneValue (const PatternView& p, int lane, long long k)
    {
        return p.laneOn (lane) ? p.step (lane, laneStepIndex (p, lane, k)) : laneNeutral (lane);
    }

    // Gate, then Chance (a hash of step, lane and seed: same bar, same result).
    static bool stepSounds (const PatternView& p, long long k, uint32_t seed)
    {
        return laneValue (p, Gate, k) != 0 && laneValue (p, Chance, k) > roll (k, Chance, seed);
    }

    // The chord of step k voiced for the chord voice, inside the register. `inversion` is the pitch lane's value.
    static Voicing voicesAt (const PatternView& p, const ChordShapes& shapes, const Transport& t, long long k, int inversion)
    {
        if (t.follow && p.getVoiceLeading()) // nothing before the played chord to lead from: the closest fit in the register
            return leadVoicing (t.followChord, shapes.voicings, p.getVoicing(), p.getRegisterLow(), p.getRegisterHigh(), nullptr);
        if (p.getVoiceLeading()) // automatic inversion: the pitch lane is not used
        {
            const auto base = leadChain (p, shapes, chordSpanAt (p, k).index);
            Chord passing;
            if (passingChordAt (p, shapes, k, passing)) // a passing chord leads from the chord it interrupts
            {
                const auto interrupted = baseChordAt (p, shapes, chordSpanAt (p, k).index);
                return leadVoicing (passing, shapes.voicings, p.getVoicing(), p.getRegisterLow(), p.getRegisterHigh(), &base,
                                    chordPitchClasses (passing) != chordPitchClasses (interrupted));
            }
            return base;
        }
        const auto chord = t.follow ? t.followChord : chordAtStep (p, shapes, k);
        auto v = voiceChord (chord, shapes.voicings, p.getVoicing(), inversion);
        const int move = fitRegister (v, p.getRegisterLow(), p.getRegisterHigh());
        for (int i = 0; i < v.count; ++i)
            v.note[(size_t) i] += move;
        return v;
    }

    // The pattern's strum as a table entry, or -1 (none, or an index outside the table).
    static int strumEntry (const PatternView& p, const ChordShapes& shapes)
    {
        const int s = p.getStrum() - 1;
        return p.getVoiceMode() == VoiceChord && s >= 0 && s < shapes.strums.size ? s : -1;
    }

    // Longest strum delay (quarter notes) of the pattern's strum, for the look-back over steps.
    static double strumMaxDelayPpq (const PatternView& p, const ChordShapes& shapes, double bpm)
    {
        const int s = strumEntry (p, shapes);
        if (s < 0)
            return 0.0;
        int longest = 0;
        for (int v = 0; v < kMaxVoices; ++v)
            longest = std::max (longest, (int) shapes.strums.offsetMs[(size_t) s][(size_t) v]);
        return longest / 1000.0 * bpm / 60.0;
    }

    // Start time and velocity of every note of the chord (notes ascending). Without a strum all start at `at` with the step's
    // velocity. With one, the n-th note played waits offsetMs[n] and gets velocity + velocity[n]; the order is up (lowest first), down,
    // alternate (up on even repetitions, down on odd ones, as a guitar strums down on the beat and up between, C128; the repetition
    // counts the steps and the ratchet) or random (a shuffle from a hash of the step, the repetition and the seed: no state). A delay
    // never passes `limit` (the note's own length).
    static void strumVoices (const PatternView& p, const ChordShapes& shapes, long long k, int j, const Voicing& notes, int velocity,
                             double limit, double bpm, double at, std::array<double, kMaxVoices>& onset,
                             std::array<int, kMaxVoices>& noteVelocity)
    {
        const int s = strumEntry (p, shapes);
        std::array<int, kMaxVoices> position {}; // position[i] = when note i (ascending) is played
        for (int i = 0; i < notes.count; ++i)
            position[(size_t) i] = i;

        if (s >= 0)
        {
            const int order = shapes.strums.order[(size_t) s];
            const bool down = order == StrumDown || (order == StrumAlternate && ((k + j) & 1) == 1);
            if (down)
                for (int i = 0; i < notes.count; ++i)
                    position[(size_t) i] = notes.count - 1 - i;
            else if (order == StrumRandom)
                for (int i = notes.count - 1; i > 0; --i) // Fisher-Yates driven by the hash
                    std::swap (position[(size_t) i], position[(size_t) (hash64 (k * 16 + j, 40 + i, p.getSeed()) % (uint64_t) (i + 1))]);
        }

        for (int i = 0; i < notes.count; ++i)
        {
            const int pos = position[(size_t) i];
            double delay = 0.0;
            int bonus = 0;
            if (s >= 0)
            {
                delay = std::min (shapes.strums.offsetMs[(size_t) s][(size_t) pos] / 1000.0 * bpm / 60.0, std::max (limit, 0.0));
                bonus = shapes.strums.velocity[(size_t) s][(size_t) pos];
            }
            onset[(size_t) i] = at + delay;
            noteVelocity[(size_t) i] = std::clamp (velocity + bonus, 1, 127);
        }
    }

    bool isHeld (int note) const
    {
        for (int i = 0; i < heldCount; ++i)
            if (heldNote[(size_t) i] == note)
                return true;
        return false;
    }

    void forgetControllers() { lastCc.fill (-1); lastCcNumber.fill (-1); lastBend = -1; }

    bool wasPlaying = false;
    bool portaOn = false;   // CC 65 portamento was turned on and not yet off (Slide in portamento mode)
    bool bendDirty = false; // a pitch bend away from the centre was sent and not yet put back
    int lastBend = -1; // the value the Pitch bend lane sent last
    std::array<int, kCcLanes> lastCc { { -1, -1, -1 } }, lastCcNumber { { -1, -1, -1 } }; // what each CC lane sent last
    std::array<int, kMaxVoices> heldNote {}, pendingHeld {}; // the notes that are sounding (a noteOn went out, no noteOff yet)
    int heldCount = 0, pendingCount = 0, heldChannel = 1;
    double offPpq = 0.0, lastEnd = 0.0;
};

// Recall and reset by MIDI, audio-thread side: the pattern asked for and where it starts, and the step that becomes
// step 0 (Reset mode) with the position where that begins. `origin` is the global step the pattern counts from.
struct RecallState
{
    int pending = -1;
    double atPpq = 0.0;
    long long resetStep = -1;  // pending reset: the global step that becomes step 0 (-1 none)
    double resetAtPpq = 0.0;
    long long origin = 0;      // the step the pattern counts from now
    bool wasPlaying = false;
    double lastEnd = 0.0;      // end of the last running block, to catch a loop wrap
    double lastSwitchPpq = 0.0; // where the last change of pattern made here landed (Song mode counts the part's bars from it, E61.7)
};

// An input note-on at `ppqAtNote`. Stopped (or without a usable clock), the pattern changes at once; playing, at the boundary the
// mode asks for. The latest request wins. Notes outside the 12-note range are ignored.
inline void recallRequest (PatternBank& bank, RecallState& r, int note, bool playing, double ppqAtNote, double beatsPerBar)
{
    const int target = recallPatternForNote (note, bank.getRecallNote());
    if (bank.getRecallMode() == RecallOff || target < 0)
        return;
    if (! playing)
    {
        bank.setActive (target);
        r.pending = -1;
        return;
    }
    r.pending = target;
    r.atPpq = recallSwitchPpq (bank.getRecallMode(), ppqAtNote, stepsPerBeat (bank.current().getRate()), beatsPerBar);
}

// Reset mode: a note sends the sequence back to its first step. Playing, the next step that starts at or after the note becomes step
// 0 (a note exactly on a step takes that step); stopped there is nothing to send back (playback starts from the host's position).
inline void resetRequest (const PatternBank& bank, RecallState& r, bool playing, double ppqAtNote)
{
    if (! playing)
        return;
    const double spb = stepsPerBeat (bank.current().getRate());
    r.resetStep = (long long) std::ceil (ppqAtNote * spb - Engine::kEps);
    r.resetAtPpq = (double) r.resetStep / spb;
}

// Plays one block with the bank's active pattern. A pending recall or reset splits the block at its sample: the engine runs on the
// segment before it as it was and on the rest with the new pattern or the new origin, so the change lands exactly on the boundary.
// `emit (event, sampleInBlock)` receives every event in time order. `scratch` has Engine::kMaxEvents entries. With `runEngine` false
// (MIDI advance, whose steps come from the input notes) the clock plays nothing but recalls still happen.
// `patchAt` >= 0: `onPatch()` runs once where the block reaches that position (at its start if it is already behind), as a
// split of its own, so a part rewritten there plays whole: old before the sample, new from it. Before a recall at the same position.
struct NoPatch
{
    void operator()() const noexcept {}
};

template <typename Emit, typename OnPatch = NoPatch>
void processBlockWithRecall (Engine& engine, PatternBank& bank, RecallState& r, const ChordShapes& shapes, const Transport& t,
                             double sampleRate, int numSamples, Event* scratch, Emit&& emit, bool runEngine = true,
                             double patchAt = -1.0, OnPatch&& onPatch = OnPatch {})
{
    if (! t.playing)
    {
        r.pending = -1;
        r.resetStep = -1;
        r.origin = 0; // a new start counts from the host's position again
        r.wasPlaying = false;
    }
    const double ppqPerSample = sampleRate > 0.0 && t.bpm > 0.0 ? t.bpm / 60.0 / sampleRate : 0.0;
    const double blockEnd = t.ppq + numSamples * ppqPerSample - Engine::kEps;

    // A loop wrap (or a jump backwards): a part waiting for a boundary at or past the end of the previous block would never reach it, so
    // it starts right at the start of the loop. Requiring `r.atPpq >= r.lastEnd - 0.01` leaves alone a MIDI recall that just arrived
    // inside this block for a later bar.
    if (t.playing && t.ppq >= 0.0 && ppqPerSample > 0.0 && numSamples > 0)
    {
        if (r.wasPlaying && t.ppq < r.lastEnd - 0.01 && r.pending >= 0 && r.atPpq >= r.lastEnd - 0.01)
        {
            bank.setActive (r.pending);
            r.pending = -1;
            r.lastSwitchPpq = t.ppq;
        }
        r.wasPlaying = true;
        r.lastEnd = t.ppq + numSamples * ppqPerSample;
    }

    bool patchDue = patchAt >= 0.0;
    if (patchDue && (ppqPerSample <= 0.0 || patchAt <= t.ppq))
    {
        onPatch(); // no clock, or the boundary is already here: before anything plays
        patchDue = false;
    }
    int offset = 0;
    while (true)
    {
        const bool recallHere = r.pending >= 0 && ppqPerSample > 0.0 && r.atPpq < blockEnd;
        const bool resetHere = r.resetStep >= 0 && ppqPerSample > 0.0 && r.resetAtPpq < blockEnd;
        const bool patchHere = patchDue && patchAt < blockEnd;
        const bool resetFirst = resetHere && (! recallHere || r.resetAtPpq < r.atPpq);
        const double switchAt = resetFirst ? r.resetAtPpq : r.atPpq;
        const bool patchFirst = patchHere && (! (recallHere || resetHere) || patchAt <= switchAt);
        const bool switchHere = recallHere || resetHere || patchHere;
        const double at = patchFirst ? patchAt : switchAt;
        const int end = switchHere ? std::clamp ((int) std::floor ((at - t.ppq) / ppqPerSample + 1e-6), offset, numSamples) : numSamples;

        if (runEngine && (end > offset || ! switchHere))
        {
            Transport segment = t;
            segment.ppq = t.ppq + offset * ppqPerSample;
            segment.origin = r.origin;
            const int count = engine.process (bank.current(), shapes, segment, sampleRate, end - offset, scratch);
            for (int i = 0; i < count; ++i)
                emit (scratch[i], scratch[i].sample + offset);
        }
        if (! switchHere)
            break;
        if (patchFirst)
        {
            onPatch();
            patchDue = false;
        }
        else if (resetFirst)
        {
            r.origin = r.resetStep;
            r.resetStep = -1;
        }
        else
        {
            bank.setActive (r.pending);
            r.pending = -1;
            r.lastSwitchPpq = std::max (at, t.ppq + end * ppqPerSample);
        }
        offset = end;
        if (offset >= numSamples)
            break;
    }
}
} // namespace casal
