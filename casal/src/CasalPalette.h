#pragma once

// Chord Palette pure model: generates the 4 tabs (In key, Color, Borrowed, Next) from the active pattern's key,
// chord lane and quality table. Message thread only (allocates std::vector / std::string). Reuses CasalSpelling.h,
// CasalChords.h and CasalChordAnalysis.h  with no hardcoded chord-table indices.
#include "CasalChordAnalysis.h"
#include "CasalChords.h"
#include "CasalPattern.h"
#include "CasalSpelling.h"

#include <algorithm>
#include <string>
#include <vector>

namespace casal::palette
{

enum class Tab
{
    InKey = 0,
    Color,
    Borrowed,
    Next,
    Count
};

inline constexpr int kNumTabs = static_cast<int> (Tab::Count);

inline const char* tabLabel (Tab tab) noexcept
{
    switch (tab)
    {
        case Tab::InKey:    return "In key";
        case Tab::Color:    return "Color";
        case Tab::Borrowed: return "Borrowed";
        case Tab::Next:     return "Next";
        default:            return "";
    }
}

struct Card
{
    std::string roman;    // "I", "ii", "bVII", "V7/vi" ...
    std::string name;     // "C", "Dm", "Bb", "E7" ...
    std::string hint;     // short contextual badge ("tonic", "maj7", "modal", "resolves" ...)
    int degree = 0;       // 0..11 diatonic scale degree, or 12..23 chromatic offset
    int quality = 0;      // 0 = Auto, 1..N = quality table index + 1
    bool borrowed = false;
    bool current = false; // true when this card matches the anchor chord in the lane
};

namespace detail
{

inline int clampAnchor (const Snapshot& snap, int selectedCell) noexcept
{
    const int len = std::clamp (snap.chordLength, 1, kMaxChords);
    if (selectedCell >= 0 && selectedCell < len)
        return selectedCell;
    return len - 1;
}

inline void appendUnique (std::vector<Card>& out, Card card)
{
    for (const auto& existing : out)
        if (existing.degree == card.degree && existing.quality == card.quality)
            return;
    out.push_back (std::move (card));
}

inline Card makeCard (const Snapshot& snap, const QualityTable& qualities,
                      int degree, int quality, std::string hint,
                      bool borrowed, int anchorDegree, int anchorQuality,
                      const std::string& romanOverride = {})
{
    const bool flats = prefersFlats (snap.root, snap.mode);
    const auto lbl = chordLabel (qualities, snap.root, snap.mode, degree, quality, snap.harmonize, snap.shape, flats);
    Card c;
    c.roman = romanOverride.empty() ? lbl.roman : romanOverride;
    c.name = lbl.name;
    c.hint = std::move (hint);
    c.degree = degree;
    c.quality = quality;
    c.borrowed = borrowed || isChromaticDegree (degree);
    c.current = (degree == anchorDegree && quality == anchorQuality);
    return c;
}

} // namespace detail

inline std::vector<Card> buildTab (Tab tab, const Snapshot& snap, const QualityTable& qualities, int selectedCell = -1)
{
    std::vector<Card> out;
    const int anchor = detail::clampAnchor (snap, selectedCell);
    const int anchorDegree = snap.chordDegree[(size_t) anchor];
    const int anchorQuality = snap.chordQuality[(size_t) anchor];
    const auto& sc = scaleDef (snap.mode);
    const int scaleDegrees = std::min (sc.size, kMaxChordDegree + 1);

    if (tab == Tab::InKey)
    {
        static const char* const kSevenRoles[7] = { "tonic", "pre-dom", "mediant", "subdom", "dominant", "relative", "leading" };
        for (int d = 0; d < scaleDegrees; ++d)
        {
            const std::string hint = (scaleDegrees == 7) ? kSevenRoles[d] : "";
            detail::appendUnique (out, detail::makeCard (snap, qualities, d, 0, hint, false, anchorDegree, anchorQuality));
        }
        return out;
    }

    if (tab == Tab::Color)
    {
        const auto shapes = qualities.shapes();
        const auto resolved = resolveChord (shapes, snap.root, snap.mode, anchorDegree, anchorQuality, snap.harmonize, snap.shape);
        const bool isMinor = resolved.count > 1 && resolved.offset[1] == 3;
        const bool isDim = isMinor && resolved.count > 2 && resolved.offset[2] == 6;

        if (! isChromaticDegree (anchorDegree))
            detail::appendUnique (out, detail::makeCard (snap, qualities, anchorDegree, 0, "in key", false, anchorDegree, anchorQuality));

        static const char* const kMinorIds[] = { "min", "m7", "m9", "madd9", "m6", "m11", "sus2", "sus4", "mmaj7", "power" };
        static const char* const kDimIds[]   = { "dim", "m7b5", "dim7", "min", "m7", "7" };
        static const char* const kMajorIds[] = { "maj", "maj7", "add9", "maj9", "6", "7", "9", "sus2", "sus4", "7sus4", "power", "aug" };

        const char* const* list = isDim ? kDimIds : (isMinor ? kMinorIds : kMajorIds);
        const size_t listLen = isDim ? std::size (kDimIds) : (isMinor ? std::size (kMinorIds) : std::size (kMajorIds));

        for (size_t i = 0; i < listLen; ++i)
        {
            const int qi = qualities.indexOf (list[i]);
            if (qi < 0)
                continue;
            detail::appendUnique (out, detail::makeCard (snap, qualities, anchorDegree, qi + 1,
                                                         qualities.items[(size_t) qi].name,
                                                         isChromaticDegree (anchorDegree),
                                                         anchorDegree, anchorQuality));
        }
        return out;
    }

    if (tab == Tab::Borrowed)
    {
        const auto opts = analysis::borrowedMenuOptions (snap, anchor, qualities);
        for (const auto& opt : opts)
        {
            detail::appendUnique (out, detail::makeCard (snap, qualities, opt.degree, opt.quality,
                                                         opt.secondary ? "secondary" : "modal",
                                                         true, anchorDegree, anchorQuality, opt.roman));
        }
        return out;
    }

    // Tab::Next — functional continuations from the anchor chord (plus dominant resolution & C71 substitutions).
    const auto shapes = qualities.shapes();
    const auto anchorChord = resolveChord (shapes, snap.root, snap.mode, anchorDegree, anchorQuality, snap.harmonize, snap.shape);
    const int anchorSemi = ((chordRootSemitones (snap.mode, anchorDegree) % 12) + 12) % 12;
    const bool isDom7 = anchorChord.count >= 4 && anchorChord.offset[1] == 4 && anchorChord.offset[2] == 7 && anchorChord.offset[3] == 10;
    const int domQ = qualities.indexOf ("7") + 1;
    const int majQ = qualities.indexOf ("maj") + 1;
    const int minQ = qualities.indexOf ("min") + 1;

    // 1) If the anchor is a dominant 7th, prioritize its natural resolution down a fifth and tritone resolution down a half-step.
    if (isDom7)
    {
        const int fifthDown = analysis::detail::degreeOrChromatic (snap.mode, (anchorSemi + 5) % 12);
        detail::appendUnique (out, detail::makeCard (snap, qualities, fifthDown, 0, "resolves", isChromaticDegree (fifthDown), anchorDegree, anchorQuality));

        const int halfDown = analysis::detail::degreeOrChromatic (snap.mode, (anchorSemi + 11) % 12);
        detail::appendUnique (out, detail::makeCard (snap, qualities, halfDown, 0, "subV res", isChromaticDegree (halfDown), anchorDegree, anchorQuality));
    }

    // 2) Functional next degrees for 7-note scales.
    if (scaleDegrees == 7 && ! isChromaticDegree (anchorDegree))
    {
        struct NextRule { int deg; const char* hint; };
        static const NextRule kTable[7][5] = {
            { { 3, "subdom" }, { 4, "dominant" }, { 5, "relative" }, { 1, "pre-dom" }, { 2, "mediant" } },  // from I
            { { 4, "cadence" }, { 6, "leading" }, { 3, "subdom" }, { 0, "tonic" }, { 5, "relative" } },     // from ii
            { { 5, "circle 5th" }, { 3, "step up" }, { 1, "pre-dom" }, { 4, "dominant" }, { 0, "tonic" } }, // from iii
            { { 4, "cadence" }, { 0, "plagal" }, { 1, "pre-dom" }, { 5, "relative" }, { 6, "leading" } },   // from IV
            { { 0, "resolve" }, { 5, "deceptive" }, { 3, "retrogression" }, { 2, "mediant" }, { 1, "pre-dom" } }, // from V
            { { 3, "pop move" }, { 1, "circle 5th" }, { 4, "dominant" }, { 0, "tonic" }, { 2, "mediant" } }, // from vi
            { { 0, "resolve" }, { 2, "mediant" }, { 5, "relative" }, { 4, "dominant" }, { 3, "subdom" } },  // from vii
        };
        const int d = anchorDegree % 7;
        for (const auto& rule : kTable[d])
            detail::appendUnique (out, detail::makeCard (snap, qualities, rule.deg, 0, rule.hint, false, anchorDegree, anchorQuality));

        // Common borrowed color continuations from IV (minor iv) and I/vi (bVII).
        if (d == 3 && minQ > 0 && ! analysis::detail::isDiatonicTriad (snap.mode, 5, true))
        {
            const int ivDeg = analysis::detail::degreeOrChromatic (snap.mode, 5);
            detail::appendUnique (out, detail::makeCard (snap, qualities, ivDeg, minQ, "borrowed", true, anchorDegree, anchorQuality, "iv"));
        }
        if ((d == 0 || d == 5 || d == 3) && majQ > 0 && ! analysis::detail::isDiatonicTriad (snap.mode, 10, false))
        {
            const int b7Deg = analysis::detail::degreeOrChromatic (snap.mode, 10);
            detail::appendUnique (out, detail::makeCard (snap, qualities, b7Deg, majQ, "borrowed", true, anchorDegree, anchorQuality, "bVII"));
        }
        if (d == 1 && domQ > 0)
            detail::appendUnique (out, detail::makeCard (snap, qualities, 4, domQ, "V7 cadence", false, anchorDegree, anchorQuality));
    }
    else
    {
        // Chromatic anchor or non-7-note scale: resolve to tonic, fourth, fifth, or remaining scale degrees.
        detail::appendUnique (out, detail::makeCard (snap, qualities, 0, 0, "tonic", false, anchorDegree, anchorQuality));
        for (int d = 1; d < scaleDegrees && (int) out.size() < 7; ++d)
            if (d != anchorDegree)
                detail::appendUnique (out, detail::makeCard (snap, qualities, d, 0, "in key", false, anchorDegree, anchorQuality));
    }

    // 3) Append contextual C71 substitutions (up to 10 cards total so the row stays tidy and musical).
    const auto subs = analysis::substitutions (snap, anchor, qualities);
    for (const auto& sub : subs)
    {
        if (out.size() >= 10)
            break;
        const auto colon = sub.label.find (':');
        const std::string shortHint = colon != std::string::npos ? sub.label.substr (0, colon) : "suggest";
        detail::appendUnique (out, detail::makeCard (snap, qualities, sub.degree, sub.quality, shortHint, sub.borrowed, anchorDegree, anchorQuality));
    }

    return out;
}

} // namespace casal::palette
