#include "check.h"

#include "SongFamilies.h"

// the families of the expanded song bar of Trado.

using namespace trado;
namespace sf = trado::songfamilies;

TEST (songfamilies_role_to_family)
{
    using R = style::Role;
    CHECK (sf::familyOfRole (static_cast<int> (R::kick)) == sf::Family::kick);
    CHECK (sf::familyOfRole (static_cast<int> (R::kickSub)) == sf::Family::kick);
    CHECK (sf::familyOfRole (static_cast<int> (R::snare)) == sf::Family::snare);
    CHECK (sf::familyOfRole (static_cast<int> (R::rim)) == sf::Family::snare);
    CHECK (sf::familyOfRole (static_cast<int> (R::clap)) == sf::Family::snare);
    CHECK (sf::familyOfRole (static_cast<int> (R::hat)) == sf::Family::hats);
    CHECK (sf::familyOfRole (static_cast<int> (R::hatOpen)) == sf::Family::hats);
    CHECK (sf::familyOfRole (static_cast<int> (R::tom4)) == sf::Family::toms);
    CHECK (sf::familyOfRole (static_cast<int> (R::ride)) == sf::Family::cymbals);
    CHECK (sf::familyOfRole (static_cast<int> (R::crash)) == sf::Family::cymbals);
    CHECK (sf::familyOfRole (static_cast<int> (R::cowbell)) == sf::Family::perc);
    CHECK (sf::familyOfRole (Pattern::kNoRole) == sf::Family::perc); // a row with no role
}

TEST (songfamilies_every_role_has_a_family)
{
    for (int r = 0; r < style::kNumRoles; ++r)
    {
        const int f = static_cast<int> (sf::familyOfRole (r));
        CHECK (f >= 0 && f < sf::kNumFamilies);
    }
}

TEST (songfamilies_families_of_the_default_kit)
{
    Pattern pattern;
    const auto fams = sf::familiesOf (pattern);
    CHECK (! fams.empty());
    CHECK (fams.front().family == sf::Family::kick);

    std::size_t rows = 0;
    bool ordered = true;

    for (std::size_t i = 0; i < fams.size(); ++i)
    {
        rows += fams[i].rows.size();
        ordered = ordered && (i == 0 || static_cast<int> (fams[i].family) > static_cast<int> (fams[i - 1].family));
        CHECK (! fams[i].detail.empty());
    }

    CHECK (ordered);
    CHECK (rows <= static_cast<std::size_t> (pattern.getNumRows()));

    for (const auto& f : fams)
        if (f.family == sf::Family::toms && f.rows.size() > 2)
            CHECK (f.detail == std::to_string (f.rows.size()) + " rows");
}

TEST (songfamilies_perc_only_when_the_song_uses_it)
{
    Pattern pattern;
    const int row = 0;
    pattern.setRole (row, style::kNumRoles > 0 ? static_cast<int> (style::Role::cowbell) : Pattern::kNoRole);

    const auto has = [&pattern] (sf::Family f)
    {
        for (const auto& fr : sf::familiesOf (pattern))
            if (fr.family == f)
                return true;
        return false;
    };

    CHECK (! has (sf::Family::perc));
    pattern.setRawAt (0, row, 3, cell::pack (true, 100, cell::kDefaultChance, 1));
    CHECK (has (sf::Family::perc));
}

TEST (songfamilies_hits_fold_the_bars_onto_the_first)
{
    Pattern pattern;
    pattern.setNumStepsAt (0, 32); // two bars at the default rate
    const int perBar = partblocks::stepsPerBar (pattern.getPatternRateAt (0));
    pattern.setRawAt (0, 0, 2, cell::pack (true, 127, cell::kDefaultChance, 1));
    pattern.setRawAt (0, 1, perBar + 5, cell::pack (true, 64, cell::kDefaultChance, 1)); // the second bar, another row

    const auto hits = sf::hitsOf (pattern, 0, { 0, 1 });
    CHECK (static_cast<int> (hits.size()) == perBar);
    CHECK (hits[2] == 1.0f);
    CHECK (hits[5] > 0.45f && hits[5] < 0.55f);
    CHECK (hits[0] == 0.0f);
    CHECK (sf::hasHits (hits));
    CHECK (! sf::hasHits (sf::hitsOf (pattern, 0, { 2 })));
}

TEST (songfamilies_total_bars_sums_the_parts)
{
    Pattern pattern;
    pattern.setNumParts (3);
    int expect = 0;

    for (int s = 0; s < 3; ++s)
        expect += partblocks::naturalBars (pattern, s);

    CHECK (sf::totalBars (pattern) == expect);
}
