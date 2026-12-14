#pragma once

// The words a song browser uses for what a song says about itself, shared by the Presets window of Trado  and the Songs window of Casal:
// the tempo bands, the energy labels and the number-of-parts bands, plus the list of uses. Pure (no JUCE).

namespace songfacets
{
/** The tempo bands: Slow under 90 bpm, Mid 90-119, Fast 120-149, Very fast from 150. A song without a bpm is in none. */
inline const char* tempoBand (int bpm) noexcept
{
    return bpm <= 0 ? "" : bpm < 90 ? "Slow" : bpm < 120 ? "Mid" : bpm < 150 ? "Fast" : "Very fast";
}

/** The energy labels: 1 calm, 2 easy, 3 medium, 4 driving, 5 intense. A song without one is in none. */
inline const char* energyLabel (int energy) noexcept
{
    constexpr const char* labels[] = { "1 calm", "2 easy", "3 medium", "4 driving", "5 intense" };
    return energy >= 1 && energy <= 5 ? labels[energy - 1] : "";
}

inline const char* partsBand (int parts) noexcept
{
    return parts <= 0 ? "" : parts == 1 ? "1 part" : parts <= 4 ? "2 to 4 parts" : parts <= 8 ? "5 to 8 parts" : "9 or more parts";
}
} // namespace songfacets
