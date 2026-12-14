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
