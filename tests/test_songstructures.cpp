// the structure templates of New song, common/SongStructures.h.
#include "check.h"
#include "SongStructures.h"

#include <set>

TEST (songstructure_the_four_templates_in_order)
{
    const auto& all = songstructure::all();
    CHECK (all.size() == 4);
    CHECK (std::string (all[0].id) == "verse-chorus");
    CHECK (all[0].size() == 7);
    CHECK (all[1].size() == 2);
    CHECK (all[2].size() == 6);
    CHECK (all[3].size() == 1);
    CHECK (songstructure::indexOf ("build-drop") == 2);
    CHECK (songstructure::indexOf ("nope") == -1);
}

TEST (songstructure_names_fit_both_products_and_colour_as_the_bar_does)
{
    for (const auto& s : songstructure::all())
    {
        std::set<std::string> seen;
        for (const auto& p : s.parts)
        {
            const std::string name = p.name;
            CHECK (! name.empty() && name.size() <= 32);          // casal::validPartName
            CHECK (seen.insert (name).second);                     // a name once: the copies are "Verse 2"
            CHECK (songbar::kindFromName (name) == p.kind || name == "A" || name == "B" || name == "A 2"); // the bar colours by name; A and B are the main colour
            CHECK (p.intensity >= 0.0f && p.intensity <= 1.0f);
        }
    }
    CHECK (songbar::kindFromName ("Build") == songbar::Kind::other);
}

TEST (songstructure_density_follows_energy_and_intensity)
{
    using songstructure::Energy;
    CHECK (songstructure::densityOf (Energy::medium, 0.5f) == 50);
    CHECK (songstructure::densityOf (Energy::calm, 0.5f) < songstructure::densityOf (Energy::medium, 0.5f));
    CHECK (songstructure::densityOf (Energy::high, 0.5f) > songstructure::densityOf (Energy::medium, 0.5f));
    CHECK (songstructure::densityOf (Energy::medium, 0.9f) > songstructure::densityOf (Energy::medium, 0.3f));
    CHECK (songstructure::densityOf (Energy::high, 5.0f) == 95);
    CHECK (songstructure::densityOf (Energy::calm, -1.0f) == 15 || songstructure::densityOf (Energy::calm, -1.0f) == 5);
    CHECK (songstructure::drummerX (0.0f) < songstructure::drummerX (1.0f));
    CHECK (songstructure::drummerX (1.0f) <= 1.0 && songstructure::drummerY (1.0f) <= 1.0);
}

TEST (songstructure_the_part_before_a_chorus_gets_the_transition)
{
    using songstructure::Ending;
    const auto& vc = songstructure::at (0); // I V C V B C O
    CHECK (songstructure::endingOf (vc, 0) == Ending::fill);       // Intro -> Verse
    CHECK (songstructure::endingOf (vc, 1) == Ending::transition); // Verse -> Chorus
    CHECK (songstructure::endingOf (vc, 2) == Ending::fill);       // Chorus -> Verse
    CHECK (songstructure::endingOf (vc, 4) == Ending::transition); // Bridge -> Chorus
    CHECK (songstructure::endingOf (vc, 6) == Ending::none);       // the last part
    CHECK (songstructure::endingOf (songstructure::at (3), 0) == Ending::none);
}
