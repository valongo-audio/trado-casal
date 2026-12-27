#include "check.h"
#include "CasalProcessor.h"
#include "CasalSong.h"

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
