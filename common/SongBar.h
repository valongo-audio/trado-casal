#pragma once

// The pure model of the song bar that Trado and Casal share. No JUCE: the drawing is in SongBarView.h.
//
// The bar is an ordered list of blocks, one per part, in song order (the order of the parts IS the order of the song). The width of a block
// says how many bars the part has, not when it sounds. Each block has up to three states, independent of each other:
//   - playing  ("suena"):  the part that is sounding now (a triangle and a progress line);
//   - waiting  ("espera"): the part asked for next, still waiting for its bar line (a dashed outline and a "next" tag);
//   - selected ("elegida"): the part being edited (a solid outline).
// Widths are proportional to the bars with a floor (`minWidth`) so a 1-bar part stays readable; when the floor does not fit in the space the
// content is wider than the bar and the view scrolls. Message thread only (it allocates).
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace songbar
{
/** The colour of the strip on top of a block. Each product maps the four kinds to its own palette (Casal: grey, blue, teal, purple; Trado:
    grey, amber, red, purple). */
enum class Kind : std::uint8_t { neutral, verse, chorus, other };

inline constexpr int kKindCount = 4;

/** The kind a part name suggests, from its words (case and trailing numbers do not matter): "Intro", "Outro", "Count-In", "Stop", "Ending" are neutral;
    "Verse" and "Chorus" (also "Hook", "Drop") are themselves; "Bridge", "Build", "Fill", "Break", "Transition" and "Variation" are other (they win
    over the rest, so "Fill from Chorus" and "Break / Stop" are other); anything else is a verse (the main colour of the product). */
inline Kind kindFromName (std::string_view name)
{
    std::string w;
    for (const char c : name)
        w += static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

    auto has = [&w] (std::string_view word) { return w.find (word) != std::string::npos; };

    if (has ("bridge") || has ("fill") || has ("break") || has ("transition") || has ("variation") || has ("build"))
        return Kind::other; // before the rest: "Fill from Chorus" is a fill
    if (has ("intro") || has ("outro") || has ("count") || has ("stop") || has ("ending"))
        return Kind::neutral;
    if (has ("chorus") || has ("hook") || has ("drop"))
        return Kind::chorus;
    return Kind::verse;
}

/** The three states of a block, as bits (a block can be several at once: the chosen part that is also the one playing). */
enum Flag : std::uint8_t { kSelected = 1, kPlaying = 2, kWaiting = 4 };

/** What the bar shows of the song's state: the part being edited, the one sounding, the one waiting for its turn (-1 = none) and how far
    through the sounding part we are (0..1). */
struct Status
{
    int selected = -1, playing = -1, waiting = -1;
    float progress = 0.0f;

    bool operator== (const Status& o) const noexcept
    {
        return selected == o.selected && playing == o.playing && waiting == o.waiting && progress == o.progress;
    }
};

inline std::uint8_t flagsOf (const Status& s, int index) noexcept
{
    return static_cast<std::uint8_t> ((index == s.selected ? kSelected : 0) | (index == s.playing ? kPlaying : 0)
                                      | (index == s.waiting ? kWaiting : 0));
}

/** Position inside a part, 0..1, from the bars gone by (`barsDone`, fractional) and the part's bars. */
inline float progressOf (double barsDone, int bars) noexcept
{
    if (bars < 1)
        bars = 1;
    return static_cast<float> (std::clamp (barsDone / static_cast<double> (bars), 0.0, 1.0));
}

/** "8 bars" / "1 bar". */
inline std::string barsLabel (int bars)
{
    return std::to_string (bars) + (bars == 1 ? " bar" : " bars");
}

/** Where the part added with "+ Part" goes: right behind the chosen one; at the end when none is chosen. */
inline int insertIndex (int selected, int count) noexcept
{
    return selected < 0 || selected >= count ? count : selected + 1;
}

/** Total bars of the song (a part below 1 counts as 1). */
inline int totalBars (const std::vector<int>& bars) noexcept
{
    int sum = 0;
    for (const int b : bars)
        sum += std::max (1, b);
    return sum;
}

// ---------------------------------------------------------------------------------------------------------------------------------------
struct Slot
{
    float x = 0.0f, width = 0.0f;
    float right() const noexcept { return x + width; }
};

struct Layout
{
    std::vector<Slot> slots;
    float contentWidth = 0.0f; // from the first block's left edge to the last one's right edge
    bool overflows = false;    // the floor does not fit: contentWidth > the width given
};

/** Lays the blocks out left to right in `width`, with `gap` between them. Widths are proportional to the bars; a block that would be narrower
    than `minWidth` takes `minWidth` and the others share what is left (repeated until none falls below it). If even that does not fit, every
    block is `minWidth` wide and `overflows` is set. When everything fits, the blocks fill the width exactly, unless all are at the floor. */
inline Layout layoutBlocks (const std::vector<int>& bars, float width, float gap, float minWidth)
{
    Layout out;
    const int n = static_cast<int> (bars.size());
    if (n == 0)
        return out;

    const float room = std::max (0.0f, width - gap * static_cast<float> (n - 1));
    std::vector<char> atFloor (static_cast<std::size_t> (n), 0);
    std::vector<float> w (static_cast<std::size_t> (n), minWidth);

    bool changed = true;
    while (changed)
    {
        changed = false;
        int floored = 0;
        double freeBars = 0.0;
        for (int i = 0; i < n; ++i)
        {
            if (atFloor[static_cast<std::size_t> (i)] != 0)
                ++floored;
            else
                freeBars += std::max (1, bars[static_cast<std::size_t> (i)]);
        }
        if (freeBars <= 0.0)
            break;

        const double share = std::max (0.0f, room - minWidth * static_cast<float> (floored)) / freeBars;
        for (int i = 0; i < n; ++i)
        {
            const auto k = static_cast<std::size_t> (i);
            if (atFloor[k] != 0)
                continue;
            const float want = static_cast<float> (share * std::max (1, bars[k]));
            if (want < minWidth)
            {
                atFloor[k] = 1;
                w[k] = minWidth;
                changed = true;
            }
            else
                w[k] = want;
        }
    }

    float x = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        out.slots.push_back ({ x, w[static_cast<std::size_t> (i)] });
        x += w[static_cast<std::size_t> (i)] + gap;
    }
    out.contentWidth = x - gap;
    out.overflows = out.contentWidth > width + 0.01f;
    return out;
}

/** The block under `x` (in the same coordinates as the layout, before any scroll), or -1. The gaps belong to the block on their left. */
inline int blockAt (const Layout& layout, float x, float gap) noexcept
{
    for (std::size_t i = 0; i < layout.slots.size(); ++i)
        if (x >= layout.slots[i].x && x < layout.slots[i].right() + gap)
            return x < layout.slots[i].right() ? static_cast<int> (i) : -1;
    return -1;
}

/** The scroll offset (0..contentWidth - viewWidth) that keeps block `index` fully inside a view `viewWidth` wide, moving the current offset as
    little as possible. A layout that does not overflow always gives 0. */
inline float scrollToReveal (const Layout& layout, int index, float viewWidth, float scroll) noexcept
{
    const float maxScroll = std::max (0.0f, layout.contentWidth - viewWidth);
    scroll = std::clamp (scroll, 0.0f, maxScroll);
    if (index < 0 || index >= static_cast<int> (layout.slots.size()))
        return scroll;

    const auto& s = layout.slots[static_cast<std::size_t> (index)];
    if (s.x < scroll)
        scroll = s.x;
    else if (s.right() > scroll + viewWidth)
        scroll = s.right() - viewWidth;
    return std::clamp (scroll, 0.0f, maxScroll);
}

// ---------------------------------------------------------------------------------------------------------------------------------------
// Repeats of a part. A part's `bars` in Song mode may be several times its natural length (its pattern, in whole bars):
// the card says "x4" and the Repeat menu offers the multiples that fit. `bars` 0 means "natural" and is what x1 stores.

inline constexpr int kMaxPartBars = 64; // the same bound as the state (Pattern::kMaxPartBars, PatternBank::setPartBars)

/** How many times the pattern plays in `bars`: `bars / naturalBars` when it divides exactly and is 2 or more, else 0 (the card has no label). */
inline int repeatsOf (int bars, int naturalBars) noexcept
{
    if (naturalBars < 1 || bars < 2 * naturalBars || bars % naturalBars != 0)
        return 0;
    return bars / naturalBars;
}

struct RepeatChoice
{
    int times = 1; // x1, x2, x4, x8, x16, x32
    int bars = 1;  // the bars it gives: times * natural
};

/** The multiples the menu offers for a pattern of `naturalBars`: x1 and the powers of two up to x32 that still fit in 64 bars. */
inline std::vector<RepeatChoice> repeatChoices (int naturalBars)
{
    std::vector<RepeatChoice> out;
    const int natural = std::max (1, naturalBars);
    for (const int times : { 1, 2, 4, 8, 16, 32 })
        if (times * natural <= kMaxPartBars)
            out.push_back ({ times, times * natural });
    return out;
}

/** What to store for a choice: x1 is 0 (natural, no field in the state), the others their bars. */
inline int barsToStore (const RepeatChoice& c) noexcept
{
    return c.times == 1 ? 0 : c.bars;
}

/** The bars typed in "Bars...": 1..64, whole number (spaces around are fine); 0 when it is not that. */
inline int parseBars (std::string_view text)
{
    while (! text.empty() && std::isspace (static_cast<unsigned char> (text.front())))
        text.remove_prefix (1);
    while (! text.empty() && std::isspace (static_cast<unsigned char> (text.back())))
        text.remove_suffix (1);
    if (text.empty() || text.size() > 2)
        return 0;
    int n = 0;
    for (const char c : text)
    {
        if (c < '0' || c > '9')
            return 0;
        n = n * 10 + (c - '0');
    }
    return n >= 1 && n <= kMaxPartBars ? n : 0;
}

/** "x4" (with the multiplication sign, UTF-8). */
inline std::string repeatLabel (int times)
{
    return std::string ("\xc3\x97") + std::to_string (times);
}

/** "2-bar loop" / "1-bar loop": the pattern's own length, beside the "x4". */
inline std::string loopLabel (int naturalBars)
{
    return std::to_string (naturalBars) + "-bar loop";
}

/** Below this width a block drops its second and third lines and writes only the number of bars. */
inline constexpr float kNarrowBelow = 88.0f;

inline bool isNarrow (float blockWidth) noexcept
{
    return blockWidth < kNarrowBelow;
}
} // namespace songbar
