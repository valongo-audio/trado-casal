// New song guided, Source/NewSongBuilder.h: genre + structure + intensity -> a song that the importer reads with no problem.
#include "check.h"
#include "NewSongBuilder.h"
#include "SongCompanion.h"
#include "SongFileImport.h"

namespace
{
using namespace trado;

newsong::Choice choiceFor (const std::string& genre, int structure)
{
    newsong::Choice c;
    c.genre = genre;
    c.structure = structure;
    c.bpm = 92;
    return c;
}
} // namespace

TEST (newsong_genres_are_the_folders_of_styles_in_the_order_of_the_sheet)
{
    const auto genres = newsong::genres (style::factoryLibrary());
    CHECK (genres.size() == 20);
    CHECK (genres[0].id == "rock" && genres[0].label == "Rock");
    CHECK (genres[10].label == "R&B" && genres[11].label == "Hip-hop" && genres[17].label == "EDM");
}

TEST (newsong_every_genre_and_structure_makes_a_song_the_importer_accepts)
{
    for (const auto& g : newsong::genres (style::factoryLibrary()))
        for (int s = 0; s < (int) songstructure::all().size(); ++s)
        {
            const auto built = newsong::build (choiceFor (g.id, s), style::factoryLibrary());
            CHECK (built.has_value());
            if (! built)
                continue;
            const auto result = songfile::importSong (built->text);
            CHECK (result.parsed);
            CHECK (result.report.numErrors() == 0);
            CHECK (result.value.parts.size() == (size_t) songstructure::at (s).size());
            CHECK (result.value.styles.size() == 1);
            for (const auto& p : result.value.parts)
                CHECK (p.recipe.has_value() && p.recipe->style == built->styleId && p.length == 64);
        }
}

TEST (newsong_the_parts_have_the_names_and_the_intensity_of_the_template)
{
    auto c = choiceFor ("rock", 0);
    const auto built = newsong::build (c, style::factoryLibrary());
    CHECK (built.has_value());
    const auto result = songfile::importSong (built->text);
    CHECK (result.value.parts[0].name == "Intro" && result.value.parts[2].name == "Chorus" && result.value.parts[6].name == "Outro");
    CHECK (*result.value.parts[2].recipe->x > *result.value.parts[0].recipe->x); // the chorus is denser than the intro
    CHECK (*result.value.parts[2].recipe->y > *result.value.parts[0].recipe->y);
    CHECK (result.value.bpm == 92 && ! result.value.tags.empty() && result.value.tags[0] == "rock");

    c.intensity = { 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 1.0f, 0.1f }; // the bars of the sheet, dragged
    const auto edited = songfile::importSong (newsong::build (c, style::factoryLibrary())->text);
    CHECK (*edited.value.parts[5].recipe->x > *edited.value.parts[2].recipe->x);
}

TEST (newsong_fills_are_the_fills_of_the_drummer_and_add_no_parts)
{
    auto c = choiceFor ("pop", 0);
    const auto with = songfile::importSong (newsong::build (c, style::factoryLibrary())->text);
    CHECK (with.value.parts.size() == 7);                // I V C V B C O: the fills are not parts
    CHECK (with.value.parts[0].recipe->fill == "beat");  // Intro -> Verse
    CHECK (with.value.parts[1].recipe->fill == "bar");   // Verse -> Chorus: the transition
    CHECK (with.value.parts[2].recipe->fill == "beat");
    CHECK (with.value.parts[4].recipe->fill == "bar");   // Bridge -> Chorus
    CHECK (with.value.parts[6].recipe->fill == "none");  // the last part ends as it is

    c.fills = false;
    const auto without = songfile::importSong (newsong::build (c, style::factoryLibrary())->text);
    for (const auto& p : without.value.parts)
        CHECK (p.recipe->fill == "none");
}

TEST (newsong_the_feel_writes_the_swing_and_straight_leaves_the_groove)
{
    auto c = choiceFor ("funk", 1);
    const auto straight = songfile::importSong (newsong::build (c, style::factoryLibrary())->text);
    CHECK (straight.value.parts[0].groove.swing == groove::kDefaultSwing);
    c.feel = newsong::Feel::swing;
    const auto swing = songfile::importSong (newsong::build (c, style::factoryLibrary())->text);
    c.feel = newsong::Feel::shuffle;
    const auto shuffle = songfile::importSong (newsong::build (c, style::factoryLibrary())->text);
    CHECK (swing.value.parts[0].groove.swing > groove::kDefaultSwing);
    CHECK (shuffle.value.parts[0].groove.swing > swing.value.parts[0].groove.swing);
    CHECK (shuffle.value.parts[0].groove.swing <= 75);
}

TEST (newsong_the_style_follows_the_tempo_and_the_seed_breaks_a_tie)
{
    const auto& lib = style::factoryLibrary();
    for (const auto& g : newsong::genres (lib))
    {
        const auto id = newsong::pickStyle (lib, g.id, 70, newsong::Feel::straight, 1);
        CHECK (! id.empty());
        const auto* e = lib.find (id);
        CHECK (e != nullptr && e->style.tags.front() == g.id);
    }
    // Rock has styles of several tempos: a slow song takes a slow one when the genre has it.
    const auto slow = lib.find (newsong::pickStyle (lib, "rock", 70, newsong::Feel::straight, 1));
    CHECK (slow != nullptr && newsong::hasTag (slow->style, "slow"));
    CHECK (newsong::pickStyle (lib, "rock", 70, newsong::Feel::straight, 1) == newsong::pickStyle (lib, "rock", 70, newsong::Feel::straight, 1));
    CHECK (newsong::pickStyle (lib, "nope", 70, newsong::Feel::straight, 1).empty());
}

TEST (newsong_summary_says_what_will_be_created)
{
    auto c = choiceFor ("rock", 0);
    CHECK (newsong::summary (c, "Reza") == "Creates 7 parts + fills in Rock at 92 BPM, for Reza");
    c.fills = false;
    c.bpm = 0;
    c.feel = newsong::Feel::swing;
    CHECK (newsong::summary (c, "") == "Creates 7 parts in Rock, Swing");
}

TEST (newsong_the_companion_casal_song_has_the_parts_of_the_template)
{
    songcompanion::Info info;
    info.name = "Rock \xc2\xb7 Verse / Chorus";
    info.genre = "rock";
    info.bpm = 92;
    info.energy = 3;
    const auto text = songcompanion::tradoSongText (info, songstructure::partNames (songstructure::at (0)));
    const auto result = songfile::importSong (text.toStdString()); // what Casal writes for Trado reads in Trado
    CHECK (result.parsed && result.report.numErrors() == 0);
    CHECK (result.value.parts.size() == 7 && result.value.parts[4].name == "Bridge");
    CHECK (songcompanion::fileNameOf ("Rock \xc2\xb7 Verse / Chorus") == "Rock  Verse  Chorus");
}
