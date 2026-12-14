#pragma once

#include "Scheduler.h"

#include <array>
#include <cmath>

namespace trado
{

/** MIDI channel (1..16) each voice's last noteOn used, so its noteOff goes to the same channel even if the
    user changes the channel while the note sounds. Shared by the sequencer and the test notes. */
struct VoiceChannels
{
    std::array<int, static_cast<std::size_t> (kMaxRows)> channel {};

    void fill (int ch) noexcept { channel.fill (ch); }

    /** The channel an event must be sent on. A noteOn adopts `currentChannel`; a noteOff keeps its noteOn's. */
    int resolve (const NoteEvent& e, int currentChannel) noexcept
    {
        auto& c = channel[static_cast<std::size_t> (e.voice)];

        if (e.isNoteOn)
            c = currentChannel;

        return c;
    }
};

/** A control change produced by the panic (emitted on the current MIDI channel). */
struct CcEvent
{
    int offset;
    int controller;
    int value;
};

/** Test notes and panic. No JUCE, no allocation, no locks: runs on the audio thread and is testable anywhere.

    The UI cannot call into the audio thread, so it bumps counters (one per voice, one for the panic) and this class
    compares them with the last value it saw. It does not depend on the transport: a test note sounds with the
    transport stopped, as long as the host calls processBlock.

    - A test note is the voice's CURRENT note (editable), velocity kVelocity scaled by the track level (SPEC-v2 §12.4, F19; 1..127), lasting kLengthSeconds in samples, and it
      ignores mute / solo (a test always sounds). Several clicks in one block count once.
    - Retriggering cuts first: a noteOff for the previous test note (or the sequencer's pending note, via Scheduler::cut)
      at the same offset, before the noteOn.
    - A test note also cuts the other tracks of its choke group (SPEC-v2 §12.2); see the comment in process().
    - Panic: noteOff for every pending sequencer note (Scheduler::panic), every sounding test note and the current note
      of every active voice, then All Sound Off (CC 120) and All Notes Off (CC 123). The sequencer's pending state is cleared.
    - Call process() BEFORE Scheduler::process() in the same block (pending offsets are relative to the block start). */
class Audition
{
public:
    static constexpr int kVelocity = 100;
    static constexpr double kLengthSeconds = 0.2; // fixed: a test note also sounds with the transport stopped, so it ignores the note length
    static constexpr int kAllSoundOff = 120;
    static constexpr int kAllNotesOff = 123;

    struct Requests
    {
        std::array<unsigned, static_cast<std::size_t> (kMaxRows)> test {}; // bumped by the UI per click
        unsigned panic = 0;
    };

    struct Output
    {
        EventList notes;
        std::array<CcEvent, 2> cc {};
        int numCc = 0;
    };

    Audition() noexcept { remaining.fill (kNone); emittedOff.fill (kNone); }

    void prepare (double sampleRate) noexcept
    {
        lengthSamples = std::max (1, static_cast<int> (std::lround (sampleRate * kLengthSeconds)));
        remaining.fill (kNone);
    }

    int getLengthSamples() const noexcept { return lengthSamples; }

    /** Counters already seen are `baseline`: requests made before (e.g. while no block ran) do not fire. */
    void syncTo (const Requests& baseline) noexcept { seen = baseline; }

    bool isSounding (int voice) const noexcept { return remaining[static_cast<std::size_t> (voice)] != kNone; }

    void process (const Requests& req, const Pattern& pattern, Scheduler& scheduler, int numSamples, Output& out) noexcept
    {
        out.notes.count = 0;
        out.numCc = 0;
        emittedOff.fill (kNone);

        if (req.panic != seen.panic)
        {
            seen = req; // test clicks in the same block are swallowed by the panic
            panic (pattern, scheduler, out);
            return;
        }

        for (int v = 0; v < kMaxRows; ++v) // all reserved rows, so a click on a row that is not active yet is not kept for later
        {
            const auto i = static_cast<std::size_t> (v);

            if (req.test[i] == seen.test[i])
                continue;

            seen.test[i] = req.test[i];

            // Cut whatever this voice is playing, then start the test note, all at offset 0.
            release (v, 0, scheduler, out);

            // Choke: the rest of the group stops first (test notes and sequencer notes alike), at the same offset.
            // The other direction (the sequencer cutting a sounding test note) is not done: the scheduler does not track test notes.
            releaseGroup (v, 0, pattern, scheduler, out);

            sounding[i] = pattern.getNote (v);
            out.notes.insert ({ 0, sounding[i], true, v, std::min (cell::kMaxVelocity, std::max (cell::kMinVelocity, level::scale (kVelocity, pattern.getLevel (v)))) });
            remaining[i] = lengthSamples;
        }

        // Count down the sounding test notes; their noteOff may fall in a later block.
        for (int v = 0; v < kMaxRows; ++v)
        {
            auto& r = remaining[static_cast<std::size_t> (v)];

            if (r == kNone)
                continue;

            if (r < numSamples)
            {
                out.notes.insert ({ r, sounding[static_cast<std::size_t> (v)], false, v });
                emittedOff[static_cast<std::size_t> (v)] = r;
                r = kNone;
            }
            else
            {
                r -= numSamples;
            }
        }
    }

    /** A pad hit (MIDI input, SPEC-v2 §10.4, F14): the track's current note at `offset` samples into the block, with the received velocity
        (1..127) scaled by the track level, lasting `length` samples. Like a test note it ignores mute / solo and the transport, and it cuts the
        voice and the rest of its choke group at `offset`, before the noteOn. Call it AFTER process() and BEFORE Scheduler::process() of the same
        block, with the same `numSamples`, in offset order. Appends to out.notes. */
    void trigger (int voice, int velocity, int offset, int length, const Pattern& pattern, Scheduler& scheduler, int numSamples, Output& out) noexcept
    {
        if (voice < 0 || voice >= kMaxRows || numSamples <= 0)
            return;

        offset = std::min (std::max (offset, 0), numSamples - 1);
        release (voice, offset, scheduler, out);
        releaseGroup (voice, offset, pattern, scheduler, out);

        const auto i = static_cast<std::size_t> (voice);
        sounding[i] = pattern.getNote (voice);
        out.notes.insert ({ offset, sounding[i], true, voice,
                            std::min (cell::kMaxVelocity, std::max (cell::kMinVelocity, level::scale (velocity, pattern.getLevel (voice)))) });

        const int end = offset + std::max (1, length);

        if (end < numSamples)
        {
            out.notes.insert ({ end, sounding[i], false, voice });
            emittedOff[i] = end;
            remaining[i] = kNone;
        }
        else
        {
            remaining[i] = end - numSamples; // relative to the start of the next block, like the countdown in process()
        }
    }

private:
    static constexpr int kNone = -1;

    /** Stops whatever `v` is playing at `offset`: a sounding test / pad note, a noteOff already placed later in this block (moved up), or
        the sequencer's pending note. */
    void release (int v, int offset, Scheduler& scheduler, Output& out) noexcept
    {
        const auto i = static_cast<std::size_t> (v);

        if (remaining[i] != kNone)
        {
            out.notes.insert ({ offset, sounding[i], false, v });
            remaining[i] = kNone;
        }
        else if (emittedOff[i] != kNone && emittedOff[i] > offset)
        {
            out.notes.removeNoteOff (v, emittedOff[i]);
            out.notes.insert ({ offset, sounding[i], false, v });
            emittedOff[i] = kNone;
        }
        else
        {
            scheduler.cut (v, out.notes, offset);
        }
    }

    void releaseGroup (int v, int offset, const Pattern& pattern, Scheduler& scheduler, Output& out) noexcept
    {
        const int group = pattern.getChoke (v);

        for (int u = 0, n = pattern.getNumRows(); group != 0 && u < n; ++u)
            if (u != v && pattern.getChoke (u) == group)
                release (u, offset, scheduler, out);
    }

    void panic (const Pattern& pattern, Scheduler& scheduler, Output& out) noexcept
    {
        scheduler.panic (out.notes);

        for (int v = 0; v < kMaxRows; ++v)
        {
            auto& r = remaining[static_cast<std::size_t> (v)];

            if (r != kNone)
            {
                out.notes.insert ({ 0, sounding[static_cast<std::size_t> (v)], false, v });
                r = kNone;
            }
        }

        // The current note of every active voice, unless a noteOff for it is already in the list.
        for (int v = 0, n = pattern.getNumRows(); v < n; ++v)
        {
            const int note = pattern.getNote (v);
            bool present = false;

            for (int i = 0; i < out.notes.count; ++i)
            {
                const auto& e = out.notes.events[static_cast<std::size_t> (i)];
                present = present || (e.voice == v && e.note == note && ! e.isNoteOn);
            }

            if (! present)
                out.notes.insert ({ 0, note, false, v });
        }

        out.cc[0] = { 0, kAllSoundOff, 0 };
        out.cc[1] = { 0, kAllNotesOff, 0 };
        out.numCc = 2;
    }

    int lengthSamples = 1;
    Requests seen {};
    std::array<int, static_cast<std::size_t> (kMaxRows)> remaining {}; // samples until the noteOff, or kNone
    std::array<int, static_cast<std::size_t> (kMaxRows)> sounding {};  // the note each test noteOff must release
    std::array<int, static_cast<std::size_t> (kMaxRows)> emittedOff {}; // offset of a test / pad noteOff already placed in this block, or kNone
};

} // namespace trado
