#include "check.h"
#include "song_fixture.h"

#include "drummer_fixture.h"

#include "SongFileImport.h"

// Reading a song out of a chat reply.

using namespace trado;

namespace
{
const style::Style* factoryStyle (const std::string& id)
{
    const auto& s = drummer::fixture::factory (id);
    return s.id.empty() ? nullptr : &s;
}

const std::string kJson = testsong::withFactoryStyles (R"({ "schema": 1, "type": "song", "name": "From a chat", "parts": [ { "length": 16, "recipe": { "style": "rock" } } ] })");

bool reads (const std::string& text)
{
    const auto r = songfile::importSong (text);
    return r.parsed && r.report.ok() && r.value.name == "From a chat" && r.value.parts.size() == 1;
}
}

TEST (import_the_bare_json_and_json_with_prose_around_it)
{
    CHECK (reads (kJson));
    CHECK (reads ("Sure! Here is your song:\n\n" + kJson + "\n\nLet me know if you want it harder."));
    CHECK (reads ("\xEF\xBB\xBF" + kJson));
    CHECK (reads ("  \n\n" + kJson + "  \n"));
}

TEST (import_fenced_blocks_with_or_without_a_language_tag)
{
    CHECK (reads ("Here:\n```json\n" + kJson + "\n```\nEnjoy"));
    CHECK (reads ("```\n" + kJson + "\n```"));
    CHECK (reads ("```JSON\n" + kJson + "\n```"));
    // An earlier block without an object does not hide the one that has it; braces in prose before the block do not matter either.
    CHECK (reads ("First a note:\n```text\nno braces\n```\nThen the song:\n```json\n" + kJson + "\n```"));
}

TEST (import_braces_and_quotes_inside_strings_do_not_confuse_the_object_finder)
{
    const std::string tricky = R"({ "schema": 1, "type": "song", "name": "From a chat", "description": "a } and a { and a \" quote",
        "parts": [ { "length": 16, "rows": [] } ] })";
    CHECK (reads ("text {not json} " + tricky + " trailing }"));
    CHECK (songfile::extractJson ("x " + tricky + " y") == tricky);
    CHECK (songfile::extractJson ("no object here").empty() && songfile::extractJson ("{ never closes").empty() && songfile::extractJson ("").empty());
}

TEST (import_typographic_quotes_and_trailing_commas_are_repaired)
{
    // The same JSON with every straight quote turned into an opening or closing typographic one, in turn (what a chat editor does).
    std::string curly;
    bool open = true;

    for (char c : kJson)
    {
        if (c == '"')
        {
            curly += open ? "\xE2\x80\x9C" : "\xE2\x80\x9D";
            open = ! open;
        }
        else
        {
            curly += c;
        }
    }

    CHECK (reads ("Here it is: " + curly));

    const std::string trailing = R"({ "schema": 1, "type": "song", "name": "From a chat", "parts": [ { "length": 16, "rows": [], }, ], })";
    CHECK (reads (trailing));

    // A typographic quote INSIDE a name is kept when the text reads as it came.
    const std::string named = R"({ "schema": 1, "type": "song", "name": "Rock “live”", "parts": [ { "length": 16, "rows": [] } ] })";
    const auto r = songfile::importSong (testsong::withFactoryStyles (named));
    CHECK (r.report.ok() && r.value.name == "Rock “live”");
}

TEST (import_what_is_not_a_song_says_why_and_applies_nothing)
{
    auto r = songfile::importSong (testsong::withFactoryStyles ("I could not make a song, sorry."));
    CHECK (! r.parsed && r.report.has (style::Code::badJson));

    r = songfile::importSong (testsong::withFactoryStyles ("{ \"schema\": 1, \"type\": \"song\", \"name\": \"X\", \"parts\": [ { \"length\": 16, \"recipe\": { \"style\": \"nope\" } } ] }"));
    CHECK (r.parsed && ! r.report.ok() && r.report.has (style::Code::unknownStyle));

    r = songfile::importSong (testsong::withFactoryStyles ("{ \"schema\": 7, \"type\": \"template\", \"name\": \"X\", \"parts\": [] }"));
    CHECK (r.report.has (style::Code::unsupportedSchema));
}
