#pragma once

#include "Scheduler.h"

#include <array>
#include <cmath>

namespace trado::midiin
{

/** One incoming note event as the audio thread sees it. Pure data: no JUCE.
    A noteOn with velocity 0 must be converted to a noteOff by the caller. */
struct InEvent
{
    int offset;   // samples from the start of the block
    int channel;  // 1..16
    int note;     // 0..127
    int velocity; // 1..127 for a noteOn; ignored for a noteOff
    bool isNoteOn;
};

/** A pad hit: a track to fire right now with the received velocity, without waiting for the pattern. */
struct PadHit
{
    int voice;
    int velocity; // 1..127, before the track level
    int offset;
};

/** Fixed-capacity list of pad hits of one block. Never allocates; surplus hits are dropped. */
struct PadList
{
    static constexpr int kCapacity = 128;

    std::array<PadHit, kCapacity> hits {};
    int count = 0;

    void add (PadHit h) noexcept
    {
        if (count < kCapacity)
            hits[static_cast<std::size_t> (count++)] = h;
    }
};

/** Does the input channel setting (0 = omni, 1..16) accept an event on channel `ch`? */
constexpr bool acceptsChannel (int setting, int ch) noexcept
{
    return setting == kOmni || setting == ch;
}

enum class Kind
{
    none,
    mute,    // index = track (row) to toggle
    pattern, // index = part slot 0..kNumPatterns-1 to select
    reset,   // restart the pattern from step 0
    transpose, // index = -1 or +1 semitone, added to the transposition of the output notes
    pad      // the note is some track's note: it fires that track
};

struct Action
{
    Kind kind = Kind::none;
    int index = 0;
};

/** What a CONTROL note means, from its distance to the base note (the block of kControlCount notes, then the two transpose notes). Pads are not
    considered here. */
constexpr Action controlAction (int note, int baseNote) noexcept
{
    const int d = note - baseNote;

    if (d < 0 || d >= kBlockCount)
        return {};

    if (d == kTransposeDown || d == kTransposeUp)
        return { Kind::transpose, d == kTransposeUp ? 1 : -1 };

    if (d < kReset)
        return { Kind::mute, d - kMuteFirst };

    if (d == kReset)
        return { Kind::reset, 0 };

    return { Kind::pattern, d - kPatternFirst };
}

/** Shifts the transport so that a reset (note 14 of the control block) makes the block being processed start at ppq 0 for the scheduler.
    The scheduler reads everything from the ppq (steps, laps for the conditions, bars for the pattern change), so moving the origin is
    all a reset needs: the scheduler sees a jump, flushes its pending noteOffs and starts again at step 0 of lap 0.
    The shift is dropped as soon as the host stops or jumps (locate, loop), so it never outlives the playback it was made in.
    No JUCE, no allocation. */
class PhaseShift
{
public:
    /** Asks for the reset to take effect at the next apply(), i.e. at the start of the block in which the note arrived (a few ms early at most). */
    void requestReset() noexcept { pending = true; }

    /** The transport the scheduler must see. `blockPpq` is how far the host ppq advances in this block. */
    Transport apply (Transport t, double blockPpq) noexcept
    {
        const bool valid = t.playing && std::isfinite (t.ppq) && std::isfinite (blockPpq);

        if (! valid)
        {
            origin = 0.0;
            hasExpected = false;
            pending = false; // a reset asked for while stopped means nothing: playback starts at step 0 anyway
            return t;
        }

        if (hasExpected && std::abs (t.ppq - expected) > Scheduler::kJumpTolerancePpq)
            origin = 0.0; // the host located or looped: its own position is the truth again

        if (pending)
        {
            origin = t.ppq;
            pending = false;
        }

        expected = t.ppq + blockPpq;
        hasExpected = true;
        t.ppq -= origin;
        return t;
    }

    double getOrigin() const noexcept { return origin; }

private:
    bool pending = false;
    bool hasExpected = false;
    double origin = 0.0;
    double expected = 0.0;
};

/** Routes the incoming notes. No JUCE, no allocation, no locks.

    - A note equal to the CURRENT note of an active track is a pad: it fires that track with the received velocity (PadList), ignoring mute / solo and
      the pattern, like a test note. Several tracks sharing a note all fire. A pad wins over a control note on the same pitch.
    - Otherwise, with the base note B: B + 0..13 toggles the mute of track 1..14 (kMuteCount); B + 14 resets the playback to step 0; B + 15..46 selects
      part 1..32. Only noteOn does anything. The control block: kMuteCount mutes, reset, kNumPatterns parts
      (kControlCount in all, D55).
    - Events on a channel the setting does not accept, and every event when the input is disabled, are ignored.
    - Two notes after the block (E11.3, D140): B + 47 lowers and B + 48 raises by a semitone the notes the sequencer plays (Pattern::getTranspose,
      -24..+24, not saved; pads and the test note are not transposed). With a base of 80 or 81 they would be past note 127.

    The control actions write the pattern's atomics from the audio thread (mute, selected part): each is a single relaxed
    store of an independent value, like the UI's writes; the editor picks them up with its timer. */
class Router
{
public:
    /** Handles one event. Returns true if it did something (so the caller may swallow it instead of passing it on). */
    bool handle (const InEvent& e, Pattern& pattern, PadList& pads) noexcept
    {
        if (! pattern.getInputEnabled() || ! acceptsChannel (pattern.getInputChannel(), e.channel))
            return false;

        bool isPad = false;

        for (int v = 0, n = pattern.getNumRows(); v < n; ++v)
        {
            if (pattern.getNote (v) != e.note)
                continue;

            isPad = true;

            if (e.isNoteOn)
                pads.add ({ v, std::min (cell::kMaxVelocity, std::max (cell::kMinVelocity, e.velocity)), e.offset });
        }

        if (isPad)
            return true;

        const auto a = controlAction (e.note, pattern.getInputBase());

        switch (a.kind)
        {
            case Kind::mute:
                if (e.isNoteOn && a.index < pattern.getNumRows()) // a row that is not active has nothing to mute
                    pattern.setMute (a.index, ! pattern.getMute (a.index));
                return true;

            case Kind::pattern:
                if (e.isNoteOn && a.index < pattern.getNumParts()) // a part that does not exist is not reachable
                    pattern.setSelectedPattern (a.index);
                return true;

            case Kind::reset:
                if (e.isNoteOn)
                    phase.requestReset();
                return true;

            case Kind::transpose:
                if (e.isNoteOn)
                    pattern.setTranspose (pattern.getTranspose() + a.index);
                return true;

            case Kind::pad:
            case Kind::none:
                break;
        }

        return false;
    }

    /** The transport the scheduler must see (after a possible reset). */
    Transport shift (const Transport& t, double blockPpq) noexcept { return phase.apply (t, blockPpq); }


private:
    PhaseShift phase;
};

/** Samples a pad lasts: the track's note length (its own or its part's, % of one step of its rate) at the given tempo. At least 1. */
inline int padLengthSamples (const Pattern& pattern, int voice, double bpm, double sampleRate) noexcept
{
    const double safeBpm = std::isfinite (bpm) && bpm >= 20.0 && bpm <= 400.0 ? bpm : 120.0;
    const double stepSamples = rate::stepPpq (pattern.getEffectiveRate (voice)) * 60.0 / safeBpm * sampleRate;
    return std::max (1, static_cast<int> (std::lround (stepSamples * pattern.getEffectiveNoteLength (voice) / 100.0)));
}

} // namespace trado::midiin
