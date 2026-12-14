#pragma once

// The shared "Repeat >" item shows the repeat count ("x4"). Its submenu shows the header
// "PATTERN: 2 BARS", x1 (natural), x2, x4, x8, x16, x32 while they fit in 64 bars (each with the bars it gives on its right), a tick on the
// current one and "Bars..." (type 1..64). The owner applies the change: `apply (bars)` with the part's new `bars` (0 = natural), `typeBars()`
// to ask for a number. The maths is in SongBar.h. Message thread only.
#include "SongBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace trado::ui::partrepeat
{
inline juce::String text (const std::string& utf8) { return juce::String::fromUTF8 (utf8.c_str()); }

/** What the item shows on its right: "x4" when it divides, "x1" for the natural length, else the bars ("6 bars"). */
inline juce::String summary (int bars, int naturalBars)
{
    const int effective = bars > 0 ? bars : naturalBars;
    if (const int times = songbar::repeatsOf (effective, naturalBars); times >= 2)
        return text (songbar::repeatLabel (times));
    return effective == naturalBars ? text (songbar::repeatLabel (1)) : juce::String (songbar::barsLabel (effective));
}

/** The "Repeat" item for a part whose `bars` is `bars` (0 = natural) and whose pattern lasts `naturalBars`. When `lead` is not empty the item is
    dimmed and says it instead of the repeats (Casal following Trado: its `bars` do not lead, C111). */
inline juce::PopupMenu::Item makeItem (int bars, int naturalBars, const juce::String& lead, std::function<void (int)> apply, std::function<void()> typeBars)
{
    juce::PopupMenu::Item item ("Repeat");
    if (lead.isNotEmpty())
    {
        item.isEnabled = false;
        item.shortcutKeyDescription = lead;
        return item;
    }

    const int natural = juce::jmax (1, naturalBars);
    const int effective = bars > 0 ? bars : natural;
    item.shortcutKeyDescription = summary (bars, natural);

    juce::PopupMenu sub;
    sub.addSectionHeader ("PATTERN: " + juce::String (songbar::barsLabel (natural)).toUpperCase());
    for (const auto& choice : songbar::repeatChoices (natural))
    {
        juce::PopupMenu::Item entry (text (songbar::repeatLabel (choice.times)) + (choice.times == 1 ? "  (natural)" : ""));
        entry.shortcutKeyDescription = juce::String (songbar::barsLabel (choice.bars));
        entry.isTicked = effective == choice.bars;
        entry.action = [apply, store = songbar::barsToStore (choice)] { if (apply) apply (store); };
        sub.addItem (std::move (entry));
    }
    sub.addSeparator();
    juce::PopupMenu::Item typed ("Bars...");
    typed.shortcutKeyDescription = "1 to " + juce::String (songbar::kMaxPartBars);
    typed.action = [typeBars] { if (typeBars) typeBars(); };
    sub.addItem (std::move (typed));

    item.subMenu.reset (new juce::PopupMenu (sub));
    return item;
}
} // namespace trado::ui::partrepeat
