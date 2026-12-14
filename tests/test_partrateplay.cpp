#include "check.h"

#include "DrummerLive.h"
#include "MidiExport.h"
#include "OfflineRender.h"
#include "Scheduler.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <tuple>
#include <vector>

// The pattern rate per part in the scheduler: a block may read up to three parts (before the last switch, playing, target) and
// every track walks the time line in those SEGMENTS, each on the step grid of its part (the track's own rate in all of them, or the rate of
// each part when it follows). Steps are counted from ppq 0 on every grid: the new part enters by absolute time, without a phase origin.
// 120 bpm @ 48 kHz: a beat = 24000 samples, a bar = 96000; a step of 1/16 = 6000, 1/8 = 12000, 1/32 = 3000, 1/16T = 4000, 1/8T = 8000.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr double kBpm = 120.0;
constexpr int kBD = 0, kSD = 1, kCH = 4;
constexpr int kBDNote = 36, kSDNote = 38, kCHNote = 42;
constexpr int kR4 = 0, kR8 = 1, kR16 = 2, kR32 = 3, kR8T = 4, kR16T = 5, kR32T = 6;
constexpr long long kBeat = 24000;

long long stepSamples (int r) { return kBeat / rate::stepsPerBeat (r); }

struct Hit
{
    long long sample;
    int note;
    bool on;
    int velocity;

    bool operator== (const Hit& o) const { return std::tie (sample, note, on, velocity) == std::tie (o.sample, o.note, o.on, o.velocity); }
};

struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::vector<Hit> log;
    long long pos = 0;

    Rig() { sched.prepare (kSr); }

    /** Plays blocks of `block` samples up to (not past) `endSample`; `before` runs before each block. */
    void play (long long endSample, int block, const std::function<void (long long)>& before = {})
    {
        while (pos < endSample)
        {
            const int n = static_cast<int> (std::min<long long> (block, endSample - pos));

            if (before)
                before (pos);

            sched.process (pattern, { true, static_cast<double> (pos) / kSr * kBpm / 60.0, kBpm }, n, list);

            for (int i = 0; i < list.count; ++i)
            {
                const auto& e = list.events[static_cast<std::size_t> (i)];
                CHECK (e.offset >= 0 && e.offset < n);
                log.push_back ({ pos + e.offset, e.note, e.isNoteOn, e.velocity });
            }

            pos += n;
        }
    }

    /** One block with the transport stopped: the scheduler releases every note still sounding. */
    void stop()
    {
        sched.process (pattern, { false, static_cast<double> (pos) / kSr * kBpm / 60.0, kBpm }, 64, list);

        for (int i = 0; i < list.count; ++i)
            log.push_back ({ pos + list.events[static_cast<std::size_t> (i)].offset, list.events[static_cast<std::size_t> (i)].note,
                             list.events[static_cast<std::size_t> (i)].isNoteOn, list.events[static_cast<std::size_t> (i)].velocity });
    }

    std::vector<long long> ons (int note) const
    {
        std::vector<long long> r;

        for (const auto& h : log)
            if (h.on && h.note == note)
                r.push_back (h.sample);

        return r;
    }

    std::vector<Hit> of (int note) const
    {
        std::vector<Hit> r;

        for (const auto& h : log)
            if (h.note == note)
                r.push_back (h);

        return r;
    }

    bool balanced() const
    {
        std::map<int, int> open;

        for (const auto& h : log)
        {
            if (h.on)
                ++open[h.note];
            else if (--open[h.note] < 0)
                return false;
        }

        for (const auto& [note, n] : open)
            if (n != 0)
                return false;

        return true;
    }
};

/** Every note's events in order, compared within one sample (events of different notes on one sample may come in another order). */
bool sameNotes (const std::vector<Hit>& a, const std::vector<Hit>& b)
{
    if (a.size() != b.size())
        return false;

    for (int note = 0; note < 128; ++note)
    {
        std::vector<Hit> x, y;

        for (const auto& h : a)
            if (h.note == note)
                x.push_back (h);

        for (const auto& h : b)
            if (h.note == note)
                y.push_back (h);

        if (x.size() != y.size())
            return false;

        for (std::size_t i = 0; i < x.size(); ++i)
            if (std::llabs (x[i].sample - y[i].sample) > 1 || x[i].on != y[i].on || x[i].velocity != y[i].velocity)
                return false;
    }

    return true;
}

// The scenario of the regression test below, verbatim in a program built against the headers of commit 3af5783 (one pattern rate for every
// part, a groove per part): it printed kSameRateHash. With the same rate in every part, the scheduler in segments must give exactly the same events.
constexpr std::uint64_t kSameRateHash = 0x8a7f571cccd2cf98ull;

std::uint64_t sameRateScenarioHash()
{
    std::uint64_t h = 1469598103934665603ull; // FNV-1a over every event of every run
    const auto mix = [&h] (long long x)
    {
        for (int b = 0; b < 8; ++b)
        {
            h ^= static_cast<std::uint64_t> ((x >> (8 * b)) & 0xff);
            h *= 1099511628211ull;
        }
    };

    for (const int patternRate : { 2, 4, 3 }) // 1/16, 1/8T, 1/32
        for (int mode = 0; mode < patswitch::kCount; ++mode)
            for (const int block : { 13, 97, 512, 4096 })
            {
                Scheduler sched;
                sched.prepare (48000.0);
                Pattern p;
                p.setSwitchMode (mode);

                const auto setRateEverywhere = [&p] (int r)
                {
                    const int selected = p.getSelectedPattern();

                    for (int slot = 0; slot < 4; ++slot)
                    {
                        p.setSelectedPattern (slot);
                        p.setPatternRate (r); // old code: the one rate; new code: the same rate in each part
                    }

                    p.setSelectedPattern (selected);
                };

                for (int slot = 0; slot < 4; ++slot)
                {
                    p.setSelectedPattern (slot);

                    if (! p.setNumStepsAt (slot, slot == 2 ? 32 : (slot == 3 ? 64 : 16))) // three lengths; an invalid one fails the hash
                        return 0;

                    for (int v = 0; v < kDefaultRows; ++v)
                        for (int s = 0; s < 64; ++s)
                        {
                            if ((v * 7 + s * 3 + slot * 5) % 4 == 0)
                                continue;

                            p.set (v, s, true);
                            p.setVelocity (v, s, 20 + (v * 11 + s * 7 + slot) % 100);
                            p.setRepeat (v, s, 1 + (v + s + slot) % 4);
                            p.setChance (v, s, (s + slot) % 5 == 0 ? 70 : 100);
                            p.setAccent (v, s, (v + s) % 6 == 0);
                            p.setFlam (v, s, (v * 3 + s) % 7 == 0);
                            p.setCondition (v, s, (v + s + slot) % 9 == 0 ? condition::k1of2 : condition::kAlways);
                        }

                    p.setSwing (50 + slot * 7); // a groove per part, as since E31.8
                    p.setHumanizeTiming (slot * 3);
                    p.setNoteLength (40 + slot * 15);
                    p.setFlamTime (10 + slot * 8);
                }

                setRateEverywhere (patternRate);
                p.setTrackRate (2, 1);     // own rates: 1/8, 1/16T and 1/32T keep theirs
                p.setTrackRate (6, 5);
                p.setTrackRate (9, 6);
                p.setTrackSwing (3, 71);
                p.setTrackLength (4, 7);
                p.setDirection (5, direction::kPingPong);
                p.setRotation (7, 3);
                p.setSelectedPattern (0);

                EventList list;
                long long pos = 0;
                unsigned seed = 4242u + static_cast<unsigned> (patternRate * 977 + mode * 31 + block);

                while (pos < 48000LL * 12) // 12 s = 6 bars at 120 bpm
                {
                    seed = seed * 1664525u + 1013904223u;

                    if ((seed >> 24) % 23 == 0)
                        p.setSelectedPattern (static_cast<int> ((seed >> 16) % 4));

                    if ((seed >> 20) % 1999 == 0) // now and then the one rate changes while playing (the tracks that follow re-seek)
                        setRateEverywhere (static_cast<int> ((seed >> 4) % rate::kCount));

                    const int n = block == 97 ? 1 + static_cast<int> ((seed >> 8) % 700) : block;
                    sched.process (p, { true, static_cast<double> (pos) / 48000.0 * 2.0, 120.0 }, n, list);

                    for (int i = 0; i < list.count; ++i)
                    {
                        const auto& e = list.events[static_cast<std::size_t> (i)];
                        mix (pos + e.offset);
                        mix (e.note);
                        mix (e.isNoteOn ? 1 : 0);
                        mix (e.velocity);
                    }

                    pos += n;
                }
            }

    return h;
}
} // namespace

TEST (partrate_the_same_rate_in_every_part_sounds_exactly_as_one_rate_did)
{
    CHECK (sameRateScenarioHash() == kSameRateHash);
}

TEST (partrate_a_bar_change_to_another_rate_enters_by_absolute_time)
{
    // A: BD on every step at 1/16. B: SD on two columns at its own rate. The selection moves in the middle of bar 1, so B takes over on the
    // bar line (96000) and plays the column that its grid, counted from ppq 0, reaches there: (4 beats x steps per beat) mod 16.
    for (const int bRate : { kR8, kR8T, kR32, kR16T })
    {
        const long long s = stepSamples (bRate);
        const int c0 = (4 * rate::stepsPerBeat (bRate)) % 16;
        std::vector<Hit> reference;

        for (const int block : { 1, 333, 512, 4096, 6001 })
        {
            Rig r;

            for (int c = 0; c < 16; ++c)
                r.pattern.set (kBD, c, true);

            r.pattern.setSelectedPattern (1);
            r.pattern.setPatternRate (bRate);
            r.pattern.set (kSD, c0, true);
            r.pattern.set (kSD, c0 + 1, true);
            r.pattern.setSelectedPattern (0);

            const long long end = 96000 + 16 * s + 1; // B's first lap and the first step of its second
            r.play (end, block, [&] (long long pos) { if (pos >= 48000) r.pattern.setSelectedPattern (1); });

            std::vector<long long> bd;

            for (long long t = 0; t < 96000; t += 6000)
                bd.push_back (t);

            CHECK (r.ons (kBDNote) == bd); // A to the bar line, not a step more
            CHECK (r.ons (kSDNote) == (std::vector<long long> { 96000, 96000 + s, 96000 + 16 * s }));

            // Each note lasts half a step of ITS grid: A's 3000, B's s / 2.
            const auto sd = r.of (kSDNote);
            CHECK (sd.size() >= 4 && sd[1] == (Hit { 96000 + s / 2, kSDNote, false, 0 }));
            CHECK (r.of (kBDNote).back() == (Hit { 93000, kBDNote, false, 0 }));

            if (reference.empty())
                reference = r.log;

            CHECK (sameNotes (r.log, reference));
        }
    }
}

TEST (partrate_the_pattern_end_is_the_playing_parts_length_at_its_own_rate)
{
    // A: 16 steps at 1/8T = 16/3 beats (128000, not a bar line). B: 16 steps at 1/32 = 2 beats (48000). A -> B at A's end, B -> A at the next
    // end of B (a multiple of 48000).
    for (const int block : { 1, 500, 512, 4096 })
    {
        Rig r;
        r.pattern.setSwitchMode (patswitch::kPatternEnd);
        r.pattern.setPatternRate (kR8T);
        r.pattern.set (kBD, 0, true);
        r.pattern.set (kBD, 2, true);
        r.pattern.set (kBD, 15, true);
        r.pattern.setSelectedPattern (1);
        r.pattern.setPatternRate (kR32);
        r.pattern.set (kSD, 11, true);
        r.pattern.setSelectedPattern (0);

        r.play (250000, block, [&] (long long pos)
        {
            if (pos >= 30000 && pos < 140000)
                r.pattern.setSelectedPattern (1); // B from A's end: 128000
            else if (pos >= 140000)
                r.pattern.setSelectedPattern (0); // A from B's next end: 144000
        });

        // A at 1/8T (8000 a step): steps 0, 2 and 15 (120000, still A's: its end is at its rate); back from 144000 = its step 18 = column 2,
        // then step 31 = column 15 (absolute time).
        CHECK (r.ons (kBDNote) == (std::vector<long long> { 0, 16000, 120000, 144000, 248000 }));
        // B at 1/32 (3000 a step) enters in the middle of its step 42 (126000..129000): nothing until its step 43 = column 11.
        CHECK (r.ons (kSDNote) == (std::vector<long long> { 129000 }));
        r.stop();
        CHECK (r.balanced());
    }
}

TEST (partrate_an_immediate_change_in_the_middle_of_a_step_starts_the_new_grid_at_once)
{
    // The selection changes at the start of the block at 50000 (every block size divides it): A (1/16) has its step 8 sounding since 48000,
    // B runs at 1/16T with repeat 2 (parts of 2000). The old note is released at the change; B plays from the change on its own grid, so
    // the second part of its step 12 (48000 + 2000) already sounds.
    std::vector<Hit> reference;

    for (const int block : { 1, 400, 1000, 3125 })
    {
        Rig r;
        r.pattern.setSwitchMode (patswitch::kImmediate);

        for (int c = 0; c < 16; ++c)
            r.pattern.set (kBD, c, true);

        r.pattern.setSelectedPattern (1);
        r.pattern.setPatternRate (kR16T);

        for (int c = 0; c < 16; ++c)
        {
            r.pattern.set (kSD, c, true);
            r.pattern.setRepeat (kSD, c, 2);
        }

        r.pattern.setSelectedPattern (0);
        r.play (64000, block, [&] (long long pos) { if (pos >= 50000) r.pattern.setSelectedPattern (1); });

        CHECK (r.ons (kBDNote) == (std::vector<long long> { 0, 6000, 12000, 18000, 24000, 30000, 36000, 42000, 48000 }));
        CHECK (r.of (kBDNote).back() == (Hit { 50000, kBDNote, false, 0 })); // released at the change, not at 51000
        CHECK (r.ons (kSDNote) == (std::vector<long long> { 50000, 52000, 54000, 56000, 58000, 60000, 62000 }));

        if (reference.empty())
            reference = r.log;

        CHECK (sameNotes (r.log, reference));
    }
}

TEST (partrate_late_notes_of_the_old_part_keep_its_grid_and_the_new_parts_flam_comes_before_the_line)
{
    // A at 1/8 with 75 % swing: its odd step 7 (nominal 84000) is delayed half a step (6000) and its four repeat parts (3000 each) come out at
    // 90000..99000, two of them after the bar line where B already plays at 1/32. B's SD on column 0 has a flam: its grace note (20 ms = 960)
    // comes before the line. Every note once, in every block size.
    for (const int block : { 1, 300, 512, 4096 })
    {
        Rig r;
        r.pattern.setPatternRate (kR8);
        r.pattern.setSwing (75);
        r.pattern.set (kBD, 7, true);
        r.pattern.setRepeat (kBD, 7, 4);
        r.pattern.setSelectedPattern (1);
        r.pattern.setPatternRate (kR32);
        r.pattern.set (kSD, 0, true);
        r.pattern.setFlam (kSD, 0, true);
        r.pattern.setSelectedPattern (0);

        r.play (150000, block, [&] (long long pos) { if (pos >= 48000) r.pattern.setSelectedPattern (1); });

        CHECK (r.ons (kBDNote) == (std::vector<long long> { 90000, 93000, 96000, 99000 }));
        CHECK (r.ons (kSDNote) == (std::vector<long long> { 95040, 96000, 143040, 144000 })); // B's column 0 at its steps 32 and 48
        CHECK (r.of (kBDNote)[1] == (Hit { 91500, kBDNote, false, 0 })); // A's note: half a part of A's grid
        CHECK (r.balanced());
    }
}

TEST (partrate_a_track_with_its_own_rate_keeps_it_and_part_follows_each_part)
{
    for (const int block : { 1, 512, 4096 })
    {
        Rig r;
        r.pattern.setTrackRate (kCH, kR16T); // in every part

        for (int slot = 0; slot < 2; ++slot)
        {
            r.pattern.setSelectedPattern (slot);
            r.pattern.setPatternRate (slot == 0 ? kR16 : kR8);

            for (int c = 0; c < 16; ++c)
            {
                r.pattern.set (kBD, c, true);
                r.pattern.set (kCH, c, true);
            }
        }

        r.pattern.setSelectedPattern (0);
        r.play (144000, block, [&] (long long pos) { if (pos >= 1000) r.pattern.setSelectedPattern (1); });

        std::vector<long long> bd, ch;

        for (long long t = 0; t < 96000; t += 6000)
            bd.push_back (t);

        for (long long t = 96000; t < 144000; t += 12000)
            bd.push_back (t);

        for (long long t = 0; t < 144000; t += 4000)
            ch.push_back (t);

        CHECK (r.ons (kBDNote) == bd);  // Part: A's 1/16, then B's 1/8
        CHECK (r.ons (kCHNote) == ch);  // its own 1/16T straight through the change
        CHECK (r.balanced());
    }
}

TEST (partrate_switching_between_rates_loses_and_doubles_nothing_in_any_mode_or_block_size)
{
    // Four parts at four rates with swing, humanize, repeat and flam; the selection moves at the same moments in every run (block starts that
    // every block size shares), so the three modes must give the same notes whatever the block size.
    constexpr std::array<int, 4> kRates { kR16, kR8, kR32, kR16T };

    for (int mode = 0; mode < patswitch::kCount; ++mode)
    {
        std::vector<Hit> reference;

        for (const int block : { 1, 160, 400, 1000, 8000 })
        {
            Rig r;
            r.pattern.setSwitchMode (mode);

            for (int slot = 0; slot < 4; ++slot)
            {
                r.pattern.setSelectedPattern (slot);
                r.pattern.setNumStepsAt (slot, slot == 3 ? 32 : 16);

                for (int v = 0; v < 6; ++v)
                    for (int s = 0; s < 16; ++s)
                        if ((v * 3 + s + slot) % 3 != 0)
                        {
                            r.pattern.set (v, s, true);
                            r.pattern.setRepeat (v, s, 1 + (v + s + slot) % 4);
                            r.pattern.setFlam (v, s, (v + s) % 5 == 0);
                        }

                CHECK (r.pattern.setGrooveAt (slot, { 50 + slot * 8, slot * 5, slot * 6, 127, slot * 3, 30 + slot * 20, 5 + slot * 15,
                                                      kRates[static_cast<std::size_t> (slot)] }));
            }

            r.pattern.setTrackRate (5, kR8T); // one track with its own rate everywhere
            r.pattern.setSelectedPattern (0);
            unsigned seed = 99u;

            r.play (96000LL * 6, block, [&] (long long pos)
            {
                if (pos % 8000 != 0)
                    return;

                seed = seed * 1664525u + 1013904223u;

                if ((seed >> 24) % 5 == 0)
                    r.pattern.setSelectedPattern (static_cast<int> ((seed >> 16) % 4));
            });

            r.stop(); // flushes what still rings: every noteOn has its noteOff
            CHECK (r.balanced());

            if (reference.empty())
            {
                reference = r.log;
                CHECK (reference.size() > 200);
                continue;
            }

            CHECK (sameNotes (r.log, reference));
        }
    }
}

TEST (partrate_the_offline_render_plays_each_part_at_its_rate)
{
    Pattern p;
    p.setPatternRate (kR8); // part 1: 16 steps at 1/8 = 8 beats
    p.set (kBD, 1, true);
    p.setSelectedPattern (1);
    p.setPatternRate (kR32T); // part 2: 16 steps at 1/32T = 4/3 of a beat
    p.set (kBD, 1, true);

    offline::Options opt;
    opt.sampleRate = kSr;
    const auto b = offline::render (p, opt);
    p.setSelectedPattern (0);
    const auto a = offline::render (p, opt);

    CHECK (offline::lapPpq (p) == 8.0);
    CHECK (a.lengthSamples == 192000 && b.lengthSamples == 32000);
    CHECK (! a.events.empty() && ! b.events.empty());
    CHECK (a.events.front().sample == 12000 && b.events.front().sample == 2000);
}

TEST (partrate_exporting_every_part_writes_each_one_at_its_rate)
{
    Pattern p;
    p.setNumParts (2);
    p.setPatternRate (kR8);
    p.set (kBD, 1, true);
    p.setSelectedPattern (1);
    p.setPatternRate (kR32T);
    p.set (kBD, 1, true);
    p.setSelectedPattern (0);

    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_partrate_test").getChildFile ("song");
    dir.getParentDirectory().deleteRecursively();
    CHECK (midiexport::writeAllParts (p, 0, 120.0, dir) == 2);

    const auto firstOn = [] (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::MidiFile mf;

        if (! in.openedOk() || ! mf.readFrom (in) || mf.getNumTracks() < 1)
            return -1.0;

        const auto* t = mf.getTrack (0);

        for (int i = 0; i < t->getNumEvents(); ++i)
            if (t->getEventPointer (i)->message.isNoteOn())
                return t->getEventPointer (i)->message.getTimeStamp();

        return -1.0;
    };

    CHECK (firstOn (dir.getChildFile ("Trado - 01 (2b).mid")) == 480.0); // step 1 at 1/8 (16 steps = 2 bars), 960 ticks a beat
    CHECK (firstOn (dir.getChildFile ("Trado - 02 (1b).mid")) == 80.0);  // step 1 at 1/32T (16 steps = 1/3 bar -> 1 bar)
    dir.getParentDirectory().deleteRecursively();
}

TEST (partrate_the_drummer_warns_about_the_rate_of_the_part_it_writes)
{
    Pattern p;
    p.setPatternRateAt (2, kR8);

    const auto has = [] (const drummer::Context& c)
    {
        for (const auto& w : c.trackSettings)
            if (w.setting == drummer::TrackSetting::patternRate)
                return true;

        return false;
    };

    CHECK (! has (drummer::live::contextFrom (p)));   // the selected part (1) runs at 1/16
    CHECK (has (drummer::live::contextFrom (p, 2)));  // part 3 does not
    CHECK (! has (drummer::live::contextFrom (p, 1)));
    p.setSelectedPattern (2);
    CHECK (has (drummer::live::contextFrom (p)));
}
