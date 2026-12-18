#include "check.h"

#include "CasalPreset.h"

namespace
{
const casal::QualityTable& table() { return casal::factoryQualities(); }

juce::String error;
bool rejects (const juce::String& json)
{
    error = {};
    return ! casal::readPreset (json, table(), &error).has_value() && error.isNotEmpty();
}

// A tiny valid preset to mutate: one pattern with a lane list.
juce::String preset (const juce::String& patternBody) { return R"({"format":"casal-song","version":1,"patterns":[{)" + patternBody + "}]}"; }
} // namespace

TEST (casal_preset_round_trips_the_whole_bank)
{
    casal::PatternBank bank;
    auto& p = bank.slot (2);
    p.setRoot (6); p.setMode (4); p.setRate (casal::Rate16T); p.setSwing (62); p.setVelocity (90); p.setChannel (5); p.setSeed (123456);
    p.setPitchMode (casal::PitchA, casal::PitchChord);
    p.setHarmonize (casal::FixedShape);
    p.setShape (table().indexOf ("m7"));
    p.setStepsPerChord (8);
    p.setChordLength (3);
    p.setChord (0, 1, 1 + table().indexOf ("m7")); p.setChord (1, 4, 1 + table().indexOf ("7")); p.setChord (2, 0, 0);
    p.setLaneOn (casal::Ratchet, true);
    p.setStep (casal::Ratchet, 4, 6);
    p.setStep (casal::Octave, 31, 4);
    p.setLength (casal::Hold, 7);
    p.setLocked (casal::Gate, 1, true); // locks and part names travel in the file
    p.setLocked (casal::PitchB, 31, true);
    bank.setPartName (2, "Chorus \xc3\xa9");
    bank.setActive (2);

    const auto text = casal::writePreset (bank.snapshot(), table());
    CHECK (text.contains ("\"casal-song\"") && text.contains ("\"m7\"") && text.contains ("Dorian") && text.contains ("1/16T"));
    juce::String err;
    const auto back = casal::readPreset (text, table(), &err);
    CHECK (back.has_value());
    if (! back)
        return;
    const auto& q = back->patterns[2];
    CHECK (back->active == 2);
    CHECK (q.root == 6 && q.mode == 4 && q.rate == casal::Rate16T && q.swing == 62 && q.velocity == 90 && q.seed == 123456u);
    CHECK (q.pitchMode[0] == casal::PitchChord && q.pitchMode[1] == casal::PitchScale);
    CHECK (q.harmonize == casal::FixedShape && q.shape == table().indexOf ("m7") && q.stepsPerChord == 8 && q.chordLength == 3);
    CHECK (q.chordDegree[1] == 4 && q.chordQuality[1] == 1 + table().indexOf ("7") && q.chordQuality[2] == 0);
    CHECK (q.laneOn[casal::Ratchet] && q.steps[casal::Ratchet][4] == 6 && q.steps[casal::Octave][31] == 4 && q.length[casal::Hold] == 7);
    CHECK (q.locks[casal::Gate] == 2u && q.locks[casal::PitchB] == (1u << 31) && q.locks[casal::PitchA] == 0);
    CHECK (back->names[2] == "Chorus \xc3\xa9" && back->names[0].empty());
    CHECK (back->patterns[0].steps == bank.slot (0).snapshot().steps); // the demo pattern survives untouched
    CHECK (back->valid());
}

TEST (casal_preset_accepts_a_hand_written_file_with_defaults_for_what_is_missing)
{
    const auto text = preset (R"("root":"D","scale":"Minor pentatonic","lanes":{"gate":{"length":4,"steps":[1,0,1,1]},"pitchA":{"steps":[0,2,4]}},
                                  "chord":{"cells":[{"degree":0,"quality":"m7"},{"degree":3}]})");
    juce::String err;
    const auto b = casal::readPreset (text, table(), &err);
    CHECK (b.has_value() && err.isEmpty());
    if (! b)
        return;
    const auto& p = b->patterns[0];
    CHECK (p.root == 2 && p.mode == 10 && p.length[casal::Gate] == 4 && p.steps[casal::Gate][2] == 1 && p.steps[casal::Gate][4] == 0);
    CHECK (p.steps[casal::PitchA][2] == 4 && p.length[casal::PitchA] == 16); // length untouched when not given
    CHECK (p.chordLength == 2 && p.chordQuality[0] == 1 + table().indexOf ("m7") && p.chordQuality[1] == 0 && p.chordDegree[1] == 3);
    CHECK (p.steps[casal::Velocity][0] == casal::laneNeutral (casal::Velocity) && ! p.laneOn[casal::Hold]);
    for (int i = 1; i < casal::kPatterns; ++i) // the rest of the bank is empty
        CHECK (! b->patterns[(size_t) i].steps[casal::Gate][0] && b->patterns[(size_t) i].valid());
    CHECK (b->active == 0);

    // Whole numbers written as 2.0 are fine.
    CHECK (casal::readPreset (preset (R"("swing":60.0)"), table()).has_value());
}

TEST (casal_preset_rejects_bad_files_whole_with_a_reason)
{
    CHECK (rejects ("not json at all"));
    CHECK (rejects ("[]"));
    CHECK (rejects (R"({"format":"other","version":1,"patterns":[{}]})"));
    CHECK (rejects (R"({"format":"casal-song","version":99,"patterns":[{}]})") && error.contains ("version 1")); // another version is not read
    CHECK (rejects (R"({"format":"casal-song","version":1,"patterns":[]})"));
    CHECK (rejects (R"({"format":"casal-song","version":1})"));
    CHECK (rejects (R"({"format":"casal-song","version":1,"patterns":[{}],"active":33})"));

    juce::String tooMany = R"({"format":"casal-song","version":1,"patterns":[)";
    for (int i = 0; i < 33; ++i) tooMany += i ? ",{}" : "{}";
    CHECK (rejects (tooMany + "]}"));

    CHECK (rejects (preset (R"("root":"H")")) && error.contains ("root"));
    CHECK (rejects (preset (R"("scale":"Klingon")")) && error.contains ("Klingon"));
    CHECK (rejects (preset (R"("rate":"1/3")")));
    CHECK (rejects (preset (R"("swing":80)")) && error.contains ("swing"));
    CHECK (rejects (preset (R"("swing":55.5)")));
    CHECK (rejects (preset (R"("channel":3)")) && error.contains ("channel")); // the channel is the destination: a song does not carry it
    CHECK (rejects (preset (R"("pitchA":"both")")));
    CHECK (rejects (preset (R"("chord":{"cells":[]})")));
    CHECK (rejects (preset (R"("chord":{"cells":[{"degree":12}]})")));
    CHECK (rejects (preset (R"("chord":{"cells":[{"degree":0,"quality":"nope"}]})")) && error.contains ("nope"));
    CHECK (rejects (preset (R"("chord":{"shape":"auto"})")));
    CHECK (rejects (preset (R"("chord":{"stepsPerChord":65})")));
    CHECK (rejects (preset (R"("lanes":{"gate":{"steps":[1,0,2]}})")) && error.contains ("step 3"));
    CHECK (rejects (preset (R"("lanes":{"length":{"steps":[3]}})")));           // below the 5 % minimum
    CHECK (rejects (preset (R"("lanes":{"octave":{"steps":[5]}})")));
    CHECK (rejects (preset (R"("lanes":{"gate":{"on":false}})")));                // a fixed lane cannot be off
    CHECK (rejects (preset (R"("lanes":{"hold":{"on":1}})")));
    CHECK (rejects (preset (R"("lanes":{"gate":{"length":33}})")));
    CHECK (rejects (preset (R"("lanes":{"gate":{"steps":[]}})")));
    CHECK (rejects (preset (R"("lanes":{"gate":{"steps":"1,0"}})")));
    CHECK (rejects (preset (R"("lanes":[1,2])")));
    CHECK (rejects (preset (R"("chord":[])")));
}

TEST (casal_preset_carries_the_cc_lanes_and_their_controller)
{
    casal::PatternBank bank;
    auto& p = bank.slot (0);
    p.setLaneOn (casal::Cc3, true);
    p.setCcNumber (casal::Cc3, 71);
    p.setStep (casal::Cc3, 2, 100);
    const auto text = casal::writePreset (bank.snapshot(), table());
    CHECK (text.contains ("\"cc3\"") && text.contains ("\"controller\""));
    const auto back = casal::readPreset (text, table());
    CHECK (back.has_value());
    if (back)
        CHECK (back->patterns[0].ccNumber[2] == 71 && back->patterns[0].laneOn[casal::Cc3] && back->patterns[0].steps[casal::Cc3][2] == 100);

    CHECK (casal::readPreset (preset (R"("lanes":{"cc1":{"controller":74,"steps":[0,64,127]}})"), table()).has_value());
    CHECK (rejects (preset (R"("lanes":{"cc1":{"controller":128}})")) && error.contains ("controller"));
    CHECK (rejects (preset (R"("lanes":{"cc1":{"steps":[128]}})")));
}

TEST (casal_preset_carries_the_chord_voice_by_name)
{
    casal::PatternBank bank;
    const auto& music = casal::factoryMusic();
    auto& p = bank.slot (1);
    p.setVoiceMode (casal::VoiceChord);
    p.setVoicing (music.voicings.indexOf ("drop2"));
    p.setRegister (36, 84);
    p.setVoiceLeading (false);
    p.setStrum (1 + music.strums.indexOf ("slow-down"));
    p.setPassing (1 + music.passing.indexOf ("secondary-dominant"));

    const auto text = casal::writePreset (bank.snapshot(), table());
    CHECK (text.contains ("\"drop2\"") && text.contains ("slow-down") && text.contains ("secondary-dominant") && text.contains ("\"chord\""));
    const auto back = casal::readPreset (text, table());
    CHECK (back.has_value());
    if (back)
    {
        const auto& q = back->patterns[1];
        CHECK (q.voiceMode == casal::VoiceChord && q.voicing == music.voicings.indexOf ("drop2") && q.registerLow == 36 && q.registerHigh == 84);
        CHECK (! q.voiceLeading && q.strum == 1 + music.strums.indexOf ("slow-down") && q.passing == 1 + music.passing.indexOf ("secondary-dominant"));
        CHECK (back->patterns[0].voiceMode == casal::VoiceMono && back->patterns[0].strum == 0);
    }

    // By hand: "none" turns a strum or a passing chord off; an unknown name is an error.
    CHECK (casal::readPreset (preset (R"("voice":{"mode":"chord","voicing":"open","strum":"none","passing":"none"})"), table()).has_value());
    CHECK (rejects (preset (R"("voice":{"voicing":"nope"})")) && error.contains ("nope"));
    CHECK (rejects (preset (R"("voice":{"strum":"nope"})")));
    CHECK (rejects (preset (R"("voice":{"passing":"auto"})")));
    CHECK (rejects (preset (R"("voice":{"mode":"duo"})")));
    CHECK (rejects (preset (R"("voice":{"registerLow":80,"registerHigh":60})")));
    CHECK (rejects (preset (R"("voice":{"registerHigh":200})")));
    CHECK (rejects (preset (R"("voice":{"voiceLeading":1})")));
    CHECK (rejects (preset (R"("voice":[])")));
}

TEST (casal_preset_recipe_runs_the_generator_and_explicit_keys_override_it)
{
    const auto read = [&] (const juce::String& body) { return casal::readPreset (preset (body), table(), &error); };
    const auto& styles = casal::factoryStyles();
    const auto& trance = styles.items[(size_t) styles.names.indexOf ("trance-gate")];

    // A recipe alone: the same pattern as calling the generator directly (the file stores the result, not the recipe).
    const auto a = read (R"("recipe":{"style":"trance-gate","seed":7,"x":100,"y":100})");
    CHECK (a.has_value());
    if (! a)
        return;
    const auto expected = casal::generate (casal::Pattern::emptySnapshot(), trance, casal::factorySources(), 7, 100, 100);
    CHECK (a->patterns[0].steps == expected.steps && a->patterns[0].length == expected.length && a->patterns[0].chordDegree == expected.chordDegree);
    // A recipe writes figure and voice only: the key and the chord lane are those of an empty pattern.
    CHECK (a->patterns[0].seed == 7 && a->patterns[0].mode == casal::Pattern::emptySnapshot().mode && a->patterns[0].length[casal::Gate] == expected.length[casal::Gate]);
    CHECK (a->patterns[0].chordLength == casal::Pattern::emptySnapshot().chordLength && a->patterns[0].chordDegree == casal::Pattern::emptySnapshot().chordDegree);
    CHECK (a->patterns[1].steps == casal::Pattern::emptySnapshot().steps); // the patterns that are not in the file stay empty

    // Defaults: seed 1, the middle of the pad.
    const auto d = read (R"("recipe":{"style":"trance-gate"})");
    CHECK (d.has_value() && d->patterns[0].steps == casal::generate (casal::Pattern::emptySnapshot(), trance, casal::factorySources(), 1, 50, 50).steps);

    // Recipe and explicit keys together: the keys win (a chord lane, a scale and a seed of the pattern's own).
    const auto both = read (R"("recipe":{"style":"trance-gate","seed":7,"x":100,"y":100},"scale":"Dorian","seed":99,"chord":{"cells":[{"degree":3,"quality":"m7"}]})");
    CHECK (both.has_value());
    if (both)
    {
        const auto& p = both->patterns[0];
        CHECK (p.mode == 4 && p.seed == 99 && p.chordLength == 1 && p.chordDegree[0] == 3 && p.chordQuality[0] == 1 + table().indexOf ("m7"));
        CHECK (p.steps == expected.steps && p.length[casal::Gate] == expected.length[casal::Gate]); // lanes still come from the recipe
    }

    // A recipe followed by a lane: that lane is replaced, the rest stays.
    const auto lane = read (R"("recipe":{"style":"trance-gate","seed":7,"x":100,"y":100},"lanes":{"gate":{"length":4,"steps":[1,1,1,1]}})");
    CHECK (lane.has_value() && lane->patterns[0].length[casal::Gate] == 4 && lane->patterns[0].length[casal::PitchA] == expected.length[casal::PitchA]);
}

TEST (casal_preset_recipe_rejects_bad_values)
{
    CHECK (rejects (preset (R"("recipe":{"style":"nope"})")) && error.contains ("nope"));
    CHECK (rejects (preset (R"("recipe":{})")) && rejects (preset (R"("recipe":[])")) && rejects (preset (R"("recipe":"trance-gate")"))) ;
    CHECK (rejects (preset (R"("recipe":{"style":"trance-gate","x":101})")) && rejects (preset (R"("recipe":{"style":"trance-gate","y":-1})")));
    CHECK (rejects (preset (R"("recipe":{"style":"trance-gate","seed":1.5})")));
    CHECK (rejects (preset (R"("recipe":{"style":"trance-gate"},"swing":99)")) && error.contains ("swing")); // a bad key still rejects it all
}

namespace
{
// A file carries what it uses: its own styles (a voicing written inside the style) and the voicing written inside the voice of the pattern.
const char* const kStyles = R"("styles": [ { "id": "my-style", "name": "My style", "voicing": { "name": "Wide", "indices": [-2, 1, 3] },
                    "lanes": { "gate": { "length": 2, "steps": [1, 1] }, "pitchA": { "length": 2, "steps": [0, 2] } } } ])";

juce::String fileWith (const juce::String& body) { return R"({"format":"casal-song","version":1,)" + juce::String (kStyles) + "," + body + "}"; }
} // namespace

TEST (casal_preset_a_file_brings_its_own_voicings_and_styles)
{
    juce::String err;
    const auto text = fileWith (R"("patterns":[{"recipe":{"style":"my-style","seed":3},"voice":{"voicing":{"name":"Wide","indices":[-2,1,3]}}}])");
    const auto loaded = casal::readPresetFile (text, &err);
    CHECK (loaded.has_value() && err.isEmpty());
    if (! loaded)
        return;
    const auto& lib = *loaded->library;
    CHECK (lib.custom.isNotEmpty() && lib.music.voicings.indexOf ("wide") >= 0 && lib.styles.names.indexOf ("my-style") >= 0);

    // The style carried the block and the pattern the same one: they are ONE entry of the library (nothing is repeated), and the pattern's voicing is its index.
    CHECK (lib.music.voicings.size == casal::factoryLibrary()->music.voicings.size + 1);
    const auto& p = loaded->bank.patterns[0];
    CHECK (p.length[casal::Gate] == 2 && p.steps[casal::PitchA][1] == 2 && p.seed == 3);
    CHECK (p.voicing == lib.music.voicings.indexOf ("wide") && p.chordLength == casal::Pattern::emptySnapshot().chordLength); // the style's progression is not applied

    // Written back, the file carries the style and the voicing inside (no ids, no `data`), and reads to the same bank.
    const auto written = casal::writePresetFile (loaded->bank, lib);
    CHECK (! written.contains ("\"data\"") && written.contains ("my-style") && written.contains ("\"styles\"") && written.contains ("\"indices\"") && ! written.contains ("\"voicing\": \"wide\""));
    CHECK (loaded->bank.recipes[0].style == "my-style" && loaded->bank.recipes[0].seed == 3 && loaded->bank.recipes[1].style.empty());
    const auto again = casal::readPresetFile (written, &err);
    CHECK (again.has_value());
    if (again)
        CHECK (again->bank.recipes[0] == loaded->bank.recipes[0] && again->bank.patterns[0].steps == p.steps && again->bank.patterns[0].voicing == p.voicing
               && again->library->music.voicings.indexOf ("wide") == lib.music.voicings.indexOf ("wide"));

    // A library with nothing of its own writes no `styles` or `qualities` at all.
    const auto plain = casal::writePresetFile (loaded->bank, *casal::factoryLibrary());
    CHECK (! plain.contains ("\"styles\"") && ! plain.contains ("\"qualities\""));
}

TEST (casal_preset_a_file_is_exact_and_needs_what_it_names)
{
    juce::String err;
    const auto plain = casal::readPresetFile (preset (R"("scale":"Dorian")"), &err);
    CHECK (plain.has_value() && plain->library->custom.isEmpty() && plain->library.get() == casal::factoryLibrary().get());

    // A recipe names one of the file's own styles, never a factory one; a voice names no id; `data` is gone; every key must exist.
    CHECK (! casal::readPresetFile (preset (R"("recipe":{"style":"epic-trance"})"), &err).has_value() && err.contains ("epic-trance") && err.contains ("styles"));
    CHECK (! casal::readPresetFile (preset (R"("voice":{"voicing":"wide"})"), &err).has_value() && err.contains ("inside"));
    CHECK (! casal::readPresetFile (R"({"format":"casal-song","version":1,"data":{"voicings":[]},"patterns":[{}]})", &err).has_value() && err.contains ("data"));
    CHECK (! casal::readPresetFile (preset (R"("colour":"red")"), &err).has_value() && err.contains ("colour"));
    CHECK (! casal::readPresetFile (preset (R"("lanes":{"gate":{"steps":[1],"wobble":2}})"), &err).has_value() && err.contains ("wobble"));
    CHECK (! casal::readPresetFile (preset (R"("lanes":{"warble":{}})"), &err).has_value() && err.contains ("warble"));
    CHECK (! casal::readPresetFile (R"({"format":"casal-song","version":1,"patterns":[{}],"extra":1})", &err).has_value() && err.contains ("extra"));
    CHECK (! casal::readPresetFile (preset (R"("voice":{"voicing":{"name":"Bad","indices":[0,0]}})"), &err).has_value() && err.contains ("Bad") == false && err.isNotEmpty());
    CHECK (! casal::readPresetFile (fileWith (R"("patterns":[{"recipe":{"style":"nope"}}])"), &err).has_value() && err.contains ("nope"));
}

TEST (casal_preset_names_and_locks_are_validated)
{
    const auto read = [&] (const juce::String& body) { return casal::readPreset (preset (body), table(), &error); };
    const auto a = read (R"("name":"Verse","lanes":{"gate":{"locks":[0,5]}})");
    CHECK (a.has_value() && a->names[0] == "Verse" && a->patterns[0].locks[casal::Gate] == (1u | (1u << 5)));
    CHECK (! read (R"("name":5)").has_value() && error.contains ("name"));
    CHECK (! read ("\"name\":\"" + juce::String::repeatedString ("x", casal::kMaxPartName + 1) + "\"").has_value());
    CHECK (! read (R"("name":"a\nb")").has_value());
    CHECK (! read (R"("lanes":{"gate":{"locks":[32]}})").has_value() && error.contains ("locks"));
    CHECK (! read (R"("lanes":{"gate":{"locks":"0"}})").has_value());
}

TEST (casal_preset_the_recipe_is_kept_with_the_lanes_and_checked)
{
    const auto read = [&] (const juce::String& body) { return casal::readPreset (preset (body), table(), &error); };
    const auto a = read (R"("recipe":{"style":"trance-gate","seed":7,"x":80,"y":20},"lanes":{"gate":{"length":4,"steps":[1,1,1,1]}})");
    CHECK (a.has_value() && a->recipes[0] == casal::makeRecipe ("trance-gate", 7, 80, 20) && a->patterns[0].length[casal::Gate] == 4); // the lanes win
    const auto d = read (R"("recipe":{"style":"trance-gate"})");
    CHECK (d.has_value() && d->recipes[0].seed == 1 && d->recipes[0].x == 50 && d->recipes[0].y == 50);
    CHECK (! read (R"("recipe":{"style":"trance-gate","seed":-1})").has_value());
    CHECK (read ("").has_value() && ! read ("").value().recipes[0].has());

    // Written and read again, the recipe and the lanes are the same.
    casal::PatternBank bank;
    bank.setRecipe (3, { "trance-gate", 99, 10, 90 });
    const auto text = casal::writePreset (bank.snapshot(), table());
    const auto back = casal::readPreset (text, table(), &error);
    CHECK (back.has_value() && back->recipes[3] == casal::makeRecipe ("trance-gate", 99, 10, 90) && ! back->recipes[2].has());
}

TEST (casal_recipe_validity)
{
    CHECK (casal::Recipe().valid() && ! casal::Recipe().has());
    CHECK (! casal::makeRecipe ("a b", 1, 5, 5).valid() && ! casal::makeRecipe ("a", 1, 101, 5).valid() && ! casal::makeRecipe ("a", 1, 5, -1).valid());
    CHECK (! casal::makeRecipe (std::string (65, 'x'), 1, 5, 5).valid() && casal::makeRecipe ("ok-id", 2147483647u, 0, 100).valid());
}

TEST (casal_preset_accepts_32_patterns_and_active_32)
{
    juce::String text = R"({"format":"casal-song","version":1,"active":32,"patterns":[)";
    for (int i = 0; i < 32; ++i) text += i ? ",{}" : "{}";
    text += "]}";
    juce::String error;
    const auto back = casal::readPreset (text, table(), &error);
    CHECK (back.has_value() && error.isEmpty());
    if (back)
        CHECK (back->active == 31);
}

TEST (casal_dropped_files_are_songs_by_extension)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
    CHECK (casal::isSongFile (dir.getChildFile ("a.casalsong")));
    CHECK (casal::isSongFile (dir.getChildFile ("A.CasalSong")));
    CHECK (! casal::isSongFile (dir.getChildFile ("a.json")));
    CHECK (! casal::isSongFile (dir.getChildFile ("a.tradosong")));
    CHECK (! casal::isSongFile (dir.getChildFile ("a.mid")));
    CHECK (! casal::isSongFile (dir.getChildFile ("casalsong")));
}

TEST (casal_preset_link_contract_a_new_recipe_regenerates_only_a_pattern_that_comes_without_its_lanes)
{
    // What Pazo's live edit relies on: a Link push is read by this reader, and the snapshot of a Pull carries the recipe and the lanes it wrote.
    const auto& styles = casal::factoryStyles();
    const auto& trance = styles.items[(size_t) styles.names.indexOf ("trance-gate")];
    const auto generated = [&] (int x) { return casal::generate (casal::Pattern::emptySnapshot(), trance, casal::factorySources(), 7, x, 100); };
    CHECK (generated (100).steps != generated (10).steps);

    const auto first = casal::readPreset (preset (R"("recipe":{"style":"trance-gate","seed":7,"x":100,"y":100})"), table(), &error);
    CHECK (first.has_value());
    if (! first)
        return;

    auto pulled = juce::JSON::parse (casal::writePreset (*first, table()));
    auto* pattern = pulled["patterns"][0].getDynamicObject();
    CHECK (pattern != nullptr && pattern->hasProperty ("recipe") && pattern->hasProperty ("lanes"));
    if (pattern == nullptr)
        return;
    pattern->getProperty ("recipe").getDynamicObject()->setProperty ("x", 10);

    // The recipe changes, the lanes of the pull win over it: the steps do not move (the silent no-op Pazo has to avoid).
    const auto stale = casal::readPreset (juce::JSON::toString (pulled, false), table(), &error);
    CHECK (stale.has_value());
    if (! stale)
        return;
    CHECK (stale->recipes[0].x == 10 && stale->patterns[0].steps == first->patterns[0].steps && stale->patterns[0].steps == generated (100).steps);

    // Without the `lanes` of that pattern the recipe runs again: the steps are what the generator gives for the new pad point.
    pattern->removeProperty ("lanes");
    const auto fresh = casal::readPreset (juce::JSON::toString (pulled, false), table(), &error);
    CHECK (fresh.has_value());
    if (fresh)
        CHECK (fresh->recipes[0].x == 10 && fresh->patterns[0].steps == generated (10).steps && fresh->patterns[0].length == generated (10).length);

    // Locked cells live in the lanes: a client that keeps them sends the lanes itself (they win), so it regenerates the lanes around its locks.
    pattern->setProperty ("lanes", juce::JSON::parse (R"({"gate":{"length":4,"steps":[1,1,1,1],"locks":[0,2]}})"));
    const auto locked = casal::readPreset (juce::JSON::toString (pulled, false), table(), &error);
    CHECK (locked.has_value() && locked->patterns[0].length[casal::Gate] == 4 && locked->patterns[0].locks[casal::Gate] == 0b101u);
    CHECK (locked.has_value() && locked->patterns[0].length[casal::PitchA] == generated (10).length[casal::PitchA]);
}
