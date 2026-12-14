// trado_song_bake: rewrites the factory songs so they carry the RESULT of every part. One-off, development only.
//
//   trado_song_bake <songs/factory dir>
//
// Each song is loaded with the batch writer on an instance that has a row for EACH of the 20 roles (so the Drummer writes everything its styles draw, the
// layers included), and saved again with songFromPattern: every recipe part then carries its recipe AND its rows, by instrument. The name, description, use,
// energy, bpm, tags and the styles of the file are kept. The compared MIDI does not change: tests/reference (trado_song_reference) says so.

#include "DrummerBatch.h"
#include "Library.h"
#include "Parts.h"
#include "Rows.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"

#include <juce_core/juce_core.h>

#include <cstdio>
#include <memory>

using namespace trado;

namespace
{
/** An instance with one row per role, in the order of the roles; the notes only have to be different. */
void makeRoleRows (Pattern& pattern)
{
    rows::Layout layout;

    for (int role = 0; role < style::kNumRoles; ++role)
    {
        const auto d = style::roleDefaults (role);
        rows::RowData row;
        row.id = d.id;
        row.note = role < style::kNumDrumRoles ? d.id : 60 + (role - style::kNumDrumRoles);
        row.name = d.label;
        row.icon = d.icon;
        row.roles = role;
        row.choke = d.choke;
        layout.rows.push_back (std::move (row));
    }

    rows::restore (pattern, layout);
}
} // namespace

int main (int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf (stderr, "usage: %s <songs/factory dir>\n", argv[0]);
        return 2;
    }

    auto files = juce::File (argv[1]).findChildFiles (juce::File::findFiles, true, "*.json");
    files.sort();
    int done = 0, failed = 0;

    for (const auto& file : files)
    {
        const auto parsed = songfile::parseAndValidate (file.loadFileAsString().toStdString());

        if (! parsed.parsed || ! parsed.report.ok())
        {
            std::printf ("%s: does not validate\n", file.getFileName().toRawUTF8());
            ++failed;
            continue;
        }

        auto pattern = std::make_unique<Pattern>();
        makeRoleRows (*pattern);
        drummer::DrummerState state;
        undo::SectionStacks stacks;
        const auto plan = drummer::batch::plan (parsed.value, drummer::batch::rowsOf (*pattern));

        if (! plan.ok() || ! drummer::batch::write (plan, *pattern, state, stacks))
        {
            std::printf ("%s: the batch writer refuses it: %s\n", file.getFileName().toRawUTF8(), plan.error.c_str());
            ++failed;
            continue;
        }

        auto out = songfile::songFromPattern (*pattern, state, parsed.value.name, parsed.value.styles);
        out.description = parsed.value.description;
        out.use = parsed.value.use;
        out.energy = parsed.value.energy;
        out.bpm = parsed.value.bpm;
        out.tags = parsed.value.tags;

        if (! file.replaceWithText (juce::String::fromUTF8 (songfile::writeSong (out).c_str()), false, false, "\n"))
        {
            std::printf ("%s: cannot write\n", file.getFileName().toRawUTF8());
            ++failed;
            continue;
        }

        ++done;
    }

    std::printf ("%d songs rewritten, %d failed\n", done, failed);
    return failed > 0 ? 1 : 0;
}
