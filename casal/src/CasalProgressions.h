#pragma once

// Chord progressions as data (docs/CASAL.md §4 bis, C3, C17): read from the embedded casal/data/progressions.json on the message
// thread (allocates) and validated whole. A progression is the content of the chord lane: a list of cells (scale degree and
// quality) and the steps per chord. The generator copies one into a Snapshot; the engine never sees a progression, only the lane.
#include "CasalMusicData.h"

namespace casal
{
inline constexpr int kMaxSongs = 8, kMaxSongChars = 120;

struct Progression
{
    int length = 0, stepsPerChord = 16;
    int scale = -1; // suggested scale (index into scaleDef), -1 = any
    std::vector<std::string> songs; // well-known songs that use it, as "Title (Artist)": information for the menu
    std::vector<std::string> tags;  // what a browser filters on: "calm", "lift", "open", "closed"...
    std::array<bool, kMaxChords> borrowed {}; // a chord borrowed from another key (a modal mixture): the "Fits the key" filter lets it be
    bool simplified = false;        // the progression is a simplified version of what the songs do (a loop, the first part, triads for sevenths)
    std::array<uint8_t, kMaxChords> degree {}, quality {}; // quality cell: 0 = Auto, n = entry n-1 of the quality table
    std::array<uint8_t, kMaxChords> steps {};              // per chord: 0 = stepsPerChord, else 1-64
};

struct ProgressionTable
{
    DataNames names;
    std::vector<Progression> items; // no fixed size: the audio never reads a progression
    int size() const { return names.size; }
};

// progressions.json: { "schema": 1, "progressions": [ { "id", "name", "scale": a scale name (optional), "stepsPerChord": 1-64 (16),
//                      "songs": ["Title (Artist)", up to 8] (optional), "simplified": bool (false), "tags": [up to 8 words] (optional),
//                      "chords": [ { "degree": 0-11, "quality": "auto" | a quality id, "steps": 1-64 (stepsPerChord), "borrowed": bool } x 1-64 ] } ] }
inline std::optional<ProgressionTable> parseProgressions (const juce::String& text, const QualityTable& qualities, juce::String* error = nullptr)
{
    const auto fail = [&] (const juce::String& why) { if (error != nullptr) *error = why; };
    const auto root = juce::JSON::parse (text); // keep it alive: `list` points into it
    const auto* list = music::listOf (root, "progressions", music::kUnlimited, fail);
    if (list == nullptr)
        return std::nullopt;

    ProgressionTable t;
    for (const auto& v : *list)
    {
        if (! music::header (v, t.names, fail))
            return std::nullopt;
        auto& p = t.items.emplace_back();
        const auto id = juce::String (t.names.id[(size_t) t.names.size]);

        if (v.hasProperty ("stepsPerChord")
            && (! music::wholeNumber (v["stepsPerChord"], p.stepsPerChord) || p.stepsPerChord < 1 || p.stepsPerChord > kMaxStepsPerChord))
            return fail (id + ": stepsPerChord must be a whole number from 1 to " + juce::String (kMaxStepsPerChord)), std::nullopt;

        if (v.hasProperty ("scale"))
        {
            const auto scale = v["scale"].toString();
            for (int m = 0; m < kNumModes; ++m)
                if (scale == scaleDef (m).name)
                    p.scale = m;
            if (p.scale < 0)
                return fail (id + ": unknown scale '" + scale + "'"), std::nullopt;
        }

        if (! music::readTags (v, id, p.tags, fail))
            return std::nullopt;
        if (v.hasProperty ("simplified"))
        {
            if (! v["simplified"].isBool())
                return fail (id + ": simplified must be true or false"), std::nullopt;
            p.simplified = (bool) v["simplified"];
        }
        if (v.hasProperty ("songs"))
        {
            const auto* songs = v["songs"].getArray();
            if (songs == nullptr || songs->size() > kMaxSongs)
                return fail (id + ": songs must be a list of up to " + juce::String (kMaxSongs) + " texts"), std::nullopt;
            for (const auto& song : *songs)
            {
                const auto title = song.toString().trim();
                if (! song.isString() || title.isEmpty() || title.length() > kMaxSongChars)
                    return fail (id + ": every song must be a text of 1 to " + juce::String (kMaxSongChars) + " characters, like \"Title (Artist)\""), std::nullopt;
                p.songs.push_back (title.toStdString());
            }
        }

        const auto* chords = v.getProperty ("chords", {}).getArray();
        if (chords == nullptr || chords->isEmpty() || chords->size() > kMaxChords)
            return fail (id + ": chords must be a list of 1 to " + juce::String (kMaxChords)), std::nullopt;
        p.length = chords->size();
        for (int i = 0; i < chords->size(); ++i)
        {
            const auto& c = (*chords)[i];
            if (! music::isObj (c))
                return fail (id + ": every chord must be an object"), std::nullopt;
            const bool hasDeg = c.hasProperty ("degree"), hasChrom = c.hasProperty ("chromatic");
            if (hasDeg == hasChrom)
                return fail (id + ": every chord needs either a degree (0-" + juce::String (kMaxChordDegree) + ") or chromatic (0-11)"), std::nullopt;
            int degree = 0;
            if (hasDeg)
            {
                if (! music::wholeNumber (c.getProperty ("degree", {}), degree) || degree < 0 || degree > kMaxChordDegree)
                    return fail (id + ": every chord needs a degree from 0 to " + juce::String (kMaxChordDegree)), std::nullopt;
            }
            else
            {
                int semi = 0;
                if (! music::wholeNumber (c.getProperty ("chromatic", {}), semi) || semi < 0 || semi > 11)
                    return fail (id + ": chromatic chord root must be from 0 to 11"), std::nullopt;
                degree = chromaticDegree (semi);
            }
            const auto quality = c.getProperty ("quality", "auto").toString();
            int cell = 0;
            if (quality != "auto")
            {
                const int index = qualities.indexOf (quality.toStdString());
                if (index < 0)
                    return fail (id + ": unknown chord quality '" + quality + "'"), std::nullopt;
                cell = index + 1;
            }
            int steps = 0;
            if (c.hasProperty ("steps") && (! music::wholeNumber (c["steps"], steps) || steps < 1 || steps > kMaxStepsPerChord))
                return fail (id + ": the steps of a chord must be a whole number from 1 to " + juce::String (kMaxStepsPerChord)), std::nullopt;
            if (c.hasProperty ("borrowed"))
            {
                if (! c["borrowed"].isBool())
                    return fail (id + ": borrowed must be true or false"), std::nullopt;
                p.borrowed[(size_t) i] = (bool) c["borrowed"];
            }
            p.steps[(size_t) i] = (uint8_t) steps;
            p.degree[(size_t) i] = (uint8_t) degree;
            p.quality[(size_t) i] = (uint8_t) cell;
        }
        ++t.names.size;
    }
    return t;
}

// Writes the progression into the snapshot's chord lane (cells, their steps and the default steps per chord); scale and the rest stay.
inline void applyProgressionCells (Snapshot& s, const Progression& p)
{
    s.chordLength = p.length;
    s.stepsPerChord = p.stepsPerChord;
    s.chordDegree.fill (0);
    s.chordQuality.fill (0);
    s.chordSteps.fill (0);
    for (int i = 0; i < p.length; ++i)
    {
        s.chordDegree[(size_t) i] = p.degree[(size_t) i];
        s.chordQuality[(size_t) i] = p.quality[(size_t) i];
        s.chordSteps[(size_t) i] = p.steps[(size_t) i];
    }
}

// True when every chord of the progression falls in the scale `mode` (the key of the song, rooted at 0): a chord whose root is a degree of
// the scale and whose quality has only notes of the scale. An Auto chord is the diatonic triad, so it always fits. A chord marked
// `borrowed` is let through (a modal mixture is on purpose). The "Fits the key" filter of the browser.
inline bool progressionFitsKey (const Progression& p, const QualityTable& qualities, int mode)
{
    const auto& scale = scaleDef (mode);
    bool inKey[12] = {};
    for (int i = 0; i < scale.size; ++i)
        inKey[scale.semis[i]] = true;
    for (int c = 0; c < p.length; ++c)
    {
        if (p.borrowed[(size_t) c] || p.quality[(size_t) c] == 0)
            continue;
        const int quality = p.quality[(size_t) c] - 1;
        if (quality >= qualities.size)
            return false;
        const int root = degreeToSemitones (mode, p.degree[(size_t) c]);
        const auto& q = qualities.items[(size_t) quality];
        for (int n = 0; n < q.count; ++n)
            if (! inKey[(root + q.intervals[(size_t) n]) % 12])
                return false;
    }
    return true;
}

// "cinema-epic" -> "Cinema / epic": a category folder name as the menu shows it.
inline juce::String categoryLabel (const std::string& category)
{
    auto text = juce::String (category).replace ("-", " / ");
    return text.substring (0, 1).toUpperCase() + text.substring (1);
}

// The line a progression has in the Progression menu: "Name (simplified) [Suggested scale] — Title (Artist), Title (Artist)".
// The scale is only shown: choosing the progression never changes the pattern's scale.
inline juce::String progressionLabel (const ProgressionTable& table, int index)
{
    const auto& p = table.items[(size_t) index];
    auto label = juce::String::fromUTF8 (table.names.name[(size_t) index].c_str());
    if (p.simplified)
        label += " (simplified)";
    if (p.scale >= 0)
        label += " [" + juce::String (scaleDef (p.scale).name) + "]";
    for (size_t i = 0; i < p.songs.size(); ++i)
        label += juce::String (i == 0 ? juce::String::fromUTF8 (" \xe2\x80\x94 ") : ", ") + juce::String::fromUTF8 (p.songs[i].c_str());
    return label;
}

// The factory progressions, parsed once (message thread; allocates). Empty if the file were invalid.
inline const ProgressionTable& factoryProgressions()
{
    static const ProgressionTable table = []
    {
        auto parsed = parseProgressions (music::embeddedText ("progressions"), factoryQualities());
        return parsed.value_or (ProgressionTable {});
    }();
    return table;
}
} // namespace casal
