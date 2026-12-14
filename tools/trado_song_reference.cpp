// trado_song_reference: the MIDI every factory song plays, in a canonical text format, as a regression test.
//
//   trado_song_reference [--update-reference] <songs/factory dir> <tests/reference dir>
//
// For each songs/factory/<genre>/<name>.json: loads the song the way the plugin does (the batch writer on a new instance; songs tagged `layers`
// on the test map tests/data/kits/layer-routing.xml, the others on General MIDI), renders each part with the real scheduler (OfflineRender.h:
// groove, swing, rate and track settings included) and writes one line per note to <reference dir>/<genre>/<name>.txt:
//
//   P<part, 2 digits> <instrument> <tick> <velocity> <duration in ticks>        (960 ticks per quarter, 120 bpm, one lap)
//
// The instrument is the row's ROLE (kick, hat_open, kick_sub...) or, without a role, its name. Neither the MIDI note nor the channel is written: they are
// the destination (PLAN §1), so changing a kit or a note map does not break the reference. Lines are sorted by part, tick, instrument, velocity, duration.
// Without --update-reference it compares and prints, for the first differences, the song, the part and the instrument. Exit code: 0 identical, 1 different,
// 2 usage or I/O problem. Development only: built with -DTRADO_BUILD_TESTS=ON, never part of a plugin.

#include "DrummerBatch.h"
#include "NoteMaps.h"
#include "OfflineRender.h"
#include "Roles.h"
#include "SongFileParse.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

using namespace trado;

namespace
{
// The synthetic map keeps each layer in a separate row and MIDI channel.
constexpr const char* kLayersKitFile = TRADO_TEST_DATA_DIR "/kits/layer-routing.xml";

struct Line
{
    int part = 0;
    std::int64_t tick = 0;
    std::string instrument;
    int velocity = 0;
    std::int64_t duration = 0;

    bool operator< (const Line& o) const
    {
        return std::tie (part, tick, instrument, velocity, duration) < std::tie (o.part, o.tick, o.instrument, o.velocity, o.duration);
    }

    std::string text() const
    {
        char buf[64];
        std::snprintf (buf, sizeof buf, "P%02d ", part + 1);
        return std::string (buf) + instrument + " " + std::to_string (tick) + " " + std::to_string (velocity) + " " + std::to_string (duration);
    }
};

std::string instrumentOf (const Pattern& pattern, int row)
{
    const int role = pattern.getRole (row);

    if (role >= 0 && role < style::kNumRoles)
        return style::kRoles[static_cast<std::size_t> (role)].name;

    std::string name = pattern.getRowName (row);
    std::replace (name.begin(), name.end(), ' ', '_');
    return name.empty() ? "row" + std::to_string (row) : name;
}

/** Every note every part of the song plays, or an empty optional (with `error`) when the song does not load. */
bool renderSong (const juce::File& file, std::vector<Line>& out, std::string& error)
{
    const auto text = file.loadFileAsString().toStdString();
    const auto parsed = songfile::parseAndValidate (text);

    if (! parsed.parsed || ! parsed.report.ok())
    {
        error = "does not validate";
        return false;
    }

    auto pattern = std::make_unique<Pattern>();
    const bool layers = std::find (parsed.value.tags.begin(), parsed.value.tags.end(), "layers") != parsed.value.tags.end();

    if (layers)
    {
        notemap::Factory map;
        const auto text = juce::File (kLayersKitFile).loadFileAsString().toStdString();

        if (! notemap::parseFactory (text.c_str(), map) || ! notemap::apply (*pattern, map.rows))
        {
            error = std::string ("cannot read the note map ") + kLayersKitFile;
            return false;
        }
    }

    drummer::DrummerState state;
    undo::SectionStacks stacks;
    const auto plan = drummer::batch::plan (parsed.value, drummer::batch::rowsOf (*pattern));

    if (! plan.ok() || ! drummer::batch::write (plan, *pattern, state, stacks))
    {
        error = "the batch writer refuses it: " + plan.error;
        return false;
    }

    for (int part = 0; part < pattern->getNumParts(); ++part)
    {
        pattern->setSelectedPattern (part);
        const auto rendered = offline::render (*pattern, offline::Options {});

        for (const auto& n : rendered.notes)
            out.push_back ({ part, n.tickOn, instrumentOf (*pattern, n.voice), n.velocity, n.tickOff - n.tickOn });
    }

    std::sort (out.begin(), out.end());
    return true;
}

std::vector<std::string> splitLines (const juce::String& text)
{
    std::vector<std::string> lines;

    for (const auto& l : juce::StringArray::fromLines (text))
        if (l.isNotEmpty())
            lines.push_back (l.toStdString());

    return lines;
}
} // namespace

int main (int argc, char** argv)
{
    bool update = false;
    std::vector<std::string> positional;

    for (int i = 1; i < argc; ++i)
    {
        if (std::string (argv[i]) == "--update-reference")
            update = true;
        else
            positional.push_back (argv[i]);
    }

    if (positional.size() != 2)
    {
        std::fprintf (stderr, "usage: %s [--update-reference] <songs/factory dir> <tests/reference dir>\n", argv[0]);
        return 2;
    }

    const juce::File songsDir (positional[0]), referenceDir (positional[1]);

    if (! songsDir.isDirectory())
    {
        std::fprintf (stderr, "not a folder: %s\n", positional[0].c_str());
        return 2;
    }

    auto songs = songsDir.findChildFiles (juce::File::findFiles, true, "*.json");
    songs.sort();

    int different = 0, written = 0, checked = 0;
    std::map<std::string, bool> expected; // the reference files the songs account for

    for (const auto& song : songs)
    {
        const auto relative = song.getRelativePathFrom (songsDir).replaceCharacter ('\\', '/');
        const auto referenceFile = referenceDir.getChildFile (relative.upToLastOccurrenceOf (".json", false, true) + ".txt");
        expected[referenceFile.getFullPathName().toStdString()] = true;

        std::vector<Line> lines;
        std::string error;

        if (! renderSong (song, lines, error))
        {
            std::printf ("%s: %s\n", relative.toRawUTF8(), error.c_str());
            ++different;
            continue;
        }

        std::string text;

        for (const auto& l : lines)
            text += l.text() + "\n";

        if (update)
        {
            if (! referenceFile.getParentDirectory().createDirectory().wasOk() || ! referenceFile.replaceWithText (text, false, false, "\n"))
            {
                std::fprintf (stderr, "cannot write %s\n", referenceFile.getFullPathName().toRawUTF8());
                return 2;
            }

            ++written;
            continue;
        }

        ++checked;

        if (! referenceFile.existsAsFile())
        {
            std::printf ("%s: no reference file\n", relative.toRawUTF8());
            ++different;
            continue;
        }

        const auto before = splitLines (referenceFile.loadFileAsString());
        std::vector<std::string> after;

        for (const auto& l : lines)
            after.push_back (l.text());

        if (before == after)
            continue;

        ++different;
        std::printf ("%s: DIFFERENT (%zu notes in the reference, %zu now)\n", relative.toRawUTF8(), before.size(), after.size());
        // Notes only in one of the two, as lines (both sorted): the song, part and instrument are in the line itself.
        auto sortedBefore = before, sortedAfter = after; // text order, which is not the numeric order of the lines
        std::sort (sortedBefore.begin(), sortedBefore.end());
        std::sort (sortedAfter.begin(), sortedAfter.end());
        std::vector<std::string> onlyBefore, onlyAfter;
        std::set_difference (sortedBefore.begin(), sortedBefore.end(), sortedAfter.begin(), sortedAfter.end(), std::back_inserter (onlyBefore));
        std::set_difference (sortedAfter.begin(), sortedAfter.end(), sortedBefore.begin(), sortedBefore.end(), std::back_inserter (onlyAfter));

        for (std::size_t i = 0; i < std::min<std::size_t> (onlyBefore.size(), 6); ++i)
            std::printf ("    reference: %s\n", onlyBefore[i].c_str());

        for (std::size_t i = 0; i < std::min<std::size_t> (onlyAfter.size(), 6); ++i)
            std::printf ("    now:       %s\n", onlyAfter[i].c_str());
    }

    if (update)
    {
        std::printf ("reference written for %d songs in %s\n", written, referenceDir.getFullPathName().toRawUTF8());
        return different > 0 ? 1 : 0;
    }

    // A reference file with no song is stale: a song was removed or renamed without regenerating.
    for (const auto& f : referenceDir.findChildFiles (juce::File::findFiles, true, "*.txt"))
        if (expected.find (f.getFullPathName().toStdString()) == expected.end())
        {
            std::printf ("%s: reference file without a song\n", f.getRelativePathFrom (referenceDir).toRawUTF8());
            ++different;
        }

    std::printf ("%d songs checked, %d different\n", checked, different);
    return different > 0 ? 1 : 0;
}
