#pragma once

// What a song says about itself besides its name (bug 14). On its own so that DrummerState can keep the current song's; SongMeta.h works on it.

#include <string>
#include <vector>

namespace trado::songfile
{

struct SongMeta
{
    std::string description;
    std::string use;                // one tag, "" = none
    int energy = 0;                 // 0 = none, else kMinEnergy..kMaxEnergy
    int bpm = 0;                    // 0 = none, else kMinBpm..kMaxBpm
    std::vector<std::string> tags;  // the first is the genre

    bool empty() const noexcept { return description.empty() && use.empty() && energy == 0 && bpm == 0 && tags.empty(); }

    bool operator== (const SongMeta& o) const noexcept
    {
        return description == o.description && use == o.use && energy == o.energy && bpm == o.bpm && tags == o.tags;
    }

    bool operator!= (const SongMeta& o) const noexcept { return ! (*this == o); }
};

} // namespace trado::songfile
