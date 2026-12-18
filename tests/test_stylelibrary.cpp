#include "check.h"

#include "Library.h"
#include "StyleParse.h"
#include "FactoryStyles.h"

#include <fstream>

using namespace trado::style;

namespace
{
std::string styleJson (const std::string& id, const std::string& name)
{
    return R"({ "schema": 1, "type": "style", "id": ")" + id + R"(", "name": ")" + name + R"(",
        "anchor": [ { "id": "a", "x": [0, 1],
            "pattern": { "kick": "|X--- ---- X--- ----|", "snare": "|---- X--- ---- X---|" } } ] })";
}

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("trado_stylelib_" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    ~TempDir() { dir.deleteRecursively(); }
    void make() { dir.createDirectory(); }
    void write (const juce::String& file, const std::string& text) { dir.getChildFile (file).replaceWithText (juce::String (text)); }
};

std::vector<std::string> ids (const Library& l)
{
    std::vector<std::string> v;
    for (const auto& e : l.styles) v.push_back (e.style.id);
    return v;
}

const std::vector<SourceText> kFactory { { "rock.json", styleJson ("rock", "Rock") }, { "house.json", styleJson ("house", "House") } };
} // namespace

TEST (stylelib_embedded_header_exposes_a_terminated_array)
{
    const auto* e = factory::kEmbedded;
    int n = 0;
    while (e[n].fileName != nullptr) ++n;
    CHECK (embeddedFactory().size() == (size_t) n);
    for (const auto& s : embeddedFactory())
        CHECK (parseAndValidate (s.text).report.numErrors() == 0);
}

TEST (stylelib_absent_folder_gives_factory_and_is_not_created)
{
    TempDir t;
    const auto lib = loadLibrary (kFactory, t.dir);
    CHECK (ids (lib) == (std::vector<std::string> { "house", "rock" }));
    CHECK (lib.discarded.empty());
    CHECK (! t.dir.exists());
    CHECK (! lib.find ("rock")->fromUser);
    CHECK (lib.find ("nope") == nullptr);
}

TEST (stylelib_empty_folder_gives_factory)
{
    TempDir t; t.make();
    CHECK (loadLibrary (kFactory, t.dir).styles.size() == 2);
}

TEST (stylelib_empty_factory_and_absent_folder_is_empty)
{
    TempDir t;
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (lib.styles.empty() && lib.discarded.empty());
}

TEST (stylelib_new_valid_user_file_appears_without_recompiling)
{
    TempDir t; t.make();
    CHECK (loadLibrary (kFactory, t.dir).styles.size() == 2);
    t.write ("mine.json", styleJson ("mine", "Mine"));
    const auto lib = loadLibrary (kFactory, t.dir);
    CHECK (lib.styles.size() == 3);
    CHECK (lib.find ("mine") != nullptr && lib.find ("mine")->fromUser);
    CHECK (lib.notices.empty());
}

TEST (stylelib_invalid_user_file_is_discarded_with_reason)
{
    TempDir t; t.make();
    t.write ("bad.json", "{ not json");
    t.write ("nokick.json", R"({ "schema": 1, "type": "style", "id": "x", "name": "X", "anchor": [] })");
    const auto lib = loadLibrary (kFactory, t.dir);
    CHECK (lib.styles.size() == 2);
    CHECK (lib.discarded.size() == 2);
    for (const auto& d : lib.discarded)
    {
        CHECK (d.fromUser);
        CHECK (! d.reason.empty());
        CHECK (! d.issues.empty());
    }
    CHECK (lib.discarded[0].fileName == "bad.json");
}

TEST (stylelib_invalid_user_file_with_factory_id_keeps_the_factory_one)
{
    TempDir t; t.make();
    t.write ("rock.json", R"({ "schema": 1, "type": "style", "id": "rock", "name": "Broken", "anchor": [] })");
    const auto lib = loadLibrary (kFactory, t.dir);
    CHECK (lib.styles.size() == 2);
    CHECK (lib.find ("rock") != nullptr && ! lib.find ("rock")->fromUser);
    CHECK (lib.find ("rock")->style.name == "Rock");
    CHECK (lib.discarded.size() == 1 && lib.discarded[0].fileName == "rock.json");
}

TEST (stylelib_profile_type_is_discarded)
{
    TempDir t; t.make();
    t.write ("p.json", R"({ "schema": 1, "type": "profile", "id": "p", "name": "P" })");
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (lib.styles.empty() && lib.discarded.size() == 1);
}

TEST (stylelib_valid_user_style_with_repeated_id_wins_with_notice)
{
    TempDir t; t.make();
    t.write ("myrock.json", styleJson ("rock", "My Rock"));
    const auto lib = loadLibrary (kFactory, t.dir);
    CHECK (lib.styles.size() == 2);
    CHECK (lib.find ("rock")->fromUser);
    CHECK (lib.find ("rock")->style.name == "My Rock");
    CHECK (lib.notices.size() == 1);
    CHECK (lib.discarded.empty());
}

TEST (stylelib_oversized_file_is_discarded)
{
    TempDir t; t.make();
    t.write ("big.json", styleJson ("big", "Big") + std::string ((size_t) kMaxStyleFileBytes + 1, ' '));
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (lib.styles.empty());
    CHECK (lib.discarded.size() == 1 && lib.discarded[0].fromUser);
}

TEST (stylelib_sorted_by_name_case_insensitive)
{
    TempDir t; t.make();
    t.write ("a.json", styleJson ("a", "zebra"));
    t.write ("b.json", styleJson ("b", "Apple"));
    t.write ("c.json", styleJson ("c", "banana"));
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (ids (lib) == (std::vector<std::string> { "b", "c", "a" }));
}

TEST (stylelib_ignores_non_json_and_hidden_files_and_folders)
{
    TempDir t; t.make();
    t.write ("notes.txt", styleJson ("n", "N"));
    t.write (".hidden.json", styleJson ("h", "H"));
    t.dir.getChildFile ("sub.json").createDirectory();
    t.dir.getChildFile (".trash").createDirectory();
    t.dir.getChildFile (".trash").getChildFile ("old.json").replaceWithText (juce::String (styleJson ("old", "Old")));
    t.write ("UPPER.JSON", styleJson ("u", "U"));
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (ids (lib) == (std::vector<std::string> { "u" }));
    CHECK (lib.discarded.empty());
}

TEST (stylelib_reads_sub_folders_and_names_a_file_by_its_path)
{
    TempDir t; t.make();
    t.dir.getChildFile ("techno").createDirectory();
    t.dir.getChildFile ("house").createDirectory();
    t.write ("techno/in.style", styleJson ("twin", "Later"));
    t.write ("house/in.style", styleJson ("twin", "Earlier"));
    t.write ("techno/bad.style", "{ not json");
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (lib.styles.size() == 1);
    CHECK (lib.find ("twin")->fileName == "techno/in.style"); // the later path replaces the earlier
    CHECK (lib.find ("twin")->style.name == "Later");
    CHECK (lib.notices.size() == 1);
    CHECK (lib.discarded.size() == 1 && lib.discarded[0].fileName == "techno/bad.style");
}

TEST (stylelib_loads_style_and_json_files_hidden_and_oversized_still_skipped)
{
    TempDir t; t.make();
    t.write ("from-pazo.style", styleJson ("from-pazo", "From Pazo"));
    t.write ("from-user.json", styleJson ("from-user", "From User"));
    t.write ("Upper.STYLE", styleJson ("upper", "Upper")); // the extension is not case sensitive
    t.write (".hidden.style", styleJson ("h", "H"));
    t.write ("big.style", styleJson ("big", "Big") + std::string ((size_t) kMaxStyleFileBytes + 1, ' '));
    t.write ("bad.style", "{ not json");
    t.write ("notes.style.txt", styleJson ("n", "N"));

    const auto lib = loadLibrary ({}, t.dir);
    CHECK (ids (lib) == (std::vector<std::string> { "from-pazo", "from-user", "upper" }));
    CHECK (lib.find ("from-pazo")->fromUser && lib.find ("from-pazo")->fileName == "from-pazo.style"); // the whole name is kept
    CHECK (lib.find ("from-user")->fileName == "from-user.json");
    CHECK (lib.discarded.size() == 2);
    CHECK (lib.discarded[0].fileName == "bad.style" && lib.discarded[1].fileName == "big.style");
}

TEST (stylelib_a_style_and_a_json_with_the_same_id_define_it_once_with_a_notice)
{
    TempDir t; t.make();
    t.write ("twin.json", styleJson ("twin", "Twin"));
    t.write ("twin.style", styleJson ("twin", "Twin"));
    const auto lib = loadLibrary ({}, t.dir);
    CHECK (lib.styles.size() == 1);
    CHECK (lib.find ("twin")->fileName == "twin.style"); // the later name replaces the earlier
    CHECK (lib.notices.size() == 1);
}
