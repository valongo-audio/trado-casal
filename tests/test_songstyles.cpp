#include "check.h"
#include "song_fixture.h"

#include "drummer_fixture.h"

#include "DrummerBatch.h"
#include "Library.h"
#include "PatternState.h"
#include "SongIo.h"
#include "SongLibrary.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"

// The song's own styles: they live in DrummerState::songStyles, travel in the project and in the songs, sit on top of the style
// library and go into a song saved from the song.

using namespace trado;
using trado::drummer::DrummerState;

namespace
{
std::string styleText (const std::string& id, const std::string& name = "Own")
{
    return R"({"schema":1,"type":"style","id":")" + id + R"(","name":")" + name + R"(","anchor":[{"id":"a","x":[0,1],)"
           R"("pattern":{"kick":"|X--- ---- X--- ----|","snare":"|---- X--- ---- X---|"}}]})";
}

/** The styles of a song as the same JSON values: the song file re-writes a style's text in its own compact form, the values are what travels. */
bool sameStyles (const std::vector<std::string>& a, const std::vector<std::string>& b)
{
    if (a.size() != b.size())
        return false;

    for (std::size_t i = 0; i < a.size(); ++i)
        if (juce::JSON::toString (juce::JSON::parse (juce::String (a[i])), true) != juce::JSON::toString (juce::JSON::parse (juce::String (b[i])), true))
            return false;

    return true;
}

juce::String asText (const juce::MemoryBlock& block) { return juce::String::fromUTF8 (static_cast<const char*> (block.getData()), static_cast<int> (block.getSize())); }

bool readText (Pattern& p, DrummerState& d, const juce::String& text)
{
    return state::read (p, d, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8()));
}

const style::Style* factoryStyle (const std::string& id)
{
    const auto& s = drummer::fixture::factory (id);
    return s.id.empty() ? nullptr : &s;
}

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("trado_songstyles_" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    ~TempDir() { dir.deleteRecursively(); }
};
} // namespace

TEST (songstyles_travel_in_the_project_state_and_come_back_the_same)
{
    Pattern p;
    DrummerState d;
    d.songStyles = { styleText ("own-a", "Own A"), styleText ("own-b", "Own B") };
    d.recipe (0).style = "own-a";

    juce::MemoryBlock block;
    state::write (p, d, block);
    CHECK (asText (block).startsWith ("<TRADO version=\"1\"") && asText (block).contains ("<STYLE>"));

    Pattern q;
    DrummerState back;
    CHECK (state::read (q, back, block.getData(), static_cast<int> (block.getSize())));
    CHECK (back.songStyles == d.songStyles && back.recipe (0).style == "own-a" && back == d);

    // No styles, no element.
    DrummerState none;
    juce::MemoryBlock plain;
    state::write (p, none, plain);
    CHECK (! asText (plain).contains ("<STYLE"));
}

TEST (songstyles_a_style_that_does_not_validate_or_repeats_an_id_rejects_the_whole_state)
{
    Pattern p;
    DrummerState keep;
    keep.songStyles = { styleText ("keep") };
    const auto row = juce::String ("<ROW id=\"36\" note=\"36\" steps=\"1\"/>");
    const auto wrap = [&row] (const juce::String& styles) { return "<TRADO version=\"1\">" + row + "<DRUMMER advanced=\"0\">" + styles + "</DRUMMER></TRADO>"; };
    const auto one = [] (const std::string& text)
    {
        juce::XmlElement e ("STYLE");
        e.addTextElement (juce::String (text));
        return e.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
    };

    DrummerState d = keep;
    CHECK (readText (p, d, wrap (one (styleText ("fine")))) && d.songStyles.size() == 1);

    d = keep;
    CHECK (! readText (p, d, wrap (one ("not json"))) && d == keep);                                  // does not parse
    CHECK (! readText (p, d, wrap (one (R"({"schema":1,"type":"style","id":"x","name":"X"})"))) && d == keep); // no anchor: invalid
    CHECK (! readText (p, d, wrap (one (styleText ("twice")) + one (styleText ("twice")))) && d == keep);     // an id twice
    CHECK (! readText (p, d, wrap ("<STYLE/>")) && d == keep);                                          // empty
}

TEST (songstyles_travel_in_a_song_and_a_part_song_carries_only_the_one_its_recipe_uses)
{
    Pattern p;
    p.setNumParts (2);
    DrummerState d;
    d.songStyles = { styleText ("used", "Used"), styleText ("other", "Other") };
    d.keptStyles = { "used", "other" }; // they came with the song: a saved song carries them, used or not
    d.recipe (0).style = "used";
    d.recipe (1).style = "rock";

    juce::MemoryBlock song;
    songio::writeSong (p, d, song);
    CHECK (asText (song).contains ("\"schema\": 1") && asText (song).contains ("\"styles\""));

    // The song carries its own two and a copy of the factory rock that the second part names.
    Pattern q;
    DrummerState back;
    CHECK (songio::readSong (q, back, song.getData(), static_cast<int> (song.getSize())));
    CHECK (sameStyles (back.songStyles, { styleText ("used", "Used"), styleText ("other", "Other"), style::factoryStyleText ("rock") }));
    CHECK (back.keptStyles == (std::vector<std::string> { "used", "other", "rock" }));

    juce::MemoryBlock part;
    songio::writePartSong (p, d, 0, part);
    CHECK (asText (part).contains ("\"used\"") && ! asText (part).contains ("\"other\""));
    juce::MemoryBlock other;
    songio::writePartSong (p, d, 1, other);       // the part on a factory style carries a copy of it, and none of the others
    CHECK (asText (other).contains ("\"styles\"") && ! asText (other).contains ("\"used\"") && ! asText (other).contains ("\"other\""));

    // Loading the part song into part 2 of another instance adds its style to that song's own; the same id with other content goes in under a suffixed id and the
    // part takes that one, so no other part of the song changes style.
    Pattern target;
    target.setNumParts (2);
    DrummerState td;
    td.songStyles = { styleText ("used", "Old name"), styleText ("kept", "Kept") };
    CHECK (songio::readSongIntoPart (target, td, 1, part.getData(), static_cast<int> (part.getSize())));
    CHECK (sameStyles (td.songStyles, { styleText ("used", "Old name"), styleText ("kept", "Kept"), styleText ("used-2", "Used") }));
    CHECK (td.recipe (1).style == "used-2");

    Pattern empty;
    empty.setNumParts (2);
    DrummerState ed;
    CHECK (songio::readSongIntoPart (empty, ed, 0, part.getData(), static_cast<int> (part.getSize())) && sameStyles (ed.songStyles, { styleText ("used", "Used") }));
}

TEST (songstyles_sit_on_top_of_the_library_and_win_over_an_id_it_already_has)
{
    const auto base = style::factoryLibrary();                      // a copy
    auto lib = base;
    style::addSongStyles (lib, { styleText ("brand-new", "Aaa first"), styleText ("rock", "My rock") });

    const auto* added = lib.find ("brand-new");
    CHECK (added != nullptr && added->fromSong && ! added->fromUser);
    CHECK (lib.styles.front().style.id == "brand-new");             // sorted by name again: "Aaa first" comes first

    const auto* rock = lib.find ("rock");
    CHECK (rock != nullptr && rock->fromSong && rock->style.name == "My rock");   // inside the song the embedded one wins
    CHECK (lib.styles.size() == base.styles.size() + 1);            // a replacement, not an addition
    CHECK (! lib.notices.empty());

    CHECK (style::factoryLibrary().find ("rock")->style.name != "My rock" && ! style::factoryLibrary().find ("rock")->fromSong); // the factory one is untouched

    auto bad = base;
    style::addSongStyles (bad, { "not json" });
    CHECK (bad.styles.size() == base.styles.size() && bad.discarded.size() == base.discarded.size() + 1);
}

TEST (songstyles_applying_a_song_makes_its_styles_the_songs_and_a_plain_one_clears_them)
{
    const auto withOwn = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T", "styles": [ )" + styleText ("own")
                                                 + R"( ], "parts": [ { "length": 16, "recipe": { "style": "own" } } ] })"));
    CHECK (withOwn.report.ok());

    Pattern p;
    DrummerState d;
    d.songStyles = { styleText ("previous") };
    undo::SectionStacks stacks;

    const auto planned = drummer::batch::plan (withOwn.value, drummer::batch::rowsOf (p));
    CHECK (planned.ok() && planned.songStyles.size() == 1);
    CHECK (drummer::batch::write (planned, p, d, stacks));
    CHECK (d.songStyles == planned.songStyles && d.recipe (0).style == "own");

    const auto plain = songfile::parseAndValidate (testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "T", "parts": [ { "length": 16, "recipe": { "style": "rock" } } ] })"));
    CHECK (drummer::batch::write (drummer::batch::plan (plain.value, drummer::batch::rowsOf (p)), p, d, stacks));
    CHECK (d.songStyles.size() == 1 && d.keptStyles == (std::vector<std::string> { "rock" })); // the previous song's styles are gone, this one's rock is the song's
}

TEST (songstyles_a_song_saved_as_a_song_embeds_the_styles_its_recipes_use)
{
    TempDir t;
    t.dir.createDirectory();

    Pattern p;
    p.setNumParts (2);
    p.setNumStepsAt (0, 16);
    p.setNumStepsAt (1, 16);
    DrummerState d;
    d.songStyles = { styleText ("used", "Used"), styleText ("idle", "Idle") };
    d.recipe (0).style = "used";
    d.recipe (1).style = "rock";

    auto library = style::factoryLibrary();
    style::addSongStyles (library, d.songStyles);

    songfile::SavedCount count;
    CHECK (songfile::saveSong (p, d, t.dir, "Mine", &count));
    CHECK (count.editedParts == 2 && count.manualParts == 0);                  // the part on the song's own style went as a recipe with its rows

    const auto listed = songfile::loadSongs (t.dir);
    const songfile::SongEntry* mine = nullptr;

    for (const auto& e : listed.songs)
        if (e.value.name == "Mine")
            mine = &e;

    CHECK (mine != nullptr && listed.discarded.empty());
    CHECK (mine != nullptr && mine->value.styles.size() == 2 && mine->value.styles[0].style.id == "used" && mine->value.styles[1].style.id == "rock"); // the used ones, the idle one is not kept

    // Without the song's styles in the state the part on "used" cannot carry its recipe: it goes as its cells (the recipe on a style nobody has could not be read).
    DrummerState bare = d;
    bare.songStyles.clear();
    songfile::SavedCount manual;
    CHECK (songfile::saveSong (p, bare, t.dir, "Bare", &manual) && manual.editedParts == 1 && manual.recipeParts == 0 && manual.manualParts == 1);
}

// --- A song embeds the styles of the user's Styles/ folder its recipes use  ----------------------------------------------

namespace
{
/** A song of two recipe parts on `ids` (a factory style or a user one), as the Drummer writes it, in `p` and `d`; the song's own styles are cleared, as when
    the styles come from the user's folder and not from a loaded song. */
void makeUserSong (Pattern& p, DrummerState& d, const std::vector<std::string>& ids, const std::vector<std::string>& styles)
{
    std::string embedded;

    for (const auto& text : styles)
        embedded += (embedded.empty() ? "" : ",") + text;

    std::string parts;

    for (const auto& id : ids)
        parts += (parts.empty() ? "" : ",") + std::string (R"({ "length": 16, "recipe": { "style": ")") + id + R"(", "x": 0.5, "y": 0.5 } })";

    const auto text = R"({ "schema": 1, "type": "song", "name": "T", "styles": [ )" + embedded + R"( ], "parts": [ )" + parts + " ] }";
    const auto r = songfile::parseAndValidate (testsong::withFactoryStyles (text));
    CHECK (r.parsed && r.report.numErrors() == 0);
    undo::SectionStacks stacks;
    CHECK (drummer::batch::write (drummer::batch::plan (r.value, drummer::batch::rowsOf (p)), p, d, stacks));
    d.songStyles.clear();
}

std::vector<std::string> idsOf (const songfile::SongFile& t)
{
    std::vector<std::string> ids;

    for (const auto& e : t.styles)
        ids.push_back (e.style.id);

    return ids;
}
} // namespace

TEST (songstyles_a_user_style_the_recipes_use_is_embedded_once_and_the_song_needs_nothing_installed)
{
    TempDir t;
    const auto userDir = t.dir.getChildFile ("Styles");
    CHECK (userDir.createDirectory().wasOk());
    CHECK (userDir.getChildFile ("techno").createDirectory().wasOk());
    CHECK (userDir.getChildFile ("techno").getChildFile ("mine.json").replaceWithText (juce::String (styleText ("my-user", "Mine"))));
    CHECK (userDir.getChildFile ("idle.json").replaceWithText (juce::String (styleText ("idle-user", "Idle"))));
    const auto panelLibrary = style::loadLibrary (style::embeddedFactory(), userDir);
    CHECK (panelLibrary.find ("my-user") != nullptr && panelLibrary.find ("my-user")->fromUser);

    Pattern p;
    DrummerState d;
    p.setNumParts (3);
    makeUserSong (p, d, { "my-user", "rock", "my-user" }, { styleText ("my-user", "Mine") });
    CHECK (d.songStyles.empty());

    // Saved with the panel's library: one copy of the style, parts as recipes, nothing from the styles it does not use.
    const auto dir = t.dir.getChildFile ("Songs");
    songfile::SavedCount count;
    CHECK (songfile::saveSong (p, d, dir, "With mine", &count, { &panelLibrary, userDir }));
    CHECK (count.editedParts == 3 && count.recipeParts == 0);

    const auto text = songfile::songFile (dir, "With mine").loadFileAsString().toStdString();
    const auto saved = songfile::parseAndValidate (testsong::withFactoryStyles (text));
    CHECK (saved.parsed && saved.report.numErrors() == 0 && idsOf (saved.value) == (std::vector<std::string> { "my-user", "rock" }));
    CHECK (saved.value.parts[0].rows && saved.value.parts[1].rows && saved.value.parts[2].rows && saved.value.parts[0].recipe);

    // In another instance, with no user styles at all (the factory lookup alone), it loads and writes what it did here.
    Pattern q;
    DrummerState dq;
    CHECK (songio::readSong (q, dq, text.data(), static_cast<int> (text.size())));
    CHECK (dq.songStyles.size() == 2 && dq.recipe (0).style == "my-user" && dq.recipe (2).style == "my-user" && dq.recipe (1).style == "rock");

    for (int slot = 0; slot < 3; ++slot)
        for (int r = 0; r < p.getNumRows(); ++r)
            for (int s = 0; s < 16; ++s)
                CHECK (q.getRawAt (slot, r, s) == p.getRawAt (slot, r, s));

    // Without the panel's library the user's style cannot be carried: its parts go as their steps (a recipe nobody can resolve would not read back); the factory rock is copied.
    songfile::SavedCount bare;
    CHECK (songfile::saveSong (p, d, dir, "Without", &bare));
    const auto bareText = songfile::songFile (dir, "Without").loadFileAsString().toStdString();
    const auto bareSong = songfile::parseAndValidate (testsong::withFactoryStyles (bareText));
    CHECK (bareSong.report.ok() && idsOf (bareSong.value) == std::vector<std::string> { "rock" } && bare.manualParts == 2 && bare.editedParts == 1 && bare.recipeParts == 0);

    // One part saved alone carries only its own style; a song style with the same id is not copied twice.
    CHECK (songfile::savePartAsSong (p, d, 1, dir, "Rock only", nullptr, { &panelLibrary, userDir }));
    CHECK (idsOf (songfile::parseAndValidate (songfile::songFile (dir, "Rock only").loadFileAsString().toStdString()).value) == std::vector<std::string> { "rock" });
    d.songStyles = { styleText ("my-user", "From the song") };
    CHECK (songfile::saveSong (p, d, dir, "Twice", nullptr, { &panelLibrary, userDir }));
    const auto twice = songfile::parseAndValidate (testsong::withFactoryStyles (songfile::songFile (dir, "Twice").loadFileAsString().toStdString()));
    CHECK (idsOf (twice.value) == (std::vector<std::string> { "my-user", "rock" }) && twice.value.styles[0].style.name == "From the song"); // the song's own wins
}

TEST (songstyles_a_user_style_in_a_style_file_is_embedded_like_one_in_a_json_file)
{
    TempDir t;
    const auto userDir = t.dir.getChildFile ("Styles");
    CHECK (userDir.createDirectory().wasOk());
    CHECK (userDir.getChildFile ("mine.style").replaceWithText (juce::String (styleText ("my-user", "Mine"))));
    const auto panelLibrary = style::loadLibrary (style::embeddedFactory(), userDir);
    CHECK (panelLibrary.find ("my-user") != nullptr && panelLibrary.find ("my-user")->fileName == "mine.style");

    Pattern p;
    DrummerState d;
    p.setNumParts (2);
    makeUserSong (p, d, { "my-user", "rock" }, { styleText ("my-user", "Mine") });

    // The entry keeps the whole file name, so the song finds mine.style (and not mine.json) and carries the style.
    const auto dir = t.dir.getChildFile ("Songs");
    CHECK (songfile::saveSong (p, d, dir, "With style file", nullptr, { &panelLibrary, userDir }));
    const auto text = songfile::songFile (dir, "With style file").loadFileAsString().toStdString();
    const auto saved = songfile::parseAndValidate (testsong::withFactoryStyles (text));
    CHECK (saved.parsed && saved.report.numErrors() == 0 && idsOf (saved.value) == (std::vector<std::string> { "my-user", "rock" }));
}

TEST (songstyles_a_user_style_that_replaces_a_factory_id_travels_with_the_song)
{
    TempDir t;
    const auto userDir = t.dir.getChildFile ("Styles");
    CHECK (userDir.createDirectory().wasOk());
    CHECK (userDir.getChildFile ("rock.json").replaceWithText (juce::String (styleText ("rock", "My rock"))));
    const auto panelLibrary = style::loadLibrary (style::embeddedFactory(), userDir);
    CHECK (panelLibrary.find ("rock") != nullptr && panelLibrary.find ("rock")->fromUser && panelLibrary.find ("rock")->style.name == "My rock");

    Pattern p;
    DrummerState d;
    p.setNumParts (1);
    makeUserSong (p, d, { "rock" }, { styleText ("rock", "My rock") });
    CHECK (songfile::saveSong (p, d, t.dir.getChildFile ("Songs"), "Mine", nullptr, { &panelLibrary, userDir }));
    const auto saved = songfile::parseAndValidate (testsong::withFactoryStyles (songfile::songFile (t.dir.getChildFile ("Songs"), "Mine").loadFileAsString().toStdString()));
    CHECK (saved.report.numErrors() == 0 && idsOf (saved.value) == std::vector<std::string> { "rock" } && saved.value.styles[0].style.name == "My rock");
    CHECK (saved.value.parts[0].rows && saved.value.parts[0].recipe); // the recipe and the result: the song's rock is the one that writes it
}

TEST (state_v1_full_project_survives_a_round_trip_with_every_field)
{
    // A project that uses every kind of field the v1 state carries: cells, per-part groove and rate, step and track offsets, Song mode and bars,
    // Send to Casal off, CC lanes, generate density and the song's own styles. Writing, reading and writing again must give the same text.
    Pattern p;
    p.set (0, 0, true);
    p.set (1, 4, true);
    p.setGenerateDensity (61);
    p.setSwingAt (2, 58);
    p.setPatternRateAt (2, rate::kDefault);
    p.setStepOffset (0, 0, 7);
    p.setTrackOffset (1, -9);
    p.setPartBarsAt (0, 4);
    p.setPartBarsAt (2, 8);
    p.setSongMode (true);
    p.setSendToCasal (false);
    p.setCcLaneConfig (1, { true, 74, 0, cc::Mode::latch, 16 });
    p.setCcValueAt (1, 0, 3, 99);
    DrummerState d;
    d.song.name = "Full";
    d.songStyles = { styleText ("own-a", "Own A") };
    d.recipe (0).style = "own-a";

    juce::MemoryBlock first;
    state::write (p, d, first);
    CHECK (asText (first).startsWith ("<TRADO version=\"1\""));

    Pattern q;
    DrummerState back;
    CHECK (readText (q, back, asText (first)));
    CHECK (q.get (0, 0) && q.get (1, 4) && q.getGenerateDensity() == 61 && q.getSwingAt (2) == 58 && q.getStepOffset (0, 0) == 7 && q.getTrackOffset (1) == -9);
    CHECK (q.getPartBarsAt (0) == 4 && q.getPartBarsAt (2) == 8 && q.getSongMode() && ! q.getSendToCasal());
    CHECK (q.getCcLaneConfig (1).enabled && q.getCcLaneConfig (1).ccNumber == 74 && q.getCcValueAt (1, 0, 3) == 99);
    CHECK (back.song.name == "Full" && back.songStyles == d.songStyles && back.recipe (0).style == "own-a");

    juce::MemoryBlock second;
    state::write (q, back, second);
    CHECK (asText (first) == asText (second));
}
