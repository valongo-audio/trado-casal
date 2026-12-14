// New song guided, casal/src/CasalNewSong.h: structure + key + genre + band -> a casal-song that reads back whole.
#include "check.h"

#include "CasalNewSong.h"
#include "CasalSongTemplates.h"
#include "SongCompanion.h"

namespace
{
casal::newsong::Choice choiceFor (const casal::Library& lib, const std::string& genre, int structure)
{
    casal::newsong::Choice c;
    c.genre = genre;
    c.structure = structure;
    c.band = casal::newsong::defaultBand (lib, genre);
    c.bpm = 92;
    return c;
}
} // namespace

TEST (casal_new_song_genres_come_from_the_style_folders)
{
    const auto lib = casal::factoryLibrary();
    const auto genres = casal::newsong::genres (*lib);
    CHECK (genres.size() >= 9);
    CHECK (genres[0].id == "pop" && genres[0].label == "Pop");
    for (const auto& g : genres)
    {
        CHECK (g.id != "general");
        for (const auto role : { casal::roles::TrackRole::Chords, casal::roles::TrackRole::Bass })
            CHECK (casal::roles::pickStyleForRole (*lib, role, g.id) >= 0);
        CHECK (! casal::newsong::progressionFolders (g.id).empty());
    }
}

TEST (casal_new_song_verse_chorus_makes_seven_parts_and_three_tracks)
{
    const auto lib = casal::factoryLibrary();
    auto c = choiceFor (*lib, "electronic", 0);
    c.mode = 1;
    const auto built = casal::newsong::build (c, *lib);
    CHECK (built.has_value());
    CHECK (built->trackNames.size() == 3);
    CHECK (built->trackNames[0] == "Chords" && built->trackNames[1] == "Bass" && built->trackNames[2] == "Lead");

    juce::String why;
    const auto song = casal::readSongFile (built->text, &why);
    CHECK (song.has_value());
    CHECK (song->tracks.size() == 3);
    CHECK (song->partNames[0] == "Intro" && song->partNames[2] == "Chorus" && song->partNames[6] == "Outro");
    CHECK (song->partNames[7].empty());
    CHECK (song->bpm == 92 && song->energy == 3);
    CHECK (casal::songPartCount (*song) == 7);

    const auto chords = casal::instanceBank (*song, 0);
    const auto bass = casal::instanceBank (*song, 1);
    for (int i = 0; i < 7; ++i)
    {
        CHECK (chords.patterns[(size_t) i].root == 0 && chords.patterns[(size_t) i].mode == 1);
        CHECK (chords.patterns[(size_t) i].chordLength >= 1);
        CHECK (chords.recipes[(size_t) i].has());
        CHECK (bass.recipes[(size_t) i].has());
        CHECK (casal::chordKey (chords.patterns[(size_t) i]) == casal::chordKey (bass.patterns[(size_t) i])); // the tracks share the part's chords
    }
    CHECK (casal::chordKey (chords.patterns[1]) != casal::chordKey (chords.patterns[2])); // verse and chorus do not share a progression
    CHECK (chords.recipes[2].x > chords.recipes[0].x); // the chorus is denser than the intro
}

TEST (casal_new_song_energy_moves_the_density_and_structures_set_the_part_count)
{
    const auto lib = casal::factoryLibrary();
    auto calm = choiceFor (*lib, "pop", 1);
    calm.energy = songstructure::Energy::calm;
    auto high = calm;
    high.energy = songstructure::Energy::high;
    const auto a = casal::newsong::build (calm, *lib), b = casal::newsong::build (high, *lib);
    CHECK (a.has_value() && b.has_value());
    const auto sa = casal::readSongFile (a->text), sb = casal::readSongFile (b->text);
    CHECK (sa.has_value() && sb.has_value());
    CHECK (casal::songPartCount (*sa) == 2 && casal::songPartCount (*sb) == 2);
    CHECK (casal::instanceBank (*sa, 0).recipes[0].x < casal::instanceBank (*sb, 0).recipes[0].x);
    CHECK (a->energy == 2 && b->energy == 4);

    for (int s = 0; s < (int) songstructure::all().size(); ++s)
    {
        const auto built = casal::newsong::build (choiceFor (*lib, "rock", s), *lib);
        CHECK (built.has_value());
        const auto song = casal::readSongFile (built->text);
        CHECK (song.has_value() && casal::songPartCount (*song) == songstructure::at (s).size());
    }
}

TEST (casal_new_song_a_band_without_chords_starts_at_the_first_track_that_is_on)
{
    const auto lib = casal::factoryLibrary();
    auto c = choiceFor (*lib, "pop", 0);
    c.band[0].on = false; // no Chords
    const auto built = casal::newsong::build (c, *lib);
    CHECK (built.has_value());
    CHECK (built->trackNames.size() == 2 && built->trackNames[0] == "Bass");
    CHECK (casal::readSongFile (built->text).has_value());

    for (auto& p : c.band)
        p.on = false;
    CHECK (! casal::newsong::build (c, *lib).has_value());
}

TEST (casal_new_song_the_seed_changes_the_progressions_and_the_same_seed_repeats)
{
    const auto lib = casal::factoryLibrary();
    auto c = choiceFor (*lib, "rock", 0);
    c.seed = 1;
    const auto a = casal::newsong::build (c, *lib), a2 = casal::newsong::build (c, *lib);
    c.seed = 2;
    const auto b = casal::newsong::build (c, *lib);
    CHECK (a.has_value() && a2.has_value() && b.has_value());
    CHECK (a->text == a2->text);
    CHECK (a->text != b->text);
}

TEST (casal_new_song_summary_and_key_text)
{
    const auto lib = casal::factoryLibrary();
    auto c = choiceFor (*lib, "electronic", 0);
    CHECK (casal::newsong::summary (c) == "Creates 7 parts \xc3\x97 3 tracks in C minor, Electronic, Medium energy");
    c.structure = 3;
    c.band[1].on = c.band[2].on = false;
    CHECK (casal::newsong::summary (c) == "Creates 1 part \xc3\x97 1 track in C minor, Electronic, Medium energy");
    CHECK (casal::newsong::keyText (2, 4) == "D Dorian");
    CHECK (casal::newsong::keyText (0, 0) == "C major");
}

TEST (casal_new_song_the_companion_trado_song_has_the_same_parts)
{
    songcompanion::Info info;
    info.name = "Rock in C minor";
    info.genre = "rock";
    info.bpm = 92;
    info.energy = 3;
    const auto text = songcompanion::tradoSongText (info, songstructure::partNames (songstructure::at (0)));
    const auto root = juce::JSON::parse (text);
    CHECK (root["schema"].operator int() == 1 && root["type"].toString() == "song");
    CHECK (root["parts"].getArray()->size() == 7);
    CHECK ((*root["parts"].getArray())[2]["name"].toString() == "Chorus");

    // And what Casal makes for Trado's sheet, to read it here: a casal-song with the parts, the key and one empty track.
    const auto casalText = songcompanion::casalSongText (info, songstructure::partNames (songstructure::at (0)), "C", "Natural minor");
    juce::String why;
    const auto song = casal::readSongFile (casalText, &why);
    CHECK (song.has_value());
    if (song)
    {
        CHECK (casal::songPartCount (*song) == 7);
        CHECK (song->partNames[4] == "Bridge");
        CHECK (song->tracks.size() == 1 && song->tracks[0].name == "Chords");
    }
}

TEST (casal_new_song_every_genre_builds_a_song_that_reads_back_with_any_seed)
{
    const auto lib = casal::factoryLibrary();
    int failed = 0;
    for (const auto& g : casal::newsong::genres (*lib))
        for (const uint32_t seed : { 1u, 2147483647u }) // the editor's seeds go up to 2^31 - 1 and a recipe's seed may not pass it
        {
            auto c = choiceFor (*lib, g.id, (int) (seed % 4));
            c.root = (int) (seed % 12);
            c.seed = seed;
            const auto built = casal::newsong::build (c, *lib);
            if (! built || ! casal::readSongFile (built->text))
            {
                ++failed;
                fprintf (stderr, "new song failed: %s seed %u\n", g.id.c_str(), (unsigned) c.seed);
            }
        }
    CHECK (failed == 0);
}
