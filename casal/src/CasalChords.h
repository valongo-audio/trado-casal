#pragma once
#include "CasalSpelling.h"

// Chord qualities as data (docs/CASAL.md §4 bis, C3): the engine knows no chord names, only intervals in a fixed table.
// The table is read from the embedded casal/data/chords.json on the message thread (allocates) and validated whole;
// afterwards it is immutable and the audio thread only reads plain numbers. No JUCE types in the table itself.
#include "CasalHarmony.h" // ChordShapes (the numbers the audio thread reads)
#include "CasalPattern.h" // kMaxQualities, kMaxChordNotes

#include "CasalDataFiles.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>

namespace casal
{
struct Quality
{
    std::string id, name, suffix;
    int count = 0;
    std::array<int8_t, kMaxChordNotes> intervals {}; // semitones above the root, ascending, first is 0
};

struct QualityTable
{
    int size = 0;
    std::array<Quality, kMaxQualities> items {};

    // The plain numbers for the audio thread.
    ChordShapes shapes() const
    {
        ChordShapes out;
        out.size = size;
        for (int i = 0; i < size; ++i)
        {
            out.count[(size_t) i] = items[(size_t) i].count;
            out.intervals[(size_t) i] = items[(size_t) i].intervals;
        }
        return out;
    }

    int indexOf (const std::string& id) const
    {
        for (int i = 0; i < size; ++i)
            if (items[(size_t) i].id == id)
                return i;
        return -1;
    }
};

// Parses and validates a chords.json text. On failure returns nullopt and, when `error` is given, says why.
inline std::optional<QualityTable> parseQualities (const juce::String& text, juce::String* error = nullptr)
{
    const auto fail = [&] (const juce::String& why) -> std::optional<QualityTable>
    {
        if (error != nullptr)
            *error = why;
        return std::nullopt;
    };

    const auto root = juce::JSON::parse (text);
    if (! root.isObject() || (int) root.getProperty ("schema", 0) != 1)
        return fail ("schema must be 1");
    const auto* list = root.getProperty ("qualities", {}).getArray();
    if (list == nullptr || list->isEmpty() || list->size() > kMaxQualities)
        return fail ("qualities must be a list of 1 to " + juce::String (kMaxQualities));

    QualityTable t;
    for (const auto& q : *list)
    {
        const auto id = q.getProperty ("id", {}).toString();
        if (! q.isObject() || id.isEmpty() || t.indexOf (id.toStdString()) >= 0)
            return fail ("missing or repeated id '" + id + "'");
        const auto* iv = q.getProperty ("intervals", {}).getArray();
        if (iv == nullptr || iv->size() < 2 || iv->size() > kMaxChordNotes)
            return fail (id + ": intervals must have 2 to " + juce::String (kMaxChordNotes) + " notes");

        auto& out = t.items[(size_t) t.size];
        out.id = id.toStdString();
        out.name = q.getProperty ("name", id).toString().toStdString();
        out.suffix = q.getProperty ("suffix", "").toString().toStdString();
        out.count = iv->size();
        int previous = -1;
        for (int i = 0; i < iv->size(); ++i)
        {
            const auto& v = (*iv)[i];
            if (! (v.isInt() || v.isInt64()))
                return fail (id + ": intervals must be integers");
            const int n = (int) v;
            if ((i == 0 && n != 0) || n <= previous || n > 36)
                return fail (id + ": intervals must start at 0, ascend and stay within 36 semitones");
            out.intervals[(size_t) i] = (int8_t) n;
            previous = n;
        }
        ++t.size;
    }
    return t;
}

// The factory table, parsed once from the embedded casal/data/qualities/** (message thread; allocates). Empty if the file were invalid:
// then every chord is the diatonic one.
inline const QualityTable& factoryQualities()
{
    static const QualityTable table = []
    {
        if (auto t = parseQualities (datafiles::factoryTableText ("qualities")))
            return *t;
        return QualityTable {};
    }();
    return table;
}

// Display names of a chord cell, for the UI (message thread). `roman` is the degree as a numeral counted from the major scale (bIII, bVI and
// bVII in minor, as the progressions write them), lower case when the third is minor; `name` is the chord as played: root, "m" for a minor third, then the quality suffix (C, Dm, G7, Bdim ...).
struct ChordLabel
{
    std::string roman, name;
};

inline ChordLabel chordLabel (const QualityTable& table, int rootNote, int mode, int degree, int quality, int harmonize, int shape, bool flats = false)
{
    static const char* const kRoman[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
    static constexpr int kMajor[7] = { 0, 2, 4, 5, 7, 9, 11 };
    static const char* const kChromaticRoman[12] = { "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII" };

    const auto shapes = table.shapes();
    const auto c = resolveChord (shapes, rootNote, mode, degree, quality, harmonize, shape);

    int entry = quality - 1;
    if (entry < 0 && harmonize == FixedShape)
        entry = shape;
    std::string suffix;
    if (entry >= 0 && entry < table.size)
        suffix = table.items[(size_t) entry].suffix;
    else if (c.offset[2] == 6)
        suffix = "\xC2\xB0"; // degree sign: diminished triad
    else if (c.offset[2] == 8)
        suffix = "+";

    const bool minorThird = c.count > 1 && c.offset[1] == 3;
    std::string roman;
    bool useFlats = flats;
    if (isChromaticDegree (degree))
    {
        const int semi = chromaticSemitones (degree);
        roman = kChromaticRoman[std::clamp (semi, 0, 11)];
        // Flat-side modal interchange roots (bII, bIII, bVI, bVII) spell cleanly as flats even in sharp/neutral keys (Bb instead of A# in C major).
        // #IV is written with a sharp in every key (F#, not Gb, in C minor).
        useFlats = semi != 6 && (flats || semi == 1 || semi == 3 || semi == 8 || semi == 10);
    }
    else if (const auto& sc = scaleDef (mode); sc.size == 7)
    {
        const int d = std::clamp (degree, 0, kMaxChordDegree) % 7, away = sc.semis[d] - kMajor[d];
        roman = std::string (away < 0 ? "b" : away > 0 ? "#" : "") + kRoman[d];
    }
    else
    {
        roman = kChromaticRoman[((degreeToSemitones (mode, degree) % 12) + 12) % 12]; // no seven degrees to count: the distance to the tonic
    }
    if (minorThird)
        for (auto& ch : roman)
            if (ch != 'b' && ch != '#')
                ch = (char) std::tolower ((unsigned char) ch);

    const bool symbolic = suffix.rfind ("\xC2\xB0", 0) == 0 || suffix.rfind ("\xC3\xB8", 0) == 0; // ° or ø already say "minor"
    ChordLabel out;
    out.roman = roman + suffix;
    out.name = std::string (pitchClassName (c.root, useFlats)) + (minorThird && ! symbolic ? "m" : "") + suffix;
    return out;
}
} // namespace casal
