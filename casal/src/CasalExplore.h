#pragma once

#include "CasalStyles.h"
#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace casal::explore
{
// Derived labels do not change style files. The original tags remain searchable.
inline std::vector<std::string> character (const Style& style)
{
    static const std::pair<const char*, const char*> aliases[] = {
        { "Sustained", "sustain sustained pad long drone swell legato pedal texture ring floating halves" },
        { "Stabs", "stabs chops hits block muted stutter gated accent" },
        { "Offbeat", "offbeat skank bubble one-drop dub-chord upstroke" },
        { "Syncopated", "syncopated anticipation ghost-notes tresillo 3-3-2 slap tumbao kick-gap" },
        { "Driving", "driving pulse pump pumping chug gallop train action punk" },
        { "Sparse", "sparse space minimal half-time lazy" },
        { "Busy", "sixteenths fast run shred sweep tremolo rolls" },
        { "Rolling", "rolling roll ostinato sequence alberti broken-chord" },
        { "Swing", "swing shuffle shuffle-feel laid-back boogie jazzy" },
        { "Triplets", "triplets triplet 12-8" }, { "Polyrhythm", "polyrhythm three-over-four" },
        { "Picked", "pick picked picking fingerpicking fingerstyle finger travis pluck thumb banjo" },
        { "Walking", "walking root-fifth two-step two-beat oom-pah-pah" }, { "Riff", "riff hook motif lick catchy call-response" },
        { "Repeated", "repeated hypnotic loop pedal" }, { "Octaves", "octave octaves" }, { "Waltz", "waltz three-four waltz-feel" },
        { "Soft", "soft gentle sweet smooth dreamy" }, { "Warm", "warm round soul neo-soul rhodes vinyl dusty" },
        { "Bright", "bright shimmer bells bell chime high uplifting" }, { "Dark", "dark minor tension phrygian doom" },
        { "Heavy", "heavy power thrash black-metal palm-mute" }, { "Epic", "epic anthem trailer score emotional" },
        { "Evolving", "evolving delay echo wide" }
    };
    std::vector<std::string> out;
    for (const auto& pair : aliases)
    {
        std::istringstream words (pair.second);
        std::string word;
        while (words >> word)
            if (std::find (style.tags.begin(), style.tags.end(), word) != style.tags.end())
            {
                out.emplace_back (pair.first);
                break;
            }
    }
    if (! style.variants.empty())
    {
        const auto& f = style.variants.front();
        int hits = 0;
        for (int step = 0; step < f.length[Gate]; ++step)
            hits += f.steps[Gate][static_cast<std::size_t> (step)] > 0 && (! f.hasWeights || f.weights[static_cast<std::size_t> (step)] >= 50);
        const int stepsPerBar = style.rate == 0 ? 4 : style.rate == 1 ? 8 : style.rate == 3 ? 32 : style.rate == 4 ? 12 : style.rate == 5 ? 24 : 16;
        if (hits * stepsPerBar <= 2 * juce::jmax (1, f.length[Gate]) && std::find (out.begin(), out.end(), "Sustained") == out.end())
            out.emplace_back ("Sustained");
    }
    if ((style.rate == 4 || style.rate == 5) && std::find (out.begin(), out.end(), "Triplets") == out.end())
        out.emplace_back ("Triplets");
    return out;
}
} // namespace casal::explore
