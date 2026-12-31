#pragma once

// Chord Palette pure model: the cards of its 3 tabs (Degrees, Borrowed, Ideas) from the active pattern's key, chord lane and quality table.
// The other types of a chord are not here: they are in its Edit row (CasalChordEdit.h). Message thread only (allocates std::vector / std::string).
// Reuses CasalSpelling.h, CasalChords.h and CasalChordAnalysis.h with no hardcoded chord-table indices.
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
    Degrees = 0,
    Borrowed,
    Ideas,
    Count
};

inline constexpr int kNumTabs = static_cast<int> (Tab::Count);

inline const char* tabLabel (Tab tab) noexcept
{
    switch (tab)
    {
        case Tab::Degrees:  return "Degrees";
        case Tab::Borrowed: return "Borrowed";
        case Tab::Ideas:    return "Ideas";
        default:            return "";
    }
}

struct Card
{
    std::string roman;    // "I", "ii", "bVII", "V7/vi" ...
    std::string name;     // "C", "Dm", "Bb", "E7" ...
    std::string hint;     // short contextual badge ("tonic", "modal", "resolves" ...)
    std::string group;    // the heading of the cards that go together ("Modal", "Instead of Eb"); "" = none. The cards of a group are consecutive
    int degree = 0;       // 0..11 diatonic scale degree, or 12..23 chromatic offset
    int quality = 0;      // 0 = Auto, 1..N = quality table index + 1
    bool borrowed = false;
    bool current = false; // true when this card matches the anchor chord in the lane
};

namespace detail
{

// What a degree of a seven-note scale does in its key. The seventh is a leading note only a semitone under the tonic; a tone under it, as in
// natural minor or Mixolydian, it is the subtonic.
inline const char* degreeRole (int mode, int degree) noexcept
{
    static const char* const kRoles[7] = { "tonic", "supertonic", "mediant", "subdominant", "dominant", "submediant", "leading" };
    const auto& sc = scaleDef (mode);
    if (sc.size != 7)
        return "";
    const int d = ((degree % 7) + 7) % 7;
    return d == 6 && sc.semis[6] != 11 ? "subtonic" : kRoles[d];
}

inline int clampAnchor (const Snapshot& snap, int selectedCell) noexcept
{
    const int len = std::clamp (snap.chordLength, 1, kMaxChords);
    if (selectedCell >= 0 && selectedCell < len)
        return selectedCell;
    return len - 1;
}

// A chord is once in its group; the same chord can be in two (what replaces this one can also follow it).
inline void appendUnique (std::vector<Card>& out, Card card)
{
    for (const auto& existing : out)
        if (existing.degree == card.degree && existing.quality == card.quality && existing.group == card.group)
            return;
    out.push_back (std::move (card));
}

inline Card makeCard (const Snapshot& snap, const QualityTable& qualities,
                      int degree, int quality, std::string hint,
                      bool borrowed, int anchorDegree, int anchorQuality,
                      const std::string& romanOverride = {}, std::string group = {})
{
    const bool flats = prefersFlats (snap.root, snap.mode);
    const auto lbl = chordLabel (qualities, snap.root, snap.mode, degree, quality, snap.harmonize, snap.shape, flats);
    Card c;
    c.roman = romanOverride.empty() ? lbl.roman : romanOverride;
    c.name = lbl.name;
    c.hint = std::move (hint);
    c.group = std::move (group);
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

    if (tab == Tab::Degrees)
    {
        for (int d = 0; d < scaleDegrees; ++d)
            detail::appendUnique (out, detail::makeCard (snap, qualities, d, 0, detail::degreeRole (snap.mode, d), false, anchorDegree, anchorQuality));
        return out;
    }

    const bool flats = prefersFlats (snap.root, snap.mode);
    if (tab == Tab::Borrowed)
    {
        const auto opts = analysis::borrowedMenuOptions (snap, anchor, qualities);
        const int next = (anchor + 1) % std::clamp (snap.chordLength, 1, kMaxChords);
        const auto toNext = "/" + chordLabel (qualities, snap.root, snap.mode, snap.chordDegree[(size_t) next], 0, Diatonic, 0, flats).roman;
        const auto leadsToNext = [&] (const std::string& roman)
        {
            return next != anchor && roman.size() > toNext.size() && roman.compare (roman.size() - toNext.size(), toNext.size(), toNext) == 0;
        };
        for (const auto& opt : opts)
            detail::appendUnique (out, detail::makeCard (snap, qualities, opt.degree, opt.quality,
                                                         ! opt.secondary ? "modal" : leadsToNext (opt.roman) ? "to next" : "secondary",
                                                         true, anchorDegree, anchorQuality, opt.roman, opt.secondary ? "Secondary" : "Modal"));
        return out;
    }

    // Tab::Ideas: what can take the place of the anchor chord (the C71 substitutions), then what can follow it.
    const auto anchorName = chordLabel (qualities, snap.root, snap.mode, anchorDegree, anchorQuality, snap.harmonize, snap.shape, flats).name;
    const std::string instead = "Instead of " + anchorName, after = "After " + anchorName;
    for (const auto& sub : analysis::substitutions (snap, anchor, qualities))
    {
        const auto why = sub.label.substr (0, sub.label.find (':'));
        const char* hint = why == "Same function" ? "same function" : why == "Seventh" ? "seventh" : why == "Dominant of the next chord" ? "dom. of next"
                         : why == "Tritone sub of next (subV7)" ? "tritone of next" : why == "Tritone substitution (subV7)" ? "tritone sub" : "borrowed";
        detail::appendUnique (out, detail::makeCard (snap, qualities, sub.degree, sub.quality, hint, sub.borrowed, anchorDegree, anchorQuality, {}, instead));
    }

    const auto shapes = qualities.shapes();
    const auto anchorChord = resolveChord (shapes, snap.root, snap.mode, anchorDegree, anchorQuality, snap.harmonize, snap.shape);
    const int anchorSemi = ((chordRootSemitones (snap.mode, anchorDegree) % 12) + 12) % 12;
    const bool isDom7 = anchorChord.count >= 4 && anchorChord.offset[1] == 4 && anchorChord.offset[2] == 7 && anchorChord.offset[3] == 10;
    const int domQ = qualities.indexOf ("7") + 1;
    const int majQ = qualities.indexOf ("maj") + 1;
    const int minQ = qualities.indexOf ("min") + 1;
    const auto follow = [&] (int degree, int quality, const char* hint, bool borrowed, const std::string& roman = {})
    {
        detail::appendUnique (out, detail::makeCard (snap, qualities, degree, quality, hint, borrowed, anchorDegree, anchorQuality, roman, after));
    };

    // 1) If the anchor is a dominant 7th, prioritize its natural resolution down a fifth and tritone resolution down a half-step.
    if (isDom7)
    {
        const int fifthDown = analysis::detail::degreeOrChromatic (snap.mode, (anchorSemi + 5) % 12);
        follow (fifthDown, 0, "resolves", isChromaticDegree (fifthDown));

        const int halfDown = analysis::detail::degreeOrChromatic (snap.mode, (anchorSemi + 11) % 12);
        follow (halfDown, 0, "subV res", isChromaticDegree (halfDown));
    }

    // 2) Functional next degrees for 7-note scales.
    if (scaleDegrees == 7 && ! isChromaticDegree (anchorDegree))
    {
        struct NextRule { int deg; const char* hint; }; // no hint = the role of the degree in the scale
        static const NextRule kTable[7][5] = {
            { { 3, nullptr }, { 4, nullptr }, { 5, nullptr }, { 1, nullptr }, { 2, nullptr } },  // from I
            { { 4, "cadence" }, { 6, nullptr }, { 3, nullptr }, { 0, nullptr }, { 5, nullptr } },     // from ii
            { { 5, "circle 5th" }, { 3, "step up" }, { 1, nullptr }, { 4, nullptr }, { 0, nullptr } }, // from iii
            { { 4, "cadence" }, { 0, "plagal" }, { 1, nullptr }, { 5, nullptr }, { 6, nullptr } },   // from IV
            { { 0, "resolve" }, { 5, "deceptive" }, { 3, "retro" }, { 2, nullptr }, { 1, nullptr } }, // from V
            { { 3, "pop move" }, { 1, "circle 5th" }, { 4, nullptr }, { 0, nullptr }, { 2, nullptr } }, // from vi
            { { 0, "resolve" }, { 2, nullptr }, { 5, nullptr }, { 4, nullptr }, { 3, nullptr } },  // from vii
        };
        const int d = anchorDegree % 7;
        for (const auto& rule : kTable[d])
            follow (rule.deg, 0, rule.hint != nullptr ? rule.hint : rule.deg == 1 ? "pre-dom" : detail::degreeRole (snap.mode, rule.deg), false);

        // Common borrowed color continuations from IV (minor iv) and I/vi (bVII).
        if (d == 3 && minQ > 0 && ! analysis::detail::isDiatonicTriad (snap.mode, 5, true))
        {
            const int ivDeg = analysis::detail::degreeOrChromatic (snap.mode, 5);
            follow (ivDeg, minQ, "borrowed", true, "iv");
        }
        if ((d == 0 || d == 5 || d == 3) && majQ > 0 && ! analysis::detail::isDiatonicTriad (snap.mode, 10, false))
        {
            const int b7Deg = analysis::detail::degreeOrChromatic (snap.mode, 10);
            follow (b7Deg, majQ, "borrowed", true, "bVII");
        }
        if (d == 1 && domQ > 0)
            follow (4, domQ, "V7 cadence", false);
    }
    else
    {
        // Chromatic anchor or non-7-note scale: resolve to tonic, fourth, fifth, or remaining scale degrees.
        follow (0, 0, "tonic", false);
        for (int d = 1; d < std::min (scaleDegrees, 8); ++d)
            if (d != anchorDegree)
                follow (d, 0, "in key", false);
    }

    return out;
}

} // namespace casal::palette
