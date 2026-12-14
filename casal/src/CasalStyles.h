#pragma once

// Styles as data (docs/CASAL.md §4 bis, C3, C18, C35, C57): a style is what plays a part: one pattern, or several variants of it (the seed
// chooses one), plus, optionally, the voice settings (voicing, strum, passing chord). X and Y scale the pattern with its step weights
// (CasalGenerator.h). Since C57 there is no separate table of figures: the patterns are written inside the style.
// A style says nothing about the key or the harmony. Read from the embedded casal/data/styles/** on the message thread (allocates); every
// id is resolved to a table index while parsing, so a style that names something unknown is rejected whole.
#include "CasalBlockSig.h"
#include "CasalFigures.h"
#include "CasalProgressions.h"

namespace casal
{
inline constexpr int kMaxStyleFigures = 16;

struct Style
{
    std::vector<std::string> tags;                   // what a browser filters on
    int rate = -1;                                   // -1 = leave the pattern's
    int energy = 0;                                  // 1 calm to 5 intense, 0 = not said: a facet of the browser
    std::string description;                         // one or two lines for the detail of the browser
    int kind = -1;                                   // what it plays (kFigureKinds); -1 = untagged. For the finder and the LLM, not the engine
    std::vector<Figure> variants;                    // the patterns, 1 to kMaxStyleFigures; the seed chooses one
    int numFigures() const { return (int) variants.size(); }
    int voicing = -1, strum = -1, passing = -1;      // table indices, -1 = leave the pattern's (strum and passing: -1 would be none)
    int voiceLeading = -1;                           // -1 = leave, 0 or 1
    int passingFrom = 50;                            // the passing chord is on from this tension (Y) up
    int probLo = 0, probHi = 100;                    // percent of the figure's Prob A/B at Y = 0 and Y = 100

    // What the part takes when the style is CHOSEN (C86; never when Reroll or the pad regenerate it, never when a song is loaded): -1 = leave as it is.
    struct Suggested
    {
        int swing = -1, humanizeVelocity = -1, humanizeTime = -1;
        int registerLow = -1, registerHigh = -1;
        int harmony = -1, shape = -1;                // harmony: 0 = In key (Diatonic), 1 = Same shape (FixedShape, with the quality `shape`)
        bool any() const { return swing >= 0 || humanizeVelocity >= 0 || humanizeTime >= 0 || registerLow >= 0 || harmony >= 0; }
    } suggested;
};

struct StyleTable
{
    DataNames names;
    std::vector<Style> items; // no fixed size
    int size() const { return names.size; }
};

// The tables a style refers to by id.
struct StyleSources
{
    const ProgressionTable& progressions;
    const MusicData& music;
    const QualityTable& qualities = factoryQualities();
};

// The part takes what the style suggests: swing, humanize, register and the chord mode. Only what the style says; the voicing stays (a register moves the band).
inline void applySuggested (Snapshot& s, const Style& st)
{
    const auto& g = st.suggested;
    if (g.swing >= 0)
        s.swing = g.swing;
    if (g.humanizeVelocity >= 0)
        s.humanizeVelocity = g.humanizeVelocity;
    if (g.humanizeTime >= 0)
        s.humanizeTime = g.humanizeTime;
    if (g.registerLow >= 0)
        s.registerLow = g.registerLow, s.registerHigh = g.registerHigh;
    if (g.harmony == 0)
        s.harmonize = Diatonic;
    else if (g.harmony == 1)
        s.harmonize = FixedShape, s.shape = g.shape;
}

// styles.json: { "schema": 1, "styles": [ { "id", "name", "rate": "1/16" (optional), "kind": "chords"|"arpeggio"|"bass"|"melody"|"pad" (optional),
//   "energy": 1-5 and "description": text up to 300 characters (optional, for the browser), "tags": [...] (optional), the pattern: either "lanes" (and optionally "voice", "pitchA", "pitchB", see CasalFigures.h) for one pattern or
//   "variants": [ patterns, 1-16 ] for several (the seed chooses one),
//   "voicing", "strum", "passing": blocks written inside, as objects with their name and content, or "none" (optional; never an id, C87), "voiceLeading": bool (optional), "passingFrom": 0-100 (50),
//   "probB": [lo, hi] percent (0, 100) } ] }
// `progressions`, `scale` and `figures` (the old ids of a separate table, C57) are rejected: a style no longer says anything about harmony or key.
inline std::optional<StyleTable> parseStyles (const juce::String& text, const StyleSources& src, juce::String* error = nullptr)
{
    const auto fail = [&] (const juce::String& why) { if (error != nullptr) *error = why; };
    const auto root = juce::JSON::parse (text); // keep it alive: `list` points into it
    const auto* list = music::listOf (root, "styles", music::kUnlimited, fail);
    if (list == nullptr)
        return std::nullopt;

    StyleTable t;
    for (const auto& v : *list)
    {
        if (! music::header (v, t.names, fail))
            return std::nullopt;
        auto& s = t.items.emplace_back();
        const auto id = juce::String (t.names.id[(size_t) t.names.size]);

        if (v.hasProperty ("rate"))
        {
            const auto rate = v["rate"].toString();
            for (int r = 0; r < kNumRates; ++r)
                if (rate == preset::kRates[r])
                    s.rate = r;
            if (s.rate < 0)
                return fail (id + ": unknown rate '" + rate + "'"), std::nullopt;
        }
        if (! music::readTags (v, id, s.tags, fail))
            return std::nullopt;
        if (v.hasProperty ("kind"))
        {
            const auto kind = v["kind"].toString();
            for (int k = 0; k < kNumFigureKinds; ++k)
                if (kind == kFigureKinds[k])
                    s.kind = k;
            if (s.kind < 0)
                return fail (id + ": kind must be one of the documented names"), std::nullopt;
        }
        if (v.hasProperty ("energy") && (! music::wholeNumber (v["energy"], s.energy) || s.energy < 1 || s.energy > 5))
            return fail (id + ": energy must be a whole number from 1 to 5"), std::nullopt;
        if (v.hasProperty ("description"))
        {
            if (! v["description"].isString() || v["description"].toString().length() > 300)
                return fail (id + ": description must be text of up to 300 characters"), std::nullopt;
            s.description = v["description"].toString().toStdString();
        }
        for (const char* gone : { "progressions", "scale", "figures" })
            if (v.hasProperty (gone))
                return fail (id + ": '" + gone + "' is no longer part of a style (the key and the harmony are the user's)"), std::nullopt;

        // The patterns: "variants" (a list) or the style's own "lanes" as the only one.
        if (v.hasProperty ("variants") == v.hasProperty ("lanes"))
            return fail (id + ": a style has either \"lanes\" (one pattern) or \"variants\" (a list of patterns)"), std::nullopt;
        if (v.hasProperty ("variants"))
        {
            const auto* list = v["variants"].getArray();
            if (list == nullptr || list->isEmpty() || list->size() > kMaxStyleFigures)
                return fail (id + ": variants must be a list of 1 to " + juce::String (kMaxStyleFigures) + " patterns"), std::nullopt;
            for (const auto& variant : *list)
                if (! readFigure (variant, id + " variant " + juce::String ((int) s.variants.size() + 1), s.variants.emplace_back(), fail))
                    return std::nullopt;
        }
        else if (! readFigure (v, id, s.variants.emplace_back(), fail))
            return std::nullopt;

        const auto lookup = [&] (const char* key, const DataNames& names, int& out) -> bool
        {
            if (! v.hasProperty (key))
                return true;
            out = names.indexOf (v[juce::Identifier (key)].toString().toStdString());
            return out >= 0 || (fail (id + ": unknown " + key + " '" + v[juce::Identifier (key)].toString() + "'"), false);
        };
        if (! lookup ("voicing", src.music.voicings, s.voicing) || ! lookup ("strum", src.music.strums, s.strum)
            || ! lookup ("passing", src.music.passing, s.passing))
            return std::nullopt;
        if (v.hasProperty ("voiceLeading"))
            s.voiceLeading = (bool) v["voiceLeading"] ? 1 : 0;

        if (v.hasProperty ("passingFrom")
            && (! music::wholeNumber (v["passingFrom"], s.passingFrom) || s.passingFrom < 0 || s.passingFrom > 100))
            return fail (id + ": passingFrom must be a whole number from 0 to 100"), std::nullopt;
        if (v.hasProperty ("suggested"))
        {
            const auto sg = v["suggested"];
            if (! music::isObj (sg))
                return fail (id + ": suggested must be an object"), std::nullopt;
            for (const auto& p : sg.getDynamicObject()->getProperties())
            {
                const auto k = p.name.toString();
                if (k != "swing" && k != "humanize_velocity" && k != "humanize_timing_ms" && k != "register" && k != "harmony")
                    return fail (id + ": suggested has an unknown key '" + k + "'"), std::nullopt;
            }
            const auto number = [&] (const char* key, int lo, int hi, int& out) -> bool
            {
                if (! sg.hasProperty (key))
                    return true;
                return (music::wholeNumber (sg[juce::Identifier (key)], out) && out >= lo && out <= hi)
                       || (fail (id + ": suggested " + key + " must be a whole number from " + juce::String (lo) + " to " + juce::String (hi)), false);
            };
            if (! number ("swing", 50, 75, s.suggested.swing) || ! number ("humanize_velocity", 0, kMaxHumanizeVelocity, s.suggested.humanizeVelocity)
                || ! number ("humanize_timing_ms", 0, kMaxHumanizeTime, s.suggested.humanizeTime))
                return std::nullopt;
            if (sg.hasProperty ("register"))
            {
                const auto* a = sg["register"].getArray();
                if (a == nullptr || a->size() != 2 || ! music::wholeNumber ((*a)[0], s.suggested.registerLow) || ! music::wholeNumber ((*a)[1], s.suggested.registerHigh)
                    || s.suggested.registerLow < 0 || s.suggested.registerLow > 126 || s.suggested.registerHigh <= s.suggested.registerLow || s.suggested.registerHigh > 127)
                    return fail (id + ": suggested register must be [low, high] in MIDI notes, low 0 to 126 and high above it up to 127"), std::nullopt;
            }
            if (sg.hasProperty ("harmony"))
            {
                const auto h = sg["harmony"];
                if (h.isString() && h.toString() == "in key")
                    s.suggested.harmony = 0;
                else if (music::isObj (h) && h.getDynamicObject()->getProperties().size() == 1 && h.hasProperty ("sameShape"))
                {
                    s.suggested.shape = src.qualities.indexOf (h["sameShape"].toString().toStdString());
                    if (s.suggested.shape < 0)
                        return fail (id + ": suggested harmony names an unknown chord quality '" + h["sameShape"].toString() + "'"), std::nullopt;
                    s.suggested.harmony = 1;
                }
                else
                    return fail (id + ": suggested harmony must be \"in key\" or { \"sameShape\": a chord quality }"), std::nullopt;
            }
        }
        if (v.hasProperty ("probB"))
        {
            const auto* a = v["probB"].getArray();
            if (a == nullptr || a->size() != 2 || ! music::wholeNumber ((*a)[0], s.probLo) || ! music::wholeNumber ((*a)[1], s.probHi)
                || s.probLo < 0 || s.probHi > 100 || s.probLo > s.probHi)
                return fail (id + ": probB must be [low, high] inside 0 to 100"), std::nullopt;
        }
        ++t.names.size;
    }
    return t;
}

// The factory styles, parsed once (message thread; allocates). Empty if the file were invalid.
inline const StyleTable& factoryStyles()
{
    static const StyleTable table = []
    {
        const StyleSources src { factoryProgressions(), factoryMusic(), factoryQualities() };
        juce::String why; // the data files write a style's voicing, strum and passing chord inside: each becomes the id of the factory entry that says the same
        const auto text = blocks::withIds (music::embeddedText ("styles"), factoryMusic(), factoryQualities(), why);
        return text.isEmpty() ? StyleTable {} : parseStyles (text, src).value_or (StyleTable {});
    }();
    return table;
}

// The factory tables a style refers to.
inline const StyleSources& factorySources()
{
    static const StyleSources sources { factoryProgressions(), factoryMusic(), factoryQualities() };
    return sources;
}
} // namespace casal
