#include "check.h"

#include "CasalAudition.h"
#include "CasalLibrary.h"

#include <array>
#include <vector>

namespace
{
void assertAllPaired (const std::vector<casal::Event>& events)
{
    std::array<std::array<int, 128>, 17> open {};
    for (const auto& e : events)
    {
        CHECK (e.channel >= 1 && e.channel <= 16);
        CHECK (e.note >= 0 && e.note < 128);
        if (e.on)
            ++open[(size_t) e.channel][(size_t) e.note];
        else
            --open[(size_t) e.channel][(size_t) e.note];
        CHECK (open[(size_t) e.channel][(size_t) e.note] >= 0);
    }
    for (int ch = 1; ch <= 16; ++ch)
        for (int n = 0; n < 128; ++n)
            CHECK (open[(size_t) ch][(size_t) n] == 0);
}
} // namespace

TEST (casal_audition_start_hold_and_release_in_stop)
{
    casal::Pattern p;
    p.load (casal::Pattern::newSongSnapshot());
    p.setRoot (0); // C
    p.setMode (0); // Major
    p.setChannel (3);
    p.setVelocity (92);
    p.setStrum (0);
    p.setVoiceLeading (false);

    const auto lib = casal::factoryLibrary();
    casal::AuditionQueue q;
    casal::Audition aud;
    aud.prepare (q);

    // Audition C major triad (degree 0, Auto) while stopped.
    q.push (casal::buildChordAudition (p, lib->shapes, 0, 0, p.getChannel()));

    std::vector<casal::Event> log;
    std::array<casal::Event, casal::Audition::kMaxEvents> buf {};

    int n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 3);
    CHECK (aud.isSounding());
    for (int i = 0; i < n; ++i)
    {
        CHECK (buf[(size_t) i].on);
        CHECK (buf[(size_t) i].channel == 3);
        CHECK (buf[(size_t) i].velocity == 92);
        log.push_back (buf[(size_t) i]);
    }

    // Holding: next block emits nothing while button stays down.
    n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 0);
    CHECK (aud.isSounding());

    // Release: emits paired noteOff on the exact same channel.
    q.pushStop();
    n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 3);
    CHECK (! aud.isSounding());
    for (int i = 0; i < n; ++i)
    {
        CHECK (! buf[(size_t) i].on);
        CHECK (buf[(size_t) i].channel == 3);
        log.push_back (buf[(size_t) i]);
    }

    assertAllPaired (log);
}

TEST (casal_audition_play_transition_cuts_cleanly_and_blocks_new_triggers)
{
    const auto lib = casal::factoryLibrary();
    casal::Pattern p;
    p.load (casal::Pattern::newSongSnapshot());
    p.setChannel (5);
    p.setStrum (0);

    casal::AuditionQueue q;
    casal::Audition aud;
    aud.prepare (q);

    std::vector<casal::Event> log;
    std::array<casal::Event, casal::Audition::kMaxEvents> buf {};

    q.push (casal::buildChordAudition (p, lib->shapes, 0, 0, 5));
    int n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 3);
    for (int i = 0; i < n; ++i)
        log.push_back (buf[(size_t) i]);

    // Transport starts playing (allowAudition = false): immediately flushes noteOffs at sample 0.
    n = aud.process (q, false, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 3);
    CHECK (! aud.isSounding());
    for (int i = 0; i < n; ++i)
    {
        CHECK (! buf[(size_t) i].on);
        CHECK (buf[(size_t) i].sample == 0);
        CHECK (buf[(size_t) i].channel == 5);
        log.push_back (buf[(size_t) i]);
    }

    // Triggering while playing emits nothing and does not stay pending for later Stop.
    q.push (casal::buildChordAudition (p, lib->shapes, 3, 0, 5));
    n = aud.process (q, false, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 0);
    n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 0);

    assertAllPaired (log);
}

TEST (casal_audition_consecutive_chords_and_channel_change_stay_paired)
{
    const auto lib = casal::factoryLibrary();
    casal::Pattern p;
    p.load (casal::Pattern::newSongSnapshot());
    p.setStrum (0);

    casal::AuditionQueue q;
    casal::Audition aud;
    aud.prepare (q);

    std::vector<casal::Event> log;
    std::array<casal::Event, casal::Audition::kMaxEvents> buf {};

    // First chord on channel 2.
    q.push (casal::buildChordAudition (p, lib->shapes, 0, 0, 2));
    int n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 3);
    for (int i = 0; i < n; ++i)
        log.push_back (buf[(size_t) i]);

    // Second chord immediately on channel 9 without explicit stop: noteOffs must go to ch 2 before noteOns on ch 9.
    q.push (casal::buildChordAudition (p, lib->shapes, 4, 0, 9));
    n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 6);
    CHECK (! buf[0].on && buf[0].channel == 2);
    CHECK (! buf[1].on && buf[1].channel == 2);
    CHECK (! buf[2].on && buf[2].channel == 2);
    CHECK (buf[3].on && buf[3].channel == 9);
    CHECK (buf[4].on && buf[4].channel == 9);
    CHECK (buf[5].on && buf[5].channel == 9);
    for (int i = 0; i < n; ++i)
        log.push_back (buf[(size_t) i]);

    q.pushStop();
    n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 3);
    for (int i = 0; i < n; ++i)
        log.push_back (buf[(size_t) i]);

    assertAllPaired (log);
}

TEST (casal_audition_strum_delays_and_early_stop_never_emit_stray_noteoff)
{
    casal::ChordShapes shapes;
    shapes.strums.size = 1;
    shapes.strums.order[0] = casal::StrumUp;
    shapes.strums.offsetMs[0] = { 0, 20, 40, 60, 80, 100, 120, 140 };
    shapes.strums.velocity[0] = { 0, -4, -8, 0, 0, 0, 0, 0 };

    casal::Pattern p;
    p.load (casal::Pattern::newSongSnapshot());
    p.setRoot (0);
    p.setMode (0); // Major
    p.setRegister (48, 72);
    p.setVelocity (100);
    p.setStrum (1); // first strum entry
    p.setVoiceLeading (false);

    const auto req = casal::buildChordAudition (p, shapes, 0, 0, 1);
    CHECK (req.count == 3);
    CHECK (req.note[0] >= 48 && req.note[2] <= 72);
    CHECK (req.delayMs[0] == 0 && req.delayMs[1] == 20 && req.delayMs[2] == 40);
    CHECK (req.velocity[0] == 100 && req.velocity[1] == 96 && req.velocity[2] == 92);

    casal::AuditionQueue q;
    casal::Audition aud;
    aud.prepare (q);

    std::vector<casal::Event> log;
    std::array<casal::Event, casal::Audition::kMaxEvents> buf {};

    // At 48 kHz: 20 ms = 960 samples, 40 ms = 1920 samples.
    // Block 1 (512 samples): only note 0 fires; notes 1 and 2 remain pending.
    q.push (req);
    int n = aud.process (q, true, 48000.0, 512, buf.data(), (int) buf.size());
    CHECK (n == 1 && buf[0].on && buf[0].sample == 0);
    CHECK (aud.hasPending());
    log.push_back (buf[0]);

    // Block 2 (512 samples, total 1024): note 1 fires at sample 960 - 512 = 448; note 2 still pending.
    n = aud.process (q, true, 48000.0, 512, buf.data(), (int) buf.size());
    CHECK (n == 1 && buf[0].on && buf[0].sample == 448);
    CHECK (aud.hasPending());
    log.push_back (buf[0]);

    // Stop BEFORE note 2 ever fires: only 2 noteOffs (for notes 0 and 1), zero stray noteOff for note 2.
    q.pushStop();
    n = aud.process (q, true, 48000.0, 512, buf.data(), (int) buf.size());
    CHECK (n == 2);
    CHECK (! aud.isSounding() && ! aud.hasPending());
    for (int i = 0; i < n; ++i)
    {
        CHECK (! buf[(size_t) i].on);
        log.push_back (buf[(size_t) i]);
    }

    assertAllPaired (log);
}

TEST (casal_audition_single_note_and_overflow_stop_fallback)
{
    casal::AuditionQueue q;
    casal::Audition aud;
    aud.prepare (q);

    std::vector<casal::Event> log;
    std::array<casal::Event, casal::Audition::kMaxEvents> buf {};

    q.push (casal::buildNoteAudition (60, 110, 4));
    int n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 1 && buf[0].on && buf[0].note == 60 && buf[0].velocity == 110 && buf[0].channel == 4);
    log.push_back (buf[0]);

    // Fill the entire SPSC queue and then push a stop: overflowStopGen must still guarantee noteOff.
    for (int i = 0; i < 40; ++i)
        q.push (casal::buildNoteAudition (62, 100, 4));
    q.pushStop();

    n = aud.process (q, true, 48000.0, 256, buf.data(), (int) buf.size());
    CHECK (n == 1 && ! buf[0].on && buf[0].note == 60 && buf[0].channel == 4);
    CHECK (! aud.isSounding());
    log.push_back (buf[0]);

    assertAllPaired (log);
}
