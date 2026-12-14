// pazo-midi for Trado: the built binary against the factory songs, the offline renderer and its exit codes.
#include "check.h"

#include "DrummerBatch.h"
#include "OfflineRender.h"
#include "PatternState.h"
#include "SongFileImport.h"
#include "SongMode.h"
#include "pazo_link.h"
#include "pazo_midi_run.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>
#include <vector>

namespace
{
using namespace pazorun;
constexpr double kBar = 4 * 960.0;

juce::Array<juce::File> factorySongs()
{
    auto songs = juce::File (PAZO_SONGS_DIR).findChildFiles (juce::File::findFiles, true, "*.json");
    songs.sort();
    return songs;
}

juce::String stateXml (const trado::Pattern& pattern)
{
    juce::MemoryBlock block;
    trado::state::write (pattern, trado::drummer::DrummerState(), block);
    return block.toString();
}

// Two named parts of one and two bars, one CC lane, Song mode.
void writeTwoPartState (const juce::File& file)
{
    auto pattern = std::make_unique<trado::Pattern>();
    pattern->setNumParts (2);
    for (int part = 0; part < 2; ++part)
    {
        pattern->setSelectedPattern (part);
        pattern->setNumStepsAt (part, 16);
        pattern->set (part, 0, true);
        pattern->setCcValueAt (part, 0, 4, 90);
    }
    pattern->setPatternName (0, "Verse");
    pattern->setPartBarsAt (1, 2);
    pattern->setCcEnabled (0, true);
    pattern->setCcNumber (0, 74);
    pattern->setSongMode (true);
    pattern->setSelectedPattern (1); // a pass of the song still starts at part 1
    file.replaceWithText (stateXml (*pattern));
}
} // namespace

TEST (pazo_midi_version_says_the_contract)
{
    const auto r = run ({ "--version" });
    CHECK (r.exit == 0);
    CHECK (r.json["name"].toString() == "pazo-midi");
    CHECK ((int) r.json["contract"] == 1);
    CHECK (r.json["version"].toString().isNotEmpty());
}

TEST (pazo_midi_factory_songs_play_part_1_as_the_offline_renderer_and_mark_every_part)
{
    TempDir tmp;
    const auto songs = factorySongs();
    CHECK (songs.size() >= 30);

    for (const auto& song : songs)
    {
        const auto out = tmp ("song.mid");
        const auto r = run ({ "render", "--plugin", "trado", "--song", song.getFullPathName(), "--out", out.getFullPathName() });
        CHECK (r.exit == 0 && r.json["status"].toString() == "ok");
        const auto smf = readSmf (out);
        CHECK (smf.ok && smf.format == 0 && smf.ticksPerQuarter == 960 && smf.paired());

        const auto parsed = trado::songfile::importSong (song.loadFileAsString().toStdString());
        auto pattern = std::make_unique<trado::Pattern>();
        trado::drummer::DrummerState state;
        trado::undo::SectionStacks stacks;
        const auto plan = trado::drummer::batch::plan (parsed.value, trado::drummer::batch::rowsOf (*pattern));
        CHECK (plan.ok() && trado::drummer::batch::write (plan, *pattern, state, stacks));

        // One marker per part, in the bar where it comes in; the length is the sum of songBars.
        const auto markers = smf.markers();
        const auto* parts = r.json["parts"].getArray();
        const bool counted = parts != nullptr && parts->size() == pattern->getNumParts() && (int) markers.size() == pattern->getNumParts();
        CHECK (counted);
        double at = 0.0;
        for (int i = 0; counted && i < pattern->getNumParts(); ++i)
        {
            CHECK (std::abs (markers[(size_t) i].first - at) <= 1.0);
            CHECK (markers[(size_t) i].second == (*parts)[i]["name"].toString());
            at += trado::songmode::songBars (*pattern, i) * kBar;
        }
        CHECK (std::abs (smf.track.getEndTime() - at) <= 1.0);
        CHECK ((int) r.json["bars"] == juce::roundToInt (at / kBar));

        // Part 1 has the notes of the offline render of that part (a tick of rounding apart: the processor emits on samples).
        pattern->setSelectedPattern (0);
        trado::offline::Options options;
        options.bars = trado::songmode::songBars (*pattern, 0);
        const auto offline = trado::offline::render (*pattern, options);
        const double end = options.bars * kBar - 120.0; // what comes early for part 2 is not part 1's

        std::vector<std::tuple<int, int, double>> expected, got;
        for (const auto& n : offline.notes)
            if (n.tickOn < end)
                expected.emplace_back (n.note, n.velocity, (double) n.tickOn);
        for (const auto& m : smf.noteOns())
            if (m.getTimeStamp() < end)
                got.emplace_back (m.getNoteNumber(), (int) m.getVelocity(), m.getTimeStamp());
        std::sort (expected.begin(), expected.end());
        std::sort (got.begin(), got.end());

        bool same = expected.size() == got.size();
        for (size_t i = 0; same && i < got.size(); ++i)
            same = std::get<0> (got[i]) == std::get<0> (expected[i]) && std::get<1> (got[i]) == std::get<1> (expected[i])
                && std::abs (std::get<2> (got[i]) - std::get<2> (expected[i])) <= 1.0;
        CHECK (same);
        if (! same || ! counted || ! smf.paired())
            std::printf ("    song: %s\n", song.getFileName().toRawUTF8());
    }
}

TEST (pazo_midi_state_with_cc_lanes_song_mode_loop_and_bars)
{
    TempDir tmp;
    const auto state = tmp ("two.xml"), out = tmp ("two.mid"), json = tmp ("events.json");
    writeTwoPartState (state);

    const auto r = run ({ "render", "--state", state.getFullPathName(), "--out", out.getFullPathName(), "--events-json", json.getFullPathName() });
    CHECK (r.exit == 0 && (int) r.json["bars"] == 3 && std::abs ((double) r.json["duration_s"] - 6.0) < 1.0e-9);

    const auto smf = readSmf (out);
    const auto markers = smf.markers();
    CHECK (markers.size() == 2 && markers[0].second == "Verse" && markers[1].second == "Part 2");
    CHECK (markers.size() == 2 && markers[0].first <= 0.0 && std::abs (markers[1].first - kBar) <= 1.0);

    int ccs = 0;
    for (const auto* e : smf.track)
        if (e->message.isController() && e->message.getControllerNumber() == 74 && e->message.getControllerValue() == 90)
            ++ccs;
    CHECK (ccs >= 2);
    CHECK (smf.paired() && ! smf.noteOns().empty());

    const auto raw = juce::JSON::parse (json.loadFileAsString());
    CHECK (raw.size() > 0 && raw[0].hasProperty ("sample") && raw[0]["bytes"].size() == 3);

    // --bars wins over the pass; info says the parts without writing anything.
    const auto four = run ({ "render", "--state", state.getFullPathName(), "--out", out.getFullPathName(), "--bars", "4" });
    CHECK ((int) four.json["bars"] == 4 && readSmf (out).markers().size() == 3);

    const auto info = run ({ "info", "--state", state.getFullPathName() });
    CHECK (info.exit == 0 && info.json["plugin"].toString() == "trado" && (int) info.json["total_bars"] == 3);
    CHECK (info.json["parts"].size() == 2 && info.json["channels"].size() > 0);

    // Loop: the active part, its natural length.
    auto loop = state.loadFileAsString();
    loop = loop.replace ("songMode=\"1\"", "songMode=\"0\"");
    state.replaceWithText (loop);
    const auto one = run ({ "render", "--state", state.getFullPathName(), "--out", out.getFullPathName() });
    CHECK ((int) one.json["bars"] == 1 && one.json["parts"].size() == 1 && (int) one.json["parts"][0]["index"] == 2);
}

TEST (pazo_midi_two_runs_give_the_same_bytes)
{
    TempDir tmp;
    const auto song = factorySongs()[0];
    juce::MemoryBlock a, b;
    for (auto* block : { &a, &b })
    {
        const auto out = tmp ("same.mid");
        CHECK (run ({ "render", "--plugin", "trado", "--song", song.getFullPathName(), "--out", out.getFullPathName() }).exit == 0);
        CHECK (out.loadFileAsData (*block));
    }
    CHECK (a.getSize() > 0 && a == b);
}

TEST (pazo_midi_exit_codes)
{
    TempDir tmp;
    const auto out = tmp ("x.mid").getFullPathName();
    const auto good = tmp ("good.xml"), garbage = tmp ("garbage.xml"), future = tmp ("future.xml"), song = tmp ("broken.tradosong");
    writeTwoPartState (good);
    garbage.replaceWithText ("not xml");
    future.replaceWithText ("<TRADO version=\"999\"/>");
    song.replaceWithText ("{\"format\": 1}");

    for (const auto& input : { garbage, future, tmp ("missing.xml") })
    {
        const auto r = run ({ "render", "--plugin", "trado", "--state", input.getFullPathName(), "--out", out });
        CHECK (r.exit == 1 && r.json["status"].toString() == "error" && r.json["code"].toString() == "invalid_input");
    }
    CHECK (run ({ "render", "--song", song.getFullPathName(), "--out", out }).exit == 1);

    const std::vector<juce::StringArray> usage {
        {}, { "play" }, { "render", "--state", good.getFullPathName() }, { "render", "--out", out },
        { "render", "--state", good.getFullPathName(), "--out", out, "--nope", "1" },
        { "render", "--state", good.getFullPathName(), "--out", out, "--bpm", "fast" },
        { "info", "--state", good.getFullPathName(), "--out", out },
    };
    for (const auto& args : usage)
    {
        const auto r = run (args);
        CHECK (r.exit == 2 && r.json["code"].toString() == "usage");
    }
    CHECK (! tmp ("x.mid").existsAsFile());

    const auto io = run ({ "render", "--state", good.getFullPathName(), "--out", tmp.dir.getFullPathName() });
    CHECK (io.exit == 3 && io.json["code"].toString() == "io");
}

TEST (pazo_midi_never_joins_the_link_bus)
{
    // The user's production bus, read only: pazo-midi has no option to point it at another one.
    char segment[linkbus::kMaxSegmentName + 1];
    CHECK (linkbus::defaultSegmentName (segment));
    linkbus::Bus bus;
    CHECK (bus.open (segment, linkbus::nowMs()) != linkbus::OpenState::unavailable);
    const auto before = pazolink::liveInstances (bus).size();

    TempDir tmp;
    const auto state = tmp ("two.xml");
    writeTwoPartState (state);
    CHECK (run ({ "render", "--state", state.getFullPathName(), "--out", tmp ("p.mid").getFullPathName() }).exit == 0);
    CHECK (pazolink::liveInstances (bus).size() <= before);
}
