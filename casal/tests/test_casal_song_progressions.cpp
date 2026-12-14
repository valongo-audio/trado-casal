#include "check.h"

#include "CasalCycle.h"
#include "CasalLibrary.h"

#include <set>

// Progressions of well-known songs: songs, simplified, category and the line the Progression menu shows.
namespace
{
const casal::ProgressionTable& table() { return casal::factoryLibrary()->progressions; }
const casal::Progression& find (const char* id) { return table().items[(size_t) table().names.indexOf (id)]; }
} // namespace

TEST (casal_song_progressions_the_first_batch_covers_seven_categories)
{
    const auto& t = table();
    std::set<std::string> categories;
    int withSongs = 0, simplified = 0;
    for (int i = 0; i < t.size(); ++i)
    {
        const auto& p = t.items[(size_t) i];
        if (! p.songs.empty())
        {
            ++withSongs;
            categories.insert (t.names.category[(size_t) i]);
        }
        simplified += p.simplified ? 1 : 0;
        for (const auto& song : p.songs) // "Title (Artist)"
        {
            CHECK (song.size() > 6 && song.back() == ')' && song.find (" (") != std::string::npos);
            CHECK (casal::kMaxSongChars >= (int) song.size());
        }
        CHECK (p.simplified == false || ! p.songs.empty()); // "simplified" says something about the songs
    }
    CHECK (withSongs >= 40 && simplified >= 5);
    const std::set<std::string> seven { "pop", "rock", "blues", "jazz", "soul-funk", "cinema-epic", "electronic" };
    CHECK (categories == seven);
}

TEST (casal_song_progressions_known_ones_say_what_they_are)
{
    const auto& pop = find ("pop");
    CHECK (! pop.simplified && pop.songs.size() == 5 && pop.songs[0] == "Let It Be (The Beatles, in C)");
    CHECK (table().names.category[(size_t) table().names.indexOf ("pop")] == "pop");
    CHECK (table().names.category[(size_t) table().names.indexOf ("blues12")] == "blues");
    CHECK (find ("dorian").simplified && find ("one-chord-9").simplified);

    // Autumn Leaves: the last chord lasts two bars, so the progression is 8 chords in 7 cells of 16 and one of 32.
    const auto& autumn = find ("autumn-leaves");
    CHECK (autumn.length == 7 && autumn.steps[6] == 32 && autumn.steps[0] == 0);
    CHECK (find ("blue-bossa").steps[2] == 8 && find ("blue-bossa").steps[3] == 8);
}

TEST (casal_song_progressions_every_chord_is_in_range_and_names_a_known_quality)
{
    // The tables parse whole (a bad file would leave the library empty), so reaching here means every quality id resolved; check the numbers.
    const auto& t = table();
    CHECK (t.size() >= 49);
    for (int i = 0; i < t.size(); ++i)
    {
        const auto& p = t.items[(size_t) i];
        CHECK (p.length >= 1 && p.length <= casal::kMaxChords && p.stepsPerChord >= 1 && p.stepsPerChord <= casal::kMaxStepsPerChord);
        for (int c = 0; c < p.length; ++c)
            CHECK (p.degree[(size_t) c] <= casal::kMaxChordDegree && p.quality[(size_t) c] <= casal::kMaxQualities && p.steps[(size_t) c] <= casal::kMaxStepsPerChord);
    }
}

TEST (casal_song_progressions_the_menu_lines)
{
    const auto& t = table();
    CHECK (casal::categoryLabel ("cinema-epic") == "Cinema / epic" && casal::categoryLabel ("pop") == "Pop" && casal::categoryLabel ("soul-funk") == "Soul / funk");
    const auto line = casal::progressionLabel (t, t.names.indexOf ("pop-rot"));
    CHECK (line == juce::String::fromUTF8 ("Pop rotated vi-IV-I-V [Major] \xe2\x80\x94 Despacito (Luis Fonsi, in Bm), Zombie (The Cranberries, in Em), Wake Me Up (Avicii, in Bm)"));
    const auto simplified = casal::progressionLabel (t, t.names.indexOf ("mixolydian"));
    CHECK (simplified.contains ("(simplified)") && simplified.contains ("Sweet Home Alabama (Lynyrd Skynyrd, in D)"));
    CHECK (simplified.contains ("[Mixolydian]")); // the suggested scale is shown, never applied
    CHECK (casal::progressionLabel (t, t.names.indexOf ("one-chord")).startsWith ("One chord")); // no songs: the name (and a scale if it has one)
}

TEST (casal_song_progressions_apply_writes_the_chord_lane_and_nothing_else)
{
    const auto& autumn = find ("autumn-leaves");
    auto s = casal::Pattern::emptySnapshot();
    s.steps[casal::Gate][3] = 1;
    s.root = 7;
    casal::applyProgressionCells (s, autumn);
    CHECK (s.chordLength == 7 && s.stepsPerChord == 16 && s.chordSteps[6] == 32 && s.chordQuality[0] == 1 + casal::factoryLibrary()->qualities.indexOf ("m7"));
    CHECK (casal::chordCycleSteps (s) == 6 * 16 + 32 && s.steps[casal::Gate][3] == 1 && s.root == 7 && s.valid());
    // A shorter progression after a longer one leaves nothing of it behind.
    casal::applyProgressionCells (s, find ("fifties"));
    CHECK (s.chordLength == 4 && s.chordSteps[6] == 0 && s.chordDegree[6] == 0 && s.valid());
}

TEST (casal_song_progressions_the_parser_checks_songs_and_simplified)
{
    const auto& q = casal::factoryLibrary()->qualities;
    const auto ok = [&] (const juce::String& extra)
    {
        return casal::parseProgressions (R"J({"schema":1,"progressions":[{"id":"a",)J" + extra + R"J("chords":[{"degree":0}]}]})J", q).has_value();
    };
    CHECK (ok (R"J("songs":["Song (Artist)"],"simplified":true,)J") && ok (""));
    CHECK (! ok (R"J("songs":"Song (Artist)",)J") && ! ok (R"J("songs":[""],)J") && ! ok (R"J("songs":[5],)J") && ! ok (R"J("simplified":"yes",)J"));
    juce::String nine = R"("songs":[)";
    for (int i = 0; i <= casal::kMaxSongs; ++i)
        nine += juce::String (i ? "," : "") + "\"S" + juce::String (i) + " (A)\"";
    CHECK (! ok (nine + "],"));
}

TEST (casal_progressions_tags_borrowed_chords_and_fits_the_key)
{
    const auto& t = table();
    const auto& q = casal::factoryLibrary()->qualities;
    const auto& andalusian = find ("andalusian");
    CHECK (std::find (andalusian.tags.begin(), andalusian.tags.end(), "minor") != andalusian.tags.end());
    CHECK (andalusian.borrowed[3] && ! andalusian.borrowed[0]);                                   // the major V of a minor key is on purpose
    CHECK (casal::progressionFitsKey (andalusian, q, 1));                                         // natural minor: the borrowed V is let through
    CHECK (casal::progressionFitsKey (find ("pop"), q, 0));                                       // only Auto chords: always
    // A progression with explicit chords that are not in the song's scale does not fit it: the 12-bar blues (dominant sevenths) is not in a major key.
    auto blues = find ("blues12");
    for (auto& b : blues.borrowed) b = false;
    CHECK (! casal::progressionFitsKey (blues, q, 0));
    const auto dominant = casal::parseProgressions (R"({"schema":1,"progressions":[{"id":"d","chords":[{"degree":0,"quality":"7"}]}]})", q);
    CHECK (dominant && casal::progressionFitsKey (dominant->items[0], q, 7) && ! casal::progressionFitsKey (dominant->items[0], q, 0));    // a dominant seventh on the tonic: Mixolydian yes, Major no
    // The tags are data: every factory progression is tagged, with valid words.
    for (int i = 0; i < t.size(); ++i)
        CHECK (! t.items[(size_t) i].tags.empty());

    // The parser checks tags and borrowed.
    const auto ok = [&] (const juce::String& extra, const juce::String& chord = "{\"degree\":0}")
    {
        return casal::parseProgressions (R"({"schema":1,"progressions":[{"id":"a",)" + extra + R"("chords":[)" + chord + "]}]}", q).has_value();
    };
    CHECK (ok (R"("tags":["calm","lift-2"],)") && ok ("", R"({"degree":0,"borrowed":true})"));
    CHECK (! ok (R"("tags":["Calm"],)") && ! ok (R"("tags":"calm",)") && ! ok (R"("tags":[""],)") && ! ok (R"("tags":["a b"],)"));
    CHECK (! ok ("", R"({"degree":0,"borrowed":"yes"})"));
    juce::String nine = R"("tags":[)";
    for (int i = 0; i <= casal::music::kMaxTags; ++i)
        nine += juce::String (i ? "," : "") + "\"t" + juce::String (i) + "\"";
    CHECK (! ok (nine + "],"));
}
