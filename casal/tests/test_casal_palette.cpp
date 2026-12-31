#include "check.h"

#include "CasalPalette.h"

#include <algorithm>

TEST (casal_palette_degrees_cover_all_scales_with_proper_spelling)
{
    const auto& q = casal::factoryQualities();

    // C major: 7 diatonic triads C, Dm, Em, F, G, Am, B°.
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0; // C
    s.mode = 0; // Major
    const auto cMaj = casal::palette::buildTab (casal::palette::Tab::Degrees, s, q, 0);
    CHECK (cMaj.size() == 7);
    CHECK (cMaj[0].roman == "I" && cMaj[0].name == "C" && ! cMaj[0].borrowed);
    CHECK (cMaj[1].roman == "ii" && cMaj[1].name == "Dm");
    CHECK (cMaj[4].roman == "V" && cMaj[4].name == "G");
    CHECK (cMaj[5].roman == "vi" && cMaj[5].name == "Am");

    // C minor (prefers flats): Eb, Ab, Bb (not D#, G#, A#).
    s.root = 0; // C
    s.mode = 1; // Natural minor
    const auto cMin = casal::palette::buildTab (casal::palette::Tab::Degrees, s, q, 0);
    CHECK (cMin.size() == 7);
    CHECK (cMin[2].name == "Eb" && cMin[2].roman == "bIII"); // the numerals as the progressions write them
    CHECK (cMin[5].name == "Ab" && cMin[5].roman == "bVI");
    CHECK (cMin[6].name == "Bb" && cMin[6].roman == "bVII");

    // Every factory scale mode builds non-empty unique cards without crashing.
    for (int mode = 0; mode < casal::kNumModes; ++mode)
    {
        s.mode = mode;
        const auto cards = casal::palette::buildTab (casal::palette::Tab::Degrees, s, q, 0);
        CHECK (! cards.empty());
        CHECK ((int) cards.size() == std::min (casal::scaleDef (mode).size, casal::kMaxChordDegree + 1));
    }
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

TEST (casal_palette_ideas_suggest_functional_continuations_and_dominant_resolution)
{
    const auto& q = casal::factoryQualities();
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0; // C
    s.mode = 0; // Major
    s.chordLength = 2;
    s.chordDegree[0] = 4; s.chordQuality[0] = q.indexOf ("7") + 1; // G7
    s.chordDegree[1] = 1; s.chordQuality[1] = 0;                   // Dm

    // From G7, C (tonic I) must be suggested first as resolution.
    const auto afterG7 = casal::palette::buildTab (casal::palette::Tab::Ideas, s, q, 0);
    const auto firstAfter = std::find_if (afterG7.begin(), afterG7.end(), [] (const auto& c) { return c.group == "After G7"; });
    CHECK (firstAfter != afterG7.end());
    CHECK (firstAfter->degree == 0 && firstAfter->name == "C");

    // From Dm (default last chord when selectedCell = -1), G (V) must appear near the top.
    const auto afterDm = casal::palette::buildTab (casal::palette::Tab::Ideas, s, q, -1);
    CHECK (! afterDm.empty());
    bool hasG = false;
    for (const auto& c : afterDm)
        if (c.degree == 4)
            hasG = true;
    CHECK (hasG);
}

TEST (casal_palette_names_the_sixth_and_seventh_degrees_as_the_scale_has_them)
{
    const auto& q = casal::factoryQualities();
    const auto hint = [&] (casal::palette::Tab tab, const char* scale, int anchorDegree, int degree) -> std::string
    {
        casal::Snapshot s = casal::Pattern::newSongSnapshot();
        s.root = 0;
        for (int m = 0; m < casal::kNumModes; ++m)
            if (std::string (casal::scaleDef (m).name) == scale)
                s.mode = m;
        s.chordLength = 1;
        s.chordDegree[0] = (uint8_t) anchorDegree;
        s.chordQuality[0] = 0;
        for (const auto& c : casal::palette::buildTab (tab, s, q, 0))
            if (c.degree == degree && c.group.rfind ("Instead", 0) != 0) // the role is what it does after the chord
                return c.hint;
        return "?";
    };
    using casal::palette::Tab;
    CHECK (hint (Tab::Degrees, "Natural minor", 0, 5) == "submediant" && hint (Tab::Degrees, "Natural minor", 0, 6) == "subtonic"); // Ab and Bb in C minor
    CHECK (hint (Tab::Degrees, "Major", 0, 5) == "submediant" && hint (Tab::Degrees, "Major", 0, 6) == "leading");
    CHECK (hint (Tab::Degrees, "Harmonic minor", 0, 6) == "leading" && hint (Tab::Degrees, "Melodic minor", 0, 6) == "leading");
    CHECK (hint (Tab::Degrees, "Dorian", 0, 6) == "subtonic" && hint (Tab::Degrees, "Mixolydian", 0, 6) == "subtonic");
    CHECK (hint (Tab::Degrees, "Minor pentatonic", 0, 3).empty());        // not a seven-note scale: no role
    // The suggestions say the same.
    CHECK (hint (Tab::Ideas, "Natural minor", 0, 5) == "submediant" && hint (Tab::Ideas, "Natural minor", 1, 6) == "subtonic");
    CHECK (hint (Tab::Ideas, "Major", 3, 6) == "leading" && hint (Tab::Ideas, "Major", 1, 4) == "cadence" && hint (Tab::Ideas, "Major", 1, 0) == "tonic");
    for (int m = 0; m < casal::kNumModes; ++m)
        for (const auto tab : { Tab::Degrees, Tab::Ideas })
            for (int from = 0; from < std::min (casal::scaleDef (m).size, 7); ++from)
            {
                casal::Snapshot s = casal::Pattern::newSongSnapshot();
                s.mode = m;
                s.chordLength = 1;
                s.chordDegree[0] = (uint8_t) from;
                for (const auto& c : casal::palette::buildTab (tab, s, q, 0))
                {
                    CHECK (c.hint != "relative");
                    CHECK (c.hint != "leading" || casal::scaleDef (m).semis[6] == 11);
                }
            }
}

TEST (casal_palette_groups_say_what_their_cards_are_for)
{
    const auto& q = casal::factoryQualities();
    casal::Snapshot s = casal::Pattern::newSongSnapshot();
    s.root = 0;
    s.mode = 1; // C minor: Cm Ab Eb Bb
    s.chordLength = 4;
    s.chordDegree[0] = 0; s.chordDegree[1] = 5; s.chordDegree[2] = 2; s.chordDegree[3] = 6;
    for (int i = 0; i < 4; ++i)
        s.chordQuality[(size_t) i] = 0;
    using casal::palette::Tab;
    const auto headings = [&] (Tab tab)
    {
        std::vector<std::string> out;
        for (const auto& c : casal::palette::buildTab (tab, s, q, 2))
            if (out.empty() || out.back() != c.group)
                out.push_back (c.group);
        return out;
    };
    using Headings = std::vector<std::string>;
    CHECK (headings (Tab::Degrees) == Headings { "" });
    CHECK ((headings (Tab::Borrowed) == Headings { "Modal", "Secondary" }));
    CHECK ((headings (Tab::Ideas) == Headings { "Instead of Eb", "After Eb" }));

    const auto degrees = casal::palette::buildTab (Tab::Degrees, s, q, 2);
    CHECK (degrees[2].current && ! degrees[6].current && degrees[1].hint == "supertonic" && degrees[3].hint == "subdominant");
    // The dominants of the chord that comes next say so: Bb after Eb.
    int toNext = 0;
    for (const auto& c : casal::palette::buildTab (Tab::Borrowed, s, q, 2))
        if (c.hint == "to next")
        {
            CHECK (c.roman == "V7/bVII" || c.roman == "subV7/bVII");
            ++toNext;
        }
    CHECK (toNext == 2);
    // Every substitution the engine knows is offered.
    const auto ideas = casal::palette::buildTab (Tab::Ideas, s, q, 2);
    for (const auto& sub : casal::analysis::substitutions (s, 2, q))
        CHECK (std::any_of (ideas.begin(), ideas.end(), [&] (const auto& c) { return c.group == "Instead of Eb" && c.degree == sub.degree && c.quality == sub.quality; }));
}
