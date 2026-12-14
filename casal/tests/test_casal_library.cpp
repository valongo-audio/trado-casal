#include "check.h"

#include "CasalLibrary.h"

namespace
{
juce::String error;
std::shared_ptr<const casal::Library> build (const juce::String& custom)
{
    error = {};
    return casal::buildLibrary (custom, &error);
}
bool rejects (const juce::String& custom) { return build (custom) == nullptr && error.isNotEmpty(); }
} // namespace

TEST (casal_library_without_custom_data_is_the_factory_tables)
{
    const auto lib = casal::factoryLibrary();
    CHECK (lib->custom.isEmpty());
    CHECK (lib->qualities.size == casal::factoryQualities().size && lib->music.voicings.size == casal::factoryMusic().voicings.size);
    CHECK (lib->progressions.size() == casal::factoryProgressions().size());
    CHECK (lib->styles.size() == casal::factoryStyles().size());
    CHECK (lib->shapes.size == lib->qualities.size && lib->shapes.voicings.size == lib->music.voicings.size);
    CHECK (build ("").get() != nullptr && build ("{}").get() != nullptr); // an empty object adds nothing
}

TEST (casal_library_merges_custom_entries_by_id_without_moving_indices)
{
    const auto& base = *casal::factoryLibrary();
    const auto lib = build (R"({
        "qualities": [ { "id": "maj13", "name": "Major thirteenth", "suffix": "maj13", "intervals": [0, 4, 7, 11, 14, 21] } ],
        "voicings":  [ { "id": "drop2", "name": "My drop 2", "indices": [-1, 0, 1] },
                       { "id": "wide",  "name": "Wide",      "indices": [-2, 1, 3] } ],
        "strums":    [ { "id": "snap", "name": "Snap", "order": "up", "offsetsMs": [0, 5, 10], "velocity": [0, -5] } ],
        "passing":   [ { "id": "up-fourth", "name": "Up a fourth", "steps": 1, "degrees": 3, "quality": "maj13" } ],
        "progressions": [ { "id": "mine", "name": "Mine", "scale": "Dorian", "stepsPerChord": 8,
                            "chords": [ { "degree": 0, "quality": "maj13" }, { "degree": 3 } ] } ],
        "styles": [ { "id": "my-style", "name": "My style", "voicing": "wide", "strum": "snap", "passing": "up-fourth",
                      "lanes": { "gate": { "length": 2, "steps": [1, 1] }, "pitchA": { "length": 2, "steps": [0, 2] } } } ]
    })");
    CHECK (lib != nullptr);
    if (! lib)
        return;

    // A new id is appended after the factory entries, which keep their indices.
    CHECK (lib->qualities.size == base.qualities.size + 1 && lib->qualities.indexOf ("maj13") == base.qualities.size);
    CHECK (lib->qualities.indexOf ("m7") == base.qualities.indexOf ("m7"));
    CHECK (lib->music.voicings.indexOf ("wide") == base.music.voicings.size && lib->music.voicings.size == base.music.voicings.size + 1);

    // The same id replaces the factory entry in place.
    const int drop2 = base.music.voicings.indexOf ("drop2");
    CHECK (lib->music.voicings.indexOf ("drop2") == drop2 && lib->music.voicings.name[(size_t) drop2] == "My drop 2");
    CHECK (lib->music.voicingShapes.count[(size_t) drop2] == 3 && lib->music.voicingShapes.index[(size_t) drop2][0] == -1);

    // What the audio thread reads follows: the custom voicing and strum are in `shapes`.
    CHECK (lib->shapes.voicings.index[(size_t) lib->music.voicings.indexOf ("wide")][2] == 3);
    CHECK (lib->shapes.strums.offsetMs[(size_t) lib->music.strums.indexOf ("snap")][2] == 10);
    CHECK (lib->shapes.size == lib->qualities.size && lib->shapes.count[(size_t) lib->qualities.indexOf ("maj13")] == 6);

    // Later tables see the custom entries of earlier ones: a progression with the new quality, a passing chord, a style with all of them.
    const auto& mine = lib->progressions.items[(size_t) lib->progressions.names.indexOf ("mine")];
    CHECK (mine.length == 2 && mine.stepsPerChord == 8 && mine.quality[0] == 1 + lib->qualities.indexOf ("maj13") && mine.scale == 4);
    CHECK (lib->music.passingShapes.quality[(size_t) lib->music.passing.indexOf ("up-fourth")] == 1 + lib->qualities.indexOf ("maj13"));
    const auto& style = lib->styles.items[(size_t) lib->styles.names.indexOf ("my-style")];
    CHECK (style.voicing == lib->music.voicings.indexOf ("wide") && style.strum == lib->music.strums.indexOf ("snap") && style.numFigures() == 1);

    // The custom text is kept as given, to rebuild the same library after a reload.
    CHECK (lib->custom.contains ("my-style"));
    const auto again = build (lib->custom);
    CHECK (again != nullptr && again->qualities.size == lib->qualities.size && again->music.voicings.indexOf ("wide") == lib->music.voicings.indexOf ("wide"));
}

TEST (casal_library_rejects_whole_what_is_invalid)
{
    CHECK (rejects ("junk") && rejects ("[]") && rejects (R"({"banjos":[]})") && error.contains ("banjos"));
    CHECK (rejects (R"({"voicings":{}})") && rejects (R"({"voicings":[5]})") && rejects (R"({"voicings":[{"name":"no id","indices":[0]}]})"));
    CHECK (rejects (R"({"voicings":[{"id":"bad","indices":[0,0]}]})") && error.contains ("voicings"));        // a table's own validator speaks
    CHECK (rejects (R"({"progressions":[{"id":"p","chords":[{"degree":0,"quality":"nope"}]}]})") && error.contains ("nope"));
    CHECK (rejects (R"({"styles":[{"id":"s","figures":["no-such-figure"]}]})") && error.contains ("figures"));

    // Too many entries for a table (the fixed tables the audio reads have a cap: 64 voicings).
    juce::String many = R"({"voicings":[)";
    for (int i = 0; i < casal::kMaxVoicings; ++i)
        many += juce::String (i ? "," : "") + "{\"id\":\"v" + juce::String (i) + "\",\"indices\":[0,1]}";
    CHECK (rejects (many + "]}"));

    CHECK (rejects (juce::String (R"({"voicings":[],"x":")") + juce::String::repeatedString ("a", casal::kMaxCustomBytes) + "\"}"));
}

#include "CasalEngine.h"

TEST (casal_engine_plays_the_voicing_of_the_library_it_is_given)
{
    const auto custom = build (R"({"voicings":[{"id":"drop2","name":"Three notes","indices":[-1,0,1]}]})"); // replaces the factory drop 2
    const auto& factory = *casal::factoryLibrary();
    CHECK (custom != nullptr);
    if (! custom)
        return;

    auto s = casal::Pattern::emptySnapshot();
    s.steps[casal::Gate][0] = 1;
    s.voiceMode = casal::VoiceChord;
    s.voiceLeading = false;
    s.voicing = factory.music.voicings.indexOf ("drop2"); // the same index in both libraries
    s.chordQuality[0] = (uint8_t) (1 + factory.qualities.indexOf ("maj7"));
    casal::Pattern pattern;
    pattern.load (s);

    const auto notesAtStepZero = [&] (const casal::ChordShapes& shapes)
    {
        casal::Engine engine;
        std::array<casal::Event, casal::Engine::kMaxEvents> events {};
        casal::Transport t;
        t.playing = true;
        const int n = engine.process (pattern, shapes, t, 48000.0, 6000, events.data()); // a little over the first step
        int ons = 0;
        for (int i = 0; i < n; ++i)
            ons += events[(size_t) i].on && ! events[(size_t) i].cc ? 1 : 0;
        return ons;
    };
    CHECK (notesAtStepZero (factory.shapes) == 4); // drop 2 of a seventh chord
    CHECK (notesAtStepZero (custom->shapes) == 3); // the preset's own drop 2
}
