#pragma once

// The pattern of a style (docs/CASAL.md §4 bis, C3, C17, C57): a set of lanes (each with its own length, so patterns are polyrhythmic) plus how
// Pitch A and B read their values and, optionally, the voice. Since C57 a "figure" is no longer a table of its own: it is what a style plays
// (one pattern, or several variants of which the seed chooses one), read inline from the style file by CasalStyles.h. applyFigure copies
// one into a Snapshot; the engine never sees it, only the lanes.
#include "CasalMusicData.h"
#include "CasalNames.h"

namespace casal
{
struct Figure
{
    std::string name;                                                   // optional name of a variant, for "what the recipe did"
    std::array<bool, kLanes> set {};                                    // lanes the figure writes
    std::array<int, kLanes> length {};
    std::array<std::array<uint8_t, kMaxSteps>, kLanes> steps {};
    std::array<int, kLanes> direction {}, rotation {}, rateShift {};                  // how each lane walks its steps
    std::array<int, 2> pitchMode { PitchChord, PitchScale };            // Pitch A reads chord notes, Pitch B scale degrees, unless said otherwise
    int voice = -1;                                                     // -1 = leave the pattern's voice alone
    bool hasWeights = false;                                            // Gate weights given; otherwise the generator derives them from the rate
    std::array<uint8_t, kMaxSteps> weights {};                          // 0-100 per Gate step: 100 = a fixed hit, lower = enters as density (X) rises
};

// What a style plays, for the browser and the LLM (not the engine).
inline constexpr const char* kFigureKinds[] = { "chords", "arpeggio", "bass", "melody", "pad" };
inline constexpr int kNumFigureKinds = 5;

// A pattern as the style files write it: { "name" (optional), "voice": "mono"|"chord" (optional), "pitchA", "pitchB": "scale"|"chord" (optional),
//   "lanes": { "gate": { "length": 1-32, "steps": [up to length values in the lane's range], "weights": [0-100 per step] (optional) }, ... } }.
// `weights` (the gate lane only) is a step plays when its weight + X >= 100 (weight 100 = a fixed hit; X = 100 plays every gate step).
// Lane keys are the preset's (gate, pitchA, probAB, pitchB, hold, length, ratchet, chance, octave, transpose, velocity, offset, cc1-cc3).
// `id` is only for the messages. Returns false and calls fail(why) when the pattern is invalid.
template <typename Fail>
inline bool readFigure (const juce::var& v, const juce::String& id, Figure& f, Fail&& fail)
{
    const auto choose = [&] (const char* key, const char* const* names, int count, int& out) -> bool
    {
        if (! v.hasProperty (key))
            return true;
        const auto name = v[juce::Identifier (key)].toString();
        for (int i = 0; i < count; ++i)
            if (name == names[i])
                return out = i, true;
        return fail (id + ": " + key + " must be one of the documented names"), false;
    };
    if (v.hasProperty ("name"))
        f.name = v["name"].toString().toStdString();
    if (! choose ("voice", preset::kVoices, kNumVoiceModes, f.voice) || ! choose ("pitchA", preset::kPitchModes, kNumPitchModes, f.pitchMode[0])
        || ! choose ("pitchB", preset::kPitchModes, kNumPitchModes, f.pitchMode[1]))
        return false;

    const auto lanes = v.getProperty ("lanes", {});
    if (! music::isObj (lanes))
        return fail (id + ": lanes must be an object"), false;
    for (const auto& property : lanes.getDynamicObject()->getProperties())
    {
        int l = -1;
        for (int i = 0; i < kLanes; ++i)
            if (property.name.toString() == preset::kLaneKeys[i])
                l = i;
        if (l < 0)
            return fail (id + ": unknown lane '" + property.name.toString() + "'"), false;

        const auto where = id + " lane " + preset::kLaneKeys[l];
        const auto& lane = property.value;
        const auto* steps = lane.getProperty ("steps", {}).getArray();
        int length = 0;
        if (! music::isObj (lane) || ! music::wholeNumber (lane.getProperty ("length", {}), length) || length < 1 || length > kMaxSteps)
            return fail (where + ": length must be a whole number from 1 to " + juce::String (kMaxSteps)), false;
        if (steps == nullptr || steps->size() > length)
            return fail (where + ": steps must be a list of at most `length` values"), false;

        if (lane.hasProperty ("weights"))
        {
            const auto* w = lane["weights"].getArray();
            if (l != Gate || w == nullptr || w->size() > length)
                return fail (where + ": weights belong to the gate lane and are a list of at most `length` values"), false;
            f.hasWeights = true;
            f.weights.fill (0);
            for (int i = 0; i < w->size(); ++i)
            {
                int n = 0;
                if (! music::wholeNumber ((*w)[i], n) || n < 0 || n > 100)
                    return fail (where + " weight " + juce::String (i + 1) + " must be a whole number from 0 to 100"), false;
                f.weights[(size_t) i] = (uint8_t) n;
            }
        }
        const auto walk = [&] (const char* key, int lo, int hi, int& out) -> bool
        {
            if (! lane.hasProperty (key))
                return true;
            int n = 0;
            if (! music::wholeNumber (lane[juce::Identifier (key)], n) || n < lo || n > hi)
                return fail (where + ": " + key + " must be a whole number from " + juce::String (lo) + " to " + juce::String (hi)), false;
            return out = n, true;
        };
        if (lane.hasProperty ("direction"))
        {
            const auto name = lane["direction"].toString();
            int found = -1;
            for (int d = 0; d < kNumDirections; ++d)
                if (name == preset::kDirections[d])
                    found = d;
            if (found < 0)
                return fail (where + ": direction must be forward, reverse, pingpong or random"), false;
            f.direction[(size_t) l] = found;
        }
        if (! walk ("rotate", -kMaxRotation, kMaxRotation, f.rotation[(size_t) l]))
            return false;
        if (lane.hasProperty ("rate"))
        {
            const auto name = lane["rate"].toString();
            int found = -1;
            for (int r = 0; r < 5; ++r)
                if (name == preset::kLaneRates[r])
                    found = r;
            if (found < 0 || ! canRateLane (l))
                return fail (where + ": rate must be /4, /2, x1, x2 or x4, on a lane that modulates (not the gate, hold, slide, length, ratchet or chance)"), false;
            f.rateShift[(size_t) l] = found - 2;
        }
        f.set[(size_t) l] = true;
        f.length[(size_t) l] = length;
        f.steps[(size_t) l].fill ((uint8_t) laneNeutral (l)); // what the list leaves out
        for (int i = 0; i < steps->size(); ++i)
        {
            int n = 0;
            if (! music::wholeNumber ((*steps)[i], n) || n < laneMin (l) || n > laneMax (l))
                return fail (where + " step " + juce::String (i + 1) + " must be a whole number from " + juce::String (laneMin (l))
                             + " to " + juce::String (laneMax (l))), false;
            f.steps[(size_t) l][(size_t) i] = (uint8_t) n;
        }
    }
    if (! f.set[Gate])
        return fail (id + ": a pattern needs a gate lane"), false;
    return true;
}

// Writes a figure into a snapshot: the lanes it names get its length and steps (an optional lane is turned on); every other lane goes
// back to its neutral value, hidden if optional, so the previous figure never leaks into this one. Cell locks, the clock, the scale
// and the chord lane are not touched.
inline void applyFigure (Snapshot& s, const Figure& f)
{
    for (int l = 0; l < kLanes; ++l)
    {
        const auto i = (size_t) l;
        s.length[i] = f.set[i] ? f.length[i] : 16;
        s.steps[i] = f.set[i] ? f.steps[i] : [&] { std::array<uint8_t, kMaxSteps> a; a.fill ((uint8_t) laneNeutral (l)); return a; }();
        s.laneOn[i] = isFixedLane (l) || (f.set[i] && (! isCcLane (l) || s.laneOn[i])); // a style draws a CC lane, only the user switches it on
        s.direction[i] = f.set[i] ? f.direction[i] : DirForward;
        s.rotation[i] = f.set[i] ? f.rotation[i] : 0;
        s.rateShift[i] = f.set[i] ? f.rateShift[i] : 0;
    }
    s.pitchMode = f.pitchMode;
    if (f.voice >= 0)
        s.voiceMode = f.voice;
}

} // namespace casal
