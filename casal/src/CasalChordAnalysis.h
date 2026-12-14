#pragma once

// Analysing chords: the rest of the chord recognition that C63 started. `detectProgression` reads a whole MIDI file and gives the chord
// lane it implies (the key, the chords with their lengths); `substitutions` offers other chords for one cell of the lane: the same function,
// a tritone substitution, the dominant of the next chord, the seventh. Pure and message thread only (it allocates). The names come from the
// quality table; the music theory here is the small amount any harmony book says, and it only suggests: the user chooses.
#include "CasalChordName.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <string>
#include <vector>

namespace casal::analysis
{
// ----------------------------------------------------------------------------------------------------------------- a progression from a .mid
struct GuessedChord
{
    DetectedChord chord;     // the lane cell: degree and quality
    int steps = 0;           // how long it lasts, in steps of the part
    std::string name;        // "Dm7"
};

struct ProgressionGuess
{
    int root = 0, mode = 0;                  // the key: Major (0) or Natural minor (1)
    std::vector<GuessedChord> chords;
    std::vector<std::pair<int, int>> alsoFits; // other keys (root, mode) that explain the chords almost as well
    int dropped = 0;                          // chords whose root is not a note of the key (the lane stores degrees of the scale)
    int windows = 0;                          // half bars looked at
};

inline const char* keyName (int root, int mode)
{
    static std::string text;
    text = std::string (tonicName (root, mode)) + (mode == 1 ? " minor" : " major");
    return text.c_str();
}

namespace detail
{
struct Span { double start, end; int note; };
inline bool sameChord (const ChordName& a, const ChordName& b) { return a.rootPc == b.rootPc && a.quality == b.quality; }
} // namespace detail

/** The chords of `file`, one reading per half bar (merged when the same chord goes on), the key that explains them best (major or natural minor)
    and the lane cells in that key. `windowSteps` is the length of a half bar in steps of the part. nullopt: no notes, or no chord found. */
inline std::optional<ProgressionGuess> detectProgression (const juce::MidiFile& file, const QualityTable& qualities, int windowSteps)
{
    const int ticksPerQuarter = file.getTimeFormat();
    if (ticksPerQuarter <= 0 || windowSteps < 1)
        return std::nullopt;

    // Every note of every track but the drums (channel 10), as spans in quarter notes.
    std::vector<detail::Span> spans;
    int numerator = 4, denominator = 4;
    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        const auto* track = file.getTrack (t);
        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& m = track->getEventPointer (i)->message;
            if (m.isTimeSignatureMetaEvent() && spans.empty())
                m.getTimeSignatureInfo (numerator, denominator);
            if (m.isNoteOn() && m.getChannel() != 10)
            {
                const auto* off = track->getEventPointer (i)->noteOffObject;
                const double start = m.getTimeStamp() / ticksPerQuarter, end = (off != nullptr ? off->message.getTimeStamp() : m.getTimeStamp() + ticksPerQuarter) / ticksPerQuarter;
                spans.push_back ({ start, std::max (end, start + 0.01), m.getNoteNumber() });
            }
        }
    }
    if (spans.empty())
        return std::nullopt;

    const double bar = 4.0 * numerator / std::max (denominator, 1), window = bar / 2.0;
    double last = 0.0;
    for (const auto& s : spans)
        last = std::max (last, s.end);
    const int windows = std::max (1, (int) std::ceil (last / window - 1e-6));

    struct Run { ChordName name; int windows = 0; };
    std::vector<Run> runs;
    for (int w = 0; w < windows; ++w)
    {
        const double a = w * window, b = a + window;
        std::vector<int> notes;
        for (const auto& s : spans)
            if (std::min (s.end, b) - std::max (s.start, a) >= window * 0.25) // a note that is there for a quarter of the window at least
                notes.push_back (s.note);
        const auto found = notes.empty() ? std::nullopt : identifyChord (notes.data(), (int) notes.size(), qualities);
        if (! found)
        {
            if (! runs.empty())
                ++runs.back().windows; // no chord to read: the last one goes on
            continue;
        }
        if (! runs.empty() && detail::sameChord (runs.back().name, *found))
            ++runs.back().windows;
        else
            runs.push_back ({ *found, 1 });
    }
    if (runs.empty())
        return std::nullopt;

    // The key: the major or natural minor scale that holds the most chord roots (the tonic counts a little more, and so does the first chord).
    const auto score = [&] (int root, int mode)
    {
        double total = 0.0;
        for (size_t i = 0; i < runs.size(); ++i)
        {
            const int degree = capture::degreeOf (root, mode, runs[i].name.rootPc);
            if (degree >= 0)
                total += runs[i].windows * (1.0 + (runs[i].name.rootPc == root ? 0.5 : 0.0) + (i == 0 && runs[i].name.rootPc == root ? 1.0 : 0.0));
        }
        return total;
    };
    const auto holdsEvery = [&] (int root, int mode) // a key that holds the root of every chord: it explains them as well, with other tonic
    {
        for (const auto& r : runs)
            if (capture::degreeOf (root, mode, r.name.rootPc) < 0)
                return false;
        return true;
    };
    double best = -1.0;
    int bestRoot = 0, bestMode = 0;
    for (int mode = 0; mode < 2; ++mode)
        for (int root = 0; root < 12; ++root)
            if (const double s = score (root, mode); s > best)
                best = s, bestRoot = root, bestMode = mode;

    ProgressionGuess guess;
    guess.root = bestRoot;
    guess.mode = bestMode;
    guess.windows = windows;
    for (int mode = 0; mode < 2; ++mode)
        for (int root = 0; root < 12; ++root)
            if (! (root == bestRoot && mode == bestMode) && holdsEvery (root, mode))
                guess.alsoFits.push_back ({ root, mode });

    for (const auto& run : runs)
    {
        const int degree = capture::degreeOf (bestRoot, bestMode, run.name.rootPc);
        const int steps = run.windows * windowSteps;
        if (degree < 0)
        {
            ++guess.dropped;
            if (! guess.chords.empty())
                guess.chords.back().steps += steps; // the chord before goes on over it
            continue;
        }
        const auto mask = capture::qualityMask (qualities.items[(size_t) run.name.quality]);
        const bool isAuto = capture::autoTriadMask (bestMode, degree) == mask && qualities.items[(size_t) run.name.quality].count == 3;
        GuessedChord g;
        g.chord = { degree, isAuto ? 0 : run.name.quality + 1 };
        g.steps = steps;
        ChordName named = run.name;
        named.bassPc = named.rootPc; // the lane stores the chord, not its inversion
        named.noFifth = false;
        g.name = chordNameText (named, qualities, prefersFlats (bestRoot, bestMode));
        guess.chords.push_back (g);
    }
    if (guess.chords.empty())
        return std::nullopt;
    return guess;
}

// ------------------------------------------------------------------------------------------------------------------------------ substitutions & borrowed chords
struct Substitution
{
    std::string label;      // "Same function: Em", "Borrowed (bVII): Bb", "Tritone substitution (subV7): Db7" ...
    int degree = 0, quality = 0;
    bool borrowed = false;  // true = modal interchange or secondary dominant / tritone sub (grouped in Borrowed / Secondary)
};

struct BorrowedOption
{
    std::string roman;      // "bVII", "bVI", "bIII", "bII", "iv", "V7/V", "subV7/I" ...
    std::string name;       // resolved chord name in the current key
    bool secondary = false; // false = Modal interchange, true = Secondary dominants / subV
    int degree = 0;         // 0..11 diatonic scale degree, or 12..23 chromatic semitone offset from tonic
    int quality = 0;        // 0 = Auto, 1..N = quality table index + 1
};

namespace detail
{
// Encodes a root `semiFromTonic` (0..11) as a diatonic scale degree when it belongs to `mode`, else as a chromatic cell (12 + semi).
inline int degreeOrChromatic (int mode, int semiFromTonic)
{
    const int semi = ((semiFromTonic % 12) + 12) % 12;
    const auto& sc = scaleDef (mode);
    for (int d = 0; d < sc.size && d <= kMaxChordDegree; ++d)
        if (sc.semis[d] == semi)
            return d;
    return chromaticDegree (semi);
}

inline bool scaleHasSemitone (int mode, int semiFromTonic)
{
    const int semi = ((semiFromTonic % 12) + 12) % 12;
    const auto& sc = scaleDef (mode);
    for (int d = 0; d < sc.size; ++d)
        if (sc.semis[d] == semi)
            return true;
    return false;
}

inline bool isDiatonicTriad (int mode, int semiFromTonic, bool minorThird)
{
    const int semi = ((semiFromTonic % 12) + 12) % 12;
    const auto& sc = scaleDef (mode);
    for (int d = 0; d < sc.size && d <= kMaxChordDegree; ++d)
    {
        if (sc.semis[d] == semi)
        {
            const int third = degreeSemitonesSigned (mode, d + 2) - degreeSemitonesSigned (mode, d);
            const int fifth = degreeSemitonesSigned (mode, d + 4) - degreeSemitonesSigned (mode, d);
            return fifth == 7 && third == (minorThird ? 3 : 4);
        }
    }
    return false;
}
} // namespace detail

/** Borrowed (modal interchange) and secondary dominant / tritone-sub chords for the "Borrowed / Secondary" submenu of a chord block. */
inline std::vector<BorrowedOption> borrowedMenuOptions (const Snapshot& s, int cell, const QualityTable& qualities)
{
    std::vector<BorrowedOption> out;
    const int root = s.root, mode = s.mode;
    const bool flats = prefersFlats (root, mode);
    const int majQ = qualities.indexOf ("maj") + 1;
    const int minQ = qualities.indexOf ("min") + 1;
    const int domQ = qualities.indexOf ("7") + 1;

    const auto nameOf = [&] (int d, int q)
    {
        return chordLabel (qualities, root, mode, d, q, Diatonic, 0, flats).name;
    };
    const auto addOpt = [&] (const std::string& roman, bool secondary, int semiFromTonic, int q)
    {
        const int d = detail::degreeOrChromatic (mode, semiFromTonic);
        for (const auto& existing : out)
            if (existing.degree == d && existing.quality == q && existing.secondary == secondary)
                return;
        out.push_back ({ roman, nameOf (d, q), secondary, d, q });
    };

    // 1) Modal interchange: bVII, bVI, bIII, bII, iv (and parallel major / harmonic minor colors when not already diatonic).
    if (majQ > 0)
    {
        if (! detail::isDiatonicTriad (mode, 10, false)) addOpt ("bVII", false, 10, majQ);
        if (! detail::isDiatonicTriad (mode, 8,  false)) addOpt ("bVI",  false, 8,  majQ);
        if (! detail::isDiatonicTriad (mode, 3,  false)) addOpt ("bIII", false, 3,  majQ);
        if (! detail::isDiatonicTriad (mode, 1,  false)) addOpt ("bII",  false, 1,  majQ);
    }
    if (minQ > 0 && ! detail::isDiatonicTriad (mode, 5, true))
        addOpt ("iv", false, 5, minQ);
    if (majQ > 0 && ! detail::isDiatonicTriad (mode, 5, false))
        addOpt ("IV", false, 5, majQ); // Dorian IV in minor keys
    if (majQ > 0 && ! detail::isDiatonicTriad (mode, 7, false))
        addOpt ("V", false, 7, majQ);  // Harmonic-minor V in minor keys
    if (minQ > 0 && ! detail::isDiatonicTriad (mode, 7, true))
        addOpt ("v", false, 7, minQ);  // Minor dominant in major keys
    if (majQ > 0 && ! detail::isDiatonicTriad (mode, 0, false))
        addOpt ("I", false, 0, majQ);  // Picardy third in minor keys

    // 2) Secondary dominants (V7/x) and tritone substitutions (subV7).
    if (domQ > 0)
    {
        // Contextual dominant & tritone sub targeting the next chord in the lane.
        if (cell >= 0 && cell < s.chordLength && s.chordLength > 1)
        {
            const int next = (cell + 1) % s.chordLength;
            const int nextSemi = ((chordRootSemitones (mode, s.chordDegree[(size_t) next]) % 12) + 12) % 12;
            const auto nextLabel = chordLabel (qualities, root, mode, s.chordDegree[(size_t) next], 0, Diatonic, 0, flats);
            addOpt ("V7/" + nextLabel.roman, true, nextSemi + 7, domQ);
            addOpt ("subV7/" + nextLabel.roman, true, nextSemi + 1, domQ);
        }

        // Standard secondary dominants targeting the non-tonic degrees of the scale (V7/ii .. V7/vi, etc.).
        const auto& sc = scaleDef (mode);
        const int maxDeg = std::min (sc.size, 7);
        for (int target = 1; target < maxDeg; ++target)
        {
            const int targetSemi = sc.semis[target];
            const int fifthAbove = (targetSemi + 7) % 12;
            if (fifthAbove == 7) // V7/I is the primary dominant
                continue;
            // Skip diminished triad targets (no stable tonicization).
            const int fifth = degreeSemitonesSigned (mode, target + 4) - degreeSemitonesSigned (mode, target);
            if (fifth != 7)
                continue;
            const auto targetLabel = chordLabel (qualities, root, mode, target, 0, Diatonic, 0, flats);
            addOpt ("V7/" + targetLabel.roman, true, fifthAbove, domQ);
        }

        // Tritone substitution of the primary dominant (subV7/I = bII7).
        addOpt ("subV7/I", true, 1, domQ);
    }

    return out;
}

/** Other chords for cell `cell` of the snapshot's chord lane, in its key: diatonic substitutions (same function, seventh, diatonic dominant of next)
    plus borrowed modal interchange chords (bVII, bVI, bIII, bII, iv, I, IV, V7) and secondary dominants / tritone substitutions (V7/x, subV7). */
inline std::vector<Substitution> substitutions (const Snapshot& s, int cell, const QualityTable& qualities)
{
    std::vector<Substitution> out;
    if (cell < 0 || cell >= s.chordLength)
        return out;
    const int mode = s.mode, root = s.root, size = scaleDef (mode).size;
    const int degree = s.chordDegree[(size_t) cell], quality = s.chordQuality[(size_t) cell];
    const auto shapes = qualities.shapes();
    const bool flats = prefersFlats (root, mode);
    const auto nameOf = [&] (int d, int q) { return chordLabel (qualities, root, mode, d, q, Diatonic, 0, flats).name; };
    const auto rootSemiOf = [&] (int d) { return ((chordRootSemitones (mode, d) % 12) + 12) % 12; };
    const auto add = [&] (const std::string& why, int d, int q, bool isBorrowed)
    {
        for (const auto& o : out)
            if (o.degree == d && o.quality == q)
                return;
        if (d == degree && q == quality)
            return;
        out.push_back ({ why + ": " + nameOf (d, q), d, q, isBorrowed });
    };

    // The same function: tonic (I, iii, vi), subdominant (ii, IV) or dominant (V, vii) in a seven-note scale (diatonic cells).
    if (size == 7 && ! isChromaticDegree (degree))
    {
        const int groups[7] = { 0, 1, 0, 1, 2, 0, 2 }; // tonic, subdominant, dominant by degree
        for (int d = 0; d < 7; ++d)
            if (d != degree && groups[d] == groups[degree % 7])
                add ("Same function", d, 0, false);
    }

    // The seventh: the usual one for the chord's quality.
    const auto chord = resolveChord (shapes, root, mode, degree, quality, Diatonic, 0);
    const bool minorThird = chord.count > 1 && chord.offset[1] == 3, majorThird = chord.count > 1 && chord.offset[1] == 4;
    const int dominantQ = qualities.indexOf ("7") + 1, majorSeventhQ = qualities.indexOf ("maj7") + 1, minorSeventhQ = qualities.indexOf ("m7") + 1;
    const int majQ = qualities.indexOf ("maj") + 1, minQ = qualities.indexOf ("min") + 1;
    const int curSemi = rootSemiOf (degree);
    if (chord.count == 3)
    {
        if (minorThird && minorSeventhQ > 0)
            add ("Seventh", degree, minorSeventhQ, false);
        else if (majorThird && curSemi == 7 && dominantQ > 0)
            add ("Seventh", degree, dominantQ, false);
        else if (majorThird && majorSeventhQ > 0)
            add ("Seventh", degree, majorSeventhQ, false);
    }

    // A tritone substitution of a dominant seventh (subV7): now works for non-diatonic roots too (e.g. G7 -> Db7 in C major).
    const bool isDominantSeventh = chord.count == 4 && chord.offset[1] == 4 && chord.offset[2] == 7 && chord.offset[3] == 10;
    if (isDominantSeventh && dominantQ > 0)
    {
        const int tritoneSemi = (curSemi + 6) % 12;
        const int d = detail::degreeOrChromatic (mode, tritoneSemi);
        add ("Tritone substitution (subV7)", d, dominantQ, true);
    }

    // The dominant of the next chord (V7/next) and its tritone substitution (subV7/next).
    const int next = (cell + 1) % s.chordLength;
    if (next != cell && dominantQ > 0)
    {
        const int nextSemi = rootSemiOf (s.chordDegree[(size_t) next]);
        if (nextSemi != curSemi)
        {
            const int domSemi = (nextSemi + 7) % 12;
            const int d = detail::degreeOrChromatic (mode, domSemi);
            const bool diatonicRoot = ! isChromaticDegree (d);
            // Secondary dominant whose root is in the scale stays in top-level Suggest; chromatic-root V7 goes under Borrowed / Secondary.
            add ("Dominant of the next chord", d, dominantQ, ! diatonicRoot);

            const int subSemi = (nextSemi + 1) % 12;
            add ("Tritone sub of next (subV7)", detail::degreeOrChromatic (mode, subSemi), dominantQ, true);
        }
    }

    // Contextual modal interchange suggestions for this cell.
    const bool majorLike = detail::scaleHasSemitone (mode, 4);
    const bool minorLike = detail::scaleHasSemitone (mode, 3) && ! majorLike;
    if (majorLike && majQ > 0 && minQ > 0)
    {
        if (curSemi == 5 && ! detail::isDiatonicTriad (mode, 5, true)) // IV -> iv
            add ("Borrowed (iv)", detail::degreeOrChromatic (mode, 5), minQ, true);
        if ((curSemi == 7 || curSemi == 11 || curSemi == 0) && ! detail::isDiatonicTriad (mode, 10, false)) // V / vii / I -> bVII
            add ("Borrowed (bVII)", detail::degreeOrChromatic (mode, 10), majQ, true);
        if ((curSemi == 9 || curSemi == 5 || curSemi == 0) && ! detail::isDiatonicTriad (mode, 8, false)) // vi / IV / I -> bVI
            add ("Borrowed (bVI)", detail::degreeOrChromatic (mode, 8), majQ, true);
        if (curSemi == 4 && ! detail::isDiatonicTriad (mode, 3, false)) // iii -> bIII
            add ("Borrowed (bIII)", detail::degreeOrChromatic (mode, 3), majQ, true);
        if (curSemi == 2 && ! detail::isDiatonicTriad (mode, 1, false)) // ii -> bII (Neapolitan)
            add ("Borrowed (bII)", detail::degreeOrChromatic (mode, 1), majQ, true);
    }
    else if (minorLike && majQ > 0)
    {
        if (curSemi == 0 && ! detail::isDiatonicTriad (mode, 0, false)) // i -> I (Picardy)
            add ("Borrowed (I)", detail::degreeOrChromatic (mode, 0), majQ, true);
        if (curSemi == 5 && ! detail::isDiatonicTriad (mode, 5, false)) // iv -> IV (Dorian)
            add ("Borrowed (IV)", detail::degreeOrChromatic (mode, 5), majQ, true);
        if (curSemi == 7 && dominantQ > 0 && ! detail::isDiatonicTriad (mode, 7, false)) // v -> V7 (Harmonic minor)
            add ("Borrowed (V7)", detail::degreeOrChromatic (mode, 7), dominantQ, true);
        if (curSemi == 2 && ! detail::isDiatonicTriad (mode, 1, false)) // ii° -> bII (Neapolitan)
            add ("Borrowed (bII)", detail::degreeOrChromatic (mode, 1), majQ, true);
    }

    return out;
}
} // namespace casal::analysis
