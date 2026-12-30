#include "CasalOctaveControl.h"
#include "check.h"

#include "CasalExport.h"
#include "CasalImportMidi.h"
#include "CasalMusicData.h"
#include "CasalSongTemplates.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace
{
struct Counts { int on = 0, off = 0, cc = 0; double firstOn = -1, lastTime = 0; int firstNote = -1; };

Counts count (const juce::MidiFile& f)
{
    Counts c;
    const auto* seq = f.getTrack (0); // format 0: the part is the only track
    for (int i = 0; i < seq->getNumEvents(); ++i)
    {
        const auto& m = seq->getEventPointer (i)->message;
        if (m.isNoteOn()) { if (c.on++ == 0) { c.firstOn = m.getTimeStamp(); c.firstNote = m.getNoteNumber(); } }
        else if (m.isNoteOff()) ++c.off;
        else if (m.isController()) ++c.cc;
        c.lastTime = std::max (c.lastTime, m.getTimeStamp());
    }
    return c;
}
} // namespace

TEST (casal_export_renders_the_pattern_with_the_engine)
{
    casal::Pattern p; // the demo melody: 10 gate hits per 16-step bar
    const auto file = casal::exportMidi (p, casal::factoryShapes(), 2);
    CHECK (file.getNumTracks() == 1 && file.getTimeFormat() == casal::kExportPpqn);
    const auto c = count (file);
    CHECK (c.on == 20 && c.off == 20);                         // every noteOn is closed
    CHECK (c.firstOn == 0.0 && c.firstNote == 48);             // step 0, degree 0 of C = C3
    CHECK (c.lastTime == 2 * 4 * casal::kExportPpqn);          // two bars of four beats end exactly there

    // The one track carries the tempo and the time signature with the notes.
    const auto* conductor = file.getTrack (0);
    bool tempo = false, signature = false;
    for (int i = 0; i < conductor->getNumEvents(); ++i)
    {
        tempo = tempo || conductor->getEventPointer (i)->message.isTempoMetaEvent();
        signature = signature || conductor->getEventPointer (i)->message.isTimeSignatureMetaEvent();
    }
    CHECK (tempo && signature);

    // 2 bars at 90 bpm in 3/4: 6 beats, so the file ends at 6 * 480 ticks and the pattern has 24 steps of 1/16 at four per beat.
    const auto waltz = casal::exportMidi (p, casal::factoryShapes(), 2, 3, 90.0);
    CHECK (count (waltz).lastTime == 6 * casal::kExportPpqn && count (waltz).on == 15); // steps 0-23 of a 16-step gate: 10 + 5
}

TEST (casal_export_carries_chords_cc_and_closes_open_notes)
{
    auto s = casal::Pattern::emptySnapshot();
    s.steps[casal::Gate][0] = 1;
    s.voiceMode = casal::VoiceChord;
    s.laneOn[casal::Length] = true;
    s.steps[casal::Length][0] = 100; // the note lasts the whole step...
    s.laneOn[casal::Cc1] = true;
    s.ccNumber[0] = 1; // a lane starts Off and sends nothing
    s.length[casal::Cc1] = 4;
    s.steps[casal::Cc1][0] = 10; s.steps[casal::Cc1][1] = 90; // ...and two controller values change
    casal::Pattern p;
    p.load (s);
    const auto c = count (casal::exportMidi (p, casal::factoryShapes(), 1));
    CHECK (c.on >= 3 && c.on == c.off);   // a triad (or more) per hit, all closed
    CHECK (c.cc >= 2);

    // The last step of the last bar holds a note: it is closed at the end of the file, not left open.
    auto h = casal::Pattern::emptySnapshot();
    h.length[casal::Gate] = 16;
    h.steps[casal::Gate][15] = 1;
    casal::Pattern q;
    q.load (h);
    const auto d = count (casal::exportMidi (q, casal::factoryShapes(), 1));
    CHECK (d.on == 1 && d.off == 1);
}

TEST (casal_export_writes_a_file_that_reads_back)
{
    casal::Pattern p;
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal_export_test.mid");
    CHECK (casal::writeMidiFile (casal::exportMidi (p, casal::factoryShapes(), 1), dir));
    juce::MidiFile back;
    juce::FileInputStream in (dir);
    CHECK (in.openedOk() && back.readFrom (in) && back.getNumTracks() == 1 && back.getTimeFormat() == casal::kExportPpqn);
    CHECK (count (back).on == 10);
    dir.deleteFile();
}

namespace
{
struct TrackAudit
{
    int ons = 0, offs = 0;
    bool balanced = true;
    double endTick = 0.0;
    std::string name;
};

TrackAudit auditTrack (const juce::MidiMessageSequence* seq)
{
    TrackAudit a;
    if (seq == nullptr)
        return a;
    std::array<int, 128> open {};
    for (int i = 0; i < seq->getNumEvents(); ++i)
    {
        const auto& m = seq->getEventPointer (i)->message;
        if (m.isTrackNameEvent())
            a.name = m.getTextFromTextMetaEvent().toStdString();
        else if (m.isEndOfTrackMetaEvent())
            a.endTick = std::max (a.endTick, m.getTimeStamp());
        else if (m.isNoteOn())
        {
            ++a.ons;
            ++open[(size_t) m.getNoteNumber()];
        }
        else if (m.isNoteOff())
        {
            ++a.offs;
            --open[(size_t) m.getNoteNumber()];
            if (open[(size_t) m.getNoteNumber()] < 0)
                a.balanced = false;
        }
    }
    for (int n = 0; n < 128; ++n)
        if (open[(size_t) n] != 0)
            a.balanced = false;
    return a;
}
} // namespace

TEST (casal_export_song_renders_all_parts_in_sequence_with_markers_and_paired_notes)
{
    casal::PatternBank bank;
    auto makePart = [] (int degree)
    {
        auto s = casal::Pattern::emptySnapshot();
        s.root = 0; s.mode = 0; s.voiceMode = casal::VoiceMono;
        s.pitchMode = { casal::PitchScale, casal::PitchScale };
        s.length[casal::Gate] = 4; s.steps[casal::Gate][0] = 1; // quarter notes = 4 hits/bar
        s.length[casal::PitchA] = 1; s.steps[casal::PitchA][0] = (uint8_t) degree;
        s.chordLength = 1; s.stepsPerChord = 16;
        return s;
    };

    bank.slot (0).load (makePart (0)); bank.setPartName (0, "Intro");
    bank.slot (1).load (makePart (2)); bank.setPartName (1, "Verse");
    bank.slot (2).load (makePart (4)); bank.setPartName (2, "Chorus");

    // 2 bars per part -> 6 bars total = 6 * 4 * 480 = 11520 ticks, Format 0 (single track).
    const auto midi = casal::exportSongMidi (bank, casal::factoryShapes(), 2, 4, 120.0);
    CHECK (midi.getNumTracks() == 1 && midi.getTimeFormat() == casal::kExportPpqn);

    // Check part markers at 0, 3840, 7680 on track 0.
    std::vector<std::pair<std::string, int>> markers;
    const auto* track = midi.getTrack (0);
    for (int i = 0; i < track->getNumEvents(); ++i)
    {
        const auto& m = track->getEventPointer (i)->message;
        if (m.isMetaEvent() && m.getMetaEventType() == 6)
            markers.push_back ({ m.getTextFromTextMetaEvent().toStdString(), (int) std::lround (m.getTimeStamp()) });
    }
    CHECK (markers.size() == 3);
    if (markers.size() == 3)
    {
        CHECK (markers[0].first == "Intro"  && markers[0].second == 0);
        CHECK (markers[1].first == "Verse"  && markers[1].second == 3840);
        CHECK (markers[2].first == "Chorus" && markers[2].second == 7680);
    }

    const auto audit = auditTrack (midi.getTrack (0));
    CHECK (audit.balanced && audit.ons == 24 && audit.offs == 24); // 4 hits/bar * 2 bars * 3 parts
    CHECK ((int) std::lround (audit.endTick) == 11520);

    // Verify file round-trip (Format 0).
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal_song_export_test.mid");
    CHECK (casal::writeMidiFile (midi, file));
    juce::MidiFile back;
    juce::FileInputStream in (file);
    CHECK (in.openedOk() && back.readFrom (in) && back.getNumTracks() == 1);
    CHECK (auditTrack (back.getTrack (0)).balanced && auditTrack (back.getTrack (0)).ons == 24);
    file.deleteFile();
}

TEST (casal_export_multitrack_song_writes_one_track_per_song_track_aligned_across_parts)
{
    const auto& templates = casal::factorySongTemplates();
    CHECK (! templates.empty());

    // Find a multi-track factory song (>= 2 tracks, >= 4 parts).
    std::optional<casal::LoadedSong> loaded;
    for (const auto& t : templates)
    {
        if (auto s = casal::readSongFile (t.text); s && s->tracks.size() >= 2)
        {
            loaded = std::move (s);
            break;
        }
    }
    CHECK (loaded.has_value());
    if (! loaded)
        return;

    const int numSongTracks = (int) loaded->tracks.size();
    const auto midi = casal::exportMultiTrackSongMidi (*loaded, 2, 4, 120.0); // 2 bars/part
    CHECK (midi.getNumTracks() == 1 + numSongTracks);
    CHECK (midi.getTimeFormat() == casal::kExportPpqn);

    // Conductor has >= 4 part markers and matching end-of-track tick.
    int markerCount = 0;
    double conductorEnd = 0.0;
    const auto* conductor = midi.getTrack (0);
    for (int i = 0; i < conductor->getNumEvents(); ++i)
    {
        const auto& m = conductor->getEventPointer (i)->message;
        if (m.isMetaEvent() && m.getMetaEventType() == 6)
            ++markerCount;
        else if (m.isEndOfTrackMetaEvent())
            conductorEnd = std::max (conductorEnd, m.getTimeStamp());
    }
    CHECK (markerCount >= 4);
    CHECK ((int) std::lround (conductorEnd) == markerCount * 2 * 4 * casal::kExportPpqn);

    // Every song track gets its own named MIDI track, aligned to the exact same total duration, with balanced noteOn/noteOff.
    for (int t = 0; t < numSongTracks; ++t)
    {
        const auto a = auditTrack (midi.getTrack (1 + t));
        CHECK (a.name == loaded->tracks[(size_t) t].name);
        CHECK (a.balanced && a.ons > 0 && a.ons == a.offs);
        CHECK ((int) std::lround (a.endTick) == (int) std::lround (conductorEnd));
    }

    // Round-trip through disk.
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal_multitrack_export_test.mid");
    CHECK (casal::writeMidiFile (midi, file));
    juce::MidiFile back;
    juce::FileInputStream in (file);
    CHECK (in.openedOk() && back.readFrom (in) && back.getNumTracks() == 1 + numSongTracks);
    for (int t = 0; t < numSongTracks; ++t)
        CHECK (auditTrack (back.getTrack (1 + t)).balanced);
    file.deleteFile();
}

// ---- the export is what processBlock plays from ppq 0, bounded to [0, end) ----
namespace
{
struct PlayedNote
{
    long long on = 0, off = 0;
    int note = 0, velocity = 0, channel = 0;
    auto key() const { return std::tie (on, note, off, velocity, channel); }
    bool operator== (const PlayedNote& o) const { return key() == o.key(); }
    bool operator< (const PlayedNote& o) const { return key() < o.key(); }
};

// What processBlock emits live from ppq 0: Engine::process in blocks of 128 samples at 48 kHz (not the export's 512) with the Transport that
// processBlock builds from the bank (Transpose parameter, slide settings; the Track offset is a compensation of the setup that the file leaves
// out, C55). The stream goes on past `beats`, as it does live; kept are the notes that start before `beats`, their end cut at `beats`.
std::vector<PlayedNote> liveNotes (const casal::Pattern& p, const casal::ChordShapes& shapes, double beats, double bpm, const casal::PlaySettings& play)
{
    constexpr double sampleRate = 48000.0;
    constexpr int block = 128;
    const double beatsPerSample = bpm / 60.0 / sampleRate;
    const long long endTick = std::llround (beats * casal::kExportPpqn);
    const long long totalSamples = (long long) std::ceil ((beats + 2.0) / beatsPerSample);
    casal::Engine engine;
    std::array<casal::Event, casal::Engine::kMaxEvents> scratch {};
    std::map<int, PlayedNote> open;
    std::vector<PlayedNote> out;
    const auto close = [&] (PlayedNote n, long long tick)
    {
        n.off = std::min (tick, endTick);
        if (n.on < endTick)
            out.push_back (n);
    };
    for (long long done = 0; done < totalSamples; done += block)
    {
        casal::Transport t;
        t.playing = true;
        t.bpm = bpm;
        t.ppq = (double) done * beatsPerSample;
        t.transpose = play.transpose;
        t.bendRange = play.bendRange;
        t.slideMode = play.slideMode;
        t.portaTime = play.portaTime;
        const int count = engine.process (p, shapes, t, sampleRate, block, scratch.data());
        for (int i = 0; i < count; ++i)
        {
            const auto& e = scratch[(size_t) i];
            if (e.cc || e.bend)
                continue;
            const long long tick = std::llround ((double) (done + e.sample) * beatsPerSample * casal::kExportPpqn);
            if (e.on)
                open[e.note] = { tick, -1, e.note, e.velocity, e.channel };
            else if (const auto it = open.find (e.note); it != open.end())
            {
                close (it->second, tick);
                open.erase (it);
            }
        }
    }
    for (const auto& [note, n] : open)
        close (n, endTick);
    std::sort (out.begin(), out.end());
    return out;
}

// One track of the file after writeTo and juce::MidiFile::readFrom, every noteOn paired with its noteOff (`paired` false otherwise), with the
// times of [fromTick, toTick) made relative to fromTick. `endEvents` counts the noteOns, CC and pitch bends at or past `endTick`.
struct ReadBack
{
    std::vector<PlayedNote> notes;
    bool paired = true;
    int cc = 0, bends = 0, endEvents = 0, zeroLength = 0;
};

ReadBack readBack (const juce::MidiFile& f, int track, long long endTick, long long fromTick = 0, long long toTick = LLONG_MAX)
{
    ReadBack r;
    juce::MemoryOutputStream out;
    juce::MidiFile back;
    if (! f.writeTo (out))
        return { {}, false };
    juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
    if (! back.readFrom (in) || back.getNumTracks() <= track)
        return { {}, false };
    juce::MidiMessageSequence seq (*back.getTrack (track));
    seq.updateMatchedPairs();
    int ons = 0, offs = 0;
    for (int i = 0; i < seq.getNumEvents(); ++i)
    {
        const auto* ev = seq.getEventPointer (i);
        const auto& m = ev->message;
        const long long tick = std::llround (m.getTimeStamp());
        if (m.isNoteOff())
            ++offs;
        if (! (m.isNoteOn() || m.isController() || m.isPitchWheel()))
            continue;
        if (tick >= endTick)
            ++r.endEvents;
        if (m.isController())
            ++r.cc;
        else if (m.isPitchWheel())
            ++r.bends;
        else
        {
            ++ons;
            if (ev->noteOffObject == nullptr)
            {
                r.paired = false;
                continue;
            }
            const long long off = std::llround (ev->noteOffObject->message.getTimeStamp());
            r.zeroLength += off <= tick ? 1 : 0;
            if (tick >= fromTick && tick < toTick)
                r.notes.push_back ({ tick - fromTick, off - fromTick, m.getNoteNumber(), (int) m.getVelocity(), m.getChannel() });
        }
    }
    r.paired = r.paired && ons == offs;
    std::sort (r.notes.begin(), r.notes.end());
    return r;
}

constexpr double kTempos[] = { 110.0, 118.0, 130.0, 134.0, 140.0, 123.45 };

// A mono line that goes through the Octave and Transpose lanes, a Range of its own (folded), Hold, Slide, Ratchet, Velocity, swing and
// offsets (none negative on step 0), in D.
casal::Snapshot melodySnapshot()
{
    auto s = casal::Pattern::emptySnapshot();
    s.root = 2;
    s.swing = 58;
    s.voiceMode = casal::VoiceMono;
    s.pitchMode = { casal::PitchScale, casal::PitchScale };
    s.registerLow = 50; s.registerHigh = 67; // not the default register: the line folds into it
    s.length[casal::Gate] = 16;
    for (int k : { 0, 2, 3, 5, 6, 7, 9, 11, 12, 14 })
        s.steps[casal::Gate][(size_t) k] = 1;
    const auto lane = [&s] (int l, std::vector<int> v)
    {
        s.laneOn[(size_t) l] = true;
        s.length[(size_t) l] = (int) v.size();
        for (size_t i = 0; i < v.size(); ++i)
            s.steps[(size_t) l][i] = (uint8_t) v[i];
    };
    lane (casal::PitchA, { 0, 4, 2, 7, 9, 5, 11 });
    lane (casal::Octave, { 1, 2, 3 });
    lane (casal::Transpose, { 24, 26, 21, 24, 31 });
    lane (casal::Velocity, { 100, 80, 120, 64 });
    std::vector<int> hold (16, 0), slide (16, 0), ratchet (16, 1), offset (16, casal::kMaxOffsetMs);
    hold[2] = 1;
    slide[6] = 1;
    ratchet[9] = 2;
    offset[5] = casal::kMaxOffsetMs + 20;
    offset[11] = casal::kMaxOffsetMs - 15;
    lane (casal::Hold, hold);
    lane (casal::Slide, slide);
    lane (casal::Ratchet, ratchet);
    lane (casal::Offset, offset);
    return s;
}

// Chords with a strum, a voicing, a register of their own and the pitch lane as the inversion, over a four-chord lane.
casal::Snapshot chordSnapshot()
{
    auto s = casal::Pattern::emptySnapshot();
    s.root = 9;
    s.voiceMode = casal::VoiceChord;
    s.voiceLeading = false;
    s.voicing = 1;
    s.strum = 1;
    s.registerLow = 52; s.registerHigh = 76;
    s.length[casal::Gate] = 16;
    for (int k : { 0, 4, 8, 10, 12 })
        s.steps[casal::Gate][(size_t) k] = 1;
    s.length[casal::PitchA] = 3;
    s.steps[casal::PitchA][0] = 0; s.steps[casal::PitchA][1] = 1; s.steps[casal::PitchA][2] = 2;
    s.laneOn[casal::Octave] = true;
    s.length[casal::Octave] = 2;
    s.steps[casal::Octave][0] = 2; s.steps[casal::Octave][1] = 1;
    s.chordLength = 4;
    s.stepsPerChord = 4;
    const int degrees[] = { 0, 3, 4, 5 };
    for (int i = 0; i < 4; ++i)
    {
        s.chordDegree[(size_t) i] = (uint8_t) degrees[i];
        s.chordQuality[(size_t) i] = 0;
        s.chordSteps[(size_t) i] = 0;
    }
    return s;
}
} // namespace

TEST (casal_export_is_bounded_to_its_bars_at_any_tempo)
{
    // The demo melody (step 0 sounds, so step N is the first beat of the bar after the file) with a CC lane and a Pitch bend lane that change
    // on every step: the file has exactly the notes, CC and bends of its bars, none of zero length and nothing on its last tick.
    auto s = casal::Pattern::defaultSnapshot();
    s.laneOn[casal::Cc1] = true;
    s.ccNumber[0] = 1;
    s.length[casal::Cc1] = 2;
    s.steps[casal::Cc1][0] = 10; s.steps[casal::Cc1][1] = 90;
    s.laneOn[casal::Bend] = true;
    s.length[casal::Bend] = 2;
    s.steps[casal::Bend][0] = 80; s.steps[casal::Bend][1] = 63; // back to the centre on the last step: nothing to reset at the end
    casal::Pattern p;
    p.load (s);
    for (const double bpm : kTempos)
        for (const int bars : { 1, 3, 8 })
        {
            const long long end = (long long) bars * 4 * casal::kExportPpqn;
            const auto r = readBack (casal::exportMidi (p, casal::factoryShapes(), bars, 4, bpm), 0, end);
            CHECK (r.paired);
            CHECK ((int) r.notes.size() == 10 * bars); // 10 hits per bar
            CHECK (r.zeroLength == 0);
            CHECK (r.endEvents == 0);
            CHECK (r.cc == 16 * bars && r.bends == 16 * bars);
            for (const auto& n : r.notes)
                CHECK (n.on < end && n.off > n.on && n.off <= end);
        }
}

TEST (casal_export_negative_offset_keeps_step_0_and_keeps_the_next_bar_out)
{
    // One note on step 0, 30 ms early: in the file it starts at 0 (not lost), and the step 0 of the bar after the file, 30 ms before its end,
    // does not come in.
    auto s = casal::Pattern::emptySnapshot();
    s.length[casal::Gate] = 16;
    s.steps[casal::Gate][0] = 1;
    s.laneOn[casal::Offset] = true;
    s.length[casal::Offset] = 16;
    s.steps[casal::Offset].fill ((uint8_t) casal::kMaxOffsetMs);
    s.steps[casal::Offset][0] = (uint8_t) (casal::kMaxOffsetMs - 30);
    casal::Pattern p;
    p.load (s);
    for (const double bpm : kTempos)
    {
        const auto one = readBack (casal::exportMidi (p, casal::factoryShapes(), 1, 4, bpm), 0, 1920);
        CHECK (one.paired && one.zeroLength == 0 && one.endEvents == 0);
        CHECK (one.notes.size() == 1 && one.notes[0].on == 0 && one.notes[0].off > 0);

        const auto two = readBack (casal::exportMidi (p, casal::factoryShapes(), 2, 4, bpm), 0, 3840);
        const long long early = std::llround (0.030 * bpm / 60.0 * casal::kExportPpqn); // 30 ms in ticks
        CHECK (two.paired && two.notes.size() == 2 && two.endEvents == 0);
        if (two.notes.size() == 2)
            CHECK (two.notes[0].on == 0 && std::llabs (two.notes[1].on - (1920 - early)) <= 1);
    }
}

TEST (casal_export_matches_the_live_engine_note_for_note_and_octave_for_octave)
{
    const auto& shapes = casal::factoryShapes();
    CHECK (shapes.strums.size >= 3 && shapes.voicings.size >= 3);

    // A pinned voice over the song's Voice lock over the part's own voice: the pin is what plays.
    casal::VoiceLock songLock { true, casal::VoiceChord, 0, 48, 72, false, 0, 0, casal::PitchScale };
    casal::VoiceLock pin { true, casal::VoiceChord, 2, 40, 64, false, 2, 0, casal::PitchScale };

    struct Case { const char* name; casal::Snapshot part; int hostTranspose, trackOffset; bool lock, pinned; };
    const Case cases[] = {
        { "melody +12", melodySnapshot(), 12, 0, false, false },
        { "melody -12", melodySnapshot(), -12, 0, false, false },
        { "chords -12", chordSnapshot(), -12, 0, false, false },
        { "chords +12, Track offset out", chordSnapshot(), 12, 15, false, false },
        { "voice lock", melodySnapshot(), 0, 0, true, false },
        { "pinned voice +12", melodySnapshot(), 12, 0, true, true },
    };
    for (const auto& c : cases)
        for (const double bpm : { 120.0, 123.45, 134.0 })
        {
            casal::PatternBank bank;
            bank.slot (0).load (c.part);
            bank.setHostTranspose (c.hostTranspose);
            bank.setTrackOffset (c.trackOffset);
            if (c.lock)
                bank.setVoiceLock (songLock);
            if (c.pinned)
                bank.setPinnedVoice (pin);
            const int bars = 2;
            const long long end = bars * 4 * casal::kExportPpqn;
            const auto play = casal::PlaySettings::of (bank.snapshot());
            const auto live = liveNotes (bank.slot (0), shapes, bars * 4.0, bpm, play);
            CHECK (live.size() >= 8);

            const auto single = readBack (casal::exportMidi (bank.slot (0), shapes, bars, 4, bpm, play.bendRange, play.slideMode, play.portaTime,
                                                             play.transpose), 0, end);
            const auto song = readBack (casal::exportSongMidi (bank, shapes, bars, 4, bpm), 0, end);
            CHECK (single.paired && single.zeroLength == 0 && single.endEvents == 0);
            CHECK (song.paired && song.zeroLength == 0 && song.endEvents == 0);
            if (single.notes != live || song.notes != live)
                std::printf ("    export differs from live: %s at %.2f bpm (live %d, single %d, song %d notes)\n", c.name, bpm, (int) live.size(),
                             (int) single.notes.size(), (int) song.notes.size());
            CHECK (single.notes == live);
            CHECK (song.notes == live);

            // The Transpose parameter moves every note by exactly its semitones (octave for octave), nothing else.
            if (c.hostTranspose != 0)
            {
                const auto plain = readBack (casal::exportMidi (bank.slot (0), shapes, bars, 4, bpm, play.bendRange, play.slideMode, play.portaTime,
                                                                0), 0, end);
                bool shifted = plain.notes.size() == single.notes.size();
                for (size_t i = 0; shifted && i < plain.notes.size(); ++i)
                    shifted = plain.notes[i].note + c.hostTranspose == single.notes[i].note && plain.notes[i].on == single.notes[i].on;
                CHECK (shifted);
            }
        }
}

TEST (casal_export_multitrack_plays_this_instance_track_from_its_live_bank)
{
    // The working copy of a song goes through the .casalsong JSON, which keeps neither the pinned voice nor the Transpose parameter: the track
    // this instance plays comes from its live bank, so it is what the instance plays; the other track, from the song.
    const auto& shapes = casal::factoryShapes();
    casal::PatternBank lead;
    lead.slot (0).load (melodySnapshot());
    lead.setVoiceLock ({ true, casal::VoiceChord, 0, 48, 72, false, 0, 0, casal::PitchScale });
    lead.setPinnedVoice ({ true, casal::VoiceChord, 2, 40, 64, false, 2, 0, casal::PitchScale });
    lead.setHostTranspose (-12);
    lead.setTrackOffset (10);
    casal::PatternBank bass;
    bass.slot (0).load (chordSnapshot());

    const std::array<std::string, casal::kPatterns> none {};
    const auto lib = casal::factoryLibrary();
    const auto first = casal::writeSongFile (juce::var(), "Lead", false, lead.snapshot(), *lib, none, none);
    const auto both = casal::writeSongFile (juce::JSON::parse (first), "Bass", true, bass.snapshot(), *lib, none, none);
    juce::String why;
    const auto song = casal::readSongFile (both, &why);
    CHECK (song.has_value());
    if (! song)
    {
        std::printf ("    %s\n", why.toRawUTF8());
        return;
    }
    const int leadTrack = song->trackIndex ("Lead"), bassTrack = song->trackIndex ("Bass");
    CHECK (leadTrack >= 0 && bassTrack >= 0);

    for (const double bpm : { 120.0, 123.45 })
    {
        const int bars = 2;
        const long long part = bars * 4 * casal::kExportPpqn;
        const auto live = liveNotes (lead.slot (0), shapes, bars * 4.0, bpm, casal::PlaySettings::of (lead.snapshot()));
        const auto multi = casal::exportMultiTrackSongMidi (*song, bars, 4, bpm, { leadTrack, &lead, &shapes });
        const auto got = readBack (multi, 1 + leadTrack, LLONG_MAX, 0, part);
        CHECK (got.paired && got.zeroLength == 0);
        CHECK (! live.empty() && got.notes == live);

        // The other track is the song's, as before.
        casal::PatternBank songBass;
        songBass.load (casal::instanceBank (*song, bassTrack));
        const auto bassLive = liveNotes (songBass.slot (0), shapes, bars * 4.0, bpm, casal::PlaySettings::of (songBass.snapshot()));
        const auto bassGot = readBack (multi, 1 + bassTrack, LLONG_MAX, 0, part);
        CHECK (bassGot.paired && ! bassLive.empty() && bassGot.notes == bassLive);

        // Without the live bank the track loses the pin and the transpose: not what the instance plays.
        const auto fromSong = readBack (casal::exportMultiTrackSongMidi (*song, bars, 4, bpm), 1 + leadTrack, LLONG_MAX, 0, part);
        CHECK (fromSong.paired && fromSong.notes != live);
    }
}

// ---- format of the part file, the bar of the host and the bars of each part ----
namespace
{
// A part of `chords` chords of one bar of 4/4 each (16 steps at 1/16) whose Gate has its own, awkward length.
casal::Snapshot barsPart (int chords, int gateLength = 16)
{
    auto s = casal::Pattern::emptySnapshot();
    s.voiceMode = casal::VoiceMono;
    s.pitchMode = { casal::PitchScale, casal::PitchScale };
    s.chordLength = chords;
    s.stepsPerChord = 16;
    s.length[casal::Gate] = gateLength;
    s.steps[casal::Gate][0] = 1;
    return s;
}

// The part markers of a conductor track as (tick, name), and where it ends.
struct Conductor
{
    std::vector<std::pair<long long, std::string>> markers;
    long long end = 0;
    int numerator = 0, denominator = 0;
    bool tempo = false;
};

Conductor readConductor (const juce::MidiFile& f)
{
    Conductor c;
    const auto* seq = f.getTrack (0);
    for (int i = 0; i < seq->getNumEvents(); ++i)
    {
        const auto& m = seq->getEventPointer (i)->message;
        if (m.isMetaEvent() && m.getMetaEventType() == 6)
            c.markers.push_back ({ std::llround (m.getTimeStamp()), m.getTextFromTextMetaEvent().toStdString() });
        else if (m.isEndOfTrackMetaEvent())
            c.end = std::max (c.end, (long long) std::llround (m.getTimeStamp()));
        else if (m.isTimeSignatureMetaEvent())
            m.getTimeSignatureInfo (c.numerator, c.denominator);
        else if (m.isTempoMetaEvent())
            c.tempo = true;
    }
    return c;
}
} // namespace

TEST (casal_export_part_file_is_one_named_format_0_track_that_reads_back)
{
    const auto& shapes = casal::factoryShapes();
    casal::Pattern p;
    p.load (melodySnapshot());
    // The folder does not exist yet: writeMidiFile creates it.
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal_export_e77_1_" + juce::String (juce::Time::currentTimeMillis()));
    const auto file = dir.getChildFile ("nested").getChildFile ("part.mid");
    CHECK (casal::writeMidiFile (casal::exportMidi (p, shapes, 2, 5, 100.0, 2, 0, 40, 0, "Casal part 1"), file));

    juce::MemoryBlock raw;
    CHECK (file.loadFileAsData (raw) && raw.getSize() > 14);
    const auto byte = [&raw] (size_t i) { return (int) (unsigned char) raw[i]; };
    CHECK (byte (0) == 'M' && byte (1) == 'T' && byte (2) == 'h' && byte (3) == 'd');
    CHECK (byte (8) == 0 && byte (9) == 0);   // format 0
    CHECK (byte (10) == 0 && byte (11) == 1); // one track

    juce::MidiFile back;
    juce::FileInputStream in (file);
    CHECK (in.openedOk() && back.readFrom (in) && back.getNumTracks() == 1 && back.getTimeFormat() == casal::kExportPpqn);
    const auto a = auditTrack (back.getTrack (0));
    CHECK (a.name == "Casal part 1" && a.balanced && a.ons > 20 && a.ons == a.offs); // 40 steps of a 16-step gate in two bars of 5/4
    CHECK ((long long) std::llround (a.endTick) == 2LL * 5 * casal::kExportPpqn);
    const auto c = readConductor (back); // the meta events live in the same track
    CHECK (c.tempo && c.numerator == 5 && c.denominator == 4);

    // The same file in Casal's own importer: every note comes back (a track with meta events and notes together reads as well as a note track).
    const auto imported = casal::midiimport::importMidi (back, melodySnapshot());
    CHECK (imported.ok && imported.report.notes == a.ons);

    // Single-track song export is also Format 0 (1 track); multitrack stays Format 1.
    casal::PatternBank bank;
    bank.slot (0).load (barsPart (1));
    const auto songFile = dir.getChildFile ("song.mid");
    CHECK (casal::writeMidiFile (casal::exportSongMidi (bank, shapes, 1), songFile));
    juce::MemoryBlock rawSong;
    CHECK (songFile.loadFileAsData (rawSong) && (int) (unsigned char) rawSong[9] == 0 && (int) (unsigned char) rawSong[11] == 1);

    const std::array<std::string, casal::kPatterns> none {};
    const auto lib = casal::factoryLibrary();
    const auto text1 = casal::writeSongFile (juce::var(), "Bass", false, bank.snapshot(), *lib, none, none);
    const auto text2 = casal::writeSongFile (juce::JSON::parse (text1), "Chords", false, bank.snapshot(), *lib, none, none);
    const auto loaded = casal::readSongFile (text2);
    CHECK (loaded.has_value());
    if (loaded)
    {
        const auto multiFile = dir.getChildFile ("multi.mid");
        CHECK (casal::writeMidiFile (casal::exportMultiTrackSongMidi (*loaded, 1), multiFile));
        juce::MemoryBlock rawMulti;
        CHECK (multiFile.loadFileAsData (rawMulti) && (int) (unsigned char) rawMulti[9] == 1 && (int) (unsigned char) rawMulti[11] == 3);

        // Single-track export from a LoadedSong is Format 0 and carries that track's name.
        const auto oneTrack = casal::exportSongTrackMidi (*loaded, 1, 1);
        CHECK (oneTrack.getNumTracks() == 1);
        CHECK (auditTrack (oneTrack.getTrack (0)).name == "Chords");
    }

    // Smart filename stems.
    CHECK (casal::partMidiFileStem ("Sunset", "Bass", 1, "Chorus", 8) == "Sunset - Bass - 02 Chorus (8b)");
    CHECK (casal::trackSongMidiFileStem ("Sunset", "Bass", 32) == "Sunset - Bass (32b)");
    CHECK (casal::allTracksMidiFileStem ("Sunset", 32) == "Sunset - All tracks (32b)");
    dir.deleteRecursively();
}

TEST (casal_export_time_signature_sets_the_bar_of_every_export)
{
    const auto& shapes = casal::factoryShapes();
    casal::Pattern p;
    p.load (melodySnapshot());
    for (const int bpb : { 3, 5 })
    {
        const auto part = casal::exportMidi (p, shapes, 2, bpb, 120.0);
        const auto c = readConductor (part);
        CHECK (c.numerator == bpb && c.denominator == 4 && c.end == 2LL * bpb * casal::kExportPpqn);
        // Notes are on the grid of that bar: the second bar starts at bpb beats (a 16-step lane is 4 beats, so it repeats off the bar line).
        const auto r = readBack (part, 0, LLONG_MAX);
        CHECK (r.paired && r.zeroLength == 0 && ! r.notes.empty());
        for (const auto& n : r.notes)
            CHECK (n.on >= 0 && n.on < c.end);

        casal::PatternBank bank;
        bank.slot (0).load (barsPart (1));
        const auto song = casal::exportSongMidi (bank, shapes, 2, bpb, 120.0);
        CHECK (readConductor (song).numerator == bpb && readConductor (song).end == 2LL * bpb * casal::kExportPpqn);
    }
}

TEST (casal_export_song_bars_are_the_part_bars_then_the_chord_lane_as_song_mode)
{
    const auto& shapes = casal::factoryShapes();
    casal::PatternBank bank;
    bank.slot (0).load (barsPart (1, 13)); // 4 beats of chords; a Gate of 13 steps would make the lanes cycle for 13 bars
    bank.slot (1).load (barsPart (2));     // 8 beats
    bank.slot (2).load (barsPart (1));     // 4 beats, but 3 bars of its own
    bank.setPartName (0, "A");
    bank.setPartName (1, "B");
    bank.setPartName (2, "C");
    bank.setPartBars (2, 3);

    for (const int bpb : { 3, 4, 5 })
    {
        const int a = songadvance::wholeBars (4.0, bpb), b = songadvance::wholeBars (8.0, bpb), c = 3;
        const auto song = casal::exportSongMidi (bank, shapes, 0, bpb, 120.0);
        const auto cond = readConductor (song);
        CHECK (cond.markers.size() == 3);
        if (cond.markers.size() == 3)
        {
            const long long bar = (long long) bpb * casal::kExportPpqn;
            CHECK (cond.markers[0].first == 0 && cond.markers[1].first == a * bar && cond.markers[2].first == (a + b) * bar);
            CHECK (cond.end == (a + b + c) * bar);
        }
        CHECK (casal::defaultPartBars (bank.snapshot().patterns[0], bpb, 0) == a);
        CHECK (casal::defaultPartBars (bank.snapshot().patterns[2], bpb, 0) == a && casal::defaultPartBars (bank.snapshot().patterns[2], bpb, 3) == 3);

        // A fixed count wins over everything.
        CHECK (readConductor (casal::exportSongMidi (bank, shapes, 2, bpb, 120.0)).end == 3LL * 2 * bpb * casal::kExportPpqn);
    }

    // The same through the song file: the multitrack export reads the bars of the part from it.
    const std::array<std::string, casal::kPatterns> none {};
    const auto lib = casal::factoryLibrary();
    const auto text = casal::writeSongFile (juce::var(), "Lead", false, bank.snapshot(), *lib, none, none);
    const auto loaded = casal::readSongFile (text);
    CHECK (loaded.has_value());
    if (! loaded)
        return;
    CHECK (loaded->partBars[2] == 3 && loaded->partBars[0] == 0);
    for (const int bpb : { 3, 5 })
    {
        const int a = songadvance::wholeBars (4.0, bpb), b = songadvance::wholeBars (8.0, bpb);
        const auto multi = casal::exportMultiTrackSongMidi (*loaded, 0, bpb, 120.0);
        const auto cond = readConductor (multi);
        CHECK (cond.end == (long long) (a + b + 3) * bpb * casal::kExportPpqn);
        const auto notes = auditTrack (multi.getTrack (1));
        CHECK (notes.balanced && (long long) std::llround (notes.endTick) == cond.end);
    }
}

TEST (casal_octave_steps_shift_export_after_range_folding)
{
    casal::Pattern pattern;
    auto snapshot = pattern.snapshot();
    snapshot.registerLow = 60;
    snapshot.registerHigh = 72;
    pattern.load (snapshot);
    const auto render = [&] (int transpose)
    {
        return count (casal::exportMidi (pattern, casal::factoryShapes(), 1, 4, 120.0, 2, 0, 40, transpose));
    };
    const auto base = render (0);
    const auto up = render (casal::octave::step (0, 1));
    const auto down = render (casal::octave::step (0, -1));
    CHECK (base.on > 0 && base.firstNote == 60); // default C3 (48) is folded up first
    CHECK (up.on == base.on && down.on == base.on);
    CHECK (up.firstNote == 72 && down.firstNote == 48); // results outside the band are not folded again
}

// The transposition played by MIDI goes into the file, as it sounds (C152).
TEST (casal_export_song_adds_the_midi_transpose)
{
    const auto bank = std::make_unique<casal::PatternBank>();
    const auto plain = count (casal::exportSongMidi (*bank, casal::factoryShapes()));
    const auto up = count (casal::exportSongMidi (*bank, casal::factoryShapes(), 0, 4, 120.0, 12));
    CHECK (up.on == plain.on && up.firstNote == plain.firstNote + 12);
}
