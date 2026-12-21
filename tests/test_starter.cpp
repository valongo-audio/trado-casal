#include "check.h"

#include "DrummerStarter.h"
#include "Presets.h"

// The starter style of a new instance: the first part comes written, the recipe points at the factory style.

using namespace trado;

TEST (starter_style_writes_the_first_part)
{
    Pattern p;
    drummer::DrummerState d;
    CHECK (drummer::writeStarterStyle (p, d));
    CHECK (! p.getSongMode());
    CHECK (p.getSelectedPattern() == 0);
    CHECK (p.getNumParts() == 1);
    CHECK (d.song.name.empty());
    CHECK (p.hasSteps (0));
    CHECK (d.hasRecipe (0));
    CHECK (d.recipe (0).style == drummer::kStarterStyle);
    CHECK (songstyles::find (d, d.recipe (0).style) != nullptr);
    CHECK (d.recipe (0).complexity > 0.549 && d.recipe (0).complexity < 0.551);
    CHECK (d.recipe (0).intensity > 0.599 && d.recipe (0).intensity < 0.601);
    CHECK (d.isValid());
}

TEST (starter_view_without_a_preference_is_drummer)
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado-view-" + juce::Uuid().toString() + ".xml");
    CHECK (presets::loadDrummerView (file));
    CHECK (presets::saveDrummerView (file, false));
    CHECK (! presets::loadDrummerView (file));
    CHECK (presets::saveDrummerView (file, true));
    CHECK (presets::loadDrummerView (file));
    file.deleteFile();
}
