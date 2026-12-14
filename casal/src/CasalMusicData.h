#pragma once

// Casal's musical data beyond chord qualities (docs/CASAL.md §4 bis, C3): voicings, strums and passing chords, read from the
// embedded casal/data/voicings.json, strums.json and passing.json on the message thread (allocates) and validated whole.
// Afterwards the audio thread only reads plain numbers, copied into ChordShapes. The engine knows no names: a voicing is a list of
// chord note indices, a strum a table of delays and velocity deltas, a passing chord a rule relative to the next chord.
#include "CasalChords.h"

#include <vector>

namespace casal
{
// Names of a table for the UI and the preset file (message thread only).
struct DataNames
{
    int size = 0;
    std::vector<std::string> id, name, category; // the entries of the table, in index order (a table has no fixed size here)

    int indexOf (const std::string& wanted) const
    {
        for (int i = 0; i < size; ++i)
            if (id[(size_t) i] == wanted)
                return i;
        return -1;
    }
};

struct MusicData
{
    DataNames voicings, strums, passing;
    VoicingShapes voicingShapes;
    StrumShapes strumShapes;
    PassingShapes passingShapes;
};

namespace music
{
inline constexpr int kUnlimited = 1 << 20; // tables the audio never reads have no cap

inline bool isObj (const juce::var& v) { return v.getDynamicObject() != nullptr; } // var::isObject() is also true for arrays

inline bool wholeNumber (const juce::var& v, int& out)
{
    if (! (v.isInt() || v.isInt64()))
        return false;
    out = (int) (juce::int64) v;
    return (juce::int64) v == (juce::int64) out;
}

// Reads the list under `key` and checks the root. `fail` is called with the reason.
template <typename Fail>
const juce::Array<juce::var>* listOf (const juce::var& root, const char* key, int maxSize, Fail&& fail)
{
    if (! isObj (root) || (int) root.getProperty ("schema", 0) != 1)
    {
        fail ("schema must be 1");
        return nullptr;
    }
    const auto* list = root.getProperty (key, {}).getArray();
    if (list == nullptr || list->isEmpty() || list->size() > maxSize)
    {
        fail (juce::String (key) + " must be a list of 1 to " + juce::String (maxSize));
        return nullptr;
    }
    return list;
}

inline constexpr int kMaxTags = 8, kMaxTagChars = 24;

// The optional "tags" of an entry: up to 8 short words of lowercase letters, digits and hyphens (what a browser filters on).
template <typename Fail>
bool readTags (const juce::var& v, const juce::String& id, std::vector<std::string>& out, Fail&& fail)
{
    if (! v.hasProperty ("tags"))
        return true;
    const auto* tags = v["tags"].getArray();
    if (tags == nullptr || tags->size() > kMaxTags)
    {
        fail (id + ": tags must be a list of up to " + juce::String (kMaxTags) + " words");
        return false;
    }
    for (const auto& t : *tags)
    {
        const auto word = t.toString();
        if (! t.isString() || word.isEmpty() || word.length() > kMaxTagChars || ! word.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789-"))
        {
            fail (id + ": every tag must be 1 to " + juce::String (kMaxTagChars) + " characters of lowercase letters, digits and hyphens");
            return false;
        }
        out.push_back (word.toStdString());
    }
    return true;
}

// id (non-empty, not repeated) and name of one entry.
template <typename Fail>
bool header (const juce::var& v, DataNames& names, Fail&& fail)
{
    const auto id = v.getProperty ("id", {}).toString();
    if (! isObj (v) || id.isEmpty() || names.indexOf (id.toStdString()) >= 0)
    {
        fail ("missing or repeated id '" + id + "'");
        return false;
    }
    names.id.push_back (id.toStdString());
    names.name.push_back (v.getProperty ("name", id).toString().toStdString());
    names.category.push_back (v.getProperty ("category", "other").toString().toStdString());
    return true;
}
} // namespace music

// voicings.json: { "schema": 1, "voicings": [ { "id", "name", "indices": [chord note indices, 1 to 8, distinct, -12 to 24] } ] }
inline std::optional<MusicData> parseVoicings (const juce::String& text, juce::String* error = nullptr)
{
    const auto fail = [&] (const juce::String& why) { if (error != nullptr) *error = why; };
    const auto root = juce::JSON::parse (text); // keep it alive: `list` points into it
    const auto* list = music::listOf (root, "voicings", kMaxVoicings, fail);
    if (list == nullptr)
        return std::nullopt;

    MusicData d;
    for (const auto& v : *list)
    {
        if (! music::header (v, d.voicings, fail))
            return std::nullopt;
        const auto id = juce::String (d.voicings.id[(size_t) d.voicings.size]);
        const auto* idx = v.getProperty ("indices", {}).getArray();
        if (idx == nullptr || idx->isEmpty() || idx->size() > kMaxVoices)
            return fail (id + ": indices must be a list of 1 to " + juce::String (kMaxVoices) + " notes"), std::nullopt;
        for (int i = 0; i < idx->size(); ++i)
        {
            int n = 0;
            if (! music::wholeNumber ((*idx)[i], n) || n < -12 || n > 24)
                return fail (id + ": indices must be whole numbers from -12 to 24"), std::nullopt;
            for (int j = 0; j < i; ++j)
                if (d.voicingShapes.index[(size_t) d.voicings.size][(size_t) j] == n)
                    return fail (id + ": indices must not repeat"), std::nullopt;
            d.voicingShapes.index[(size_t) d.voicings.size][(size_t) i] = (int8_t) n;
        }
        d.voicingShapes.count[(size_t) d.voicings.size] = idx->size();
        ++d.voicings.size;
    }
    d.voicingShapes.size = d.voicings.size;
    return d;
}

// strums.json: { "schema": 1, "strums": [ { "id", "name", "order": "up"|"down"|"alternate"|"random",
//                "offsetsMs": [8 delays 0-250], "velocity": [8 deltas -64..64] } ] }  (lists may be shorter: the rest is 0)
inline std::optional<MusicData> parseStrums (const juce::String& text, juce::String* error = nullptr)
{
    const auto fail = [&] (const juce::String& why) { if (error != nullptr) *error = why; };
    const auto root = juce::JSON::parse (text); // keep it alive: `list` points into it
    const auto* list = music::listOf (root, "strums", kMaxStrums, fail);
    if (list == nullptr)
        return std::nullopt;

    MusicData d;
    for (const auto& v : *list)
    {
        if (! music::header (v, d.strums, fail))
            return std::nullopt;
        const int at = d.strums.size;
        const auto id = juce::String (d.strums.id[(size_t) at]);
        const auto order = v.getProperty ("order", {}).toString();
        const char* const orders[kNumStrumOrders] = { "up", "down", "alternate", "random" };
        int found = -1;
        for (int o = 0; o < kNumStrumOrders; ++o)
            if (order == orders[o])
                found = o;
        if (found < 0)
            return fail (id + ": order must be up, down, alternate or random"), std::nullopt;
        d.strumShapes.order[(size_t) at] = found;

        const auto fill = [&] (const char* key, int lo, int hi, auto&& store) -> bool
        {
            const auto* a = v.getProperty (key, {}).getArray();
            if (a == nullptr || a->size() > kMaxVoices)
                return fail (id + ": " + key + " must be a list of up to " + juce::String (kMaxVoices) + " numbers"), false;
            for (int i = 0; i < a->size(); ++i)
            {
                int n = 0;
                if (! music::wholeNumber ((*a)[i], n) || n < lo || n > hi)
                    return fail (id + ": " + key + " must be whole numbers from " + juce::String (lo) + " to " + juce::String (hi)), false;
                store (i, n);
            }
            return true;
        };
        if (! fill ("offsetsMs", 0, kMaxStrumMs, [&] (int i, int n) { d.strumShapes.offsetMs[(size_t) at][(size_t) i] = (int16_t) n; })
            || ! fill ("velocity", -64, 64, [&] (int i, int n) { d.strumShapes.velocity[(size_t) at][(size_t) i] = (int8_t) n; }))
            return std::nullopt;
        ++d.strums.size;
    }
    d.strumShapes.size = d.strums.size;
    return d;
}

// passing.json: { "schema": 1, "passing": [ { "id", "name", "steps": 1-8, "degrees": n | "semitones": n,
//                 "quality": "auto" | "same" | a chords.json id, "chance": 1-100 } ] }
inline std::optional<MusicData> parsePassing (const juce::String& text, const QualityTable& qualities, juce::String* error = nullptr)
{
    const auto fail = [&] (const juce::String& why) { if (error != nullptr) *error = why; };
    const auto root = juce::JSON::parse (text); // keep it alive: `list` points into it
    const auto* list = music::listOf (root, "passing", kMaxPassing, fail);
    if (list == nullptr)
        return std::nullopt;

    MusicData d;
    for (const auto& v : *list)
    {
        if (! music::header (v, d.passing, fail))
            return std::nullopt;
        const int at = d.passing.size;
        const auto id = juce::String (d.passing.id[(size_t) at]);

        int steps = 1, chance = 100, amount = 0;
        if ((v.hasProperty ("steps") && (! music::wholeNumber (v["steps"], steps) || steps < 1 || steps > kMaxPassingSteps))
            || (v.hasProperty ("chance") && (! music::wholeNumber (v["chance"], chance) || chance < 1 || chance > 100)))
            return fail (id + ": steps must be 1 to " + juce::String (kMaxPassingSteps) + " and chance 1 to 100"), std::nullopt;

        const bool degrees = v.hasProperty ("degrees"), semitones = v.hasProperty ("semitones");
        if (degrees == semitones)
            return fail (id + ": give exactly one of degrees and semitones"), std::nullopt;
        if (! music::wholeNumber (v[degrees ? "degrees" : "semitones"], amount) || amount < -12 || amount > 12)
            return fail (id + ": the shift must be a whole number from -12 to 12"), std::nullopt;

        const auto quality = v.getProperty ("quality", "auto").toString();
        int cell = 0;
        if (quality == "same")
            cell = -1;
        else if (quality != "auto")
        {
            const int index = qualities.indexOf (quality.toStdString());
            if (index < 0)
                return fail (id + ": unknown chord quality '" + quality + "'"), std::nullopt;
            cell = index + 1;
        }
        d.passingShapes.steps[(size_t) at] = steps;
        d.passingShapes.mode[(size_t) at] = degrees ? PassDegrees : PassSemitones;
        d.passingShapes.amount[(size_t) at] = amount;
        d.passingShapes.quality[(size_t) at] = cell;
        d.passingShapes.chance[(size_t) at] = chance;
        ++d.passing.size;
    }
    d.passingShapes.size = d.passing.size;
    return d;
}

namespace music
{
/** The factory table `table` ("voicings", "progressions"...) as the text of a whole table file, assembled from its embedded files. */
inline juce::String embeddedText (const char* table) { return datafiles::factoryTableText (table); }
} // namespace music

// The factory data: the three tables merged, parsed once (message thread; allocates). A table that fails to parse stays empty
// (no voicing, no strum, no passing chord): Casal still works, in mono or with the plain triad.
inline const MusicData& factoryMusic()
{
    static const MusicData data = []
    {
        MusicData d;
        if (auto v = parseVoicings (music::embeddedText ("voicings"))) { d.voicings = v->voicings; d.voicingShapes = v->voicingShapes; }
        if (auto s = parseStrums (music::embeddedText ("strums")))     { d.strums = s->strums;     d.strumShapes = s->strumShapes; }
        if (auto p = parsePassing (music::embeddedText ("passing"), factoryQualities())) { d.passing = p->passing; d.passingShapes = p->passingShapes; }
        return d;
    }();
    return data;
}

// The numbers the audio thread reads: qualities, voicings, strums and passing chords (built once, message thread).
inline const ChordShapes& factoryShapes()
{
    static const ChordShapes shapes = []
    {
        auto s = factoryQualities().shapes();
        const auto& m = factoryMusic();
        s.voicings = m.voicingShapes;
        s.strums = m.strumShapes;
        s.passing = m.passingShapes;
        return s;
    }();
    return shapes;
}
} // namespace casal
