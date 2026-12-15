#include "check.h"

#include "CasalUserData.h"

// The user's data folder: files laid out like casal/data, each checked on its own; a bad file is discarded with its reason.
namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("casal-userdata", "");
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
    void write (const juce::String& relative, const juce::String& text) const
    {
        const auto f = dir.getChildFile (relative);
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
    }
};

const casal::userdata::Discard* find (const casal::userdata::Loaded& l, const juce::String& file)
{
    for (const auto& d : l.discarded)
        if (d.file == file)
            return &d;
    return nullptr;
}
} // namespace

TEST (casal_userdata_a_missing_folder_loads_nothing)
{
    const auto l = casal::userdata::load (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal-no-such-folder"));
    CHECK (l.custom.isEmpty() && l.accepted == 0 && l.discarded.empty());
}

TEST (casal_userdata_good_files_load_bad_ones_are_discarded_with_their_reason)
{
    TempDir t;
    t.write ("voicings/mine/wide.json", R"({"id":"wide","name":"Wide","indices":[-3,0,2,4]})");
    t.write ("voicings/mine/closed.json", R"({"id":"closed","name":"My closed","indices":[0,1,2,3,4]})"); // replaces a factory one
    t.write ("voicings/mine/bad.json", R"({"id":"bad","indices":[0,0]})");                                  // repeated index
    t.write ("voicings/mine/not-json.json", "this is not json");
    t.write ("voicings/mine/no-id.json", R"({"name":"x","indices":[0,1]})");
    t.write ("voicings/mine/zdup.json", R"({"id":"wide","indices":[0,1]})");                                  // same id as wide.json, which sorts first
    t.write ("progressions/mine/two.json", R"({"id":"two","name":"Two","chords":[{"degree":0,"quality":"wide-open"},{"degree":3}]})"); // unknown quality
    t.write ("progressions/mine/ok.json", R"({"id":"ok","name":"Ok","stepsPerChord":8,"chords":[{"degree":0},{"degree":3,"quality":"m7"}]})");
    t.write ("styles/mine/uses-mine.json", R"({"id":"uses-mine","name":"Uses mine","lanes":{"gate":{"length":2,"steps":[1,0]}}})");
    t.write ("styles/mine/uses-bad.json", R"({"id":"uses-bad","name":"X","figures":["no-such-figure"]})"); // the old reference to a table of figures
    t.write ("unknown-table/x.json", R"({"id":"x"})"); // not a table: ignored
    t.write ("voicings/loose.json", R"({"id":"loose","indices":[0,2]})"); // directly in the table folder: category "custom"

    const auto l = casal::userdata::load (t.dir);
    CHECK (l.accepted == 5); // wide, closed, loose, ok, uses-mine
    CHECK (find (l, "voicings/mine/bad.json") != nullptr && find (l, "voicings/mine/bad.json")->reason.contains ("repeat"));
    CHECK (find (l, "voicings/mine/not-json.json") != nullptr && find (l, "voicings/mine/no-id.json") != nullptr);
    CHECK (find (l, "voicings/mine/zdup.json") != nullptr && find (l, "voicings/mine/zdup.json")->reason.contains ("already defined"));
    CHECK (find (l, "progressions/mine/two.json") != nullptr && find (l, "progressions/mine/two.json")->reason.contains ("wide-open"));
    CHECK (find (l, "styles/mine/uses-bad.json") != nullptr && find (l, "styles/mine/uses-bad.json")->reason.contains ("figures"));
    CHECK (find (l, "unknown-table/x.json") == nullptr);

    juce::String error;
    const auto lib = casal::buildLibrary (l.custom, &error);
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;
    const auto& factory = *casal::factoryLibrary();
    CHECK (lib->music.voicings.size == factory.music.voicings.size + 2);                                       // wide and loose; closed replaced in place
    CHECK (lib->music.voicings.indexOf ("closed") == factory.music.voicings.indexOf ("closed"));            // the index did not move
    CHECK (lib->music.voicingShapes.count[(size_t) lib->music.voicings.indexOf ("closed")] == 5);
    CHECK (lib->music.voicings.category[(size_t) lib->music.voicings.indexOf ("wide")] == "mine");
    CHECK (lib->music.voicings.category[(size_t) lib->music.voicings.indexOf ("loose")] == "custom");
    CHECK (lib->progressions.names.indexOf ("ok") >= 0 && lib->styles.names.indexOf ("uses-mine") >= 0);
}

TEST (casal_userdata_a_full_fixed_table_discards_the_extra_files)
{
    TempDir t;
    const int room = casal::kMaxStrums - casal::factoryLibrary()->music.strums.size;
    for (int i = 0; i < room + 2; ++i)
        t.write ("strums/many/s" + juce::String (i).paddedLeft ('0', 3) + ".json",
                 "{\"id\":\"s" + juce::String (i) + "\",\"order\":\"up\",\"offsetsMs\":[0,5],\"velocity\":[]}");
    const auto l = casal::userdata::load (t.dir);
    CHECK (l.accepted == room && (int) l.discarded.size() == 2 && l.discarded[0].reason.contains ("full"));
    CHECK (casal::buildLibrary (l.custom) != nullptr);
}

#if 0 // off since the legacy factory content was replaced with new tables
TEST (casal_data_files_the_factory_tables_come_from_individual_files_in_a_stable_order)
{
    const auto& lib = *casal::factoryLibrary();
    CHECK (lib.qualities.indexOf ("maj") == 0 && lib.qualities.indexOf ("min") == 1); // `rank` keeps the order that matters
    CHECK (lib.qualities.size == 22 && lib.music.voicings.size == 10 && lib.music.strums.size == 25 && lib.music.passing.size == 7);
    CHECK (lib.styles.size() >= 19 && lib.progressions.size() >= 12);
    const auto entries = casal::datafiles::factoryEntries ("voicings");
    CHECK (entries.size() == 10 && casal::datafiles::categoryOf (entries[0]) == "close");
    CHECK (lib.music.voicings.category[(size_t) lib.music.voicings.indexOf ("drop2")] == "drop");
}
#endif

TEST (casal_userdata_styles_load_from_style_and_json_files_other_tables_stay_json_only)
{
    TempDir t;
    t.write ("styles/mine/from-style.style", R"({"id":"from-style","name":"From style","lanes":{"gate":{"length":2,"steps":[1,0]}}})");
    t.write ("styles/mine/from-json.json", R"({"id":"from-json","name":"From json","lanes":{"gate":{"length":2,"steps":[0,1]}}})");
    t.write ("styles/mine/twin.json", R"({"id":"twin","name":"Twin","lanes":{"gate":{"length":2,"steps":[1,1]}}})");
    t.write ("styles/mine/twin.style", R"({"id":"twin","name":"Twin again","lanes":{"gate":{"length":2,"steps":[1,1]}}})"); // same id: defined once
    t.write ("styles/mine/bad.style", R"({"id":"bad","name":"X","figures":["no-such-figure"]})");                          // the same check as a .json
    t.write ("styles/mine/notes.txt", R"({"id":"ignored","name":"Ignored"})");
    t.write ("voicings/mine/wide.style", R"({"id":"wide","name":"Wide","indices":[-3,0,2,4]})"); // only styles take .style

    const auto l = casal::userdata::load (t.dir);
    CHECK (l.accepted == 3); // from-style, from-json, twin
    CHECK (find (l, "styles/mine/twin.style") != nullptr && find (l, "styles/mine/twin.style")->reason.contains ("already defined"));
    CHECK (find (l, "styles/mine/bad.style") != nullptr && find (l, "styles/mine/bad.style")->reason.contains ("figures"));
    CHECK (find (l, "styles/mine/notes.txt") == nullptr && find (l, "voicings/mine/wide.style") == nullptr);

    const auto lib = casal::buildLibrary (l.custom);
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;
    CHECK (lib->styles.names.indexOf ("from-style") >= 0 && lib->styles.names.indexOf ("from-json") >= 0 && lib->styles.names.indexOf ("twin") >= 0);
    CHECK (lib->styles.names.indexOf ("ignored") < 0);
    CHECK (lib->music.voicings.indexOf ("wide") == casal::factoryLibrary()->music.voicings.indexOf ("wide")); // the .style voicing never loaded
}
