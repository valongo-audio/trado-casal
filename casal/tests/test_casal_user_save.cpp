#include "check.h"

#include "CasalUserSave.h"

// Saving the Chord lane as a progression and the part as a style from the UI: each is built from a part, written as one file in <data>/<table>/user,
// read back by `casal::userdata` and compared. The editor only asks for the name and shows the messages; all of this is here, without a window.
namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("casal-usersave", "");
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

using casal::usersave::SaveResult;
using Status = SaveResult::Status;

casal::Snapshot chordPart()
{
    const auto& q = casal::factoryLibrary()->qualities;
    auto s = casal::Pattern::defaultSnapshot();
    s.mode = 5; // the key's scale: a scale name goes into the file
    s.chordLength = 5;
    s.stepsPerChord = 8;
    s.chordDegree = {};
    s.chordQuality = {};
    s.chordSteps = {};
    const int degrees[5] = { 0, 3, 4, casal::chromaticDegree (10), 5 }; // the fourth chord is chromatic (a flat seventh)
    const int qualities[5] = { 0, q.indexOf ("m7") + 1, q.indexOf ("maj7") + 1, 0, q.indexOf ("sus4") + 1 };
    const int steps[5] = { 0, 4, 0, 16, 2 };
    for (int i = 0; i < 5; ++i)
    {
        s.chordDegree[(size_t) i] = (uint8_t) degrees[i];
        s.chordQuality[(size_t) i] = (uint8_t) qualities[i];
        s.chordSteps[(size_t) i] = (uint8_t) steps[i];
    }
    return s;
}

casal::Snapshot stylePart()
{
    auto s = casal::Pattern::defaultSnapshot();
    s.rate = casal::Rate8;
    s.voiceMode = casal::VoiceChord;
    s.pitchMode = { casal::PitchChord, casal::PitchScale };
    s.voiceLeading = false;
    s.length[casal::Gate] = 12;
    const int gate[12] = { 1, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1 };
    for (int i = 0; i < 12; ++i)
        s.steps[casal::Gate][(size_t) i] = (uint8_t) gate[i];
    s.length[casal::PitchA] = 7;
    for (int i = 0; i < 7; ++i)
        s.steps[casal::PitchA][(size_t) i] = (uint8_t) (i % 4);
    s.direction[casal::PitchA] = casal::DirPingPong;
    s.rotation[casal::PitchA] = 2;
    s.rateShift[casal::PitchA] = 1;
    s.laneOn[casal::Velocity] = true; // an optional lane that is shown goes in; a hidden one stays out
    s.length[casal::Velocity] = 5;
    for (int i = 0; i < 5; ++i)
        s.steps[casal::Velocity][(size_t) i] = (uint8_t) (60 + 10 * i);
    return s;
}

juce::String readText (const juce::File& f) { return f.loadFileAsString(); }
} // namespace

TEST (casal_usersave_ids_are_legal_and_never_a_factory_one)
{
    using namespace casal::usersave;
    CHECK (slugOf ("  My Dm7 loop!  ") == "my-dm7-loop" && slugOf ("???").isEmpty());
    CHECK (isLegalId ("user-a-2") && ! isLegalId ("") && ! isLegalId ("User") && ! isLegalId ("a--b") && ! isLegalId ("-a") && ! isLegalId ("a b"));
    CHECK (makeId ("My Dm7 loop!", "progression", {}) == "user-my-dm7-loop");
    CHECK (makeId ("???", "style", {}) == "user-style");
    CHECK (makeId ("a", "x", { "user-a" }) == "user-a-2" && makeId ("a", "x", { "user-a", "user-a-2" }) == "user-a-3");
    CHECK (isLegalId (makeId (juce::String::repeatedString ("long name ", 20), "x", {})));
    // a factory id is in the set the editor passes, so the new id differs from it
    const auto factory = factoryIds ("progressions");
    CHECK (! factory.empty());
    CHECK (factory.count (makeId ("anything", "progression", factory)) == 0);
}

TEST (casal_usersave_the_chord_lane_comes_back_as_the_same_progression)
{
    TempDir t;
    const auto part = chordPart();
    const auto& q = casal::factoryLibrary()->qualities;
    const auto entry = casal::usersave::progressionEntry (part, q, "user-my-loop", "My loop");
    const auto saved = casal::usersave::saveEntry (t.dir, "progressions", entry, false);
    CHECK (saved.status == Status::saved && ! saved.replaced);
    CHECK (saved.file == t.dir.getChildFile ("Progressions").getChildFile ("user").getChildFile ("user-my-loop.json") && saved.file.existsAsFile());

    const auto loaded = casal::userdata::load (t.dir);
    CHECK (loaded.accepted == 1 && loaded.discarded.empty());
    const auto lib = casal::buildLibrary (loaded.custom);
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;
    const int at = lib->progressions.names.indexOf ("user-my-loop");
    CHECK (at >= 0 && lib->progressions.names.name[(size_t) at] == "My loop" && lib->progressions.names.category[(size_t) at] == "user");
    if (at < 0)
        return;
    const auto& p = lib->progressions.items[(size_t) at];
    CHECK (p.length == part.chordLength && p.stepsPerChord == part.stepsPerChord && p.scale == part.mode);
    for (int i = 0; i < part.chordLength; ++i)
    {
        CHECK (p.degree[(size_t) i] == part.chordDegree[(size_t) i]);
        CHECK (p.quality[(size_t) i] == part.chordQuality[(size_t) i]);
        CHECK (p.steps[(size_t) i] == part.chordSteps[(size_t) i]);
    }

    // applied to a part it gives the lane back cell by cell
    auto again = casal::Pattern::defaultSnapshot();
    casal::applyProgressionCells (again, p);
    CHECK (again.chordLength == part.chordLength && again.stepsPerChord == part.stepsPerChord && again.chordDegree == part.chordDegree
           && again.chordQuality == part.chordQuality && again.chordSteps == part.chordSteps);
}

TEST (casal_usersave_the_part_comes_back_as_the_same_style_with_its_gate_weights)
{
    TempDir t;
    const auto part = stylePart();
    CHECK (part.valid());
    const auto entry = casal::usersave::styleEntry (part, "user-my-groove", "My groove", 3);
    const auto saved = casal::usersave::saveEntry (t.dir, "styles", entry, false);
    CHECK (saved.status == Status::saved);
    CHECK (saved.file == t.dir.getChildFile ("Styles").getChildFile ("user").getChildFile ("user-my-groove.json"));

    const auto loaded = casal::userdata::load (t.dir);
    CHECK (loaded.accepted == 1 && loaded.discarded.empty());
    const auto lib = casal::buildLibrary (loaded.custom);
    CHECK (lib != nullptr);
    if (lib == nullptr)
        return;
    const int at = lib->styles.names.indexOf ("user-my-groove");
    CHECK (at >= 0 && lib->styles.names.name[(size_t) at] == "My groove" && lib->styles.names.category[(size_t) at] == "user");
    if (at < 0)
        return;
    const auto& st = lib->styles.items[(size_t) at];
    CHECK (st.kind == 0 && st.rate == casal::Rate8 && st.energy == 3 && st.description == "Saved from part 3"); // kind 0 = chords
    CHECK (st.voiceLeading == 0 && st.numFigures() == 1);
    CHECK (std::find (st.tags.begin(), st.tags.end(), "yours") != st.tags.end());
    if (st.numFigures() != 1)
        return;
    const auto& f = st.variants[0];
    CHECK (f.voice == casal::VoiceChord && f.pitchMode == part.pitchMode);
    for (int l = 0; l < casal::kLanes; ++l)
    {
        const bool shown = casal::isFixedLane (l) || part.laneOn[(size_t) l];
        CHECK (f.set[(size_t) l] == shown);
        if (! shown)
            continue;
        CHECK (f.length[(size_t) l] == part.length[(size_t) l]);
        CHECK (f.direction[(size_t) l] == part.direction[(size_t) l] && f.rotation[(size_t) l] == part.rotation[(size_t) l]
               && f.rateShift[(size_t) l] == part.rateShift[(size_t) l]);
        for (int i = 0; i < part.length[(size_t) l]; ++i)
            CHECK (f.steps[(size_t) l][(size_t) i] == part.steps[(size_t) l][(size_t) i]);
    }
    CHECK (f.direction[casal::PitchA] == casal::DirPingPong && f.rotation[casal::PitchA] == 2 && f.rateShift[casal::PitchA] == 1);

    // the weights of the Gate: 0 where there is no hit, by place in the bar elsewhere
    const auto w = casal::usersave::gateWeights (part);
    CHECK (f.hasWeights && w[0] == 100 && w[1] == 0 && w[3] == 45 && w[4] == 100 && w[6] == 70);
    for (int i = 0; i < part.length[casal::Gate]; ++i)
        CHECK (f.weights[(size_t) i] == w[(size_t) i]);

    // the style is reusable: it applies to a part and writes the lanes it was saved from
    auto target = casal::Pattern::defaultSnapshot();
    casal::applyFigure (target, f);
    CHECK (target.length[casal::Gate] == 12 && target.laneOn[casal::Velocity]);
    for (int i = 0; i < 12; ++i)
        CHECK (target.steps[casal::Gate][(size_t) i] == part.steps[casal::Gate][(size_t) i]);
}

TEST (casal_usersave_a_factory_id_is_never_overwritten)
{
    TempDir t;
    const auto& lib = *casal::factoryLibrary();
    const auto progressionId = juce::String (lib.progressions.names.id[0]);
    const auto styleId = juce::String (lib.styles.names.id[0]);
    const auto q = lib.qualities;

    for (const bool replace : { false, true })
    {
        const auto p = casal::usersave::saveEntry (t.dir, "progressions", casal::usersave::progressionEntry (chordPart(), q, progressionId, "Mine"), replace);
        CHECK (p.status == Status::factoryId && p.reason.contains (progressionId));
        const auto s = casal::usersave::saveEntry (t.dir, "styles", casal::usersave::styleEntry (stylePart(), styleId, "Mine", 1), replace);
        CHECK (s.status == Status::factoryId);
    }
    CHECK (t.dir.findChildFiles (juce::File::findFiles, true, "*.json").isEmpty()); // nothing was written, not even the folders' files
}

TEST (casal_usersave_a_file_that_does_not_pass_is_not_written_and_says_why)
{
    TempDir t;
    const auto& q = casal::factoryLibrary()->qualities;

    auto bad = casal::usersave::progressionEntry (chordPart(), q, "user-bad", "Bad");
    bad.getProperty ("chords", {}).getArray()->getReference (1).getDynamicObject()->setProperty ("quality", "wide-open"); // a quality that is not in any table
    const auto p = casal::usersave::saveEntry (t.dir, "progressions", bad, false);
    CHECK (p.status == Status::invalid && p.reason.contains ("wide-open"));

    auto badStyle = casal::usersave::styleEntry (stylePart(), "user-bad-style", "Bad", 1);
    badStyle.getProperty ("variants", {}).getArray()->getReference (0).getProperty ("lanes", {}).getProperty ("gate", {}).getDynamicObject()->setProperty ("length", 99);
    const auto s = casal::usersave::saveEntry (t.dir, "styles", badStyle, false);
    CHECK (s.status == Status::invalid && s.reason.contains ("length"));

    const auto illegal = casal::usersave::saveEntry (t.dir, "styles", casal::usersave::styleEntry (stylePart(), "Not Legal!", "X", 1), false);
    CHECK (illegal.status == Status::invalid && illegal.reason.contains ("legal id"));
    CHECK (casal::usersave::saveEntry (t.dir, "no-such-table", bad, false).status == Status::invalid);

    CHECK (t.dir.findChildFiles (juce::File::findFiles, true, "*.json").isEmpty());
}

TEST (casal_usersave_an_id_of_the_users_own_asks_before_it_is_replaced)
{
    TempDir t;
    const auto& q = casal::factoryLibrary()->qualities;
    const auto first = casal::usersave::progressionEntry (chordPart(), q, "user-twice", "Twice");
    const auto a = casal::usersave::saveEntry (t.dir, "progressions", first, false);
    CHECK (a.status == Status::saved);
    const auto before = readText (a.file);

    auto other = chordPart();
    other.chordLength = 2;
    const auto second = casal::usersave::progressionEntry (other, q, "user-twice", "Twice, again");
    const auto b = casal::usersave::saveEntry (t.dir, "progressions", second, false);
    CHECK (b.status == Status::exists && b.file == a.file && readText (a.file) == before); // asked, nothing changed
    const auto c = casal::usersave::saveEntry (t.dir, "progressions", second, true);
    CHECK (c.status == Status::saved && c.replaced && c.file == a.file && readText (a.file) != before);
    CHECK (casal::userdata::load (t.dir).accepted == 1);

    // an id that an older file of the folder has elsewhere (the old Yours folder) is replaced in its own file, so the id is not defined twice
    const auto old = t.dir.getChildFile ("Styles").getChildFile ("yours").getChildFile ("old.json");
    old.getParentDirectory().createDirectory();
    old.replaceWithText (juce::JSON::toString (casal::usersave::styleEntry (stylePart(), "user-old", "Old", 1), false));
    const auto styleAgain = casal::usersave::styleEntry (stylePart(), "user-old", "Old again", 2);
    CHECK (casal::usersave::saveEntry (t.dir, "styles", styleAgain, false).status == Status::exists);
    const auto d = casal::usersave::saveEntry (t.dir, "styles", styleAgain, true);
    CHECK (d.status == Status::saved && d.file == old);
    const auto loaded = casal::userdata::load (t.dir);
    CHECK (loaded.accepted == 2 && loaded.discarded.empty());
}

TEST (casal_usersave_the_library_of_the_instance_grows_without_moving_an_index)
{
    TempDir t;
    const auto& factory = *casal::factoryLibrary();
    const auto& q = factory.qualities;

    // the instance carries an entry of its own already (it came with a song)
    const auto song = casal::usersave::saveEntry (t.dir, "progressions", casal::usersave::progressionEntry (chordPart(), q, "user-from-song", "From song"), false);
    const auto start = casal::buildLibrary (casal::userdata::load (t.dir).custom);
    CHECK (song.status == Status::saved && start != nullptr);
    if (start == nullptr)
        return;
    const int songAt = start->progressions.names.indexOf ("user-from-song");

    TempDir other; // the user's folder of this save is another one: the instance is not built from it
    const auto saved = casal::usersave::saveEntry (other.dir, "progressions", casal::usersave::progressionEntry (chordPart(), q, "user-new", "New"), false);
    juce::String why;
    const auto grown = casal::usersave::libraryAfterSave (*start, "progressions", saved, &why);
    CHECK (grown != nullptr);
    if (grown == nullptr)
        return;
    CHECK (grown->progressions.size() == start->progressions.size() + 1);
    CHECK (grown->progressions.names.indexOf ("user-new") == start->progressions.size()); // at the end of its table
    for (int i = 0; i < start->progressions.size(); ++i)
        CHECK (grown->progressions.names.id[(size_t) i] == start->progressions.names.id[(size_t) i]);
    CHECK (grown->progressions.names.indexOf ("user-from-song") == songAt && grown->progressions.names.category[(size_t) grown->progressions.names.indexOf ("user-new")] == "user");
    // the other tables are the same numbers: the voicings, strums and passing chords the parts point to
    CHECK (grown->music.voicings.size == start->music.voicings.size && grown->music.strums.size == start->music.strums.size && grown->qualities.size == start->qualities.size);
    CHECK (grown->styles.size() == start->styles.size());

    // a style goes the same way
    const auto style = casal::usersave::saveEntry (other.dir, "styles", casal::usersave::styleEntry (stylePart(), "user-new-style", "New style", 1), false);
    const auto withStyle = casal::usersave::libraryAfterSave (*grown, "styles", style, &why);
    CHECK (withStyle != nullptr && withStyle->styles.size() == grown->styles.size() + 1 && withStyle->progressions.size() == grown->progressions.size());

    // the instance already has that id from a song, and the save did not replace a file of the user's: the library is not touched
    const auto again = casal::usersave::saveEntry (other.dir, "progressions", casal::usersave::progressionEntry (chordPart(), q, "user-from-song", "Mine"), false);
    CHECK (again.status == Status::saved);
    CHECK (casal::usersave::libraryAfterSave (*start, "progressions", again, &why) == nullptr && why.contains ("user-from-song"));

    // a save that replaced a file of the user's takes the old entry's place
    const auto redone = casal::usersave::saveEntry (t.dir, "progressions", casal::usersave::progressionEntry (chordPart(), q, "user-from-song", "Replaced"), true);
    CHECK (redone.status == Status::saved && redone.replaced);
    const auto replacedLib = casal::usersave::libraryAfterSave (*start, "progressions", redone, &why);
    CHECK (replacedLib != nullptr && replacedLib->progressions.size() == start->progressions.size() && replacedLib->progressions.names.indexOf ("user-from-song") == songAt);
    CHECK (replacedLib != nullptr && replacedLib->progressions.names.name[(size_t) songAt] == "Replaced");

    // nothing saved, nothing to add
    CHECK (casal::usersave::libraryAfterSave (*start, "progressions", SaveResult {}, &why) == nullptr);
}

TEST (casal_usersave_a_style_in_a_style_file_or_a_json_file_is_found_and_replaced_in_place)
{
    TempDir t;
    const auto folder = t.dir.getChildFile ("Styles").getChildFile ("yours");
    folder.createDirectory();

    // Pazo writes <id>.style; the user's other file is <id>.json: both are found, whichever the extension.
    const auto styleFile = folder.getChildFile ("from-pazo.style");
    const auto jsonFile = folder.getChildFile ("from-user.json");
    styleFile.replaceWithText (juce::JSON::toString (casal::usersave::styleEntry (stylePart(), "user-pazo", "Pazo", 1), false));
    jsonFile.replaceWithText (juce::JSON::toString (casal::usersave::styleEntry (stylePart(), "user-json", "Json", 2), false));
    CHECK (casal::usersave::findUserFile (t.dir, "styles", "user-pazo") == styleFile);
    CHECK (casal::usersave::findUserFile (t.dir, "styles", "user-json") == jsonFile);
    CHECK (! casal::usersave::findUserFile (t.dir, "progressions", "user-pazo").existsAsFile()); // other tables are .json only
    CHECK (casal::userdata::load (t.dir).accepted == 2);

    // Replacing the .style rewrites that file: no <id>.json is created next to it, so the id stays defined once.
    const auto again = casal::usersave::styleEntry (stylePart(), "user-pazo", "Pazo again", 3);
    CHECK (casal::usersave::saveEntry (t.dir, "styles", again, false).status == Status::exists);
    const auto saved = casal::usersave::saveEntry (t.dir, "styles", again, true);
    CHECK (saved.status == Status::saved && saved.replaced && saved.file == styleFile);
    CHECK (! t.dir.getChildFile ("Styles").getChildFile ("user").getChildFile ("user-pazo.json").exists());
    CHECK (! folder.getChildFile ("user-pazo.json").exists());
    CHECK (juce::JSON::parse (styleFile).getProperty ("name", {}).toString() == "Pazo again");

    const auto loaded = casal::userdata::load (t.dir);
    CHECK (loaded.accepted == 2 && loaded.discarded.empty());

    // A new style still goes to user/<id>.json and the folder then loads it with the others.
    const auto fresh = casal::usersave::saveEntry (t.dir, "styles", casal::usersave::styleEntry (stylePart(), "user-fresh", "Fresh", 4), false);
    CHECK (fresh.status == Status::saved && ! fresh.replaced && fresh.file.getFileName() == "user-fresh.json");
    CHECK (casal::userdata::load (t.dir).accepted == 3);
}

TEST (casal_usersave_files_saved_since_the_instance_was_created_are_added_when_a_browser_opens)
{
    TempDir t;
    const auto genre = t.dir.getChildFile ("Styles").getChildFile ("techno");
    genre.createDirectory();
    const auto write = [&genre] (const juce::String& file, const juce::var& entry) { genre.getChildFile (file).replaceWithText (juce::JSON::toString (entry, false)); };
    const auto style = [] (const juce::String& id, const juce::String& name) { return casal::usersave::styleEntry (stylePart(), id, name, 1); };

    write ("old.style", style ("user-old", "Old"));
    const auto start = casal::usersave::libraryOf (t.dir);
    const int oldAt = start->styles.names.indexOf ("user-old");
    CHECK (oldAt >= 0);
    CHECK (casal::usersave::libraryWithNewFiles (*start, t.dir, "styles") == nullptr); // nothing new, nothing built

    // New files: one plain, one that brings its own voicing, one broken, one with a factory id, and a change to a style the instance has.
    write ("new.style", style ("user-new", "New"));
    auto carrying = style ("user-carrying", "Carrying");
    carrying.getDynamicObject()->setProperty ("voicing", juce::JSON::parse (R"({"name":"Wide","indices":[-2,1,3]})"));
    write ("broken.style", juce::JSON::parse (R"({"id":"user-broken","name":"Broken"})"));
    const auto factoryId = juce::String (casal::factoryStyles().names.id[0]);
    write ("factory.style", style (factoryId, "Not the factory one"));
    write ("old.style", style ("user-old", "Old, changed"));
    write ("carrying.style", carrying);

    const auto grown = casal::usersave::libraryWithNewFiles (*start, t.dir, "styles");
    CHECK (grown != nullptr);
    if (grown == nullptr)
        return;
    const auto& names = grown->styles.names;
    CHECK (grown->styles.size() == start->styles.size() + 2);
    CHECK (names.indexOf ("user-new") >= start->styles.size() && names.indexOf ("user-carrying") >= start->styles.size());
    CHECK (names.category[(size_t) names.indexOf ("user-new")] == "techno");
    CHECK (names.indexOf ("user-broken") < 0);
    CHECK (names.indexOf ("user-old") == oldAt && names.name[(size_t) oldAt] == "Old"); // what the instance has keeps its version
    for (int i = 0; i < start->styles.size(); ++i)
        CHECK (names.id[(size_t) i] == start->styles.names.id[(size_t) i] && names.name[(size_t) i] == start->styles.names.name[(size_t) i]);
    CHECK (grown->music.voicings.size >= start->music.voicings.size); // the voicing it brings goes to the end of its table
    for (int i = 0; i < start->music.voicings.size; ++i)
        CHECK (grown->music.voicings.id[(size_t) i] == start->music.voicings.id[(size_t) i]);
    CHECK (grown->styles.items[(size_t) names.indexOf ("user-carrying")].voicing >= 0);
    CHECK (casal::usersave::libraryWithNewFiles (*grown, t.dir, "styles") == nullptr); // opening it again adds nothing

    // Progressions too; other tables and a missing folder give nothing.
    const auto entry = casal::usersave::progressionEntry (chordPart(), start->qualities, "user-loop", "Loop");
    CHECK (casal::usersave::libraryWithNewFiles (*start, t.dir, "progressions") == nullptr);
    CHECK (casal::usersave::saveEntry (t.dir, "progressions", entry, false).status == Status::saved);
    const auto withLoop = casal::usersave::libraryWithNewFiles (*grown, t.dir, "progressions");
    CHECK (withLoop != nullptr && withLoop->progressions.names.indexOf ("user-loop") == start->progressions.size());
    CHECK (withLoop != nullptr && withLoop->styles.size() == grown->styles.size());
    CHECK (casal::usersave::libraryWithNewFiles (*start, t.dir, "voicings") == nullptr);
    CHECK (casal::usersave::libraryWithNewFiles (*start, t.dir.getChildFile ("absent"), "styles") == nullptr);
}
