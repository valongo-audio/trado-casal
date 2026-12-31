#pragma once

// The windows the top bar opens: Groove, the settings behind the gear and the presets. Each is a layer over the editor in the
// frame of the style window (WindowLayer.h).

#include "PluginProcessor.h"
#include "GrooveUndo.h"
#include "GrooveSlider.h"
#include "PresetList.h"
#include "ExploreFilters.h"
#include "Theme.h"
#include "WindowLayer.h"

#include <array>
#include <functional>
#include <vector>

/** The Groove window, opened by the Groove button: the groove of the SELECTED part  in a layer over the editor.
    The seven sliders in three groups (layout C of E22.5): Timing (swing, humanize timing), Velocity (humanize velocity, beat emphasis, accent
    velocity) and Notes (note length F18, flam time F19); on the right the control touched last (what it does, its range, where else it lives).
    The title row names the part and has "Apply to all parts" and Close; when the selection changes while it is open (a control note, say) it follows it.
    The sliders write straight into that part's atomics (the audio thread reads them once per block); explicit UI writes form one undo step per gesture. "Apply to all parts" records one step in each changed destination. Double-click resets a slider. */
class GroovePanel : public trado::ui::WindowLayer,
                    private juce::Timer
{
public:
    explicit GroovePanel (trado::Pattern&, TradoProcessor* = nullptr);
    ~GroovePanel() override { onEdited = {}; endEdit(); stopTimer(); }

    /** Moves the sliders to the pattern's current values without writing anything back. */
    void sync();
    std::function<void()> onEdited;
    bool isEditing() const noexcept { return edit.isOpen(); }
#if TRADO_UI_SNAPSHOT
    juce::Slider& sliderForSnapshot (int row) { return rows[static_cast<std::size_t> (row)].slider; }
    juce::Button& applyAllForSnapshot() { return applyAllButton; }
#endif
    void cancelEdit() { edit.cancel(); }
    void finishEdit() { endEdit(); }

    /** True when any groove value differs from its default (what the Groove button lights up for). */
    static bool isActive (const trado::Pattern&);

protected:
    void layoutBody() override;
    void paintBody (juce::Graphics&) override;

private:
    struct Row
    {
        const char* heading; // the group title drawn above this row, or nullptr
        const char* name;
        const char* tip;
        const char* perTrack; // where a track can have its own value, or nullptr
        trado::ui::GrooveSlider slider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
        juce::String rangeText, defaultText;
    };

    static constexpr int kRowHeight = 40, kHeadingHeight = 32, kLabelWidth = 170;

    void timerCallback() override;
    void beginEdit();
    void endEdit (bool joinPrevious = false);
    void setValue (trado::undo::GrooveField, int);
    trado::undo::GrooveGesture edit;
    void touch (int row); // the detail column speaks about this control
    juce::String partText() const;

    trado::Pattern& pattern;
    TradoProcessor* processor = nullptr;
    int slot = 0; // the part the window shows and edits: the selected one
    int touched = 0;
    std::array<Row, 7> rows;
    juce::TextButton closeButton { "Close" }, applyAllButton { "Apply to all parts" };
};

/** The settings window behind the gear button: the MIDI OUTPUT channel and the note map, and the MIDI INPUT settings
    (enabled, channel, base note of the control block), in a layer over the editor; every control writes straight into the pattern's atomics.
    Like the groove values these settings are not part of undo (they are not step edits). While the build does not declare MIDI input
    (JucePlugin_WantsMidiInput == 0) the input section says so and its controls are disabled; once it does, the detail column shows how many events
    the host has delivered, which is the quick check that Studio Pro really feeds MIDI to a FX. */
/** Two options side by side, the chosen one lit (like the Basic | Advanced switch of the panels): the Loop | Song and the Off | On of the
    settings window. A click on either half chooses it; `onChoose` gets 0 for the left and 1 for the right. */
class TwoWaySwitch : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onChoose;

    TwoWaySwitch (juce::String left, juce::String right) : labels { std::move (left), std::move (right) } {}

    void setChosen (int index);
    int getChosen() const noexcept { return chosen; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> half (int index) const;

    juce::String labels[2];
    int chosen = 0;
};

class GearPanel : public trado::ui::WindowLayer,
                  private juce::Timer
{
public:
    /** `noteMapMenu` builds the menu of the "Note map" button (the editor owns the factory maps and the user files); `noteMapName` names the
        map the tracks follow now, which the button shows (D69). */
    GearPanel (TradoProcessor&, std::function<juce::PopupMenu()> noteMapMenu, std::function<juce::String()> noteMapName);
    ~GearPanel() override { stopTimer(); }

    /** Moves the controls to the pattern's current values without writing anything back. */
    void sync();

#if TRADO_UI_SNAPSHOT
    /** Shows the help of a song switch in the detail column, as the pointer over it does (1 Loop | Song, 2 Send to Casal; 0 MIDI in): snapshots. */
    void showHelpForSnapshot (int what) { pointAt (what); }
#endif

    /** The zoom the user chose (100, 125 or 150): the editor applies it. */
    std::function<void (int percent)> onZoom;

protected:
    void layoutBody() override;
    void paintBody (juce::Graphics&) override;

private:
    static constexpr int kRowHeight = 40, kHeadingHeight = 32, kLabelWidth = 170;

    void timerCallback() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void pointAt (int what); // which help the detail column shows: 0 MIDI in, 1 Loop | Song, 2 Send to Casal

    TradoProcessor& processor;
    std::function<juce::PopupMenu()> buildNoteMapMenu;
    std::function<juce::String()> currentNoteMap;
    juce::TextButton closeButton { "Close" };
    juce::ComboBox outChannel, inChannel, inBase, zoomBox;
    juce::TextButton noteMapButton;
    juce::ToggleButton inEnabled;
    TwoWaySwitch songMode { "Loop", "Song" };   // writes the project's Song mode
    TwoWaySwitch sendToCasal { "Off", "On" };   // whether the part changes go to the Casal instances
    int helpOf = 0;
    unsigned lastEvents = 0;
    int lastTranspose = 0;
};

/** The presets window, opened by the Presets button: a layer over the editor in the frame of the style
    window. One searchable list with every song, the factory ones and the .tradosong files of the library folder: on the left the tags (how many
    parts, factory or yours, each with the number it would leave), the table (name, parts, source; a click on a header sorts) and on the right the
    song the table points at (its description, its parts one by one, and what loading it does). A double-click or Apply loads a song (a song of
    several parts replaces every part after asking when there are steps; a song of 1 part asks whether it replaces the selected part or becomes the
    whole song) and closes the window. Under the table: Save song, Save part as song and Delete (disabled on a factory song), "Load file..." and
    "Save file..." (any .tradosong anywhere, with the system's file chooser). Saving asks only for a name: each part is stored with the configuration
    it has (D94). It lists what is on disk when it opens and after each change. */
class PresetPicker : public trado::ui::WindowLayer,
                     private juce::TableListBoxModel
{
public:
    using Entry = trado::presetlist::Entry;

    PresetPicker (std::function<std::vector<Entry>()> listPresets);

    std::function<void (const Entry&)> onLoad, onDelete;
    std::function<void()> onSaveSong, onSavePartAsSong, onLoadFile, onSaveFile;
    std::function<void (const Entry&)> onToggleFavorite;           // the star of a row (bug 22)
    std::function<juce::PopupMenu (const Entry&)> buildRowMenu;   // right-click on a row: favourite and lists (bug 22)
    std::function<void (const trado::presetlist::View&)> onViewChanged; // the search, tags or order changed (bug 21): the editor remembers and saves it

    /** The view the window shows now, and putting one back (bug 21): the search, the ticked tags and the sort. */
    trado::presetlist::View getView() const { return { filter, sortKey, ascending }; }
    void setView (const trado::presetlist::View& view);
    /** The song the table points at when the window opens (call before setView): the loaded one. */
    void select (const juce::String& name, bool factory) { selectedName = name; selectedFactory = factory; scrollToSelected = true; }

    /** Reads the presets again (after a save or a delete); the selected song stays selected if it is still there. */
    void refresh();

    /** The tag a row used to carry: "N parts", "factory · N", or "not loadable". */
    static juce::String tagOf (const Entry& e) { return trado::presetlist::tagOf (e); }

#if TRADO_UI_SNAPSHOT
    /** Points the table at a shown row as a click would (the snapshot tool). */
    void selectRowForSnapshot (int row) { table.selectRow (row); }
    int getNumShownForSnapshot() const noexcept { return static_cast<int> (rows.size()); }
#endif

protected:
    void layoutBody() override;
    void paintBody (juce::Graphics&) override;
    bool layerKey (const juce::KeyPress&) override;

private:
    enum Column { colName = 1, colGenre, colUse, colBpm, colEnergy, colParts, colSource, colFavorite };

    int getNumRows() override { return static_cast<int> (rows.size()); }
    void paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected) override { trado::ui::paintTableRow (g, row, width, height, selected); }
    void paintCell (juce::Graphics&, int row, int columnId, int width, int height, bool selected) override;
    void sortOrderChanged (int newSortColumnId, bool isForwards) override;
    void cellClicked (int row, int columnId, const juce::MouseEvent&) override; // the star toggles the favourite; the right button opens the row menu (bug 22)
    void selectedRowsChanged (int) override;
    void cellDoubleClicked (int row, int, const juce::MouseEvent&) override { apply (row); }
    void returnKeyPressed (int row) override { apply (row); }
    void deleteKeyPressed (int row) override { deleteRow (row); }

    void rebuildRows();
    void rebuildTags();
    void notifyView();
    void apply (int row);
    void deleteRow (int row);
    void moveSelection (int step);
    void updateButtons();
    const Entry* selectedEntry() const noexcept;

    std::function<std::vector<Entry>()> list;
    trado::presetlist::Filter filter;
    trado::presetlist::View lastNotified;
    trado::presetlist::SortKey sortKey = trado::presetlist::SortKey::name;
    bool ascending = true;
    juce::String selectedName; // the song the detail shows, kept across a refresh
    bool selectedFactory = false;
    bool scrollToSelected = false; // once, when the table has a size
    bool selecting = false; // the table is being pointed at a song by the code, not by the user

    /** The filter groups the window offers, in the order of the panel: Genre, Use, Energy (cards), Tempo (beside the filter search), Lists (a card, only when
        the user made lists). Feel, Parts and Source are not filters of this window (the search box still finds a feel word). */
    static constexpr std::array<trado::presetlist::Group, 5> kShownGroups { trado::presetlist::Group::genre, trado::presetlist::Group::use, trado::presetlist::Group::energy,
                                                                          trado::presetlist::Group::tempo, trado::presetlist::Group::lists };
    trado::ui::ExploreFilters explore { trado::theme::accent, trado::theme::panelRaised, trado::theme::text, trado::theme::textDim };
    juce::TextButton favoritesChip { "Favorites" };
    juce::TableListBox table { {}, this };
    juce::TextButton clearButton { "Clear all" }, closeButton { "Close" }, applyButton { "Apply" };
    juce::TextButton saveSongButton { "Save" }, savePartButton { "Save part as song" }, deleteButton { "Delete" };
    juce::TextButton loadFileButton { "Open..." }, saveFileButton { "Save as..." };
    std::vector<Entry> all, rows;
};
