#pragma once

// What a CC lane calls its controller and what its menu offers (E76.2, C134, docs/CASAL.md §7 bis): the label of a controller number, with the
// names of the active synth profile first and the usual General MIDI ones after, the plan of the menu (the profile block on top, the usual
// controllers not repeated, then every number) and the assignment of a number to a lane. No JUCE and no code of any synth: the names come
// from the profile data. Message thread only (it allocates). The audio reads `ccNumbers` and the cells, never a name.
#include "CasalPattern.h"
#include "CasalSynthProfiles.h"

#include <string>
#include <vector>

namespace casal::ccnames
{
struct Common { int number; const char* name; };
// The controllers people reach for (the number is what is sent; the name only helps to pick it).
inline constexpr Common kCommon[] = { { 1, "Mod wheel" }, { 2, "Breath" }, { 7, "Volume" }, { 10, "Pan" }, { 11, "Expression" },
                                      { 64, "Sustain" }, { 71, "Resonance" }, { 74, "Cutoff" }, { 91, "Reverb" }, { 93, "Chorus" } };

/** The name of controller `cc`: the profile's if it has one, else the usual one, else "" (a plain number). `profile` may be nullptr (Generic). */
inline std::string nameOf (const synth::Profile* profile, int cc)
{
    if (profile != nullptr)
        if (const auto* c = synth::findCc (*profile, cc))
            return c->name;
    for (const auto& c : kCommon)
        if (c.number == cc)
            return c.name;
    return {};
}

/** "Off", "CC 1 · Brightness" (the middle dot, in UTF-8) or "CC 3" when nothing names it. */
inline std::string label (const synth::Profile* profile, int cc)
{
    if (cc == kCcOff)
        return "Off";
    const auto name = nameOf (profile, cc);
    return "CC " + std::to_string (cc) + (name.empty() ? std::string() : " \xc2\xb7 " + name);
}

struct MenuPlan
{
    std::vector<int> profileBlock; // the controllers of the active profile, in its order (empty for Generic)
    std::vector<int> common;       // the usual controllers the profile block does not already have
};

inline MenuPlan menuPlan (const synth::Profile* profile)
{
    MenuPlan plan;
    if (profile != nullptr)
        for (const auto& c : profile->cc)
            plan.profileBlock.push_back (c.cc);
    for (const auto& c : kCommon)
    {
        bool listed = false;
        for (int n : plan.profileBlock)
            listed = listed || n == c.number;
        if (! listed)
            plan.common.push_back (c.number);
    }
    return plan;
}

/** Gives CC lane `lane` the controller `number` (0..127 or kCcOff). If the profile names that controller and every cell of the lane is 0 (a lane
    nobody drew), the cells are set to the controller's `neutral`, so a controller whose rest is not 0 does not silence the synth. Number and
    cells change together: for the history of the part it is one edit. Never touches a drawn lane. Returns true when the cells were set. */
inline bool assign (Pattern& pattern, int lane, int number, const synth::Profile* profile)
{
    pattern.setCcNumber (lane, number);
    if (profile == nullptr || number == kCcOff)
        return false;
    const auto* c = synth::findCc (*profile, number);
    if (c == nullptr || c->neutral == 0)
        return false;
    for (int i = 0; i < kMaxSteps; ++i)
        if (pattern.step (lane, i) != 0)
            return false;
    for (int i = 0; i < kMaxSteps; ++i)
        pattern.setStep (lane, i, c->neutral);
    return true;
}
} // namespace casal::ccnames
