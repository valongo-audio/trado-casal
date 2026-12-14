#pragma once

// MIDI advance: in this mode the host clock plays nothing; every input note plays the next step of the pattern at
// the moment it arrives, so the rhythm is the player's. A step keeps what it is made of (Ratchet, Length, Strum, the chord, Octave,
// Transpose, Velocity, the CC lanes) at the host's tempo and the pattern's rate, but is straight (no swing) and is not tied to the next step
// (Hold ties to a step that has not been played yet). The step events come from the same Engine, asked for one step (Transport::onlyStep);
// they are queued with their time and handed out as the blocks go by. Audio thread: fixed arrays only, no allocation, no locks.
//
// noteOff always paired: a new step cuts the previous one as the mono engine does (notes that sound end at that moment, notes whose
// start is still in the future never start), and stopAll closes everything that sounds.
#include "CasalEngine.h"

namespace casal
{
class MidiAdvance
{
public:
    static constexpr int kQueue = 512;
    static constexpr int kSounding = 32;

    // The step the next input note plays, and the last one played (-1 before the first), counted from 0 at every start.
    long long nextStep() const { return counter; }
    long long lastStep() const { return last; }

    // An input note at `sample` of the current block: queue the events of the next step. `t` is the block's transport (tempo, live
    // transposition, chord follow); `scratch` has Engine::kMaxEvents entries.
    void trigger (Engine& engine, const Pattern& p, const ChordShapes& shapes, const Transport& t, double sampleRate, int sample, Event* scratch)
    {
        if (! t.playing || t.bpm <= 0.0 || sampleRate <= 0.0)
            return;
        const long long step = counter++;
        last = step;

        const double spb = stepsPerBeat (p.getRate());
        const double ppqPerSample = t.bpm / 60.0 / sampleRate;
        Transport one = t;
        one.origin = 0;
        one.onlyStep = step;
        one.ppq = (double) step / spb;
        // Long enough for the step, a step of grace and the longest strum delay (0.25 s): every event is inside the block.
        const double samples = 3.0 / spb / ppqPerSample + 0.3 * sampleRate;
        const int length = (int) std::min (samples, 100.0e6);

        const int n = engine.process (p, shapes, one, sampleRate, length, scratch);
        cutAt (sample);
        if (queued + n > kQueue)
            return; // no room: this step is lost (never half of it: the offs would be missing)
        for (int i = 0; i < n; ++i)
            insert (scratch[i], sample + scratch[i].sample);
    }

    // The events due in the next `numSamples` samples, in time order, as emit (event, sampleInBlock); the rest wait for the next block.
    template <typename Emit>
    void flush (int numSamples, Emit&& emit)
    {
        int kept = 0;
        for (int i = 0; i < queued; ++i)
        {
            auto e = queue[(size_t) i];
            if (e.sample < numSamples)
            {
                track (e);
                emit (e, std::max (e.sample, 0));
            }
            else
            {
                e.sample -= numSamples;
                queue[(size_t) kept++] = e;
            }
        }
        queued = kept;
    }

    // Everything that sounds ends now (sample 0), nothing waits, and the next step is the first again: the transport stopped, the mode
    // changed or the host started over.
    template <typename Emit>
    void stopAll (Emit&& emit)
    {
        for (int i = 0; i < soundingCount; ++i)
            emit (Event { 0, false, sounding[(size_t) i].note, 0, sounding[(size_t) i].channel }, 0);
        soundingCount = 0;
        queued = 0;
        counter = 0;
        last = -1;
    }

private:
    struct Voice { int note, channel; };

    // A new step at `sample`: what still sounds ends there, and what has not started never will (with its end).
    void cutAt (int sample)
    {
        // Notes whose start is still in the future: remove the start and the end that belongs to it.
        for (int i = 0; i < queued; ++i)
        {
            if (queue[(size_t) i].cc || ! queue[(size_t) i].on || queue[(size_t) i].sample <= sample)
                continue;
            const auto start = queue[(size_t) i];
            remove (i);
            for (int j = i; j < queued; ++j)
                if (! queue[(size_t) j].cc && ! queue[(size_t) j].on && queue[(size_t) j].note == start.note && queue[(size_t) j].channel == start.channel)
                {
                    remove (j);
                    break;
                }
            --i;
        }
        // Notes that already started and end later: end at the new step.
        for (int i = 0; i < queued; ++i)
            if (! queue[(size_t) i].cc && ! queue[(size_t) i].on && queue[(size_t) i].sample > sample)
                queue[(size_t) i].sample = sample;
        // Moving the ends may have put them out of order: a stable insertion sort (the queue is small and nearly sorted).
        for (int i = 1; i < queued; ++i)
        {
            const auto e = queue[(size_t) i];
            int j = i - 1;
            while (j >= 0 && queue[(size_t) j].sample > e.sample)
            {
                queue[(size_t) (j + 1)] = queue[(size_t) j];
                --j;
            }
            queue[(size_t) (j + 1)] = e;
        }
    }

    void insert (Event e, int sample)
    {
        e.sample = sample;
        int at = queued++;
        while (at > 0 && queue[(size_t) (at - 1)].sample > sample) // after every event at the same time: offs queued first come first
        {
            queue[(size_t) at] = queue[(size_t) (at - 1)];
            --at;
        }
        queue[(size_t) at] = e;
    }

    void remove (int i)
    {
        for (int j = i; j + 1 < queued; ++j)
            queue[(size_t) j] = queue[(size_t) (j + 1)];
        --queued;
    }

    // What has gone out and has not ended yet, to close it on a stop.
    void track (const Event& e)
    {
        if (e.cc)
            return;
        if (e.on)
        {
            if (soundingCount < kSounding)
                sounding[(size_t) soundingCount++] = { e.note, e.channel };
            return;
        }
        for (int i = 0; i < soundingCount; ++i)
            if (sounding[(size_t) i].note == e.note && sounding[(size_t) i].channel == e.channel)
            {
                sounding[(size_t) i] = sounding[(size_t) --soundingCount];
                break;
            }
    }

    std::array<Event, kQueue> queue {};
    std::array<Voice, kSounding> sounding {};
    int queued = 0, soundingCount = 0;
    long long counter = 0, last = -1;
};
} // namespace casal
