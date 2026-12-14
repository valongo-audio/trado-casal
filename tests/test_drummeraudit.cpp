#include "check.h"

#include "DrummerAudit.h"
#include "DrumMap.h"
#include "Library.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <vector>

// The Drummer ear-audit tool, run as a function without the binary.

using namespace trado;

namespace
{
juce::File tempDir (const char* name)
{
    auto d = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_audit_test").getChildFile (name);
    d.deleteRecursively();
    return d;
}

audit::Options optionsFor (const juce::File& dir, bool full = false)
{
    audit::Options o;
    o.styles = { "rock" };
    o.outDir = dir.getFullPathName().toStdString();
    o.full = full;
    return o;
}

int runQuiet (const audit::Options& o)
{
    std::ostringstream out, err;
    const int code = audit::runAudit (o, out, err);

    if (code != 0)
        std::printf ("audit failed: %s\n", err.str().c_str());

    return code;
}

int countMid (const juce::File& dir)
{
    return dir.findChildFiles (juce::File::findFiles, false, "*.mid").size();
}

juce::MemoryBlock bytes (const juce::File& f)
{
    juce::MemoryBlock m;
    f.loadFileAsData (m);
    return m;
}
} // namespace

TEST (audit_short_grid_has_six_plus_drag_and_guide)
{
    const auto dir = tempDir ("short");
    CHECK (runQuiet (optionsFor (dir)) == 0);
    CHECK (countMid (dir.getChildFile ("rock")) == 8); // 3 X x 2 Y x 1 seed, drag, guide
    CHECK (dir.getChildFile ("rock").getChildFile ("audit.csv").existsAsFile());
    CHECK (dir.getChildFile ("rock").getChildFile ("rock_x0.2_y0.3_s1.mid").existsAsFile());
    CHECK (dir.getChildFile ("rock").getChildFile ("rock_drag.mid").existsAsFile());
    CHECK (dir.getChildFile ("rock").getChildFile ("rock_guide.mid").existsAsFile());
    dir.deleteRecursively();
}

TEST (audit_full_grid_has_eighteen_plus_two)
{
    const auto dir = tempDir ("full");
    CHECK (runQuiet (optionsFor (dir, true)) == 0);
    CHECK (countMid (dir.getChildFile ("rock")) == 20);
    CHECK (dir.getChildFile ("rock").getChildFile ("rock_x0.8_y0.8_s3.mid").existsAsFile());
    dir.deleteRecursively();
}

TEST (audit_is_deterministic_byte_for_byte)
{
    const auto a = tempDir ("det_a"), b = tempDir ("det_b");
    auto oa = optionsFor (a), ob = optionsFor (b);
    oa.styles = ob.styles = { "rock", "house" };
    CHECK (runQuiet (oa) == 0);
    CHECK (runQuiet (ob) == 0);
    int compared = 0;

    for (const auto& f : a.findChildFiles (juce::File::findFiles, true, "*"))
    {
        const auto other = b.getChildFile (f.getRelativePathFrom (a));
        CHECK (other.existsAsFile());
        CHECK (bytes (f) == bytes (other));
        ++compared;
    }

    CHECK (compared == 18); // 2 styles x (8 mid + csv)
    a.deleteRecursively();
    b.deleteRecursively();
}

TEST (audit_csv_header_and_rows)
{
    const auto dir = tempDir ("csv");
    CHECK (runQuiet (optionsFor (dir)) == 0);
    const auto lines = juce::StringArray::fromLines (dir.getChildFile ("rock").getChildFile ("audit.csv").loadFileAsString());
    CHECK (lines[0] == "archivo,estilo,x,y,seed,guia,veredicto,nota");
    CHECK (lines[1] == "rock/rock_x0.2_y0.3_s1.mid,rock,0.2,0.3,1,\"\",,\"\"");
    CHECK (lines[6] == "rock/rock_x0.8_y0.8_s1.mid,rock,0.8,0.8,1,\"\",,\"\"");
    CHECK (lines[7] == "rock/rock_drag.mid,rock,0-1,0.5,1,\"\",,\"\"");
    CHECK (lines[8] == "rock/rock_guide.mid,rock,0.5,0.5,1,\"kick=X..x..x.X.x.....\",,\"\"");
    CHECK (lines.size() == 10 && lines[9].isEmpty()); // 1 header + 8 rows + the final newline
    dir.deleteRecursively();
}

TEST (audit_mid_files_parse_and_use_the_kit_notes)
{
    const auto dir = tempDir ("mid");
    CHECK (runQuiet (optionsFor (dir)) == 0);
    std::set<int> table;

    for (const auto& v : kVoices)
        table.insert (v.note);

    CHECK (table.size() == 14);

    for (const auto& f : dir.getChildFile ("rock").findChildFiles (juce::File::findFiles, false, "*.mid"))
    {
        const auto data = bytes (f);
        CHECK (data.getSize() > 22 && std::memcmp (data.getData(), "MThd", 4) == 0);

        juce::MemoryInputStream in (data, false);
        juce::MidiFile midi;
        CHECK (midi.readFrom (in));
        CHECK (midi.getNumTracks() == 1);

        int noteOns = 0;
        const auto* track = midi.getTrack (0);

        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& m = track->getEventPointer (i)->message;

            if (m.isNoteOn())
            {
                ++noteOns;
                CHECK (table.count (m.getNoteNumber()) == 1);
                CHECK (m.getChannel() == 1);
            }
        }

        CHECK (noteOns > 16);
    }

    dir.deleteRecursively();
}

TEST (audit_drag_is_eleven_phrases_and_guide_has_the_kick)
{
    const auto dir = tempDir ("drag");
    CHECK (runQuiet (optionsFor (dir)) == 0);

    const auto lastTick = [] (const juce::File& f)
    {
        juce::MemoryInputStream in (bytes (f), false);
        juce::MidiFile midi;
        midi.readFrom (in);
        return midi.getLastTimestamp();
    };

    const double lap = lastTick (dir.getChildFile ("rock").getChildFile ("rock_x0.5_y0.3_s1.mid")) / 2.0; // 2 laps of 64 steps
    const double drag = lastTick (dir.getChildFile ("rock").getChildFile ("rock_drag.mid"));
    CHECK (drag > 10.0 * lap * 0.95 && drag < 11.0 * lap * 1.05);
    dir.deleteRecursively();
}

TEST (audit_arguments)
{
    std::ostringstream err;
    audit::Options o;
    CHECK (! audit::parseArgs ({}, o, err)); // --out is required
    CHECK (audit::parseArgs ({ "--out", "x", "--style", "house", "--full", "--bpm", "90", "--fills", "0.25", "--repeats", "3",
                               "--guide", "kick:\"X...X...X..xX...\"", "--guide", "snare:....X.......X..." },
                             o, err));
    CHECK (o.full && o.bpm == 90.0 && o.fills == 0.25 && o.repeats == 3);
    CHECK (o.guides.size() == 2 && o.guides[0].role == "kick" && o.guides[0].text == "X...X...X..xX...");
    CHECK (! audit::parseArgs ({ "--out", "x", "--guide", "kick:X.." }, o, err));
    CHECK (! audit::parseArgs ({ "--out", "x", "--guide", "banjo:X...X...X..xX..." }, o, err));
    CHECK (! audit::parseArgs ({ "--out", "x", "--bogus" }, o, err));
    CHECK (audit::isValidGuideText ("X..x..x.X.x....."));
    CHECK (! audit::isValidGuideText ("X..x..x.X.x...."));
    CHECK (audit::gridX (false).size() * audit::gridY().size() * audit::gridSeeds (false).size() == 6);
    CHECK (audit::gridX (true).size() * audit::gridY().size() * audit::gridSeeds (true).size() == 18);

    std::ostringstream out, err2;
    CHECK (audit::runAuditMain ({ "--out", "x", "--style", "nope" }, out, err2) == 1);
}

namespace
{
/** The tick of every noteOn of `note` in the first .mid of the style folder, in order. */
std::vector<double> noteOnTimes (const juce::File& dir, int note)
{
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.mid");
    files.sort();
    std::vector<double> times;

    if (files.isEmpty())
        return times;

    juce::MemoryInputStream in (bytes (files[0]), false);
    juce::MidiFile midi;
    CHECK (midi.readFrom (in));
    const auto* track = midi.getTrack (0);

    for (int i = 0; i < track->getNumEvents(); ++i)
        if (const auto& m = track->getEventPointer (i)->message; m.isNoteOn() && m.getNoteNumber() == note)
            times.push_back (m.getTimeStamp());

    std::sort (times.begin(), times.end());
    return times;
}
} // namespace

TEST (audit_plays_the_feel_of_a_style_in_the_mid_files)
{
    // rock.json with a +12 ms feel on the snare; the file name is the id, so the same style is audited twice.
    std::string text;

    for (const auto& s : style::embeddedFactory())
        if (s.fileName == "rock.json")
            text = s.text;

    CHECK (! text.empty());
    const auto brace = text.find ('{');
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_audit_test").getChildFile ("feel_src");
    root.deleteRecursively();
    root.createDirectory();
    const auto flatFile = root.getChildFile ("flat.json");
    const auto feelFile = root.getChildFile ("feel.json");
    CHECK (flatFile.replaceWithText (juce::String (text)));
    auto withFeel = text;
    withFeel.insert (brace + 1, "\"feel\": { \"roles\": { \"snare\": { \"accent\": 12, \"normal\": 12, \"ghost\": 12 } } },");
    CHECK (feelFile.replaceWithText (juce::String (withFeel)));

    auto run = [&] (const juce::File& styleFile, const char* name)
    {
        const auto dir = tempDir (name);
        audit::Options o;
        o.styles = { styleFile.getFullPathName().toStdString() };
        o.outDir = dir.getFullPathName().toStdString();
        CHECK (runQuiet (o) == 0);
        return dir;
    };

    const auto flatDir = run (flatFile, "feel_flat");
    const auto feelDir = run (feelFile, "feel_late");
    const auto flatSub = flatDir.findChildFiles (juce::File::findDirectories, false).getFirst();
    const auto feelSub = feelDir.findChildFiles (juce::File::findDirectories, false).getFirst();
    CHECK (flatSub.exists() && feelSub.exists());

    constexpr int kSnare = 38, kKick = 36;
    const auto flatSnare = noteOnTimes (flatSub, kSnare), feelSnare = noteOnTimes (feelSub, kSnare);
    const auto flatKick = noteOnTimes (flatSub, kKick), feelKick = noteOnTimes (feelSub, kKick);
    CHECK (! flatSnare.empty() && flatSnare.size() == feelSnare.size());
    CHECK (flatKick == feelKick); // only the snare moved

    // 100 bpm, 960 ticks per quarter: 1 ms = 1.6 ticks, so 12 ms = 19.2 ticks (the file rounds to whole ticks).
    for (std::size_t i = 0; i < flatSnare.size() && i < feelSnare.size(); ++i)
        CHECK (std::abs ((feelSnare[i] - flatSnare[i]) - 19.2) <= 1.0);

    root.deleteRecursively();
    flatDir.deleteRecursively();
    feelDir.deleteRecursively();
}

TEST (audit_default_guide_varies_by_style_and_genre_tag)
{
    // every genre / style family gets a valid 16-step kick guide suited to its groove.
    const std::vector<std::string> ids = {
        "rock", "house", "techno", "edm", "disco", "pop", "metal", "punk",
        "breakbeat", "electro", "hip-hop", "funk", "soul", "rnb", "reggae",
        "reggaeton", "blues", "country", "ballad", "jazz",
        "acid-house-909", "boom-bap-808", "electro-breaks", "metal-thrash-gallop-200", "unknown-id"
    };

    for (const auto& id : ids)
    {
        const auto g = audit::defaultGuide (id);
        CHECK (g.role == "kick");
        CHECK (audit::isValidGuideText (g.text));
    }

    CHECK (audit::defaultGuide ("rock").text == "X..x..x.X.x.....");
    CHECK (audit::defaultGuide ("house").text == "X...X...X..xX...");
    CHECK (audit::defaultGuide ("breakbeat").text == "X.....x..x......");
    CHECK (audit::defaultGuide ("electro-breaks").text == audit::defaultGuide ("breakbeat").text);
    CHECK (audit::defaultGuide ("acid-house-909").text == audit::defaultGuide ("house").text);
    CHECK (audit::defaultGuide ("boom-bap-808").text == audit::defaultGuide ("hip-hop").text);
    CHECK (audit::defaultGuide ("metal-thrash-gallop-200").text == audit::defaultGuide ("metal").text);
    CHECK (audit::defaultGuide ("metal").text != audit::defaultGuide ("rock").text);
    CHECK (audit::defaultGuide ("reggae").text != audit::defaultGuide ("rock").text);

    // A custom style id falls back to its genre tag before the generic rock guide.
    style::Style custom;
    custom.id = "my-custom-groove";
    custom.tags = { "straight", "funk" };
    CHECK (audit::defaultGuide (custom).text == audit::defaultGuide ("funk").text);

    // runAudit writes the per-style kick guide into audit.csv.
    const auto dir = tempDir ("per_style_guide");
    auto o = optionsFor (dir);
    o.styles = { "breakbeat", "metal" };
    CHECK (runQuiet (o) == 0);
    const auto bbCsv = dir.getChildFile ("breakbeat").getChildFile ("audit.csv").loadFileAsString();
    const auto metalCsv = dir.getChildFile ("metal").getChildFile ("audit.csv").loadFileAsString();
    CHECK (bbCsv.contains ("\"kick=X.....x..x......\""));
    CHECK (metalCsv.contains ("\"kick=X.xx..X.X.xx..x.\""));
    dir.deleteRecursively();
}
