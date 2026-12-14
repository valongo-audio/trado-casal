#pragma once

// What one cell of the expanded song bar (CasalSongView.h) and the preview card of the browsers (CasalCellCard.h, E65.4) show: the first 16 steps of
// the Gate and the line of Pitch A. Pure, no JUCE: the editor builds it from a part, a style or a song and the card only draws it.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace casal::ui
{
struct SongViewCell
{
    bool hasNotes = false;
    std::string style;              // the name of the style of the recipe ("" = none: written by hand, or empty)
    uint32_t gateBits = 0;          // the first up to 16 steps of the Gate (bit = step)
    int gateLen = 16;
    std::vector<uint8_t> contour;   // the steps of Pitch A, to draw its line (empty = nothing)
};

/** Fills the Gate strip and the contour from the raw lanes: `gate` (`gateLen` steps) and `pitch` (`pitchLen` steps), each up to 32. The contour is
    Pitch A where the Gate plays, else all of it. It does not set `hasNotes` or `style`. */
inline void fillCellLanes (SongViewCell& c, const uint8_t* gate, int gateLen, const uint8_t* pitch, int pitchLen)
{
    const int glen = std::max (1, std::min (gateLen, 32));
    c.gateLen = std::clamp (glen, 1, 16);
    c.gateBits = 0;
    for (int i = 0; i < c.gateLen; ++i)
        if (gate[i] != 0)
            c.gateBits |= (1u << i);
    c.contour.clear();
    const int n = std::clamp (pitchLen, 0, 32);
    for (int i = 0; i < n; ++i)
        if (gate[i % glen] != 0)
            c.contour.push_back (pitch[i]);
    if (c.contour.size() < 2)
    {
        c.contour.clear();
        for (int i = 0; i < n; ++i)
            c.contour.push_back (pitch[i]);
    }
}
} // namespace casal::ui
