#pragma once

// Comparing what two runs played.

#include "HostedPlugin.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <tuple>

namespace plugincheck
{
inline constexpr int kTicksPerBeat = 960;

struct Onset
{
    int tick = 0;
    int pitch = 0;
    int velocity = 0;
};

using Onsets = std::vector<Onset>;

/** The note-ons from `fromPpq` up to, not including, `toPpq`, in time order. */
inline Onsets onsetsBetween (const std::vector<Note>& notes, double fromPpq, double toPpq)
{
    Onsets onsets;

    for (const auto& note : notes)
        if (note.on && note.ppq >= fromPpq && note.ppq < toPpq)
            onsets.push_back ({ juce::roundToInt (note.ppq * kTicksPerBeat), note.pitch, note.velocity });

    std::sort (onsets.begin(), onsets.end(), [] (const Onset& a, const Onset& b)
    {
        return std::tie (a.tick, a.pitch, a.velocity) < std::tie (b.tick, b.pitch, b.velocity);
    });

    return onsets;
}

/** The onsets of the first four bars of 4/4. A note on the very edge of the window may fall either side: left out. */
inline Onsets firstFourBars (const HostedPlugin& plugin)
{
    constexpr double kEnd = 15.98;
    return onsetsBetween (plugin.recordedNotes(), std::numeric_limits<double>::lowest(), kEnd);
}

/** How many onsets, of either side, have no partner with the same pitch and velocity within `toleranceTicks`. */
inline int unmatchedOnsets (const Onsets& first, const Onsets& second, int toleranceTicks)
{
    std::vector<bool> used (second.size());
    int unmatched = 0;

    for (const auto& onset : first)
    {
        bool matched = false;

        for (size_t i = 0; i < second.size() && ! matched; ++i)
        {
            if (! used[i] && second[i].pitch == onset.pitch && second[i].velocity == onset.velocity
                && std::abs (second[i].tick - onset.tick) <= toleranceTicks)
            {
                used[i] = true;
                matched = true;
            }
        }

        if (! matched)
            ++unmatched;
    }

    return unmatched + static_cast<int> (std::count (used.begin(), used.end(), false));
}

inline juce::String describeDifference (const Onsets& first, const Onsets& second, int unmatched)
{
    return juce::String (static_cast<int> (first.size())) + " and " + juce::String (static_cast<int> (second.size()))
           + " notes, " + juce::String (unmatched) + " without a partner";
}
} // namespace plugincheck
