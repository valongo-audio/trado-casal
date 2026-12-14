#pragma once

// Naming the chord a set of notes makes, for what the user plays: Chord follow and Capture show it ("Dm7/F") on the Chord row. Unlike
// `detectChord` (CasalCapture.h), which answers in degrees of the scale for the chord lane and rejects what does not fit, this reads the
// notes on their own: any root, the inversion (the bass, when it is not the root) and a chord without its fifth. The names come from the quality
// table (chords.json), nothing is programmed here. Pure; message thread only (allocates the text).
#include "CasalCapture.h"

#include <string>

namespace casal
{
struct ChordName
{
    int rootPc = 0;        // pitch class of the root, 0 = C
    int quality = 0;       // entry of the quality table
    int bassPc = 0;        // pitch class of the lowest note
    bool noFifth = false;  // the quality's fifth is not played
    bool operator== (const ChordName& o) const { return rootPc == o.rootPc && quality == o.quality && bassPc == o.bassPc && noFifth == o.noFifth; }
};

// The best reading of `notes` (MIDI numbers, any order, octaves and repeats allowed). The root is the bass when a quality fits from it, otherwise
// the first pitch class upwards that makes one; a quality played in full beats one with the fifth left out. nullopt: fewer than two pitch classes,
// or nothing in the table fits.
inline std::optional<ChordName> identifyChord (const int* notes, int count, const QualityTable& qualities)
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
    if ((held & (held - 1)) == 0)
        return std::nullopt;

    const int bassPc = ((bass % 12) + 12) % 12;
    std::optional<ChordName> best;
    int bestScore = -1;
    for (int attempt = 0; attempt < 12; ++attempt)
    {
        const int pc = (bassPc + attempt) % 12; // the bass first, then upwards
        if (! (held & (1 << pc)))
            continue;
        const auto seen = capture::rotateMask (held, pc);
        for (int q = 0; q < qualities.size; ++q)
        {
            const auto mask = capture::qualityMask (qualities.items[(size_t) q]);
            int score = -1;
            bool noFifth = false;
            if (mask == seen)
                score = 100;
            else if (qualities.items[(size_t) q].count >= 4 && (mask & (1 << 7)) && (mask & ~(1 << 7)) == seen)
            {
                score = 60; // a seventh or extended chord without its fifth: the usual shortcut of a pianist
                noFifth = true;
            }
            if (score < 0)
                continue;
            score += attempt == 0 ? 20 : 0;   // a chord whose root is the bass is the plain reading
            score -= q / 8;                    // earlier entries of the table are the simpler names
            if (score > bestScore)
            {
                bestScore = score;
                best = ChordName { pc, q, bassPc, noFifth };
            }
        }
    }
    return best;
}

// "Dm7", "C/E", "G7(no5)". Uses the quality's suffix like the chord lane does (chordLabel).
inline std::string chordNameText (const ChordName& n, const QualityTable& qualities, bool flats = false)
{
    const auto label = chordLabel (qualities, kBaseNote + n.rootPc, 0, 0, n.quality + 1, Diatonic, 0, flats);
    std::string text = label.name;
    if (n.noFifth)
        text += "(no5)";
    if (n.bassPc != n.rootPc)
        text += std::string ("/") + pitchClassName (n.bassPc, flats);
    return text;
}
} // namespace casal
