#include "check.h"

#include "CasalSongTemplates.h"

TEST (casal_song_templates_every_factory_song_reads_and_is_complete)
{
    const auto& all = casal::factorySongTemplates();
    CHECK (all.size() >= 6);
    std::vector<std::string> ids;
    for (const auto& t : all)
    {
        CHECK (! t.id.empty() && ! t.name.empty() && ! t.category.empty() && ! t.description.empty() && ! t.tags.empty());
        CHECK (t.bpm >= 30 && t.bpm <= 300 && ! t.use.empty() && t.energy >= 1 && t.energy <= 5); // what each one says about itself, for the browser
        CHECK (std::find (ids.begin(), ids.end(), t.id) == ids.end()); // unique ids
        ids.push_back (t.id);

        juce::String error;
        const auto song = casal::readSongFile (t.text, &error);
        CHECK (song.has_value() && error.isEmpty());
        if (! song)
            continue;
        CHECK (song->tracks.size() >= 2 && song->tracks[0].name == "Chords");
        CHECK (song->partKeys[0].has_value());                                                   // the key is the song's
        int parts = 0;
        for (const auto& n : song->partNames)
            parts += ! n.empty();
        CHECK (parts >= 4);

        // every factory song carries a low track (Bass, Pulse, Sub or 808) whose Pitch A moves off the root in at least one part.
        int lowTrack = -1;
        for (size_t k = 0; k < song->tracks.size(); ++k)
            if (song->tracks[k].name == "Bass" || song->tracks[k].name == "Pulse" || song->tracks[k].name == "Sub" || song->tracks[k].name == "808")
            {
                lowTrack = (int) k;
                break;
            }
        CHECK (lowTrack >= 0);
        if (lowTrack >= 0)
        {
            const auto lowBank = casal::instanceBank (*song, lowTrack);
            bool moves = false;
            for (int i = 0; i < parts && ! moves; ++i)
            {
                const auto& s = lowBank.patterns[(size_t) i];
                const int len = std::max (1, (int) s.length[casal::PitchA]);
                for (int step = 0; step < len; ++step)
                    if (s.steps[casal::PitchA][(size_t) step] != 0)
                        moves = true;
            }
            CHECK (moves);
        }

        // Each track plays in every part except the intentional rests in Neon Horizon; shared harmony follows the part.
        for (size_t k = 0; k < song->tracks.size(); ++k)
        {
            const auto bank = casal::instanceBank (*song, (int) k);
            CHECK (bank.valid());
            for (int i = 0; i < parts; ++i)
            {
                casal::Pattern p;
                p.load (bank.patterns[(size_t) i]);
                const bool intentionalRest = t.id == "neon-horizon" && song->tracks[k].name == "Lead" && (i == 0 || i == 1 || i == 3);
                CHECK (p.hasNotes() != intentionalRest);
                if (! song->tracks[k].ownHarmony)
                    CHECK (bank.patterns[(size_t) i].chordLength == song->partChords[(size_t) i]->chordLength);
                CHECK (bank.patterns[(size_t) i].root == song->partKeys[(size_t) i]->root && bank.patterns[(size_t) i].mode == song->partKeys[(size_t) i]->mode);
            }
        }
        // Every alternative is a real progression (readSongFile checks it) and fits the key of the song, or is borrowed on purpose.
        const auto& lib = *casal::factoryLibrary();
        for (int i = 0; i < parts; ++i)
        {
            const auto& pr = lib.progressions;
            for (const auto& alt : song->partAlternatives[(size_t) i])
            {
                const bool fits = casal::progressionFitsKey (pr.items[(size_t) pr.names.indexOf (alt)], lib.qualities, song->partKeys[(size_t) i]->mode);
                if (! fits)
                    std::fprintf (stderr, "template %s part %d: alternative '%s' does not fit the key\n", t.id.c_str(), i + 1, alt.c_str());
                CHECK (fits);
            }
        }
    }
}

TEST (casal_song_templates_tracks_that_share_the_chords_share_the_rate)
{
    // The chord lane of a part counts steps of each track's own rate: two tracks at different rates would hear the chords change at different times.
    for (const auto& t : casal::factorySongTemplates())
    {
        const auto song = casal::readSongFile (t.text);
        CHECK (song.has_value());
        if (! song)
            continue;
        for (int i = 0; i < casal::kPatterns; ++i)
        {
            if (song->partNames[(size_t) i].empty())
                continue;
            int rate = -1;
            for (size_t k = 0; k < song->tracks.size(); ++k)
            {
                if (song->tracks[k].ownHarmony)
                    continue;
                const int r = casal::instanceBank (*song, (int) k).patterns[(size_t) i].rate;
                CHECK (rate < 0 || rate == r);
                rate = r;
            }
        }
    }
}

// A track that keeps its own harmony at another rate writes its chord steps in its own steps: every cell must be scaled with the rate, or
// the track changes chord at other beats than the rest (C149 found three parts where only the steps per chord were).
TEST (casal_song_templates_every_track_of_a_part_changes_chord_on_the_same_beats)
{
    for (const auto& t : casal::factorySongTemplates())
    {
        const auto song = casal::readSongFile (t.text);
        CHECK (song.has_value());
        if (! song)
            continue;
        for (int i = 0; i < casal::kPatterns; ++i)
        {
            if (song->partNames[(size_t) i].empty())
                continue;
            std::vector<double> first;
            for (size_t k = 0; k < song->tracks.size(); ++k)
            {
                const auto& p = casal::instanceBank (*song, (int) k).patterns[(size_t) i];
                std::vector<double> beats;
                for (int c = 0; c < p.chordLength; ++c)
                    beats.push_back ((p.chordSteps[(size_t) c] > 0 ? p.chordSteps[(size_t) c] : p.stepsPerChord) / casal::stepsPerBeat (p.rate));
                if (k == 0)
                    first = beats;
                if (beats != first)
                    std::fprintf (stderr, "song %s part %d: track %s changes chord on other beats\n", t.id.c_str(), i + 1, song->tracks[k].name.c_str());
                CHECK (beats == first);
            }
        }
    }
}

TEST (casal_song_templates_carry_the_style_they_use_inside)
{
    // A template does not depend on the factory table: a pattern that names a style by a recipe finds it in the `styles` of its own track.
    for (const auto& t : casal::factorySongTemplates())
    {
        const auto v = juce::JSON::parse (t.text);
        if (const auto* tracks = v["tracks"].getArray())
            for (const auto& track : *tracks)
            {
                juce::StringArray own;
                if (const auto* styles = track["styles"].getArray())
                    for (const auto& s : *styles)
                        own.add (s["id"].toString());
                if (const auto* patterns = track["patterns"].getArray())
                    for (const auto& p : *patterns)
                        if (p.hasProperty ("recipe"))
                            CHECK (own.contains (p["recipe"]["style"].toString()));
            }
    }
}

#if 0 // off: the new songs (18-11) write their chords by hand, one bar per chord or two, and do not copy a factory progression cell by cell
TEST (casal_song_templates_every_part_uses_a_factory_progression)
{
    // Each part's chord lane is one of the factory progressions, cell by cell.
    const auto& lib = *casal::factoryLibrary();
    for (const auto& t : casal::factorySongTemplates())
    {
        const auto song = casal::readSongFile (t.text);
        CHECK (song.has_value());
        if (! song)
            continue;
        for (size_t i = 0; i < song->partChords.size(); ++i)
        {
            if (! song->partChords[i])
                continue;
            bool found = false;
            for (const auto& p : lib.progressions.items)
            {
                casal::Snapshot s;
                casal::applyProgressionCells (s, p);
                found = found || casal::chordKey (s) == casal::chordKey (*song->partChords[i]);
            }
            CHECK (found); // every part's chords are one of the factory progressions
        }
    }
}
#endif

TEST (casal_song_templates_the_users_folder_lists_their_songs_as_yours)
{
    // the.casalsong files of a folder, sorted by name, with what each says about itself; the genre is the first tag; a file that does not read is left out.
    juce::TemporaryFile folder;
    const auto dir = folder.getFile();
    CHECK (dir.createDirectory());
    const auto body = R"("tracks":[{"name":"Bass","patterns":[{"lanes":{"gate":{"steps":[1]}}}]}]})";
    const auto head = juce::String (R"({"format":"casal-song","version":1,)");
    dir.getChildFile ("b-song.casalsong").replaceWithText (head + R"("name":"Beta","tags":["rock","loud"],"description":"x much","bpm":140,"use":"live","energy":5,)" + body);
    dir.getChildFile ("a-song.casalsong").replaceWithText (head + body);
    dir.getChildFile ("broken.casalsong").replaceWithText ("not json");
    dir.getChildFile ("notes.txt").replaceWithText ("ignored");

    const auto mine = casal::userSongTemplates (dir);
    CHECK (mine.size() == 2 && mine[0].id == "a-song" && mine[1].id == "b-song");
    CHECK (mine[0].yours && mine[0].name == "a-song" && mine[0].category == "yours" && mine[0].bpm == 0 && mine[0].file == dir.getChildFile ("a-song.casalsong"));
    CHECK (mine[1].name == "Beta" && mine[1].category == "rock" && mine[1].tags.size() == 2 && mine[1].bpm == 140 && mine[1].use == "live" && mine[1].energy == 5);
    CHECK (casal::userSongTemplates (dir.getChildFile ("missing")).empty());
    dir.deleteRecursively();
}
