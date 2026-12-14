#include "check.h"

#include "Audition.h"

#include <vector>

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0;
constexpr int kSD = 1;

struct Abs
{
    long long sample;
    int voice;
    int note;
    int channel;
    bool on;
    int velocity;
};

/** Runs the same per-block steps as TradoProcessor::processBlock (minus JUCE) and logs absolute events. */
struct Rig
{
    Audition audition;
    Scheduler sched;
    Pattern pattern;
    Audition::Requests req;
    Audition::Output out;
    EventList list;
    VoiceChannels channels;
    std::vector<Abs> log;
    std::vector<CcEvent> cc;
    long long pos = 0;

    Rig()
    {
        audition.prepare (kSr);
        sched.prepare (kSr);
        channels.fill (pattern.getMidiChannel());
    }

    void block (int n, bool playing = false, double ppq = 0.0)
    {
        audition.process (req, pattern, sched, n, out);
        sched.process (pattern, { playing, ppq, 120.0 }, n, list);

        for (const EventList* l : { &out.notes, &list })
            for (int i = 0; i < l->count; ++i)
            {
                const auto& e = l->events[static_cast<std::size_t> (i)];
                log.push_back ({ pos + e.offset, e.voice, e.note, channels.resolve (e, pattern.getMidiChannel()), e.isNoteOn, e.velocity });
            }

        for (int i = 0; i < out.numCc; ++i)
            cc.push_back (out.cc[static_cast<std::size_t> (i)]);

        pos += n;
    }

    int count (bool on) const
    {
        int n = 0;
        for (const auto& e : log)
            n += e.on == on;
        return n;
    }
};
} // namespace

TEST (audition_test_note_sounds_with_transport_stopped_and_ends_after_its_length)
{
    Rig r;
    r.req.test[kBD] = 1;
    r.block (512);

    CHECK (r.log.size() == 1);
    CHECK (r.log[0].on && r.log[0].sample == 0 && r.log[0].note == r.pattern.getNote (kBD));
    CHECK (r.log[0].velocity == Audition::kVelocity);
    CHECK (r.audition.isSounding (kBD));

    for (int i = 0; i < 40; ++i)
        r.block (512);

    CHECK (r.log.size() == 2);
    CHECK (! r.log[1].on && r.log[1].sample == r.audition.getLengthSamples());
    CHECK (r.log[1].note == r.log[0].note);
    CHECK (! r.audition.isSounding (kBD));
}

TEST (audition_ignores_mute_and_solo_and_uses_the_edited_note)
{
    Rig r;
    r.pattern.setMute (kBD, true);
    r.pattern.setSolo (kSD, true);
    r.pattern.setNote (kBD, 60);
    r.req.test[kBD] = 1;
    r.block (256);

    CHECK (r.count (true) == 1);
    CHECK (r.log[0].note == 60);
}

TEST (audition_one_noteOff_per_noteOn_and_no_requests_means_no_events)
{
    Rig r;
    r.block (512);
    CHECK (r.log.empty());

    r.req.test[kSD] = 5; // several clicks between two blocks count once
    r.block (512);
    CHECK (r.count (true) == 1);
}

TEST (audition_note_off_spanning_blocks_keeps_its_exact_position)
{
    Rig r;
    r.req.test[kBD] = 1;

    for (int i = 0; i < 100; ++i)
        r.block (100);

    CHECK (r.count (true) == 1 && r.count (false) == 1);
    CHECK (r.log[1].sample == r.audition.getLengthSamples());
}

TEST (audition_retrigger_cuts_the_previous_test_note_first)
{
    Rig r;
    r.req.test[kBD] = 1;
    r.block (512);
    r.req.test[kBD] = 2;
    r.block (512);

    // on, then (off, on) at the same sample with the noteOff first.
    CHECK (r.log.size() == 3);
    CHECK (r.log[1].sample == 512 && ! r.log[1].on);
    CHECK (r.log[2].sample == 512 && r.log[2].on);

    for (int i = 0; i < 40; ++i)
        r.block (512);

    CHECK (r.count (true) == 2 && r.count (false) == 2);
}

TEST (audition_retrigger_cuts_a_sequencer_note_that_is_still_sounding)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.block (100, true, 0.0); // step 0 fires; its noteOff is 0.0625 s away
    CHECK (r.count (true) == 1 && r.count (false) == 0);

    r.req.test[kBD] = 1;
    r.block (100, true, 100 * 120.0 / 60.0 / kSr);

    // The sequencer's note is cut at the start of the block, then the test note starts.
    CHECK (r.count (false) == 1 && r.count (true) == 2);
    CHECK (r.log[1].sample == 100 && ! r.log[1].on && r.log[2].sample == 100 && r.log[2].on);

    // The cut note's own noteOff is not emitted again.
    for (int i = 0; i < 40; ++i)
        r.block (512, false);

    CHECK (r.count (true) == r.count (false));
}

TEST (audition_note_off_follows_the_channel_of_its_note_on)
{
    Rig r;
    r.pattern.setMidiChannel (3);
    r.channels.fill (3);
    r.req.test[kBD] = 1;
    r.block (128);
    CHECK (r.log[0].channel == 3);

    r.pattern.setMidiChannel (9); // changed while the test note sounds
    for (int i = 0; i < 40; ++i)
        r.block (512);

    CHECK (r.count (false) == 1);
    CHECK (! r.log[1].on && r.log[1].channel == 3);

    r.req.test[kBD] = 2; // a new test note uses the new channel
    r.block (128);
    CHECK (r.log.back().on && r.log.back().channel == 9);
}

TEST (audition_panic_releases_sequencer_notes_and_clears_its_state)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 0, true);
    r.block (100, true, 0.0);
    CHECK (r.count (true) == 2 && r.count (false) == 0);
    CHECK (r.sched.isPending (kBD) && r.sched.isPending (kSD));

    r.req.panic = 1;
    r.block (100, true, 100 * 120.0 / 60.0 / kSr);

    CHECK (! r.sched.isPending (kBD) && ! r.sched.isPending (kSD));
    CHECK (r.count (false) >= 2);

    // Each sounding note got a noteOff at the start of the panic block.
    int offBD = 0, offSD = 0;
    for (const auto& e : r.log)
        if (! e.on)
        {
            CHECK (e.sample == 100);
            offBD += e.voice == kBD;
            offSD += e.voice == kSD;
        }
    CHECK (offBD >= 1 && offSD >= 1);

    // CC 120 and CC 123 once.
    CHECK (r.cc.size() == 2);
    CHECK (r.cc[0].controller == Audition::kAllSoundOff && r.cc[1].controller == Audition::kAllNotesOff);

    // Nothing orphaned afterwards: no more noteOffs for the already-released notes.
    const auto before = r.log.size();
    for (int i = 0; i < 10; ++i)
        r.block (512, false);
    CHECK (r.log.size() == before);
    CHECK (r.cc.size() == 2);
}

TEST (audition_panic_releases_test_notes_and_sends_the_current_note_of_every_voice)
{
    Rig r;
    r.req.test[kBD] = 1;
    r.block (64);
    r.req.panic = 1;
    r.block (64);

    CHECK (! r.audition.isSounding (kBD));
    CHECK (r.count (true) == 1);
    CHECK (r.count (false) >= kDefaultRows); // one per voice, the test note's among them, without duplicates

    int perVoice[kDefaultRows] = {};
    for (const auto& e : r.log)
        if (! e.on)
            ++perVoice[e.voice];
    for (int v = 0; v < kDefaultRows; ++v)
        CHECK (perVoice[v] == 1);

    // The test note does not expire later.
    const auto before = r.log.size();
    for (int i = 0; i < 40; ++i)
        r.block (512);
    CHECK (r.log.size() == before);
}

TEST (audition_panic_does_not_fire_twice_and_swallows_clicks_in_the_same_block)
{
    Rig r;
    r.req.panic = 1;
    r.req.test[kBD] = 1;
    r.block (64);
    CHECK (r.count (true) == 0);

    r.block (64);
    r.block (64);
    CHECK (r.cc.size() == 2);
    CHECK (r.count (true) == 0);
}

TEST (audition_events_stay_inside_the_fixed_capacity_with_every_track_clicked)
{
    Rig r;
    for (int v = 0; v < kDefaultRows; ++v)
    {
        r.pattern.setChoke (v, 0); // this test is not about choke
        r.pattern.set (v, 0, true);
        r.req.test[static_cast<std::size_t> (v)] = 1;
    }

    r.block (256, true, 0.0);
    r.req.panic = 1;
    r.block (256, true, 256 * 120.0 / 60.0 / kSr);

    CHECK (r.out.notes.count <= EventList::kCapacity);
    CHECK (r.count (true) == 2 * kDefaultRows);
}
