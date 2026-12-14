#pragma once

// The structure templates of New song: the parts of a song in order, with the name, the colour kind and the intensity of each. Trado
// and Casal read the same table, so a song made by either has the same parts in the same order and `Link` pairs them by number. Pure, no JUCE.
#include "SongBar.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace songstructure
{
/** One part of a template: `label` is what the sheet's little block shows ("V", "Bu", "Drop"), `name` the name the part gets in the song, `kind` its colour
    (what songbar::kindFromName gives for the name) and `intensity` (0..1) how much happens in it: Trado turns it into the Drummer's pad, Casal into the density
    of the generator. */
struct Part
{
    const char* label;
    const char* name;
    songbar::Kind kind;
    float intensity;
};

struct Structure
{
    const char* id;
    const char* name;
    std::vector<Part> parts;

    int size() const noexcept { return (int) parts.size(); }
};

/** The templates, in the order the sheet lists them. Verse / Chorus is the first, the one chosen when the sheet opens. */
inline const std::vector<Structure>& all()
{
    using songbar::Kind;
    static const std::vector<Structure> list = {
        { "verse-chorus", "Verse / Chorus",
          { { "I", "Intro", Kind::neutral, 0.30f }, { "V", "Verse", Kind::verse, 0.45f }, { "C", "Chorus", Kind::chorus, 0.85f },
            { "V", "Verse 2", Kind::verse, 0.50f }, { "B", "Bridge", Kind::other, 0.35f }, { "C", "Chorus 2", Kind::chorus, 0.95f },
            { "O", "Outro", Kind::neutral, 0.25f } } },
        { "loop-ab", "Loop  A / B", { { "A", "A", Kind::verse, 0.50f }, { "B", "B", Kind::chorus, 0.80f } } },
        { "build-drop", "Build and drop",
          { { "I", "Intro", Kind::neutral, 0.25f }, { "A", "A", Kind::verse, 0.50f }, { "Bu", "Build", Kind::other, 0.70f },
            { "Drop", "Drop", Kind::chorus, 1.00f }, { "A", "A 2", Kind::verse, 0.60f }, { "O", "Outro", Kind::neutral, 0.25f } } },
        { "one-part", "One part", { { "A", "A", Kind::verse, 0.50f } } },
    };
    return list;
}

inline const Structure& at (int index) { return all()[(size_t) std::clamp (index, 0, (int) all().size() - 1)]; }

/** The index of the template with this id, or -1. */
inline int indexOf (const std::string& id)
{
    for (size_t i = 0; i < all().size(); ++i)
        if (id == all()[i].id)
            return (int) i;
    return -1;
}

/** Energy of the song, the one choice of Casal's sheet that is not a place: it sets the level the parts' intensities are measured from. */
enum class Energy { calm, medium, high };

inline const char* energyName (Energy e) noexcept { return e == Energy::calm ? "Calm" : e == Energy::high ? "High" : "Medium"; }

/** The density (0..100, the X of Casal's generate pad) of a part: the intensity of the part around the level the energy sets. Always 5..95. */
inline int densityOf (Energy energy, float intensity) noexcept
{
    const int base = energy == Energy::calm ? 30 : energy == Energy::high ? 70 : 50;
    return std::clamp (base + (int) std::lround ((std::clamp (intensity, 0.0f, 1.0f) - 0.5f) * 60.0f), 5, 95);
}

/** The pad of the Drummer (X Simple..Complex, Y Soft..Hard, both 0..1) for a part of this intensity. */
inline double drummerX (float intensity) noexcept { return 0.15 + 0.8 * (double) std::clamp (intensity, 0.0f, 1.0f); }
inline double drummerY (float intensity) noexcept { return 0.30 + 0.6 * (double) std::clamp (intensity, 0.0f, 1.0f); }

/** How a part ends in Trado (the Fills of the Drummer, not extra parts, so the number of parts stays the same as Casal's, D133): the last part ends as it is,
    the one before a chorus gets the big fill (the transition), any other the short one. */
enum class Ending { none, fill, transition };

inline Ending endingOf (const Structure& s, int index) noexcept
{
    if (index < 0 || index + 1 >= s.size())
        return Ending::none;
    return s.parts[(size_t) index + 1].kind == songbar::Kind::chorus && s.parts[(size_t) index].kind != songbar::Kind::chorus ? Ending::transition : Ending::fill;
}

/** The names of the parts, in order. */
inline std::vector<std::string> partNames (const Structure& s)
{
    std::vector<std::string> out;
    for (const auto& p : s.parts)
        out.emplace_back (p.name);
    return out;
}

/** "7 parts", "1 part". */
inline std::string partsText (int n) { return std::to_string (n) + (n == 1 ? " part" : " parts"); }
} // namespace songstructure
