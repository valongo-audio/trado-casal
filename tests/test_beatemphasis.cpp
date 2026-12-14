#include "check.h"

#include "PatternState.h"
#include "Scheduler.h"

#include <algorithm>
#include <map>
#include <vector>

// Beat emphasis: N velocity on the quarter notes, N / 2 on the off-beat 8ths, by the nominal time of every Note Repeat part.
// 120 bpm @ 48 kHz: a 1/16 step = 6000 samples, a quarter note = 24000.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBD = 0, kSD = 1;
constexpr int kBDNote = 36, kSDNote = 38;

struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    std::map<int, std::vector<std::pair<long long, int>>> ons; // note -> (sample, velocity)
    long long pos = 0;

    Rig() { sched.prepare (kSr); }

    void play (long long total, int block = 512)
    {
        for (long long done = 0; done < total; done += block)
        {
            const int n = static_cast<int> (std::min<long long> (block, total - done));
            sched.process (pattern, { true, static_cast<double> (done) * 2.0 / kSr, 120.0 }, n, list);

            for (int i = 0; i < list.count; ++i)
            {
                const auto& e = list.events[static_cast<std::size_t> (i)];

                if (e.isNoteOn)
                    ons[e.note].push_back ({ done + e.offset, e.velocity });
            }
        }
    }

    std::vector<int> velocities (int note) const
    {
        std::vector<int> v;

        if (const auto it = ons.find (note); it != ons.end())
            for (const auto& [sample, velocity] : it->second)
                v.push_back (velocity);

        return v;
    }
};

using Velocities = std::vector<int>;
} // namespace

TEST (beatemphasis_pure_rule_beats_off_beats_and_the_rest)
{
    // 1/16: 48 slots a quarter note (4 steps of 12).
    CHECK (groove::beatEmphasis (0, 48, 10) == 10 && groove::beatEmphasis (48, 48, 10) == 10 && groove::beatEmphasis (96, 48, 10) == 10);
    CHECK (groove::beatEmphasis (24, 48, 10) == 5 && groove::beatEmphasis (72, 48, 10) == 5);
    CHECK (groove::beatEmphasis (12, 48, 10) == 0 && groove::beatEmphasis (36, 48, 10) == 0 && groove::beatEmphasis (6, 48, 10) == 0);
    CHECK (groove::beatEmphasis (24, 48, 7) == 3 && groove::beatEmphasis (24, 48, 1) == 0); // N / 2 rounded down
    CHECK (groove::beatEmphasis (0, 48, 0) == 0 && groove::beatEmphasis (24, 48, 0) == 0);

    // Triplets: 1/8T has 36 slots a quarter note; its steps fall on the beat (step 0) and two thirds of the way, never on the off-beat 8th.
    CHECK (groove::beatEmphasis (0, 36, 20) == 20 && groove::beatEmphasis (12, 36, 20) == 0 && groove::beatEmphasis (24, 36, 20) == 0);
    CHECK (groove::beatEmphasis (18, 36, 20) == 10); // the 2nd part of a Note Repeat 2 on step 1
}

TEST (beatemphasis_default_zero_changes_nothing)
{
    Pattern p;
    CHECK (p.getBeatEmphasis() == 0 && p.getGroove().beatEmphasis == 0);
    CHECK (p.setBeatEmphasis (20) && p.getBeatEmphasis() == 20 && p.getGroove().beatEmphasis == 20);
    CHECK (! p.setBeatEmphasis (21) && ! p.setBeatEmphasis (-1) && p.getBeatEmphasis() == 20);
    CHECK (p.setBeatEmphasis (0));

    Rig r;

    for (int s = 0; s < 16; ++s)
        r.pattern.set (kBD, s, true);

    r.play (16 * 6000);
    CHECK (r.velocities (kBDNote) == Velocities (16, 100));
}

TEST (beatemphasis_quarters_get_n_off_beats_n_half_and_16ths_nothing)
{
    Rig r;
    r.pattern.setBeatEmphasis (10);

    for (int s = 0; s < 16; ++s)
        r.pattern.set (kBD, s, true);

    r.play (16 * 6000);
    CHECK (r.velocities (kBDNote) == (Velocities { 110, 100, 105, 100, 110, 100, 105, 100, 110, 100, 105, 100, 110, 100, 105, 100 }));
}

TEST (beatemphasis_is_decided_per_note_repeat_part)
{
    // At 1/4 every step is a quarter note: Note Repeat 4 gives beat, 16th, off-beat 8th, 16th.
    Rig r;
    r.pattern.setPatternRate (0);
    r.pattern.setBeatEmphasis (20);
    r.pattern.set (kBD, 0, true);
    r.pattern.setRepeat (kBD, 0, 4);
    r.pattern.set (kSD, 1, true);
    r.pattern.setRepeat (kSD, 1, 2);
    r.play (2 * 24000);
    CHECK (r.velocities (kBDNote) == (Velocities { 120, 100, 110, 100 }));
    CHECK (r.velocities (kSDNote) == (Velocities { 120, 110 }));
}

TEST (beatemphasis_uses_the_nominal_time_before_swing_and_humanize_timing)
{
    // At 1/8 the odd steps are the off-beats: swing delays them, they still get N / 2.
    Rig r;
    r.pattern.setTrackRate (kBD, 1);
    r.pattern.setTrackSwing (kBD, 75);
    r.pattern.setHumanizeTiming (20);
    r.pattern.setBeatEmphasis (12);

    for (int s = 0; s < 4; ++s)
        r.pattern.set (kBD, s, true);

    r.play (5 * 12000);
    CHECK (r.velocities (kBDNote) == (Velocities { 112, 106, 112, 106 }));
}

TEST (beatemphasis_adds_after_accent_and_level_and_before_humanize_then_clamps)
{
    // (cell or accent) x level + emphasis.
    Rig r;
    r.pattern.setBeatEmphasis (20);
    r.pattern.setAccentVelocity (90);
    r.pattern.setLevel (kBD, 50);
    r.pattern.set (kBD, 0, true);
    r.pattern.setAccent (kBD, 0, true); // 90 x 50 % = 45, + 20
    r.pattern.set (kBD, 2, true);
    r.pattern.setVelocity (kBD, 2, 60); // 60 x 50 % = 30, + 10
    r.pattern.set (kSD, 0, true);
    r.pattern.setVelocity (kSD, 0, 120); // 120 + 20 = 140: clamped
    r.pattern.set (kSD, 4, true);
    r.pattern.setVelocity (kSD, 4, 127);
    r.pattern.set (kSD, 6, true);
    r.pattern.setVelocity (kSD, 6, 124); // 124 + 10: clamped
    r.play (8 * 6000);
    CHECK (r.velocities (kBDNote) == (Velocities { 65, 40 }));
    CHECK (r.velocities (kSDNote) == (Velocities { 127, 127, 127 }));

    // Level 0 gives 1 off the beats; the emphasis is added after the level, so it lifts a beat of a silent track.
    Rig z;
    z.pattern.setBeatEmphasis (20);
    z.pattern.setLevel (kBD, 0);
    z.pattern.set (kBD, 0, true);
    z.pattern.set (kBD, 1, true);
    z.play (2 * 6000);
    CHECK (z.velocities (kBDNote) == (Velocities { 20, 1 }));

    // Humanize comes after: with the same hash, the difference with and without emphasis is exactly N, N / 2 or 0 (nothing clamps here).
    auto setup = [] (Rig& h, int emphasis)
    {
        h.pattern.setHumanizeVelocity (30);
        h.pattern.setBeatEmphasis (emphasis);

        for (int s = 0; s < 16; ++s)
        {
            h.pattern.set (kBD, s, true);
            h.pattern.setVelocity (kBD, s, 64);
        }
    };

    Rig plain, emphasised;
    setup (plain, 0);
    setup (emphasised, 16);
    plain.play (16 * 6000, 333);
    emphasised.play (16 * 6000, 333);
    const auto a = plain.velocities (kBDNote), b = emphasised.velocities (kBDNote);
    CHECK (a.size() == 16 && b.size() == 16);

    for (std::size_t s = 0; s < a.size() && s < b.size(); ++s)
        CHECK (b[s] - a[s] == (s % 4 == 0 ? 16 : s % 2 == 0 ? 8 : 0));
}

TEST (beatemphasis_state_round_trips_and_an_invalid_value_rejects_the_state)
{
    Pattern a;
    a.setBeatEmphasis (13);
    juce::MemoryBlock block;
    state::write (a, block);
    CHECK (block.toString().contains ("beatemph=\"13\""));

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())) && b.getBeatEmphasis() == 13);

    auto readText = [] (Pattern& p, const juce::String& text) { return state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())); };
    const juce::String voice = "><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>";

    CHECK (readText (b, "<TRADO version=\"1\"" + voice) && b.getBeatEmphasis() == 0); // absent = 0

    for (const char* bad : { "21", "-1", "x", "", "5.5", "100" })
    {
        Pattern p;
        p.setBeatEmphasis (7);
        p.set (kSD, 3, true);
        CHECK (! readText (p, "<TRADO version=\"1\"><GROOVE slot=\"0\" beatemph=\"" + juce::String (bad) + "\"/" + voice)); // in the part's GROOVE
        CHECK (p.getBeatEmphasis() == 7 && p.get (kSD, 3) && ! p.get (kBD, 0));
    }
}
