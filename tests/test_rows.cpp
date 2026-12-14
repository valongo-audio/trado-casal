#include "check.h"

#include "Activity.h"
#include "Audition.h"
#include "Generate.h"
#include "MidiInput.h"
#include "StepsExtend.h"

#include <array>
#include <vector>

// Rows: the storage holds kMaxRows per part, Pattern::getNumRows says how many are active and the engine walks only those.
// 120 bpm @ 48 kHz: 1/16 step = 6000 samples, its note lasts 3000.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;

/** Plays `blocks` blocks of 512 samples from ppq 0 and returns the noteOns by row. */
std::array<int, kMaxRows> noteOnsPerRow (Pattern& p, int blocks)
{
    Scheduler sched;
    sched.prepare (kSr);
    EventList list;
    std::array<int, kMaxRows> count {};

    for (int b = 0; b < blocks; ++b)
    {
        sched.process (p, { true, b * 512.0 / 24000.0, 120.0 }, 512, list);

        for (int i = 0; i < list.count; ++i)
            if (list.events[static_cast<std::size_t> (i)].isNoteOn)
                ++count[static_cast<std::size_t> (list.events[static_cast<std::size_t> (i)].voice)];
    }

    return count;
}

void everyRowOnStepZero (Pattern& p)
{
    for (int v = 0; v < kMaxRows; ++v)
    {
        p.setNote (v, 40 + v);
        p.setChoke (v, 0); // CH and OH share a group by default: one would withdraw the other's noteOn
        p.set (v, 0, true);
    }
}
} // namespace

TEST (rows_a_new_pattern_has_the_default_rows_and_the_reserve_holds_more)
{
    Pattern p;
    CHECK (kMaxRows == 32 && kDefaultRows == 14);
    CHECK (p.getNumRows() == kDefaultRows);
    CHECK (p.setNumRows (kMaxRows) && p.getNumRows() == kMaxRows);
    CHECK (p.setNumRows (1) && p.getNumRows() == 1);
    CHECK (! p.setNumRows (0) && ! p.setNumRows (kMaxRows + 1) && p.getNumRows() == 1);
}

TEST (rows_the_reserved_rows_store_every_setting)
{
    Pattern p;

    for (int v = kDefaultRows; v < kMaxRows; ++v)
    {
        CHECK (p.setNote (v, 60 + v - kDefaultRows));
        CHECK (p.setLevel (v, 80) && p.setTrackRate (v, 3) && p.setChoke (v, 2) && p.setTrackSwing (v, 60) && p.setTrackLength (v, 5));
        p.setMute (v, true);
        p.set (v, 7, true);
        p.setVelocity (v, 7, 90);
    }

    for (int v = kDefaultRows; v < kMaxRows; ++v)
        CHECK (p.getNote (v) == 60 + v - kDefaultRows && p.getLevel (v) == 80 && p.getTrackRate (v) == 3 && p.getChoke (v) == 2
               && p.getTrackSwing (v) == 60 && p.getTrackLength (v) == 5 && p.getMute (v) && p.get (v, 7) && p.getVelocity (v, 7) == 90);

    CHECK (p.get (0, 7) == false && p.getLevel (0) == 100); // the rows of the table are untouched
    CHECK (p.getNote (kMaxRows) == -1 && ! p.setNote (kMaxRows, 40));
}

TEST (rows_the_cells_of_a_part_do_not_alias_across_rows_or_parts)
{
    Pattern p;
    p.setRawAt (31, kMaxRows - 1, kMaxSteps - 1, 0x1234567u);
    CHECK (p.getRawAt (31, kMaxRows - 1, kMaxSteps - 1) == 0x1234567u);
    CHECK (p.getRawAt (31, kMaxRows - 1, kMaxSteps - 2) == cell::kDefault && p.getRawAt (30, kMaxRows - 1, kMaxSteps - 1) == cell::kDefault);
    CHECK (p.getRawAt (31, kMaxRows - 2, kMaxSteps - 1) == cell::kDefault && p.getRawAt (0, 0, 0) == cell::kDefault);

    p.copyPattern (31, 0);
    CHECK (p.getRawAt (0, kMaxRows - 1, kMaxSteps - 1) == 0x1234567u);
    p.clearPattern (31);
    CHECK (p.getRawAt (31, kMaxRows - 1, kMaxSteps - 1) == cell::kDefault);
}

TEST (rows_the_scheduler_plays_only_the_active_rows)
{
    Pattern p;
    everyRowOnStepZero (p);

    p.setNumRows (20);
    const auto twenty = noteOnsPerRow (p, 4);

    for (int v = 0; v < kMaxRows; ++v)
        CHECK (twenty[static_cast<std::size_t> (v)] == (v < 20 ? 1 : 0));

    p.setNumRows (kMaxRows);
    const auto all = noteOnsPerRow (p, 4);

    for (int v = 0; v < kMaxRows; ++v)
        CHECK (all[static_cast<std::size_t> (v)] == 1);

    p.setNumRows (3);
    const auto three = noteOnsPerRow (p, 4);
    int total = 0;

    for (int n : three)
        total += n;

    CHECK (total == 3);
}

TEST (rows_solo_and_choke_only_count_for_active_rows)
{
    Pattern p;
    p.setNumRows (8);
    p.setSolo (20, true); // a row that is not active
    CHECK (! p.anySolo());
    p.setNumRows (21);
    CHECK (p.anySolo());

    Pattern q;
    q.setNumRows (kMaxRows);
    q.setChoke (30, 3);
    q.setChoke (31, 3);
    q.setTrackRate (30, 0); // 1/4: a long note
    q.setTrackRate (31, 0);
    q.set (30, 0, true);
    q.set (31, 1, true);
    Scheduler sched;
    sched.prepare (kSr);
    EventList list;
    int offsAt24000 = 0;

    for (int b = 0; b < 60; ++b)
    {
        sched.process (q, { true, b * 512.0 / 24000.0, 120.0 }, 512, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            offsAt24000 += (! e.isNoteOn && e.voice == 30 && b * 512 + e.offset < 24000) ? 1 : 0;
        }
    }

    CHECK (offsAt24000 == 1); // row 31's noteOn at beat 1 cuts row 30 (its own noteOff would have come at 12000 anyway), never twice
}

TEST (rows_a_note_still_sounding_on_a_row_that_stops_being_active_gets_its_noteoff)
{
    Pattern p;
    p.setNumRows (kMaxRows);
    p.setTrackRate (25, 0);
    p.set (25, 0, true);
    p.setNote (25, 70);

    Scheduler sched;
    sched.prepare (kSr);
    EventList list;
    int ons = 0, offs = 0;

    for (int b = 0; b < 40; ++b)
    {
        if (b == 1)
            p.setNumRows (14); // the row goes away while its note rings

        sched.process (p, { true, b * 512.0 / 24000.0, 120.0 }, 512, list);

        for (int i = 0; i < list.count; ++i)
        {
            ons += list.events[static_cast<std::size_t> (i)].isNoteOn ? 1 : 0;
            offs += ! list.events[static_cast<std::size_t> (i)].isNoteOn ? 1 : 0;
        }
    }

    CHECK (ons == 1 && offs == 1);
}

TEST (rows_32_rows_at_the_fastest_rate_with_repeat_never_leave_a_note_hanging_nor_overflow)
{
    Pattern p;
    p.setNumRows (kMaxRows);
    p.setPatternRate (6); // 1/32T

    for (int v = 0; v < kMaxRows; ++v)
    {
        p.setNote (v, 30 + v);
        p.setNoteLength (100);

        for (int s = 0; s < 16; ++s)
        {
            p.set (v, s, true);
            p.setRepeat (v, s, 4);
        }
    }

    Scheduler sched;
    sched.prepare (kSr);
    EventList list;
    std::array<int, 128> open {};
    int ons = 0, offs = 0, maxCount = 0;

    for (int b = 0; b < 400; ++b)
    {
        sched.process (p, { true, b * 2048.0 / 24000.0, 120.0 }, 2048, list);
        maxCount = std::max (maxCount, list.count);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            open[static_cast<std::size_t> (e.note)] += e.isNoteOn ? 1 : -1;
            ons += e.isNoteOn ? 1 : 0;
            offs += e.isNoteOn ? 0 : 1;
            CHECK (open[static_cast<std::size_t> (e.note)] >= 0 && open[static_cast<std::size_t> (e.note)] <= 1);
        }
    }

    CHECK (ons > 0 && maxCount < EventList::kCapacity - kMaxRows);
    sched.process (p, { false, 0.0, 120.0 }, 512, list); // stopping flushes whatever is pending
    for (int i = 0; i < list.count; ++i)
        offs += list.events[static_cast<std::size_t> (i)].isNoteOn ? 0 : 1;

    CHECK (ons == offs);
}

TEST (rows_audition_test_notes_pads_and_panic_cover_the_reserved_rows)
{
    Pattern p;
    p.setNumRows (kMaxRows);
    p.setNote (29, 90);
    Scheduler sched;
    Audition aud;
    sched.prepare (kSr);
    aud.prepare (kSr);
    Audition::Requests req;
    Audition::Output out;

    req.test[29] = 1;
    aud.process (req, p, sched, 512, out);
    CHECK (out.notes.count == 1 && out.notes.events[0].note == 90 && out.notes.events[0].voice == 29 && aud.isSounding (29));

    aud.trigger (31, 100, 10, 100, p, sched, 512, out);
    CHECK (aud.isSounding (31) || out.notes.count >= 3);
    aud.trigger (kMaxRows, 100, 10, 100, p, sched, 512, out); // out of the storage: ignored

    req.panic = 1;
    aud.process (req, p, sched, 512, out);
    CHECK (! aud.isSounding (29) && ! aud.isSounding (31));
    int offsOfCurrentNotes = 0;

    for (int i = 0; i < out.notes.count; ++i)
        offsOfCurrentNotes += (! out.notes.events[static_cast<std::size_t> (i)].isNoteOn && out.notes.events[static_cast<std::size_t> (i)].voice >= 14) ? 1 : 0;

    CHECK (offsOfCurrentNotes >= 18); // the 18 rows beyond the table
}

TEST (rows_the_router_makes_pads_of_active_rows_only_and_mutes_the_first_rows)
{
    Pattern p;
    p.setNote (20, 100);
    p.setNote (21, 101);
    p.setNumRows (21);
    midiin::Router router;
    midiin::PadList pads;

    CHECK (router.handle ({ 0, 1, 100, 90, true }, p, pads) && pads.count == 1 && pads.hits[0].voice == 20);
    CHECK (! router.handle ({ 0, 1, 101, 90, true }, p, pads) && pads.count == 1); // row 21 is not active (not a control note either)

    p.setNumRows (kMaxRows);
    CHECK (router.handle ({ 0, 1, 101, 90, true }, p, pads) && pads.count == 2 && pads.hits[1].voice == 21);

    p.setNumRows (kDefaultRows);
    const int base = p.getInputBase();
    CHECK (router.handle ({ 0, 1, base + 3, 90, true }, p, pads) && p.getMute (3));
    CHECK (midiin::kMuteCount == kDefaultRows && midiin::kControlCount == kDefaultRows + 1 + kNumPatterns);
}

TEST (rows_activity_counters_cover_the_reserved_rows)
{
    VoiceHits hits;
    hits.hit (kMaxRows - 1);
    CHECK (hits.get (kMaxRows - 1) == 1u && hits.get (kMaxRows) == 0u);
    ActivityMeter meter;
    meter.sync (hits);
    hits.hit (30);
    CHECK (meter.tick (hits) && meter.getLevel (30) > 0.9f && meter.getLevel (kMaxRows) == 0.0f);
}

TEST (rows_generate_and_steps_extend_reach_the_active_rows_only)
{
    Pattern p;
    p.setNumRows (20);
    CHECK (gen::euclid::apply (p, 19, 3, 8, 0) && p.get (19, 0));
    CHECK (! gen::euclid::apply (p, 20, 3, 8, 0));

    p.setNumSteps (16);
    p.set (3, 1, true);
    p.set (25, 1, true); // a row that is not active: left alone
    p.setNumSteps (32);
    const int filled = stepsextend::extend (p, 0, 16, 32);
    CHECK (filled == 20); // the tail was empty on every active row
    CHECK (p.get (3, 17) && p.get (19, 16) == p.get (19, 0) && ! p.get (25, 17));
}
