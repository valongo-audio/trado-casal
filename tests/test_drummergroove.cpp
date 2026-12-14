#include "check.h"
#include "drummer_fixture.h"

#include "DrummerGroove.h"
#include "Undo.h"

// The Drummer's Swing wheel and "Apply style groove": they write the Groove panel's global values (one for the four
// patterns), never cells, and they are not part of undo.

using namespace trado;
using namespace trado::drummer;

TEST (drummergroove_suggestion_uses_the_styles_values_and_defaults_for_the_missing_ones)
{
    auto st = fixture::emptyStyle();
    CHECK (! stylegroove::suggestedSwing (&st));      // no swing of its own: no green mark
    CHECK (! stylegroove::suggestedSwing (nullptr));
    CHECK (stylegroove::suggested (st) == stylegroove::GrooveValues {}); // played straight, no humanize

    st.suggested.swing = 58;
    st.suggested.humanizeTiming = 4;
    CHECK (stylegroove::suggestedSwing (&st) == 58);
    const auto g = stylegroove::suggested (st);
    CHECK (g.swing == 58 && g.humanizeVelocity == groove::kDefaultHumanizeVelocity && g.humanizeTiming == 4);

    st.suggested.swing = 90; // out of the panel's range (a validated style never has it): clamped
    st.suggested.humanizeVelocity = 99;
    CHECK (stylegroove::suggestedSwing (&st) == groove::kMaxSwing);
    CHECK (stylegroove::suggested (st).humanizeVelocity == groove::kMaxHumanizeVelocity);

    // Every factory style's suggestion is valid for the Groove panel.
    for (const char* id : { "rock", "house", "breakbeat" })
    {
        const auto& f = fixture::factory (id);
        const auto s = stylegroove::suggested (f);
        CHECK (groove::isValidSwing (s.swing) && groove::isValidHumanizeVelocity (s.humanizeVelocity) && groove::isValidHumanizeTiming (s.humanizeTiming));
    }
}

TEST (drummergroove_apply_writes_the_groove_panel_values_and_nothing_else)
{
    Pattern p;
    p.set (0, 0, true);
    p.setSelectedPattern (2); // the groove is the selected part's: apply writes part 2's
    p.setAccentVelocity (110);
    p.setNoteLength (80);
    p.setFlamTime (30);
    const auto cell = p.getRawAt (0, 0, 0);

    undo::Snapshot before;
    undo::capture (p, 0, before);

    CHECK (stylegroove::apply (p, { 62, 8, 5 }));
    CHECK (p.getSwing() == 62 && p.getHumanizeVelocity() == 8 && p.getHumanizeTiming() == 5);
    CHECK (stylegroove::current (p) == (stylegroove::GrooveValues { 62, 8, 5 }));
    CHECK (! stylegroove::apply (p, { 62, 8, 5 })); // already there

    // The other groove values, the cells and the undo history are untouched.
    CHECK (p.getAccentVelocity() == 110 && p.getNoteLength() == 80);
    CHECK (p.getRawAt (0, 0, 0) == cell);
    CHECK (undo::diff (before, p, 0).empty());

    // Out-of-range values are clamped, never rejected half-way.
    stylegroove::apply (p, { 10, -3, 400 });
    CHECK (p.getSwing() == groove::kMinSwing && p.getHumanizeVelocity() == 0 && p.getHumanizeTiming() == groove::kMaxHumanizeTiming);
}

TEST (drummergroove_choosing_a_style_applies_only_what_the_style_gives)
{
    Pattern p;
    stylegroove::apply (p, { 58, 4, 3 });
    style::Style st;
    CHECK (! stylegroove::applyGiven (p, st)); // a style with no suggestion leaves the part alone
    CHECK (stylegroove::current (p) == (stylegroove::GrooveValues { 58, 4, 3 }));

    st.suggested.swing = 66;
    CHECK (stylegroove::applyGiven (p, st));
    CHECK (stylegroove::current (p) == (stylegroove::GrooveValues { 66, 4, 3 })); // humanize stays: the style says nothing about it

    st.suggested.humanizeVelocity = 9;
    st.suggested.humanizeTiming = 400;
    stylegroove::applyGiven (p, st);
    CHECK (p.getSwing() == 66 && p.getHumanizeVelocity() == 9 && p.getHumanizeTiming() == groove::kMaxHumanizeTiming);
}

TEST (drummergroove_the_wheel_and_the_groove_panel_share_one_value)
{
    Pattern p;
    CHECK (stylegroove::setSwing (p, 57));
    CHECK (p.getSwing() == 57);       // what the Groove panel shows
    CHECK (! stylegroove::setSwing (p, 57));
    p.setSwing (66);                  // the Groove panel moves it
    CHECK (stylegroove::current (p).swing == 66); // what the wheel shows
    CHECK (stylegroove::setSwing (p, 99) && p.getSwing() == groove::kMaxSwing);

    CHECK (stylegroove::wheelPosition (50) == 0.0 && stylegroove::wheelPosition (75) == 1.0);
    CHECK (std::abs (stylegroove::wheelPosition (60) - 0.4) < 1e-9);

    // Dragging: one percent every 6 px upwards, clamped; a click without moving keeps the value.
    CHECK (stylegroove::swingFromDrag (55, 0.0, 6.0) == 55);
    CHECK (stylegroove::swingFromDrag (55, 30.0, 6.0) == 60);
    CHECK (stylegroove::swingFromDrag (55, -60.0, 6.0) == 50);
    CHECK (stylegroove::swingFromDrag (70, 600.0, 6.0) == 75);
    CHECK (stylegroove::swingFromDrag (70, 10.0, 0.0) == 70);
}

TEST (drummergroove_the_wheel_and_apply_style_groove_write_the_selected_part_only)
{
    // the groove is per part; the Drummer writes the one of the part you are looking at, like the Groove panel.
    Pattern p;
    p.setNumParts (3);
    p.setSelectedPattern (1);
    CHECK (stylegroove::setSwing (p, 64));
    CHECK (stylegroove::apply (p, { 70, 6, 4 }));
    CHECK (p.getSwingAt (1) == 70 && p.getHumanizeVelocityAt (1) == 6 && p.getHumanizeTimingAt (1) == 4);
    CHECK (p.getGrooveAt (0) == groove::Settings {} && p.getGrooveAt (2) == groove::Settings {});

    p.setSelectedPattern (2);
    CHECK (stylegroove::current (p) == (stylegroove::GrooveValues { 50, 0, 0 })); // the wheel shows part 3's
}
