#pragma once

// Input notes held in the transpose range (docs/CASAL.md §4 bis, Chord follow). With Chord follow on, two or more held notes ARE
// the current chord (their pitch classes, as played); one held note transposes, like Transpose by MIDI. Pure and allocation-free
// (audio thread): the processor feeds it the input notes in order and reads the result once per block.
#include "CasalHarmony.h"
#include "CasalRecall.h"
#include "CasalScale.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>

namespace casal
{
struct FollowSettings
{
    int low = kTransposeDefaultLow, high = kTransposeDefaultHigh;
    bool transposeOn = true, followOn = false;
};

class MidiFollow
{
public:
    void reset()
    {
        held = {};
        transposeNow = committed = 0;
        lone = -1;
    }

    // All notes released (CC 123 or CC 120, or a transport reset). The transposition stays.
    void allNotesOff()
    {
        held = {};
        lone = -1;
    }

    void noteOn (int note, const FollowSettings& s)
    {
        if (note < s.low || note > s.high || note < 0 || note > 127)
            return;
        setHeld (note, true);
        const int semitones = transposeForNote (note, s.low, s.high);
        if (! s.followOn) // plain Transpose by MIDI: the last note played stays
        {
            if (s.transposeOn)
                transposeNow = committed = semitones;
            return;
        }
        // Chord follow: a lone note transposes while it is alone; when a second one joins, it was the start of a chord, so the
        // transposition goes back to what it was before that note.
        if (heldCount() == 1)
        {
            lone = note;
            if (s.transposeOn)
                transposeNow = semitones;
        }
        else
        {
            lone = -1;
            transposeNow = committed;
        }
    }

    void noteOff (int note, const FollowSettings& s)
    {
        if (note < 0 || note > 127 || ! isHeld (note))
            return;
        setHeld (note, false);
        if (note == lone && heldCount() == 0) // a lone note let go alone: its transposition stays
        {
            if (s.transposeOn)
                committed = transposeNow;
            lone = -1;
        }
    }

    int transpose() const { return transposeNow; }
    int heldCount() const { return static_cast<int> (std::bitset<64> (held[0]).count() + std::bitset<64> (held[1]).count()); }
    bool chordActive (bool followOn) const { return followOn && heldCount() >= 2; }

    // The held notes as a chord: the lowest note is the root (in the octave of the progression's base note), and the other pitch
    // classes sit above it, ascending, without repeats. Valid when chordActive.
    Chord chord() const
    {
        Chord c;
        int bass = -1;
        std::array<bool, 12> has {};
        for (int n = 0; n < 128; ++n)
            if (isHeld (n))
            {
                if (bass < 0)
                    bass = n;
                has[(size_t) ((n - bass % 12 + 12 * 11) % 12)] = true;
            }
        if (bass < 0)
            return c;
        c.root = kBaseNote + rootSemitones (bass % 12);
        for (int i = 0; i < 12 && c.count < kMaxChordNotes; ++i)
            if (has[(size_t) i])
                c.offset[(size_t) c.count++] = i;
        return c;
    }

private:
    bool isHeld (int n) const { return (held[(size_t) (n >> 6)] >> (n & 63)) & 1u; }
    void setHeld (int n, bool on)
    {
        auto& word = held[(size_t) (n >> 6)];
        const uint64_t bit = uint64_t (1) << (n & 63);
        word = on ? (word | bit) : (word & ~bit);
    }

    std::array<uint64_t, 2> held {};
    int transposeNow = 0, committed = 0, lone = -1;
};
} // namespace casal
