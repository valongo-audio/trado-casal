#pragma once

// The key of a part (tonic and scale) and what a change of key does to the whole song. Pure: shared by the song file, the undo
// history and the editor. Message thread only.
#include "CasalPattern.h"

#include <array>

namespace casal
{
struct SongKey
{
    int root = 0, mode = 0;
    bool operator== (const SongKey& o) const { return root == o.root && mode == o.mode; }
    bool operator!= (const SongKey& o) const { return ! (*this == o); }
};

using SongKeys = std::array<SongKey, kPatterns>;

inline SongKey keyOf (const Snapshot& s) { return { s.root, s.mode }; }

inline void setKeyOf (Snapshot& s, SongKey k)
{
    s.root = k.root;
    s.mode = k.mode;
}

inline SongKeys songKeysOf (const PatternBank& bank)
{
    SongKeys keys;
    for (int i = 0; i < kPatterns; ++i)
        keys[(size_t) i] = { bank.slot (i).getRoot(), bank.slot (i).getMode() };
    return keys;
}

/** The keys of the song when part `active` takes `wanted`: the parts in the key it had take the new one, scale included; a part that
    modulates moves by the same interval and keeps its scale. */
inline SongKeys songInKey (SongKeys keys, int active, SongKey wanted)
{
    const auto from = keys[(size_t) active];
    const int by = wanted.root - from.root;
    for (auto& k : keys)
    {
        if (k == from)
            k = wanted;
        else
            k.root = (((k.root + by) % 12) + 12) % 12;
    }
    return keys;
}

/** `key` moved by `semitones`; the scale stays. */
inline SongKey steppedKey (SongKey key, int semitones) { return { (((key.root + semitones) % 12) + 12) % 12, key.mode }; }
} // namespace casal
