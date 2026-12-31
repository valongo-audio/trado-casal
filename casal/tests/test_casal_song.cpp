#include "check.h"

#include "CasalSong.h"

namespace
{
const casal::Library& lib() { return *casal::factoryLibrary(); }

juce::String error;
juce::String song (const juce::String& body) { return R"({"format":"casal-song","version":1,)" + body + "}"; }

// A bank whose part 1 has a chord lane of `degrees` and a Gate step, named parts, for a track.
casal::BankSnapshot bankWith (std::initializer_list<int> degrees, int gateStep)
{
    casal::PatternBank b;
    auto& p = b.slot (0);
    p.setChordLength ((int) degrees.size());
    int i = 0;
    for (int d : degrees)
        p.setChord (i++, d, 0);
    p.setStep (casal::Gate, gateStep, 1);
    b.setPartName (0, "Verse");
    b.setPartName (1, "Chorus");
    return b.snapshot();
}
std::array<std::string, casal::kPatterns> noSync() { return {}; }
std::vector<std::string> ids (std::vector<std::string> v) { return v; }
std::optional<casal::SongKey> key (int root, int mode) { return casal::SongKey { root, mode }; }
} // namespace

TEST (casal_song_one_track_shorthand_and_several_tracks_read)
{
    const auto one = casal::readSongFile (song (R"("patterns":[{"name":"Intro"},{}])"), &error);
    CHECK (one.has_value());
    if (one)
        CHECK (one->tracks.size() == 1 && one->tracks[0].name == "Track 1" && one->partNames[0] == "Intro" && casal::instanceBank (*one, 0).names[0] == "Intro");

    const auto many = casal::readSongFile (song (R"("parts":[{"name":"Verse","chord":{"cells":[{"degree":5},{"degree":3}]}},{"name":"Chorus"}],
        "tracks":[{"name":"Chords","patterns":[{"root":"D"},{}]},
                  {"name":"Bass","ownHarmony":true,"patterns":[{"chord":{"cells":[{"degree":1}]}}]}])"), &error);
    CHECK (many.has_value() && many->tracks.size() == 2 && many->trackIndex ("Bass") == 1 && many->trackIndex ("nope") == -1);
    if (! many)
        return;
    CHECK (many->trackFor ("Bass") == 1 && many->trackFor ("nope") == 0 && many->trackFor ("") == 0);
    CHECK (many->partNames[0] == "Verse" && many->partNames[1] == "Chorus" && many->partNames[2].empty());
    const auto chords = casal::instanceBank (*many, 0), bass = casal::instanceBank (*many, 1);
    CHECK (chords.patterns[0].root == 2 && chords.names[0] == "Verse" && chords.names[1] == "Chorus");
    CHECK (chords.patterns[0].chordLength == 2 && chords.patterns[0].chordDegree[0] == 5 && chords.patterns[0].chordDegree[1] == 3); // the part's lane
    CHECK (bass.patterns[0].chordLength == 1 && bass.patterns[0].chordDegree[0] == 1 && bass.names[0] == "Verse");                   // its own lane
    CHECK (chords.valid() && bass.valid());
}

TEST (casal_song_rejects_bad_files_with_a_reason)
{
    const auto bad = [&] (const juce::String& body, const char* why)
    {
        error = {};
        return ! casal::readSongFile (song (body), &error).has_value() && error.contains (why);
    };
    CHECK (bad (R"("patterns":[{}],"tracks":[{"name":"a","patterns":[{}]}])", "not both"));
    CHECK (bad (R"("x":1)", "unknown key 'x'"));
    CHECK (bad (R"("tracks":[])", "1 to 16"));
    CHECK (bad (R"("tracks":[{"patterns":[{}]}])", "name"));
    CHECK (bad (R"("tracks":[{"name":"a","patterns":[{}]},{"name":"a","patterns":[{}]}])", "twice"));
    CHECK (bad (R"("tracks":[{"name":"a","ownHarmony":"yes","patterns":[{}]}])", "ownHarmony"));
    CHECK (bad (R"("tracks":[{"name":"a","patterns":[{"swing":99}]}])", "Track 1"));
    CHECK (bad (R"("tracks":[{"name":"a","patterns":[{}]}],"parts":[5])", "Part 1"));
    CHECK (bad (R"("tracks":[{"name":"a","patterns":[{}]}],"parts":[{"name":5}])", "name"));
    CHECK (bad (R"("tracks":[{"name":"a","patterns":[{}]}],"parts":[{"chord":{"cells":[{"degree":99}]}}])", "degree"));
    juce::String many = R"("tracks":[)";
    for (int i = 0; i <= casal::kMaxTracks; ++i)
        many += juce::String (i ? "," : "") + R"({"name":"t)" + juce::String (i) + R"(","patterns":[{}]})";
    CHECK (bad (many + "]", "1 to 16"));
    CHECK (! casal::readSongFile (R"({"format":"casal-preset","version":1,"patterns":[{}]})", &error).has_value());
}

TEST (casal_song_and_single_track_preset_require_the_v1_header)
{
    for (const auto* version : { "1", "1.0", "2", "1.5", "4294967297", "\"1\"", "true", "null" })
    {
        const auto text = R"({"format":"casal-song","patterns":[{}],"version":)" + juce::String (version) + "}";
        const bool valid = juce::String (version) == "1" || juce::String (version) == "1.0";
        CHECK (casal::readSongFile (text).has_value() == valid);
        CHECK (casal::readPresetFile (text).has_value() == valid);
    }
}

TEST (casal_song_part_bars_read_as_bounded_integers)
{
    const auto part = [] (const char* bars)
    {
        return casal::readSongFile (song (R"("patterns":[{}],"parts":[{"bars":)" + juce::String (bars) + "}]"));
    };
    const auto valid = part ("64.0");
    CHECK (valid && valid->partBars[0] == 64);
    for (const auto* invalid : { "0", "65", "1.5", "4294967297", "\"1\"" })
        CHECK (! part (invalid));
}

TEST (casal_song_track_settings_reject_unknown_keys_in_the_reader_and_schema)
{
    const auto schema = juce::JSON::parse (juce::File (juce::String (CASAL_DOCS_DIR) + "/song.schema.json"));
    const auto settings = schema["properties"]["tracks"]["items"]["properties"]["settings"];
    const auto slide = settings["properties"]["slide"];
    CHECK (settings["additionalProperties"].equalsWithSameType (juce::var (false)));
    CHECK (slide["additionalProperties"].equalsWithSameType (juce::var (false)));

    const auto read = [] (const char* json)
    {
        return casal::readSongFile (song (R"("tracks":[{"name":"Keys","patterns":[{}],"settings":)" + juce::String (json) + "}]"));
    };
    CHECK (read (R"({"slide":{"bendRange":2}})").has_value());
    CHECK (! read (R"({"extra":1})"));
    CHECK (! read (R"({"slide":{"extra":1}})"));
}

TEST (casal_song_two_instances_save_into_the_same_file_without_losing_each_other)
{
    const auto chords = bankWith ({ 0, 3, 4 }, 2), bass = bankWith ({ 0, 3, 4 }, 5);
    // The first instance creates the file: its chord lane becomes the common one of part 1.
    const auto first = casal::writeSongFile ({}, "Chords", false, chords, lib(), noSync(), noSync());
    const auto a = casal::readSongFile (first, &error);
    CHECK (a.has_value() && a->tracks.size() == 1 && a->tracks[0].name == "Chords" && a->partNames[0] == "Verse" && a->partNames[1] == "Chorus");
    if (! a)
        return;
    CHECK (a->partChords[0].has_value() && a->partChords[0]->chordLength == 3 && ! first.contains ("\"chord\"") == false);
    CHECK (a->tracks[0].bank.patterns[0].steps[casal::Gate][2] == 1);

    // The second instance (a Bass) saves into what is on disk: both tracks are there afterwards.
    const auto second = casal::writeSongFile (juce::JSON::parse (first), "Bass", false, bass, lib(), noSync(), noSync());
    const auto b = casal::readSongFile (second, &error);
    CHECK (b.has_value() && b->tracks.size() == 2 && b->trackIndex ("Chords") == 0 && b->trackIndex ("Bass") == 1);
    if (! b)
        return;
    CHECK (b->tracks[0].bank.patterns[0].steps[casal::Gate][2] == 1 && b->tracks[1].bank.patterns[0].steps[casal::Gate][5] == 1);

    // Saving again replaces only the own track; the other keeps what it had.
    auto bass2 = bass;
    bass2.patterns[0].steps[casal::Gate][9] = 1;
    const auto third = casal::readSongFile (casal::writeSongFile (juce::JSON::parse (second), "Bass", false, bass2, lib(), noSync(), noSync()), &error);
    CHECK (third.has_value() && third->tracks.size() == 2 && third->tracks[1].bank.patterns[0].steps[casal::Gate][9] == 1 && third->tracks[0].bank.patterns[0].steps[casal::Gate][2] == 1);
}

TEST (casal_song_the_common_chord_lane_is_written_only_when_this_instance_changed_it)
{
    auto original = bankWith ({ 0, 3 }, 1);
    const auto file = casal::writeSongFile ({}, "A", false, original, lib(), noSync(), noSync());
    std::array<std::string, casal::kPatterns> synced;
    for (int i = 0; i < casal::kPatterns; ++i)
        synced[(size_t) i] = casal::chordKey (original.patterns[(size_t) i]);

    // Another instance changed the part's lane in the file; this one did not touch its own: its save leaves the file's lane alone.
    auto changedInFile = original;
    changedInFile.patterns[0].chordLength = 1;
    changedInFile.patterns[0].chordDegree[0] = 6;
    const auto edited = casal::writeSongFile (juce::JSON::parse (file), "B", false, changedInFile, lib(), noSync(), noSync());
    auto stale = original;
    stale.patterns[0].steps[casal::Gate][4] = 1; // this instance changed something else
    const auto saved = casal::readSongFile (casal::writeSongFile (juce::JSON::parse (edited), "A", false, stale, lib(), synced, noSync()), &error);
    CHECK (saved.has_value() && saved->partChords[0]->chordLength == 1 && saved->partChords[0]->chordDegree[0] == 6);

    // Now this instance does change the lane: its version wins.
    auto mine = original;
    mine.patterns[0].chordDegree[1] = 5;
    const auto won = casal::readSongFile (casal::writeSongFile (juce::JSON::parse (edited), "A", false, mine, lib(), synced, noSync()), &error);
    CHECK (won.has_value() && won->partChords[0]->chordLength == 2 && won->partChords[0]->chordDegree[1] == 5);

    CHECK (casal::chordKey (original.patterns[0]) != casal::chordKey (mine.patterns[0]) && casal::chordKey (original.patterns[0]) == synced[0]);
}

TEST (casal_song_own_harmony_keeps_the_chords_in_the_track_rename_and_limits)
{
    const auto b = bankWith ({ 2, 4 }, 1);
    const auto file = casal::writeSongFile ({}, "Lead", true, b, lib(), noSync(), noSync());
    const auto s = casal::readSongFile (file, &error);
    CHECK (s.has_value() && s->tracks[0].ownHarmony && ! s->partChords[0].has_value() && s->tracks[0].bank.patterns[0].chordDegree[0] == 2);

    // Renaming replaces the entry instead of adding one.
    const auto renamed = casal::readSongFile (casal::writeSongFile (juce::JSON::parse (file), "Solo", true, b, lib(), noSync(), noSync(), "Lead"), &error);
    CHECK (renamed.has_value() && renamed->tracks.size() == 1 && renamed->tracks[0].name == "Solo");
    // Saving over a track that exists with the new name takes its place.
    auto two = casal::writeSongFile (juce::JSON::parse (file), "Other", true, b, lib(), noSync(), noSync());
    const auto merged = casal::readSongFile (casal::writeSongFile (juce::JSON::parse (two), "Other", true, b, lib(), noSync(), noSync(), "Lead"), &error);
    CHECK (merged.has_value() && merged->tracks.size() == 1 && merged->tracks[0].name == "Other");

    // A shorthand file (patterns at the top) becomes a list of tracks when another instance saves into it.
    const auto base = juce::JSON::parse (song (R"("patterns":[{"name":"Intro","swing":60}])"));
    const auto grown = casal::readSongFile (casal::writeSongFile (base, "Bass", true, b, lib(), noSync(), noSync()), &error);
    CHECK (grown.has_value() && grown->tracks.size() == 2 && grown->tracks[0].name == "Track 1" && grown->tracks[0].bank.patterns[0].swing == 60);

    // At most 16 tracks: the 17th is not added.
    juce::var growing;
    for (int i = 0; i < casal::kMaxTracks + 1; ++i)
        growing = juce::JSON::parse (casal::writeSongFile (growing, "t" + std::to_string (i), true, b, lib(), noSync(), noSync()));
    CHECK (casal::readSongFile (juce::JSON::toString (growing), &error)->tracks.size() == (size_t) casal::kMaxTracks);

    CHECK (casal::freeTrackName ({ "Bass", "Bass 2" }, "Bass") == "Bass 3" && casal::freeTrackName ({ "Bass" }, "Lead") == "Lead");
}

TEST (casal_song_key_of_the_song_and_modulation_by_part)
{
    const auto s = casal::readSongFile (song (R"("key":{"root":"D","scale":"Dorian"},
        "parts":[{"name":"Verse"},{"name":"Chorus","key":{"root":"G","scale":"Major"}}],
        "tracks":[{"name":"A","patterns":[{"root":"C"},{"root":"C"},{"root":"C"}]},{"name":"B","ownHarmony":true,"patterns":[{},{}]}])"), &error);
    CHECK (s.has_value());
    if (! s)
        return;
    CHECK (s->partKeys[0] == key (2, 4) && s->partKeys[1] == key (7, 0) && s->partKeys[2] == key (2, 4)); // the song's, the part's, the song's
    const auto a = casal::instanceBank (*s, 0), b = casal::instanceBank (*s, 1);
    CHECK (a.patterns[0].root == 2 && a.patterns[0].mode == 4 && a.patterns[1].root == 7 && a.patterns[1].mode == 0 && a.patterns[2].root == 2); // overrides what the pattern wrote
    CHECK (b.patterns[1].root == 7 && b.patterns[11].root == 2); // every track, also the one with its own harmony

    // Without a key anywhere the patterns keep their own.
    const auto plain = casal::readSongFile (song (R"("patterns":[{"root":"F"}])"), &error);
    CHECK (plain.has_value() && ! plain->partKeys[0].has_value() && casal::instanceBank (*plain, 0).patterns[0].root == 5);

    // Bad keys.
    const auto bad = [&] (const juce::String& body, const char* why) { error = {}; return ! casal::readSongFile (song (body), &error).has_value() && error.contains (why); };
    CHECK (bad (R"("key":{"root":"H","scale":"Major"},"patterns":[{}])", "root"));
    CHECK (bad (R"("key":{"root":"C"},"patterns":[{}])", "both"));
    CHECK (bad (R"("key":"C","patterns":[{}])", "key"));
    CHECK (bad (R"("parts":[{"key":{"root":"C","scale":"Klingon"}}],"patterns":[{}])", "Klingon"));
}

TEST (casal_song_a_key_is_written_when_this_instance_changed_it_and_only_for_parts_in_use)
{
    auto b = bankWith ({ 0, 3 }, 1); // parts 1 and 2 are named; part 1 has a note
    b.patterns[0].root = 2; b.patterns[0].mode = 4;
    b.patterns[1].root = 9;
    const auto file = casal::writeSongFile ({}, "A", false, b, lib(), noSync(), noSync());
    const auto s = casal::readSongFile (file, &error);
    CHECK (s.has_value() && s->partKeys[0] == key (2, 4) && s->partKeys[1] == key (9, b.patterns[1].mode) && ! s->partKeys[5].has_value()); // unused part: nothing

    // Another instance modulated part 1 in the file; this one did not change its key: the file's key stays.
    std::array<std::string, casal::kPatterns> syncedKeys;
    for (int i = 0; i < casal::kPatterns; ++i)
        syncedKeys[(size_t) i] = casal::keyKey (b.patterns[(size_t) i]);
    auto edited = juce::JSON::parse (file);
    edited["parts"].getArray()->getReference (0).getDynamicObject()->setProperty ("key", juce::JSON::parse (R"({"root":"F","scale":"Lydian"})"));
    const auto kept = casal::readSongFile (casal::writeSongFile (edited, "A", false, b, lib(), noSync(), syncedKeys), &error);
    CHECK (kept.has_value() && kept->partKeys[0] == key (5, 6));
    // Now it does change: its key wins.
    auto changed = b;
    changed.patterns[0].root = 4;
    const auto won = casal::readSongFile (casal::writeSongFile (edited, "A", false, changed, lib(), noSync(), syncedKeys), &error);
    CHECK (won.has_value() && won->partKeys[0]->root == 4);
}

TEST (casal_song_a_new_key_reaches_the_parts_that_share_it_and_moves_the_ones_that_modulate)
{
    using casal::SongKey;
    casal::SongKeys keys;
    keys.fill ({ 0, 1 });                                              // C minor
    keys[2] = { 7, 1 };                                                // the chorus in G minor
    keys[3] = { 0, 0 };                                                // the bridge in C major
    const auto up = casal::songInKey (keys, 0, casal::steppedKey (keys[0], 1));
    CHECK (up[0] == (SongKey { 1, 1 }) && up[1] == (SongKey { 1, 1 }) && up[31] == (SongKey { 1, 1 }));
    CHECK (up[2] == (SongKey { 8, 1 }) && up[3] == (SongKey { 1, 0 })); // the same distance, their scale
    // Another scale too: only the parts that shared the key take it.
    const auto dorian = casal::songInKey (keys, 0, { 10, 4 });
    CHECK (dorian[1] == (SongKey { 10, 4 }) && dorian[2] == (SongKey { 5, 1 }) && dorian[3] == (SongKey { 10, 0 }));
    // From the part that modulates, the others are the ones that move.
    const auto fromChorus = casal::songInKey (keys, 2, { 9, 1 });
    CHECK (fromChorus[2] == (SongKey { 9, 1 }) && fromChorus[0] == (SongKey { 2, 1 }) && fromChorus[3] == (SongKey { 2, 0 }));
    // Twelve steps up, or one up and one down, come back; the scale never changes.
    auto round = keys;
    for (int i = 0; i < 12; ++i)
        round = casal::songInKey (round, 0, casal::steppedKey (round[0], 1));
    CHECK (round == keys);
    CHECK (casal::steppedKey ({ 0, 5 }, -1) == (SongKey { 11, 5 }));
    CHECK (casal::songInKey (up, 0, casal::steppedKey (up[0], -1)) == keys);
}

#if 0 // off since the legacy factory content was replaced with new progressions
TEST (casal_song_a_part_can_propose_alternative_progressions)
{
    // The progressions a part proposes travel in the song: they are listed in `progressions` (the same as the factory's, so the song needs no other copy).
    const auto carried = [] (std::initializer_list<const char*> wanted)
    {
        juce::String list = R"("progressions":[)";
        bool first = true;
        for (const auto* id : wanted)
            for (const auto& e : casal::datafiles::factoryEntries ("progressions"))
                if (e["id"].toString() == id)
                {
                    auto copy = juce::JSON::parse (juce::JSON::toString (e, true));
                    copy.getDynamicObject()->removeProperty ("category");
                    list += (first ? "" : ",") + juce::JSON::toString (copy, true);
                    first = false;
                }
        return list + "],";
    };
    const auto s = casal::readSongFile (song (carried ({ "pop", "canon" }) + R"("parts":[{"name":"Verse","alternatives":["pop","canon"]},{}],"patterns":[{},{}])"), &error);
    CHECK (s.has_value() && s->partAlternatives[0] == ids ({ "pop", "canon" }) && s->partAlternatives[1].empty());
    const auto bad = [&] (const juce::String& alt, const char* why) { error = {}; return ! casal::readSongFile (song (carried ({ "pop" }) + R"("parts":[{"alternatives":)" + alt + R"(}],"patterns":[{}])"), &error).has_value() && error.contains (why); };
    CHECK (bad (R"(["no-such-progression"])", "no-such-progression"));
    CHECK (bad (R"(["canon"])", "canon"));                                    // a factory progression the song does not carry
    CHECK (bad (R"("pop")", "alternatives") && bad (R"([5])", "alternative"));
    // Saving into a file keeps the alternatives (and the progressions that carry them) another author wrote.
    const auto base = juce::JSON::parse (song (carried ({ "pop" }) + R"("parts":[{"alternatives":["pop"]}],"patterns":[{"name":"Verse"}])"));
    const auto text = casal::writeSongFile (base, "Bass", false, bankWith ({ 0, 3 }, 1), lib(), noSync(), noSync());
    const auto back = casal::readSongFile (text, &error);
    CHECK (back.has_value() && back->partAlternatives[0] == ids ({ "pop" }) && text.contains ("\"progressions\""));
}
#endif

TEST (casal_song_says_its_bpm_use_and_energy_and_rejects_bad_values)
{
    const auto base = R"("tracks":[{"name":"Bass","patterns":[{"lanes":{"gate":{"steps":[1]}}}]}])";
    const auto ok = casal::readSongFile (song (R"("bpm":116,"use":"dance","energy":4,)" + juce::String (base)), &error);
    CHECK (ok && ok->bpm == 116 && ok->use == "dance" && ok->energy == 4);
    const auto none = casal::readSongFile (song (base), &error);
    CHECK (none && none->bpm == 0 && none->use.empty() && none->energy == 0);          // all three are optional
    for (const char* bad : { R"("bpm":10,)", R"("bpm":301,)", R"("bpm":"fast",)", R"("energy":0,)", R"("energy":6,)", R"("use":"",)", R"("use":7,)",
                             R"("use":"a use that is much too long to be a tag",)" })
        CHECK (! casal::readSongFile (song (juce::String (bad) + base), &error).has_value());
    CHECK (error.contains ("The song"));

    // It travels with the file: a save keeps what the song says about itself.
    const auto written = casal::writeSongFile (ok->root, "Bass", false, casal::instanceBank (*ok, 0), lib(), noSync(), noSync());
    const auto again = casal::readSongFile (written, &error);
    CHECK (again && again->bpm == 116 && again->use == "dance" && again->energy == 4);
}

TEST (casal_song_info_is_read_validated_and_written_into_the_root)
{
    // what the Song info dialog edits. An empty field is removed, so the file does not keep stale keys.
    juce::var root = juce::JSON::parse (R"({"format":"casal-song","version":1,"name":"Old","bpm":100,"tags":["pop","calm"],"description":"d"})");
    auto info = casal::songInfoOf (root);
    CHECK (info.name == "Old" && info.bpm == 100 && info.tags.size() == 2 && info.use.empty() && info.energy == 0);

    info.name = "New";
    info.use = "dance";
    info.energy = 4;
    info.bpm = 0;
    info.description.clear();
    info.tags = { "house", "dark" };
    CHECK (casal::validateSongInfo (info).isEmpty());
    casal::applySongInfo (root, info);
    CHECK (root["name"].toString() == "New" && root["use"].toString() == "dance" && (int) root["energy"] == 4);
    CHECK (! root.hasProperty ("bpm") && ! root.hasProperty ("description") && root["tags"].getArray()->size() == 2);

    auto back = casal::songInfoOf (root);
    CHECK (back.tags.size() == 2 && back.tags.front() == "house" && back.name == "New");

    auto bad = info;
    bad.bpm = 20;
    CHECK (casal::validateSongInfo (bad).isNotEmpty());
    bad = info;
    bad.use = "a use that is much too long to be a tag";
    CHECK (casal::validateSongInfo (bad).isNotEmpty());
    bad = info;
    bad.energy = 6;
    CHECK (casal::validateSongInfo (bad).isNotEmpty());

    // What the dialog writes is what readSongFile accepts.
    juce::var song = juce::JSON::parse (R"({"format":"casal-song","version":1,"tracks":[{"name":"Bass","patterns":[{"lanes":{"gate":{"steps":[1]}}}]}]})");
    casal::applySongInfo (song, info);
    const auto read = casal::readSongFile (juce::JSON::toString (song, true), &error);
    CHECK (read && read->use == "dance" && read->energy == 4);
}

TEST (casal_song_a_track_carries_what_changes_its_midi_and_loads_it)
{
    auto bank = bankWith ({ 0, 4 }, 0);
    bank.patterns[0].root = 2;
    bank.patterns[0].mode = 6;
    bank.patterns[0].registerLow = 60;
    bank.patterns[0].registerHigh = 84;
    bank.advMode = casal::AdvMidi;
    bank.slideMode = 1;
    bank.bendRange = 12;
    bank.portaTime = 90;
    bank.active = 1;
    bank.followOn = true;  // performance and instrument settings are not the song's
    bank.recallNote = 36;
    bank.trackOffset = 20;
    const auto text = casal::writeSongFile ({}, "Chords", false, bank, lib(), noSync(), noSync());
    const auto back = casal::readSongFile (text, &error);
    CHECK (back.has_value());
    if (! back)
        return;
    const auto& t = back->tracks[0];
    CHECK (t.hasSettings && t.bank.advMode == casal::AdvMidi && t.bank.slideMode == 1 && t.bank.bendRange == 12 && t.bank.portaTime == 90 && t.bank.active == 1);
    CHECK (! t.bank.followOn && t.bank.recallNote == casal::kRecallDefaultNote && t.bank.trackOffset == 0);
    CHECK (text.indexOf ("trackOffset") < 0 && text.indexOf ("input") < 0 && text.indexOf ("recall\"") < 0 && text.indexOf ("sync") < 0);

    // What the user saved comes back as it was: the key, the register, the chords and every lane of every part.
    const auto loaded = casal::instanceBank (*back, 0);
    for (int i = 0; i < casal::kPatterns; ++i)
    {
        auto expected = bank.patterns[(size_t) i];
        for (int c = expected.chordLength; c < casal::kMaxChords; ++c) // the cells past the length of the lane are never played and not saved
            expected.chordDegree[(size_t) c] = expected.chordQuality[(size_t) c] = expected.chordSteps[(size_t) c] = 0;
        CHECK (loaded.patterns[(size_t) i] == expected);
    }

    const auto plain = casal::readSongFile (song (R"("patterns":[{}])"), &error);
    CHECK (plain.has_value() && ! plain->tracks[0].hasSettings);
    CHECK (! casal::readSongFile (song (R"("tracks":[{"name":"A","settings":{"advance":"fast"},"patterns":[{}]}])"), &error).has_value());
    CHECK (! casal::readSongFile (song (R"("tracks":[{"name":"A","settings":{"slide":{"bendRange":99}},"patterns":[{}]}])"), &error).has_value());
}

// the working copy of a song. What the editor does when a track is switched: the track's edits are written into the song text with
// writeSongFile (nothing on disk), the other track is read back from it, and going back finds the first track as it was.
TEST (casal_song_working_copy_keeps_the_edits_of_a_track_and_lends_its_chords_to_the_others)
{
    // The song as the file has it: Chords and Bass share the part's chord lane (two chords).
    auto original = casal::writeSongFile ({}, "Chords", false, bankWith ({0, 5}, 1), lib(), noSync(), noSync());
    original = casal::writeSongFile (juce::JSON::parse (original), "Bass", false, bankWith ({0, 5}, 2), lib(), noSync(), noSync());
    const auto firstRead = casal::readSongFile (original, &error);
    CHECK (firstRead.has_value());
    if (! firstRead)
        return;
    const auto cleanChords = casal::instanceBank (*firstRead, firstRead->trackIndex ("Chords"));
    CHECK (casal::sameWork (cleanChords, casal::instanceBank (*firstRead, firstRead->trackIndex ("Chords"))));

    // The user edits the Chords track: four chords and a different Gate step. It no longer equals what was loaded.
    auto edited = cleanChords;
    edited.patterns[0] = bankWith ({0, 5, 3, 4}, 7).patterns[0];
    CHECK (! casal::sameWork (edited, cleanChords));

    // Switching to Bass: the edits are folded into the working copy (the text), the file is not touched.
    const auto synced = [&] { std::array<std::string, casal::kPatterns> k; for (int i = 0; i < casal::kPatterns; ++i) k[(size_t) i] = casal::chordKey (cleanChords.patterns[(size_t) i]); return k; }();
    const auto working = casal::writeSongFile (juce::JSON::parse (original), "Chords", false, edited, lib(), synced, noSync());
    const auto afterSwitch = casal::readSongFile (working, &error);
    CHECK (afterSwitch.has_value());
    if (! afterSwitch)
        return;

    // Bass adopts the four chords (they are common to the tracks) and keeps its own Gate step.
    const auto bass = casal::instanceBank (*afterSwitch, afterSwitch->trackIndex ("Bass"));
    CHECK (bass.patterns[0].chordLength == 4 && bass.patterns[0].chordDegree[2] == 3 && bass.patterns[0].chordDegree[3] == 4);
    const auto bassBefore = casal::instanceBank (*firstRead, firstRead->trackIndex ("Bass"));
    CHECK (bass.patterns[0].steps[casal::Gate] == bassBefore.patterns[0].steps[casal::Gate]); // its own pattern is untouched

    // Back to Chords: everything the user did is there.
    const auto back = casal::instanceBank (*afterSwitch, afterSwitch->trackIndex ("Chords"));
    CHECK (back.patterns[0].chordLength == 4 && back.patterns[0].steps[casal::Gate][7] == 1);
    CHECK (back.patterns[0].steps[casal::Gate] == edited.patterns[0].steps[casal::Gate]);

    // The original text (the file on disk) still has the old two chords in Chords.
    const auto disk = casal::readSongFile (original, &error);
    CHECK (disk && casal::instanceBank (*disk, disk->trackIndex ("Chords")).patterns[0].chordLength == 2);
}

TEST (casal_song_clear_keeps_the_harmony_of_a_song_part)
{
    auto had = casal::Pattern::defaultSnapshot();
    had.root = 4;
    had.mode = 1;
    had.chordLength = 3;
    had.chordDegree[1] = 5;
    casal::SongLink link;
    const auto empty = casal::Pattern::emptySnapshot();
    const auto free = casal::clearedPart (had, link); // no song: everything goes
    CHECK (free == empty);
    link.track = "Bass";
    const auto kept = casal::clearedPart (had, link);
    CHECK (kept.root == 4 && kept.mode == 1 && kept.chordLength == 3 && kept.chordDegree[1] == 5);
    CHECK (kept.steps == empty.steps);
    link.ownHarmony = true; // its chords are the track's: they go
    const auto own = casal::clearedPart (had, link);
    CHECK (own.root == 4 && own.chordLength == empty.chordLength && own.chordDegree == empty.chordDegree);
}

TEST (casal_song_track_ops_add_duplicate_rename_move_delete_and_keep_common_harmony)
{
    // Start with a 1-track song written via writeSongFile (Chords with Verse + Chorus and 3-chord harmony)
    const auto chords = bankWith ({ 0, 3, 4 }, 2);
    const auto initial = casal::writeSongFile ({}, "Chords", false, chords, lib(), noSync(), noSync());

    // Add a Bass track: empty lanes, inherits common parts, keys and chords (ownHarmony = false)
    const auto withBass = casal::addTrack (juce::JSON::parse (initial), "Bass");
    CHECK (withBass.has_value());
    const auto s1 = casal::readSongFile (*withBass, &error);
    CHECK (s1.has_value() && s1->tracks.size() == 2 && s1->tracks[0].name == "Chords" && s1->tracks[1].name == "Bass");
    if (! s1)
        return;
    CHECK (! s1->tracks[1].ownHarmony);
    const auto bassBank = casal::instanceBank (*s1, 1);
    CHECK (bassBank.names[0] == "Verse" && bassBank.names[1] == "Chorus");
    CHECK (bassBank.patterns[0].chordLength == 3 && bassBank.patterns[0].chordDegree[1] == 3 && bassBank.patterns[0].chordDegree[2] == 4);
    CHECK (bassBank.patterns[0].steps[casal::Gate][2] == 0); // empty gate lane

    // Duplicate Chords right after it -> [Chords, Chords 2, Bass]
    const auto withDup = casal::duplicateTrack (juce::JSON::parse (*withBass), "Chords", "Chords 2");
    CHECK (withDup.has_value());
    const auto s2 = casal::readSongFile (*withDup, &error);
    CHECK (s2.has_value() && s2->tracks.size() == 3 && s2->tracks[1].name == "Chords 2" && s2->tracks[2].name == "Bass");
    if (! s2)
        return;
    CHECK (casal::instanceBank (*s2, 1).patterns[0].steps[casal::Gate][2] == 1); // copied notes

    // Rename Chords 2 -> Pad
    const auto renamed = casal::renameTrack (juce::JSON::parse (*withDup), "Chords 2", "Pad");
    CHECK (renamed.has_value());
    const auto s3 = casal::readSongFile (*renamed, &error);
    CHECK (s3.has_value() && s3->tracks[1].name == "Pad");

    // Move Bass earlier -> [Chords, Bass, Pad], and reject out-of-bounds moves
    const auto moved = casal::moveTrack (juce::JSON::parse (*renamed), "Bass", -1);
    CHECK (moved.has_value());
    const auto s4 = casal::readSongFile (*moved, &error);
    CHECK (s4.has_value() && s4->tracks[0].name == "Chords" && s4->tracks[1].name == "Bass" && s4->tracks[2].name == "Pad");
    CHECK (! casal::moveTrack (juce::JSON::parse (*moved), "Chords", -1).has_value());
    CHECK (! casal::moveTrack (juce::JSON::parse (*moved), "Pad", +1).has_value());

    // Delete Chords -> [Bass, Pad]; common harmony and part names remain intact
    const auto deleted = casal::deleteTrack (juce::JSON::parse (*moved), "Chords");
    CHECK (deleted.has_value());
    const auto s5 = casal::readSongFile (*deleted, &error);
    CHECK (s5.has_value() && s5->tracks.size() == 2 && s5->tracks[0].name == "Bass" && s5->tracks[1].name == "Pad");
    if (! s5)
        return;
    const auto bassAfter = casal::instanceBank (*s5, 0);
    CHECK (bassAfter.names[0] == "Verse" && bassAfter.patterns[0].chordLength == 3 && bassAfter.patterns[0].chordDegree[2] == 4);
}

TEST (casal_song_track_ops_enforce_limits_duplicates_and_shorthand_upgrade)
{
    // Single-track shorthand (`patterns` instead of `tracks`) upgrades cleanly on addTrack
    const auto shorthand = song (R"("patterns":[{"name":"Intro"},{}])");
    const auto upgraded = casal::addTrack (juce::JSON::parse (shorthand), "Lead");
    CHECK (upgraded.has_value());
    const auto s = casal::readSongFile (*upgraded, &error);
    CHECK (s.has_value() && s->tracks.size() == 2 && s->tracks[0].name == "Track 1" && s->tracks[1].name == "Lead" && s->partNames[0] == "Intro");

    // Cannot delete the last remaining track
    const auto one = casal::writeSongFile ({}, "Solo", false, bankWith ({ 0, 4 }, 0), lib(), noSync(), noSync());
    CHECK (! casal::deleteTrack (juce::JSON::parse (one), "Solo").has_value());

    // Reject duplicate names, empty names and unknown targets
    CHECK (! casal::addTrack (juce::JSON::parse (one), "Solo").has_value());
    CHECK (! casal::addTrack (juce::JSON::parse (one), "").has_value());
    CHECK (! casal::duplicateTrack (juce::JSON::parse (one), "Solo", "Solo").has_value());
    CHECK (! casal::renameTrack (juce::JSON::parse (one), "Solo", "Solo").has_value());
    CHECK (! casal::renameTrack (juce::JSON::parse (one), "Missing", "Other").has_value());

    // Fill to kMaxTracks (16) and confirm 17th add / duplicate is rejected
    juce::String cur = one;
    for (int i = 2; i <= casal::kMaxTracks; ++i)
    {
        const auto next = casal::addTrack (juce::JSON::parse (cur), "T" + std::to_string (i));
        CHECK (next.has_value());
        cur = *next;
    }
    const auto full = casal::readSongFile (cur, &error);
    CHECK (full.has_value() && (int) full->tracks.size() == casal::kMaxTracks);
    CHECK (! casal::addTrack (juce::JSON::parse (cur), "Overflow").has_value());
    CHECK (! casal::duplicateTrack (juce::JSON::parse (cur), "Solo", "Overflow").has_value());
}

TEST (casal_song_part_ops_keep_all_tracks_and_common_harmony_synchronized)
{
    // Build a 2-track song (Chords + Bass) with 2 distinct parts: Verse (slot 0) and Chorus (slot 1)
    auto chordsBank = bankWith ({ 0, 4 }, 1);
    chordsBank.patterns[1] = chordsBank.patterns[0];
    chordsBank.patterns[1].steps[casal::Gate][1] = 0;
    chordsBank.patterns[1].steps[casal::Gate][4] = 1;
    chordsBank.patterns[1].chordDegree[0] = 5;
    chordsBank.patterns[1].chordDegree[1] = 3;

    auto bassBank = bankWith ({ 0, 4 }, 2);
    bassBank.patterns[1] = bassBank.patterns[0];
    bassBank.patterns[1].steps[casal::Gate][2] = 0;
    bassBank.patterns[1].steps[casal::Gate][6] = 1;
    bassBank.patterns[1].chordDegree[0] = 5;
    bassBank.patterns[1].chordDegree[1] = 3;

    const auto one = casal::writeSongFile ({}, "Chords", false, chordsBank, lib(), noSync(), noSync());
    const auto two = casal::writeSongFile (juce::JSON::parse (one), "Bass", false, bassBank, lib(), noSync(), noSync());

    // Duplicate part 0 (Verse) -> [Verse, Verse, Chorus] in BOTH tracks
    const auto duped = casal::duplicateSongPart (juce::JSON::parse (two), 0);
    CHECK (duped.has_value());
    const auto s1 = casal::readSongFile (*duped, &error);
    CHECK (s1.has_value() && casal::songPartCount (*s1) == 3);
    if (! s1)
        return;
    CHECK (s1->partNames[0] == "Verse" && s1->partNames[1] == "Verse" && s1->partNames[2] == "Chorus");
    CHECK (casal::instanceBank (*s1, 0).patterns[1].steps[casal::Gate][1] == 1); // Chords duplicated
    CHECK (casal::instanceBank (*s1, 0).patterns[2].steps[casal::Gate][4] == 1); // Chords Chorus shifted
    CHECK (casal::instanceBank (*s1, 1).patterns[1].steps[casal::Gate][2] == 1); // Bass duplicated
    CHECK (casal::instanceBank (*s1, 1).patterns[2].steps[casal::Gate][6] == 1); // Bass Chorus shifted

    // Add empty part after slot 0 -> [Verse, (empty), Verse, Chorus]
    const auto added = casal::addSongPart (juce::JSON::parse (*duped), 0);
    CHECK (added.has_value());
    const auto s2 = casal::readSongFile (*added, &error);
    CHECK (s2.has_value() && casal::songPartCount (*s2) == 4 && s2->partNames[1].empty() && s2->partNames[3] == "Chorus");
    if (! s2)
        return;
    CHECK (casal::tracksWithNotesInPart (*s2, 1).empty());
    CHECK (casal::tracksWithNotesInPart (*s2, 3).size() == 2);

    // Move Chorus (slot 3) earlier to slot 2 -> [Verse, (empty), Chorus, Verse]
    const auto moved = casal::moveSongPart (juce::JSON::parse (*added), 3, -1);
    CHECK (moved.has_value());
    const auto s3 = casal::readSongFile (*moved, &error);
    CHECK (s3.has_value() && s3->partNames[2] == "Chorus" && s3->partNames[3] == "Verse");
    if (! s3)
        return;
    CHECK (casal::instanceBank (*s3, 0).patterns[2].steps[casal::Gate][4] == 1);
    CHECK (casal::instanceBank (*s3, 1).patterns[2].steps[casal::Gate][6] == 1);
    CHECK (casal::instanceBank (*s3, 0).patterns[2].chordDegree[0] == 5); // common chord moved with Chorus

    // Delete empty slot 1 -> [Verse, Chorus, Verse]
    const auto deleted = casal::deleteSongPart (juce::JSON::parse (*moved), 1);
    CHECK (deleted.has_value());
    const auto s4 = casal::readSongFile (*deleted, &error);
    CHECK (s4.has_value() && casal::songPartCount (*s4) == 3 && s4->partNames[1] == "Chorus" && s4->partNames[2] == "Verse");
    if (! s4)
        return;
    CHECK (casal::instanceBank (*s4, 1).patterns[1].steps[casal::Gate][6] == 1);

    // Limits on BankSnapshot: cannot delete last part, cannot exceed kPatterns (32)
    casal::BankSnapshot onePart = casal::PatternBank().snapshot();
    for (int i = 1; i < casal::kPatterns; ++i)
        onePart.names[(size_t) i].clear();
    onePart.active = 0;
    CHECK (casal::usedPartCount (onePart) == 1);
    CHECK (! casal::deletePart (onePart, 0));
    CHECK (! casal::movePart (onePart, 0, -1) && ! casal::movePart (onePart, 0, 1));
    CHECK (casal::addPart (onePart, 0) && onePart.active == 1);
    CHECK (casal::usedPartCount (onePart) == 2);
    CHECK (casal::movePart (onePart, 1, -1) && onePart.active == 0);
    CHECK (casal::duplicatePart (onePart, 0) && onePart.active == 1);
    CHECK (casal::deletePart (onePart, 1) && onePart.active == 1);
}

