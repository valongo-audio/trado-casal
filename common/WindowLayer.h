#pragma once

// The frame the plugin's windows share: a layer over the whole editor, like the style browser, that follows the editor's size.
// From the top: the title row (22 px bold title, an optional search field, a count, the buttons at the right, the last one the primary one),
// an optional row of chips, the body (an optional tag column on the left, a detail column on the right, the rest for the window's own table
// or controls) and a bottom row of buttons with a help line at its right. A window derives from this, owns its widgets and says where they
// go: addTop / addChip / addBottom. Esc closes it (`onClose`); nothing under the layer sees a key while it is open. Message thread only.
//
// Also the few drawing helpers the windows and the style browser share: the look of a text button, a table and the detail column.

#include "WindowPalette.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace trado::ui
{

/** A text button in the plugin's colours: raised grey, or the accent colour for the primary one. */
void styleTextButton (juce::TextButton&, bool primary);

/** The search field of a window. */
void styleSearch (juce::TextEditor&);

/** The table of the windows: header of 26 px, rows of 24 px, dark body, one selected row and no multiple selection. */
void styleTable (juce::TableListBox&);

/** The body of a table row: the selected one raised, the odd ones striped. */
void paintTableRow (juce::Graphics&, int row, int width, int height, bool selected);

/** The colour of the text of a table cell: white on the selected row, light grey on the others. */
juce::Colour tableTextColour (bool selected) noexcept;

/** The head of a detail column: the name (17 px bold, up to two lines) and a line of data under it. Returns the room left under them. */
juce::Rectangle<int> paintDetailHead (juce::Graphics&, juce::Rectangle<int> area, const juce::String& name, const juce::String& line);

/** A small title in capitals inside a detail column or a body ("PARTS"). */
void paintSectionTitle (juce::Graphics&, juce::Rectangle<int> area, const juce::String& text);

/** Lines of "label  value" (the label dimmed on 70 px, the value after it), 22 px each, from the top of `area`. */
void paintFacts (juce::Graphics&, juce::Rectangle<int> area, const std::vector<std::pair<juce::String, juce::String>>& rows);

/** The separator the windows put between the parts of a line of data ("a  ·  b"). */
const juce::String& dot();

/** The tag column: group titles and one line per tag (a tick, the name, the count). Draws what `items` says; a click calls onToggle. */
class TagPane : public juce::Component
{
public:
    struct Item
    {
        bool isTitle = false;
        std::string tag; // the tag, or the group's name for a title
        int count = 0;
        bool ticked = false;
    };

    static constexpr int kRowHeight = 26;

    std::function<void (const std::string& tag)> onToggle;

    void setItems (std::vector<Item> newItems);
    /** The height of what is shown: the titles, and the tags of the groups that are open. */
    int getContentHeight() const noexcept { return static_cast<int> (visible.size()) * kRowHeight; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    int itemAt (int y) const;
    void rebuildVisible();

    std::vector<Item> items;
    std::vector<int> visible;       // indices into `items` of the rows that are drawn
    std::map<std::string, bool> open; // a group the user opened or closed; a group never touched is open only while it has a ticked tag
    int hovered = -1;
};

class WindowLayer : public juce::Component,
                    private juce::KeyListener
{
public:
    explicit WindowLayer (juce::String title, bool withSearch = true);
    ~WindowLayer() override;

    /** The window wants to go (Esc or its Close button): the editor takes it down. */
    std::function<void()> onClose;

    void setCount (const juce::String& text);
    void setHint (const juce::String& text);

    void resized() override;
    void paint (juce::Graphics&) override;
    void parentSizeChanged() override;
    bool keyPressed (const juce::KeyPress&) override;

protected:
    /** The buttons are the window's; the frame only places them. A top button: added left to right, the last one at the right edge. */
    void addTop (juce::TextButton&, int width, bool primary = false);
    /** A chip of the row under the title: radio buttons that light up in the accent colour. */
    void addChip (juce::TextButton&, int width);
    /** A button of the bottom row, left to right. */
    void addBottom (juce::TextButton&, int width);

    /** The window places its own widgets inside `bodyArea` (the frame has set its areas), and draws the body, the tag and the detail columns. */
    virtual void layoutBody() {}
    virtual void paintBody (juce::Graphics&) {}

    /** A key that reached the window or its search field. True = handled. Esc is the frame's. */
    virtual bool layerKey (const juce::KeyPress&) { return false; }

    juce::TextEditor search;
    int tagWidth = 0;       // 0 = no tag column
    bool hasDetail = false; // a detail column of 240..340 px on the right
    juce::Rectangle<int> tagArea, bodyArea, detailArea;

private:
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;

    struct Placed
    {
        juce::TextButton* button;
        int width;
    };

    juce::String title, count, hint;
    bool searchShown;
    std::vector<Placed> top, chips, bottom;
    juce::Rectangle<int> titleArea, countArea, hintArea;
};

} // namespace trado::ui
