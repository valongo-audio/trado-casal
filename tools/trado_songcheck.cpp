// trado_songcheck: validates song files  from the command line.
//
//   trado_songcheck [--grid] [--kit "name of a factory note map or path of a kit .xml"] <song.json>...
//
// A recipe may only name the styles the song carries itself: the result does not depend on the machine. For each file: every error and warning with its JSON path, then a summary to review by eye (one line per part, with the hits
// the batch writer, DrummerBatch.h, puts in it on the rows of a new instance, or of the note map given with --kit, when the song has no errors).
// With --grid, every part also prints the rows it writes, one character per step (to read the density and the dynamics without a host). Exit code:
// 0 if no file has errors, 1 if any has, 2 on a usage or reading problem. Not part of the plugin: built only with -DTRADO_BUILD_SONGCHECK=ON.

#include "DrummerBatch.h"
#include "NoteMaps.h"
#include "Library.h"
#include "PatternState.h"
#include "SongFileParse.h"
#include "SongFileWrite.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace trado;

namespace
{
bool readFile (const std::string& path, std::string& out)
{
    std::ifstream in (path, std::ios::binary);

    if (! in)
        return false;

    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

std::string number (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%g", v);
    return buf;
}

std::string grooveSummary (const songfile::GrooveSpec& g)
{
    const songfile::GrooveSpec d;
    std::string out;
    auto add = [&] (const char* name, int v, int def) { if (v != def) out += std::string (out.empty() ? "" : " ") + name + "=" + std::to_string (v); };
    add ("swing", g.swing, d.swing);
    add ("humvel", g.humanizeVelocity, d.humanizeVelocity);
    add ("humtime", g.humanizeTiming, d.humanizeTiming);
    add ("accvel", g.accentVelocity, d.accentVelocity);
    add ("beatemph", g.beatEmphasis, d.beatEmphasis);
    add ("notelen", g.noteLength, d.noteLength);
    add ("flam", g.flamTime, d.flamTime);

    if (g.rate != d.rate)
        out += std::string (out.empty() ? "" : " ") + "rate=" + g.rate;

    return out.empty() ? "default groove" : out;
}

/** One step of --grid: '.' off, then by velocity 'g' (up to 50, a ghost), 'x' (51 to 90), 'X' (91 to 110) and '#' (above 110). */
char stepGlyph (std::uint32_t bits)
{
    if ((bits & cell::kOnBit) == 0)
        return '.';

    const int v = static_cast<int> ((bits & cell::kVelocityMask) >> cell::kVelocityShift);
    return v <= 50 ? 'g' : v <= 90 ? 'x' : v <= 110 ? 'X' : '#';
}

/** The rows of a planned part that have hits: name, the steps (a space every beat, a bar line every bar), hits and mean velocity. */
void printGrid (const drummer::batch::PartPlan& part, const Pattern& rows)
{
    for (int r = 0; r < rows.getNumRows(); ++r)
    {
        const auto& cells = part.cells[static_cast<std::size_t> (r)];
        std::string line;
        int hits = 0, velocitySum = 0;

        for (int s = 0; s < part.length; ++s)
        {
            if (s > 0)
                line += s % 16 == 0 ? "|" : s % 4 == 0 ? " " : "";

            const auto bits = cells[static_cast<std::size_t> (s)];
            line += stepGlyph (bits);

            if ((bits & cell::kOnBit) != 0)
            {
                ++hits;
                velocitySum += static_cast<int> ((bits & cell::kVelocityMask) >> cell::kVelocityShift);
            }
        }

        if (hits > 0)
            std::printf ("       %-12.12s |%s|  %2d hits, mean velocity %d\n", rows.getRowName (r).c_str(), line.c_str(), hits, velocitySum / hits);
    }
}

/** Returns the number of errors; -1 if the file could not be read. */
int check (const std::string& path, bool grid, const std::string& kit = {})
{
    std::printf ("== %s\n", path.c_str());

    std::string text;

    if (! readFile (path, text))
    {
        std::printf ("  cannot read the file\n");
        return -1;
    }

    const auto result = songfile::parseAndValidate (text);

    for (const auto& i : result.report.issues)
        std::printf ("  %s %s: %s\n", i.severity == style::Severity::error ? "error  " : "warning", i.path.empty() ? "(file)" : i.path.c_str(), i.message.c_str());

    if (result.parsed)
    {
        const auto& t = result.value;
        std::printf ("\n  song \"%s\", %zu part(s), %zu embedded style(s)\n", t.name.c_str(), t.parts.size(), t.styles.size());

        if (! t.tags.empty())
        {
            std::string tags;

            for (const auto& tag : t.tags)
                tags += (tags.empty() ? "" : ", ") + tag;

            std::printf ("  tags: %s\n", tags.c_str());
        }

        // What the batch writer would write on the rows of a new instance (only for a song without errors: plan() expects a valid one).
        drummer::batch::BatchResult planned;
        const auto fresh = std::make_unique<Pattern>();

        if (! kit.empty())
        {
            bool found = false;

            for (const auto& map : notemap::factoryMaps())
                if (map.name == kit)
                    found = notemap::apply (*fresh, map.rows);

            if (! found) // not a factory map: the path of a kit file (tests/data/kits/, a user map)
            {
                std::string kitText;
                found = readFile (kit, kitText) && state::readKit (*fresh, kitText.data(), static_cast<int> (kitText.size()));
            }

            if (! found)
            {
                std::printf ("  error   --kit: no factory note map or kit file \"%s\"\n", kit.c_str());
                return 1;
            }
        }

        if (result.report.ok())
        {
            planned = drummer::batch::plan (t, drummer::batch::rowsOf (*fresh));
        }

        for (std::size_t i = 0; i < t.parts.size(); ++i)
        {
            const auto& p = t.parts[i];
            std::printf ("  %2zu %-24s %2d steps  ", i + 1, p.name.empty() ? "(no name)" : p.name.c_str(), p.length);

            if (planned.ok())
                std::printf ("%3d hits  ", planned.parts[i].hits());

            if (p.recipe)
            {
                const auto& r = *p.recipe;
                std::printf ("recipe %s x %s y %s seed %llu fill %s", r.style.c_str(), r.x ? number (*r.x).c_str() : "start",
                             r.y ? number (*r.y).c_str() : "start", static_cast<unsigned long long> (r.seed), r.fill.c_str());
            }

            if (p.recipe && p.rows)
                std::printf (" + %zu row(s) as they are", p.rows->size());
            else if (p.rows)
                std::printf ("manual, %zu row(s)", p.rows->size());

            if (! p.locks.empty())
                std::printf (", %zu lock(s)", p.locks.size());

            std::printf ("  [%s]\n", grooveSummary (p.groove).c_str());

            if (grid && planned.ok())
                printGrid (planned.parts[i], *fresh);
        }
    }

    std::printf ("\n  %d error(s), %d warning(s)\n\n", result.report.numErrors(), result.report.numWarnings());
    return result.report.numErrors();
}
} // namespace

int main (int argc, char** argv)
{
    std::vector<std::string> files;
    bool grid = false;
    std::string kit;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];

        if (arg == "--grid")
            grid = true;
        else if (arg == "--kit" && i + 1 < argc)
            kit = argv[++i];
        else
            files.push_back (arg);
    }

    if (files.empty())
    {
        std::fprintf (stderr, "usage: %s [--grid] [--kit \"map name\"] <song.json>...\n", argv[0]);
        return 2;
    }

    bool anyError = false, unreadable = false;

    for (const auto& f : files)
    {
        const int errors = check (f, grid, kit);
        unreadable = unreadable || errors < 0;
        anyError = anyError || errors > 0;
    }

    return unreadable ? 2 : anyError ? 1 : 0;
}
