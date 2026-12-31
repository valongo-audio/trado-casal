#include "check.h"
#include "CasalProcessor.h"
#include "CasalSong.h"
#include "CasalState.h"

#include "TestPlatform.h"

namespace
{
class PlayingHost : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (true);
        info.setBpm (30.0);
        info.setTimeSignature (TimeSignature { 4, 4 });
        info.setPpqPosition (ppq);
        return info;
    }

    double ppq = 1.0;
};

struct SongLiveRig
{
    const juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getNonexistentChildFile ("casal-song-test", "");
    const std::string segment = "/casalsongtest" + std::to_string (testProcessId());
    PlayingHost host;
    CasalProcessor processor;
    linkbus::Bus pazo;
    juce::AudioBuffer<float> audio { 2, 512 };
    juce::MidiBuffer midi;

    SongLiveRig()
    {
        dir.createDirectory();
        linkbus::unlinkSegment (segment.c_str());
        processor.setPlayHead (&host);
        processor.setRateAndBufferSizeDetails (48000.0, 512);
        processor.prepareToPlay (48000.0, 512);
        midi.ensureSize (32768);
        processor.startLinkForTests (dir.getChildFile ("link.json"), segment.c_str());
        processor.runLinkTimerStep();
        pazo.open (segment.c_str(), linkbus::nowMs());
    }

    ~SongLiveRig()
    {
        linkbus::unlinkSegment (segment.c_str());
        dir.deleteRecursively();
    }

    void playBlock()
    {
        midi.clear();
        processor.processBlock (audio, midi);
        host.ppq += 512.0 * 30.0 / 60.0 / 48000.0;
        processor.runLinkTimerStep();
    }

    juce::var push (const juce::var& payload)
    {
        processor.refreshEditRev();
        auto* patch = new juce::DynamicObject();
        patch->setProperty ("id", juce::String (processor.getLiveId()));
        patch->setProperty ("kind", "casal");
        patch->setProperty ("edit_rev", (juce::int64) processor.getEditRev());
        patch->setProperty ("payload", payload);
        const auto live = dir.getChildFile ("live");
        CHECK (casal::live::writeAtomically (casal::live::patchFile (live, processor.getLiveId()), juce::JSON::toString (juce::var (patch))));
        pazo.bump (linkbus::Generation::push);
        processor.runLinkTimerStep();
        return juce::JSON::parse (casal::live::ackFile (live, processor.getLiveId()).loadFileAsString());
    }
};
}

TEST (casal_live_removing_playing_last_song_part_switches_now)
{
    SongLiveRig rig;
    const auto song = casal::readSongFile (R"({"format":"casal-song","version":1,
        "parts":[{"name":"Intro","bars":4},{"name":"Verse","bars":4},{"name":"Outro","bars":4}],
        "tracks":[{"name":"Bass","active":3,"patterns":[{"lanes":{"gate":{"steps":[1,0,0,0]}}},{"lanes":{"gate":{"steps":[1,0,0,0]}}},{"lanes":{"gate":{"steps":[1,0,0,0]}}}]}]})");
    CHECK (song.has_value());
    if (! song)
        return;
    rig.processor.applySong (*song, 0, {});
    auto& bank = rig.processor.getBank();
    bank.setSongMode (true);
    linkbox::Message trado;
    trado.from = "trado-test";
    trado.id = "trado-test:1";
    trado.source = linkbox::Source::trado;
    trado.part = 2;
    CHECK (linkbox::writeMailbox (rig.dir.getChildFile ("link.json"), trado));
    rig.pazo.bump (linkbus::Generation::mailbox);
    rig.playBlock();
    CHECK (rig.processor.isFollowingTrado());
    CHECK (bank.getActive() == 2);
    CHECK (bank.slot (2).hasNotes());

    const auto removed = casal::deleteSongPart (song->root, 2);
    CHECK (removed.has_value());
    if (! removed)
        return;
    const auto ack = rig.push (juce::JSON::parse (*removed));
    CHECK (ack["status"].toString() == "applied");
    CHECK (bank.getActive() == 1);
    CHECK (bank.partName (2).empty());
    CHECK (! bank.slot (2).hasNotes());
    CHECK (bank.current().hasNotes());
    rig.playBlock();
    CHECK (bank.getActive() == 1);
    CHECK (rig.processor.getLiveNotice().state == casal::live::Notice::applied);
}

// The name of a song Pazo writes over Link is kept in the project: it was only in the working copy, which the state does not save.
TEST (casal_live_patch_song_name_survives_save_and_reopen)
{
    for (const auto* track : { "Track 1", "Bass" }) // the default track name and another one
    {
        SongLiveRig rig;
        const auto patch = juce::String (R"({"format":"casal-song","version":1,"name":"Cobre en movimiento",
            "parts":[{"name":"Intro","bars":4}],
            "tracks":[{"name":"TRACK","active":1,"patterns":[{"lanes":{"gate":{"steps":[1,0,0,0]}}}]}]})").replace ("TRACK", track);
        const auto ack = rig.push (juce::JSON::parse (patch));
        CHECK (ack["status"].toString() == "applied");
        CHECK (rig.processor.getBank().getSongLink().name == "Cobre en movimiento");

        juce::MemoryBlock state;
        rig.processor.getStateInformation (state);
        CasalProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        const auto& link = reopened.getBank().getSongLink();
        CHECK (link.name == "Cobre en movimiento");
        CHECK (link.track == track);
        CHECK (reopened.getBank().partName (0) == "Intro");
        CHECK (reopened.getBank().partBars (0) == 4);
        CHECK (reopened.getBank().slot (0).hasNotes());

        // The next pull of the reopened instance still says the name, so a later patch does not drop it.
        const auto pulled = casal::readSongFile (reopened.liveSongText());
        CHECK (pulled.has_value());
        if (pulled)
            CHECK (casal::songInfoOf (pulled->root).name == "Cobre en movimiento");
    }
}

// The rest of what a song says about itself (key, tempo, description, use, energy, tags) is kept too, when it has no file to read it from.
TEST (casal_live_patch_song_header_survives_save_and_reopen)
{
    SongLiveRig rig;
    const auto ack = rig.push (juce::JSON::parse (R"({"format":"casal-song","version":1,"name":"Afterglow","description":"Night drive",
        "use":"video","bpm":122,"energy":4,"tags":["house","dark"],"key":{"root":"A","scale":"Natural minor"},
        "parts":[{"name":"Intro","bars":4},{"name":"Lift","bars":4,"key":{"root":"C","scale":"Major"}}],
        "tracks":[{"name":"Bass","active":1,"patterns":[{"lanes":{"gate":{"steps":[1,0,0,0]}}},{"lanes":{"gate":{"steps":[1,0,0,0]}}}]}]})"));
    CHECK (ack["status"].toString() == "applied");

    juce::MemoryBlock state;
    rig.processor.getStateInformation (state);
    CasalProcessor reopened;
    reopened.setStateInformation (state.getData(), (int) state.getSize());

    const auto pulled = casal::readSongFile (reopened.liveSongText());
    CHECK (pulled.has_value());
    if (! pulled)
        return;
    const auto info = casal::songInfoOf (pulled->root);
    CHECK (info.name == "Afterglow");
    CHECK (info.description == "Night drive");
    CHECK (info.use == "video");
    CHECK (info.bpm == 122);
    CHECK (info.energy == 4);
    CHECK ((info.tags == std::vector<std::string> { "house", "dark" }));
    CHECK (pulled->root["key"]["root"].toString() == "A");
    CHECK (pulled->root["key"]["scale"].toString() == "Natural minor");
    // every part keeps its own tonality, whatever the song's key is
    CHECK (pulled->root["parts"][0]["key"]["root"].toString() == "A");
    CHECK (pulled->root["parts"][1]["key"]["root"].toString() == "C");

    // and a second save and reopen keeps it: the header does not depend on the working copy
    juce::MemoryBlock again;
    reopened.getStateInformation (again);
    CasalProcessor twice;
    twice.setStateInformation (again.getData(), (int) again.getSize());
    const auto second = casal::readSongFile (twice.liveSongText());
    CHECK (second.has_value());
    if (second)
        CHECK (casal::songInfoOf (second->root).bpm == 122);
}

// A project saved before the header was kept has no "songHeader": it opens as it did.
TEST (casal_state_without_song_header_still_loads)
{
    SongLiveRig rig;
    const auto ack = rig.push (juce::JSON::parse (R"({"format":"casal-song","version":1,"name":"Old","bpm":100,
        "tracks":[{"name":"Bass","active":1,"patterns":[{"lanes":{"gate":{"steps":[1,0,0,0]}}}]}]})"));
    CHECK (ack["status"].toString() == "applied");
    auto xml = casal::writeState (rig.processor.getBank().snapshot());
    xml->removeAttribute ("songHeader");
    const auto read = casal::readState (xml.get());
    CHECK (read.has_value());
    if (! read)
        return;
    CHECK (read->link.name == "Old");
    CHECK (read->link.header.empty());
}

// A base that is only the kept header has no parts: each part in use writes its own key, also the ones noted as synced.
TEST (casal_song_written_from_the_kept_header_keeps_every_part_key)
{
    const std::unique_ptr<casal::BankSnapshot> bank (casal::newBankSnapshot());
    bank->names[0] = "Intro";
    bank->patterns[0].root = 0;
    std::array<std::string, casal::kPatterns> chords, keys;
    keys[0] = casal::keyKey (bank->patterns[0]);
    const auto base = casal::songRootNamed ("Song", R"({"bpm":122,"key":{"root":"A","scale":"Natural minor"}})");
    const auto written = juce::JSON::parse (casal::writeSongFile (base, "Bass", false, *bank, *casal::factoryLibrary(), chords, keys));
    CHECK (written["key"]["root"].toString() == "A");
    CHECK ((int) written["bpm"] == 122);
    CHECK (written["parts"][0]["key"]["root"].toString() == "C");
}

TEST (casal_song_track_change_keeps_the_active_part_when_it_exists)
{
    const auto song = casal::readSongFile (R"({"format":"casal-song","version":1,
        "parts":[{"name":"Intro"},{"name":"Verse"},{"name":"Outro"}],
        "tracks":[{"name":"Bass","active":1,"patterns":[{},{},{"lanes":{"gate":{"steps":[1]}}}]},
                  {"name":"Arp","active":1,"patterns":[{}]}]})");
    CHECK (song.has_value());
    if (! song)
        return;

    CasalProcessor processor;
    auto& bank = processor.getBank();
    processor.applySong (*song, 0, {});
    processor.selectPart (2);
    CHECK (bank.getActive() == 2);

    // Outro exists in the song even though the destination track is silent there and saved Intro as active.
    processor.applySong (*song, 1, {}, true);
    CHECK (bank.getSongLink().track == "Arp");
    CHECK (bank.getActive() == 2);
    CHECK (bank.partName (2) == "Outro");
    CHECK (! bank.current().hasNotes());

    processor.applySong (*song, 1, {}, false);
    CHECK (bank.getActive() == 0); // a fresh load still honours the track's stored part

    const auto removed = casal::deleteSongPart (song->root, 2);
    CHECK (removed.has_value());
    if (! removed)
        return;
    const auto shorter = casal::readSongFile (*removed);
    CHECK (shorter.has_value());
    if (! shorter)
        return;
    processor.selectPart (2);
    processor.applySong (*shorter, 1, {}, true);
    CHECK (bank.getActive() == 0); // when the part is gone, retain the existing fallback to the stored part
}

// Save writes to the file of the link: a different song sent over Link must not stay linked to the previous song's file.
TEST (casal_live_patch_of_another_song_leaves_the_previous_file_alone)
{
    SongLiveRig rig;
    const juce::String text (R"({"format":"casal-song","version":1,"name":"Funk lento",
        "parts":[{"name":"Intro","bars":4}],
        "tracks":[{"name":"Bass","active":1,"patterns":[{"lanes":{"gate":{"steps":[1,0,0,0]}}}]}]})");
    const auto file = rig.dir.getChildFile ("Funk lento.casalsong");
    CHECK (file.replaceWithText (text));
    const auto song = casal::readSongFile (text);
    CHECK (song.has_value());
    if (! song)
        return;
    rig.processor.applySong (*song, 0, file);
    CHECK (! rig.processor.getBank().getSongLink().path.empty());

    // an edit of the same song keeps its file
    CHECK (rig.push (juce::JSON::parse (text.replace ("[1,0,0,0]", "[1,0,1,0]")))["status"].toString() == "applied");
    CHECK (rig.processor.getBank().getSongLink().path == file.getFullPathName().toStdString());

    const auto ack = rig.push (juce::JSON::parse (text.replace ("Funk lento", "Cobre en movimiento")));
    CHECK (ack["status"].toString() == "applied");
    CHECK (rig.processor.getBank().getSongLink().name == "Cobre en movimiento");
    CHECK (rig.processor.getBank().getSongLink().path.empty());
}

// Input notes transpose only when asked to (C152): off in a new instance, the latch is published for the .mid export, and Input off clears it.
TEST (casal_processor_midi_transpose_is_off_by_default_and_input_off_clears_it)
{
    CasalProcessor processor;
    processor.prepareToPlay (48000.0, 512);
    auto& bank = processor.getBank();
    juce::AudioBuffer<float> audio (2, 512);
    const auto play = [&] (int note)
    {
        juce::MidiBuffer midi;
        if (note >= 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        processor.processBlock (audio, midi);
        return midi.getNumEvents();
    };

    CHECK (! bank.getTransposeOn());
    CHECK (play (60) == 1); // not consumed
    CHECK (processor.getMidiTranspose() == 0);

    bank.setTransposeOn (true);
    CHECK (play (60) == 0);
    CHECK (processor.getMidiTranspose() == 12);

    bank.setTransposeOn (false);
    CHECK (processor.getMidiTranspose() == 0); // at once, even if no block runs
    play (-1);
    bank.setTransposeOn (true);
    play (-1);
    CHECK (processor.getMidiTranspose() == 0); // the latch is gone
}

// A key for the whole song goes over Link to the other instances in every part, whoever keeps its own chords (C98, C153).
TEST (casal_link_a_key_of_the_whole_song_reaches_instances_with_own_harmony)
{
    const juce::String text (R"({"format":"casal-song","version":1,"name":"Two keys",
        "key":{"root":"C","scale":"Natural minor"},
        "parts":[{"name":"Verse"},{"name":"Chorus","key":{"root":"G","scale":"Natural minor"}},{"name":"Bridge"}],
        "tracks":[
          {"name":"Chords","active":1,"patterns":[
            {"chord":{"cells":[{"degree":0},{"degree":5}]},"lanes":{"gate":{"steps":[1,0,0,0]}}},
            {"chord":{"cells":[{"degree":0},{"degree":3}]},"lanes":{"gate":{"steps":[1,0,0,0]}}},
            {"lanes":{"gate":{"steps":[1,0,0,0]}}}]},
          {"name":"Bass","active":1,"ownHarmony":true,"patterns":[
            {"chord":{"cells":[{"degree":0},{"degree":6},{"degree":4}]},"lanes":{"gate":{"steps":[1,0,1,0]}}},
            {"chord":{"cells":[{"degree":2}]},"lanes":{"gate":{"steps":[1,0,1,0]}}},
            {"lanes":{"gate":{"steps":[1,0,1,0]}}}]}]})");
    juce::String error;
    const auto song = casal::readSongFile (text, &error);
    if (! song)
        std::printf ("    %s\n", error.toRawUTF8());
    CHECK (song.has_value());
    if (! song)
        return;

    for (const bool fromOwn : { false, true }) // the change is made in the shared track, then in the one with its own chords
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("casal-key-test", "");
        dir.createDirectory();
        const auto segment = "/casalkeytest" + std::to_string (testProcessId());
        linkbus::unlinkSegment (segment.c_str());
        const auto file = dir.getChildFile ("keys.casalsong"); // Link only names a song that has a file (or a factory one)
        CHECK (file.replaceWithText (text));
        {
            CasalProcessor chords, bass;
            for (auto* p : { &chords, &bass })
            {
                p->startLinkForTests (dir.getChildFile ("link.json"), segment.c_str());
                p->applySong (*song, p == &chords ? 0 : 1, file);
                p->getBank().setLinkOn (true);
            }
            const auto ticks = [&] (int ms)
            {
                const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
                while (juce::Time::getMillisecondCounter() < until)
                {
                    chords.runLinkTimerStep();
                    bass.runLinkTimerStep();
                    juce::Thread::sleep (10);
                }
            };
            ticks (100);
            auto& from = (fromOwn ? bass : chords).getBank();
            auto& to = (fromOwn ? chords : bass).getBank();
            CHECK (bass.getBank().getSongLink().ownHarmony && ! chords.getBank().getSongLink().ownHarmony);
            const auto lanes = [] (const casal::PatternBank& b)
            {
                std::vector<casal::link::ChordLane> out;
                for (int i = 0; i < 3; ++i)
                    out.push_back (casal::link::chordOf (b.slot (i).snapshot()));
                return out;
            };
            const auto lanesFrom = lanes (from), lanesTo = lanes (to);

            const auto keys = casal::songInKey (casal::songKeysOf (from), 0, { 2, 1 }); // C minor -> D minor, as the editor writes it
            for (int i = 0; i < casal::kPatterns; ++i)
                from.slot (i).setRoot (keys[(size_t) i].root), from.slot (i).setMode (keys[(size_t) i].mode);
            const auto deadline = juce::Time::getMillisecondCounter() + 5000u;
            while (to.slot (0).getRoot() != 2 && juce::Time::getMillisecondCounter() < deadline)
                ticks (20);
            ticks (400); // and nothing comes back

            using casal::SongKey;
            const auto got = casal::songKeysOf (to);
            CHECK (got[0] == (SongKey { 2, 1 }) && got[2] == (SongKey { 2, 1 }));
            CHECK (got[1] == (SongKey { 9, 1 }));                                       // the Chorus modulated: G minor -> A minor
            CHECK (casal::songKeysOf (from) == keys);
            CHECK (lanes (to) == lanesTo && lanes (from) == lanesFrom);                 // each one keeps its chords, as degrees
        }
        linkbus::unlinkSegment (segment.c_str());
        dir.deleteRecursively();
    }
}
