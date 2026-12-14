#include "check.h"

#include "MidiExport.h"

#include <algorithm>

// Writing and reading back the exported MIDI file. Real files in a temporary folder.

using namespace trado;

namespace
{
juce::File tempDir()
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_midiexport_test");
    dir.deleteRecursively();
    dir.createDirectory();
    return dir;
}

struct ReadBack
{
    bool ok = false;
    int format = -1, ticks = 0, tracks = 0;
    int tempoMicros = 0, numerator = 0, denominator = 0;
    bool endOfTrack = false, balanced = true;
    struct N { int tick, note, velocity, channel; bool on; };
    std::vector<N> notes;
};

ReadBack readBack (const juce::File& f)
{
    ReadBack r;
    juce::FileInputStream in (f);
    juce::MidiFile mf;

    if (! in.openedOk() || ! mf.readFrom (in))
        return r;

    r.ok = true;
    r.ticks = mf.getTimeFormat();
    r.tracks = mf.getNumTracks();

    if (r.tracks > 0)
        if (auto* t = mf.getTrack (0))
        {
            int open = 0;

            for (int i = 0; i < t->getNumEvents(); ++i)
            {
                const auto& m = t->getEventPointer (i)->message;

                if (m.isTempoMetaEvent())
                    r.tempoMicros = static_cast<int> (m.getTempoSecondsPerQuarterNote() * 1.0e6 + 0.5);
                else if (m.isTimeSignatureMetaEvent())
                    m.getTimeSignatureInfo (r.numerator, r.denominator);
                else if (m.isEndOfTrackMetaEvent())
                    r.endOfTrack = true;
                else if (m.isNoteOnOrOff())
                {
                    r.notes.push_back ({ static_cast<int> (m.getTimeStamp()), m.getNoteNumber(), m.getVelocity(), m.getChannel(), m.isNoteOn() });
                    open += m.isNoteOn() ? 1 : -1;
                    r.balanced = r.balanced && open >= 0;
                }
            }

            r.balanced = r.balanced && open == 0;
        }

    return r;
}
} // namespace

TEST (midiexport_file_reads_back_with_the_same_notes_velocities_and_ticks)
{
    Pattern p;

    for (int s : { 0, 4, 8, 12 })
        p.set (0, s, true);

    p.set (1, 2, true);
    p.setVelocity (1, 2, 77);
    p.set (4, 14, true);
    p.setVelocity (4, 14, 1);
    p.setMidiChannel (10);

    offline::Options o;
    o.laps = 2;
    o.bpm = 100.0;
    const auto result = offline::render (p, o);
    CHECK (result.notes.size() == 12);

    midiexport::FileOptions fo;
    fo.channel = p.getMidiChannel();
    fo.bpm = o.bpm;
    const auto dir = tempDir();
    const auto file = dir.getChildFile ("pattern.mid");
    CHECK (midiexport::write (result, fo, file));
    CHECK (file.existsAsFile() && file.getSize() > 30);

    const auto r = readBack (file);
    CHECK (r.ok && r.tracks == 1 && r.ticks == 960);
    CHECK (r.tempoMicros == 600000);
    CHECK (r.numerator == 4 && r.denominator == 4);
    CHECK (r.endOfTrack && r.balanced);

    int ons = 0, offs = 0;

    for (const auto& n : r.notes)
    {
        CHECK (n.channel == 10);
        (n.on ? ons : offs)++;
    }

    CHECK (ons == 12 && offs == 12);

    // Every note of the render is in the file at its tick, with its velocity.
    for (const auto& n : result.notes)
    {
        const bool found = std::any_of (r.notes.begin(), r.notes.end(), [&] (const ReadBack::N& x)
                                        { return x.on && x.tick == n.tickOn && x.note == n.note && x.velocity == n.velocity; });
        const bool closed = std::any_of (r.notes.begin(), r.notes.end(), [&] (const ReadBack::N& x)
                                         { return ! x.on && x.tick == n.tickOff && x.note == n.note; });
        CHECK (found && closed);
    }

    CHECK (std::any_of (r.notes.begin(), r.notes.end(), [] (const ReadBack::N& x) { return x.on && x.velocity == 77 && x.tick == 480; }));
    CHECK (std::any_of (r.notes.begin(), r.notes.end(), [] (const ReadBack::N& x) { return x.on && x.velocity == 1 && x.tick == 3360; }));
    CHECK (std::any_of (r.notes.begin(), r.notes.end(), [] (const ReadBack::N& x) { return x.on && x.velocity == 77 && x.tick == 3840 + 480; })); // second lap

    dir.deleteRecursively();
}

TEST (midiexport_empty_pattern_gives_a_valid_file_and_overwriting_replaces_it)
{
    Pattern p;
    const auto dir = tempDir();
    const auto file = dir.getChildFile ("empty.mid");

    offline::Options o;
    const auto empty = offline::render (p, o);
    CHECK (empty.notes.empty());
    CHECK (midiexport::write (empty, {}, file));
    auto r = readBack (file);
    CHECK (r.ok && r.notes.empty() && r.endOfTrack && r.tempoMicros == 500000);

    p.set (0, 0, true);
    CHECK (midiexport::write (offline::render (p, o), {}, file)); // same name: replaced
    r = readBack (file);
    CHECK (r.ok && r.notes.size() == 2);

    CHECK (! midiexport::write (empty, {}, dir)); // a folder is not a file
    CHECK (dir.getNumberOfChildFiles (juce::File::findFiles) == 1); // no temporary file left behind
    dir.deleteRecursively();
}

TEST (midiexport_clamps_odd_options)
{
    Pattern p;
    p.set (0, 0, true);
    offline::Options o;
    const auto result = offline::render (p, o);

    midiexport::FileOptions fo;
    fo.channel = 99;
    fo.bpm = -1.0;
    fo.beatsPerBar = 3.5;
    const auto dir = tempDir();
    const auto file = dir.getChildFile ("odd.mid");
    CHECK (midiexport::write (result, fo, file));
    const auto r = readBack (file);
    CHECK (r.ok && r.numerator == 4 && r.notes.size() == 2 && r.notes[0].channel == 16);
    dir.deleteRecursively();
}

// --- All the parts at once  ----------------------------------------------------------------------------------

TEST (midiexport_part_file_names_are_numbered_named_and_legal)
{
    CHECK (midiexport::partFileStem ("", 1, "Verse", 4) == "Trado - 02 Verse (4b)");
    CHECK (midiexport::partFileStem ("Funk Groove", 1, "Chorus", 8) == "Funk Groove - 02 Chorus (8b)");
    CHECK (midiexport::partFileStem ("", 2, "", 1) == "Trado - 03 (1b)");
    CHECK (midiexport::partFileStem ("  My Song  ", 0, "  Intro  ", 2) == "My Song - 01 Intro (2b)");
    CHECK (midiexport::partFileStem ("A/B", 11, "C:D", 8).indexOfAnyOf ("/:") < 0);
    CHECK (midiexport::songFileStem ("", 16) == "Trado - Drums (16b)");
    CHECK (midiexport::songFileStem ("Funk Groove", 32) == "Funk Groove - Drums (32b)");
}

TEST (midiexport_all_parts_writes_one_file_per_part_with_its_own_notes_and_leaves_the_live_pattern_alone)
{
    Pattern p;
    p.setNumParts (3);
    p.setInputBase (0);
    p.setSelectedPattern (0);
    p.set (0, 0, true); // part 1: one kick
    p.setPatternName (0, "Intro");
    p.setSelectedPattern (1);
    p.set (0, 0, true);
    p.set (0, 8, true);
    p.set (1, 4, true); // part 2: kick x2 and a snare
    p.setPatternName (1, "Verse");
    // part 3 stays empty and unnamed
    p.setSelectedPattern (2);

    const auto dir = tempDir().getChildFile ("song");
    CHECK (midiexport::writeAllParts (p, 2, 120.0, dir) == 3);
    CHECK (p.getSelectedPattern() == 2); // the live pattern's selection did not move

    const auto intro = readBack (dir.getChildFile ("Trado - 01 Intro (2b).mid"));
    const auto verse = readBack (dir.getChildFile ("Trado - 02 Verse (2b).mid"));
    const auto third = readBack (dir.getChildFile ("Trado - 03 (2b).mid"));
    CHECK (intro.ok && verse.ok && third.ok);

    auto noteOns = [] (const ReadBack& r) { return std::count_if (r.notes.begin(), r.notes.end(), [] (const ReadBack::N& n) { return n.on; }); };
    CHECK (noteOns (intro) == 2);  // one kick per bar x 2 bars
    CHECK (noteOns (verse) == 6);  // three hits per bar x 2 bars
    CHECK (noteOns (third) == 0);

    CHECK (juce::File (dir).findChildFiles (juce::File::findFiles, false, "*.mid").size() == 3);
    dir.getParentDirectory().deleteRecursively();
}

TEST (midiexport_include_muted_tracks_is_off_by_default_and_reaches_the_part_files_and_the_song)
{
    Pattern p;
    p.setNumParts (2);
    p.setSelectedPattern (0);
    p.set (0, 0, true);
    p.set (1, 4, true); // muted
    p.setSelectedPattern (1);
    p.set (0, 0, true);
    p.set (1, 4, true);
    p.setMute (1, true);
    p.setSelectedPattern (0);

    auto noteOns = [] (const ReadBack& r) { return std::count_if (r.notes.begin(), r.notes.end(), [] (const ReadBack::N& n) { return n.on; }); };

    const auto dir = tempDir();
    CHECK (midiexport::writeAllParts (p, 0, 120.0, dir.getChildFile ("off")) == 2);
    CHECK (midiexport::writeAllParts (p, 0, 120.0, dir.getChildFile ("on"), true) == 2);
    CHECK (noteOns (readBack (dir.getChildFile ("off").getChildFile ("Trado - 01 (1b).mid"))) == 1);
    CHECK (noteOns (readBack (dir.getChildFile ("on").getChildFile ("Trado - 01 (1b).mid"))) == 2);
    CHECK (noteOns (readBack (dir.getChildFile ("on").getChildFile ("Trado - 02 (1b).mid"))) == 2);

    CHECK (midiexport::writeSong (p, 0, 120.0, dir.getChildFile ("off.mid")));
    CHECK (midiexport::writeSong (p, 0, 120.0, dir.getChildFile ("on.mid"), true));
    CHECK (noteOns (readBack (dir.getChildFile ("off.mid"))) == 2); // one audible kick per part
    CHECK (noteOns (readBack (dir.getChildFile ("on.mid"))) == 4);
    CHECK (p.getMute (1) && p.getSelectedPattern() == 0);

    // The single-part path: render + write, as the editor does it.
    offline::Options o;
    midiexport::FileOptions f;
    midiexport::setChannels (f, p);
    CHECK (midiexport::write (offline::render (p, o), f, dir.getChildFile ("one-off.mid")));
    o.includeMuted = true;
    CHECK (midiexport::write (offline::render (p, o), f, dir.getChildFile ("one-on.mid")));
    CHECK (noteOns (readBack (dir.getChildFile ("one-off.mid"))) == 1);
    CHECK (noteOns (readBack (dir.getChildFile ("one-on.mid"))) == 2);

    dir.deleteRecursively();
}

TEST (midiexport_song_renders_all_parts_in_sequence_with_markers_and_paired_notes)
{
    Pattern p;
    p.setNumParts (3);
    p.setMidiChannel (10);

    // Part 0 ("Intro"): 16 steps @ 1/16, explicit 2 bars (7680 ticks @ 960 ppqn), kick on step 0.
    p.setSelectedPattern (0);
    p.setNumSteps (16);
    p.setPartBarsAt (0, 2);
    p.setPatternName (0, "Intro");
    p.set (0, 0, true);

    // Part 1 ("Verse"): 32 steps @ 1/16, auto natural length = 2 bars (7680 ticks), snare on step 4 and 20.
    p.setSelectedPattern (1);
    p.setNumSteps (32);
    p.setPatternName (1, "Verse");
    p.set (1, 4, true);
    p.set (1, 20, true);

    // Part 2 ("Chorus"): 16 steps @ 1/16, explicit 3 bars (11520 ticks), kick on 0 and 8, hat on 12.
    p.setSelectedPattern (2);
    p.setNumSteps (16);
    p.setPartBarsAt (2, 3);
    p.setPatternName (2, "Chorus");
    p.set (0, 0, true);
    p.set (0, 8, true);
    p.set (2, 12, true);

    p.setSelectedPattern (1); // live selection must stay untouched

    CHECK (midiexport::totalSongBars (p, 0, 4.0) == 7); // 2 + 2 + 3

    const auto dir = tempDir();
    const auto file = dir.getChildFile ("full-song.mid");
    CHECK (midiexport::writeSong (p, 0, 120.0, file, false, 4.0, "My Song")); // 2 + 2 + 3 = 7 bars (26880 ticks)
    CHECK (p.getSelectedPattern() == 1);

    juce::FileInputStream in (file);
    juce::MidiFile mf;
    CHECK (in.openedOk() && mf.readFrom (in) && mf.getNumTracks() == 1 && mf.getTimeFormat() == 960);

    const auto* track = mf.getTrack (0);
    CHECK (track != nullptr);
    int open = 0, ons = 0, offs = 0;
    double endTick = 0.0;
    std::vector<std::pair<std::string, int>> markers;
    int introOns = 0, verseOns = 0, chorusOns = 0;

    for (int i = 0; i < track->getNumEvents(); ++i)
    {
        const auto& m = track->getEventPointer (i)->message;
        if (m.isMetaEvent() && m.getMetaEventType() == 6)
            markers.push_back ({ m.getTextFromTextMetaEvent().toStdString(), static_cast<int> (std::lround (m.getTimeStamp())) });
        else if (m.isEndOfTrackMetaEvent())
            endTick = m.getTimeStamp();
        else if (m.isNoteOn())
        {
            ++open;
            ++ons;
            CHECK (m.getChannel() == 10);
            const int t = static_cast<int> (std::lround (m.getTimeStamp()));
            if (t < 7680)
                ++introOns;
            else if (t < 7680 + 7680)
                ++verseOns;
            else
                ++chorusOns;
        }
        else if (m.isNoteOff())
        {
            --open;
            ++offs;
            CHECK (open >= 0);
        }
    }

    CHECK (open == 0 && ons == offs);
    CHECK (introOns == 2);   // 1 kick x 2 bars
    CHECK (verseOns == 2);   // 2 snares in 2 bars
    CHECK (chorusOns == 9);  // 3 hits x 3 bars
    CHECK (static_cast<int> (std::lround (endTick)) == 26880);
    CHECK (markers.size() == 3);
    if (markers.size() == 3)
    {
        CHECK (markers[0].first == "Intro"  && markers[0].second == 0);
        CHECK (markers[1].first == "Verse"  && markers[1].second == 7680);
        CHECK (markers[2].first == "Chorus" && markers[2].second == 15360);
    }

    // Time signature respected in offline render and song export (3/4 = 3 beats/bar = 2880 ticks/bar).
    const auto waltz = midiexport::buildSong (p, 2, 120.0, false, 3.0);
    const auto* wt = waltz.getTrack (0);
    CHECK (wt != nullptr);
    int num = 0, den = 0;
    double waltzEnd = 0.0;
    for (int i = 0; i < wt->getNumEvents(); ++i)
    {
        const auto& m = wt->getEventPointer (i)->message;
        if (m.isTimeSignatureMetaEvent())
            m.getTimeSignatureInfo (num, den);
        else if (m.isEndOfTrackMetaEvent())
            waltzEnd = m.getTimeStamp();
    }
    CHECK (num == 3 && den == 4 && static_cast<int> (std::lround (waltzEnd)) == 3 * 2 * 3 * 960);

    dir.deleteRecursively();
}
