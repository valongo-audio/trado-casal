#pragma once

// Role-based track creation: creates a preconfigured musical track (Chords, Bass, Arp, Lead, Pad, Empty)
// inside a song working copy while preserving the song's common parts, keys and chord lanes, and embedding any
// chosen style/voice blocks portably via writeSongFile. Message thread only.
#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalSong.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>

namespace casal::roles
{

enum class TrackRole
{
    Chords = 0,
    Bass,
    Arp,
    Lead,
    Pad,
    Empty,
    Count
};

inline constexpr int kNumRoles = static_cast<int> (TrackRole::Count);

struct RoleSpec
{
    TrackRole role;
    const char* name;        // default track name ("Chords", "Bass", "Arp", "Lead", "Pad", "Track")
    const char* menuLabel;   // menu title ("Chords", "Bass", "Arp", "Lead", "Pad", "Empty")
    const char* description; // short hint shown in menus
    const char* figureKind;  // kFigureKinds name ("chords", "bass", "arpeggio", "melody", "pad", "")
    int playAs;              // PlayChords / PlayArpeggio / PlayNotes
    int registerLow;
    int registerHigh;
    int octaveCell;          // 2 = neutral (0 oct), 1 = -1 oct
    bool voiceLeading;
};

inline const RoleSpec& specOf (TrackRole role) noexcept
{
    static constexpr RoleSpec kSpecs[kNumRoles] = {
        { TrackRole::Chords, "Chords", "Chords", "Full voicings, smooth changes (C2-C4)",    "chords",   PlayChords,   48, 72, 2, true  },
        { TrackRole::Bass,   "Bass",   "Bass",   "Low root/chord bassline (C1-C3, -1 oct)",  "bass",     PlayArpeggio, 36, 60, 1, false },
        { TrackRole::Arp,    "Arp",    "Arp",    "Chord-following arpeggio (C2-C5)",         "arpeggio", PlayArpeggio, 48, 84, 2, false },
        { TrackRole::Lead,   "Lead",   "Lead",   "Scale melody line (C3-C5)",                "melody",   PlayNotes,    60, 84, 2, false },
        { TrackRole::Pad,    "Pad",    "Pad",    "Sustained chord pad (C2-C4)",              "pad",      PlayChords,   48, 72, 2, true  },
        { TrackRole::Empty,  "Track",  "Empty",  "Blank track sharing the song's chords",    "",         PlayArpeggio, 48, 72, 2, false },
    };
    const int idx = std::clamp (static_cast<int> (role), 0, kNumRoles - 1);
    return kSpecs[idx];
}

// Infers a visual role from a track's name or PlayAs (used for Band Strip badges/colors).
inline TrackRole inferRole (const std::string& trackName, int playAs)
{
    std::string low = trackName;
    for (auto& c : low)
        c = (char) std::tolower ((unsigned char) c);
    if (low.find ("bass") != std::string::npos || low.find ("sub") != std::string::npos)
        return TrackRole::Bass;
    if (low.find ("arp") != std::string::npos || low.find ("pluck") != std::string::npos)
        return TrackRole::Arp;
    if (low.find ("pad") != std::string::npos || low.find ("string") != std::string::npos)
        return TrackRole::Pad;
    if (low.find ("lead") != std::string::npos || low.find ("melod") != std::string::npos || low.find ("riff") != std::string::npos || low.find ("synth") != std::string::npos)
        return TrackRole::Lead;
    if (low.find ("chord") != std::string::npos || low.find ("piano") != std::string::npos || low.find ("keys") != std::string::npos || low.find ("guitar") != std::string::npos)
        return TrackRole::Chords;
    if (playAs == PlayChords)
        return TrackRole::Chords;
    if (playAs == PlayNotes)
        return TrackRole::Lead;
    return TrackRole::Arp;
}

inline int figureKindIndex (const char* kindName) noexcept
{
    if (kindName == nullptr || kindName[0] == '\0')
        return -1;
    for (int k = 0; k < kNumFigureKinds; ++k)
        if (std::string (kFigureKinds[k]) == kindName)
            return k;
    return -1;
}

// Picks a compatible style from `lib.styles` for `role`, preferring `preferredGenre` when available.
inline int pickStyleForRole (const Library& lib, TrackRole role, const std::string& preferredGenre = {})
{
    const int targetKind = figureKindIndex (specOf (role).figureKind);
    if (targetKind < 0)
        return -1;

    int fallback = -1;
    for (int i = 0; i < lib.styles.size(); ++i)
    {
        if (lib.styles.items[(size_t) i].kind != targetKind)
            continue;
        if (fallback < 0)
            fallback = i;
        if (! preferredGenre.empty() && i < (int) lib.styles.names.category.size()
            && lib.styles.names.category[(size_t) i] == preferredGenre)
            return i;
    }
    return fallback;
}

// How a track is generated when something other than the defaults asks for it (New song, E61.6): which style (empty = the one `pickStyleForRole` chooses),
// the seed of the first part (the part `i` takes seedBase + i) and the density X and tension Y of each part (the generate pad, 0..100).
struct RolePlan
{
    std::string styleId;
    uint32_t seedBase = 1;
    std::array<int, kPatterns> x {}, y {};

    RolePlan() { x.fill (50); y.fill (50); }
};

// The bank of one track of `role` over the harmony of `templateBank` (its parts' names, keys and chord lanes): every part blank with the song's exact harmony and
// key, the role defaults on the first `usedParts`, and, when the role has a style, the style generated into each of them (as a recipe). The chord and key of
// every part are written to `syncedChords` and `syncedKeys`, for writeSongFile.
inline BankSnapshot roleBank (const BankSnapshot& templateBank, int usedParts, TrackRole role, const Library& lib, const std::string& preferredGenre, const RolePlan* plan,
                              std::array<std::string, kPatterns>& syncedChords, std::array<std::string, kPatterns>& syncedKeys)
{
    const auto blank = std::make_unique<PatternBank>(); // 120 KB: not on the stack
    BankSnapshot newBank = blank->snapshot();
    newBank.active = 0;

    const auto& spec = specOf (role);
    int styleIdx = plan != nullptr && ! plan->styleId.empty() ? lib.styles.names.indexOf (plan->styleId) : -1;
    if (styleIdx < 0)
        styleIdx = pickStyleForRole (lib, role, preferredGenre);

    for (int i = 0; i < kPatterns; ++i)
    {
        newBank.names[(size_t) i] = templateBank.names[(size_t) i];

        // Start every part blank with the song's exact common harmony and key.
        Snapshot pat = Pattern::emptySnapshot();
        const auto& src = templateBank.patterns[(size_t) i];
        pat.root = src.root;
        pat.mode = src.mode;
        pat.harmonize = src.harmonize;
        pat.shape = src.shape;
        pat.chordLength = src.chordLength;
        pat.stepsPerChord = src.stepsPerChord;
        pat.chordDegree = src.chordDegree;
        pat.chordQuality = src.chordQuality;
        pat.chordSteps = src.chordSteps;

        // Apply role defaults on active parts (leave unused slots empty).
        if (i < usedParts)
        {
            pat.voiceMode = spec.playAs == PlayChords ? VoiceChord : VoiceMono;
            pat.pitchMode[0] = spec.playAs == PlayNotes ? PitchScale : PitchChord;
            pat.registerLow = spec.registerLow;
            pat.registerHigh = spec.registerHigh;
            pat.voiceLeading = spec.voiceLeading;

            if (spec.octaveCell != laneNeutral (Octave))
            {
                pat.laneOn[Octave] = true;
                pat.length[Octave] = 1;
                pat.steps[Octave][0] = (uint8_t) spec.octaveCell;
            }

            if (role != TrackRole::Empty && styleIdx >= 0 && styleIdx < lib.styles.size())
            {
                const uint32_t seed = plan != nullptr ? plan->seedBase + (uint32_t) i : (uint32_t) (1 + i);
                const int x = plan != nullptr ? plan->x[(size_t) i] : 50, y = plan != nullptr ? plan->y[(size_t) i] : 50;
                const auto& style = lib.styles.items[(size_t) styleIdx];
                pat = generate (pat, style, lib.sources(), seed, x, y);
                // Enforce role range & PlayAs if the style didn't dictate a specific register.
                if (role == TrackRole::Bass && pat.registerHigh > 64)
                {
                    pat.registerLow = spec.registerLow;
                    pat.registerHigh = spec.registerHigh;
                }
                newBank.recipes[(size_t) i] = makeRecipe (lib.styles.names.id[(size_t) styleIdx], seed, x, y);
            }
        }

        newBank.patterns[(size_t) i] = pat;
        syncedChords[(size_t) i] = chordKey (pat);
        syncedKeys[(size_t) i] = keyKey (pat);
    }
    return newBank;
}

// Adds a new track named `trackName` configured for `role` into `base` (a `.casalsong` JSON object).
// Preserves all common parts (names, keys, chord lanes) and writes portable blocks via writeSongFile.
inline std::optional<juce::String> addTrackWithRole (const juce::var& base,
                                                     const std::string& trackName,
                                                     TrackRole role,
                                                     const Library& lib,
                                                     const std::string& preferredGenre = {},
                                                     const RolePlan* plan = nullptr)
{
    if (trackName.empty() || ! validPartName (trackName))
        return std::nullopt;

    const auto loaded = readSongFile (juce::JSON::toString (base, false));
    if (! loaded || loaded->tracks.empty() || (int) loaded->tracks.size() >= kMaxTracks)
        return std::nullopt;
    if (loaded->trackIndex (trackName) >= 0)
        return std::nullopt;

    // Start from the song's common parts/names/harmony using track 0 as the harmonic template.
    const std::unique_ptr<BankSnapshot> templateBank (new BankSnapshot (instanceBank (*loaded, 0)));
    const int usedParts = std::clamp (songPartCount (*loaded), 1, kPatterns);

    std::array<std::string, kPatterns> syncedChords, syncedKeys;
    const std::unique_ptr<BankSnapshot> newBank (new BankSnapshot (roleBank (*templateBank, usedParts, role, lib, preferredGenre, plan, syncedChords, syncedKeys)));
    return writeSongFile (base, trackName, false, *newBank, lib, syncedChords, syncedKeys);
}

} // namespace casal::roles
