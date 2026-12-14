#include "check.h"

#include "OfflineRender.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

// Offline render of the real scheduler (SPEC-v2 §12.5 and §12.6, F20).

using namespace trado;

namespace
{
/** A pattern with most of the engine's features on, so the comparisons mean something. */
void richPattern (Pattern& p)
{
    p.setNumSteps (32);
    p.setSwing (62);
    p.setHumanizeVelocity (20);
    p.setHumanizeTiming (6);
    p.setNoteLength (70);
    p.setFlamTime (20);
    p.setChoke (4, 1);
    p.setChoke (3, 1);

    for (int v = 0; v < kDefaultRows; ++v)
    {
        if (v % 3 == 0)
            p.setTrackLength (v, 5 + v);

        if (v % 4 == 1)
            p.setDirection (v, direction::kPingPong);

        for (int s = 0; s < 32; ++s)
        {
            p.set (v, s, (s + v) % 3 != 0);
            p.setVelocity (v, s, 40 + (s * 7 + v * 5) % 80);
            p.setChance (v, s, s % 5 == 0 ? 60 : 100);
            p.setRepeat (v, s, 1 + (s + v) % 4);
            p.setFlam (v, s, s % 7 == 0);
            p.setAccent (v, s, s % 4 == 0);
            p.setCondition (v, s, s % 6 == 0 ? 1 : condition::kAlways);
        }
    }

    p.setTrackRate (2, rate::kFollowPattern);
}

offline::Options opts (int laps, int block)
{
    offline::Options o;
    o.laps = laps;
    o.blockSize = block;
    o.bpm = 133.0;
    return o;
}

/** What the plugin does, by hand: the same blocks and the same Scheduler, which plays the slots nominally before the end of the laps
    (E33, D92: no grace note or advanced note of the lap after them comes in). noteOns only, up to `endSample`. */
std::vector<offline::Event> byHand (const Pattern& p, const offline::Options& o, std::int64_t endSample)
{
    Scheduler s;
    s.prepare (o.sampleRate);
    s.setNominalEnd (offline::lapPpq (p) * o.laps);
    EventList list;
    std::vector<offline::Event> out;
    const double samplesPerPpq = o.sampleRate * 60.0 / o.bpm;

    for (std::int64_t pos = 0; pos < endSample; pos += o.blockSize)
    {
        Transport t;
        t.playing = true;
        t.ppq = static_cast<double> (pos) / samplesPerPpq;
        t.bpm = o.bpm;
        t.beatsPerBar = o.beatsPerBar;
        s.process (p, t, o.blockSize, list);

        for (int i = 0; i < list.count; ++i)
            if (list.events[static_cast<std::size_t> (i)].isNoteOn && pos + list.events[static_cast<std::size_t> (i)].offset < endSample)
            {
                const auto& e = list.events[static_cast<std::size_t> (i)];
                out.push_back ({ pos + e.offset, e.voice, e.note, e.velocity, true });
            }
    }

    return out;
}
} // namespace

TEST (offline_matches_the_scheduler_run_by_hand_event_by_event)
{
    Pattern p;
    richPattern (p);
    const auto o = opts (2, 512);
    const auto r = offline::render (p, o);
    const auto hand = byHand (p, o, r.lengthSamples);

    std::vector<offline::Event> got;

    for (const auto& e : r.events)
        if (e.isNoteOn)
            got.push_back (e);

    CHECK (! hand.empty());
    CHECK (got.size() == hand.size());

    for (std::size_t i = 0; i < std::min (got.size(), hand.size()); ++i)
        CHECK (got[i].sample == hand[i].sample && got[i].voice == hand[i].voice && got[i].note == hand[i].note && got[i].velocity == hand[i].velocity);
}

TEST (offline_every_noteOn_has_its_noteOff_and_notes_do_not_overlap_in_a_voice)
{
    Pattern p;
    richPattern (p);
    const auto r = offline::render (p, opts (4, 256));

    int on = 0, off = 0;

    for (const auto& e : r.events)
        (e.isNoteOn ? on : off)++;

    CHECK (on > 100);
    CHECK (on == off);
    CHECK (r.notes.size() == static_cast<std::size_t> (on));

    std::array<std::int64_t, kDefaultRows> lastOff {};
    lastOff.fill (-1);

    for (const auto& n : r.notes)
    {
        CHECK (n.tickOff > n.tickOn);
        CHECK (n.velocity >= 1 && n.velocity <= 127);
        CHECK (n.tickOn >= lastOff[static_cast<std::size_t> (n.voice)]);
        lastOff[static_cast<std::size_t> (n.voice)] = n.tickOff;
    }

    // Walking the events in order, a voice is never started twice without being stopped.
    std::array<bool, kDefaultRows> sounding {};
    bool ok = true;

    for (const auto& e : r.events)
    {
        auto& s = sounding[static_cast<std::size_t> (e.voice)];
        ok = ok && (e.isNoteOn ? ! s : s);
        s = e.isNoteOn;
    }

    CHECK (ok);
    CHECK (std::none_of (sounding.begin(), sounding.end(), [] (bool b) { return b; }));
}

TEST (offline_result_does_not_depend_on_the_block_size_beyond_one_tick)
{
    Pattern p;
    richPattern (p);
    const auto base = offline::render (p, opts (2, 512));

    CHECK (base.notes.size() > 100);

    for (int block : { 1, 64, 100, 480, 1024, 4096 })
    {
        const auto r = offline::render (p, opts (2, block));
        CHECK (r.notes.size() == base.notes.size());
        CHECK (r.lengthTicks == base.lengthTicks);

        // Same notes (the order of notes on the same tick can differ, so compare per voice).
        for (int v = 0; v < kDefaultRows; ++v)
        {
            std::vector<offline::Note> a, b;

            for (const auto& n : base.notes)
                if (n.voice == v)
                    a.push_back (n);

            for (const auto& n : r.notes)
                if (n.voice == v)
                    b.push_back (n);

            CHECK (a.size() == b.size());

            for (std::size_t i = 0; i < std::min (a.size(), b.size()); ++i)
                CHECK (std::llabs (a[i].tickOn - b[i].tickOn) <= 1 && std::llabs (a[i].tickOff - b[i].tickOff) <= 1
                       && a[i].velocity == b[i].velocity && a[i].note == b[i].note);
        }
    }
}

TEST (offline_plain_pattern_lands_on_exact_ticks)
{
    Pattern p;

    for (int s : { 0, 4, 8, 12 })
        p.set (0, s, true);

    p.set (1, 2, true);
    p.setVelocity (1, 2, 77);

    const auto r = offline::render (p, opts (1, 512));
    CHECK (r.lengthTicks == 3840); // 16 steps = 4 beats of 960 ticks

    offline::Options o;
    o.bpm = 120.0;
    const auto at120 = offline::render (p, o);
    CHECK (at120.lengthTicks == 3840); // ticks are musical time: the tempo does not change them

    CHECK (at120.notes.size() == 5);
    CHECK (at120.notes[0].tickOn == 0 && at120.notes[0].voice == 0);
    CHECK (at120.notes[1].tickOn == 480 && at120.notes[1].voice == 1 && at120.notes[1].velocity == 77); // step 2 = 2 x 240
    CHECK (at120.notes[2].tickOn == 960 && at120.notes[3].tickOn == 1920 && at120.notes[4].tickOn == 2880);
    CHECK (at120.notes[0].tickOff == 120); // default note length: half a step
    CHECK (at120.notes[0].note == p.getNote (0));
}

TEST (offline_chance_zero_and_hundred_and_laps)
{
    Pattern p;

    for (int s = 0; s < 16; ++s)
        p.set (0, s, true);

    CHECK (offline::render (p, opts (1, 512)).notes.size() == 16);
    CHECK (offline::render (p, opts (4, 512)).notes.size() == 64);

    for (int s = 0; s < 16; ++s)
        p.setChance (0, s, 0);

    CHECK (offline::render (p, opts (4, 512)).notes.empty());

    // Chance in the middle decides again on every lap: the first lap is the prefix of the longer render, and the laps differ.
    for (int s = 0; s < 16; ++s)
        p.setChance (0, s, 50);

    const auto one = offline::render (p, opts (1, 512));
    const auto four = offline::render (p, opts (4, 512));
    CHECK (! one.notes.empty() && four.notes.size() > one.notes.size());

    std::vector<offline::Note> firstLap, secondLap;

    for (const auto& n : four.notes)
    {
        if (n.tickOn < 3840)
            firstLap.push_back (n);
        else if (n.tickOn < 7680)
            secondLap.push_back (n);
    }

    CHECK (firstLap.size() == one.notes.size());

    for (std::size_t i = 0; i < firstLap.size(); ++i)
        CHECK (firstLap[i].tickOn == one.notes[i].tickOn);

    bool differs = firstLap.size() != secondLap.size();

    for (std::size_t i = 0; i < std::min (firstLap.size(), secondLap.size()) && ! differs; ++i)
        differs = firstLap[i].tickOn + 3840 != secondLap[i].tickOn;

    CHECK (differs);
}

TEST (offline_conditions_follow_the_laps_and_muted_tracks_stay_silent)
{
    Pattern p;
    p.set (0, 0, true);
    p.setCondition (0, 0, condition::k1of2); // laps 0 and 2 of four
    p.set (1, 0, true);
    p.setMute (1, true);

    const auto r = offline::render (p, opts (4, 512));
    CHECK (r.notes.size() == 2);
    CHECK (std::none_of (r.notes.begin(), r.notes.end(), [] (const offline::Note& n) { return n.voice == 1; }));
}

TEST (offline_include_muted_renders_the_muted_and_not_soloed_tracks_without_touching_the_pattern)
{
    Pattern p;

    for (int s : { 0, 4, 8, 12 })
        p.set (0, s, true);

    p.set (1, 2, true);
    p.set (2, 6, true);
    p.setMute (1, true);

    const auto base = offline::render (p, opts (1, 512));
    auto withMuted = opts (1, 512);
    withMuted.includeMuted = true;
    const auto all = offline::render (p, withMuted);

    auto count = [] (const offline::Result& r, int voice)
    { return std::count_if (r.notes.begin(), r.notes.end(), [voice] (const offline::Note& n) { return n.voice == voice; }); };

    CHECK (count (base, 0) == 4 && count (base, 1) == 0 && count (base, 2) == 1); // today's behaviour: the default is "off"
    CHECK (count (all, 0) == 4 && count (all, 1) == 1 && count (all, 2) == 1);
    CHECK (all.notes.size() == base.notes.size() + 1);
    CHECK (p.getMute (1) && ! p.getMute (0)); // a mask in the scheduler: the pattern is not copied or changed

    // The notes the audible tracks had are the same ones, tick by tick.
    for (int v : { 0, 2 })
    {
        std::vector<std::int64_t> a, b;

        for (const auto& n : base.notes)
            if (n.voice == v)
                a.push_back (n.tickOn * 1000 + n.tickOff);

        for (const auto& n : all.notes)
            if (n.voice == v)
                b.push_back (n.tickOn * 1000 + n.tickOff);

        CHECK (a == b);
    }

    // With a solo, the tracks that are not soloed are silent by default and come back with the option.
    p.setMute (1, false);
    p.setSolo (2, true);
    const auto soloed = offline::render (p, opts (1, 512));
    const auto soloedAll = offline::render (p, withMuted);
    CHECK (soloed.notes.size() == 1 && soloed.notes[0].voice == 2);
    CHECK (soloedAll.notes.size() == 6);
    CHECK (p.getSolo (2) && ! p.getSolo (0));
}

TEST (offline_clamps_odd_options_and_tails_stay_closed)
{
    Pattern p;
    p.set (0, 15, true);
    p.setNoteLength (100);

    offline::Options o;
    o.laps = 0;
    o.blockSize = 0;
    o.bpm = -5.0;
    o.sampleRate = 0.0;
    const auto r = offline::render (p, o);
    CHECK (r.notes.size() == 1);
    CHECK (r.notes[0].tickOff > r.lengthTicks - 240); // the last note may end after the span; it still ends
    CHECK (r.events.size() == 2);
}
