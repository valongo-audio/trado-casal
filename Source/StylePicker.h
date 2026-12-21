#pragma once

// The Drummer's style browser (E10.6 step 4, D80) and the button that opens it. Message thread only.
//
// The browser is a layer over the whole editor (it follows its size). From the left: the tags in groups (genre, tempo, feel, flavor), each with
// the number of styles it would leave; the table of styles (name, genre, tempo, feel, swing, pieces; a click on a header sorts); and the
// whole description of the style the table points at. A click, or the arrow keys, choose the style AT ONCE: the part is rewritten as
// the style is looked at, so it can be heard while the sequencer plays. "Done" keeps the last one (the whole visit is one undo step);
// "Cancel" or Esc give back what there was. Reload reads the user folder again; Open folder... reveals it (and creates it).
// The filter is the processor's (it outlives the window, D63). Same pattern as PresetPicker and PartPicker: it reads the library it
// is given and calls back.

#include "Library.h"
#include "Drummer.h"
#include "ExploreFilters.h"
#include "PanelWidgets.h"
#include "StyleFilter.h"
#include "Theme.h"
#include "WindowLayer.h"

#include <functional>
#include <string>
#include <vector>

namespace trado::drummerui
{

// The style button and its < > are shared with Casal's Generate panel (common/PanelWidgets.h, C64): the whole name on up to two lines and a
// magnifier, and a triangle each on the raised colour. The line of data under the button is painted by the panel.
using trado::ui::StyleButton;
using trado::ui::StepArrowButton;

/** One line about a style: where it comes from, how many pieces it switches on and its feel ("Factory · 5 pieces · straight"). */
juce::String styleSummary (const style::LibraryEntry&);

using trado::ui::TagPane; // the tag column moved to WindowLayer.h: the Presets window uses it too

class StylePicker : public juce::Component,
                    public juce::TooltipClient,
                    private juce::TableListBoxModel,
                    private juce::KeyListener
{
public:
    /** `library` and `filter` must outlive the picker (the Drummer panel's library, the processor's filter); `currentId` is the style
        in use ("" = none); `part` its number. */
    StylePicker (const style::Library& library, style::StyleFilter& filter, const std::string& currentId, int part);
    ~StylePicker() override;

    /** The style was chosen (a click, an arrow key, Return in the search): write it into the part now. */
    std::function<void (const std::string& id)> onChoose;
    std::function<void()> onDone, onCancel;
    std::function<void()> onReload, onOpenFolder;
    std::function<void (const std::string&)> onSaveToYours; // copy the shown song style to the user's folder
    std::function<void()> onFilterChange; // source, search, tags or order changed (the panel's previous / next walk the same list)

    /** Reads the library again (after Reload) and keeps the shown style if it is still there. */
    void refresh();

    /** The style the detail column shows (used by the snapshot tool); "" = none. */
    std::string getShownId() const;
    /** Chooses `id` as a click on its row would (it is written at once). */
    void showStyle (const std::string& id);
    /** Ticks or unticks a tag: the list keeps the styles that have one of the ticked tags of each group with a ticked tag. */
    void toggleTag (const std::string& tag);

    void resized() override;
    void paint (juce::Graphics&) override;
    void parentSizeChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::String getTooltip() override;

private:
    enum Column { colName = 1, colGenre, colTempo, colFeel, colSwing, colPieces };

    int getNumRows() override { return static_cast<int> (rows.size()); }
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int columnId, int width, int height, bool selected) override;
    void sortOrderChanged (int newSortColumnId, bool isForwards) override;
    void selectedRowsChanged (int lastRow) override;
    void returnKeyPressed (int lastRow) override;
    void cellDoubleClicked (int row, int columnId, const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override; // the search box: up / down walk the table, Return chooses the first

    void rebuildRows();
    void rebuildTags();
    void filterChanged(); // rebuilds the list and tells the panel
    void syncSourceButtons();      // the chips follow filter.sources; the Song chip shows only when the library has a song style
    void updateDetailButtons();    // Save to Yours: only for a style of the song
    void clearAll();
    void choose (const std::string& id);
    void moveSelection (int step);
    const style::LibraryEntry* shownEntry() const;

    const style::Library& library;
    std::string current;
    std::string shown; // id of the style the detail column shows
    int partNumber = 1;
    style::StyleFilter& filter;
    bool hasSidebar = false;
    bool selecting = false; // the table is being pointed at a style by the code, not by the user

    juce::TextEditor search;
    juce::TextButton allButton, factoryButton, yoursButton, songButton, saveToYoursButton { "Save to Yours" }, clearButton { "Clear all" }, cancelButton { "Cancel" }, doneButton { "Done" };
    TagPane tagPane;
    juce::Viewport tagView;
    juce::TableListBox table { {}, this };
    juce::TextButton reloadButton { "Reload" }, folderButton { "Open folder..." };
    std::vector<std::size_t> rows; // indices into library.styles, in the order shown
    juce::Rectangle<int> titleArea, countArea, detailArea, discardedArea, writesArea;
    trado::ui::ExploreFilters explore { theme::accent, theme::panelRaised, theme::text, theme::textDim };
    std::string previewSource;
    bool previewReady = false;
    drummer::DrumPlan previewPlan;
};

} // namespace trado::drummerui
