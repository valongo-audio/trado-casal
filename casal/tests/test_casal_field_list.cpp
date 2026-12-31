#include "check.h"

#include "CasalBrowserViews.h"
#include "CasalFieldList.h"
#include "CasalLibrary.h"

using namespace casal;

TEST (casal_field_list_keys_are_twelve_tonics_times_fourteen_scales_in_model_order)
{
    const auto keys = fieldlist::keyEntries();
    CHECK ((int) keys.size() == 12 * kNumModes);
    CHECK (keys[(size_t) (1 * kNumModes + 1)].name == std::string (tonicName (1, 1)) + " \xc2\xb7 Natural minor"); // index = tonic * kNumModes + scale
    CHECK (keys[0].group == "Major" && keys[1].group == "Natural minor");
    std::set<std::string> ids;
    for (const auto& k : keys)
        ids.insert (k.id);
    CHECK (ids.size() == keys.size()); // the favourites key on the id: no two alike
}

TEST (casal_field_list_search_finds_a_key_by_tonic_and_scale)
{
    const auto keys = fieldlist::keyEntries();
    browser::Filter f;
    f.search = "c dor";
    const auto rows = browser::apply (keys, f);
    CHECK (std::find (rows.begin(), rows.end(), (std::size_t) (0 * kNumModes + 4)) != rows.end() || ! rows.empty());
    bool cDorian = false;
    for (const auto r : rows)
        cDorian = cDorian || keys[r].name == std::string ("C \xc2\xb7 Dorian");
    CHECK (cDorian);
    CHECK (fieldlist::tonicTag (0) == "C" && fieldlist::tonicTag (1) == "C#/Db");
    f = {};
    f.facets["Tonic"] = { "C#/Db" };
    CHECK ((int) browser::apply (keys, f).size() == kNumModes); // every scale of that tonic, whatever way it spells it
    f.facets["Tonic"] = { "C" };
    CHECK ((int) browser::apply (keys, f).size() == kNumModes);
}

TEST (casal_field_list_lengths_cover_one_to_the_maximum_and_group_by_how_they_meet_sixteen)
{
    const auto lengths = fieldlist::lengthEntries();
    CHECK ((int) lengths.size() == kMaxStepsPerChord);
    CHECK (lengths[0].name == "1 step" && lengths[7].name == "8 steps");
    CHECK (lengths[7].group == "Fits 16" && lengths[5].group == "Triplet" && lengths[4].group == "Drifts");
    CHECK (fieldlist::chordsToRealign (16) == 1 && fieldlist::chordsToRealign (3) == 16 && fieldlist::chordsToRealign (6) == 8 && fieldlist::chordsToRealign (5) == 16);
}

TEST (casal_field_list_named_tables_keep_the_model_index_and_mark_what_the_song_brought)
{
    const auto& lib = *factoryLibrary();
    const auto voicings = fieldlist::namedEntries (lib.music.voicings, lib.music.voicings);
    CHECK ((int) voicings.size() == lib.music.voicings.size); // entry i is the model's id i + 1
    CHECK (std::toupper ((unsigned char) lib.music.voicings.category[0][0]) == (unsigned char) voicings[0].group[0] && voicings[0].origin == browser::Origin::factory);
    const auto strums = fieldlist::namedEntries (lib.music.strums, lib.music.strums, "No strum");
    CHECK ((int) strums.size() == lib.music.strums.size + 1 && strums[0].name == "No strum"); // the model has "No strum" as id 1
    CHECK (strums[1].name == lib.music.strums.name[0]);
    DataNames fewer = lib.music.passing; // a table with an entry the factory does not have: it came with the song
    fewer.id.back() = "from-a-song";
    const auto passing = fieldlist::namedEntries (fewer, lib.music.passing, "No passing chord");
    CHECK (passing.back().origin == browser::Origin::song && passing[1].origin == browser::Origin::factory);
}

TEST (casal_field_list_chord_types_group_by_size)
{
    const auto& lib = *factoryLibrary();
    const auto shapes = fieldlist::shapeEntries (lib.qualities, lib.qualities, "In key");
    CHECK ((int) shapes.size() == lib.qualities.size + 1 && shapes[0].name == "In key"); // the natural chord of each degree leads
    for (int q = 0; q < lib.qualities.size; ++q)
    {
        const int n = lib.qualities.items[(size_t) q].count;
        CHECK (shapes[(size_t) q + 1].id == lib.qualities.items[(size_t) q].id);
        CHECK (shapes[(size_t) q + 1].group == (n <= 3 ? "Three notes" : n == 4 ? "Four notes" : "Five or more notes"));
    }
}

TEST (casal_field_list_every_field_has_a_saved_view)
{
    for (int f = 0; f < (int) fieldlist::Field::kCount; ++f)
        CHECK (casal::browserviews::key + (int) fieldlist::viewOf ((fieldlist::Field) f) < casal::browserviews::kNumKinds);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal-fields-views.json");
    casal::browserviews::Views views;
    views[casal::browserviews::strum].search = "harp";
    views[casal::browserviews::length].groups = { "Triplet" };
    CHECK (casal::browserviews::save (views, file));
    const auto back = casal::browserviews::load (file);
    file.deleteFile();
    CHECK (back[casal::browserviews::strum].search == "harp" && back[casal::browserviews::length].groups.count ("Triplet") == 1);
}

TEST (casal_field_list_length_of_one_chord_has_default_first)
{
    const auto all = fieldlist::lengthEntries();
    const auto one = fieldlist::lengthEntries ("Default");
    CHECK ((int) all.size() == kMaxStepsPerChord && all[7].id == "8");
    CHECK ((int) one.size() == kMaxStepsPerChord + 1 && one[0].name == "Default" && one[8].id == "8"); // the index is what the cell holds
}
