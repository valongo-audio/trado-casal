#include "check.h"

#include "Clip.h"

using namespace trado;
using range::Range;

namespace
{
void fill (Pattern& p, int voice)
{
    for (int s = 0; s < 8; ++s)
        p.setCell (voice, s, { s % 2 == 0, 10 + s * 10, 100 - s * 5, 1 + s % 4 });
}
} // namespace

TEST (clip_capture_reads_all_four_values)
{
    Pattern p;
    fill (p, 2);
    const auto c = clip::capture (p, 2, { 1, 3 });
    CHECK (c.size() == 3);
    CHECK (! c[0].on && c[0].velocity == 20 && c[0].chance == 95 && c[0].repeat == 2);
    CHECK (c[1].on && c[1].velocity == 30 && c[1].chance == 90 && c[1].repeat == 3);
}

TEST (clip_capture_is_clipped_to_the_pattern_length)
{
    Pattern p;
    CHECK (clip::capture (p, 0, { 10, 40 }).size() == 6); // steps 10..15 of a 16-step pattern
    CHECK (clip::capture (p, 0, { 20, 30 }).empty());
}

TEST (clip_paste_copies_values_to_another_place_and_track)
{
    Pattern p;
    fill (p, 2);
    const auto c = clip::capture (p, 2, { 0, 3 });
    const auto r = clip::paste (p, 5, 8, c);
    CHECK (r.first == 8 && r.last == 11);

    for (int i = 0; i < 4; ++i)
        CHECK (p.getCell (5, 8 + i).on == p.getCell (2, i).on && p.getVelocity (5, 8 + i) == p.getVelocity (2, i)
               && p.getChance (5, 8 + i) == p.getChance (2, i) && p.getRepeat (5, 8 + i) == p.getRepeat (2, i));

    CHECK (! p.get (5, 7) && ! p.get (5, 12)); // the neighbours are untouched
}

TEST (clip_paste_drops_what_falls_beyond_the_pattern)
{
    Pattern p;
    fill (p, 0);
    const auto c = clip::capture (p, 0, { 0, 7 });
    const auto r = clip::paste (p, 1, 12, c);
    CHECK (r.first == 12 && r.last == 15 && r.length() == 4);
    CHECK (p.getVelocity (1, 15) == p.getVelocity (0, 3));
    CHECK (clip::paste (p, 1, 16, c).length() == 0);
    CHECK (clip::paste (p, 1, -1, c).length() == 0);

    p.setNumSteps (32);
    CHECK (clip::paste (p, 1, 24, c).length() == 8);
}

TEST (clip_paste_keeps_the_reserved_bits_of_the_destination)
{
    Pattern p;
    fill (p, 0);
    p.setRaw (1, 2, p.getRaw (1, 2) | cell::kAccentMask | (3u << cell::kConditionShift));
    clip::paste (p, 1, 2, clip::capture (p, 0, { 4, 5 }));
    CHECK ((p.getRaw (1, 2) & cell::kReservedMask) == (cell::kAccentMask | (3u << cell::kConditionShift)));
    CHECK (p.getVelocity (1, 2) == 50);
}

TEST (clip_clear_resets_the_whole_cell)
{
    Pattern p;
    fill (p, 3);
    p.setRaw (3, 1, p.getRaw (3, 1) | cell::kAccentMask);
    clip::clear (p, 3, { 0, 3 });

    for (int s = 0; s < 4; ++s)
    {
        CHECK (! p.get (3, s) && p.getVelocity (3, s) == cell::kDefaultVelocity && p.getChance (3, s) == cell::kDefaultChance
               && p.getRepeat (3, s) == cell::kDefaultRepeat);
    }

    CHECK (p.getRaw (3, 1) == cell::kDefault); // accent, flam, condition and lock go too
    CHECK (p.getVelocity (3, 4) == 50 && p.get (3, 4)); // outside the range: untouched

    clip::clear (p, 3, { 0, 99 }); // beyond the length is ignored, no crash
    CHECK (! p.get (3, 6));
}

TEST (clip_clear_track_empties_every_step_even_past_the_length)
{
    Pattern p;
    fill (p, 3);
    p.setRaw (3, 40, cell::pack (true, 90, 100, 1) | cell::kAccentMask | cell::kFlamMask | cell::kLockMask);
    p.setRaw (4, 40, cell::pack (true, 90, 100, 1));
    clip::clearTrack (p, 3);

    for (int s = 0; s < kMaxSteps; ++s)
        CHECK (p.getRaw (3, s) == cell::kDefault);

    CHECK (p.getRaw (4, 40) == cell::pack (true, 90, 100, 1)); // another track: untouched
}

TEST (clip_duplicate_repeats_the_range_right_after_it)
{
    Pattern p;
    fill (p, 4);
    const auto r = clip::duplicate (p, 4, { 0, 3 });
    CHECK (r.first == 4 && r.last == 7);
    // fill() wrote steps 4..7 with its own values; duplicate replaced them with a copy of 0..3.
    for (int i = 0; i < 4; ++i)
        CHECK (p.getRaw (4, 4 + i) == p.getRaw (4, i));

    CHECK (clip::duplicate (p, 4, { 12, 15 }).length() == 0); // no room after step 15
}

TEST (clip_text_round_trips)
{
    Pattern p;
    fill (p, 6);
    const auto c = clip::capture (p, 6, { 0, 7 });
    const auto text = clip::toText (c);
    CHECK (text.rfind ("TRADO-CLIP 1 8 ", 0) == 0);

    const auto back = clip::fromText (text);
    CHECK (back.has_value() && back->size() == 8);

    for (std::size_t i = 0; back && i < back->size(); ++i)
        CHECK ((*back)[i].on == c[i].on && (*back)[i].velocity == c[i].velocity && (*back)[i].chance == c[i].chance
               && (*back)[i].repeat == c[i].repeat);

    CHECK (clip::fromText (text + "\n").has_value()); // trailing newline from a text editor
}

TEST (clip_text_rejects_foreign_or_damaged_content)
{
    CHECK (! clip::fromText ("").has_value());
    CHECK (! clip::fromText ("hello").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 2 1 1/100/100/1").has_value());   // other version
    CHECK (! clip::fromText ("TRADO-CLIP 1 0").has_value());              // empty
    CHECK (! clip::fromText ("TRADO-CLIP 1 65 1/100/100/1").has_value()); // more than kMaxSteps
    CHECK (! clip::fromText ("TRADO-CLIP 1 2 1/100/100/1").has_value());  // fewer steps than announced
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/100/100/1 1/100/100/1").has_value()); // more steps
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 2/100/100/1").has_value());  // on must be 0 or 1
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/0/100/1").has_value());    // velocity 0
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/128/100/1").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/100/101/1").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/100/100/5").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/100/100").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/100/100/1x").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/-5/100/1").has_value());
    CHECK (! clip::fromText ("TRADO-CLIP 1 1 1/99999999999/100/1").has_value());
    CHECK (clip::fromText ("TRADO-CLIP 1 1 1/127/0/4").has_value());      // the extremes are valid
}

TEST (clip_paste_start_is_selection_or_visible_page)
{
    CHECK (clip::pasteStart (true, { 5, 9 }, 1, 16, 32) == 5);
    CHECK (clip::pasteStart (false, { 0, 0 }, 0, 16, 32) == 0);
    CHECK (clip::pasteStart (false, { 0, 0 }, 1, 16, 32) == 16);
    CHECK (clip::pasteStart (false, { 0, 0 }, 3, 16, 64) == 48);
    CHECK (clip::pasteStart (false, { 0, 0 }, 3, 16, 16) == 15); // clamped to the pattern
}

TEST (clip_paste_16_steps_at_step_16_keeps_values_and_reserved_bits)
{
    Pattern p;
    p.setNumSteps (32);
    p.setCell (0, 3, { true, 77, 66, 3 });
    p.setCell (0, 4, { true, 12, 33, 4 });
    p.setAccent (3, 20, true);
    p.setCell (3, 20, { true, 100, 100, 1 });
    p.setAccent (3, 20, true);
    const auto c = clip::capture (p, 0, { 0, 15 });
    const int start = clip::pasteStart (false, { 0, 0 }, 1, 16, 32);
    const auto r = clip::paste (p, 3, start, c);
    CHECK (r.first == 16 && r.last == 31);
    CHECK (p.get (3, 19) && p.getVelocity (3, 19) == 77 && p.getChance (3, 19) == 66 && p.getRepeat (3, 19) == 3);
    CHECK (p.get (3, 20) && p.getVelocity (3, 20) == 12 && p.getChance (3, 20) == 33 && p.getRepeat (3, 20) == 4);
    CHECK (p.getAccent (3, 20)); // reserved bits of the destination survive
    CHECK (! p.get (0, 16)); // the source page's track is untouched beyond the paste
}
