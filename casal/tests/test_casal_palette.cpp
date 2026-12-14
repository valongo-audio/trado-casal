#include "check.h"

#include "CasalPalette.h"

TEST (casal_palette_in_key_covers_all_scales_with_proper_spelling)
{
    const auto& q = casal::factoryQualities();

    // C major: 7 diatonic triads C, Dm, Em, F, G, Am, B°.
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0; // C
    s.mode = 0; // Major
    const auto cMaj = casal::palette::buildTab (casal::palette::Tab::InKey, s, q, 0);
    CHECK (cMaj.size() == 7);
    CHECK (cMaj[0].roman == "I" && cMaj[0].name == "C" && ! cMaj[0].borrowed);
    CHECK (cMaj[1].roman == "ii" && cMaj[1].name == "Dm");
    CHECK (cMaj[4].roman == "V" && cMaj[4].name == "G");
    CHECK (cMaj[5].roman == "vi" && cMaj[5].name == "Am");

    // C minor (prefers flats): Eb, Ab, Bb (not D#, G#, A#).
    s.root = 0; // C
    s.mode = 1; // Natural minor
    const auto cMin = casal::palette::buildTab (casal::palette::Tab::InKey, s, q, 0);
    CHECK (cMin.size() == 7);
    CHECK (cMin[2].name == "Eb");
    CHECK (cMin[5].name == "Ab");
    CHECK (cMin[6].name == "Bb");

    // Every factory scale mode builds non-empty unique cards without crashing.
    for (int mode = 0; mode < casal::kNumModes; ++mode)
    {
        s.mode = mode;
        const auto cards = casal::palette::buildTab (casal::palette::Tab::InKey, s, q, 0);
        CHECK (! cards.empty());
        CHECK ((int) cards.size() == std::min (casal::scaleDef (mode).size, casal::kMaxChordDegree + 1));
    }
}

TEST (casal_palette_color_adapts_to_major_and_minor_anchor)
{
    const auto& q = casal::factoryQualities();
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0; // C
    s.mode = 0; // Major
    s.chordLength = 2;
    s.chordDegree[0] = 0; s.chordQuality[0] = 0; // C (major)
    s.chordDegree[1] = 1; s.chordQuality[1] = 0; // Dm (minor)

    const auto majorColors = casal::palette::buildTab (casal::palette::Tab::Color, s, q, 0);
    CHECK (majorColors.size() >= 6);
    bool hasMaj7 = false, hasSus4 = false;
    for (const auto& c : majorColors)
    {
        CHECK (c.degree == 0);
        if (c.name == "Cmaj7") hasMaj7 = true;
        if (c.name == "Csus4") hasSus4 = true;
    }
    CHECK (hasMaj7 && hasSus4);

    const auto minorColors = casal::palette::buildTab (casal::palette::Tab::Color, s, q, 1);
    CHECK (minorColors.size() >= 6);
    bool hasM7 = false, hasM9 = false;
    for (const auto& c : minorColors)
    {
        CHECK (c.degree == 1);
        if (c.name == "Dm7") hasM7 = true;
        if (c.name == "Dm9") hasM9 = true;
    }
    CHECK (hasM7 && hasM9);
}

TEST (casal_palette_borrowed_exposes_modal_interchange_and_secondary_dominants)
{
    const auto& q = casal::factoryQualities();
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0; // C
    s.mode = 0; // Major
    s.chordLength = 4;
    s.chordDegree[0] = 0; s.chordDegree[1] = 5; s.chordDegree[2] = 3; s.chordDegree[3] = 4;

    const auto cards = casal::palette::buildTab (casal::palette::Tab::Borrowed, s, q, 0);
    CHECK (! cards.empty());
    bool hasBvii = false, hasIv = false, hasSecondary = false;
    for (const auto& c : cards)
    {
        CHECK (c.borrowed);
        if (c.roman == "bVII" && c.name == "Bb") hasBvii = true;
        if (c.roman == "iv" && c.name == "Fm") hasIv = true;
        if (c.hint == "secondary") hasSecondary = true;
    }
    CHECK (hasBvii && hasIv && hasSecondary);
}

TEST (casal_palette_next_suggests_functional_continuations_and_dominant_resolution)
{
    const auto& q = casal::factoryQualities();
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0; // C
    s.mode = 0; // Major
    s.chordLength = 2;
    s.chordDegree[0] = 4; s.chordQuality[0] = q.indexOf ("7") + 1; // G7
    s.chordDegree[1] = 1; s.chordQuality[1] = 0;                   // Dm

    // From G7, C (tonic I) must be suggested first as resolution.
    const auto afterG7 = casal::palette::buildTab (casal::palette::Tab::Next, s, q, 0);
    CHECK (! afterG7.empty());
    CHECK (afterG7[0].degree == 0 && afterG7[0].name == "C");

    // From Dm (default last chord when selectedCell = -1), G (V) must appear near the top.
    const auto afterDm = casal::palette::buildTab (casal::palette::Tab::Next, s, q, -1);
    CHECK (! afterDm.empty());
    bool hasG = false;
    for (const auto& c : afterDm)
        if (c.degree == 4)
            hasG = true;
    CHECK (hasG);
}
