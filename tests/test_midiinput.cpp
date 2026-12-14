#include "check.h"

#include "Audition.h"
#include "MidiInput.h"

#include <vector>

using namespace trado;
using namespace trado::midiin;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0, kSD = 1, kCH = 4, kOH = 5;

InEvent on (int note, int vel = 100, int ch = 1, int offset = 0) { return { offset, ch, note, vel, true }; }
InEvent off (int note, int ch = 1, int offset = 0) { return { offset, ch, note, 0, false }; }

struct Abs
{
    long long sample;
    int voice, note;
    bool on;
    int velocity;
};

/** The per-block steps of TradoProcessor::processBlock for the input (minus JUCE), logging absolute events. */
struct Rig
{
    Pattern pattern;
    Scheduler sched;
    Audition audition;
    Audition::Requests req;
    Audition::Output out;
    EventList list;
    Router router;
    PadList pads;
    std::vector<Abs> log;
    long long pos = 0;
    double bpm = 120.0;

    Rig()
    {
        pattern.setInputBase (0); // the tests write the control notes as offsets 0..46
        sched.prepare (kSr);
        audition.prepare (kSr);
    }

    void block (int n, const std::vector<InEvent>& in = {}, bool playing = false, double ppq = 0.0)
    {
        pads.count = 0;

        for (const auto& e : in)
            router.handle (e, pattern, pads);

        Transport t { playing, ppq, bpm };
        t = router.shift (t, n * bpm / 60.0 / kSr);

        audition.process (req, pattern, sched, n, out);

        for (int i = 0; i < pads.count; ++i)
        {
            const auto& h = pads.hits[static_cast<std::size_t> (i)];
            audition.trigger (h.voice, h.velocity, h.offset, padLengthSamples (pattern, h.voice, bpm, kSr), pattern, sched, n, out);
        }

        sched.process (pattern, t, n, list);

        for (const EventList* l : { &out.notes, &list })
            for (int i = 0; i < l->count; ++i)
            {
                const auto& e = l->events[static_cast<std::size_t> (i)];
                log.push_back ({ pos + e.offset, e.voice, e.note, e.isNoteOn, e.velocity });
            }

        pos += n;
    }

    int count (int voice, bool isOn) const
    {
        int c = 0;

        for (const auto& e : log)
            c += e.voice == voice && e.on == isOn ? 1 : 0;

        return c;
    }
};
} // namespace

TEST (midiin_constants_follow_the_voice_table)
{
    CHECK (kControlCount == kMuteCount + 1 + kNumPatterns);
    CHECK (kControlCount == 47); // 0-13 mute, 14 reset, 15-46 part 1..32
    CHECK (kReset == 14 && kPatternFirst == 15 && kNumPatterns == 32);
    CHECK (kMaxBase + kControlCount - 1 == 127 && kMaxBase == 81);
    for (const auto& v : kVoices) // the default block sits above every default pad, so no part note is shadowed by a pad
        CHECK (kDefaultBase > v.note && kDefaultBase + kControlCount - 1 <= 127);
    CHECK (isValidBase (0) && isValidBase (kMaxBase) && ! isValidBase (kMaxBase + 1) && ! isValidBase (-1));
    CHECK (isValidChannel (0) && isValidChannel (16) && ! isValidChannel (17) && ! isValidChannel (-1));
}

TEST (midiin_settings_defaults_and_validation)
{
    Pattern p;
    CHECK (p.getInputEnabled() && p.getInputChannel() == kOmni && p.getInputBase() == kDefaultBase);
    CHECK (p.setInputChannel (16) && p.getInputChannel() == 16 && p.setInputChannel (0) && p.getInputChannel() == 0);
    CHECK (! p.setInputChannel (17) && ! p.setInputChannel (-1) && p.getInputChannel() == 0);
    CHECK (p.setInputBase (kMaxBase) && p.getInputBase() == kMaxBase);
    CHECK (! p.setInputBase (kMaxBase + 1) && ! p.setInputBase (-1) && p.getInputBase() == kMaxBase);
    p.setInputEnabled (false);
    CHECK (! p.getInputEnabled());
}

TEST (midiin_control_actions_map_the_block_from_the_base_note)
{
    CHECK (controlAction (0, 0).kind == Kind::mute && controlAction (0, 0).index == 0);
    CHECK (controlAction (13, 0).kind == Kind::mute && controlAction (13, 0).index == 13);
    CHECK (controlAction (14, 0).kind == Kind::reset);
    CHECK (controlAction (15, 0).kind == Kind::pattern && controlAction (15, 0).index == 0);
    CHECK (controlAction (46, 0).kind == Kind::pattern && controlAction (46, 0).index == 31);
    CHECK (controlAction (47, 0).kind == Kind::transpose && controlAction (47, 0).index == -1); // the two notes after the block
    CHECK (controlAction (48, 0).kind == Kind::transpose && controlAction (48, 0).index == 1);
    CHECK (controlAction (49, 0).kind == Kind::none);
    CHECK (controlAction (59, 60).kind == Kind::none);
    CHECK (controlAction (60, 60).kind == Kind::mute && controlAction (74, 60).kind == Kind::reset);
    CHECK (controlAction (106, 60).kind == Kind::pattern && controlAction (106, 60).index == 31 && controlAction (107, 60).kind == Kind::transpose && controlAction (109, 60).kind == Kind::none);
}

TEST (midiin_a_track_note_is_a_pad_with_the_received_velocity)
{
    Pattern p;
    Router r;
    PadList pads;
    CHECK (r.handle (on (36, 77, 1, 123), p, pads));
    CHECK (pads.count == 1 && pads.hits[0].voice == kBD && pads.hits[0].velocity == 77 && pads.hits[0].offset == 123);

    pads.count = 0;
    CHECK (r.handle (on (38, 500), p, pads) && pads.hits[0].voice == kSD && pads.hits[0].velocity == 127); // clamped
    pads.count = 0;
    CHECK (r.handle (on (38, 0), p, pads) && pads.hits[0].velocity == 1);

    // A noteOff of a pad is swallowed and fires nothing.
    pads.count = 0;
    CHECK (r.handle (off (36), p, pads) && pads.count == 0);

    // It follows the track's CURRENT note, and several tracks sharing a note all fire.
    p.setNote (kBD, 60);
    p.setNote (kSD, 60);
    pads.count = 0;
    CHECK (r.handle (on (60), p, pads) && pads.count == 2 && pads.hits[0].voice == kBD && pads.hits[1].voice == kSD);
    pads.count = 0;
    CHECK (r.handle (on (36), p, pads) == false && pads.count == 0); // 36 belongs to nobody now and is not a control note
}

TEST (midiin_pad_wins_over_a_control_note_on_the_same_pitch)
{
    Pattern p;
    p.setInputBase (36 - 3); // mute of track 4 sits on 39... and the pad notes 36..51 overlap the block
    Router r;
    PadList pads;
    CHECK (r.handle (on (39), p, pads)); // CP's note
    CHECK (pads.count == 1 && pads.hits[0].voice == 3 && ! p.getMute (3));
}

TEST (midiin_mute_pattern_and_reset_notes_act_on_noteOn_only)
{
    Pattern p;
    p.setInputBase (0);
    p.setNumParts (kNumPatterns);
    Router r;
    PadList pads;

    CHECK (r.handle (on (3), p, pads) && p.getMute (3));
    CHECK (r.handle (off (3), p, pads) && p.getMute (3));
    CHECK (r.handle (on (3), p, pads) && ! p.getMute (3)); // toggles back
    CHECK (r.handle (on (16), p, pads) && p.getSelectedPattern() == 1);
    CHECK (r.handle (on (35), p, pads) && p.getSelectedPattern() == 20); // notes 36.. are pads: they win over a control note
    CHECK (r.handle (off (15), p, pads) && p.getSelectedPattern() == 20);
    CHECK (pads.count == 0);
    CHECK (r.handle (on (0), p, pads) && p.getMute (0));
    CHECK (r.handle (on (47), p, pads) && pads.count == 1); // 47 is Tom LM's pad, not the end of the block
    pads.count = 0;
}

TEST (midiin_the_default_block_reaches_all_32_parts_and_stays_clear_of_the_pads)
{
    Pattern p;
    p.setNumParts (kNumPatterns);
    Router r;
    PadList pads;
    const int base = p.getInputBase();

    for (int part = 0; part < kNumPatterns; ++part)
    {
        CHECK (r.handle (on (base + kPatternFirst + part), p, pads) && p.getSelectedPattern() == part);
        CHECK (pads.count == 0);
    }

    CHECK (r.handle (on (base + kReset), p, pads) && ! r.handle (on (base + kBlockCount), p, pads)); // the block ends two notes after the parts: transpose -1 / +1
    CHECK (r.handle (on (base + 2), p, pads) && p.getMute (2));
}

TEST (midiin_channel_filter_and_disable)
{
    Pattern p;
    p.setInputBase (0);
    Router r;
    PadList pads;

    p.setInputChannel (5);
    CHECK (! r.handle (on (36, 100, 4), p, pads) && pads.count == 0);
    CHECK (r.handle (on (36, 100, 5), p, pads) && pads.count == 1);
    CHECK (! r.handle (on (0, 100, 6), p, pads) && ! p.getMute (0));
    CHECK (r.handle (on (0, 100, 5), p, pads) && p.getMute (0));

    p.setInputChannel (kOmni);
    pads.count = 0;
    CHECK (r.handle (on (36, 100, 16), p, pads) && pads.count == 1);

    p.setInputEnabled (false);
    pads.count = 0;
    CHECK (! r.handle (on (36), p, pads) && ! r.handle (on (1), p, pads) && pads.count == 0 && ! p.getMute (1));
}

TEST (midiin_pad_list_drops_the_surplus_without_overflow)
{
    Pattern p;
    Router r;
    PadList pads;

    for (int i = 0; i < PadList::kCapacity + 50; ++i)
        r.handle (on (36), p, pads);

    CHECK (pads.count == PadList::kCapacity);
}

TEST (midiin_pad_length_follows_rate_and_note_length)
{
    Pattern p;
    // 1/16 at 120 bpm = 0.125 s = 6000 samples; 50 % of it.
    CHECK (padLengthSamples (p, kBD, 120.0, kSr) == 3000);
    p.setNoteLength (100);
    CHECK (padLengthSamples (p, kBD, 120.0, kSr) == 6000);
    p.setTrackNoteLength (kBD, 10);
    CHECK (padLengthSamples (p, kBD, 120.0, kSr) == 600);
    CHECK (padLengthSamples (p, kSD, 120.0, kSr) == 6000);
    CHECK (padLengthSamples (p, kSD, 60.0, kSr) == 12000);
    CHECK (padLengthSamples (p, kSD, 0.0, kSr) == 6000);       // unknown tempo: 120
    CHECK (padLengthSamples (p, kSD, 1.0e9, kSr) == 6000);
    CHECK (padLengthSamples (p, kSD, 120.0, 0.0) == 1);        // never below one sample
}

// --- Audition::trigger -----------------------------------------------------------------------------------

TEST (pad_note_sounds_at_its_offset_and_stops_after_the_note_length)
{
    Rig r;
    r.block (512, { on (36, 90, 1, 100) });

    for (int i = 0; i < 10; ++i)
        r.block (512);

    CHECK (r.log.size() == 2);
    CHECK (r.log[0].on && r.log[0].sample == 100 && r.log[0].note == 36 && r.log[0].velocity == 90);
    CHECK (! r.log[1].on && r.log[1].sample == 100 + 3000 && r.log[1].note == 36);
}

TEST (pad_note_off_inside_the_same_block_when_the_length_is_short)
{
    Rig r;
    r.pattern.setTrackNoteLength (kBD, 10); // 600 samples
    r.block (4096, { on (36, 100, 1, 1000) });
    CHECK (r.log.size() == 2 && r.log[0].sample == 1000 && r.log[1].sample == 1600 && ! r.log[1].on);

    r.block (4096);
    CHECK (r.log.size() == 2); // no second noteOff in the next block
}

TEST (pad_velocity_is_scaled_by_the_track_level_and_clamped)
{
    Rig r;
    r.pattern.setLevel (kBD, 50);
    r.pattern.setLevel (kSD, 150);
    r.block (512, { on (36, 80), on (38, 100, 1, 1) });
    CHECK (r.log.size() == 2 && r.log[0].velocity == 40 && r.log[1].velocity == 127);

    Rig z;
    z.pattern.setLevel (kBD, 0);
    z.block (512, { on (36, 80) });
    CHECK (z.log[0].velocity == 1); // never 0: that would be a noteOff
}

TEST (pad_ignores_mute_solo_and_the_transport)
{
    Rig r;
    r.pattern.setMute (kBD, true);
    r.pattern.setSolo (kSD, true);
    r.block (512, { on (36), on (51, 100, 1, 5) }, false);
    CHECK (r.count (kBD, true) == 1 && r.count (13, true) == 1);
}

TEST (pad_retrigger_cuts_the_previous_note_at_the_new_offset)
{
    Rig r;
    r.block (512, { on (36, 100, 1, 10), on (36, 100, 1, 200) });
    // on@10, off@200, on@200 (off first at the same offset), off pending
    CHECK (r.log.size() == 3);
    CHECK (r.log[0].on && r.log[0].sample == 10);
    CHECK (! r.log[1].on && r.log[1].sample == 200 && r.log[2].on && r.log[2].sample == 200);

    for (int i = 0; i < 10; ++i)
        r.block (512);

    CHECK (r.log.size() == 4 && ! r.log[3].on && r.log[3].sample == 200 + 3000);
}

TEST (pad_retrigger_inside_a_block_where_the_first_noteoff_was_already_placed)
{
    Rig r;
    r.pattern.setTrackNoteLength (kBD, 10); // 600 samples
    r.block (4096, { on (36, 100, 1, 1000), on (36, 100, 1, 1200) });
    // The first noteOff (1600) moves up to 1200; the second note ends at 1800.
    CHECK (r.log.size() == 4);
    CHECK (r.log[0].on && r.log[0].sample == 1000);
    CHECK (! r.log[1].on && r.log[1].sample == 1200);
    CHECK (r.log[2].on && r.log[2].sample == 1200);
    CHECK (! r.log[3].on && r.log[3].sample == 1800);
}

TEST (pad_choke_cuts_the_other_track_of_the_group_at_the_pad_offset)
{
    Rig r; // CH and OH share group 1 by default
    r.block (512, { on (46, 100, 1, 0) });  // OH
    r.block (512, { on (42, 100, 1, 300) }); // CH: cuts the open hat
    CHECK (r.count (kOH, true) == 1 && r.count (kOH, false) == 1 && r.count (kCH, true) == 1);

    long long ohOff = -1, chOn = -1;

    for (const auto& e : r.log)
    {
        if (e.voice == kOH && ! e.on)
            ohOff = e.sample;

        if (e.voice == kCH && e.on)
            chOn = e.sample;
    }

    CHECK (ohOff == 512 + 300 && chOn == 512 + 300);
}

TEST (pad_cuts_a_sequencer_note_that_is_still_pending_without_extending_it)
{
    Rig r;
    r.pattern.set (kBD, 0, true);
    r.pattern.setNoteLength (100);
    // Step 0 at ppq 0 plays a BD whose noteOff is due 6000 samples later; a pad at offset 300 of the next block cuts it there.
    r.block (512, {}, true, 0.0);
    CHECK (r.count (kBD, true) == 1 && r.count (kBD, false) == 0);
    r.block (512, { on (36, 100, 1, 300) }, true, 512 * 120.0 / 60.0 / kSr);
    long long off = -1;

    for (const auto& e : r.log)
        if (e.voice == kBD && ! e.on && off < 0)
            off = e.sample;

    CHECK (off == 512 + 300);
}

TEST (pad_hits_at_any_block_size_leave_no_orphan_note_off)
{
    for (const int n : { 1, 7, 64, 480, 4096 })
    {
        Rig r;
        r.pattern.setNoteLength (100);

        for (int b = 0; b < 60000 / n + 10; ++b)
        {
            std::vector<InEvent> in;

            if (b % 5 == 0 && b < 40000 / n)
                in.push_back (on (36 + (b % 3) * 2, 100, 1, (b * 3) % n));

            r.block (n, in);
        }

        // Every note is closed exactly once, and never before it opens.
        std::array<int, 128> open {};

        for (const auto& e : r.log)
        {
            open[static_cast<std::size_t> (e.note)] += e.on ? 1 : -1;
            CHECK (open[static_cast<std::size_t> (e.note)] >= 0 && open[static_cast<std::size_t> (e.note)] <= 1);
        }

        for (int v : open)
            CHECK (v == 0);
    }
}

// --- Reset (PhaseShift) ---------------------------------------------------------------------------------

TEST (phase_shift_is_the_identity_until_a_reset_is_asked_for)
{
    PhaseShift s;
    const auto t = s.apply ({ true, 12.5, 120.0 }, 0.02);
    CHECK (t.ppq == 12.5 && s.getOrigin() == 0.0);
}

TEST (phase_shift_reset_moves_the_origin_to_the_start_of_the_current_block)
{
    PhaseShift s;
    s.apply ({ true, 10.0, 120.0 }, 0.02);
    s.requestReset();
    const auto t = s.apply ({ true, 10.02, 120.0 }, 0.02);
    CHECK (t.ppq == 0.0 && s.getOrigin() == 10.02); // the block being processed when the reset was asked for starts at 0
    CHECK (s.apply ({ true, 10.04, 120.0 }, 0.02).ppq > 0.0199 && s.apply ({ true, 10.06, 120.0 }, 0.02).ppq < 0.0401);
}

TEST (phase_shift_is_dropped_when_the_host_stops_or_jumps)
{
    PhaseShift s;
    s.apply ({ true, 10.0, 120.0 }, 0.02);
    s.requestReset();
    s.apply ({ true, 10.02, 120.0 }, 0.02);
    CHECK (s.apply ({ true, 99.0, 120.0 }, 0.02).ppq == 99.0); // locate
    s.requestReset();
    s.apply ({ true, 99.02, 120.0 }, 0.02);
    s.apply ({ false, 99.04, 120.0 }, 0.02); // stop
    CHECK (s.apply ({ true, 99.06, 120.0 }, 0.02).ppq == 99.06);
    s.requestReset();
    s.apply ({ false, 1.0, 120.0 }, 0.02); // a reset asked for while stopped is forgotten
    CHECK (s.apply ({ true, 2.0, 120.0 }, 0.02).ppq == 2.0);
}

TEST (reset_note_restarts_the_pattern_at_step_zero)
{
    Rig r;
    r.pattern.set (kBD, 0, true); // only step 0
    const int n = 512;
    const double per = n * 120.0 / 60.0 / kSr;
    double ppq = 0.0;

    // Play 1.3 beats in: step 0 of the first lap sounded once at the start, nothing since.
    for (; ppq < 1.3; ppq += per)
        r.block (n, {}, true, ppq);

    CHECK (r.count (kBD, true) == 1);
    const long long before = r.pos;

    r.block (n, { on (14) }, true, ppq); // the reset note arrives: it takes effect at the start of this very block
    ppq += per;

    long long second = -1;

    for (const auto& e : r.log)
        if (e.voice == kBD && e.on)
            second = e.sample;

    CHECK (r.count (kBD, true) == 2);
    CHECK (second == before); // step 0 starts at the first sample of the block in which the reset note arrived

    // And the grid keeps its own clock from there: the next step 0 is one lap (16 steps = 4 beats) later.
    for (int i = 0; i < 1000 && r.count (kBD, true) < 3; ++i, ppq += per)
        r.block (n, {}, true, ppq);

    CHECK (r.count (kBD, true) == 3);
    long long third = -1;

    for (const auto& e : r.log)
        if (e.voice == kBD && e.on)
            third = e.sample;

    CHECK (std::abs (third - second - static_cast<long long> (4.0 * 60.0 / 120.0 * kSr)) <= 1);
}

TEST (midiin_a_part_that_does_not_exist_is_not_selected)
{
    Pattern p;
    Router r;
    PadList pads;
    const int base = p.getInputBase();
    CHECK (p.getNumParts() == kDefaultParts);

    CHECK (r.handle (on (base + kPatternFirst + 2), p, pads) && p.getSelectedPattern() == 2);
    CHECK (r.handle (on (base + kPatternFirst + kDefaultParts), p, pads) && p.getSelectedPattern() == 2); // swallowed, ignored
    p.setNumParts (kDefaultParts + 1);
    CHECK (r.handle (on (base + kPatternFirst + kDefaultParts), p, pads) && p.getSelectedPattern() == kDefaultParts);
}

TEST (midiin_the_two_notes_after_the_block_transpose_by_a_semitone_and_clamp)
{
    CHECK (kControlCount == 47 && kTransposeDown == 47 && kTransposeUp == 48 && kBlockCount == 49); // the block itself did not move
    CHECK (kMaxBase == 81 && kMaxBase + kBlockCount - 1 > 127);                                      // a base of 80 or 81 cuts them off

    Pattern p;
    Router r;
    PadList pads;
    const int base = p.getInputBase();
    CHECK (base + kBlockCount - 1 <= 127 && p.getTranspose() == 0);

    CHECK (controlAction (base + kTransposeUp, base).kind == Kind::transpose && controlAction (base + kTransposeUp, base).index == 1);
    CHECK (controlAction (base + kTransposeDown, base).kind == Kind::transpose && controlAction (base + kTransposeDown, base).index == -1);
    CHECK (controlAction (base + kBlockCount, base).kind == Kind::none);
    CHECK (controlAction (base + kControlCount - 1, base).kind == Kind::pattern);

    CHECK (r.handle (on (base + kTransposeUp), p, pads) && p.getTranspose() == 1);
    CHECK (r.handle (on (base + kTransposeUp), p, pads) && p.getTranspose() == 2);
    CHECK (r.handle (on (base + kTransposeDown), p, pads) && p.getTranspose() == 1);
    CHECK (r.handle (off (base + kTransposeDown), p, pads) && p.getTranspose() == 1); // the release does nothing
    CHECK (pads.count == 0);

    for (int i = 0; i < 40; ++i)
        r.handle (on (base + kTransposeUp), p, pads);

    CHECK (p.getTranspose() == kMaxTranspose); // clamped, not wrapped

    for (int i = 0; i < 80; ++i)
        r.handle (on (base + kTransposeDown), p, pads);

    CHECK (p.getTranspose() == -kMaxTranspose);

    // A pad on the same pitch wins, as for the rest of the block; and with the input off nothing changes.
    p.setTranspose (0);
    p.setInputBase (p.getNote (0) - kTransposeUp);
    CHECK (r.handle (on (p.getNote (0)), p, pads) && p.getTranspose() == 0 && pads.count == 1);
    p.setInputBase (base);
    p.setInputEnabled (false);
    CHECK (! r.handle (on (base + kTransposeUp), p, pads) && p.getTranspose() == 0);
    p.setTranspose (1000);
    CHECK (p.getTranspose() == kMaxTranspose);
}
