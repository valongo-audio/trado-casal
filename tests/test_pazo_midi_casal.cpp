// pazo-midi for Casal: the built binary against the factory songs, the editor's export and the processor itself.
#include "check.h"

#include "CasalExport.h"
#include "CasalProcessor.h"
#include "CasalSong.h"
#include "CasalState.h"
#include "HostSim.h"
#include "pazo_link.h"
#include "pazo_midi_run.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <tuple>
#include <vector>

namespace
{
using namespace pazorun;
constexpr double kBar = 4 * 960.0;

juce::Array<juce::File> casalSongs()
{
    auto songs = juce::File (PAZO_CASAL_SONGS_DIR).findChildFiles (juce::File::findFiles, true, "*.json");
    songs.sort();
    return songs;
}

using Notes = std::vector<std::tuple<double, int, int>>; // tick at 960 ppq, note, velocity

Notes notesBefore (const juce::MidiMessageSequence& track, double end, double tickScale)
{
    Notes notes;
    for (const auto* e : track)
        if (e->message.isNoteOn() && e->message.getTimeStamp() * tickScale < end)
            notes.emplace_back (e->message.getTimeStamp() * tickScale, e->message.getNoteNumber(), (int) e->message.getVelocity());
    std::sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b)
    {
        return std::make_pair (std::get<1> (a), std::get<0> (a)) < std::make_pair (std::get<1> (b), std::get<0> (b));
    });
    return notes;
}

// The export is at 480 ppq and rounds on its own: two ticks of 960 apart is the same place.
bool sameNotes (const Notes& a, const Notes& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::get<1> (a[i]) != std::get<1> (b[i]) || std::get<2> (a[i]) != std::get<2> (b[i]) || std::abs (std::get<0> (a[i]) - std::get<0> (b[i])) > 2.0)
            return false;
    return true;
}

// Compare all channel messages in a common tick resolution, including the note-offs, CC and pitch bend.
using ChannelEvents = std::vector<std::tuple<int, int, int, double>>;

ChannelEvents channelEvents (const juce::MidiMessageSequence& track, double tickScale)
{
    ChannelEvents events;
    for (const auto* e : track)
    {
        const auto& m = e->message;
        if (! (m.isNoteOnOrOff() || m.isController() || m.isPitchWheel()))
            continue;
        const auto* data = m.getRawData();
        const int status = m.isNoteOff() ? 0x80 | (m.getChannel() - 1) : data[0];
        events.emplace_back (status, data[1], m.isNoteOff() ? 0 : data[2], m.getTimeStamp() * tickScale);
    }
    std::sort (events.begin(), events.end());
    return events;
}

bool sameChannelEvents (const juce::MidiMessageSequence& a, const juce::MidiMessageSequence& b)
{
    const auto live = channelEvents (a, 1.0), exported = channelEvents (b, 2.0);
    if (live.size() != exported.size())
        return false;
    for (size_t i = 0; i < live.size(); ++i)
        if (std::get<0> (live[i]) != std::get<0> (exported[i]) || std::get<1> (live[i]) != std::get<1> (exported[i])
            || std::get<2> (live[i]) != std::get<2> (exported[i]) || std::abs (std::get<3> (live[i]) - std::get<3> (exported[i])) > 2.0)
            return false;
    return true;
}

void checkSongExports (const casal::BankSnapshot& bank, const juce::MidiMessageSequence& live, int beatsPerBar, double bpm)
{
    casal::PatternBank patterns;
    patterns.load (bank);
    patterns.setActive (1); // export the whole song from part 1, regardless of the current selection
    const auto single = casal::exportSongMidi (patterns, casal::factoryShapes(), 0, beatsPerBar, bpm);
    CHECK (sameChannelEvents (live, *single.getTrack (0)));
    CHECK (patterns.getActive() == 1);

    casal::LoadedSong song;
    song.partNames = bank.names;
    song.partBars = bank.bars;
    song.library = casal::factoryLibrary();
    song.tracks.push_back ({ "First", true, true, bank });
    song.tracks.push_back ({ "Second", true, true, bank });

    const auto multi = casal::exportMultiTrackSongMidi (song, 0, beatsPerBar, bpm);
    CHECK (multi.getNumTracks() == 3);
    for (int track = 0; track < 2; ++track)
    {
        const auto oneTrack = casal::exportSongTrackMidi (song, track, 0, beatsPerBar, bpm);
        CHECK (sameChannelEvents (live, *oneTrack.getTrack (0)));
        CHECK (sameChannelEvents (live, *multi.getTrack (1 + track)));
    }
}

// Two parts of one bar: the second starts at step 16, not a multiple of the 12 steps of Pitch B.
casal::BankSnapshot twoBarSong()
{
    casal::PatternBank bank;
    for (int part = 0; part < 2; ++part)
    {
        bank.slot (part).load (casal::Pattern::defaultSnapshot());
        bank.slot (part).setLaneOn (casal::Cc1, true);
        bank.slot (part).setCcNumber (casal::Cc1, 74);
        for (int i = 0; i < 16; ++i)
            bank.slot (part).setStep (casal::Cc1, i, 8 * i);
        bank.setPartBars (part, 1);
        bank.setPartName (part, part == 0 ? "A" : "B");
    }
    bank.setSongMode (true);
    return bank.snapshot();
}
} // namespace

TEST (pazo_midi_casal_part_1_of_every_factory_track_is_the_editor_export)
{
    TempDir tmp;
    const auto songs = casalSongs();
    CHECK (songs.size() >= 42);
    int tracks = 0;

    for (const auto& file : songs)
    {
        const auto song = casal::readSongFile (file.loadFileAsString());
        CHECK (song.has_value());
        if (! song)
            continue;

        for (int t = 0; t < (int) song->tracks.size(); ++t, ++tracks)
        {
            const auto out = tmp ("c.mid");
            const auto r = run ({ "render", "--plugin", "casal", "--song", file.getFullPathName(), "--track", juce::String (t + 1),
                                  "--out", out.getFullPathName() });
            const auto smf = readSmf (out);
            const bool read = r.exit == 0 && smf.ok && smf.format == 0 && smf.ticksPerQuarter == 960 && smf.paired();
            CHECK (read);
            if (! read)
                continue;

            const auto exported = casal::exportSongTrackMidi (*song, t);
            const auto markers = smf.markers();
            const double partEnd = (int) r.json["parts"][0]["bars"] * kBar;
            // What a groove pulls ahead of the bar line belongs to part 2, which the two render differently.
            const bool same = sameNotes (notesBefore (smf.track, partEnd - 120.0, 1.0), notesBefore (*exported.getTrack (0), partEnd - 120.0, 2.0));
            CHECK (same);
            CHECK (! markers.empty() && markers[0].first <= 0.0);
            CHECK ((int) markers.size() == r.json["parts"].size());
            if (! same || (int) markers.size() != r.json["parts"].size())
                std::printf ("    song: %s track %d\n", file.getFileName().toRawUTF8(), t + 1);
        }
    }
    CHECK (tracks > 100);
}

TEST (pazo_midi_casal_slide_comes_out_as_pitch_bend)
{
    TempDir tmp;
    const auto file = juce::File (PAZO_CASAL_SONGS_DIR).getChildFile ("electronic/acid-rain.json");
    const auto song = casal::readSongFile (file.loadFileAsString());
    CHECK (song.has_value());
    int bends = 0;

    for (int t = 0; song && t < (int) song->tracks.size(); ++t)
    {
        const auto out = tmp ("acid.mid");
        const auto name = juce::String::fromUTF8 (song->tracks[(size_t) t].name.c_str());
        CHECK (run ({ "render", "--plugin", "casal", "--song", file.getFullPathName(), "--track", name, "--out", out.getFullPathName() }).exit == 0);
        for (const auto* e : readSmf (out).track)
            bends += e->message.isPitchWheel() ? 1 : 0;
    }
    CHECK (bends > 0);

    CHECK (run ({ "render", "--plugin", "casal", "--song", file.getFullPathName(), "--track", "Nobody", "--out", tmp ("n.mid").getFullPathName() }).exit == 1);
}

// The phase of Song mode: the lanes go on with the global step, so part 2 is not the pattern played from its step 0.
TEST (pazo_midi_casal_keeps_the_phase_of_song_mode_as_the_processor_plays_it)
{
    TempDir tmp;
    const auto state = tmp ("two.xml"), out = tmp ("two.mid"), events = tmp ("two.json");
    const auto bank = twoBarSong();
    state.replaceWithText (casal::writeState (bank)->toString());

    const auto r = run ({ "render", "--state", state.getFullPathName(), "--out", out.getFullPathName(), "--events-json", events.getFullPathName() });
    CHECK (r.exit == 0 && (int) r.json["bars"] == 2);
    const auto smf = readSmf (out);
    const auto markers = smf.markers();
    CHECK (markers.size() == 2 && markers[1].second == "B" && std::abs (markers[1].first - kBar) <= 1.0);
    int ccs = 0;
    for (const auto* e : smf.track)
        ccs += e->message.isController() && e->message.getControllerNumber() == 74 ? 1 : 0;
    CHECK (ccs > 8);

    // The processor itself, in a host of its own with another block size.
    auto sim = std::make_unique<hostsim::HostSimulator<CasalProcessor>> (48000.0);
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*casal::writeState (bank), block);
    sim->processor.setStateInformation (block.getData(), (int) block.getSize());
    sim->processor.followSongMode();
    sim->playHead.playing = true;

    juce::MidiMessageSequence live;
    for (int done = 0; done < 192000; done += 256) // two bars at 120 bpm
    {
        sim->playHead.ppq = done / 24000.0;
        sim->runBlock (256, [&live] (std::int64_t sample, const std::uint8_t* data, int size)
        {
            live.addEvent (juce::MidiMessage (data, size, 0.0), std::round ((double) sample / 25.0));
        });
    }
    CHECK (sameNotes (notesBefore (smf.track, 2 * kBar, 1.0), notesBefore (live, 2 * kBar, 1.0)));

    // All three public whole-song exports must keep the same phase into part 2.
    CHECK (smf.paired());
    checkSongExports (bank, smf.track, 4, 120.0);
}

TEST (pazo_midi_casal_song_export_keeps_held_notes_and_controllers_across_parts)
{
    TempDir tmp;
    const auto state = tmp ("legato.xml"), out = tmp ("legato.mid");
    auto bank = twoBarSong();
    bank.bars[1] = 2;
    for (int part = 0; part < 2; ++part)
    {
        auto& p = bank.patterns[(size_t) part];
        p.length[casal::Gate] = 1;
        p.steps[casal::Gate][0] = 1;
        p.length[casal::PitchA] = 5;
        p.length[casal::ProbAB] = 1;
        p.steps[casal::ProbAB][0] = 0;
        const int degrees[] = { 0, 2, 4, 2, 2 };
        for (int i = 0; i < 5; ++i)
            p.steps[casal::PitchA][(size_t) i] = (uint8_t) degrees[i];
        p.laneOn[casal::Hold] = true;
        p.length[casal::Hold] = 1;
        p.steps[casal::Hold][0] = 1;
        p.laneOn[casal::Slide] = true;
        p.length[casal::Slide] = 5;
        p.steps[casal::Slide][1] = 1;
        p.length[casal::Cc1] = 1;
        p.steps[casal::Cc1][0] = 64; // the controller remains the same across the part boundary
    }
    bank.patterns[1].rate = casal::Rate8T;
    CHECK (state.replaceWithText (casal::writeState (bank)->toString()));

    // Non-integral sample boundary, unequal part bars, and a different rate in the second part.
    const auto r = run ({ "render", "--state", state.getFullPathName(), "--out", out.getFullPathName(),
                          "--bpm", "123.45", "--time-sig", "3/4" });
    CHECK (r.exit == 0 && (int) r.json["bars"] == 3);
    const auto smf = readSmf (out);
    CHECK (smf.ok && smf.paired());
    const auto markers = smf.markers();
    CHECK (markers.size() == 2 && markers[1].second == "B" && std::abs (markers[1].first - 3 * 960.0) <= 1.0);
    int ccs = 0, bends = 0;
    for (const auto* e : smf.track)
    {
        ccs += e->message.isController() && e->message.getControllerNumber() == 74 ? 1 : 0;
        bends += e->message.isPitchWheel() ? 1 : 0;
    }
    CHECK (ccs == 1 && bends > 0);
    checkSongExports (bank, smf.track, 3, 123.45);
}

TEST (pazo_midi_casal_never_joins_the_link_bus)
{
    char segment[linkbus::kMaxSegmentName + 1];
    CHECK (linkbus::defaultSegmentName (segment));
    linkbus::Bus bus;
    CHECK (bus.open (segment, linkbus::nowMs()) != linkbus::OpenState::unavailable);
    const auto before = pazolink::liveInstances (bus).size();

    TempDir tmp;
    CHECK (run ({ "render", "--plugin", "casal", "--song", casalSongs()[0].getFullPathName(), "--out", tmp ("p.mid").getFullPathName() }).exit == 0);
    CHECK (pazolink::liveInstances (bus).size() <= before);
}

TEST (pazo_midi_info_style_checks_a_casal_style_with_the_native_user_data_check)
{
    TempDir tmp;
    const juce::String good = R"({"id":"pazo-pulse","name":"Pazo pulse","lanes":{"gate":{"length":2,"steps":[1,0]}}})";

    // .style and .json alike, with --plugin or from the file (a Casal style has `lanes`).
    for (const char* name : { "pazo-pulse.style", "pazo-pulse.json" })
    {
        const auto file = tmp (name);
        file.replaceWithText (good);
        for (const auto& extra : { juce::StringArray { "--plugin", "casal" }, juce::StringArray {} })
        {
            juce::StringArray args { "info", "--style", file.getFullPathName() };
            args.addArray (extra);
            const auto r = run (args);
            CHECK (r.exit == 0 && r.json["status"].toString() == "ok" && r.json["plugin"].toString() == "casal");
            CHECK (r.json["id"].toString() == "pazo-pulse" && r.json["name"].toString() == "Pazo pulse" && r.json["warnings"].isArray());
        }
    }

    // The same refusals as Casal's user data folder gives: a figure that does not exist, an unknown quality of a lane, no id, no object, not JSON.
    const std::vector<std::pair<const char*, juce::String>> rejected {
        { "figures.style", R"({"id":"bad","name":"X","figures":["no-such-figure"]})" },
        { "figures.json",  R"({"id":"bad","name":"X","figures":["no-such-figure"]})" },
        { "noid.style",    R"({"name":"No id","lanes":{"gate":{"length":2,"steps":[1,0]}}})" },
        { "array.style",   R"([{"id":"x"}])" },
        { "garbage.style", "{ not json" },
    };
    for (const auto& [name, text] : rejected)
    {
        tmp (name).replaceWithText (text);
        const auto r = run ({ "info", "--style", tmp (name).getFullPathName(), "--plugin", "casal" });
        CHECK (r.exit == 1 && r.json["status"].toString() == "error" && r.json["code"].toString() == "invalid_input" && r.json["message"].toString().isNotEmpty());
        if (r.exit != 1)
            std::printf ("    %s\n", name);
    }
    const auto figures = run ({ "info", "--style", tmp ("figures.style").getFullPathName(), "--plugin", "casal" });
    CHECK (figures.json["message"].toString().contains ("figures"));

    // A file the plugin cannot even attribute needs --plugin; a Trado style is not a Casal one.
    tmp ("plain.style").replaceWithText (R"({"id":"plain","name":"Plain"})");
    CHECK (run ({ "info", "--style", tmp ("plain.style").getFullPathName() }).exit == 1);
    const auto trado = run ({ "info", "--style", tmp ("pazo-pulse.style").getFullPathName(), "--plugin", "trado" });
    CHECK (trado.exit == 1 && trado.json["code"].toString() == "invalid_input");
}
