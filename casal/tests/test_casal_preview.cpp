#include "check.h"

#include "CasalLibrary.h"
#include "CasalPreviewData.h"

#include <algorithm>
#include <cmath>

using namespace casal;

namespace
{
// A part that plays a chord on every gate hit, in the factory tables.
Snapshot chordPart()
{
    auto s = Pattern::defaultSnapshot();
    s.voiceMode = VoiceChord;
    s.pitchMode[PitchA] = PitchChord;
    return s;
}

float lastStep (const ui::PreviewData& d)
{
    float last = 0.0f;
    for (const auto& n : d.notes)
        last = std::max (last, n.step);
    return last;
}
} // namespace

TEST (casal_preview_option_goes_into_a_copy_and_the_part_does_not_change)
{
    Pattern part;
    const auto before = part.snapshot();
    auto copy = before;
    ui::applyPreviewOption (copy, ui::PreviewOption::Strum, 2);
    ui::applyPreviewOption (copy, ui::PreviewOption::Key, 3 * kNumModes + 4);
    ui::applyPreviewOption (copy, ui::PreviewOption::Length, 7);
    CHECK (copy.strum == 2 && copy.root == 3 && copy.mode == 4 && copy.stepsPerChord == 8);
    const auto data = ui::buildPreview (copy, factoryShapes());
    CHECK (data.valid && data.snap.strum == 2);
    CHECK (part.snapshot() == before); // Cancel, Esc, or just looking: the part is as it was
    CHECK (before.strum == 0 && before.stepsPerChord != 8);
}

TEST (casal_preview_plays_the_notes_of_the_copy_with_the_engine)
{
    const auto data = ui::buildPreview (Pattern::defaultSnapshot(), factoryShapes());
    CHECK (data.steps == 16 || data.steps >= 1);
    CHECK (! data.notes.empty());
    CHECK (data.notes.front().step == 0.0f);
    for (const auto& n : data.notes)
        CHECK (n.step >= 0.0f && n.step < (float) data.steps && n.note >= data.lo && n.note <= data.hi && ! n.passing);
    CHECK (data.hi - data.lo >= 11);
}

TEST (casal_preview_a_strum_pushes_the_chord_notes_after_their_step)
{
    const auto shapes = factoryShapes();
    CHECK (shapes.strums.size > 0);
    int rule = -1;
    for (int i = 0; i < shapes.strums.size && rule < 0; ++i)
        if (shapes.strums.offsetMs[(size_t) i][1] > 0)
            rule = i;
    CHECK (rule >= 0);
    auto plain = chordPart();
    auto strummed = plain;
    ui::applyPreviewOption (strummed, ui::PreviewOption::Strum, rule + 1);
    const auto a = ui::buildPreview (plain, shapes);
    const auto b = ui::buildPreview (strummed, shapes);
    CHECK (a.notes.size() == b.notes.size() && ! a.notes.empty());
    bool onGrid = true;
    for (const auto& n : a.notes)
        onGrid = onGrid && std::abs (n.step - std::round (n.step)) < 0.02f;
    CHECK (onGrid);
    bool shifted = false;
    for (const auto& n : b.notes)
        shifted = shifted || std::abs (n.step - std::round (n.step)) > 0.05f;
    CHECK (shifted);
}

TEST (casal_preview_marks_the_passing_chord_and_the_chord_changes)
{
    auto shapes = factoryShapes();
    CHECK (shapes.passing.size > 0);
    shapes.passing.chance[0] = 100;
    shapes.passing.steps[0] = 8; // the last eight steps of each chord, so the Gate meets it
    auto part = chordPart();
    ui::applyPreviewOption (part, ui::PreviewOption::Passing, 1);
    const auto with = ui::buildPreview (part, shapes);
    CHECK (std::any_of (with.notes.begin(), with.notes.end(), [] (const ui::PreviewNote& n) { return n.passing; }));
    const auto without = ui::buildPreview (chordPart(), shapes);
    CHECK (std::none_of (without.notes.begin(), without.notes.end(), [] (const ui::PreviewNote& n) { return n.passing; }));

    auto shorter = chordPart();
    shorter.stepsPerChord = 4;
    auto longer = shorter;
    ui::applyPreviewOption (longer, ui::PreviewOption::Length, 7);
    CHECK ((ui::chordMarks (shorter, 16) == std::vector<int> { 4, 8, 12 }));
    CHECK ((ui::chordMarks (longer, 16) == std::vector<int> { 8 }));
    CHECK (lastStep (ui::buildPreview (shorter, shapes)) < 16.0f);
}

TEST (casal_preview_a_progression_changes_the_chords_of_the_copy)
{
    const auto& lib = *factoryLibrary();
    CHECK (lib.progressions.size() > 1);
    const auto part = chordPart();
    auto copy = part;
    ui::applyPreviewOption (copy, ui::PreviewOption::Progression, 1, &lib.progressions);
    CHECK (copy.chordLength == lib.progressions.items[1].length);
    CHECK (part.chordLength == chordPart().chordLength); // the original is not touched
    const auto d = ui::buildPreview (copy, lib.shapes);
    CHECK (d.valid && ! d.notes.empty());
}

TEST (casal_live_phrase_names_each_chord_at_the_step_it_enters)
{
    const auto entries = [] (std::initializer_list<int> degrees, std::initializer_list<int> durations, int stepsPerChord, int steps)
    {
        auto s = Pattern::emptySnapshot();
        s.stepsPerChord = stepsPerChord;
        s.chordLength = (int) degrees.size();
        s.chordQuality.fill (0);
        s.chordSteps.fill (0);
        std::copy (degrees.begin(), degrees.end(), s.chordDegree.begin());
        std::copy (durations.begin(), durations.end(), s.chordSteps.begin());
        std::vector<std::pair<int, int>> out;
        for (const auto& e : ui::chordEntries (s, steps))
            out.push_back ({ e.step, e.cell });
        return out;
    };
    using Want = std::vector<std::pair<int, int>>;
    CHECK ((entries ({ 0, 5, 2, 6 }, {}, 16, 16) == Want { { 0, 0 } }));                               // a bar each: only the first is in sight
    CHECK ((entries ({ 0, 5, 2, 6 }, {}, 16, 32) == Want { { 0, 0 }, { 16, 1 } }));
    CHECK ((entries ({ 0, 5, 2, 6 }, { 6, 0, 3, 5 }, 4, 18) == Want { { 0, 0 }, { 6, 1 }, { 10, 2 }, { 13, 3 } })); // unequal, 0 = the default length
    CHECK ((entries ({ 0, 5 }, { 3, 5 }, 4, 16) == Want { { 0, 0 }, { 3, 1 }, { 8, 0 }, { 11, 1 } }));  // the lane starts again
    CHECK ((entries ({ 0, 0, 4 }, {}, 4, 16) == Want { { 0, 0 }, { 8, 2 }, { 12, 0 } }));               // the same chord goes on
    CHECK ((entries ({ 3 }, {}, 1, 16) == Want { { 0, 0 } }));
}

TEST (casal_preview_type_and_length_go_to_the_lane_or_to_one_chord)
{
    auto s = chordPart();
    s.chordLength = 3;
    const auto before = s;
    ui::applyPreviewOption (s, ui::PreviewOption::Shape, 4);
    CHECK (s.harmonize == FixedShape && s.shape == 3 && s.chordQuality == before.chordQuality);
    ui::applyPreviewOption (s, ui::PreviewOption::Shape, 0);
    CHECK (s.harmonize == Diatonic);
    ui::applyPreviewOption (s, ui::PreviewOption::ChordType, 4, nullptr, 1);
    ui::applyPreviewOption (s, ui::PreviewOption::ChordLength, 8, nullptr, 2);
    CHECK (s.chordQuality[1] == 4 && s.chordQuality[0] == before.chordQuality[0] && s.chordSteps[2] == 8 && s.stepsPerChord == before.stepsPerChord);
}
