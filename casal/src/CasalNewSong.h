#pragma once

// New song, guided: from three choices (key and feel, structure, band) to a complete song as `.casalsong` text, the same text a template song has, so
// the instance loads it as any other song: the first track of the band is this instance's, the others wait in the track selector for the other instances.
// Pure data work (no UI, nothing stored): the sheet (CasalNewSongSheet.h) collects the choices and the editor loads the text.
//
//   - The genre is a folder of `data/styles` (the styles of the tracks come from it); the chords come from the progressions of the genre that fit the key (the
//     table below says which folder of `data/progressions` each genre reads): one for the verses and the parts that start, another for the choruses, a third for
//     the bridges and builds, chosen by the seed.
//   - The structure (common/SongStructures.h) gives each part its name and its intensity; with the energy of the song the intensity is the density (X) of the
//     generate pad of every track in that part.
//   - Each track of the band is made as `Add track` does it (CasalTrackRoles.h, `roleBank`): its register, voice and the style generated into every part as a recipe.
// Message thread only.
#include "CasalProgressions.h"
#include "CasalSpelling.h"
#include "CasalTrackRoles.h"
#include "SongStructures.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace casal::newsong
{
struct Pick
{
    roles::TrackRole role = roles::TrackRole::Chords;
    bool on = false;
    std::string styleId; // empty = the style `pickStyleForRole` chooses for the genre
};

struct Choice
{
    int root = 0, mode = 1;                 // C, Natural minor
    std::string genre;                      // a category of data/styles
    songstructure::Energy energy = songstructure::Energy::medium;
    int structure = 0;                      // index into songstructure::all()
    std::vector<Pick> band;                 // in the order of the sheet
    int bpm = 0;                            // what the song says about itself (the host's tempo when known), 0 = nothing
    uint32_t seed = 1;
};

struct Built
{
    juce::String text;                      // the `.casalsong`
    std::vector<std::string> trackNames;    // in song order: the first is this instance's
    std::vector<std::string> partNames;
    std::string name;                       // "Electronic in C minor"
    int energy = 3;                         // 1-5 as the song file says it
};

struct Genre
{
    std::string id, label;
};

inline std::string genreLabel (const std::string& id)
{
    if (id == "rnb")
        return "R&B";
    if (id == "lofi")
        return "Lo-fi";
    if (id.empty())
        return id;
    auto s = id;
    s[0] = (char) std::toupper ((unsigned char) s[0]);
    return s;
}

/** The genres the sheet offers: the folders of the factory styles that have a style for each role the sheet can make (the general ones are no genre). The best
    known first, then the rest in the order of the table. */
inline std::vector<Genre> genres (const Library& lib)
{
    static const char* const preferred[] = { "pop", "rock", "electronic", "hip-hop", "rnb", "cinema", "ambient", "metal", "funk" };
    std::vector<std::string> present;
    for (int i = 0; i < lib.styles.size(); ++i)
    {
        const auto& c = lib.styles.names.category[(size_t) i];
        if (! c.empty() && c != "general" && std::find (present.begin(), present.end(), c) == present.end())
            present.push_back (c);
    }
    std::vector<Genre> out;
    for (const auto* p : preferred)
        if (const auto it = std::find (present.begin(), present.end(), p); it != present.end())
            out.push_back ({ *it, genreLabel (*it) });
    for (const auto& c : present)
        if (std::none_of (out.begin(), out.end(), [&] (const Genre& g) { return g.id == c; }))
            out.push_back ({ c, genreLabel (c) });
    return out;
}

/** Which folders of `data/progressions` a genre takes its chords from (provisional, a genre with no folder of its own reads the nearest one). */
inline std::vector<std::string> progressionFolders (const std::string& genre)
{
    static const std::pair<const char*, const char*> table[] = {
        { "pop", "pop" },       { "rock", "rock" },       { "electronic", "electronic" }, { "house", "electronic" },   { "techno", "electronic" },
        { "metal", "metal" },   { "hip-hop", "soul-funk" }, { "rnb", "soul-funk" },       { "funk", "soul-funk" },       { "lofi", "soul-funk" },
        { "cinema", "cinema" }, { "ambient", "cinema" },  { "latin", "latin" },           { "reggae", "latin" },         { "country", "folk-country" },
        { "folk", "folk-country" } };
    std::vector<std::string> out;
    for (const auto& [g, folder] : table)
        if (genre == g)
            out.emplace_back (folder);
    return out;
}

/** The three progressions of the song (verses, choruses, bridges), as indices into the library's table: of the genre's folders, those that fit the key; if none
    does, any of the folders; if there are none, any. The seed moves where the list starts. -1 only when the library has no progression. */
inline std::array<int, 3> pickProgressions (const Library& lib, const std::string& genre, int mode, uint32_t seed)
{
    const auto folders = progressionFolders (genre);
    std::vector<int> fits, inFolder, any;
    for (int i = 0; i < lib.progressions.size(); ++i)
    {
        const auto& p = lib.progressions.items[(size_t) i];
        if (p.length < 1)
            continue;
        any.push_back (i);
        if (std::find (folders.begin(), folders.end(), lib.progressions.names.category[(size_t) i]) == folders.end())
            continue;
        inFolder.push_back (i);
        if (progressionFitsKey (p, lib.qualities, mode))
            fits.push_back (i);
    }
    const auto& pool = ! fits.empty() ? fits : ! inFolder.empty() ? inFolder : any;
    if (pool.empty())
        return { -1, -1, -1 };
    const size_t n = pool.size(), start = seed % n;
    return { pool[start % n], pool[(start + 1) % n], pool[(start + 2) % n] };
}

/** The styles a track of `role` can take, those of the genre first (indices into the library's table). */
inline std::vector<int> styleChoices (const Library& lib, roles::TrackRole role, const std::string& genre)
{
    const int kind = roles::figureKindIndex (roles::specOf (role).figureKind);
    std::vector<int> own, others;
    for (int i = 0; kind >= 0 && i < lib.styles.size(); ++i)
        if (lib.styles.items[(size_t) i].kind == kind)
            (lib.styles.names.category[(size_t) i] == genre ? own : others).push_back (i);
    own.insert (own.end(), others.begin(), others.end());
    return own;
}

/** The band the sheet opens with: Chords, Bass and Lead on, Arp and Pad off, each with the style the genre picks for it (the sheet changes them). */
inline std::vector<Pick> defaultBand (const Library& lib, const std::string& genre)
{
    std::vector<Pick> out;
    for (const auto role : { roles::TrackRole::Chords, roles::TrackRole::Bass, roles::TrackRole::Lead, roles::TrackRole::Arp, roles::TrackRole::Pad })
    {
        Pick p;
        p.role = role;
        p.on = role == roles::TrackRole::Chords || role == roles::TrackRole::Bass || role == roles::TrackRole::Lead;
        if (const int si = roles::pickStyleForRole (lib, role, genre); si >= 0)
            p.styleId = lib.styles.names.id[(size_t) si];
        out.push_back (p);
    }
    return out;
}

inline std::string keyText (int root, int mode)
{
    const std::string tonic = tonicName (root, mode);
    if (mode == 0)
        return tonic + " major";
    if (mode == 1)
        return tonic + " minor";
    return tonic + " " + scaleDef (mode).name;
}

inline int energyOfSong (songstructure::Energy e) noexcept { return e == songstructure::Energy::calm ? 2 : e == songstructure::Energy::high ? 4 : 3; }

/** "Creates 7 parts × 3 tracks in C minor, Electronic, Medium energy". */
inline std::string summary (const Choice& c)
{
    int tracks = 0;
    for (const auto& p : c.band)
        tracks += p.on ? 1 : 0;
    const auto& s = songstructure::at (c.structure);
    return "Creates " + songstructure::partsText (s.size()) + " \xc3\x97 " + std::to_string (tracks) + (tracks == 1 ? " track" : " tracks") + " in " + keyText (c.root, c.mode)
           + ", " + genreLabel (c.genre) + ", " + songstructure::energyName (c.energy) + " energy";
}

/** The song of the choices, or nothing when no track is on or the library has no progression to start from. */
inline std::optional<Built> build (const Choice& c, const Library& lib)
{
    const auto& structure = songstructure::at (c.structure);
    const int parts = std::clamp (structure.size(), 1, kPatterns);
    const auto progs = pickProgressions (lib, c.genre, c.mode, c.seed);
    if (progs[0] < 0)
        return std::nullopt;

    // The harmony every track shares: a progression per kind of part, the key, the names.
    const auto harmonyOwner = newBankSnapshot();
    BankSnapshot& harmony = *harmonyOwner;
    harmony.active = 0;
    for (int i = 0; i < parts; ++i)
    {
        const auto& part = structure.parts[(size_t) i];
        const int slot = part.kind == songbar::Kind::chorus ? 1 : part.kind == songbar::Kind::other ? 2 : 0;
        const int prog = progs[(size_t) slot] >= 0 ? progs[(size_t) slot] : progs[0];
        Snapshot pat = Pattern::emptySnapshot();
        pat.root = c.root;
        pat.mode = c.mode;
        applyProgressionCells (pat, lib.progressions.items[(size_t) prog]);
        harmony.patterns[(size_t) i] = pat;
        harmony.names[(size_t) i] = part.name;
    }

    Built out;
    for (int i = 0; i < parts; ++i)
        out.partNames.emplace_back (structure.parts[(size_t) i].name);
    out.name = genreLabel (c.genre) + " in " + keyText (c.root, c.mode);
    out.energy = energyOfSong (c.energy);

    SongInfo info;
    info.name = out.name;
    info.tags = { c.genre };
    info.energy = out.energy;
    info.bpm = c.bpm >= 30 && c.bpm <= 300 ? c.bpm : 0;

    juce::String text;
    int made = 0;
    for (const auto& pick : c.band)
    {
        if (! pick.on)
            continue;
        roles::RolePlan plan;
        plan.styleId = pick.styleId;
        plan.seedBase = (c.seed % 1000000u) * 64u + (uint32_t) made * 16u + 1u; // a recipe's seed is at most 2^31 - 1
        for (int i = 0; i < parts; ++i)
            plan.x[(size_t) i] = songstructure::densityOf (c.energy, structure.parts[(size_t) i].intensity);
        const std::string trackName = roles::specOf (pick.role).name;

        if (made == 0)
        {
            std::array<std::string, kPatterns> chords, keys;
            const std::unique_ptr<BankSnapshot> bank (new BankSnapshot (roles::roleBank (harmony, parts, pick.role, lib, c.genre, &plan, chords, keys)));
            auto base = juce::JSON::parse (writeSongFile (juce::var(), trackName, false, *bank, lib, chords, keys));
            if (! preset::isJsonObject (base))
                return std::nullopt;
            applySongInfo (base, info);
            text = juce::JSON::toString (base, false);
        }
        else
        {
            const auto next = roles::addTrackWithRole (juce::JSON::parse (text), trackName, pick.role, lib, c.genre, &plan);
            if (! next)
                return std::nullopt;
            text = *next;
        }
        out.trackNames.push_back (trackName);
        ++made;
    }
    if (made == 0)
        return std::nullopt;
    out.text = text;
    return out;
}
} // namespace casal::newsong
