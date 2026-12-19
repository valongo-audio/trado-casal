#include "check.h"

#include "DrummerStarter.h"
#include "Presets.h"

// The starter style of a new instance: the first part comes written, the recipe points at the song's own copy.

using namespace trado;

TEST (starter_style_writes_the_first_part)
{
    Pattern p;
    drummer::DrummerState d;
    CHECK (drummer::writeStarterStyle (p, d));
    CHECK (p.hasSteps (0));
    CHECK (d.hasRecipe (0));
    CHECK (d.songStyles.size() == 1);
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
