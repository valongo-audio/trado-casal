#include "check.h"

#include "CasalExport.h"
#include "CasalSong.h"
#include "CasalSongTemplates.h"
#include "CasalState.h"

// The song is portable: a file carries every block and style it uses, written inside whoever uses it; nothing is looked up in a catalogue.

namespace
{
juce::String error;

juce::String songWith (const juce::String& body) { return R"({"format":"casal-song","version":1,)" + body + "}"; }

const char* const kWide = R"({"name":"Wide","indices":[-2,1,3]})";
const char* const kDrop2 = R"({"name":"My drop two","indices":[-2,0,1,3]})"; // the factory drop 2 under another name: the same block

juce::String style (const juce::String& id, const juce::String& voicing = {}, const juce::String& name = "A style")
{
    return R"({"id":")" + id + R"(","name":")" + name + R"(","kind":"chords",)" + (voicing.isEmpty() ? juce::String() : R"("voicing":)" + voicing + ",")
           + R"("lanes":{"gate":{"length":2,"steps":[1,1]},"pitchA":{"length":2,"steps":[0,2]}}})";
}

juce::var schema (const char* name)
{
    return juce::JSON::parse (juce::File (juce::String (CASAL_DOCS_DIR) + "/" + name));
}

// The keys of an object schema, sorted.
juce::StringArray schemaKeys (const juce::var& object)
{
    juce::StringArray keys;
    if (const auto* o = object["properties"].getDynamicObject())
        for (const auto& p : o->getProperties())
            keys.add (p.name.toString());
    keys.sort (false);
    return keys;
}

juce::StringArray sorted (std::initializer_list<const char*> list)
{
    juce::StringArray keys;
    for (const auto* k : list)
        keys.add (k);
    keys.sort (false);
    return keys;
}
} // namespace

TEST (casal_portable_the_reader_and_the_json_schemas_accept_the_same_keys)
{
    const auto song = schema ("song.schema.json");
    CHECK (song.getDynamicObject() != nullptr);
    CHECK (schemaKeys (song) == sorted (casal::preset::keys::song));
    CHECK (schemaKeys (song["properties"]["tracks"]["items"]) == sorted (casal::preset::keys::track));
    CHECK (schemaKeys (song["properties"]["tracks"]["items"]["properties"]["settings"]) == sorted (casal::preset::keys::settings));
    CHECK (schemaKeys (song["properties"]["tracks"]["items"]["properties"]["settings"]["properties"]["slide"]) == sorted (casal::preset::keys::slide));
    CHECK (schemaKeys (song["properties"]["parts"]["items"]) == sorted (casal::preset::keys::part));
    CHECK (schemaKeys (song["properties"]["parts"]["items"]["properties"]["chord"]) == sorted (casal::preset::keys::chord));
    CHECK (schemaKeys (song["$defs"]["key"]) == sorted (casal::preset::keys::songKey));
    const auto pattern = song["$defs"]["pattern"];
    CHECK (schemaKeys (pattern) == sorted (casal::preset::keys::pattern));
    CHECK (schemaKeys (pattern["properties"]["recipe"]) == sorted (casal::preset::keys::recipe));
    CHECK (schemaKeys (pattern["properties"]["voice"]) == sorted (casal::preset::keys::voice));
    CHECK (schemaKeys (pattern["properties"]["chord"]) == sorted (casal::preset::keys::chord));
    CHECK (schemaKeys (pattern["properties"]["chord"]["properties"]["cells"]["items"]) == sorted (casal::preset::keys::chordCell));
    juce::StringArray lanes;
    for (int l = 0; l < casal::kLanes; ++l)
        lanes.add (casal::preset::kLaneKeys[l]);
    lanes.sort (false);
    CHECK (schemaKeys (pattern["properties"]["lanes"]) == lanes);
    juce::StringArray everyLaneKey; // the union over the lanes: `rate` is not on every lane and `controller` only on the CC ones
    for (int l = 0; l < casal::kLanes; ++l)
        for (const auto& k : schemaKeys (pattern["properties"]["lanes"]["properties"][juce::Identifier (casal::preset::kLaneKeys[l])]))
            everyLaneKey.addIfNotAlreadyThere (k);
    everyLaneKey.sort (false);
    CHECK (everyLaneKey == sorted (casal::preset::keys::lane));

    // Every block says the same as the reader: the keys of a voicing, a strum and a passing chord.
    const auto data = schema ("data.schema.json");
    CHECK (schemaKeys (data["$defs"]["voicingBlock"]) == sorted (casal::blocks::blockKeys (casal::blocks::VoicingKind)));
    CHECK (schemaKeys (data["$defs"]["strumBlock"]) == sorted (casal::blocks::blockKeys (casal::blocks::StrumKind)));
    CHECK (schemaKeys (data["$defs"]["passingBlock"]) == sorted (casal::blocks::blockKeys (casal::blocks::PassingKind)));
}

TEST (casal_portable_no_factory_style_cites_a_voicing_a_strum_or_a_passing_chord_by_id)
{
    int styles = 0, blocks = 0;
    for (const auto& entry : casal::datafiles::factoryEntries ("styles"))
    {
        ++styles;
        for (const char* key : { "voicing", "strum", "passing" })
        {
            CHECK (! entry[juce::Identifier (key)].isString()); // an object with its name and content
            blocks += casal::music::isObj (entry[juce::Identifier (key)]) ? 1 : 0;
        }
    }
    CHECK (styles == casal::factoryStyles().size() && styles > 0 && blocks > 0);

    // The factory data files of the songs carry no `data` and no id either.
    for (const auto& t : casal::factorySongTemplates())
    {
        const auto file = juce::JSON::parse (t.text);
        CHECK (! file.hasProperty ("data"));
        const auto tracks = file["tracks"];
        for (const auto& track : *tracks.getArray())
            for (const auto& pattern : *track["patterns"].getArray())
            {
                const auto voice = pattern["voice"];
                CHECK (! voice.hasProperty ("voicing") || casal::music::isObj (voice["voicing"]));
                for (const char* key : { "strum", "passing" })
                    CHECK (! voice.hasProperty (key) || casal::music::isObj (voice[juce::Identifier (key)]) || voice[juce::Identifier (key)].toString() == "none");
            }
    }
}

TEST (casal_portable_the_factory_qualities_are_frozen_because_songs_name_them)
{
    // A song names a factory quality by id ("m7"): renaming or removing one breaks every song. New ones go at the end.
    const char* const frozen[] = { "maj", "min", "dim", "aug", "sus2", "sus4", "power", "6", "m6", "7", "maj7", "m7", "mmaj7", "m7b5", "dim7", "7sus4", "add9", "madd9", "9", "maj9", "m9", "m11" };
    const auto& q = casal::factoryQualities();
    CHECK (q.size >= (int) (sizeof frozen / sizeof frozen[0]));
    for (size_t i = 0; i < sizeof frozen / sizeof frozen[0] && (int) i < q.size; ++i)
        CHECK (q.items[i].id == frozen[i]);
}

TEST (casal_portable_a_block_is_one_entry_however_many_use_it_and_a_factory_block_needs_no_copy)
{
    const auto factory = casal::factoryLibrary();
    const auto text = songWith (R"("tracks":[{"name":"Chords","styles":[)" + style ("one", kWide) + "," + style ("two", kWide, "Another") + R"(],
        "patterns":[{"recipe":{"style":"one"},"voice":{"voicing":)" + juce::String (kWide) + R"(}},{"recipe":{"style":"two"},"voice":{"voicing":)" + juce::String (kDrop2) + R"(}}]}]})");
    const auto s = casal::readSongFile (text, &error);
    CHECK (s.has_value() && error.isEmpty());
    if (! s)
        return;
    const auto& lib = *s->library;

    // Three mentions of "Wide" are one entry; the factory drop 2 under another name is the factory entry.
    CHECK (lib.music.voicings.size == factory->music.voicings.size + 1);
    const int wide = lib.music.voicings.indexOf ("wide");
    CHECK (wide == factory->music.voicings.size);
    CHECK (s->tracks[0].bank.patterns[0].voicing == wide);
    CHECK (s->tracks[0].bank.patterns[1].voicing == factory->music.voicings.indexOf ("drop2"));
    CHECK (lib.styles.names.indexOf ("one") >= 0 && lib.styles.names.indexOf ("two") >= 0);
}

TEST (casal_portable_a_recipe_names_a_style_of_its_own_track_and_nothing_else)
{
    const auto text = [] (const juce::String& recipeStyle)
    {
        return songWith (R"("tracks":[{"name":"Chords","styles":[)" + style ("mine") + R"(],"patterns":[{"recipe":{"style":")" + recipeStyle + R"("}}]},
                                      {"name":"Bass","styles":[)" + style ("other") + R"(],"patterns":[{}]}]})");
    };
    CHECK (casal::readSongFile (text ("mine"), &error).has_value());
    CHECK (! casal::readSongFile (text ("other"), &error).has_value() && error.contains ("other") && error.contains ("track"));          // the other track's
    CHECK (! casal::readSongFile (text ("epic-trance"), &error).has_value() && error.contains ("epic-trance"));                          // a factory one, not carried
    CHECK (! casal::readSongFile (songWith (R"("tracks":[{"name":"a","styles":[)" + style ("x") + "," + style ("x") + R"(],"patterns":[{}]}]})"), &error).has_value()
           && error.contains ("twice"));
    CHECK (! casal::readSongFile (songWith (R"("tracks":[{"name":"a","styles":[)" + style ("x", R"({"name":"v","indices":[0,0]})") + R"(],"patterns":[{}]}]})"), &error).has_value());
    CHECK (! casal::readSongFile (songWith (R"("tracks":[{"name":"a","styles":[)" + style ("x", R"("drop2")") + R"(],"patterns":[{}]}]})"), &error).has_value()
           && error.contains ("inside"));
}

TEST (casal_portable_a_style_whose_id_is_taken_by_another_gets_a_suffix_and_its_tracks_keep_their_own)
{
    const auto factory = casal::factoryLibrary();
    const auto some = factory->styles.names.id.front(); // a factory style id, with other content in the song
    const auto text = songWith (R"("tracks":[{"name":"A","styles":[)" + style (juce::String (some), {}, "Mine") + R"(],"patterns":[{"recipe":{"style":")" + juce::String (some) + R"("}}]},
        {"name":"B","styles":[)" + style ("shared") + "," + style ("clash", {}, "One") + R"(],"patterns":[{"recipe":{"style":"shared"}}]},
        {"name":"C","styles":[)" + style ("shared") + "," + style ("clash", {}, "Two") + R"(],"patterns":[{"recipe":{"style":"clash"}}]}]})");
    error = {};
    const auto s = casal::readSongFile (text, &error);
    CHECK (s.has_value() && error.isEmpty());
    if (! s)
        return;
    const auto& lib = *s->library;
    CHECK (lib.styles.size() == factory->styles.size() + 4); // the first style as <id>-2, one "shared" (the two tracks carry the same), and the two "clash" under different ids
    CHECK (lib.styles.names.indexOf (some + "-2") >= 0 && lib.styles.names.indexOf (some) == factory->styles.names.indexOf (some)); // the factory one is untouched
    CHECK (s->tracks[0].bank.recipes[0].style == some + "-2");
    CHECK (s->tracks[1].bank.recipes[0].style == "shared" && s->tracks[2].bank.recipes[0].style == "clash-2");
    CHECK (lib.styles.names.indexOf ("clash") >= 0);
}

TEST (casal_portable_a_song_saved_and_read_again_gives_the_same_notes_and_carries_what_it_uses)
{
    const auto text = songWith (R"("progressions":[],"parts":[{"name":"Verse","chord":{"cells":[{"degree":0},{"degree":3}]}}],
        "tracks":[{"name":"Chords","styles":[)" + style ("mine", kWide) + R"(],"patterns":[{"recipe":{"style":"mine","seed":4},"voice":{"mode":"chord","voicing":)" + juce::String (kWide) + R"(,"strum":"none","passing":"none"}}]}]})");
    const auto s = casal::readSongFile (text, &error);
    CHECK (s.has_value());
    if (! s)
        return;
    const auto bank = casal::instanceBank (*s, 0);
    const std::array<std::string, casal::kPatterns> none {};
    const auto saved = casal::writeSongFile (s->root, "Chords", false, bank, *s->library, none, none);

    // The file names no id and has no `data`; the style and the voicing are inside; reading it back gives the same bank.
    CHECK (! saved.contains ("\"data\"") && saved.contains ("\"styles\"") && saved.contains ("\"mine\"") && saved.contains ("\"indices\"") && ! saved.contains ("\"voicing\": \"wide\""));
    error = {};
    const auto again = casal::readSongFile (saved, &error);
    CHECK (again.has_value() && error.isEmpty());
    if (! again)
        return;
    const auto bank2 = casal::instanceBank (*again, 0);
    CHECK (bank2.patterns[0].steps == bank.patterns[0].steps && bank2.patterns[0].voicing == bank.patterns[0].voicing && bank2.recipes[0] == bank.recipes[0]);

    // The MIDI is the same (the real engine, as the exporter runs it).
    casal::Pattern a, b;
    a.load (bank.patterns[0]);
    b.load (bank2.patterns[0]);
    const auto notes = [] (const juce::MidiFile& f)
    {
        std::vector<int> v;
        const auto* t = f.getTrack (0);
        for (int i = 0; i < t->getNumEvents(); ++i)
            if (t->getEventPointer (i)->message.isNoteOn())
                v.push_back (t->getEventPointer (i)->message.getNoteNumber() * 100000 + (int) t->getEventPointer (i)->message.getTimeStamp());
        return v;
    };
    CHECK (notes (casal::exportMidi (a, s->library->shapes, 2)) == notes (casal::exportMidi (b, again->library->shapes, 2)));
}

TEST (casal_portable_the_state_names_the_voicing_by_key_not_by_position)
{
    const auto s = casal::readSongFile (songWith (R"("tracks":[{"name":"Chords","patterns":[{"voice":{"voicing":)" + juce::String (kWide) + R"(}}]}]})"), &error);
    CHECK (s.has_value());
    if (! s)
        return;
    auto bank = casal::instanceBank (*s, 0);
    const auto xml = casal::writeState (bank, s->library->custom, &s->library->music);
    CHECK (xml->getChildByName ("PATTERN")->getStringAttribute ("voicing") == "wide" && xml->getChildByName ("PATTERN")->getStringAttribute ("strum") == "none");
    const auto back = casal::readState (xml.get(), nullptr, &s->library->music);
    CHECK (back.has_value() && back->patterns[0].voicing == bank.patterns[0].voicing);
    CHECK (! casal::readState (xml.get(), nullptr, &casal::factoryLibrary()->music).has_value()); // a key the tables do not have rejects the state
}

// --- a style suggests swing, humanize, register and chord mode when it is chosen -----------------------------------------------------------------------------

TEST (casal_portable_a_style_suggests_what_the_part_takes_when_it_is_chosen)
{
    const casal::StyleSources sources = casal::factoryLibrary()->sources();
    const auto parse = [&] (const juce::String& suggested)
    {
        error = {};
        return casal::parseStyles (R"({"schema":1,"styles":[{"id":"s","name":"S","suggested":)" + suggested + R"(,"lanes":{"gate":{"length":2,"steps":[1,1]}}}]})", sources, &error);
    };
    const auto ok = parse (R"({"swing":62,"humanize_velocity":8,"humanize_timing_ms":5,"register":[36,52],"harmony":{"sameShape":"min"}})");
    CHECK (ok.has_value());
    if (! ok)
        return;
    const auto& g = ok->items[0].suggested;
    CHECK (g.swing == 62 && g.humanizeVelocity == 8 && g.humanizeTime == 5 && g.registerLow == 36 && g.registerHigh == 52 && g.harmony == 1 && g.shape == casal::factoryQualities().indexOf ("min"));

    auto s = casal::Pattern::emptySnapshot();
    s.voicing = 3;
    casal::applySuggested (s, ok->items[0]);
    CHECK (s.swing == 62 && s.humanizeVelocity == 8 && s.registerLow == 36 && s.registerHigh == 52 && s.harmonize == casal::FixedShape && s.voicing == 3); // the voicing stays

    // Only what the style says changes; "in key" returns to Diatonic.
    auto t = casal::Pattern::emptySnapshot();
    t.harmonize = casal::FixedShape;
    t.swing = 55;
    casal::applySuggested (t, parse (R"({"harmony":"in key"})")->items[0]);
    CHECK (t.harmonize == casal::Diatonic && t.swing == 55);

    for (const char* bad : { R"({"swing":80})", R"({"register":[60,60]})", R"({"register":[0,128]})", R"({"harmony":"loud"})", R"({"harmony":{"sameShape":"nope"}})", R"({"colour":1})", R"([])" })
        CHECK (! parse (bad).has_value() && error.isNotEmpty());
}

#include "CasalFavorites.h"
#include "BrowserFilter.h"

TEST (casal_favorites_are_kept_in_a_file_by_kind_and_id_and_the_filter_shows_only_them)
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal_fav_" + juce::String (juce::Random::getSystemRandom().nextInt64())).getChildFile ("favorites.json");
    CHECK (casal::favorites::load (file).empty()); // no file: none
    std::set<std::string> keys { casal::favorites::keyOf ("style", "alberti"), casal::favorites::keyOf ("progression", "canon") };
    CHECK (casal::favorites::save (keys, file) && casal::favorites::load (file) == keys);
    file.getParentDirectory().deleteRecursively();

    browser::Entry a, b;
    a.id = "a";
    a.favorite = true;
    b.id = "b";
    browser::Filter f;
    CHECK (browser::apply ({ a, b }, f).size() == 2);
    f.favorites = true;
    CHECK (browser::apply ({ a, b }, f).size() == 1);
}
