#include "check.h"
#include "drummer_fixture.h"

#include "DrummerGroove.h"
#include "DrummerNotices.h"
#include "PatternState.h"
#include "SongIo.h"

// The Drummer state through a project save / load as the UI leaves it: style, pad, pieces, manners, Fills, seed,
// Advanced and the locks of every section come back exactly; loading never generates; an unknown style loads and shows its notice;
// a pattern preset does not carry the Drummer state.

using namespace trado;
using namespace trado::drummer;

namespace
{
const style::Style& rock() { return fixture::factory ("rock"); }

bool sameCells (const Pattern& a, const Pattern& b)
{
    for (int slot = 0; slot < kNumPatterns; ++slot)
        for (int v = 0; v < kDefaultRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                if (a.getRawAt (slot, v, s) != b.getRawAt (slot, v, s))
                    return false;

    return true;
}

bool load (const juce::MemoryBlock& block, Pattern& p, DrummerState& d)
{
    return state::read (p, d, block.getData(), static_cast<int> (block.getSize()));
}
} // namespace

TEST (drummerproject_what_the_panel_leaves_round_trips_and_loading_generates_nothing)
{
    Pattern p;
    undo::SectionStacks stacks;
    DrummerState s;
    live::LiveGesture g;

    // What a session in the Drummer view leaves: a style, the pad moved, a piece off, a manner, Fills, the dice, Advanced open,
    // hand edits locked in A and C, the style's groove applied, and writes in A and C.
    live::chooseStyle (s.recipe (0), rock());
    s.recipe (0).complexity = 0.73;
    s.recipe (0).intensity = 0.31;
    s.recipe (0).setPieceOn (style::Piece::crash, false);
    s.recipe (0).setManner (style::Piece::hihat, 0.2);
    s.fills[0] = 0.5;
    s.recipe (0).seed = live::nextSeed (s.recipe (0).seed, 12345u);
    s.advanced = true;
    p.setNumSteps (32);
    CHECK (live::oneShot (g, p, &rock(), s, stacks));
    p.set (1, 3, true); // a hand edit of the snare in A...
    locks::autoLock (s, 0, 1u << 1, true);
    p.setSelectedPattern (2);
    s.recipe (2) = s.recipe (0); // part C has a recipe too
    CHECK (live::oneShot (g, p, &rock(), s, stacks));
    s.recipe (2).complexity = 0.9; // part C's own pad position
    locks::autoLock (s, 2, (1u << 4) | (1u << 0), true);
    stylegroove::apply (p, { 61, 7, 3 });

    juce::MemoryBlock block;
    drummer::fixture::own (s);
    state::write (p, s, block);

    Pattern q;
    DrummerState back;
    CHECK (load (block, q, back));
    CHECK (back == s);                          // every field, bit-exact
    CHECK (back.locks[0] == (1u << 1) && back.locks[2] == ((1u << 4) | 1u) && back.locks[1] == 0 && back.locks[3] == 0);
    CHECK (sameCells (p, q));                   // the cells as saved: nothing regenerated from the loaded settings
    CHECK (stylegroove::current (q) == stylegroove::current (p));

    for (int slot = 0; slot < kNumPatterns; ++slot)
        CHECK (locks::protectedRows (q, slot, back) == locks::protectedRows (p, slot, s));

    // The notices after loading are the ones before saving.
    CHECK (notices::collect (notices::inputFrom (q, 2, back, &rock())).size() == notices::collect (notices::inputFrom (p, 2, s, &rock())).size());
}

TEST (drummerproject_unknown_style_loads_shows_its_notice_and_writes_nothing)
{
    Pattern p;
    p.set (0, 0, true);
    DrummerState s;
    live::chooseStyle (s.recipe (0), rock());
    s.recipe (0).style = "gone_style"; // a style of another library: well formed, not here
    s.setLocked (0, 1, true);
    juce::MemoryBlock block;
    drummer::fixture::own (s);
    state::write (p, s, block);

    Pattern q;
    DrummerState back;
    CHECK (load (block, q, back));
    CHECK (back.recipe (0).style == "gone_style" && back == s);

    // The panel finds no style for the id: the notice says so (and nothing else), and a gesture writes nothing.
    const auto list = notices::collect (notices::inputFrom (q, 0, back, nullptr));
    CHECK (list.size() == 1 && notices::text (list[0]) == "Style not available: gone_style");

    undo::SectionStacks stacks;
    live::LiveGesture g;
    CHECK (! live::oneShot (g, q, nullptr, back, stacks));
    CHECK (g.lastStatus() == live::WriteStatus::noStyle);
    CHECK (sameCells (p, q));
}

TEST (drummerproject_a_part_song_carries_the_drummer_state_of_its_part_only)
{
    Pattern p;
    DrummerState s;
    live::chooseStyle (s.recipe (0), rock());
    s.setLocked (0, 4, true);
    s.fills[0] = 0.5;
    s.recipe (2).style = "house";
    s.advanced = true;
    undo::SectionStacks stacks;
    live::LiveGesture g;
    CHECK (live::oneShot (g, p, &rock(), s, stacks));

    // Save part 1 as a song of 1 part and load it into part 2 ("Replace part 2", D87): the cells, the length, and the recipe, the Drummer lock and
    // the Fills wheel of that part; the other parts and the Advanced fold stay.
    juce::MemoryBlock song;
    drummer::fixture::own (s);
    songio::writePartSong (p, s, 0, song);
    CHECK (juce::String::fromUTF8 (static_cast<const char*> (song.getData()), static_cast<int> (song.getSize())).contains ("\"style\": \"rock\""));
    const auto before = s;
    s.advanced = false;
    CHECK (songio::readSongIntoPart (p, s, 1, song.getData(), static_cast<int> (song.getSize())));
    CHECK (s.recipe (1) == before.recipe (0) && s.isLocked (1, 4) && s.fills[1] == 0.5);
    CHECK (s.recipe (0) == before.recipe (0) && s.recipe (2) == before.recipe (2) && ! s.advanced); // the others and the fold stay

    for (int v = 0; v < kDefaultRows; ++v)
        for (int st = 0; st < 16; ++st)
            CHECK (p.getRawAt (1, v, st) == p.getRawAt (0, v, st));
}
