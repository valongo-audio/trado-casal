#pragma once

// The groups of checks. `previous` is the same plug-in from the previous version, or an empty File when there is none.

#include "Report.h"

#include <juce_core/juce_core.h>

namespace plugincheck
{
inline constexpr char kPreviousVersionContract[] = "a project saved by the previous version sounds the same";

/** The host names of the XY pad that writes a part: the Drummer's in Trado, Generate's in Casal. */
struct XyPad
{
    juce::String complexity, intensity;
};

inline XyPad xyPadOf (const juce::String& pluginName)
{
    const juce::String prefix = pluginName == "Trado" ? "Drummer" : "Generate";
    return { prefix + " Complexity", prefix + " Intensity" };
}

/** Playback contracts of a step sequencer: Trado and Casal. */
void checkSequencer (const juce::File& bundle, const juce::File& previous, Report& report);

/** Audio contracts of the drum synth: Reza. */
void checkDrumSynth (const juce::File& bundle, const juce::File& previous, Report& report);

/** What a saved project keeps: all three plug-ins. */
void checkSavedState (const juce::File& bundle, Report& report);

/** Trado and Casal loaded together, with Link. */
void checkLink (const juce::File& trado, const juce::File& casal, Report& report);
} // namespace plugincheck
