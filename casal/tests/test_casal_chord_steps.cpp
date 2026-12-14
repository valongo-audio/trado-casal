#include "check.h"

#include "CasalCapture.h"
#include "CasalCycle.h"
#include "CasalEngine.h"
#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalPreset.h"

// Chords with their own length: the lane lasts the sum of its chords' steps, every chord without steps uses stepsPerChord.
namespace
{
const casal::Library& lib() { return *casal::factoryLibrary(); }
int quality (const char* id) { return 1 + lib().qualities.indexOf (id); }

void lane (casal::Pattern& p, std::initializer_list<int> steps, int perChord = 16)
{
    p.setChordLength ((int) steps.size());
    p.setStepsPerChord (perChord);
    int i = 0;
    for (const int n : steps)
    {
        p.setChord (i, i % 7, 0);
        p.setChordSteps (i, n);
        ++i;
    }
}
} // namespace

TEST (casal_chord_steps_the_span_follows_each_chords_own_length)
{
    casal::Pattern p;
    lane (p, { 8, 0, 4 }); // 8, then the default 16, then 4: one pass is 28 steps
    CHECK (casal::chordLaneSteps (p) == 28);
    const auto at = [&] (long long k) { return casal::chordSpanAt (p, k); };
    CHECK (at (0).cell == 0 && at (0).pos == 0 && at (0).len == 8 && at (7).cell == 0 && at (7).pos == 7);
    CHECK (at (8).cell == 1 && at (8).pos == 0 && at (8).len == 16 && at (23).cell == 1 && at (23).pos == 15);
    CHECK (at (24).cell == 2 && at (27).pos == 3 && at (27).len == 4);
    CHECK (at (28).cell == 0 && at (28).index == 3 && at (28 + 9).cell == 1 && at (28 * 5 + 24).index == 5 * 3 + 2);
    CHECK (at (-1).cell == 2 && at (-1).pos == 3 && at (-1).index == -1 && at (-28).cell == 0 && at (-28).index == -3);
}

TEST (casal_chord_steps_without_steps_it_is_the_old_lane)
{
    casal::Pattern p;
    p.setChordLength (5);
    p.setStepsPerChord (6);
    for (long long k = -40; k < 400; ++k)
    {
        const auto s = casal::chordSpanAt (p, k);
        long long floorDiv = k / 6;
        if (k % 6 != 0 && k < 0)
            --floorDiv;
        CHECK (s.index == floorDiv && s.cell == (int) (((floorDiv % 5) + 5) % 5) && s.len == 6);
    }
}

TEST (casal_chord_steps_the_chord_that_sounds_changes_where_its_steps_end)
{
    casal::Pattern p;
    lane (p, { 3, 2 });
    p.setChord (0, 0, quality ("maj")); p.setChord (1, 3, quality ("min"));
    const auto& shapes = lib().shapes;
    const auto first = casal::chordAtStep (p, shapes, 2), second = casal::chordAtStep (p, shapes, 3), third = casal::chordAtStep (p, shapes, 5);
    CHECK (first.root == third.root && first.offset[1] == third.offset[1]); // the pass repeats after 5 steps
    CHECK (second.root != first.root && second.offset[1] == 3);
}

TEST (casal_chord_steps_a_passing_chord_takes_the_last_steps_of_its_own_chord)
{
    casal::Pattern p;
    lane (p, { 6, 2, 6 });
    p.setPassing (1 + lib().music.passing.indexOf ("chromatic-above")); // the last step of a chord, always, from the next chord
    const auto& shapes = lib().shapes;
    const int rule = p.getPassing();
    const auto plain = [&] (int cell) // the chord of a cell without the passing rule
    {
        long long k = 0;
        for (int c = 0; c < cell; ++c)
            k += casal::chordCellSteps (p, c);
        p.setPassing (0);
        const auto chord = casal::chordAtStep (p, shapes, k);
        p.setPassing (rule);
        return chord;
    };
    // chord 0 lasts steps 0-5: its last step is 5; chord 1 lasts 6-7: its last step is 7
    CHECK (casal::chordAtStep (p, shapes, 4).root == plain (0).root);
    CHECK (casal::chordAtStep (p, shapes, 5).root == plain (1).root + 1);       // one semitone above the NEXT chord (cell 1)
    CHECK (casal::chordAtStep (p, shapes, 6).root == plain (1).root);
    CHECK (casal::chordAtStep (p, shapes, 7).root == plain (2).root + 1);
    CHECK (casal::chordAtStep (p, shapes, 5 + 14).root == casal::chordAtStep (p, shapes, 5).root); // the next pass is the same
}

TEST (casal_chord_steps_voice_leading_depends_only_on_where_we_are)
{
    casal::Pattern p;
    lane (p, { 4, 12, 2, 8 });
    p.setVoiceMode (casal::VoiceChord);
    p.setVoiceLeading (true);
    const auto& shapes = lib().shapes;
    const auto a = casal::leadChain (p, shapes, casal::chordSpanAt (p, 5).index);
    const auto b = casal::leadChain (p, shapes, casal::chordSpanAt (p, 5 + 26 * 7).index); // seven passes later
    CHECK (a.count == b.count);
    for (int i = 0; i < a.count; ++i)
        CHECK (a.note[(size_t) i] == b.note[(size_t) i]);
}

TEST (casal_chord_steps_the_engine_plays_the_same_in_any_block_size)
{
    casal::Pattern p;
    lane (p, { 5, 11, 3 });
    p.setVoiceMode (casal::VoiceChord);
    p.setPassing (1 + lib().music.passing.indexOf ("secondary-dominant"));
    const auto run = [&] (int block)
    {
        casal::Engine engine;
        std::vector<std::array<long long, 3>> out;
        casal::Event ev[casal::Engine::kMaxEvents];
        const double sr = 48000.0;
        for (long long start = 0; start < 512ll * 333 * 3; start += block)
        {
            const casal::Transport t { true, (double) start * 120.0 / 60.0 / sr, 120.0 };
            const int n = engine.process (p, lib().shapes, t, sr, block, ev);
            for (int i = 0; i < n; ++i)
                out.push_back ({ start + ev[i].sample, (long long) ev[i].note, ev[i].on ? 1ll : 0ll });
        }
        return out;
    };
    const auto a = run (512), b = run (333);
    CHECK (! a.empty() && a.size() == b.size());
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        CHECK (a[i][1] == b[i][1] && a[i][2] == b[i][2] && std::abs (a[i][0] - b[i][0]) <= 1); // the same notes; a sample of rounding at most
    int open = 0;
    for (const auto& e : a)
        open += e[2] == 1 ? 1 : -1;
    CHECK (open >= 0); // every noteOff has its noteOn
}

TEST (casal_chord_steps_preset_cells_read_and_write_their_steps)
{
    casal::BankSnapshot bank;
    for (auto& s : bank.patterns)
        s = casal::Pattern::emptySnapshot();
    auto& s = bank.patterns[0];
    s.chordLength = 3;
    s.chordSteps[1] = 12;
    s.chordSteps[2] = 64;
    const auto text = casal::writePreset (bank, lib().qualities);
    CHECK (text.contains ("\"steps\": 12") && text.contains ("\"steps\": 64"));
    juce::String err;
    const auto back = casal::readPreset (text, lib().qualities, &err);
    CHECK (back.has_value() && back->patterns[0].chordSteps[0] == 0 && back->patterns[0].chordSteps[1] == 12 && back->patterns[0].chordSteps[2] == 64);

    // A preset written before C31 (cells without steps) still reads: every chord lasts stepsPerChord.
    const auto old = casal::readPreset (R"({"format":"casal-song","version":1,"patterns":[{"chord":{"stepsPerChord":8,"cells":[{"degree":0},{"degree":4}]}}]})",
                                        lib().qualities, &err);
    CHECK (old.has_value() && old->patterns[0].chordLength == 2 && old->patterns[0].chordSteps[0] == 0 && old->patterns[0].stepsPerChord == 8);

    const auto bad = [&] (const char* cell)
    {
        return ! casal::readPreset (juce::String (R"({"format":"casal-song","version":1,"patterns":[{"chord":{"cells":[)") + cell + "]}}]}", lib().qualities).has_value();
    };
    CHECK (bad (R"({"degree":0,"steps":0})") && bad (R"({"degree":0,"steps":65})") && bad (R"({"degree":0,"steps":"four"})"));

    // Up to 64 chords.
    juce::String many = R"({"format":"casal-song","version":1,"patterns":[{"chord":{"cells":[)";
    for (int i = 0; i < casal::kMaxChords; ++i)
        many += juce::String (i ? "," : "") + R"({"degree":1})";
    CHECK (casal::readPreset (many + "]}}]}", lib().qualities).has_value() && ! casal::readPreset (many + R"(,{"degree":1}]}}]})", lib().qualities).has_value());
}

TEST (casal_chord_steps_progressions_carry_steps_and_the_generator_writes_them)
{
    juce::String err;
    const auto t = casal::parseProgressions (R"({"schema":1,"progressions":[{"id":"mixed","stepsPerChord":16,"chords":[{"degree":0,"steps":8},{"degree":4},{"degree":5,"steps":24}]}]})",
                                             lib().qualities, &err);
    CHECK (t.has_value());
    if (! t)
        return;
    const auto& prog = t->items[0];
    CHECK (prog.steps[0] == 8 && prog.steps[1] == 0 && prog.steps[2] == 24);
    auto s = casal::Pattern::emptySnapshot();
    casal::applyProgressionCells (s, prog);
    CHECK (s.chordLength == 3 && s.chordSteps[0] == 8 && s.chordSteps[1] == 0 && s.chordSteps[2] == 24 && casal::chordCycleSteps (s) == 48 && s.valid());

    const auto bad = [&] (const char* chord)
    {
        return ! casal::parseProgressions (juce::String (R"({"schema":1,"progressions":[{"id":"a","chords":[)") + chord + "]}]}", lib().qualities).has_value();
    };
    CHECK (bad (R"({"degree":0,"steps":0})") && bad (R"({"degree":0,"steps":65})"));
}

TEST (casal_chord_steps_the_cycle_is_the_sum_and_a_capture_resets_the_steps)
{
    auto s = casal::Pattern::emptySnapshot();
    s.chordLength = 3;
    s.stepsPerChord = 16;
    s.chordSteps[1] = 4;
    CHECK (casal::chordCycleSteps (s) == 16 + 4 + 16);
    const casal::DetectedChord chords[2] = { { 0, 0 }, { 4, 0 } };
    CHECK (casal::applyCapturedProgression (s, chords, 2, 8) == 2 && s.chordSteps[1] == 0 && casal::chordCycleSteps (s) == 16);
}

TEST (casal_chord_steps_voice_leading_never_hides_a_chord_change)
{
    // Slow light: Cm9 and Abmaj9 share four notes, and an inversion of the spread voicing of the second one is note for note
    // the voicing of the first.
    casal::Pattern p;
    p.setRoot (0);
    p.setMode (1); // natural minor
    p.setChordLength (3);
    p.setChord (0, 0, quality ("m9")); p.setChord (1, 5, quality ("maj9")); p.setChord (2, 5, quality ("maj9"));
    p.setVoiceMode (casal::VoiceChord);
    p.setVoiceLeading (true);
    p.setVoicing (lib().music.voicings.indexOf ("spread"));
    p.setRegister (58, 74);
    const auto& shapes = lib().shapes;
    const auto same = [] (const casal::Voicing& a, const casal::Voicing& b)
    { return a.count == b.count && std::equal (a.note.begin(), a.note.begin() + a.count, b.note.begin()); };
    CHECK (casal::chordPitchClasses (casal::baseChordAt (p, shapes, 1)) != casal::chordPitchClasses (casal::baseChordAt (p, shapes, 0)));
    CHECK (! same (casal::leadChain (p, shapes, 0), casal::leadChain (p, shapes, 1)));
    CHECK (same (casal::leadChain (p, shapes, 1), casal::leadChain (p, shapes, 2))); // a repeated chord does not move
}

TEST (casal_chord_ops_insert_remove_move_and_duplicate_keep_fields_together)
{
    auto s = casal::Pattern::emptySnapshot();
    s.chordLength = 3;
    s.chordDegree[0] = 0; s.chordQuality[0] = 1; s.chordSteps[0] = 8;
    s.chordDegree[1] = 4; s.chordQuality[1] = 2; s.chordSteps[1] = 12;
    s.chordDegree[2] = 5; s.chordQuality[2] = 3; s.chordSteps[2] = 16;

    // Insert default I before index 1
    CHECK (casal::insertChord (s, 1));
    CHECK (s.chordLength == 4 && s.valid());
    CHECK (s.chordDegree[0] == 0 && s.chordQuality[0] == 1 && s.chordSteps[0] == 8);
    CHECK (s.chordDegree[1] == 0 && s.chordQuality[1] == 0 && s.chordSteps[1] == 0);
    CHECK (s.chordDegree[2] == 4 && s.chordQuality[2] == 2 && s.chordSteps[2] == 12);
    CHECK (s.chordDegree[3] == 5 && s.chordQuality[3] == 3 && s.chordSteps[3] == 16);

    // Insert at the end
    CHECK (casal::insertChord (s, 4, 3, 4, 6));
    CHECK (s.chordLength == 5 && s.chordDegree[4] == 3 && s.chordQuality[4] == 4 && s.chordSteps[4] == 6);

    // Remove middle element and verify trailing slot is cleared
    CHECK (casal::removeChord (s, 1));
    CHECK (s.chordLength == 4);
    CHECK (s.chordDegree[1] == 4 && s.chordQuality[1] == 2 && s.chordSteps[1] == 12);
    CHECK (s.chordDegree[4] == 0 && s.chordQuality[4] == 0 && s.chordSteps[4] == 0);

    // Move left and right (non-adjacent and adjacent)
    CHECK (casal::moveChord (s, 3, 1));
    CHECK (s.chordDegree[1] == 3 && s.chordQuality[1] == 4 && s.chordSteps[1] == 6);
    CHECK (s.chordDegree[2] == 4 && s.chordQuality[2] == 2 && s.chordSteps[2] == 12);
    CHECK (s.chordDegree[3] == 5 && s.chordQuality[3] == 3 && s.chordSteps[3] == 16);
    CHECK (casal::moveChord (s, 1, 2));
    CHECK (s.chordDegree[1] == 4 && s.chordDegree[2] == 3 && s.chordSteps[2] == 6);

    // Duplicate a 2-chord span [0, 1] -> [0, 1, 0, 1, 2, 3]
    CHECK (casal::duplicateChords (s, 0, 2));
    CHECK (s.chordLength == 6 && s.valid());
    CHECK (s.chordDegree[2] == 0 && s.chordQuality[2] == 1 && s.chordSteps[2] == 8);
    CHECK (s.chordDegree[3] == 4 && s.chordQuality[3] == 2 && s.chordSteps[3] == 12);
    CHECK (s.chordDegree[4] == 3 && s.chordQuality[4] == 4 && s.chordSteps[4] == 6);
    CHECK (s.chordDegree[5] == 5 && s.chordQuality[5] == 3 && s.chordSteps[5] == 16);

    // Duplicate the entire progression (6 -> 12)
    CHECK (casal::duplicateChords (s, 0, s.chordLength));
    CHECK (s.chordLength == 12);
    for (int i = 0; i < 6; ++i)
        CHECK (s.chordDegree[(size_t) (i + 6)] == s.chordDegree[(size_t) i]
            && s.chordQuality[(size_t) (i + 6)] == s.chordQuality[(size_t) i]
            && s.chordSteps[(size_t) (i + 6)] == s.chordSteps[(size_t) i]);
}

TEST (casal_chord_ops_respect_limits_and_leave_snapshot_untouched_on_failure)
{
    auto one = casal::Pattern::emptySnapshot();
    one.chordLength = 1;
    one.chordDegree[0] = 2; one.chordQuality[0] = 1; one.chordSteps[0] = 5;
    const auto oneCopy = one;
    CHECK (! casal::removeChord (one, 0) && one == oneCopy);
    CHECK (! casal::moveChord (one, 0, 0) && one == oneCopy);
    CHECK (! casal::moveChord (one, 0, 1) && one == oneCopy);
    CHECK (! casal::insertChord (one, -1) && ! casal::insertChord (one, 2) && one == oneCopy);
    CHECK (! casal::duplicateChords (one, 0, 0) && ! casal::duplicateChords (one, 0, 2) && one == oneCopy);

    // Fill to kMaxChords (64) and verify insert / duplicate reject cleanly
    auto full = casal::Pattern::emptySnapshot();
    full.chordLength = casal::kMaxChords;
    for (int i = 0; i < casal::kMaxChords; ++i)
        full.chordDegree[(size_t) i] = (uint8_t) (i % 7);
    const auto fullCopy = full;
    CHECK (! casal::insertChord (full, 0) && ! casal::insertChord (full, casal::kMaxChords) && full == fullCopy);
    CHECK (! casal::duplicateChords (full, 0, 1) && full == fullCopy);

    // 40 chords cannot double to 80, but can duplicate a 24-chord span to exactly 64
    full.chordLength = 40;
    const auto fortyCopy = full;
    CHECK (! casal::duplicateChords (full, 0, 40) && full == fortyCopy);
    CHECK (casal::duplicateChords (full, 0, 24) && full.chordLength == 64 && full.valid());
}
