#include "check.h"
#include "drummer_fixture.h"
#include "song_fixture.h"

#include "DrummerState.h"
#include "PatternState.h"
#include "SongIo.h"

#include <cmath>
#include <limits>

using namespace trado;
using trado::drummer::DrummerState;
using trado::style::Piece;

namespace
{
bool sameCellsEverywhere (const Pattern& a, const Pattern& b)
{
    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        if (a.getNumStepsAt (slot) != b.getNumStepsAt (slot))
            return false;

        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                if (a.getRawAt (slot, v, s) != b.getRawAt (slot, v, s))
                    return false;
    }

    return true;
}

void fillAllSlots (Pattern& p)
{
    for (int slot = 0; slot < kNumPatterns; ++slot)
        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                if ((v * 5 + s * 3 + slot) % 7 == 0)
                    p.setRawAt (slot, v, s, cell::pack (true, 1 + (v * 9 + s) % 127, 100, 1));
}

/** Every field away from its default, at or near the extremes. */
DrummerState extremeState()
{
    DrummerState d;
    d.recipe (0).style = std::string (DrummerState::kMaxStyleIdLength, 'z');
    d.recipe (0).style[0] = '0';
    d.recipe (0).style[1] = '_';
    d.recipe (0).style[2] = '-';
    d.recipe (0).complexity = 0.0;
    d.recipe (0).intensity = 1.0;
    d.fills[0] = std::nextafter (1.0, 0.0);
    d.recipe (0).seed = std::numeric_limits<std::uint64_t>::max();
    d.recipe (0).pieces = DrummerState::kAllPieces;
    d.recipe (0).manners = { -0.5, 0.5, 1.0 / 3.0, -1.0e-300, 0.0, 0.123456789012345, -0.25, 0.4999999999999999 };
    d.advanced = true;
    d.locks = { DrummerState::kAllRows, 0u, 1u, 1u << 13 };
    drummer::fixture::own (d); // the song carries the style the recipe names
    return d;
}

/** The `<STYLE>` element of the factory style `id`: a song carries every style a recipe names. */
juce::String styleElement (const std::string& id)
{
    juce::XmlElement e ("STYLE");
    e.addTextElement (juce::String::fromUTF8 (style::factoryStyleText (id).c_str()));
    return e.toString (juce::XmlElement::TextFormat().singleLine());
}

juce::String stateWithDrummer (const juce::String& drummerElements)
{
    return "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\"/>" + drummerElements + "</TRADO>";
}

bool readText (Pattern& p, DrummerState& d, const juce::String& text)
{
    return state::read (p, d, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8()));
}

juce::String asText (const juce::MemoryBlock& block) { return juce::String::fromUTF8 (static_cast<const char*> (block.getData()), static_cast<int> (block.getSize())); }
} // namespace

// --- The Drummer's saved settings as pure data  -------------------------------------------------

TEST (drummer_state_defaults)
{
    const DrummerState d;
    CHECK (d.recipe (0).style.empty());
    CHECK (d.recipe (0).complexity == 0.5 && d.recipe (0).intensity == 0.5 && d.fills[0] == 0.0 && d.recipe (0).seed == 1);
    CHECK (d.recipe (0).pieces == 0 && ! d.advanced);

    for (double m : d.recipe (0).manners)
        CHECK (m == 0.0);

    for (auto mask : d.locks)
        CHECK (mask == 0);

    CHECK (d.isValid() && d.isDefault());
    CHECK (DrummerState::kAllPieces == 0x1FFu && DrummerState::kAllRows == 0xFFFFFFFFu);
}

TEST (drummer_state_validates_every_field)
{
    auto valid = [] (auto change)
    {
        DrummerState d;
        change (d);
        return d.isValid();
    };

    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();

    // Extremes are valid.
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).complexity = 0.0; d.recipe (0).intensity = 1.0; d.fills[0] = 1.0; d.fills[31] = 0.25; }));
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).seed = std::numeric_limits<std::uint64_t>::max(); }));
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).seed = 0; }));
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).pieces = DrummerState::kAllPieces; d.recipe (0).manners.fill (-0.5); d.recipe (0).manners[7] = 0.5; }));
    CHECK (valid ([] (DrummerState& d) { d.locks.fill (DrummerState::kAllRows); }));
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).style = "rock"; }));
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).style = "not_in_any_library-2"; })); // unknown but well-formed
    CHECK (valid ([] (DrummerState& d) { d.recipe (0).style = std::string (64, 'a'); }));

    // Out of range.
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).complexity = -0.001; }));
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).intensity = 1.001; }));
    CHECK (! valid ([nan] (DrummerState& d) { d.fills[17] = nan; }));
    CHECK (! valid ([inf] (DrummerState& d) { d.recipe (0).complexity = inf; }));
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).pieces = 0x200u; }));
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).manners[3] = 0.5001; }));
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).manners[0] = -0.75; }));
    CHECK (valid ([] (DrummerState& d) { d.locks[3] = 0x80000000u; })); // the mask has a bit for each of the 32 reserved rows
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).style = std::string (65, 'a'); }));
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).style = "Rock"; }));
    CHECK (! valid ([] (DrummerState& d) { d.recipe (0).style = "rock house"; }));
}

TEST (drummer_state_accessors_pieces_manners_and_locks)
{
    DrummerState d;
    d.recipe (0).setPieceOn (Piece::hihat, true);
    d.recipe (0).setPieceOn (Piece::toms, true);
    CHECK (d.recipe (0).isPieceOn (Piece::hihat) && d.recipe (0).isPieceOn (Piece::toms) && ! d.recipe (0).isPieceOn (Piece::kick));
    CHECK (d.recipe (0).pieces == ((1u << 4) | (1u << 7)));
    d.recipe (0).setPieceOn (Piece::hihat, false);
    CHECK (d.recipe (0).pieces == (1u << 7));
    d.recipe (0).setPieceOn (static_cast<Piece> (9), true); // ignored
    CHECK (d.recipe (0).pieces == (1u << 7) && ! d.recipe (0).isPieceOn (static_cast<Piece> (9)));

    d.recipe (0).setManner (Piece::snare, 0.25);
    d.recipe (0).setManner (Piece::ride, 3.0);  // clamped
    d.recipe (0).setManner (Piece::rim, -1.0);  // clamped
    CHECK (d.recipe (0).getManner (Piece::snare) == 0.25 && d.recipe (0).getManner (Piece::ride) == 0.5 && d.recipe (0).getManner (Piece::rim) == -0.5);
    CHECK (d.isValid() && ! d.isDefault());

    d.setLocked (0, 0, true);
    d.setLocked (3, 13, true);
    d.setLocked (1, kMaxRows, true); // ignored: no such row
    d.setLocked (4, 0, true);   // ignored: no slot 4
    CHECK (d.isLocked (0, 0) && d.isLocked (3, 13) && ! d.isLocked (1, 0) && ! d.isLocked (0, 13));
    CHECK (d.locks[0] == 1u && d.locks[1] == 0 && d.locks[2] == 0 && d.locks[3] == (1u << 13));
    d.setLocked (0, 0, false);
    CHECK (d.locks[0] == 0 && ! d.isLocked (-1, 0) && ! d.isLocked (0, -1));
}

TEST (drummer_state_every_part_has_its_own_recipe_and_a_part_without_a_style_is_manual)
{
    DrummerState d;

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (! d.hasRecipe (slot) && d.recipe (slot).isDefault()); // a new instance: every part is manual

    d.recipe (3).style = "rock";
    d.recipe (3).complexity = 0.8;
    d.recipe (3).seed = 77;
    d.recipe (3).setPieceOn (Piece::kick, true);
    CHECK (d.hasRecipe (3) && ! d.hasRecipe (2) && ! d.hasRecipe (4));
    CHECK (d.recipe (2).isDefault() && d.recipe (4).isDefault()); // the other parts are left alone
    CHECK (d.recipe (3).complexity == 0.8 && d.recipe (3).seed == 77 && d.recipe (3).isPieceOn (Piece::kick));
    CHECK (d.isValid() && ! d.isDefault());

    // The pad moved without a style still leaves the part manual (only a style makes a recipe).
    d.recipe (5).complexity = 0.1;
    CHECK (! d.hasRecipe (5) && ! d.recipe (5).isDefault());

    // An invalid slot reads as a manual part, and what is written there is lost.
    const auto before = d;
    CHECK (! d.hasRecipe (-1) && ! d.hasRecipe (kNumPatterns));
    d.recipe (kNumPatterns).style = "house";
    d.recipe (-1).complexity = 0.9;
    CHECK (d.recipe (kNumPatterns).isDefault() && d.recipe (-1).isDefault());
    CHECK (d == before && ! d.hasRecipe (kNumPatterns));
    const auto& constD = d;
    CHECK (constD.recipe (-7).isDefault() && constD.recipe (kNumPatterns).style.empty());

    // Validation and equality cover every part's recipe.
    auto bad = d;
    bad.recipe (31).intensity = 1.5;
    CHECK (! bad.isValid());
    bad = d;
    bad.recipe (17).style = "Not An Id";
    CHECK (! bad.isValid());
    bad = d;
    bad.recipe (31).manners[2] = 0.25;
    CHECK (bad.isValid() && bad != d);
    bad = d;
    bad.recipe (9).seed = 2;
    CHECK (bad != d);
}

// --- <DRUMMER/> in the project state -------------------------------------------------------------------------------------------

TEST (drummer_state_round_trips_every_field_at_the_extremes)
{
    const auto saved = extremeState();
    CHECK (saved.isValid());

    Pattern a;
    fillAllSlots (a);
    juce::MemoryBlock block;
    state::write (a, saved, block);
    CHECK (asText (block).contains ("<DRUMMER"));

    Pattern b;
    DrummerState loaded;
    CHECK (state::read (b, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (loaded == saved); // bit-exact doubles and the full 64-bit seed
    CHECK (sameCellsEverywhere (a, b));

    // A second set: seed 0, mid values, the Advanced fold closed and no pieces.
    DrummerState other;
    other.recipe (0).style = "rock";
    other.recipe (0).complexity = 0.7123;
    other.recipe (0).intensity = 1.0e-9;
    other.recipe (0).seed = 0;
    other.recipe (0).manners[4] = 0.1;
    other.locks[1] = 0x2AAAu;
    drummer::fixture::own (other);
    state::write (a, other, block);

    DrummerState again = extremeState();
    CHECK (state::read (b, again, block.getData(), static_cast<int> (block.getSize())));
    CHECK (again == other);
}

namespace
{
/** 32 parts: every third one manual (and one manual part with its pad moved), the others each with a recipe of its own. */
DrummerState everyPartState()
{
    DrummerState d;

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        if (slot % 3 == 2)
            continue; // manual

        auto& r = d.recipe (slot);
        r.style = slot % 2 == 0 ? "rock" : "style-" + std::to_string (slot);
        r.complexity = slot / 31.0;
        r.intensity = 1.0 - slot / 64.0;
        r.seed = 0xFFFFFFFF00000000ull + static_cast<std::uint64_t> (slot);
        r.pieces = static_cast<std::uint32_t> (slot * 7) & DrummerState::kAllPieces;
        r.manners[static_cast<std::size_t> (slot % style::kNumPieces)] = (slot % 5 - 2) * 0.2;
        d.fills[static_cast<std::size_t> (slot)] = (slot % 4) / 3.0;
        d.locks[static_cast<std::size_t> (slot)] = 1u << slot;
    }

    d.recipe (5).complexity = 0.25; // a manual part whose pad was moved: still no recipe, but it reads back as it was
    d.advanced = true;
    drummer::fixture::own (d);
    return d;
}
} // namespace

TEST (drummer_state_round_trips_a_recipe_in_every_part_and_writes_none_for_a_manual_part)
{
    const auto saved = everyPartState();
    CHECK (saved.isValid() && saved.hasRecipe (0) && saved.hasRecipe (31) && ! saved.hasRecipe (2) && ! saved.hasRecipe (5));

    Pattern a;
    a.setNumParts (kNumPatterns);
    fillAllSlots (a);
    juce::MemoryBlock block;
    state::write (a, saved, block);
    const auto text = asText (block);
    CHECK (text.startsWith ("<TRADO version=\"1\""));

    int recipes = 0;

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        const bool written = text.contains ("<RECIPE slot=\"" + juce::String (slot) + "\"");
        CHECK (written == ! saved.recipe (slot).isDefault());
        recipes += written ? 1 : 0;
    }

    CHECK (recipes == 23 && ! text.contains ("<RECIPE slot=\"2\"") && text.contains ("<RECIPE slot=\"5\" complexity=\"0.25\""));
    CHECK (! text.contains ("<DRUMMER style=") && ! text.contains ("<DRUMMER complexity=")); // the recipe is not on the DRUMMER element any more

    Pattern b;
    DrummerState loaded;
    CHECK (state::read (b, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (loaded == saved);
    CHECK (sameCellsEverywhere (a, b) && b.getNumParts() == kNumPatterns);

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (loaded.hasRecipe (slot) == (slot % 3 != 2));
}

TEST (drummer_state_a_bad_recipe_in_any_part_rejects_the_whole_state)
{
    const auto saved = everyPartState();
    Pattern a;
    a.setNumParts (kNumPatterns);
    fillAllSlots (a);
    juce::MemoryBlock block;
    state::write (a, saved, block);
    const auto good = asText (block);

    const auto breakIt = [&] (const juce::String& from, const juce::String& to)
    {
        CHECK (good.contains (from));
        return good.replaceFirstOccurrenceOf (from, to);
    };

    for (const auto& bad : { breakIt ("<RECIPE slot=\"31\"", "<RECIPE slot=\"32\""),        // no such part
                             breakIt ("<RECIPE slot=\"31\"", "<RECIPE slot=\"30\""),        // part 30 twice
                             breakIt ("<RECIPE slot=\"31\"", "<RECIPE"),                     // no part
                             breakIt ("<RECIPE slot=\"28\" style=\"rock\"", "<RECIPE slot=\"28\" style=\"Rock\""),
                             breakIt ("<RECIPE slot=\"31\" style=\"style-31\" complexity=\"1.0\"", "<RECIPE slot=\"31\" style=\"style-31\" complexity=\"1.5\"") })
    {
        Pattern p;
        p.set (2, 2, true);
        DrummerState d = extremeState();
        CHECK (! readText (p, d, bad));
        CHECK (d == extremeState() && p.get (2, 2) && p.getNumParts() == kDefaultParts);
    }
}

TEST (drummer_state_absent_or_empty_element_loads_the_defaults)
{
    // A project saved before the Drummer: the state goes back to the default, even if it held something.
    Pattern p;
    DrummerState d = extremeState();
    CHECK (readText (p, d, stateWithDrummer ("")));
    CHECK (d.isDefault());

    d = extremeState();
    CHECK (readText (p, d, stateWithDrummer ("<DRUMMER/>")));
    CHECK (d.isDefault());

    // One attribute alone: the rest are defaults.
    CHECK (readText (p, d, stateWithDrummer ("<DRUMMER locks2=\"8192\"/>")));
    CHECK (d.locks[2] == (1u << 13) && d.locks[0] == 0 && d.recipe (0).seed == 1 && d.recipe (0).complexity == 0.5 && d.recipe (0).pieces == 0 && d.recipe (0).style.empty());

    // The default state is not written, so a project that never used the Drummer keeps its old shape.
    juce::MemoryBlock block;
    state::write (p, DrummerState {}, block);
    CHECK (! asText (block).contains ("DRUMMER"));
}

TEST (drummer_state_out_of_range_rejects_the_whole_state_and_leaves_it_untouched)
{
    for (const char* bad : {
             "<DRUMMER><RECIPE slot=\"0\" complexity=\"1.0001\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" complexity=\"-0.1\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" complexity=\"nan\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" complexity=\"inf\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"0\" complexity=\"\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" complexity=\"0.5x\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" complexity=\" 0.5\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" complexity=\".5\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"0\" complexity=\"0,5\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" intensity=\"2\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" intensity=\"1e1\"/></DRUMMER>", "<DRUMMER fills3=\"-0.01\"/>",
             "<DRUMMER fills31=\"1.\"/>", "<DRUMMER><RECIPE slot=\"0\" seed=\"-1\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" seed=\"18446744073709551616\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" seed=\"1.5\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"0\" seed=\"\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" seed=\"0x10\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" pieces=\"512\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" pieces=\"-1\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"0\" manner_kick=\"0.51\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" manner_toms=\"-0.6\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" manner_hihat=\"x\"/></DRUMMER>", "<DRUMMER advanced=\"2\"/>",
             "<DRUMMER advanced=\"yes\"/>", "<DRUMMER locks0=\"4294967296\"/>", "<DRUMMER locks3=\"99999999999\"/>", "<DRUMMER locks1=\"-1\"/>",
             "<DRUMMER locks2=\"99999999999999999999999\"/>", "<DRUMMER><RECIPE slot=\"0\" style=\"Rock\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"0\" style=\"a b\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"0\" style=\"zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\"/></DRUMMER>", // 65 characters
             "<DRUMMER/><DRUMMER/>",
             // A recipe needs its part (0-31, once each), and a bad value in any part's recipe rejects the state too.
             "<DRUMMER><RECIPE style=\"rock\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"32\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"-1\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"x\"/></DRUMMER>", "<DRUMMER><RECIPE slot=\"\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"3\" style=\"rock\"/><RECIPE slot=\"3\" style=\"house\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"0\" style=\"rock\"/><RECIPE slot=\"31\" intensity=\"1.5\"/></DRUMMER>",
             "<DRUMMER><RECIPE slot=\"17\" manner_ride=\"0.75\"/></DRUMMER>" })
    {
        Pattern p;
        p.set (2, 2, true);
        p.setSwing (60);
        DrummerState d = extremeState();
        CHECK (! readText (p, d, stateWithDrummer (bad)));
        CHECK (d == extremeState());
        CHECK (p.get (2, 2) && ! p.get (0, 0) && p.getSwing() == 60);

        // The overload without a Drummer state rejects it too.
        const auto text = stateWithDrummer (bad);
        CHECK (! state::read (p, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())));
        CHECK (p.get (2, 2) && ! p.get (0, 0));
    }

    // The limits themselves are accepted.
    Pattern p;
    DrummerState d;
    CHECK (readText (p, d, stateWithDrummer ("<DRUMMER fills0=\"1.0\" fills9=\"0.5\" advanced=\"1\" locks0=\"16383\" locks3=\"0\">"
                                             "<RECIPE slot=\"0\" complexity=\"0\" intensity=\"1\" seed=\"18446744073709551615\" pieces=\"255\" "
                                             "manner_kick=\"-0.5\" manner_toms=\"0.5\" manner_snare=\"2.5e-1\"/>"
                                             "<RECIPE slot=\"31\" style=\"house\" complexity=\"1\"/>" + styleElement ("house") + "</DRUMMER>")));
    CHECK (d.recipe (0).complexity == 0.0 && d.recipe (0).intensity == 1.0 && d.fills[0] == 1.0 && d.recipe (0).seed == std::numeric_limits<std::uint64_t>::max());
    CHECK (d.recipe (0).pieces == 255 && d.recipe (0).getManner (Piece::kick) == -0.5 && d.recipe (0).getManner (Piece::toms) == 0.5 && d.recipe (0).getManner (Piece::snare) == 0.25);
    CHECK (d.advanced && d.locks[0] == 16383 && d.locks[3] == 0);
    CHECK (d.hasRecipe (31) && d.recipe (31).style == "house" && d.recipe (31).complexity == 1.0 && d.recipe (31).intensity == 0.5 && d.recipe (31).seed == 1);
    CHECK (! d.hasRecipe (0) && d.recipe (1).isDefault()); // part 0's recipe has no style: still a manual part
}

TEST (drummer_state_a_recipe_names_a_style_of_the_song_and_nothing_else)
{
    // a recipe whose style the project does not carry rejects the whole state; with its `<STYLE>` it loads and keeps its id.
    Pattern p;
    DrummerState d;
    CHECK (! readText (p, d, stateWithDrummer ("<DRUMMER><RECIPE slot=\"0\" style=\"rock\" pieces=\"3\"/></DRUMMER>")));
    CHECK (readText (p, d, stateWithDrummer ("<DRUMMER><RECIPE slot=\"0\" style=\"rock\" pieces=\"3\"/>" + styleElement ("rock") + "</DRUMMER>")));
    CHECK (d.recipe (0).style == "rock" && d.recipe (0).pieces == 3 && d.songStyles.size() == 1 && d.keptStyles.empty());

    // `kept` marks the styles that came in a song file.
    CHECK (readText (p, d, stateWithDrummer ("<DRUMMER>" + styleElement ("rock").replace ("<STYLE>", "<STYLE kept=\"1\">") + "</DRUMMER>")));
    CHECK (d.songStyles.size() == 1 && d.keptStyles == std::vector<std::string> { "rock" });

    // A recipe whose style was never copied is completed when the state is written (a factory style), so what is written can always be read.
    DrummerState loose;
    loose.recipe (0).style = "house";
    juce::MemoryBlock block;
    state::write (p, loose, block);
    DrummerState back;
    CHECK (state::read (p, back, block.getData(), static_cast<int> (block.getSize())));
    CHECK (back.recipe (0).style == "house" && back.songStyles.size() == 1);
}

TEST (drummer_state_loading_never_writes_cells)
{
    Pattern a;
    fillAllSlots (a);
    a.setLocked (4, true); // the Generate lock is the pattern's, not the Drummer's
    juce::MemoryBlock block;
    auto d = extremeState();
    drummer::fixture::own (d);
    state::write (a, d, block);

    // Loading the same state again leaves exactly the saved cells (nothing generated from the Drummer settings).
    Pattern b;
    DrummerState loaded;
    CHECK (state::read (b, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (sameCellsEverywhere (a, b));
    CHECK (b.getLocked (4) && ! b.getLocked (0)); // the Drummer locks (row 0 in A) do not become Generate locks

    // An empty grid with a Drummer full of pieces stays empty.
    Pattern empty, c;
    drummer::fixture::own (d);
    state::write (empty, d, block);
    CHECK (state::read (c, loaded, block.getData(), static_cast<int> (block.getSize())));
    CHECK (sameCellsEverywhere (empty, c));
}

TEST (drummer_state_old_projects_load_as_before)
{
    // Written by the overload without a Drummer state: no DRUMMER element, and both readers agree.
    Pattern a;
    fillAllSlots (a);
    a.setSwing (66);
    juce::MemoryBlock block;
    state::write (a, block);
    CHECK (! asText (block).contains ("DRUMMER"));

    Pattern b, c;
    DrummerState d = extremeState();
    CHECK (state::read (b, d, block.getData(), static_cast<int> (block.getSize())));
    CHECK (state::read (c, block.getData(), static_cast<int> (block.getSize())));
    CHECK (d.isDefault() && sameCellsEverywhere (a, b) && sameCellsEverywhere (a, c) && b.getSwing() == 66 && c.getSwing() == 66);

    // A state with a Drummer read by the old overload: the cells load, the Drummer is ignored.
    state::write (a, extremeState(), block);
    Pattern e;
    CHECK (state::read (e, block.getData(), static_cast<int> (block.getSize())));
    CHECK (sameCellsEverywhere (a, e));
}

TEST (drummer_state_of_a_part_song_is_only_its_part)
{
    Pattern a;
    fillAllSlots (a);
    DrummerState d;

    for (int slot = 0; slot < kNumPatterns; ++slot)
        d.recipe (slot).style = slot == 1 ? "rock" : "house";

    juce::MemoryBlock block;
    drummer::fixture::own (d);
    songio::writePartSong (a, d, 1, block); // part 2 as a song of 1 part: its recipe is the only one in the file, the others are not at all
    CHECK (asText (block).contains ("\"style\": \"rock\"") && ! asText (block).contains ("house") && songio::songParts (block.getData(), static_cast<int> (block.getSize())) == 1);

    // A song of 1 part with an invalid recipe (hand-made) is rejected whole: the part keeps its cells.
    const juce::String song = "{ \"schema\": 1, \"type\": \"song\", \"name\": \"T\", \"parts\": [ { \"length\": 32, \"recipe\": { \"style\": \"rock\", \"x\": 9 }, "
                              "\"rows\": [ { \"instrument\": \"kick\", \"steps\": \"11\" } ] } ] }";
    Pattern p;
    DrummerState dp;
    p.setSelectedPattern (2);
    p.set (2, 3, true);
    CHECK (! songio::readSongIntoPart (p, dp, 2, song.toRawUTF8(), static_cast<int> (song.getNumBytesAsUTF8())));
    CHECK (p.getNumStepsAt (2) == 16 && p.getCellAt (2, 2, 3).on && dp.isDefault());

    // Without the bad value it loads: the cells and the recipe.
    const auto fixed = juce::String (testsong::withFactoryStyles (song.replace (", \"x\": 9", "").toStdString()));
    CHECK (songio::readSongIntoPart (p, dp, 2, fixed.toRawUTF8(), static_cast<int> (fixed.getNumBytesAsUTF8())));
    CHECK (p.getNumStepsAt (2) == 32 && p.getCellAt (2, 0, 0).on && p.getCellAt (2, 0, 1).on && ! p.getCellAt (2, 0, 2).on && dp.recipe (2).style == "rock");
}

TEST (drummer_state_keeps_the_current_song_in_the_project)
{
    DrummerState saved;
    saved.song = { "Rock \xc2\xb7 Live Band", true, 18446744073709551000ull };
    saved.song.file = "/anywhere/Live Band.tradosong";
    Pattern a;
    juce::MemoryBlock block;
    state::write (a, saved, block);

    Pattern b;
    DrummerState back;
    CHECK (state::read (b, back, block.getData(), static_cast<int> (block.getSize())));
    CHECK (back.song.name == saved.song.name && back.song.factory && back.song.savedFingerprint == saved.song.savedFingerprint);
    CHECK (back.song.file == saved.song.file);

    state::write (a, DrummerState {}, block); // no song: nothing is written, and loading it forgets the one there was
    CHECK (! asText (block).contains ("song="));
    CHECK (state::read (b, back, block.getData(), static_cast<int> (block.getSize())) && back.song.name.empty());

    const juce::String bad = "<TRADO version=\"1\" song=\"x\" songSaved=\"-1\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>";
    CHECK (! state::read (b, back, bad.toRawUTF8(), static_cast<int> (bad.getNumBytesAsUTF8())));
}
