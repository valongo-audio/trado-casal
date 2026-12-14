#pragma once

// Casal song file (docs/CASAL.md §5; called "preset" in the code, C38): the 32 patterns (the parts) as readable JSON, for sharing
// between projects and for a language model to write. Message thread only (allocates). Names instead of numbers where a human or a
// model would write them: root "C#", scale "Natural minor", rate "1/16T", chord quality by its id in chords.json ("m7").
// In the file: the part names (`name`) and the cell locks (`locks` in each lane, C38). Not: recall and transpose-by-MIDI settings (they
// belong to the instance, not to the music).
// Reading is strict about values (any bad value rejects the whole file, nothing is applied) and lenient about what is missing
// (a missing key keeps the default of an empty pattern; fewer than 12 patterns leave the rest empty).
#include "CasalBlocks.h"
#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalNames.h"

#include <juce_core/juce_core.h>

#include <optional>

namespace casal
{
inline constexpr const char* kPresetFormat = "casal-song";
inline constexpr int kPresetVersion = 1; // clean v1 baseline (voicings by id, blocks written inside, chromatic chords, no channel)
inline constexpr const char* kPresetExtension = ".casalsong";

inline bool hasSongFileHeader (const juce::var& root)
{
    const auto format = root["format"];
    const auto version = root["version"];
    return format.isString() && format.toString() == kPresetFormat
        && (version.isInt() || version.isInt64() || version.isDouble()) && (double) version == kPresetVersion;
}

// What a drop on the window takes: the extension, in any case. "Load file..." also offers.json.
inline bool isSongFile (const juce::File& file) { return file.hasFileExtension (kPresetExtension); }

namespace preset
{
inline juce::String qualityId (const QualityTable& table, int cell) // cell: 0 = Auto, n = table entry n-1
{
    return cell >= 1 && cell <= table.size ? juce::String (table.items[(size_t) (cell - 1)].id) : juce::String ("auto");
}

// A table entry as the name a preset uses: its id, or "none" for 0 (strum and passing; a voicing is always set).
inline juce::String tableId (const DataNames& names, int index)
{
    return index >= 0 && index < names.size ? juce::String (names.id[(size_t) index]) : juce::String();
}

inline juce::var patternToVar (const Snapshot& s, const QualityTable& table, const MusicData& music, const std::string& name = {}, const Recipe& recipe = {})
{
    auto* o = new juce::DynamicObject();
    if (! name.empty())
        o->setProperty ("name", juce::String::fromUTF8 (name.c_str()));
    if (recipe.has()) // the recipe and the lanes it wrote both go to the file; on reading the lanes win
    {
        auto* r = new juce::DynamicObject();
        r->setProperty ("style", juce::String::fromUTF8 (recipe.style.c_str()));
        r->setProperty ("seed", (juce::int64) recipe.seed);
        r->setProperty ("x", recipe.x);
        r->setProperty ("y", recipe.y);
        o->setProperty ("recipe", juce::var (r));
    }
    o->setProperty ("root", kRoots[s.root]);
    o->setProperty ("scale", scaleDef (s.mode).name);
    o->setProperty ("rate", kRates[s.rate]);
    o->setProperty ("swing", s.swing);
    o->setProperty ("humanizeTime", s.humanizeTime);
    o->setProperty ("humanizeVelocity", s.humanizeVelocity);
    o->setProperty ("velocity", s.velocity);
    o->setProperty ("seed", (juce::int64) s.seed);
    o->setProperty ("pitchA", kPitchModes[s.pitchMode[0]]);
    o->setProperty ("pitchB", kPitchModes[s.pitchMode[1]]);

    auto* voice = new juce::DynamicObject();
    voice->setProperty ("mode", kVoices[s.voiceMode]);
    voice->setProperty ("voicing", tableId (music.voicings, s.voicing));
    voice->setProperty ("registerLow", s.registerLow);
    voice->setProperty ("registerHigh", s.registerHigh);
    voice->setProperty ("voiceLeading", s.voiceLeading);
    voice->setProperty ("strum", s.strum == 0 ? juce::String ("none") : tableId (music.strums, s.strum - 1));
    voice->setProperty ("passing", s.passing == 0 ? juce::String ("none") : tableId (music.passing, s.passing - 1));
    o->setProperty ("voice", juce::var (voice));

    auto* chord = new juce::DynamicObject();
    chord->setProperty ("harmonize", kHarmonize[s.harmonize]);
    chord->setProperty ("shape", s.shape < table.size ? juce::String (table.items[(size_t) s.shape].id) : juce::String());
    chord->setProperty ("stepsPerChord", s.stepsPerChord);
    juce::Array<juce::var> cells; // a cell lists its own `steps` only when it is not the default
    for (int i = 0; i < s.chordLength; ++i)
    {
        auto* c = new juce::DynamicObject();
        const int deg = (int) s.chordDegree[(size_t) i];
        if (isChromaticDegree (deg))
            c->setProperty ("chromatic", chromaticSemitones (deg));
        else
            c->setProperty ("degree", deg);
        c->setProperty ("quality", qualityId (table, s.chordQuality[(size_t) i]));
        if (s.chordSteps[(size_t) i] > 0)
            c->setProperty ("steps", (int) s.chordSteps[(size_t) i]);
        cells.add (juce::var (c));
    }
    chord->setProperty ("cells", cells);
    o->setProperty ("chord", juce::var (chord));

    auto* lanes = new juce::DynamicObject();
    for (int l = 0; l < kLanes; ++l)
    {
        auto* lane = new juce::DynamicObject();
        lane->setProperty ("length", s.length[(size_t) l]);
        lane->setProperty ("on", s.laneOn[(size_t) l]);
        lane->setProperty ("direction", kDirections[s.direction[(size_t) l]]);
        lane->setProperty ("rotate", s.rotation[(size_t) l]);
        if (canRateLane (l))
            lane->setProperty ("rate", kLaneRates[s.rateShift[(size_t) l] + 2]);
        if (isCcLane (l) && s.ccNumber[(size_t) (l - Cc1)] != kCcOff)
            lane->setProperty ("controller", s.ccNumber[(size_t) (l - Cc1)]); // the CC number this lane sends (left out: Off, it sends nothing)
        juce::Array<juce::var> steps;
        for (int i = 0; i < kMaxSteps; ++i)
            steps.add ((int) s.steps[(size_t) l][(size_t) i]);
        lane->setProperty ("steps", steps);
        if (s.locks[(size_t) l] != 0) // the locked cells, as step indices
        {
            juce::Array<juce::var> locked;
            for (int i = 0; i < kMaxSteps; ++i)
                if (s.locks[(size_t) l] & (1u << i))
                    locked.add (i);
            lane->setProperty ("locks", locked);
        }
        lanes->setProperty (kLaneKeys[l], juce::var (lane));
    }
    o->setProperty ("lanes", juce::var (lanes));
    return juce::var (o);
}

// juce::var::isObject() is also true for arrays; a real JSON object has a DynamicObject.
inline bool isJsonObject (const juce::var& v) { return v.getDynamicObject() != nullptr; }

// The keys each object of a song file may have: the reader rejects any other with its path, and a test keeps this list equal to the
// JSON Schemas of casal/docs/ai-context (the schema and the reader say the same).
namespace keys
{
inline constexpr std::initializer_list<const char*> pattern { "name", "recipe", "root", "scale", "rate", "swing", "humanizeTime", "humanizeVelocity", "velocity",
                                                              "seed", "pitchA", "pitchB", "voice", "chord", "lanes" };
inline constexpr std::initializer_list<const char*> recipe { "style", "seed", "x", "y" };
inline constexpr std::initializer_list<const char*> voice { "mode", "voicing", "registerLow", "registerHigh", "voiceLeading", "strum", "passing" };
inline constexpr std::initializer_list<const char*> chord { "harmonize", "shape", "stepsPerChord", "cells" };
inline constexpr std::initializer_list<const char*> chordCell { "degree", "chromatic", "quality", "steps" };
inline constexpr std::initializer_list<const char*> lane { "length", "on", "direction", "rotate", "rate", "controller", "steps", "locks" };
inline constexpr std::initializer_list<const char*> song { "format", "version", "id", "name", "description", "use", "bpm", "energy", "tags", "key", "active", "qualities",
                                                           "progressions", "styles", "patterns", "tracks", "parts" };
inline constexpr std::initializer_list<const char*> track { "name", "ownHarmony", "active", "settings", "voiceLock", "styles", "patterns" };
inline constexpr std::initializer_list<const char*> voiceLock { "pitchA", "voice" };
inline constexpr std::initializer_list<const char*> settings { "advance", "slide" };
inline constexpr std::initializer_list<const char*> slide { "mode", "bendRange", "portamento" };
inline constexpr std::initializer_list<const char*> part { "name", "key", "chord", "alternatives", "bars" };
inline constexpr std::initializer_list<const char*> songKey { "root", "scale" };
} // namespace keys

struct Reader
{
    const QualityTable& table;
    const MusicData& music;
    juce::String error;
    const StyleTable* styles = nullptr;     // what a "recipe" can name
    const StyleSources* sources = nullptr;

    bool fail (const juce::String& why) { if (error.isEmpty()) error = why; return false; }

    // Every key of `o` must be one of `allowed`: a key the format does not have is an error, with its path, and never silently ignored.
    bool onlyKeys (const juce::var& o, std::initializer_list<const char*> allowed, const juce::String& where)
    {
        if (const auto* object = o.getDynamicObject())
            for (const auto& property : object->getProperties())
            {
                bool known = false;
                for (const char* k : allowed)
                    known = known || property.name.toString() == k;
                if (! known)
                    return fail (where + ": unknown key '" + property.name.toString() + "'");
            }
        return true;
    }

    bool wholeNumber (const juce::var& v, int& out)
    {
        if (v.isInt() || v.isInt64()) { out = (int) (juce::int64) v; return (juce::int64) v == (juce::int64) out; }
        if (v.isDouble() && std::floor ((double) v) == (double) v && std::abs ((double) v) < 1e9) { out = (int) (double) v; return true; }
        return false;
    }

    // Optional integer property in [lo, hi]; absent keeps `out`.
    bool intProp (const juce::var& o, const char* key, int lo, int hi, int& out, const juce::String& where)
    {
        if (! o.hasProperty (key))
            return true;
        int v = 0;
        if (! wholeNumber (o[juce::Identifier (key)], v) || v < lo || v > hi)
            return fail (where + ": '" + key + "' must be a whole number from " + juce::String (lo) + " to " + juce::String (hi));
        out = v;
        return true;
    }

    // Optional property that must be one of `names`; absent keeps `out`.
    bool nameProp (const juce::var& o, const char* key, const char* const* names, int count, int& out, const juce::String& where)
    {
        if (! o.hasProperty (key))
            return true;
        const auto text = o[juce::Identifier (key)].toString();
        for (int i = 0; i < count; ++i)
            if (text == names[i]) { out = i; return true; }
        return fail (where + ": unknown " + key + " '" + text + "'");
    }

    bool quality (const juce::var& v, int& cell, const juce::String& where)
    {
        const auto id = v.toString();
        if (id == "auto") { cell = 0; return true; }
        const int index = table.indexOf (id.toStdString());
        if (index < 0)
            return fail (where + ": unknown chord quality '" + id + "'");
        cell = index + 1;
        return true;
    }

    // recipe: { "style": a styles.json id, "seed": 0-2147483647 (1), "x": 0-100 (50), "y": 0-100 (50) }
    bool recipe (const juce::var& r, Snapshot& s, const juce::String& where)
    {
        if (! isJsonObject (r))
            return fail (where + " must be an object");
        if (! onlyKeys (r, keys::recipe, where))
            return false;
        if (! r["style"].isString())
            return fail (where + ": 'style' must be the text of a style id");
        const auto id = r["style"].toString();
        const int index = styles->names.indexOf (id.toStdString());
        if (index < 0)
            return fail (where + ": unknown style '" + id + "'");
        int seed = 1, x = 50, y = 50;
        if (! intProp (r, "seed", 0, 2147483647, seed, where) || ! intProp (r, "x", 0, 100, x, where) || ! intProp (r, "y", 0, 100, y, where))
            return false;
        s = generate (s, styles->items[(size_t) index], *sources, (uint32_t) seed, x, y);
        return true;
    }

    bool pattern (const juce::var& o, Snapshot& s, const juce::String& where)
    {
        if (! isJsonObject (o))
            return fail (where + " must be an object");
        if (! onlyKeys (o, keys::pattern, where))
            return false;

        // A recipe writes the pattern first (style + seed + pad point); the keys below then override what they say, so a pattern can be
        // "this style, but with this chord lane" (like a part of a Trado song, D94). The file stores the result, not the recipe.
        if (o.hasProperty ("recipe") && ! recipe (o["recipe"], s, where + " recipe"))
            return false;

        int seed = (int) s.seed;
        if (! nameProp (o, "root", kRoots, 12, s.root, where) || ! intProp (o, "swing", 50, 75, s.swing, where)
            || ! intProp (o, "humanizeTime", 0, kMaxHumanizeTime, s.humanizeTime, where)
            || ! intProp (o, "humanizeVelocity", 0, kMaxHumanizeVelocity, s.humanizeVelocity, where)
            || ! intProp (o, "velocity", 1, 127, s.velocity, where)
            || ! nameProp (o, "rate", kRates, kNumRates, s.rate, where) || ! intProp (o, "seed", 0, 2147483647, seed, where)
            || ! nameProp (o, "pitchA", kPitchModes, kNumPitchModes, s.pitchMode[0], where)
            || ! nameProp (o, "pitchB", kPitchModes, kNumPitchModes, s.pitchMode[1], where))
            return false;
        s.seed = (uint32_t) seed;

        if (o.hasProperty ("scale"))
        {
            const auto name = o["scale"].toString();
            int found = -1;
            for (int m = 0; m < kNumModes; ++m)
                if (name == scaleDef (m).name)
                    found = m;
            if (found < 0)
                return fail (where + ": unknown scale '" + name + "'");
            s.mode = found;
        }

        if (o.hasProperty ("voice"))
        {
            const auto voice = o["voice"];
            const auto vw = where + " voice";
            if (! isJsonObject (voice))
                return fail (vw + " must be an object");
            if (! onlyKeys (voice, keys::voice, vw))
                return false;
            if (! nameProp (voice, "mode", kVoices, kNumVoiceModes, s.voiceMode, vw)
                || ! intProp (voice, "registerLow", 0, 126, s.registerLow, vw) || ! intProp (voice, "registerHigh", 1, 127, s.registerHigh, vw))
                return false;
            if (s.registerLow >= s.registerHigh)
                return fail (vw + ": registerLow must be below registerHigh");
            if (voice.hasProperty ("voiceLeading"))
            {
                if (! voice["voiceLeading"].isBool())
                    return fail (vw + ": 'voiceLeading' must be true or false");
                s.voiceLeading = (bool) voice["voiceLeading"];
            }
            const auto byId = [&] (const char* key, const DataNames& names, int& out, bool optional)
            {
                if (! voice.hasProperty (key))
                    return true;
                const auto id = voice[juce::Identifier (key)].toString();
                if (optional && id == "none") { out = 0; return true; }
                const int index = names.indexOf (id.toStdString());
                if (index < 0)
                    return fail (vw + ": unknown " + key + " '" + id + "'");
                out = optional ? index + 1 : index;
                return true;
            };
            if (! byId ("voicing", music.voicings, s.voicing, false) || ! byId ("strum", music.strums, s.strum, true)
                || ! byId ("passing", music.passing, s.passing, true))
                return false;
        }

        if (o.hasProperty ("chord"))
        {
            const auto chord = o["chord"];
            const auto cw = where + " chord";
            if (! isJsonObject (chord))
                return fail (cw + " must be an object");
            if (! onlyKeys (chord, keys::chord, cw))
                return false;
            if (! nameProp (chord, "harmonize", kHarmonize, kNumHarmonize, s.harmonize, cw)
                || ! intProp (chord, "stepsPerChord", 1, kMaxStepsPerChord, s.stepsPerChord, cw))
                return false;
            if (chord.hasProperty ("shape"))
            {
                int cell = 0;
                if (! quality (chord["shape"], cell, cw + " shape") || cell == 0)
                    return cell == 0 ? fail (cw + ": 'shape' must name a chord quality") : false;
                s.shape = cell - 1;
            }
            if (chord.hasProperty ("cells"))
            {
                const auto* cells = chord["cells"].getArray();
                if (cells == nullptr || cells->isEmpty() || cells->size() > kMaxChords)
                    return fail (cw + ": 'cells' must be a list of 1 to " + juce::String (kMaxChords) + " chords");
                s.chordDegree.fill (0);
                s.chordQuality.fill (0);
                s.chordSteps.fill (0);
                s.chordLength = cells->size();
                for (int i = 0; i < cells->size(); ++i)
                {
                    const auto& c = (*cells)[i];
                    const auto cellWhere = cw + " cell " + juce::String (i + 1);
                    int degree = 0, cell = 0, steps = 0;
                    if (! isJsonObject (c) || ! onlyKeys (c, keys::chordCell, cellWhere))
                        return isJsonObject (c) ? false : fail (cellWhere + " must be an object");
                    const bool hasDeg = c.hasProperty ("degree"), hasChrom = c.hasProperty ("chromatic");
                    if (hasDeg == hasChrom)
                        return fail (cellWhere + " must set either 'degree' or 'chromatic'");
                    if (hasDeg)
                    {
                        if (! intProp (c, "degree", 0, kMaxChordDegree, degree, cellWhere))
                            return false;
                    }
                    else
                    {
                        int semi = 0;
                        if (! intProp (c, "chromatic", 0, 11, semi, cellWhere))
                            return false;
                        degree = chromaticDegree (semi);
                    }
                    if (c.hasProperty ("steps") && ! intProp (c, "steps", 1, kMaxStepsPerChord, steps, cellWhere))
                        return false;
                    if (c.hasProperty ("quality") && ! quality (c["quality"], cell, cellWhere))
                        return false;
                    s.chordDegree[(size_t) i] = (uint8_t) degree;
                    s.chordQuality[(size_t) i] = (uint8_t) cell;
                    s.chordSteps[(size_t) i] = (uint8_t) steps;
                }
            }
        }

        if (o.hasProperty ("lanes"))
        {
            const auto lanes = o["lanes"];
            if (! isJsonObject (lanes))
                return fail (where + ": 'lanes' must be an object");
            for (const auto& property : lanes.getDynamicObject()->getProperties())
            {
                bool known = false;
                for (int l = 0; l < kLanes; ++l)
                    known = known || property.name.toString() == kLaneKeys[l];
                if (! known)
                    return fail (where + ": unknown lane '" + property.name.toString() + "'");
            }
            for (int l = 0; l < kLanes; ++l)
            {
                if (! lanes.hasProperty (kLaneKeys[l]))
                    continue;
                const auto lane = lanes[juce::Identifier (kLaneKeys[l])];
                const auto lw = where + " lane " + kLaneKeys[l];
                if (! isJsonObject (lane))
                    return fail (lw + " must be an object");
                if (! onlyKeys (lane, keys::lane, lw))
                    return false;
                if (! intProp (lane, "length", 1, kMaxSteps, s.length[(size_t) l], lw))
                    return false;
                if (isCcLane (l) && ! intProp (lane, "controller", 0, 127, s.ccNumber[(size_t) (l - Cc1)], lw))
                    return false;
                if (! nameProp (lane, "direction", kDirections, kNumDirections, s.direction[(size_t) l], lw) || ! intProp (lane, "rotate", -kMaxRotation, kMaxRotation, s.rotation[(size_t) l], lw))
                    return false;
                if (lane.hasProperty ("rate"))
                {
                    int idx = s.rateShift[(size_t) l] + 2;
                    if (! canRateLane (l))
                        return fail (lw + ": this lane has no rate of its own");
                    if (! nameProp (lane, "rate", kLaneRates, 5, idx, lw))
                        return false;
                    s.rateShift[(size_t) l] = idx - 2;
                }
                if (lane.hasProperty ("on"))
                {
                    const bool on = (bool) lane["on"];
                    if (! lane["on"].isBool() || (isFixedLane (l) && ! on))
                        return fail (lw + ": 'on' must be true or false (the first four lanes are always on)");
                    s.laneOn[(size_t) l] = on;
                }
                if (lane.hasProperty ("locks"))
                {
                    const auto* locked = lane["locks"].getArray();
                    if (locked == nullptr || locked->size() > kMaxSteps)
                        return fail (lw + ": 'locks' must be a list of step numbers from 0 to " + juce::String (kMaxSteps - 1));
                    s.locks[(size_t) l] = 0;
                    for (const auto& n : *locked)
                    {
                        int i = 0;
                        if (! wholeNumber (n, i) || i < 0 || i >= kMaxSteps)
                            return fail (lw + ": 'locks' must be a list of step numbers from 0 to " + juce::String (kMaxSteps - 1));
                        s.locks[(size_t) l] |= 1u << i;
                    }
                }
                if (lane.hasProperty ("steps"))
                {
                    const auto* steps = lane["steps"].getArray();
                    if (steps == nullptr || steps->isEmpty() || steps->size() > kMaxSteps)
                        return fail (lw + ": 'steps' must be a list of 1 to " + juce::String (kMaxSteps) + " values");
                    s.steps[(size_t) l].fill ((uint8_t) laneNeutral (l)); // cells after the list keep the neutral value
                    for (int i = 0; i < steps->size(); ++i)
                    {
                        int v = 0;
                        if (! wholeNumber ((*steps)[i], v) || v < laneMin (l) || v > laneMax (l))
                            return fail (lw + " step " + juce::String (i + 1) + " must be a whole number from "
                                         + juce::String (laneMin (l)) + " to " + juce::String (laneMax (l)));
                        s.steps[(size_t) l][(size_t) i] = (uint8_t) v;
                    }
                }
            }
        }
        return s.valid() ? true : fail (where + " is not a valid pattern");
    }
};
} // namespace preset

inline juce::String writePreset (const BankSnapshot& b, const QualityTable& table, const MusicData& music = factoryMusic())
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", kPresetFormat);
    root->setProperty ("version", kPresetVersion);
    root->setProperty ("active", b.active + 1);
    juce::Array<juce::var> patterns;
    for (int i = 0; i < kPatterns; ++i)
        patterns.add (preset::patternToVar (b.patterns[(size_t) i], table, music, b.names[(size_t) i], b.recipes[(size_t) i]));
    root->setProperty ("patterns", patterns);
    return juce::JSON::toString (juce::var (root), false);
}

// Reads a list of 1 to 12 patterns (and their optional names) into `b`; the patterns left out stay empty. False = rejected, `r.error` says why.
inline bool readPatternList (preset::Reader& r, const juce::var& list, BankSnapshot& b, const juce::String& what = "Pattern ")
{
    const auto* patterns = list.getArray();
    if (patterns == nullptr || patterns->isEmpty() || patterns->size() > kPatterns)
        return r.fail ("'patterns' must be a list of 1 to " + juce::String (kPatterns) + " patterns");
    for (auto& s : b.patterns)
        s = Pattern::emptySnapshot();
    for (int i = 0; i < patterns->size(); ++i)
    {
        const auto& item = (*patterns)[i];
        if (! r.pattern (item, b.patterns[(size_t) i], what + juce::String (i + 1)))
            return false;
        if (preset::isJsonObject (item) && item.hasProperty ("name"))
        {
            const auto name = item["name"].toString().toStdString();
            if (! item["name"].isString() || ! validPartName (name))
                return r.fail (what + juce::String (i + 1) + ": 'name' must be text of up to " + juce::String (kMaxPartName) + " characters");
            b.names[(size_t) i] = name;
        }
        if (preset::isJsonObject (item) && item.hasProperty ("recipe")) // already read by r.pattern: it wrote the lanes; keep it as the part's recipe
        {
            auto& recipe = b.recipes[(size_t) i];
            recipe.style = item["recipe"]["style"].toString().toStdString();
            recipe.seed = item["recipe"].hasProperty ("seed") ? (uint32_t) (juce::int64) item["recipe"]["seed"] : 1u;
            recipe.x = item["recipe"].hasProperty ("x") ? (int) item["recipe"]["x"] : 50;
            recipe.y = item["recipe"].hasProperty ("y") ? (int) item["recipe"]["y"] : 50;
            if (! recipe.valid())
                return r.fail (what + juce::String (i + 1) + ": the recipe is not valid");
        }
    }
    return true;
}

// Parses and validates a preset without applying anything. The result carries the 32 patterns and the active one; the
// recall and transpose settings and Sync are left at their defaults (the caller keeps the instance's own).
inline std::optional<BankSnapshot> readPresetVar (const juce::var& root, const QualityTable& table, juce::String* error,
                                                  const MusicData& music, const StyleTable& styles, const StyleSources& sources)
{
    preset::Reader r { table, music, {}, &styles, &sources };
    const auto done = [&] () -> std::optional<BankSnapshot> { if (error != nullptr) *error = r.error; return std::nullopt; };

    if (! preset::isJsonObject (root))
    {
        r.fail ("This is not a JSON object");
        return done();
    }
    if (! hasSongFileHeader (root))
    {
        r.fail (juce::String ("Not a ") + kPresetFormat + " file of version " + juce::String (kPresetVersion));
        return done();
    }
    BankSnapshot b;
    if (! readPatternList (r, root["patterns"], b))
        return done();

    int active = 1;
    if (! r.intProp (root, "active", 1, kPatterns, active, "File"))
        return done();
    b.active = active - 1;
    if (! b.valid())
    {
        r.fail ("The file does not make a valid bank");
        return done();
    }
    return b;
}

// The same from text, against explicit tables (the factory ones by default). A `data` section is not looked at here: see readPresetFile.
inline std::optional<BankSnapshot> readPreset (const juce::String& text, const QualityTable& table, juce::String* error = nullptr,
                                               const MusicData& music = factoryMusic(), const StyleTable& styles = factoryStyles(),
                                               const StyleSources& sources = factorySources())
{
    return readPresetVar (juce::JSON::parse (text), table, error, music, styles, sources);
}

// A preset file as the editor loads it: the 32 patterns and the library they were written against.
struct LoadedPreset
{
    BankSnapshot bank;
    std::shared_ptr<const Library> library;
};

// Reads a song of one track written with `patterns` (a .casalsong, or what a chat returns for one instrument) with its `styles`: the library is the factory one plus the blocks, styles,
// qualities and progressions the file brings (a file is portable, it carries what it uses); the patterns (and their recipes, which name the file's own styles) are resolved
// against it. Anything invalid, in the library part or in the patterns, rejects the whole file with the reason.
inline std::optional<LoadedPreset> readPresetFile (const juce::String& text, juce::String* error = nullptr)
{
    const auto root = juce::JSON::parse (text);
    auto prepared = blocks::prepare (root);
    if (prepared.library == nullptr)
    {
        if (error != nullptr)
            *error = prepared.error;
        return std::nullopt;
    }
    const auto& lib = prepared.library;
    const auto sources = lib->sources();
    preset::Reader r { lib->qualities, lib->music, {}, &lib->styles, &sources };
    if (preset::isJsonObject (root) && ! r.onlyKeys (root, preset::keys::song, "File"))
    {
        if (error != nullptr)
            *error = r.error;
        return std::nullopt;
    }
    auto bank = readPresetVar (prepared.root, lib->qualities, error, lib->music, lib->styles, lib->sources());
    if (! bank)
        return std::nullopt;
    return LoadedPreset { *bank, lib };
}

// The pattern of a bank written as a file wants: names, not table positions, and every voicing, strum and passing chord written inside its voice.
inline void inlineBlocksOf (juce::Array<juce::var>& patterns, const Library& lib)
{
    for (auto& p : patterns)
        blocks::inlineVoice (p, lib);
}

// The preset of a bank against a library, as a song of one track: the styles its recipes use and the custom qualities its chords use are written inside, so the file is
// self-contained (like a Trado song, D91, D119).
inline juce::String writePresetFile (const BankSnapshot& b, const Library& lib)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", kPresetFormat);
    root->setProperty ("version", kPresetVersion);
    root->setProperty ("active", b.active + 1);
    juce::Array<juce::var> patterns, styles, qualities;
    std::set<std::string> usedStyles, usedQualities;
    const auto useQuality = [&] (const juce::String& id)
    {
        if (id.isNotEmpty() && id != "auto" && usedQualities.insert (id.toStdString()).second)
            if (const auto entry = blocks::customEntry (lib, "qualities", id); ! entry.isVoid())
                qualities.add (entry);
    };
    for (int i = 0; i < kPatterns; ++i)
    {
        auto pattern = preset::patternToVar (b.patterns[(size_t) i], lib.qualities, lib.music, b.names[(size_t) i], b.recipes[(size_t) i]);
        if (b.recipes[(size_t) i].has() && usedStyles.insert (b.recipes[(size_t) i].style).second)
            if (const auto style = blocks::styleForFile (lib, juce::String::fromUTF8 (b.recipes[(size_t) i].style.c_str()), juce::String::fromUTF8 (b.recipes[(size_t) i].style.c_str())); ! style.isVoid())
                styles.add (style);
        useQuality (pattern["chord"]["shape"].toString());
        if (const auto* cells = pattern["chord"]["cells"].getArray())
            for (const auto& c : *cells)
                useQuality (c["quality"].toString());
        patterns.add (pattern);
    }
    inlineBlocksOf (patterns, lib);
    if (! qualities.isEmpty())
        root->setProperty ("qualities", qualities);
    if (! styles.isEmpty())
        root->setProperty ("styles", styles);
    root->setProperty ("patterns", patterns);
    return juce::JSON::toString (juce::var (root), false);
}
} // namespace casal
