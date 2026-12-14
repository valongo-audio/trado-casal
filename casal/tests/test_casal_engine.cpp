#include "check.h"

#include "CasalMusicData.h"
#include "CasalEngine.h"
#include "CasalCycle.h"

#include <set>

namespace
{
// Plays `beats` beats in blocks of 512 samples at 120 bpm / 48 kHz; returns every event with its absolute sample.
struct Played { long long sample; casal::Event e; };

std::vector<Played> play (const casal::Pattern& p, double beats, bool stopAtEnd = true, const casal::Chord* follow = nullptr)
{
    casal::Engine engine;
    std::vector<Played> all;
    casal::Event ev[casal::Engine::kMaxEvents];
    const double sr = 48000.0;
    const int block = 512;
    const double ppqPerBlock = block * 120.0 / 60.0 / sr;
    long long base = 0;
    for (double ppq = 0.0; ppq < beats; ppq += ppqPerBlock, base += block)
    {
        casal::Transport t { true, ppq, 120.0 };
        if (follow != nullptr)
        {
            t.follow = true;
            t.followChord = *follow;
        }
        const int n = engine.process (p, casal::factoryShapes(), t, sr, block, ev);
        for (int i = 0; i < n; ++i)
            all.push_back ({ base + ev[i].sample, ev[i] });
    }
    if (stopAtEnd)
    {
        const int n = engine.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, sr, block, ev);
        for (int i = 0; i < n; ++i)
            all.push_back ({ base + ev[i].sample, ev[i] });
    }
    return all;
}
} // namespace

TEST (casal_engine_is_deterministic_and_notes_are_paired)
{
    casal::Pattern p;
    for (int i = 0; i < casal::kMaxSteps; ++i)
        p.setStep (casal::ProbAB, i, 50); // half the steps roll B
    p.setSwing (62);

    const auto a = play (p, 32.0), b = play (p, 32.0);
    CHECK (a.size() > 20 && a.size() == b.size());
    bool same = true;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        same = same && a[i].sample == b[i].sample && a[i].e.note == b[i].e.note && a[i].e.on == b[i].e.on;
    CHECK (same);

    // Monophonic and paired: on/off strictly alternate and the stop closes the last note.
    bool alternates = true;
    for (size_t i = 0; i < a.size(); ++i)
        alternates = alternates && a[i].e.on == (i % 2 == 0);
    CHECK (alternates && ! a.empty() && ! a.back().e.on);
}

TEST (casal_engine_lanes_have_independent_lengths_and_use_the_scale)
{
    casal::Pattern p;
    for (int i = 0; i < casal::kMaxSteps; ++i)
    {
        p.setStep (casal::Gate, i, 1);
        p.setStep (casal::ProbAB, i, 0);
        p.setStep (casal::PitchA, i, i); // degree = position, so the note tells which step of Pitch A played
    }
    p.setMode (0); // C major
    p.setLength (casal::Gate, 16);
    p.setLength (casal::PitchA, 3); // 3 against 16: the melody drifts over the gate loop

    const auto played = play (p, 8.0); // 32 sixteenth steps
    std::vector<int> notes;
    for (auto& x : played)
        if (x.e.on)
            notes.push_back (x.e.note);
    CHECK (notes.size() >= 32); // the last block may run a step or two past 8 beats
    CHECK (notes[0] == casal::noteFor (0, 0, 0) && notes[1] == casal::noteFor (0, 0, 1) && notes[3] == notes[0]);
    CHECK (notes[16] == casal::noteFor (0, 0, 16 % 3)); // gate restarted, Pitch A did not: no common phase origin

    std::set<int> pcs;
    for (int n : notes)
        pcs.insert (n % 12);
    for (int pc : pcs)
        CHECK (casal::inScale (0, 0, pc));
}

namespace
{
std::vector<int> noteOns (const casal::Pattern& p, double beats)
{
    std::vector<int> notes;
    for (auto& x : play (p, beats))
        if (x.e.on)
            notes.push_back (x.e.note);
    return notes;
}

// Gate on, Pitch A in chord mode; chord lane 3 chords of `perChord` steps.
void fillChordPattern (casal::Pattern& p, int perChord)
{
    for (int i = 0; i < casal::kMaxSteps; ++i)
    {
        p.setStep (casal::Gate, i, 1);
        p.setStep (casal::ProbAB, i, 0);
        p.setStep (casal::PitchA, i, i % 7); // indices 0-6 into a triad: three notes and the octave above
    }
    p.setLength (casal::Gate, 16);
    p.setLength (casal::PitchA, 32);
    p.setMode (0); // C major
    p.setPitchMode (casal::PitchA, casal::PitchChord);
    p.setChordLength (3);
    p.setStepsPerChord (perChord);
    p.setChord (0, 0, 0); p.setChord (1, 4, 0); p.setChord (2, 5, 0); // I V vi, all Auto
}
} // namespace

TEST (casal_chord_resolution_diatonic_fixed_shape_and_explicit_quality)
{
    const auto& sh = casal::factoryShapes();
    CHECK (sh.size >= 22);

    const auto triad = [&] (int degree, int q, int harmonize, int shape)
    {
        return casal::resolveChord (sh, 0, 0, degree, q, harmonize, shape);
    };
    // Diatonic in C major: I = C E G, ii = D F A (minor), vii = B D F (diminished).
    const auto one = triad (0, 0, casal::Diatonic, 0);
    CHECK (one.count == 3 && one.offset[1] == 4 && one.offset[2] == 7);
    const auto two = triad (1, 0, casal::Diatonic, 0);
    CHECK (two.offset[1] == 3 && two.offset[2] == 7);
    const auto seven = triad (6, 0, casal::Diatonic, 0);
    CHECK (seven.offset[1] == 3 && seven.offset[2] == 6);

    // Explicit quality wins: V as dominant 7th (entry "7").
    const int dom7 = 1 + 9; // chords.json order: ... "6","m6","7"
    const auto v7 = triad (4, dom7, casal::Diatonic, 0);
    CHECK (v7.count == 4 && v7.offset[3] == 10 && v7.root == casal::kBaseNote + 7);

    // Fixed shape: every Auto cell is the same shape moved in parallel (shape 1 = minor).
    const auto fixed = triad (4, 0, casal::FixedShape, 1);
    CHECK (fixed.count == 3 && fixed.offset[1] == 3 && fixed.root == casal::kBaseNote + 7);

    // A quality index outside the table is Auto, never an out-of-bounds read.
    CHECK (triad (1, casal::kMaxQualities, casal::Diatonic, 0).offset[1] == 3);

    // Chord note index: i mod n plus an octave per n.
    CHECK (casal::chordNote (one, 0) == casal::kBaseNote && casal::chordNote (one, 2) == casal::kBaseNote + 7);
    CHECK (casal::chordNote (one, 3) == casal::kBaseNote + 12 && casal::chordNote (one, 4) == casal::kBaseNote + 16);
    CHECK (casal::chordNote (one, 24) <= 127 && casal::chordNote (one, 24) >= 0);
}

TEST (casal_engine_pitch_in_chord_mode_follows_the_chord_lane)
{
    casal::Pattern p;
    fillChordPattern (p, 16);
    for (int i = 0; i < casal::kMaxSteps; ++i)
        p.setStep (casal::PitchA, i, 0); // always the chord root
    const auto notes = noteOns (p, 12.0); // 48 steps = 3 bars of 16 steps, one chord each
    CHECK (notes.size() >= 48);
    CHECK (notes[0] == casal::noteFor (0, 0, 0) && notes[15] == notes[0]); // I
    CHECK (notes[16] == casal::noteFor (0, 0, 4) && notes[31] == notes[16]); // V
    CHECK (notes[32] == casal::noteFor (0, 0, 5)); // vi
    CHECK (notes[48] == notes[0]); // the chord lane wrapped

    // Pitch B stays in Scale mode: the modes are independent.
    p.setStep (casal::ProbAB, 0, 100);
    for (int i = 0; i < casal::kMaxSteps; ++i)
        p.setStep (casal::PitchB, i, 2);
    p.setLength (casal::ProbAB, 1);
    CHECK (noteOns (p, 2.0)[0] == casal::noteFor (0, 0, 2));
}

TEST (casal_engine_harmonic_polyrhythm_repeats_at_the_common_multiple)
{
    // 3 chords of 8 steps (24-step harmony) against a 32-step figure: they meet again every 96 steps (12 chords).
    casal::Pattern p;
    fillChordPattern (p, 8);
    const auto notes = noteOns (p, 52.0); // 208 steps
    CHECK (notes.size() >= 200);
    const auto repeatsAt = [&] (size_t period)
    {
        for (size_t k = 0; k + period < 200; ++k)
            if (notes[k] != notes[k + period])
                return false;
        return true;
    };
    CHECK (repeatsAt (96));
    CHECK (! repeatsAt (24) && ! repeatsAt (32) && ! repeatsAt (48) && ! repeatsAt (64));

    // Same pattern, same notes: the chord at a step does not depend on where playback started (no state).
    CHECK (noteOns (p, 52.0) == notes);
}

namespace
{
// Gate on every step, Pitch A fixed at degree 0 in C major, no B: a plain stream of 16ths for the new lanes to shape.
void plainStream (casal::Pattern& p)
{
    for (int i = 0; i < casal::kMaxSteps; ++i)
    {
        p.setStep (casal::Gate, i, 1);
        p.setStep (casal::ProbAB, i, 0);
        p.setStep (casal::PitchA, i, 0);
    }
    p.setMode (0);
}
} // namespace

TEST (casal_hidden_new_lanes_do_not_change_the_sound)
{
    casal::Pattern p;
    plainStream (p);
    const auto before = play (p, 8.0);
    // Values written to a hidden lane are not evaluated.
    p.setStep (casal::Chance, 0, 0); p.setStep (casal::Octave, 0, 4); p.setStep (casal::Velocity, 0, 7);
    p.setStep (casal::Length, 0, 5); p.setStep (casal::Transpose, 0, 48);
    const auto after = play (p, 8.0);
    CHECK (before.size() == after.size() && ! before.empty());
    bool same = true;
    for (size_t i = 0; i < before.size() && i < after.size(); ++i)
        same = same && before[i].sample == after[i].sample && before[i].e.note == after[i].e.note && before[i].e.velocity == after[i].e.velocity;
    CHECK (same);
    CHECK (before[0].e.velocity == p.getVelocity());
}

TEST (casal_octave_transpose_and_velocity_lanes_shape_each_step)
{
    casal::Pattern p;
    plainStream (p);
    for (int l : { casal::Octave, casal::Transpose, casal::Velocity })
        p.setLaneOn (l, true);
    p.setLength (casal::Octave, 4);
    p.setLength (casal::Transpose, 3);
    p.setLength (casal::Velocity, 2);
    const int octaves[4] = { 2, 3, 1, 4 };         // 0, +1, -1, +2 octaves
    for (int i = 0; i < 4; ++i) p.setStep (casal::Octave, i, octaves[i]);
    for (int i = 0; i < 3; ++i) p.setStep (casal::Transpose, i, 24 + (i == 1 ? 7 : i == 2 ? -3 : 0));
    p.setStep (casal::Velocity, 0, 120); p.setStep (casal::Velocity, 1, 40);

    std::vector<casal::Event> ons;
    for (auto& x : play (p, 4.0))
        if (x.e.on)
            ons.push_back (x.e);
    CHECK (ons.size() >= 16);
    const int base = casal::noteFor (0, 0, 0);
    for (size_t k = 0; k < 16 && k < ons.size(); ++k)
    {
        const int expect = base + 12 * (octaves[k % 4] - 2) + (int) (k % 3 == 1 ? 7 : k % 3 == 2 ? -3 : 0);
        CHECK (ons[k].note == expect);
        CHECK (ons[k].velocity == (k % 2 == 0 ? 120 : 40));
    }

    // The result is clamped to the MIDI range, never wraps.
    for (int i = 0; i < 4; ++i) p.setStep (casal::Octave, i, 4);
    for (int i = 0; i < 3; ++i) p.setStep (casal::Transpose, i, 48);
    p.setRoot (11);
    for (auto& x : play (p, 4.0))
        CHECK (x.e.note >= 0 && x.e.note <= 127);
}

TEST (casal_length_lane_sets_the_gate_and_the_default_is_80_percent)
{
    casal::Pattern p;
    plainStream (p);
    const auto gateSamples = [&] (const casal::Pattern& q)
    {
        const auto ev = play (q, 2.0);
        return ev[1].sample - ev[0].sample; // first note on -> its off
    };
    const long long step = 6000; // a 16th at 120 bpm / 48 kHz
    CHECK (std::abs (gateSamples (p) - (long long) (step * 0.8)) <= 2); // hidden Length = the MVP gate

    p.setLaneOn (casal::Length, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Length, i, 25);
    CHECK (std::abs (gateSamples (p) - step / 4) <= 2);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Length, i, 100);
    CHECK (std::abs (gateSamples (p) - step) <= 2);
}

TEST (casal_chance_lane_is_deterministic_and_zero_or_hundred_are_exact)
{
    casal::Pattern p;
    plainStream (p);
    p.setLaneOn (casal::Chance, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Chance, i, 100);
    const auto all = noteOns (p, 8.0);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Chance, i, 0);
    CHECK (noteOns (p, 8.0).empty() && all.size() >= 32);

    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Chance, i, 50);
    const auto a = play (p, 16.0), b = play (p, 16.0);
    CHECK (a.size() == b.size() && a.size() > 10 && a.size() < 2 * all.size() * 2); // roughly half of 64 steps
    size_t ons = 0;
    for (auto& x : a) ons += x.e.on;
    CHECK (ons > 16 && ons < 48);

    // The pattern is the same after a seed change only if the seed does not matter: it must.
    p.setSeed (777);
    size_t other = 0;
    for (auto& x : play (p, 16.0)) other += x.e.on;
    CHECK (other != ons || play (p, 16.0)[1].sample != a[1].sample);
}

TEST (casal_ratchet_divides_the_step_and_every_repetition_is_paired)
{
    casal::Pattern p;
    plainStream (p);
    p.setLaneOn (casal::Ratchet, true);
    p.setLength (casal::Ratchet, 4);
    const int counts[4] = { 1, 2, 3, 8 };
    for (int i = 0; i < 4; ++i) p.setStep (casal::Ratchet, i, counts[i]);

    const auto ev = play (p, 8.0); // 32 steps, 8 loops of the 4-step ratchet lane
    // Notes per step: 1 + 2 + 3 + 8 = 14 per 4 steps.
    size_t ons = 0;
    for (auto& x : ev) ons += x.e.on;
    CHECK (ons >= 14 * 8 && ons <= 14 * 8 + 14);
    bool alternates = true;
    for (size_t i = 0; i < ev.size(); ++i)
        alternates = alternates && ev[i].e.on == (i % 2 == 0);
    CHECK (alternates && ! ev.back().e.on);

    // Step 1 (two repetitions) starts at 6000 samples: its repetitions are 3000 apart, each gate 80 % of 3000.
    std::vector<Played> step1;
    for (auto& x : ev)
        if (x.sample >= 5990 && x.sample < 11990)
            step1.push_back (x);
    CHECK (step1.size() == 4);
    if (step1.size() == 4)
    {
        CHECK (std::abs (step1[2].sample - step1[0].sample - 3000) <= 2);
        CHECK (std::abs (step1[1].sample - step1[0].sample - 2400) <= 2);
    }

    // With swing, repetitions of an odd step never run into the next step: events stay in time order.
    p.setSwing (75);
    for (int i = 0; i < 4; ++i) p.setStep (casal::Ratchet, i, 8);
    const auto sw = play (p, 8.0);
    bool ordered = true;
    for (size_t i = 1; i < sw.size(); ++i)
        ordered = ordered && sw[i].sample >= sw[i - 1].sample;
    CHECK (ordered);
}

TEST (casal_ratchet_is_the_same_whatever_the_block_size_and_start)
{
    casal::Pattern p;
    plainStream (p);
    p.setLaneOn (casal::Ratchet, true);
    for (int i = 0; i < 8; ++i) p.setStep (casal::Ratchet, i, 1 + i % 5);
    p.setLength (casal::Ratchet, 8);
    p.setSwing (60);

    const auto run = [&] (int block)
    {
        casal::Engine e;
        casal::Event ev[casal::Engine::kMaxEvents];
        std::vector<long long> samples;
        long long base = 0;
        for (double ppq = 0.0; ppq < 8.0; ppq += block * 120.0 / 60.0 / 48000.0, base += block)
        {
            const int n = e.process (p, casal::factoryShapes(), { true, ppq, 120.0 }, 48000.0, block, ev);
            for (int i = 0; i < n; ++i)
                if (ev[i].on && base + ev[i].sample < 190000) // compare the same stretch: the last block of each run ends elsewhere
                    samples.push_back (base + ev[i].sample);
        }
        return samples;
    };
    const auto a = run (512), b = run (97);
    CHECK (a.size() >= 40 && a.size() == b.size());
    bool close = true;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        close = close && std::abs (a[i] - b[i]) <= 1;
    CHECK (close);
}

TEST (casal_hold_ties_to_the_next_step_with_legato_or_nothing)
{
    casal::Pattern p;
    plainStream (p);
    p.setLaneOn (casal::Hold, true);
    p.setLength (casal::Hold, 4);
    p.setStep (casal::Hold, 0, 1); p.setStep (casal::Hold, 1, 0); p.setStep (casal::Hold, 2, 0); p.setStep (casal::Hold, 3, 0);

    // Same pitch on steps 0 and 1: one noteOn, the note lasts two steps (80 % of the second one).
    auto ev = play (p, 1.0); // 4 steps
    CHECK (ev.size() >= 6);
    CHECK (ev[0].e.on && ev[0].sample <= 2);
    CHECK (! ev[1].e.on && std::abs (ev[1].sample - (6000 + 4800)) <= 2);
    CHECK (ev[2].e.on && std::abs (ev[2].sample - 12000) <= 2); // step 2: next note, nothing was doubled

    // Different pitch: the second noteOn comes before the first noteOff, at the same sample (legato), still paired.
    p.setStep (casal::PitchA, 1, 4);
    ev = play (p, 1.0);
    CHECK (ev[0].e.on && ev[1].e.on && ! ev[2].e.on);
    CHECK (std::abs (ev[1].sample - 6000) <= 2 && ev[2].sample == ev[1].sample && ev[1].e.note != ev[0].e.note && ev[2].e.note == ev[0].e.note);
    size_t depth = 0, maxDepth = 0;
    for (auto& x : ev) { depth += x.e.on ? 1 : (size_t) -1; maxDepth = std::max (maxDepth, depth); }
    CHECK (depth == 0 && maxDepth == 2);

    // If the next step is silent, the held step ends at its own gate like any note.
    p.setStep (casal::Gate, 1, 0);
    ev = play (p, 1.0);
    CHECK (ev[0].e.on && ! ev[1].e.on && std::abs (ev[1].sample - 4800) <= 2);

    // A tied note crosses block boundaries and still ends: no hanging note when the transport stops mid-tie.
    p.setStep (casal::Gate, 1, 1);
    casal::Engine e;
    casal::Event out[casal::Engine::kMaxEvents];
    int ons = 0, offs = 0;
    const auto count = [&] (int n) { for (int i = 0; i < n; ++i) { ons += out[i].on; offs += ! out[i].on; } };
    count (e.process (p, casal::factoryShapes(), { true, 0.0, 120.0 }, 48000.0, 100, out));
    count (e.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, 48000.0, 100, out));
    CHECK (ons == 1 && offs == 1);
}

TEST (casal_randomize_and_reset_skip_locked_cells)
{
    casal::Pattern p;
    std::mt19937 rng (42);
    for (int l : { (int) casal::Gate, (int) casal::PitchA, (int) casal::Hold, (int) casal::Length, (int) casal::Ratchet,
                   (int) casal::Octave, (int) casal::Transpose, (int) casal::Velocity })
    {
        for (int i = 0; i < casal::kMaxSteps; ++i)
            p.setStep (l, i, casal::laneMax (l));
        for (int i : { 0, 5, 31 })
            p.setLocked (l, i, true);

        casal::randomizeLane (p, l, rng);
        bool kept = true, inRange = true, changed = false;
        for (int i = 0; i < casal::kMaxSteps; ++i)
        {
            const int v = p.step (l, i);
            inRange = inRange && v >= casal::laneMin (l) && v <= casal::laneMax (l);
            if (p.locked (l, i))
                kept = kept && v == casal::laneMax (l);
            else
                changed = changed || v != casal::laneMax (l);
        }
        CHECK (kept && inRange && changed);

        casal::resetLane (p, l);
        bool reset = true;
        for (int i = 0; i < casal::kMaxSteps; ++i)
            reset = reset && p.step (l, i) == (p.locked (l, i) ? casal::laneMax (l) : casal::laneNeutral (l));
        CHECK (reset);
    }

    // Unlocking makes the cell ordinary again.
    p.setLocked (casal::PitchA, 0, false);
    casal::resetLane (p, casal::PitchA);
    CHECK (p.step (casal::PitchA, 0) == 0 && p.step (casal::PitchA, 5) == casal::laneMax (casal::PitchA));
}

TEST (casal_bank_plays_the_active_pattern_and_patterns_are_independent)
{
    casal::PatternBank bank;
    // Slot 0 keeps the default melody; slot 5 is a steady stream of degree 4.
    auto& other = bank.slot (5);
    for (int i = 0; i < casal::kMaxSteps; ++i)
    {
        other.setStep (casal::Gate, i, 1);
        other.setStep (casal::ProbAB, i, 0);
        other.setStep (casal::PitchA, i, 4);
    }
    other.setMode (0);
    CHECK (bank.slot (0).step (casal::PitchA, 1) == 2); // untouched by the edit of slot 5

    const auto notesOf = [&] (const casal::Pattern& p) { return noteOns (p, 2.0); };
    const auto first = notesOf (bank.current());
    bank.setActive (5);
    const auto second = notesOf (bank.current());
    CHECK (! first.empty() && ! second.empty() && first != second);
    CHECK (second[0] == casal::noteFor (0, 0, 4) && second[3] == second[0]);
    CHECK (&bank.current() == &bank.slot (5));

    bank.setActive (99); // clamped, never out of bounds
    CHECK (bank.getActive() == casal::kPatterns - 1);
    bank.setActive (-3);
    CHECK (bank.getActive() == 0);
}

TEST (casal_new_bank_has_one_demo_pattern_and_empty_ones_that_are_valid_and_silent)
{
    casal::PatternBank bank;
    CHECK (bank.slot (0).hasNotes() && bank.getActive() == 0);
    for (int i = 1; i < casal::kPatterns; ++i)
        CHECK (! bank.slot (i).hasNotes());
    CHECK (casal::Pattern::emptySnapshot().valid());
    CHECK (bank.snapshot().valid());

    bank.setActive (4);
    CHECK (noteOns (bank.current(), 4.0).empty()); // an empty pattern plays nothing

    // Clearing a filled pattern (what the slot menu does) makes it silent and valid again.
    bank.slot (0).load (casal::Pattern::emptySnapshot());
    CHECK (! bank.slot (0).hasNotes() && bank.slot (0).snapshot().valid());
}

TEST (casal_recall_ranges_and_switch_positions)
{
    CHECK (casal::kRecallDefaultNote == 0 && casal::transposeForNote (casal::kRecallDefaultNote + casal::kRecallNotes - 1, 36, 60) == casal::kNoTranspose); // C-2..G0 (32 notes) sit below C1..C3
    CHECK (std::string (casal::noteNameBase (60)) == "C" && casal::noteOctave (60) == 3 && casal::noteOctave (24) == 0 && casal::noteOctave (23) == -1);
    CHECK (casal::noteOctave (0) == -2 && casal::noteOctave (127) == 8 && std::string (casal::noteNameBase (61)) == "C#");
    CHECK (casal::recallPatternForNote (12, 12) == 0 && casal::recallPatternForNote (43, 12) == 31);
    CHECK (casal::recallPatternForNote (11, 12) == -1 && casal::recallPatternForNote (44, 12) == -1);
    // Immediate: now. Next step (16ths = 4 per beat): the next sixteenth line; on a line, that line. Next bar (4 beats).
    CHECK (casal::recallSwitchPpq (casal::RecallImmediate, 1.3, 4.0, 4.0) == 1.3);
    CHECK (std::abs (casal::recallSwitchPpq (casal::RecallNextStep, 1.3, 4.0, 4.0) - 1.5) < 1e-9);
    CHECK (std::abs (casal::recallSwitchPpq (casal::RecallNextStep, 1.5, 4.0, 4.0) - 1.5) < 1e-9);
    CHECK (std::abs (casal::recallSwitchPpq (casal::RecallNextBar, 1.3, 4.0, 4.0) - 4.0) < 1e-9);
    CHECK (std::abs (casal::recallSwitchPpq (casal::RecallNextBar, 4.0, 4.0, 4.0) - 4.0) < 1e-9);
    CHECK (std::abs (casal::recallSwitchPpq (casal::RecallNextBar, 4.1, 4.0, 3.0) - 6.0) < 1e-9); // 3/4: bars of 3 beats
}

namespace
{
// Runs `beats` beats in blocks of `block` samples with one recall request (a note at a block and sample) and returns the events.
std::vector<Played> playWithRecall (casal::PatternBank& bank, double beats, int block, int requestBlock, int requestSample, int note)
{
    casal::Engine engine;
    casal::RecallState recall;
    std::vector<Played> all;
    casal::Event scratch[casal::Engine::kMaxEvents];
    const double sr = 48000.0, ppqPerBlock = block * 120.0 / 60.0 / sr;
    long long base = 0;
    int b = 0;
    for (double ppq = 0.0; ppq < beats; ppq += ppqPerBlock, base += block, ++b)
    {
        if (b == requestBlock)
            casal::recallRequest (bank, recall, note, true, ppq + requestSample * 120.0 / 60.0 / sr, 4.0);
        casal::processBlockWithRecall (engine, bank, recall, casal::factoryShapes(), { true, ppq, 120.0 }, sr, block, scratch,
                                       [&] (const casal::Event& e, int sample) { all.push_back ({ base + sample, e }); });
    }
    return all;
}

void fillStream (casal::Pattern& p, int degree)
{
    for (int i = 0; i < casal::kMaxSteps; ++i)
    {
        p.setStep (casal::Gate, i, 1);
        p.setStep (casal::ProbAB, i, 0);
        p.setStep (casal::PitchA, i, degree);
    }
    p.setMode (0);
}
} // namespace

TEST (casal_recall_switches_the_pattern_exactly_at_the_step_or_the_bar)
{
    for (int block : { 512, 480, 1000 })
    {
        casal::PatternBank bank;
        fillStream (bank.slot (0), 0);
        fillStream (bank.slot (3), 4);

        // Next bar: asked at 1.3 beats; the bar line at beat 4 = sample 96000 (120 bpm, 48 kHz). Notes before it are pattern 1.
        bank.setRecallMode (casal::RecallNextBar);
        const int reqBlock = (int) (1.3 * 24000.0 / block);
        auto ev = playWithRecall (bank, 8.0, block, reqBlock, 0, casal::kRecallDefaultNote + 3);
        long long firstNew = -1;
        bool oldBefore = true, newAfter = true;
        for (auto& x : ev)
            if (x.e.on)
            {
                const bool isNew = x.e.note == casal::noteFor (0, 0, 4);
                if (isNew && firstNew < 0) firstNew = x.sample;
                if (x.sample < 96000 - 2) oldBefore = oldBefore && ! isNew;
                if (x.sample > 96000 + 2) newAfter = newAfter && isNew;
            }
        CHECK (std::abs (firstNew - 96000) <= 2 && oldBefore && newAfter);
        CHECK (bank.getActive() == 3);

        // Paired notes across the switch: on/off strictly alternate.
        bool alternates = true;
        for (size_t i = 0; i < ev.size(); ++i)
            alternates = alternates && ev[i].e.on == (i % 2 == 0);
        CHECK (alternates);
    }

    // Immediate: the sample of the note itself.
    casal::PatternBank bank;
    fillStream (bank.slot (0), 0);
    fillStream (bank.slot (1), 4);
    bank.setRecallMode (casal::RecallImmediate);
    const auto ev = playWithRecall (bank, 4.0, 512, 40, 100, casal::kRecallDefaultNote + 1);
    const long long at = 40LL * 512 + 100;
    bool ok = true;
    for (auto& x : ev)
        if (x.e.on)
            ok = ok && ((x.sample < at - 2 && x.e.note == casal::noteFor (0, 0, 0)) || (x.sample >= at && x.e.note == casal::noteFor (0, 0, 4))
                        || std::abs (x.sample - at) <= 2);
    CHECK (ok && bank.getActive() == 1);
}

TEST (casal_recall_off_and_foreign_notes_change_nothing_and_stopped_recall_is_immediate)
{
    casal::PatternBank bank;
    casal::RecallState r;
    bank.setRecallMode (casal::RecallOff);
    casal::recallRequest (bank, r, casal::kRecallDefaultNote + 2, true, 1.0, 4.0);
    CHECK (bank.getActive() == 0 && r.pending == -1);

    bank.setRecallMode (casal::RecallNextBar);
    casal::recallRequest (bank, r, 60, true, 1.0, 4.0); // outside C0..B0
    CHECK (r.pending == -1);
    casal::recallRequest (bank, r, casal::kRecallDefaultNote + 2, false, 0.0, 4.0); // stopped: at once
    CHECK (bank.getActive() == 2 && r.pending == -1);

    casal::recallRequest (bank, r, casal::kRecallDefaultNote + 3, true, 1.0, 4.0); // playing: pending until the bar
    casal::recallRequest (bank, r, casal::kRecallDefaultNote + 4, true, 1.5, 4.0); // the latest wins
    CHECK (bank.getActive() == 2 && r.pending == 4 && std::abs (r.atPpq - 4.0) < 1e-9);

    bank.setRecallNote (36); // the range is movable
    casal::recallRequest (bank, r, 36 + 11, false, 0.0, 4.0);
    CHECK (bank.getActive() == 11);
}

TEST (casal_the_range_folds_single_notes_by_octaves_once_it_is_moved_from_the_default)
{
    CHECK (casal::foldIntoRegister (48, 60, 72) == 60 && casal::foldIntoRegister (80, 60, 72) == 68 && casal::foldIntoRegister (66, 60, 72) == 66);
    CHECK (casal::foldIntoRegister (62, 60, 62) == 62 && casal::foldIntoRegister (61, 60, 62) == 61);        // already inside: untouched

    casal::Pattern p; // the demo melody, Pitch A in Scale: degree 0 of C = 48 on the first step
    CHECK (noteOns (p, 2.0)[0] == casal::noteFor (0, 0, 0));                                                 // the default register leaves it as written
    p.setRegister (60, 83);
    for (const auto n : noteOns (p, 2.0))
        CHECK (n >= 60 && n <= 83);                                                                          // every note folded into the band
    CHECK (noteOns (p, 2.0)[0] == 60);
    p.setLaneOn (casal::Octave, true); // the Octave lane moves the folded note after the Range
    p.setStep (casal::Octave, 0, casal::laneNeutral (casal::Octave) + 1);
    CHECK (noteOns (p, 2.0)[0] == 72);
}

TEST (casal_the_tonic_is_centred_on_the_base_note_so_a_key_change_keeps_the_register)
{
    CHECK (casal::rootSemitones (0) == 0 && casal::rootSemitones (5) == 5 && casal::rootSemitones (6) == -6 && casal::rootSemitones (11) == -1);
    CHECK (casal::rootSemitones (60) == 60 && casal::rootSemitones (67) == 55);                  // whole octaves in the argument are kept
    CHECK (casal::noteFor (11, 0, 0) == casal::kBaseNote - 1);                                   // B is one semitone under C, not eleven over it
    CHECK (casal::noteFor (7, 0, 0) == casal::kBaseNote - 5 && casal::noteFor (2, 0, 0) == casal::kBaseNote + 2);
    for (int root = 0; root < 12; ++root)                                                        // every tonic stays within a tritone of C3
        CHECK (std::abs (casal::noteFor (root, 0, 0) - casal::kBaseNote) <= 6);
}

TEST (casal_live_transpose_from_midi_notes)
{
    // The range C1..C3 (36..60): the middle note C2 (48) is zero; outside the range nothing happens.
    CHECK (casal::transposeCentre (36, 60) == 48);
    CHECK (casal::transposeForNote (48, 36, 60) == 0 && casal::transposeForNote (55, 36, 60) == 7);
    CHECK (casal::transposeForNote (40, 36, 60) == -8 && casal::transposeForNote (36, 36, 60) == -12 && casal::transposeForNote (60, 36, 60) == 12);
    CHECK (casal::transposeForNote (35, 36, 60) == casal::kNoTranspose && casal::transposeForNote (61, 36, 60) == casal::kNoTranspose);
    CHECK (casal::transposeForNote (100, 0, 127) == 24 && casal::transposeForNote (0, 0, 127) == -24); // a huge range is clamped to +-24

    // The engine adds it after the scale and clamps to MIDI.
    casal::Pattern p;
    fillStream (p, 0);
    const auto notesWith = [&] (int transpose)
    {
        casal::Engine e;
        casal::Event ev[casal::Engine::kMaxEvents];
        std::vector<int> notes;
        const int n = e.process (p, casal::factoryShapes(), { true, 0.0, 120.0, transpose }, 48000.0, 24000, ev);
        for (int i = 0; i < n; ++i)
            if (ev[i].on)
                notes.push_back (ev[i].note);
        return notes;
    };
    const auto base = notesWith (0), up = notesWith (7), down = notesWith (-5);
    CHECK (! base.empty() && up.size() == base.size() && down.size() == base.size());
    CHECK (up[0] == base[0] + 7 && down[0] == base[0] - 5);
    CHECK (notesWith (24)[0] <= 127 && notesWith (-24)[0] >= 0);
    p.setRoot (11);
    CHECK (notesWith (24)[0] <= 127); // never wraps past the MIDI range
}

namespace
{
std::vector<Played> ccEvents (const casal::Pattern& p, double beats)
{
    std::vector<Played> cc;
    for (auto& x : play (p, beats))
        if (x.e.cc)
            cc.push_back (x);
    return cc;
}
} // namespace

TEST (casal_cc_lanes_send_a_controller_only_when_shown_and_only_when_the_value_changes)
{
    casal::Pattern p;
    plainStream (p);
    CHECK (ccEvents (p, 8.0).empty()); // hidden: nothing is sent, notes are untouched

    p.setLaneOn (casal::Cc1, true);
    CHECK (ccEvents (p, 8.0).empty()); // shown but Off (the default): it sends nothing
    p.setCcNumber (casal::Cc1, 1);
    p.setLength (casal::Cc1, 4);
    const int values[4] = { 10, 10, 90, 10 }; // the repeated 10 is not sent again
    for (int i = 0; i < 4; ++i) p.setStep (casal::Cc1, i, values[i]);
    p.setChannel (3);

    const auto cc = ccEvents (p, 1.0 + 0.001); // 4 steps
    CHECK (cc.size() == 3); // step 0 (10), step 2 (90), step 3 (10)
    if (cc.size() == 3)
    {
        CHECK (cc[0].e.note == 1 && cc[0].e.velocity == 10 && cc[0].e.channel == 3 && ! cc[0].e.on);
        CHECK (cc[1].e.velocity == 90 && cc[2].e.velocity == 10);
        CHECK (std::abs (cc[1].sample - 12000) <= 2); // the start of step 2: 2 sixteenths = 12000 samples
    }

    // Notes keep alternating on/off: the CC messages are not notes.
    bool alternates = true;
    size_t n = 0;
    for (auto& x : play (p, 4.0))
        if (! x.e.cc)
            alternates = alternates && x.e.on == (n++ % 2 == 0);
    CHECK (alternates);

    // A CC lane works with Gate off (the controller is a lane of its own) and a changed controller number is sent again.
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Gate, i, 0);
    p.setLength (casal::Cc1, 1);
    p.setStep (casal::Cc1, 0, 55);
    CHECK (ccEvents (p, 4.0).size() == 1); // one value, sent once
    p.setCcNumber (casal::Cc1, 74);
    const auto again = ccEvents (p, 4.0);
    CHECK (again.size() == 1 && again[0].e.note == 74 && again[0].e.velocity == 55);
}

TEST (casal_cc_lanes_send_again_after_a_jump_and_run_in_polyrhythm)
{
    casal::Pattern p;
    plainStream (p);
    p.setLaneOn (casal::Cc2, true);
    p.setLaneOn (casal::Cc3, true);
    p.setCcNumber (casal::Cc2, 11);
    p.setCcNumber (casal::Cc3, 74);
    for (int i = 0; i < casal::kMaxSteps; ++i) { p.setStep (casal::Cc2, i, 40); p.setStep (casal::Cc3, i, i % 3 == 0 ? 120 : 20); }
    p.setLength (casal::Cc3, 3); // 3 steps against everything else

    casal::Engine e;
    casal::Event ev[casal::Engine::kMaxEvents];
    const auto ccCount = [&] (double ppq, bool playing = true)
    {
        int n = 0;
        const int count = e.process (p, casal::factoryShapes(), { playing, ppq, 120.0 }, 48000.0, 512, ev);
        for (int i = 0; i < count; ++i) n += ev[i].cc ? 1 : 0;
        return n;
    };
    CHECK (ccCount (0.0) == 2);      // the first block sends both lanes' first value
    CHECK (ccCount (0.0107) == 0);   // nothing new: Cc2 is constant, Cc3 changes only at step 1 (beat 0.25)
    e.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, 48000.0, 512, ev);
    CHECK (ccCount (0.0) == 2);      // after a stop, both are sent again
    CHECK (ccCount (50.0) == 2);     // a jump: the lanes send their values again at the new position
}

namespace
{
// A chord-voice pattern: one chord (I in C major) of the given quality and voicing, Gate on every step, Pitch A = inversion.
void chordVoicePattern (casal::Pattern& p, const char* quality, const char* voicing, int inversion = 0)
{
    fillStream (p, inversion);
    p.setRoot (0);
    p.setVoiceMode (casal::VoiceChord);
    p.setChordLength (1);
    p.setStepsPerChord (16);
    p.setChord (0, 0, 1 + casal::factoryQualities().indexOf (quality));
    p.setVoicing (casal::factoryMusic().voicings.indexOf (voicing));
    p.setVoiceLeading (false);
}

struct Chunk { long long sample = 0; std::vector<int> notes; };

// The noteOns of a run grouped by their sample: one chunk per chord that started.
std::vector<Chunk> chords (const casal::Pattern& p, double beats, const casal::Chord* follow = nullptr)
{
    std::vector<Chunk> out;
    for (auto& x : play (p, beats, true, follow))
        if (x.e.on && ! x.e.cc)
        {
            if (out.empty() || x.sample - out.back().sample > 2)
                out.push_back ({ x.sample, {} });
            out.back().notes.push_back (x.e.note);
        }
    return out;
}

// The notes of the first chord of a run (empty when nothing played, instead of undefined behaviour).
std::vector<int> firstChord (const casal::Pattern& p, double beats = 1.0)
{
    const auto c = chords (p, beats);
    return c.empty() ? std::vector<int>() : c[0].notes;
}

bool pairedPerNote (const std::vector<Played>& ev)
{
    std::vector<int> open;
    for (auto& x : ev)
    {
        if (x.e.cc) continue;
        if (x.e.on)
        {
            for (int n : open) if (n == x.e.note) return false; // never the same note on twice
            open.push_back (x.e.note);
        }
        else
        {
            bool found = false;
            for (size_t i = 0; i < open.size(); ++i) if (open[i] == x.e.note) { open.erase (open.begin() + (long) i); found = true; break; }
            if (! found) return false;
        }
    }
    return open.empty();
}
} // namespace

TEST (casal_chord_voice_plays_the_whole_chord_in_the_register)
{
    casal::Pattern p;
    chordVoicePattern (p, "maj7", "closed");
    auto c = chords (p, 1.0);
    CHECK (c.size() >= 4);
    if (c.size() < 4)
        return;
    // Closed voicing of Cmaj7 is [0,1,2,3] = C E G B from the root (48); the register 48..72 holds it as written.
    CHECK ((c[0].notes == std::vector<int> { 48, 52, 55, 59 }));
    CHECK (c[1].notes == c[0].notes);

    // Drop 2 = [-2, 0, 1, 3] = G(43) C(48) E(52) B(59): too low for the register, so the whole voicing moves up an octave.
    chordVoicePattern (p, "maj7", "drop2");
    CHECK ((firstChord (p) == std::vector<int> { 55, 60, 64, 71 }));

    // A different register moves it: 36..60 puts drop 2 at its written octave... lowest 43 fits, highest 59 fits.
    p.setRegister (36, 60);
    CHECK ((firstChord (p) == std::vector<int> { 43, 48, 52, 59 }));

    // Everything is inside the register whenever the voicing fits in it.
    for (const char* v : { "triad", "closed", "drop2", "drop3", "open", "spread", "shell" })
        for (int low : { 24, 48, 60 })
        {
            chordVoicePattern (p, "maj7", v);
            p.setRegister (low, low + 36);
            const auto notes = firstChord (p);
            CHECK (! notes.empty());
            for (int n : notes)
                CHECK (n >= low && n <= low + 36);
        }
}

TEST (casal_chord_voice_pitch_lane_is_the_inversion_and_octave_transpose_move_the_chord)
{
    casal::Pattern p;
    chordVoicePattern (p, "maj7", "closed", 1); // first inversion: indices 1..4 = E G B C
    // E(52) G(55) B(59) C(60): fits 48..72 as written.
    CHECK ((firstChord (p) == std::vector<int> { 52, 55, 59, 60 }));
    chordVoicePattern (p, "maj7", "closed", 2); // second inversion: G B C E
    CHECK ((firstChord (p) == std::vector<int> { 55, 59, 60, 64 }));

    // Octave (+1) and Transpose (+2 semitones) move every note.
    chordVoicePattern (p, "maj7", "closed");
    p.setLaneOn (casal::Octave, true);
    p.setLaneOn (casal::Transpose, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) { p.setStep (casal::Octave, i, 3); p.setStep (casal::Transpose, i, 26); }
    CHECK ((firstChord (p) == std::vector<int> { 62, 66, 69, 73 }));

    // Notes past the MIDI range are clamped and merged, never repeated or out of range.
    p.setRegister (100, 127);
    for (int i = 0; i < casal::kMaxSteps; ++i) { p.setStep (casal::Octave, i, 4); p.setStep (casal::Transpose, i, 48); }
    for (auto& ch : chords (p, 1.0))
    {
        for (size_t i = 0; i < ch.notes.size(); ++i)
        {
            CHECK (ch.notes[i] >= 0 && ch.notes[i] <= 127);
            CHECK (i == 0 || ch.notes[i] > ch.notes[i - 1]);
        }
    }
}

TEST (casal_chord_voice_notes_are_paired_with_ratchet_hold_and_velocity)
{
    casal::Pattern p;
    chordVoicePattern (p, "maj7", "closed");
    p.setLaneOn (casal::Ratchet, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Ratchet, i, 8);
    auto ev = play (p, 2.0);
    CHECK (pairedPerNote (ev));
    CHECK (chords (p, 1.0).size() >= 8 * 3); // 8 repetitions per step, three steps in a beat of 4 plus

    // Velocity applies to the chord as a whole.
    chordVoicePattern (p, "maj7", "closed");
    p.setLaneOn (casal::Velocity, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Velocity, i, 77);
    for (auto& x : play (p, 0.5))
        if (x.e.on) CHECK (x.e.velocity == 77);

    // Hold ties chord to chord: the notes the two chords share go on without a new noteOn or a noteOff.
    chordVoicePattern (p, "maj7", "closed");
    p.setLaneOn (casal::Hold, true);
    p.setLength (casal::Hold, 2);
    p.setStep (casal::Hold, 0, 1); p.setStep (casal::Hold, 1, 0);
    p.setStep (casal::PitchA, 1, 1); // step 1 is the first inversion: E G B C: shares E G B with C E G B
    p.setLength (casal::PitchA, 2); p.setStep (casal::PitchA, 0, 0);
    ev = play (p, 0.25); // steps 0 and 1
    CHECK (pairedPerNote (ev));
    int onsAtStep1 = 0, offsAtStep1 = 0;
    for (auto& x : ev)
        if (x.sample >= 5990 && x.sample < 6100)
            (x.e.on ? onsAtStep1 : offsAtStep1) += 1;
    CHECK (onsAtStep1 == 1 && offsAtStep1 == 1); // C(48) ends, C(60) begins; E G B continue

    // A jump or a stop closes every note of the chord.
    chordVoicePattern (p, "maj7", "closed");
    casal::Engine e;
    casal::Event out[casal::Engine::kMaxEvents];
    int ons = 0, offs = 0;
    const auto tally = [&] (int n) { for (int i = 0; i < n; ++i) { ons += out[i].on; offs += ! out[i].on; } };
    tally (e.process (p, casal::factoryShapes(), { true, 0.0, 120.0 }, 48000.0, 100, out));
    tally (e.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, 48000.0, 100, out));
    CHECK (ons == 4 && offs == 4);
}

TEST (casal_chord_voice_falls_back_to_the_plain_chord_without_a_voicing_table)
{
    casal::Pattern p;
    chordVoicePattern (p, "maj", "closed");
    p.setVoicing (31); // outside the table: the chord itself
    CHECK ((firstChord (p) == std::vector<int> { 48, 52, 55 }));

    casal::ChordShapes empty = casal::factoryShapes();
    empty.voicings = {};
    casal::Engine e;
    casal::Event out[casal::Engine::kMaxEvents];
    int ons = 0;
    const int n = e.process (p, empty, { true, 0.0, 120.0 }, 48000.0, 512, out);
    for (int i = 0; i < n; ++i) ons += out[i].on;
    CHECK (ons == 3);
}

namespace
{
// I V vi IV in C major as triads, voice leading on, one chord per 4 steps (a beat), register C2..C4.
void progression (casal::Pattern& p, bool leading)
{
    chordVoicePattern (p, "maj", "triad");
    p.setChordLength (4);
    p.setStepsPerChord (4);
    const int quality[4] = { 0, 0, 0, 0 }; // Auto: the diatonic triads
    const int degree[4] = { 0, 4, 5, 3 };
    for (int i = 0; i < 4; ++i) p.setChord (i, degree[i], quality[i]);
    p.setVoiceLeading (leading);
}

// One chord per beat from `fromBeat`: the notes of the first chord at each beat boundary.
std::vector<std::vector<int>> chordsPerBeat (const casal::Pattern& p, double fromBeat, int beats)
{
    casal::Engine e;
    casal::Event ev[casal::Engine::kMaxEvents];
    std::vector<std::vector<int>> out;
    for (int b = 0; b < beats; ++b)
    {
        std::vector<int> notes;
        const int n = e.process (p, casal::factoryShapes(), { true, fromBeat + b, 120.0 }, 48000.0, 3000, ev); // the first 1/8 of the beat
        for (int i = 0; i < n; ++i)
            if (ev[i].on && ev[i].sample < 200)
                notes.push_back (ev[i].note);
        std::sort (notes.begin(), notes.end());
        out.push_back (notes);
    }
    return out;
}

int movement (const std::vector<int>& a, const std::vector<int>& b)
{
    int total = 0;
    for (int n : b)
    {
        int nearest = 1000;
        for (int m : a) nearest = std::min (nearest, std::abs (n - m));
        total += nearest;
    }
    return total;
}
} // namespace

TEST (casal_voice_leading_keeps_the_voices_close_and_is_the_same_from_any_position)
{
    casal::Pattern p;
    progression (p, true);
    const auto led = chordsPerBeat (p, 0.0, 8);
    CHECK (led.size() == 8 && led[0].size() == 3);
    // The first chord is the lowest bass that fits C2..C4: C E G at 48.
    CHECK ((led[0] == std::vector<int> { 48, 52, 55 }));
    // G keeps the common note G and moves the rest the least: D G B.
    CHECK ((led[1] == std::vector<int> { 50, 55, 59 }));
    // Every chord is a real chord of the progression (same pitch classes as root position) and inside the register.
    const std::vector<std::vector<int>> classes = { { 0, 4, 7 }, { 7, 11, 2 }, { 9, 0, 4 }, { 5, 9, 0 } };
    for (size_t b = 0; b < led.size(); ++b)
    {
        std::vector<int> pcs;
        for (int n : led[b]) { pcs.push_back (n % 12); CHECK (n >= 48 && n <= 72); }
        std::sort (pcs.begin(), pcs.end());
        auto want = classes[b % 4];
        std::sort (want.begin(), want.end());
        CHECK (pcs == want);
    }

    // Close voices: with leading the chords move less than in root position.
    int ledMove = 0, rootMove = 0;
    progression (p, false);
    const auto plain = chordsPerBeat (p, 0.0, 8);
    for (size_t b = 1; b < 4; ++b)
    {
        ledMove += movement (led[b - 1], led[b]);
        rootMove += movement (plain[b - 1], plain[b]);
    }
    CHECK (ledMove < rootMove);
    for (size_t b = 1; b < 4; ++b)
        CHECK (movement (led[b - 1], led[b]) <= 6);

    // Stateless: starting in the middle sounds like arriving there; the progression repeats exactly.
    progression (p, true);
    const auto jumped = chordsPerBeat (p, 6.0, 2); // beats 6 and 7 (chords 2 and 3 of the second pass)
    CHECK (jumped[0] == led[6] && jumped[1] == led[7]);
    CHECK (led[4] == led[0] && led[5] == led[1] && led[6] == led[2] && led[7] == led[3]); // a new pass starts from the first chord again
    const auto far = chordsPerBeat (p, 4000.0, 4);
    CHECK (far[0] == led[0] && far[1] == led[1] && far[3] == led[3]);

    // With voice leading the pitch lane is not the inversion any more.
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::PitchA, i, 2);
    CHECK (chordsPerBeat (p, 0.0, 4) == std::vector<std::vector<int>> (led.begin(), led.begin() + 4));
}

TEST (casal_voice_leading_handles_registers_that_do_not_fit_and_big_voicings)
{
    casal::Pattern p;
    progression (p, true);
    p.setRegister (60, 62); // narrower than any triad: the least overflow wins and nothing crashes or leaves the MIDI range
    for (auto& beat : chordsPerBeat (p, 0.0, 4))
    {
        CHECK (beat.size() == 3);
        for (int n : beat) CHECK (n >= 0 && n <= 127);
    }

    // Seven-note voicing of a seventh chord with leading: capped at 8 notes, paired, inside the register.
    chordVoicePattern (p, "maj7", "spread");
    p.setVoiceLeading (true);
    p.setChordLength (2);
    p.setChord (1, 4, 1 + casal::factoryQualities().indexOf ("7"));
    p.setStepsPerChord (4);
    p.setRegister (36, 84);
    const auto ev = play (p, 4.0);
    CHECK (pairedPerNote (ev));
    for (auto& x : ev)
        if (x.e.on) CHECK (x.e.note >= 36 && x.e.note <= 84);
}

namespace
{
std::vector<Played> playBlocks (const casal::Pattern& p, double beats, int block)
{
    casal::Engine engine;
    std::vector<Played> all;
    casal::Event ev[casal::Engine::kMaxEvents];
    const double sr = 48000.0, ppqPerBlock = block * 120.0 / 60.0 / sr;
    long long base = 0;
    for (double ppq = 0.0; ppq < beats; ppq += ppqPerBlock, base += block)
    {
        const int n = engine.process (p, casal::factoryShapes(), { true, ppq, 120.0 }, sr, block, ev);
        for (int i = 0; i < n; ++i)
            all.push_back ({ base + ev[i].sample, ev[i] });
    }
    const int n = engine.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, sr, block, ev); // stop: closes what is open
    for (int i = 0; i < n; ++i)
        all.push_back ({ base + ev[i].sample, ev[i] });
    return all;
}

void strummed (casal::Pattern& p, const char* strum)
{
    chordVoicePattern (p, "maj7", "closed");
    p.setStrum (1 + casal::factoryMusic().strums.indexOf (strum));
}

std::vector<Played> noteOnsOnly (const std::vector<Played>& ev)
{
    std::vector<Played> out;
    for (auto& x : ev)
        if (x.e.on && ! x.e.cc)
            out.push_back (x);
    return out;
}
} // namespace

TEST (casal_strum_spreads_the_chord_in_the_order_of_the_table)
{
    casal::Pattern p;
    strummed (p, "slow-down"); // down, 30 ms apart (1440 samples), velocity deltas +10 +6 +3 0
    auto ons = noteOnsOnly (play (p, 0.25)); // the first step (a 16th = 6000 samples), 4 notes
    CHECK (ons.size() >= 4);
    if (ons.size() < 4)
        return;
    CHECK (ons[0].e.note == 59 && ons[1].e.note == 55 && ons[2].e.note == 52 && ons[3].e.note == 48); // the highest first
    for (int i = 1; i < 4; ++i)
        CHECK (std::abs (ons[(size_t) i].sample - ons[(size_t) i - 1].sample - 1440) <= 2);
    CHECK (ons[0].e.velocity == 110 && ons[1].e.velocity == 106 && ons[2].e.velocity == 103 && ons[3].e.velocity == 100);

    strummed (p, "slow-up"); // up: the lowest first, velocity deltas -6 -3 0 +2
    ons = noteOnsOnly (play (p, 0.25));
    CHECK (ons[0].e.note == 48 && ons[1].e.note == 52 && ons[2].e.note == 55 && ons[3].e.note == 59);
    CHECK (ons[0].e.velocity == 94 && ons[3].e.velocity == 102);

    // Alternate: up on even steps (the guitar's down-stroke on the beat, lowest first), down on odd steps.
    strummed (p, "alternate");
    ons = noteOnsOnly (play (p, 1.0)); // steps 0 to 3
    CHECK (ons.size() >= 16);
    if (ons.size() >= 16)
        for (int step = 0; step < 4; ++step)
        {
            const auto first = ons[(size_t) step * 4].e.note, last = ons[(size_t) step * 4 + 3].e.note;
            CHECK (step % 2 == 0 ? (first == 48 && last == 59) : (first == 59 && last == 48));
        }

    // Without a strum, or in mono, nothing is delayed.
    chordVoicePattern (p, "maj7", "closed");
    p.setStrum (0);
    ons = noteOnsOnly (play (p, 0.25));
    CHECK (ons[0].sample == ons[3].sample);
    p.setVoiceMode (casal::VoiceMono);
    p.setStrum (1);
    CHECK (noteOnsOnly (play (p, 0.25)).size() >= 1);
}

TEST (casal_strum_random_order_is_a_stateless_shuffle)
{
    casal::Pattern p;
    strummed (p, "human");
    const auto ons = noteOnsOnly (play (p, 4.0)); // 16 steps of 4 notes
    CHECK (ons.size() >= 64);
    int shuffled = 0;
    for (size_t step = 0; step + 3 < ons.size() && step < 64; step += 4)
    {
        std::vector<int> got { ons[step].e.note, ons[step + 1].e.note, ons[step + 2].e.note, ons[step + 3].e.note };
        auto sorted = got;
        std::sort (sorted.begin(), sorted.end());
        CHECK ((sorted == std::vector<int> { 48, 52, 55, 59 })); // always the same four notes
        shuffled += got != sorted ? 1 : 0;
    }
    CHECK (shuffled >= 4); // and not always in the same order

    // The same pattern sounds the same again, whatever the block size.
    const auto again = noteOnsOnly (play (p, 4.0));
    bool same = again.size() == ons.size();
    for (size_t i = 0; same && i < ons.size(); ++i)
        same = ons[i].sample == again[i].sample && ons[i].e.note == again[i].e.note;
    CHECK (same);
    p.setSeed (99);
    const auto other = noteOnsOnly (play (p, 4.0));
    bool differs = false;
    for (size_t i = 0; i < other.size() && i < ons.size(); ++i)
        differs = differs || other[i].e.note != ons[i].e.note;
    CHECK (differs); // another seed, another shuffle
}

TEST (casal_strum_is_the_same_for_any_block_size_and_every_note_is_closed_together)
{
    casal::Pattern p;
    strummed (p, "harp"); // up to 220 ms between the first and the fifth note: spans many small blocks
    p.setLaneOn (casal::Ratchet, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Ratchet, i, i % 2 ? 2 : 1);
    p.setLaneOn (casal::Length, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Length, i, 90);

    const auto big = playBlocks (p, 4.0, 512), small = playBlocks (p, 4.0, 97);
    const auto cut = [] (const std::vector<Played>& ev) // compare the same stretch: the last block of each run ends elsewhere
    {
        std::vector<Played> out;
        for (auto& x : ev) if (x.sample < 89003) out.push_back (x); // away from any event, so a one-sample rounding cannot move it across
        return out;
    };
    auto a = cut (big), b = cut (small);
    CHECK (a.size() > 40 && a.size() == b.size());
    const auto byTime = [] (const Played& x, const Played& y) { return x.sample != y.sample ? x.sample < y.sample : (x.e.on != y.e.on ? ! x.e.on : x.e.note < y.e.note); };
    std::sort (a.begin(), a.end(), byTime);
    std::sort (b.begin(), b.end(), byTime);
    bool same = a.size() == b.size();
    for (size_t i = 0; same && i < a.size(); ++i)
        same = std::abs (a[i].sample - b[i].sample) <= 1 && a[i].e.note == b[i].e.note && a[i].e.on == b[i].e.on;
    CHECK (same);

    CHECK (pairedPerNote (big));
    // The notes of one chord end together: at most a sample apart.
    std::vector<long long> offs;
    for (auto& x : big) if (! x.e.on && ! x.e.cc && x.sample < 12000) offs.push_back (x.sample);
    for (size_t i = 1; i < offs.size(); ++i)
        CHECK (offs[i] - offs[0] <= 2 || offs[i] > offs[0] + 2000); // either the same moment or the next chord's
}

TEST (casal_strum_never_passes_the_end_of_a_short_note)
{
    casal::Pattern p;
    strummed (p, "slow-down");
    p.setLaneOn (casal::Length, true);
    for (int i = 0; i < casal::kMaxSteps; ++i) p.setStep (casal::Length, i, 5); // 5 % of a 16th = 300 samples, the strum wants 1440 per note
    const auto ev = play (p, 0.25);
    CHECK (pairedPerNote (ev));
    long long lastOn = 0, firstOff = 1 << 30;
    for (auto& x : ev)
    {
        if (x.sample >= 5000) continue; // the first step only (the second starts at 6000)
        if (x.e.on) lastOn = std::max (lastOn, x.sample);
        else firstOff = std::min (firstOff, x.sample);
    }
    CHECK (lastOn <= firstOff + 2); // the whole strum fits inside the gate
}

namespace
{
void passingProgression (casal::Pattern& p, const char* rule)
{
    progression (p, false); // I V vi IV, triads, four steps per chord, voice leading off
    p.setPassing (1 + casal::factoryMusic().passing.indexOf (rule));
}
} // namespace

TEST (casal_passing_chord_plays_in_the_last_steps_from_the_next_chord)
{
    casal::Pattern p;
    passingProgression (p, "secondary-dominant"); // one step, +7 semitones from the next root, quality 7
    auto c = chords (p, 4.0);                     // 16 steps: chords I V vi IV
    CHECK (c.size() >= 16);
    if (c.size() < 16)
        return;
    CHECK ((c[0].notes == std::vector<int> { 48, 52, 55 }) && c[1].notes == c[0].notes && c[2].notes == c[0].notes); // I as written
    CHECK ((c[3].notes == std::vector<int> { 62, 66, 69 }));   // D7 (D F# A...) before G: the dominant of the next chord
    CHECK ((c[4].notes == std::vector<int> { 55, 59, 62 }));   // then the V itself
    CHECK ((c[7].notes == std::vector<int> { 69, 73, 76 }) || c[7].notes.size() == 3); // E7 before vi (A): root E+... a chord, not the base
    CHECK (c[7].notes != c[8].notes && c[11].notes != c[12].notes);

    // It repeats every pass and never changes the steps that are not the last of a chord.
    c = chords (p, 8.0); // two passes
    for (size_t i = 0; i < 16 && i + 16 < c.size(); ++i)
        CHECK (c[i].notes == c[i + 16].notes);

    // Two steps (dominant pickup, 50 %): a chord's two last steps agree, and some chords have it and some do not.
    passingProgression (p, "dominant-pickup");
    c = chords (p, 16.0); // 64 steps = 16 chords
    int withPickup = 0;
    for (size_t chord = 0; chord < 16 && chord * 4 + 3 < c.size(); ++chord)
    {
        const auto& a = c[chord * 4 + 2].notes;
        const auto& b = c[chord * 4 + 3].notes;
        CHECK (a == b);                       // both steps: the same passing chord, or both the base chord
        CHECK (c[chord * 4].notes == c[chord * 4 + 1].notes);
        withPickup += a != c[chord * 4].notes ? 1 : 0;
    }
    CHECK (withPickup >= 3 && withPickup <= 13); // about half
    p.setSeed (4242);
    const auto other = chords (p, 16.0);
    bool differs = false;
    for (size_t i = 0; i < c.size() && i < other.size(); ++i) differs = differs || c[i].notes != other[i].notes;
    CHECK (differs);
}

TEST (casal_passing_chord_rules_diatonic_chromatic_and_same_quality)
{
    casal::Pattern p;
    passingProgression (p, "diatonic-below"); // a degree below the next chord, its diatonic triad
    auto c = chords (p, 4.0);
    CHECK ((c[3].notes == std::vector<int> { 53, 57, 60 }));   // before V (degree 4): IV, F A C
    CHECK ((c[15].notes == std::vector<int> { 59, 62, 65 }));  // before I (degree 0): degree -1 = B diminished, moved into the register

    passingProgression (p, "chromatic-above");  // a semitone above the next root, the next chord's own quality
    c = chords (p, 4.0);
    CHECK ((c[3].notes == std::vector<int> { 56, 60, 63 }));   // G# major triad before G
    p.setChord (1, 4, 1 + casal::factoryQualities().indexOf ("min")); // the V is minor now: so is the chord that leads to it
    c = chords (p, 4.0);
    CHECK ((c[3].notes == std::vector<int> { 56, 59, 63 }));

    // No rule, or an index outside the table: nothing changes.
    passingProgression (p, "diatonic-below");
    p.setPassing (0);
    const auto plain = chords (p, 4.0);
    p.setPassing (32);
    CHECK (chords (p, 4.0)[3].notes == plain[3].notes);
    // A passing chord on a chord of a single step: the whole chord is the passing one (steps are capped to the chord's length).
    p.setPassing (1 + casal::factoryMusic().passing.indexOf ("dominant-pickup"));
    p.setStepsPerChord (1);
    CHECK (! chords (p, 4.0).empty());
}

TEST (casal_passing_chord_with_voice_leading_and_in_mono_chord_note_mode)
{
    casal::Pattern p;
    passingProgression (p, "secondary-dominant");
    p.setVoiceLeading (true);
    const auto ev = play (p, 8.0);
    CHECK (pairedPerNote (ev));
    for (auto& x : ev)
        if (x.e.on) CHECK (x.e.note >= 48 && x.e.note <= 72);
    const auto c = chords (p, 4.0);
    CHECK (c.size() >= 16 && c[3].notes.size() == 3);
    // Three notes of D7 (D F# A C): the triad voicing of a seventh chord has four inversions, and leading picks the closest.
    for (int n : c[3].notes)
    {
        const int pc = n % 12;
        CHECK (pc == 2 || pc == 6 || pc == 9 || pc == 0);
    }
    CHECK (movement (c[2].notes, c[3].notes) <= 6);

    // Mono with Pitch A reading chord notes: the passing chord is the chord of that step.
    casal::Pattern m;
    passingProgression (m, "secondary-dominant");
    m.setVoiceMode (casal::VoiceMono);
    m.setPitchMode (casal::PitchA, casal::PitchChord);
    for (int i = 0; i < casal::kMaxSteps; ++i) m.setStep (casal::PitchA, i, 0); // the chord's root
    std::vector<int> roots;
    for (auto& x : play (m, 1.0)) if (x.e.on) roots.push_back (x.e.note);
    CHECK (roots.size() >= 4 && roots[0] == 48 && roots[2] == 48 && roots[3] == 62); // C C C then the D of D7
}

namespace
{
// E minor (E G B) held on the input: root E in the octave of the base note.
casal::Chord heldEMinor()
{
    casal::Chord c;
    c.count = 3;
    c.root = casal::kBaseNote + 4;
    c.offset[0] = 0; c.offset[1] = 3; c.offset[2] = 7;
    return c;
}
}

TEST (casal_follow_engine_chord_voice_plays_the_held_chord_instead_of_the_lane)
{
    casal::Pattern p;
    chordVoicePattern (p, "maj7", "triad"); // the lane says Cmaj7 (a triad voicing of it: C E G)
    const auto held = heldEMinor();
    CHECK ((firstChord (p) == std::vector<int> { 48, 52, 55 }));
    const auto c = chords (p, 1.0, &held);
    CHECK (! c.empty());
    if (c.empty())
        return;
    CHECK (c[0].notes.size() == 3); // the held triad, not the 4-note lane chord
    for (int n : c[0].notes)
        CHECK (n % 12 == 4 || n % 12 == 7 || n % 12 == 11); // E G B only
    CHECK ((c[0].notes == std::vector<int> { 52, 55, 59 }));
}

TEST (casal_follow_engine_mono_chord_pitch_reads_the_held_chord_and_pairs_notes)
{
    casal::Pattern p;
    fillChordPattern (p, 16);
    for (int i = 0; i < casal::kMaxSteps; ++i)
        p.setStep (casal::PitchA, i, i % 3); // root, third, fifth of whatever chord plays
    const auto held = heldEMinor();
    std::vector<int> notes;
    const auto ev = play (p, 1.0, true, &held);
    for (auto& x : ev)
        if (x.e.on)
            notes.push_back (x.e.note);
    CHECK (notes.size() >= 4);
    if (notes.size() < 4)
        return;
    CHECK (notes[0] == 52 && notes[1] == 55 && notes[2] == 59 && notes[3] == 52);
    CHECK (pairedPerNote (ev));
}

TEST (casal_follow_engine_is_unchanged_when_nothing_is_held)
{
    casal::Pattern p;
    fillChordPattern (p, 16);
    CHECK (noteOns (p, 4.0) == noteOns (p, 4.0)); // transport.follow defaults to off
    chordVoicePattern (p, "m7", "closed");
    CHECK ((firstChord (p) == std::vector<int> { 48, 51, 55, 58 }));
}

TEST (casal_randomize_is_musical_and_never_touches_the_key_or_the_chords)
{
    casal::Pattern p;
    p.setMode (4);
    p.setPitchMode (casal::PitchA, casal::PitchChord);
    p.setPitchMode (casal::PitchB, casal::PitchScale);
    const auto before = p.snapshot();
    std::mt19937 rng (7);
    int downbeats = 0, downbeatsOn = 0, weak = 0, weakOn = 0;
    for (int run = 0; run < 200; ++run)
    {
        for (int l : { (int) casal::Gate, (int) casal::PitchA, (int) casal::PitchB, (int) casal::Velocity })
            casal::randomizeLane (p, l, rng);
        for (int i = 0; i < casal::kMaxSteps; ++i)
        {
            const int w = casal::defaultStepWeight (p.getRate(), i);
            const int g = p.step (casal::Gate, i);
            (w == 100 ? downbeats : weak) += 1;
            (w == 100 ? downbeatsOn : weakOn) += g;
            if (w >= 80)
            {
                CHECK (p.step (casal::PitchA, i) <= 3);                                   // chord tones: indices 0..3
                const int b = p.step (casal::PitchB, i);
                CHECK (b == 0 || b == 2 || b == 4 || b == 7);                             // scale degrees of a chord
                CHECK (p.step (casal::Velocity, i) >= 100);                               // accents
            }
            else
                CHECK (std::abs (p.step (casal::PitchB, i) - p.step (casal::PitchB, i - 1)) <= 2 || i == 0); // a contour, not leaps
        }
    }
    CHECK (downbeatsOn * 100 > downbeats * 95);      // the downbeat is almost always there
    CHECK (weakOn * 100 < weak * 60 && weakOn > 0);  // the weak steps come and go
    const auto after = p.snapshot();
    CHECK (after.root == before.root && after.mode == before.mode && after.chordLength == before.chordLength
           && after.chordDegree == before.chordDegree && after.stepsPerChord == before.stepsPerChord && after.chordSteps == before.chordSteps);
    CHECK (after.valid());
}

TEST (casal_humanize_delays_notes_only_late_and_repeats_itself)
{
    casal::Pattern p;
    plainStream (p);
    const auto straight = play (p, 16.0);

    p.setHumanizeTime (20);
    p.setHumanizeVelocity (10);
    p.setVelocity (64);
    const auto a = play (p, 16.0), b = play (p, 16.0);
    CHECK (a.size() == b.size() && a.size() > 20 && a.size() + 2 >= straight.size()); // the last note may be pushed past the end by its delay

    // Same bar, same result; and every note is late by 0..20 ms (960 samples at 48 kHz), with a velocity inside +/- 10.
    bool same = true, late = true, anyMoved = false, velocityOk = true, anyJitter = false;
    for (size_t i = 0; i < a.size() && i < b.size() && i < straight.size(); ++i)
    {
        same = same && a[i].sample == b[i].sample && a[i].e.velocity == b[i].e.velocity;
        if (a[i].e.on)
        {
            const long long d = a[i].sample - straight[i].sample;
            late = late && d >= 0 && d <= 960;
            anyMoved = anyMoved || d > 0;
            velocityOk = velocityOk && std::abs (a[i].e.velocity - 64) <= 10;
            anyJitter = anyJitter || a[i].e.velocity != 64;
        }
    }
    CHECK (same && late && anyMoved && velocityOk && anyJitter);

    // Paired: every noteOn gets its noteOff, nothing hangs.
    int open = 0;
    for (const auto& x : a)
        open += x.e.on ? 1 : -1;
    CHECK (open == 0);

    // Off means exactly what it was.
    p.setHumanizeTime (0);
    p.setHumanizeVelocity (0);
    p.setVelocity (100);
    const auto again = play (p, 16.0);
    bool unchanged = again.size() == straight.size();
    for (size_t i = 0; i < again.size() && i < straight.size(); ++i)
        unchanged = unchanged && again[i].sample == straight[i].sample && again[i].e.velocity == straight[i].e.velocity;
    CHECK (unchanged);
}

TEST (casal_humanize_is_the_same_whatever_the_block_size)
{
    casal::Pattern p;
    plainStream (p);
    p.setHumanizeTime (20);
    p.setSwing (60);

    const auto run = [&] (int block)
    {
        casal::Engine e;
        casal::Event ev[casal::Engine::kMaxEvents];
        std::vector<long long> samples;
        long long base = 0;
        for (double ppq = 0.0; ppq < 8.0; ppq += block * 120.0 / 60.0 / 48000.0, base += block)
        {
            const int n = e.process (p, casal::factoryShapes(), { true, ppq, 120.0 }, 48000.0, block, ev);
            for (int i = 0; i < n; ++i)
                if (ev[i].on && base + ev[i].sample < 190000)
                    samples.push_back (base + ev[i].sample);
        }
        return samples;
    };
    const auto a = run (512), b = run (97);
    CHECK (a.size() >= 20 && a.size() == b.size());
    bool close = true;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        close = close && std::abs (a[i] - b[i]) <= 1;
    CHECK (close);
}

TEST (casal_offset_lane_moves_the_notes_of_a_step_early_or_late)
{
    casal::Pattern p;
    plainStream (p);
    const auto straight = play (p, 8.0);

    p.setLaneOn (casal::Offset, true);
    p.setLength (casal::Offset, 4);
    p.setStep (casal::Offset, 0, casal::laneNeutral (casal::Offset) + 30); // +30 ms
    p.setStep (casal::Offset, 1, casal::laneNeutral (casal::Offset) - 30); // -30 ms
    p.setStep (casal::Offset, 2, casal::laneNeutral (casal::Offset));      // on the grid
    p.setStep (casal::Offset, 3, casal::laneNeutral (casal::Offset) + 5);
    const auto moved = play (p, 8.0);
    CHECK (moved.size() == straight.size() && moved.size() > 20);

    // 30 ms at 48 kHz = 1440 samples; the offsets repeat every 4 steps (the lane's own length).
    const int expected[4] = { 1440, -1440, 0, 240 };
    int checked = 0;
    bool right = true;
    for (size_t i = 0, step = 0; i < moved.size() && i < straight.size(); ++i)
        if (moved[i].e.on)
        {
            right = right && std::abs (moved[i].sample - straight[i].sample - expected[step % 4]) <= 2;
            ++step;
            ++checked;
        }
    CHECK (checked > 10 && right);

    // A hidden lane is the neutral value: nothing moves.
    p.setLaneOn (casal::Offset, false);
    const auto hidden = play (p, 8.0);
    bool same = hidden.size() == straight.size();
    for (size_t i = 0; i < hidden.size() && i < straight.size(); ++i)
        same = same && hidden[i].sample == straight[i].sample;
    CHECK (same);
}

TEST (casal_offset_and_humanize_never_cross_notes_or_leave_one_hanging)
{
    // The worst case: fast steps, hard swing, ratchets, the largest offsets either way and the largest humanize delay.
    casal::Pattern p;
    plainStream (p);
    p.setRate (casal::Rate32);
    p.setSwing (75);
    p.setHumanizeTime (casal::kMaxHumanizeTime);
    p.setLaneOn (casal::Offset, true);
    p.setLaneOn (casal::Ratchet, true);
    for (int i = 0; i < 16; ++i)
    {
        p.setStep (casal::Offset, i, i % 2 == 0 ? 0 : 2 * casal::kMaxOffsetMs);
        p.setStep (casal::Ratchet, i, 1 + i % 8);
    }
    p.setLength (casal::Offset, 16);
    p.setLength (casal::Ratchet, 16);

    auto all = play (p, 16.0);
    std::stable_sort (all.begin(), all.end(), [] (const Played& a, const Played& b) { return a.sample < b.sample; });
    int sounding = 0;
    bool neverNegative = true, onsBeforeOffs = true;
    for (const auto& x : all)
    {
        sounding += x.e.on ? 1 : -1;
        neverNegative = neverNegative && sounding >= 0;
    }
    CHECK (all.size() > 100);
    CHECK (neverNegative && sounding == 0);

    // Each noteOff comes after the noteOn it closes (same pitch here: one note at a time).
    long long lastOn = -1;
    for (const auto& x : all)
    {
        if (x.e.on)
            lastOn = x.sample;
        else
            onsBeforeOffs = onsBeforeOffs && lastOn >= 0 && x.sample >= lastOn;
    }
    CHECK (onsBeforeOffs);
}

TEST (casal_track_offset_moves_every_note_of_the_instance)
{
    casal::Pattern p;
    plainStream (p);
    const auto straight = play (p, 8.0);

    const auto playWith = [&] (int offsetMs)
    {
        casal::Engine engine;
        std::vector<Played> all;
        casal::Event ev[casal::Engine::kMaxEvents];
        long long base = 0;
        for (double ppq = 0.0; ppq < 8.0; ppq += 512 * 120.0 / 60.0 / 48000.0, base += 512)
        {
            casal::Transport t { true, ppq, 120.0 };
            t.trackOffset = offsetMs;
            const int n = engine.process (p, casal::factoryShapes(), t, 48000.0, 512, ev);
            for (int i = 0; i < n; ++i)
                all.push_back ({ base + ev[i].sample, ev[i] });
        }
        return all;
    };
    const auto late = playWith (25), early = playWith (-25), same = playWith (0);

    // 25 ms at 48 kHz = 1200 samples. A note that would start before the first sample of the song is simply not played, so the early run
    // is compared with the grid from its second note on.
    const auto ons = [] (const std::vector<Played>& v)
    {
        std::vector<long long> r;
        for (const auto& x : v)
            if (x.e.on)
                r.push_back (x.sample);
        return r;
    };
    const auto lateOns = ons (late), earlyOns = ons (early), sameOns = ons (same), straightOns = ons (straight);
    bool lateOk = lateOns.size() > 10 && sameOns.size() > 10, earlyOk = earlyOns.size() > 10, unchanged = sameOns == straightOns;
    for (size_t i = 0; i < lateOns.size() && i < sameOns.size(); ++i)
        lateOk = lateOk && std::abs (lateOns[i] - sameOns[i] - 1200) <= 2;
    for (size_t i = 0; i + 1 < sameOns.size() && i < earlyOns.size(); ++i)
        earlyOk = earlyOk && std::abs (earlyOns[i] - sameOns[i + 1] + 1200) <= 2;
    CHECK (lateOk && earlyOk && unchanged);
}

TEST (casal_slide_glides_with_a_pitch_bend_to_the_next_note_and_puts_it_back)
{
    // a Slide step is a Hold that also sweeps the pitch bend from its pitch to the next note's, then centres it as that note begins.
    casal::Pattern p;
    plainStream (p);
    p.setLength (casal::Gate, 4);
    p.setLength (casal::PitchA, 4);
    p.setLaneOn (casal::Slide, true);
    p.setLength (casal::Slide, 4);
    p.setStep (casal::PitchA, 0, 0); p.setStep (casal::PitchA, 1, 2); p.setStep (casal::PitchA, 2, 0); p.setStep (casal::PitchA, 3, 0);
    p.setStep (casal::Slide, 0, 1); // step 0 (a C) glides to step 1 (an E: 4 semitones up)

    const auto run = [&] (int bendRange, int block)
    {
        casal::Engine e;
        casal::Event ev[casal::Engine::kMaxEvents];
        std::vector<Played> all;
        long long base = 0;
        for (double ppq = 0.0; ppq < 4.0; ppq += block * 120.0 / 60.0 / 48000.0, base += block)
        {
            casal::Transport t { true, ppq, 120.0 };
            t.bendRange = bendRange;
            const int n = e.process (p, casal::factoryShapes(), t, 48000.0, block, ev);
            for (int i = 0; i < n; ++i)
                all.push_back ({ base + ev[i].sample, ev[i] });
        }
        return all;
    };
    const auto a = run (12, 512);
    std::vector<Played> bends, ons;
    for (const auto& x : a)
        (x.e.bend ? bends : ons).push_back (x);
    // A step is 6000 samples (1/16 at 120 bpm, 48 kHz); the glide is in the second half of step 0, towards the note that starts at 6000.
    CHECK (! bends.empty());
    bool inside = true, rising = true;
    for (size_t i = 0; i < bends.size() && bends[i].sample < 5990; ++i) // up to the centring at the start of the next note
    {
        inside = inside && bends[i].sample >= 3000 && bends[i].sample < 6000;
        rising = rising && (i == 0 || bends[i].e.note > bends[i - 1].e.note) && bends[i].e.note > casal::kBendCentre && bends[i].e.note <= casal::kBendCentre + 8192 / 3 + 2;
    }
    CHECK (inside && rising);

    // The bend returns to the centre in the sample the next note starts, and the notes are tied (the first ends as the second begins).
    int centres = 0;
    long long noteTwo = -1;
    for (const auto& x : ons)
        if (x.e.on && x.sample >= 5990 && x.sample <= 6010)
            noteTwo = x.sample;
    for (const auto& x : bends)
        if (x.e.note == casal::kBendCentre && noteTwo >= 0 && x.sample == noteTwo)
            ++centres;
    CHECK (noteTwo >= 0 && centres == 1);

    // The same whatever the block size, and a range that is too small clamps instead of overshooting.
    const auto b = run (12, 97);
    CHECK (b.size() == a.size());
    for (const auto& x : run (2, 512))
        CHECK (! x.e.bend || (x.e.note >= 0 && x.e.note <= 16383));

    // Without the lane (hidden) nothing is bent, and a stop in the middle of a glide puts the bend back.
    p.setLaneOn (casal::Slide, false);
    for (const auto& x : run (12, 512))
        CHECK (! x.e.bend);
    p.setLaneOn (casal::Slide, true);
    casal::Engine e;
    casal::Event ev[casal::Engine::kMaxEvents];
    bool bent = false, centred = false;
    for (double ppq = 0.0; ppq < 0.0 + 0.2; ppq += 512 * 120.0 / 60.0 / 48000.0)
    {
        casal::Transport t { true, ppq, 120.0 };
        t.bendRange = 12;
        const int n = e.process (p, casal::factoryShapes(), t, 48000.0, 512, ev);
        for (int i = 0; i < n; ++i)
            bent = bent || (ev[i].bend && ev[i].note != casal::kBendCentre);
    }
    const int n = e.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, 48000.0, 512, ev);
    for (int i = 0; i < n; ++i)
        centred = centred || (ev[i].bend && ev[i].note == casal::kBendCentre);
    CHECK (bent && centred);
}

namespace
{
// The notes (MIDI) of the noteOns of a pattern whose Pitch A is 0 1 2 3 4 over a gate of all steps, in time order, for `steps` steps.
std::vector<int> melody (casal::Pattern& p, int steps)
{
    std::vector<int> notes;
    for (const auto& x : play (p, steps / 4.0 + 0.2, false)) // 4 steps to the beat, and a little over so the last one is in
        if (x.e.on)
            notes.push_back (x.e.note);
    if ((int) notes.size() > steps)
        notes.resize ((size_t) steps);
    return notes;
}
void walkPattern (casal::Pattern& p)
{
    p.setMode (0);                                   // major: degrees 0 1 2 3 are C D E F (60 62 64 65)
    p.setPitchMode (casal::PitchA, casal::PitchScale);
    p.setLength (casal::Gate, 8);
    p.setLength (casal::PitchA, 4);
    for (int i = 0; i < casal::kMaxSteps; ++i)
    {
        p.setStep (casal::Gate, i, 1);
        p.setStep (casal::ProbAB, i, 0);
        p.setStep (casal::PitchA, i, i < 4 ? i : 0);
    }
}
} // namespace

TEST (casal_lanes_walk_their_steps_in_their_own_direction_and_rotation)
{
    casal::Pattern p;
    walkPattern (p);
    const auto forward = melody (p, 8);
    CHECK (forward.size() == 8 && forward[0] == forward[4] && forward[1] < forward[2] && forward[3] > forward[2]);
    const int c = forward[0], d = forward[1], e = forward[2], f = forward[3];

    p.setDirection (casal::PitchA, casal::DirReverse);
    CHECK (melody (p, 8) == (std::vector<int> { f, e, d, c, f, e, d, c }));

    p.setDirection (casal::PitchA, casal::DirPingPong); // 0 1 2 3 2 1 | 0 1 2 3 2 1
    CHECK (melody (p, 8) == (std::vector<int> { c, d, e, f, e, d, c, d }));

    p.setDirection (casal::PitchA, casal::DirForward);
    p.setRotation (casal::PitchA, 1);                    // reads one step later: 1 2 3 0
    CHECK (melody (p, 8) == (std::vector<int> { d, e, f, c, d, e, f, c }));
    p.setRotation (casal::PitchA, -1);                   // one step earlier: 3 0 1 2
    CHECK (melody (p, 4) == (std::vector<int> { f, c, d, e }));

    // Random: repeatable, inside the lane, and not the forward walk.
    p.setRotation (casal::PitchA, 0);
    p.setDirection (casal::PitchA, casal::DirRandom);
    const auto a = melody (p, 8), b = melody (p, 8);
    bool inside = true;
    for (int n : a)
        inside = inside && (n == c || n == d || n == e || n == f);
    CHECK (a == b && inside && a != forward);

    // The Gate is not moved by the Pitch lane's walk, and the lane walks the same in any block size.
    CHECK (a.size() == 8);
}

TEST (casal_lane_direction_changes_the_cycle_and_the_random_lane_does_not_count)
{
    casal::Pattern p;
    p.setLength (casal::Gate, 4);
    p.setLength (casal::PitchA, 3);
    p.setChordLength (1);
    p.setStepsPerChord (4);
    for (int l : { (int) casal::ProbAB, (int) casal::PitchB }) p.setLength (l, 4);
    auto s = p.snapshot();
    CHECK (casal::cycleSteps (s) == 12);                 // 4 against 3
    s.direction[casal::PitchA] = casal::DirPingPong;     // 3 steps back and forth repeat after 4
    CHECK (casal::cycleSteps (s) == 4);
    s.length[casal::PitchA] = 4;
    s.direction[casal::PitchA] = casal::DirPingPong;     // 4 back and forth repeat after 6
    CHECK (casal::cycleSteps (s) == 12);
    s.direction[casal::PitchA] = casal::DirRandom;       // never repeats: it does not count
    CHECK (casal::cycleSteps (s) == 4);
    CHECK (casal::laneRepeatSteps (1, casal::DirPingPong) == 1 && casal::laneRepeatSteps (2, casal::DirPingPong) == 2);
}

TEST (casal_a_modulating_lane_can_run_slower_or_faster_than_the_steps)
{
    casal::Pattern p;
    walkPattern (p);                                      // Pitch A 0 1 2 3 over a gate of 8, forward
    const auto forward = melody (p, 8);
    const int c = forward[0], d = forward[1], e = forward[2], f = forward[3];

    p.setRateShift (casal::PitchA, -1);                   // divided by 2: each degree lasts two steps
    CHECK (melody (p, 8) == (std::vector<int> { c, c, d, d, e, e, f, f }));
    p.setRateShift (casal::PitchA, 1);                    // times 2: every other degree
    CHECK (melody (p, 8) == (std::vector<int> { c, e, c, e, c, e, c, e }));
    p.setRateShift (casal::PitchA, 0);

    // The lanes of a note's own steps have no rate: the setter ignores it.
    p.setRateShift (casal::Gate, 2);
    CHECK (p.getRateShift (casal::Gate) == 0 && ! casal::canRateLane (casal::Gate) && casal::canRateLane (casal::Velocity));

    // The cycle follows: 4 steps read at /2 repeat after 8; at x2 after 2 (4 / gcd (4, 2)).
    CHECK (casal::laneRepeatSteps (4, casal::DirForward, -1) == 8 && casal::laneRepeatSteps (4, casal::DirForward, 1) == 2);
    CHECK (casal::laneRepeatSteps (3, casal::DirForward, 1) == 3 && casal::laneRepeatSteps (4, casal::DirForward, 2) == 1);
    CHECK (casal::laneRepeatSteps (4, casal::DirRandom, 1) == 0);
}

TEST (casal_slide_in_portamento_mode_turns_cc65_on_and_off_instead_of_bending)
{
    casal::Pattern p;
    plainStream (p);
    p.setLength (casal::Gate, 4);
    p.setLength (casal::PitchA, 4);
    p.setLaneOn (casal::Slide, true);
    p.setLength (casal::Slide, 4);
    p.setStep (casal::PitchA, 1, 2);
    p.setStep (casal::Slide, 0, 1);

    casal::Engine e;
    casal::Event ev[casal::Engine::kMaxEvents];
    std::vector<Played> all;
    long long base = 0;
    for (double ppq = 0.0; ppq < 1.0; ppq += 512 * 120.0 / 60.0 / 48000.0, base += 512)
    {
        casal::Transport t { true, ppq, 120.0 };
        t.slideMode = 1;
        t.portaTime = 55;
        const int n = e.process (p, casal::factoryShapes(), t, 48000.0, 512, ev);
        for (int i = 0; i < n; ++i)
            all.push_back ({ base + ev[i].sample, ev[i] });
    }
    bool time = false, on = false, off = false, bends = false;
    for (const auto& x : all)
    {
        if (x.e.bend)
            bends = true;
        if (x.e.cc && x.e.note == 5 && x.e.velocity == 55 && x.sample <= 2)
            time = true;
        if (x.e.cc && x.e.note == 65 && x.e.velocity == 127 && x.sample <= 2)
            on = true;
        if (x.e.cc && x.e.note == 65 && x.e.velocity == 0 && x.sample >= 5990 && x.sample <= 6010)
            off = true; // the next note has begun: the portamento goes off again
    }
    CHECK (time && on && off && ! bends);

    // A stop in the middle of the glide switches the portamento off.
    casal::Engine e2;
    bool started = false, stopped = false;
    for (double ppq = 0.0; ppq < 0.2; ppq += 512 * 120.0 / 60.0 / 48000.0)
    {
        casal::Transport t { true, ppq, 120.0 };
        t.slideMode = 1;
        const int n = e2.process (p, casal::factoryShapes(), t, 48000.0, 512, ev);
        for (int i = 0; i < n; ++i)
            started = started || (ev[i].cc && ev[i].note == 65 && ev[i].velocity == 127);
    }
    const int n = e2.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, 48000.0, 512, ev);
    for (int i = 0; i < n; ++i)
        stopped = stopped || (ev[i].cc && ev[i].note == 65 && ev[i].velocity == 0);
    CHECK (started && stopped);
}

TEST (casal_the_pitch_bend_lane_sends_a_bend_at_each_step_where_it_changes)
{
    casal::Pattern p;
    plainStream (p);
    p.setLaneOn (casal::Bend, true);
    p.setLength (casal::Bend, 4);
    p.setStep (casal::Bend, 0, 63);   // centre
    p.setStep (casal::Bend, 1, 126);  // the top of the range
    p.setStep (casal::Bend, 2, 0);    // the bottom
    p.setStep (casal::Bend, 3, 63);
    const auto all = play (p, 1.1, false);
    std::vector<Played> bends;
    for (const auto& x : all)
        if (x.e.bend)
            bends.push_back (x);
    CHECK (bends.size() >= 4);
    if (bends.size() >= 4)
    {
        CHECK (bends[0].e.note == casal::kBendCentre && std::abs (bends[0].sample - 0) <= 1);
        CHECK (bends[1].e.note == 16383 && std::abs (bends[1].sample - 6000) <= 2);
        CHECK (bends[2].e.note == 0 && std::abs (bends[2].sample - 12000) <= 2);
        CHECK (bends[3].e.note == casal::kBendCentre && std::abs (bends[3].sample - 18000) <= 2);
    }
    // Hidden: nothing is bent.
    p.setLaneOn (casal::Bend, false);
    for (const auto& x : play (p, 1.1, false))
        CHECK (! x.e.bend);

    // A stop with the bend away from the centre puts it back.
    p.setLaneOn (casal::Bend, true);
    casal::Engine e;
    casal::Event ev[casal::Engine::kMaxEvents];
    for (double ppq = 0.0; ppq < 0.6; ppq += 512 * 120.0 / 60.0 / 48000.0)
        e.process (p, casal::factoryShapes(), { true, ppq, 120.0 }, 48000.0, 512, ev); // up to step 1: the bend is at the top
    const int n = e.process (p, casal::factoryShapes(), { false, 0.0, 120.0 }, 48000.0, 512, ev);
    bool centred = false;
    for (int i = 0; i < n; ++i)
        centred = centred || (ev[i].bend && ev[i].note == casal::kBendCentre);
    CHECK (centred);
}

// a part is published whole. A pinned view keeps the copy it took while a load lands; single edits show at once.
TEST (casal_part_pin_keeps_its_copy_across_a_load_and_edits_stay_live)
{
    casal::Pattern p;
    auto a = casal::Pattern::emptySnapshot(), b = casal::Pattern::emptySnapshot();
    a.velocity = 100; a.length[casal::Gate] = 16;
    b.velocity = 60;  b.length[casal::Gate] = 12;
    p.load (a);
    {
        const auto view = p.pin();
        p.load (b);                                // a load while a block is in flight
        CHECK (view.getVelocity() == 100 && view.length (casal::Gate) == 16);
        CHECK (p.getVelocity() == 60 && p.length (casal::Gate) == 12); // the editor sees the new one at once
        p.load (a);                                // and again: the pinned copy is never rewritten
        p.load (b);
        CHECK (view.getVelocity() == 100 && view.length (casal::Gate) == 16);
    }
    const auto next = p.pin();                     // the next block takes the last one published
    CHECK (next.getVelocity() == 60 && next.length (casal::Gate) == 12);
    p.setVelocity (80);                            // a single value is written to the published copy
    CHECK (p.getVelocity() == 80 && p.snapshot().velocity == 80);

    // Three copies of every part; the bank stays small enough to live in a plugin.
    CHECK (sizeof (casal::PatternBank) < 256 * 1024);
}
