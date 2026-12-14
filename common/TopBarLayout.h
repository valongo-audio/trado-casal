#pragma once

// Where the controls that Trado and Casal both have go in the top bar (Trado D125, Casal's order): the File menu at the left, the loaded song with
// its < > arrows, and at the right end the gear, Sync, the .mid grip and Undo / Redo. Only the horizontal sizes and gaps are shared: each editor
// has its own bar height (the vertical insets) and puts its own controls between these. Each function takes its room from `bar`.

#include <juce_gui_basics/juce_gui_basics.h>

namespace topbar::layout
{
inline constexpr int kIconWidth = 34;         // the File menu and the gear
inline constexpr int kMidiWidth = 138;        // the split [ Part | Song | v ] MIDI handle
inline constexpr int kMidiCompactWidth = 74;  // collapsed [ .mid | v ] handle when the top bar is tight
inline constexpr int kHistoryWidth = 30, kHistoryGap = 4;
inline constexpr int kArrowWidth = 28, kArrowGap = 3;
inline constexpr int kGearGap = 8;       // between the gear and Sync

/** The right end: the gear last and Sync before it. */
inline void takeGearAndSync (juce::Rectangle<int>& bar, juce::Component& gear, int gearInset, juce::Component& sync, int syncWidth, int syncInset)
{
    gear.setBounds (bar.removeFromRight (kIconWidth).reduced (0, gearInset));
    bar.removeFromRight (kGearGap);
    sync.setBounds (bar.removeFromRight (syncWidth).reduced (0, syncInset));
}

/** Undo and Redo, side by side, from the right of `bar`. */
inline void takeHistory (juce::Rectangle<int>& bar, juce::Component& undo, juce::Component& redo, int inset)
{
    redo.setBounds (bar.removeFromRight (kHistoryWidth).reduced (0, inset));
    bar.removeFromRight (kHistoryGap);
    undo.setBounds (bar.removeFromRight (kHistoryWidth).reduced (0, inset));
}

/** The width of the song group for a song button of `songWidth`. */
inline constexpr int songGroupWidth (int songWidth) { return 2 * (kArrowWidth + kArrowGap) + songWidth; }

/** The song group, from the left of `bar`: previous, the song button, next. */
inline void takeSongGroup (juce::Rectangle<int>& bar, juce::Component& previous, juce::Component& song, juce::Component& next, int songWidth,
                           int arrowInset, int songInset)
{
    previous.setBounds (bar.removeFromLeft (kArrowWidth).reduced (0, arrowInset));
    bar.removeFromLeft (kArrowGap);
    song.setBounds (bar.removeFromLeft (songWidth).reduced (0, songInset));
    bar.removeFromLeft (kArrowGap);
    next.setBounds (bar.removeFromLeft (kArrowWidth).reduced (0, arrowInset));
}
} // namespace topbar::layout
