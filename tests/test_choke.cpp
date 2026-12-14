#include "check.h"

#include "Audition.h"

#include <vector>

// Choke groups. 120 bpm @ 48 kHz: 1/16 step = 6000 samples, its note lasts 3000; a 1/4 step = 24000, note 12000.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0, kSD = 1, kCH = 4, kOH = 5;
constexpr int kBDNote = 36, kCHNote = 42, kOHNote = 46;
constexpr long long kBeat = 24000;

struct Abs
{
    long long sample;
    int note;
    bool on;
};

struct Rig
{
    Scheduler sched;
    Audition audition;
    Pattern pattern;
    Audition::Requests req;
    Audition::Output auditionOut;
    EventList list;
    std::vector<Abs> log;
    long long pos = 0;

    Rig()
    {
        sched.prepare (kSr);
        audition.prepare (kSr);
    }

    void run (double ppq, int n, bool playing = true)
    {
        audition.process (req, pattern, sched, n, auditionOut);
        sched.process (pattern, { playing, ppq, 120.0 }, n, list);

        for (const EventList* l : { &auditionOut.notes, &list })
            for (int i = 0; i < l->count; ++i)
            {
                const auto& e = l->events[static_cast<std::size_t> (i)];
                log.push_back ({ pos + e.offset, e.note, e.isNoteOn });
            }

        pos += n;
    }

    /** Plays `beats` quarter notes from ppq 0 in blocks of `block` samples. */
    void play (double beats, int block = 512)
    {
        const long long total = static_cast<long long> (beats * kBeat);

        for (long long done = 0; done < total; done += block)
            run (static_cast<double> (done) / kBeat, static_cast<int> (std::min<long long> (block, total - done)));
    }

    std::vector<std::size_t> indices (int note, bool on) const
    {
        std::vector<std::size_t> v;

        for (std::size_t i = 0; i < log.size(); ++i)
            if (log[i].note == note && log[i].on == on)
                v.push_back (i);

        return v;
    }
};

/** OH plays once at step 0 of a 1/4 track (so it is still sounding until sample 12000 unless something cuts it). */
void longOpenHat (Pattern& p)
{
    p.setTrackRate (kOH, 0);
    p.set (kOH, 0, true);
}

void longClosedHat (Pattern& p)
{
    p.setTrackRate (kCH, 0);
    p.set (kCH, 0, true);
}

/** Per note, noteOns and noteOffs must alternate strictly, starting with a noteOn, and end balanced. */
bool noOrphansOrDoubles (const std::vector<Abs>& log)
{
    std::vector<int> sounding (128, 0);

    for (const auto& e : log)
    {
        auto& s = sounding[static_cast<std::size_t> (e.note)];

        if (e.on == (s == 1))
            return false; // noteOn while sounding, or noteOff while silent

        s = e.on ? 1 : 0;
    }

    for (int s : sounding)
        if (s != 0)
            return false;

    return true;
}
} // namespace

TEST (choke_closed_hat_cuts_the_open_hat_before_its_note_on_at_the_same_offset)
{
    Rig r;
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true); // 6000
    r.run (0.0, 8000);

    const auto ohOff = r.indices (kOHNote, false), chOn = r.indices (kCHNote, true);
    CHECK (ohOff.size() == 1 && chOn.size() == 1);
    CHECK (r.log[ohOff[0]].sample == 6000 && r.log[chOn[0]].sample == 6000);
    CHECK (ohOff[0] < chOn[0]); // noteOff first
}

TEST (choke_open_hat_cuts_the_closed_hat_too)
{
    Rig r;
    longClosedHat (r.pattern);
    r.pattern.setTrackRate (kOH, 2);
    r.pattern.set (kOH, 1, true);
    r.run (0.0, 8000);

    const auto chOff = r.indices (kCHNote, false), ohOn = r.indices (kOHNote, true);
    CHECK (chOff.size() == 1 && ohOn.size() == 1);
    CHECK (r.log[chOff[0]].sample == 6000 && r.log[ohOn[0]].sample == 6000 && chOff[0] < ohOn[0]);
}

TEST (choke_does_not_touch_tracks_outside_the_group)
{
    Rig r;
    r.pattern.setTrackRate (kBD, 0);
    r.pattern.set (kBD, 0, true); // BD sounds until 12000
    r.pattern.set (kCH, 1, true); // CH at 6000
    r.run (0.0, 14000);

    const auto bdOff = r.indices (kBDNote, false);
    CHECK (bdOff.size() == 1 && r.log[bdOff[0]].sample == 12000);

    // Same with the hats in different groups.
    Rig q;
    longOpenHat (q.pattern);
    q.pattern.set (kCH, 1, true);
    q.pattern.setChoke (kCH, 2);
    q.run (0.0, 14000);
    CHECK (q.indices (kOHNote, false).size() == 1 && q.log[q.indices (kOHNote, false)[0]].sample == 12000);
}

TEST (choke_groups_can_be_assigned_to_any_tracks)
{
    Rig r;
    r.pattern.setChoke (kBD, 3);
    r.pattern.setChoke (kSD, 3);
    r.pattern.setTrackRate (kBD, 0);
    r.pattern.set (kBD, 0, true);
    r.pattern.set (kSD, 1, true);
    r.run (0.0, 8000);
    CHECK (r.log[r.indices (kBDNote, false)[0]].sample == 6000);
}

TEST (choke_works_when_the_blocks_are_small_and_the_cut_falls_in_a_later_block)
{
    Rig r;
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.play (0.5, 100);

    const auto ohOff = r.indices (kOHNote, false);
    CHECK (ohOff.size() == 1 && r.log[ohOff[0]].sample == 6000);
    CHECK (r.log[r.indices (kCHNote, true)[0]].sample == 6000);
    CHECK (r.indices (kOHNote, false).size() == 1); // the natural noteOff at 12000 never comes: the pending note was cleared
}

TEST (choke_uses_the_swing_delayed_time_of_the_choking_note)
{
    Rig r;
    r.pattern.setSwing (75); // odd steps are late by half a step = 3000
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.play (0.5, 333);

    const auto ohOff = r.indices (kOHNote, false);
    CHECK (ohOff.size() == 1 && r.log[ohOff[0]].sample == 9000);
    CHECK (r.log[r.indices (kCHNote, true)[0]].sample == 9000);
}

TEST (choke_uses_the_humanize_delayed_time_of_the_choking_note)
{
    Rig r;
    r.pattern.setHumanizeTiming (20);
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.play (0.5, 64);

    const auto chOn = r.indices (kCHNote, true), ohOff = r.indices (kOHNote, false);
    CHECK (chOn.size() == 1 && ohOff.size() == 1);
    CHECK (r.log[chOn[0]].sample >= 6000);
    CHECK (r.log[ohOff[0]].sample == r.log[chOn[0]].sample && ohOff[0] < chOn[0]);
}

TEST (choke_every_note_repeat_part_cuts)
{
    Rig r;
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.pattern.setRepeat (kCH, 1, 2); // parts at 6000 and 9000
    r.run (0.0, 11000);

    CHECK (r.indices (kCHNote, true).size() == 2);
    const auto ohOff = r.indices (kOHNote, false);
    CHECK (ohOff.size() == 1 && r.log[ohOff[0]].sample == 6000);
    CHECK (noOrphansOrDoubles (r.log));
}

TEST (choke_a_muted_track_does_not_choke_and_solo_follows_the_same_rule)
{
    Rig r;
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.pattern.setMute (kCH, true);
    r.run (0.0, 14000);
    CHECK (r.indices (kCHNote, true).empty());
    CHECK (r.indices (kOHNote, false).size() == 1 && r.log[r.indices (kOHNote, false)[0]].sample == 12000);

    Rig s;
    longOpenHat (s.pattern);
    s.pattern.set (kCH, 1, true);
    s.pattern.setSolo (kOH, true); // CH is not audible
    s.run (0.0, 14000);
    CHECK (s.indices (kCHNote, true).empty() && s.log[s.indices (kOHNote, false)[0]].sample == 12000);
}

TEST (choke_a_hidden_track_still_chokes)
{
    Rig r;
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.pattern.setHidden (kCH, true);
    r.run (0.0, 8000);
    CHECK (r.log[r.indices (kOHNote, false)[0]].sample == 6000);
}

TEST (choke_two_notes_on_the_same_sample_leave_one_note_and_no_hanging_off)
{
    Rig r;
    r.pattern.set (kCH, 0, true);
    r.pattern.set (kOH, 0, true); // both at 0: the later track (OH) wins
    r.run (0.0, 4000);

    CHECK (r.indices (kCHNote, true).empty() && r.indices (kCHNote, false).empty());
    CHECK (r.indices (kOHNote, true).size() == 1 && r.indices (kOHNote, false).size() == 1);
    CHECK (noOrphansOrDoubles (r.log));
}

TEST (choke_stop_and_jump_flush_leave_no_orphan_or_double_note_offs)
{
    Rig r;
    longOpenHat (r.pattern);
    r.pattern.set (kCH, 1, true);
    r.run (0.0, 6500);       // the cut happened, CH is sounding
    r.run (0.5, 100, false); // stop
    CHECK (noOrphansOrDoubles (r.log));

    Rig j;
    longOpenHat (j.pattern);
    j.pattern.set (kCH, 1, true);
    j.run (0.0, 6500);
    j.run (3.0, 100);          // locate: flush
    j.run (3.0 + 100.0 / kBeat, 100, false);
    CHECK (noOrphansOrDoubles (j.log));
}

TEST (choke_the_test_note_cuts_the_group_and_panic_leaves_nothing_hanging)
{
    // A sounding sequencer OH is cut by the CH test note.
    Rig r;
    longOpenHat (r.pattern);
    r.run (0.0, 1000);
    r.req.test[kCH] = 1;
    r.run (1000.0 / kBeat, 1000);
    const auto ohOff = r.indices (kOHNote, false), chOn = r.indices (kCHNote, true);
    CHECK (ohOff.size() == 1 && chOn.size() == 1 && r.log[ohOff[0]].sample == 1000 && ohOff[0] < chOn[0]);

    // A sounding OH test note is cut by the CH test note; a panic then releases the rest once.
    Rig t;
    t.req.test[kOH] = 1;
    t.run (0.0, 500, false);
    t.req.test[kCH] = 1;
    t.run (0.0, 500, false);
    CHECK (t.indices (kOHNote, false).size() == 1 && t.log[t.indices (kOHNote, false)[0]].sample == 500);
    t.req.panic = 1;
    t.run (0.0, 500, false);
    CHECK (t.indices (kCHNote, false).size() == 1); // the panic releases the sounding test note once
    CHECK (t.indices (kOHNote, false).size() == 2); // plus the panic's "current note of every voice" safety noteOff
}

TEST (choke_dense_patterns_with_several_groups_never_leave_orphans)
{
    Rig r;
    r.pattern.setNumSteps (32);
    r.pattern.setSwing (66);
    r.pattern.setHumanizeTiming (12);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        r.pattern.setChoke (v, 1 + v % 3);
        r.pattern.setTrackRate (v, v % 7);

        for (int s = 0; s < 32; ++s)
        {
            r.pattern.set (v, s, (s * 7 + v * 3) % 5 != 0);
            r.pattern.setRepeat (v, s, 1 + (s + v) % 4);
            r.pattern.setChance (v, s, (s + v) % 4 == 0 ? 60 : 100);
        }
    }

    r.play (16.0, 97);
    r.run (16.0, 100, false);
    CHECK (r.indices (kBDNote, true).size() > 0);
    CHECK (noOrphansOrDoubles (r.log));
}
