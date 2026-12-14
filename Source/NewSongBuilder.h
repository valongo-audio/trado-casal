#pragma once

// New song, guided: from the choices of the sheet (genre and tempo, structure with the intensity of each part and the fills) to a complete song as
// `.tradosong` text, the very text a song written by a chat is: one recipe per part and the styles it names inside the song. Loading it is loading
// any song (`applyWholeSong`), so nothing here knows the pattern or the editor. The kit is the editor's business: the song names roles, the kit puts them on rows.
//
//   - The genre is a folder of `styles/` (the first tag of a style is its genre, D127); one style serves the whole song: the one of the genre that best fits
//     the tempo (the `slow`, `mid` and `fast` tags) and the feel (`swing`), the seed choosing among equals.
//   - Every part of the structure (common/SongStructures.h) is a part of 4 bars with the pad of the Drummer at its intensity (X: Simple to Complex, Y: Soft to Hard).
//   - The fills are the Fills of the Drummer, not parts: a short one at the end of each part, the big one before a chorus; the last part ends as it is.
//   - Straight leaves the groove as it is; Swing and Shuffle write the swing of the part.
// Message thread only.
#include "Library.h"
#include "SongStructures.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace trado::newsong
{
enum class Feel { straight, swing, shuffle };

struct Genre
{
    std::string id, label;
};

struct Choice
{
    std::string genre;                    // the first tag of a factory style
    Feel feel = Feel::straight;
    int bpm = 0;                          // the host's tempo when known, 0 = unknown (the song says nothing about it)
    int structure = 0;                    // index into songstructure::all()
    std::vector<float> intensity;         // one per part of the structure; missing = the template's
    bool fills = true;                    // the fill at the end of each part and the transition before each chorus
    std::uint32_t seed = 1;
};

struct Built
{
    std::string text;                     // the `.tradosong`
    std::string name;                     // "Rock · Verse / Chorus"
    std::string styleId;                  // the one style of the song
    std::vector<std::string> partNames;
    int energy = 3;                       // 1-5 as the song file says it
};

inline std::string genreLabel (const std::string& id)
{
    if (id == "rnb")
        return "R&B";
    if (id == "edm")
        return "EDM";
    if (id == "hip-hop")
        return "Hip-hop";
    if (id.empty())
        return id;
    auto s = id;
    s[0] = (char) std::toupper ((unsigned char) s[0]);
    return s;
}

inline const char* feelName (Feel f) noexcept { return f == Feel::swing ? "Swing" : f == Feel::shuffle ? "Shuffle" : "Straight"; }

/** The genres the sheet offers: the factory styles' genres, with common genres first and then any other in the order of the library. */
inline std::vector<Genre> genres (const style::Library& lib)
{
    static const char* const order[] = { "rock", "pop", "metal", "punk", "blues", "country", "ballad", "jazz", "funk", "soul", "rnb", "hip-hop", "reggae", "latin",
                                         "disco", "house", "techno", "edm", "electro", "breakbeat" };
    std::vector<std::string> present;
    for (const auto& e : lib.styles)
        if (! e.fromUser && ! e.fromSong && ! e.style.tags.empty() && std::find (present.begin(), present.end(), e.style.tags.front()) == present.end())
            present.push_back (e.style.tags.front());
    std::vector<Genre> out;
    for (const auto* g : order)
        if (std::find (present.begin(), present.end(), g) != present.end())
            out.push_back ({ g, genreLabel (g) });
    for (const auto& g : present)
        if (std::none_of (out.begin(), out.end(), [&] (const Genre& x) { return x.id == g; }))
            out.push_back ({ g, genreLabel (g) });
    return out;
}

inline bool hasTag (const style::Style& st, const char* tag) { return std::find (st.tags.begin(), st.tags.end(), tag) != st.tags.end(); }

/** The id of the factory style of `genre` that fits the tempo and the feel best; of those that fit equally, the seed picks. Empty if the genre has no style. */
inline std::string pickStyle (const style::Library& lib, const std::string& genre, int bpm, Feel feel, std::uint32_t seed)
{
    const char* tempoTag = bpm <= 0 ? "mid" : bpm < 90 ? "slow" : bpm < 120 ? "mid" : "fast"; // no tempo known: the middle one
    std::vector<std::pair<int, const std::string*>> scored;
    for (const auto& e : lib.styles)
    {
        if (e.fromUser || e.fromSong || e.style.tags.empty() || e.style.tags.front() != genre)
            continue;
        int score = 0;
        if (tempoTag[0] != '\0' && hasTag (e.style, tempoTag))
            score += 2;
        const bool swingy = hasTag (e.style, "swing");
        score += feel == Feel::straight ? (swingy ? 0 : 1) : (swingy ? 1 : 0);
        scored.emplace_back (score, &e.style.id);
    }
    if (scored.empty())
        return {};
    const int best = std::max_element (scored.begin(), scored.end(), [] (const auto& a, const auto& b) { return a.first < b.first; })->first;
    std::vector<const std::string*> top;
    for (const auto& s : scored)
        if (s.first == best)
            top.push_back (s.second);
    return *top[seed % top.size()];
}

/** The summary under the sheet: "Creates 7 parts + fills in Rock at 92 BPM, for Reza". `kit` may be empty. */
inline std::string summary (const Choice& c, const std::string& kit)
{
    std::string s = "Creates " + songstructure::partsText (songstructure::at (c.structure).size()) + (c.fills ? " + fills" : "") + " in " + genreLabel (c.genre);
    if (c.bpm > 0)
        s += " at " + std::to_string (c.bpm) + " BPM";
    if (c.feel != Feel::straight)
        s += ", " + std::string (feelName (c.feel));
    if (! kit.empty())
        s += ", for " + kit;
    return s;
}

inline int swingOf (Feel f) noexcept { return f == Feel::swing ? 58 : f == Feel::shuffle ? 66 : 0; }

/** The song of the choices, or nothing when the genre has no factory style. */
inline std::optional<Built> build (const Choice& c, const style::Library& lib)
{
    const auto styleId = pickStyle (lib, c.genre, c.bpm, c.feel, c.seed);
    if (styleId.empty())
        return std::nullopt;
    const auto styleText = style::factoryStyleText (styleId);
    juce::var styleVar;
    if (styleText.empty() || juce::JSON::parse (juce::String::fromUTF8 (styleText.c_str()), styleVar).failed())
        return std::nullopt;

    const auto& structure = songstructure::at (c.structure);
    Built out;
    out.styleId = styleId;
    out.name = genreLabel (c.genre) + " \xc2\xb7 " + structure.name;

    auto* root = new juce::DynamicObject();
    juce::var rootVar (root);
    root->setProperty ("schema", 1);
    root->setProperty ("type", "song");
    root->setProperty ("name", juce::String::fromUTF8 (out.name.c_str()));
    if (c.bpm >= 30 && c.bpm <= 400)
        root->setProperty ("bpm", c.bpm);
    juce::Array<juce::var> tags;
    tags.add (juce::String::fromUTF8 (c.genre.c_str()));
    root->setProperty ("tags", tags);
    juce::Array<juce::var> styles;
    styles.add (styleVar);
    root->setProperty ("styles", styles);

    double total = 0.0;
    juce::Array<juce::var> parts;
    for (int i = 0; i < structure.size(); ++i)
    {
        const auto& part = structure.parts[(size_t) i];
        const float intensity = i < (int) c.intensity.size() ? c.intensity[(size_t) i] : part.intensity;
        total += (double) intensity;

        auto* recipe = new juce::DynamicObject();
        recipe->setProperty ("style", juce::String::fromUTF8 (styleId.c_str()));
        recipe->setProperty ("x", std::round (songstructure::drummerX (intensity) * 100.0) / 100.0);
        recipe->setProperty ("y", std::round (songstructure::drummerY (intensity) * 100.0) / 100.0);
        recipe->setProperty ("seed", (int) ((c.seed % 1000000u) * 32u + (std::uint32_t) i + 1u));
        const auto ending = c.fills ? songstructure::endingOf (structure, i) : songstructure::Ending::none;
        recipe->setProperty ("fill", ending == songstructure::Ending::transition ? "bar" : ending == songstructure::Ending::fill ? "beat" : "none");

        auto* p = new juce::DynamicObject();
        p->setProperty ("name", part.name);
        p->setProperty ("length", 64); // 4 bars: the cycle of the progressions Casal writes for the same part
        p->setProperty ("recipe", juce::var (recipe));
        if (const int swing = swingOf (c.feel); swing > 0)
        {
            auto* groove = new juce::DynamicObject();
            groove->setProperty ("swing", swing);
            p->setProperty ("groove", juce::var (groove));
        }
        parts.add (juce::var (p));
        out.partNames.emplace_back (part.name);
    }
    root->setProperty ("parts", parts);
    out.energy = std::clamp ((int) std::lround (1.0 + 4.0 * total / std::max (1, structure.size())), 1, 5);
    root->setProperty ("energy", out.energy);

    out.text = juce::JSON::toString (rootVar, false).toStdString();
    return out;
}
} // namespace trado::newsong
