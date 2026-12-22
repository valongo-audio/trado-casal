#pragma once

// The browser window of Casal: a layer over the editor in the frame the plugins share (common/WindowLayer.h), where the user looks for
// a progression, a figure, a style or a song by text, origin, tags and the key of the song, instead of walking nested menus. The logic is
// common/BrowserFilter.h; this is the window: the tag column on the left, the table, and a detail column on the right. A double click or
// Return (or "Apply") chooses the shown entry and closes the window; Esc closes it and changes nothing. Message thread only.
#include "BrowserFilter.h"
#include "WindowLayer.h"
#include "ExploreFilters.h"

#include <functional>
#include <vector>

namespace casal::ui
{
class Browser : public trado::ui::WindowLayer,
                private juce::TableListBoxModel
{
public:
    struct Options
    {
        juce::String title;                // "Progressions"
        juce::String noun;                 // "progression": the search box says "Search 49 progressions..."
        juce::String infoColumn = "Tags";  // the third column
        bool offerFitsKey = false;         // a "Fits the key" chip (progressions)
        bool offerForPart = false;         // a "For this part" chip (progressions, when the part has alternatives)
        juce::String keyText;              // "C Natural minor": what "Fits the key" checks against
        juce::String extraText;            // a button of the bottom row ("Load file..."), empty = none
        std::function<void()> onExtra;
        // As Trado's Presets window: the first group of tags and its column take the name the list gives them ("Genre"), more
        // table columns (BPM, Energy...) show the `cells` of each entry, and more groups of tags (Use, Tempo...) come in `facetOrder`.
        juce::String groupTitle = "Category";
        struct Column { juce::String title; int width = 60; };
        std::vector<Column> columns {};
        std::vector<browser::Facet> facetOrder {};
        // As Trado's style window: choosing in the table (a click or up / down) is applied at once through `onPreview`; Done keeps it
        // (`onUse`), Cancel and Esc call `onClose` and the owner puts everything back.
        bool live = false;
        bool explore = false;
        // The open filter panel of Songs, as Trado's Presets window: the groups in the order of the panel (the category takes the name of `groupTitle`,
        // the other names are facets), the ones the closed bar shows and the one beside the filter search. Empty `exploreOrder` = the style window's own (Type, Genre, Character).
        std::vector<juce::String> exploreOrder {};
        std::vector<int> exploreCompact {};
        int exploreInline = -1;
        bool originChips = true;
    juce::String searchBy; // non-empty: the placeholder says "... by <searchBy>" instead of the generic wording           // the All / Factory / Yours / Song chips; the Favorites chip is always there
    };

    /** The head of the detail column: the name and a line under it; `paintDetail` draws the rest in the room that is left. */
    struct Detail
    {
        juce::String line;
        std::function<void (juce::Graphics&, juce::Rectangle<int>)> paint;
    };

    Browser (Options, std::vector<browser::Entry> entries, std::function<Detail (int index)> detailOf, const browser::Filter& start, int current);

    /** The entry (an index into the list given) the user chose. */
    std::function<void (int index)> onUse;
    /** Live mode: the entry the table points at changed (a click or up / down); not called while the list is rebuilt. */
    std::function<void (int index)> onPreview;
    /** The row the table points at changed (a click or up / down) and stayed so for `kPointDelayMs`: the owner builds its preview of that entry;
        the window repaints after the call. Not called while the list is rebuilt. */
    std::function<void (int index)> onPoint;
    static constexpr int kPointDelayMs = 80;
    /** The user starred or unstarred an entry (an index into the list given): the owner keeps the favourites. */
    std::function<void (int index, bool on)> onFavorite;
    /** The filter changed: the editor keeps it for the next time and for the ◀ ▶ of its progression walk. */
    std::function<void (const browser::Filter&)> onFilterChange;

    /** The index of the entry the table points at, -1 = none. */
    int shownIndex() const;

protected:
    void layoutBody() override;
    void paintBody (juce::Graphics&) override;
    bool layerKey (const juce::KeyPress&) override;

private:
    enum Column { colName = 1, colGroup, colInfo, colExtra = 10 }; // colExtra + i: the i-th of Options::columns

    int getNumRows() override { return (int) rows.size(); }
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int columnId, int width, int height, bool selected) override;
    void sortOrderChanged (int newSortColumnId, bool isForwards) override;
    void cellDoubleClicked (int row, int columnId, const juce::MouseEvent&) override;
    void cellClicked (int row, int columnId, const juce::MouseEvent&) override;
    void selectedRowsChanged (int row) override;

    void rebuild();
    void use (int row);
    void syncChips();

    Options options;
    std::vector<browser::Entry> entries;
    std::function<Detail (int)> detailOf;
    browser::Filter filter;
    std::vector<std::size_t> rows;                  // indices into `entries`, in the order shown
    struct TagLine { bool group; std::string facet, tag; };
    std::vector<TagLine> tagIndex;                  // what each tag line of the column stands for
    int current = -1;
    int applied = -1;                               // live mode: the entry the owner was last told about (a click on the row that merely stands selected applies it)
    bool building = false, scrolledToCurrent = false;
    struct Debounce : juce::Timer
    {
        std::function<void()> fire;
        void timerCallback() override { stopTimer(); if (fire) fire(); }
    } debounce;
    int pointed = -1;                               // the entry waiting for its 80 ms

    juce::TextButton closeButton { "Close" }, useButton { "Apply" };
    juce::TextButton allChip { "All" }, factoryChip { "Factory" }, yoursChip { "Yours" }, songChip { "Song" }, favChip { "Favorites" }, fitsChip { "Fits the key" }, partChip { "For this part" };
    juce::TextButton clearButton { "Clear all" }, extraButton;
    trado::ui::TagPane tagPane;
    juce::Viewport tagView;
    juce::TableListBox table { {}, this };
    std::unique_ptr<trado::ui::ExploreFilters> explore;
};
} // namespace casal::ui
