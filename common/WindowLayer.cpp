#include "WindowLayer.h"

namespace trado::ui
{


void styleTextButton (juce::TextButton& b, bool primary)
{
    b.setColour (juce::TextButton::buttonColourId, primary ? palette().accent : palette().panelRaised);
    b.setColour (juce::TextButton::buttonOnColourId, palette().accent);
    b.setColour (juce::TextButton::textColourOffId, primary ? juce::Colours::black : palette().text);
    b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
}

void styleSearch (juce::TextEditor& search)
{
    search.setColour (juce::TextEditor::backgroundColourId, palette().panelRaised);
    search.setColour (juce::TextEditor::textColourId, palette().text);
    search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    search.setColour (juce::TextEditor::focusedOutlineColourId, palette().accent);
    search.setFont (juce::FontOptions (14.0f));
}

void styleTable (juce::TableListBox& table)
{
    auto& header = table.getHeader();
    header.setStretchToFitActive (true);
    header.setColour (juce::TableHeaderComponent::backgroundColourId, palette().panel);
    header.setColour (juce::TableHeaderComponent::textColourId, palette().textDim);
    header.setColour (juce::TableHeaderComponent::outlineColourId, palette().background);
    header.setColour (juce::TableHeaderComponent::highlightColourId, palette().panelRaised);

    table.setHeaderHeight (30);
    table.setRowHeight (28);
    table.setMultipleSelectionEnabled (false);
    table.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, palette().textDim.withMultipliedAlpha (0.6f));
    table.setColour (juce::ListBox::backgroundColourId, palette().background.brighter (0.04f));
    table.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
}

void paintTableRow (juce::Graphics& g, int row, int width, int height, bool selected)
{
    if (selected)
    {
        g.setColour (palette().panelRaised.brighter (0.08f));
        g.fillRect (0, 0, width, height);
    }
    else if (row % 2 == 1)
    {
        g.setColour (juce::Colours::white.withAlpha (0.02f));
        g.fillRect (0, 0, width, height);
    }
}

juce::Colour tableTextColour (bool selected) noexcept
{
    return selected ? juce::Colours::white : juce::Colour (0xffd6d6dc);
}

juce::Rectangle<int> paintDetailHead (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& name, const juce::String& line)
{
    g.setColour (palette().text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawFittedText (name, area.removeFromTop (44), juce::Justification::topLeft, 2, 1.0f);
    g.setColour (palette().textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (line, area.removeFromTop (18), juce::Justification::centredLeft, true);
    area.removeFromTop (10);
    return area;
}

void paintSectionTitle (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text)
{
    g.setColour (palette().textDim);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText (text.toUpperCase(), area.withTrimmedTop (6), juce::Justification::centredLeft);
}

void paintFacts (juce::Graphics& g, juce::Rectangle<int> area, const std::vector<std::pair<juce::String, juce::String>>& rows)
{
    for (const auto& row : rows)
    {
        auto line = area.removeFromTop (22);
        g.setColour (palette().textDim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (row.first, line.removeFromLeft (70), juce::Justification::centredLeft);
        g.setColour (palette().text);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (row.second, line, juce::Justification::centredLeft, true);
    }
}

const juce::String& dot()
{
    static const juce::String text = "  " + juce::String::charToString (0x00b7) + "  ";
    return text;
}

// --- TagPane -----------------------------------------------------------------------------------------------------------------------

void TagPane::setItems (std::vector<Item> newItems)
{
    items = std::move (newItems);
    rebuildVisible();
    setSize (getWidth(), getContentHeight());
    repaint();
}

// The groups fold: a title shows how many of its tags are ticked, and a click opens or closes it. A group the user has not touched is closed unless it has a tick, so the column
// stays short however many tags there are.
void TagPane::rebuildVisible()
{
    visible.clear();
    bool show = true;

    for (std::size_t i = 0; i < items.size(); ++i)
    {
        if (items[i].isTitle)
        {
            int ticked = 0;

            for (std::size_t j = i + 1; j < items.size() && ! items[j].isTitle; ++j)
                ticked += items[j].ticked ? 1 : 0;

            const auto found = open.find (items[i].tag);
            show = found != open.end() ? found->second : ticked > 0;
            items[i].count = ticked;
            items[i].ticked = show; // a title carries "open" in `ticked` and its number of ticks in `count`
        }

        if (items[i].isTitle || show)
            visible.push_back (static_cast<int> (i));
    }
}

int TagPane::itemAt (int y) const
{
    const int i = y / kRowHeight;
    return i >= 0 && i < static_cast<int> (visible.size()) ? visible[static_cast<std::size_t> (i)] : -1;
}

void TagPane::paint (juce::Graphics& g)
{
    for (std::size_t row = 0; row < visible.size(); ++row)
    {
        const std::size_t i = static_cast<std::size_t> (visible[row]);
        const auto& it = items[i];
        const juce::Rectangle<int> r (0, static_cast<int> (row) * kRowHeight, getWidth(), kRowHeight);

        if (it.isTitle)
        {
            if (static_cast<int> (i) == hovered)
            {
                g.setColour (palette().panelRaised);
                g.fillRoundedRectangle (r.toFloat().reduced (2.0f, 1.0f), 4.0f);
            }

            g.setColour (it.count > 0 ? palette().accent : palette().textDim);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            const auto arrow = juce::String::charToString (it.ticked ? 0x25BE : 0x25B8);
            g.drawText (arrow + "  " + juce::String::fromUTF8 (it.tag.c_str()).toUpperCase() + (it.count > 0 ? "  (" + juce::String (it.count) + ")" : juce::String()),
                        r.withTrimmedLeft (6), juce::Justification::centredLeft);
            continue;
        }

        const bool off = it.count == 0 && ! it.ticked;

        if (static_cast<int> (i) == hovered && ! off)
        {
            g.setColour (palette().panelRaised);
            g.fillRoundedRectangle (r.toFloat().reduced (2.0f, 1.0f), 4.0f);
        }

        const auto box = juce::Rectangle<float> (static_cast<float> (r.getX() + 10), static_cast<float> (r.getCentreY()) - 5.5f, 11.0f, 11.0f);
        g.setColour (it.ticked ? palette().accent : palette().textDim.withMultipliedAlpha (off ? 0.4f : 1.0f));

        if (it.ticked)
            g.fillRoundedRectangle (box, 2.5f);
        else
            g.drawRoundedRectangle (box.reduced (0.5f), 2.5f, 1.2f);

        g.setColour (it.ticked ? palette().text : off ? palette().textDim.withMultipliedAlpha (0.5f) : juce::Colour (0xffd6d6dc));
        g.setFont (juce::FontOptions (13.5f));
        g.drawText (juce::String::fromUTF8 (it.tag.c_str()), r.withTrimmedLeft (30).withTrimmedRight (40), juce::Justification::centredLeft, true);
        g.setColour (palette().textDim.withMultipliedAlpha (off ? 0.5f : 1.0f));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (juce::String (it.count), r.withTrimmedRight (10), juce::Justification::centredRight);
    }
}

void TagPane::mouseDown (const juce::MouseEvent& e)
{
    const int i = itemAt (e.y);

    if (i < 0)
        return;

    const auto& it = items[static_cast<std::size_t> (i)];

    if (it.isTitle) // fold or unfold the group
    {
        open[it.tag] = ! it.ticked;
        rebuildVisible();
        setSize (getWidth(), getContentHeight());
        repaint();
        return;
    }

    if ((it.count > 0 || it.ticked) && onToggle)
        onToggle (it.tag);
}

void TagPane::mouseMove (const juce::MouseEvent& e)
{
    const int i = itemAt (e.y);

    if (i != hovered)
    {
        hovered = i;
        repaint();
    }
}

void TagPane::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

// --- WindowLayer -----------------------------------------------------------------------------------------------------------------------

WindowLayer::WindowLayer (juce::String windowTitle, bool withSearch) : title (std::move (windowTitle)), searchShown (withSearch)
{
    setWantsKeyboardFocus (true);

    if (searchShown)
    {
        styleSearch (search);
        search.addKeyListener (this);
        addAndMakeVisible (search);
    }
}

WindowLayer::~WindowLayer()
{
    search.removeKeyListener (this);
}

void WindowLayer::setCount (const juce::String& text)
{
    if (count == text)
        return;

    count = text;
    resized(); // the room the count takes decides where the search field ends
    repaint();
}

void WindowLayer::setHint (const juce::String& text)
{
    hint = text;
    repaint (hintArea);
}

void WindowLayer::addTop (juce::TextButton& button, int width, bool primary)
{
    styleTextButton (button, primary);
    addAndMakeVisible (button);
    top.push_back ({ &button, width });
}

void WindowLayer::addChip (juce::TextButton& button, int width)
{
    styleTextButton (button, false);
    button.setClickingTogglesState (true);
    button.setRadioGroupId (1);
    addAndMakeVisible (button);
    chips.push_back ({ &button, width });
}

void WindowLayer::addBottom (juce::TextButton& button, int width)
{
    styleTextButton (button, false);
    addAndMakeVisible (button);
    bottom.push_back ({ &button, width });
}

void WindowLayer::parentSizeChanged()
{
    if (auto* parent = getParentComponent())
        setBounds (parent->getLocalBounds());
}

void WindowLayer::resized()
{
    auto r = getLocalBounds().reduced (16, 12);

    auto row = r.removeFromTop (34);
    const auto font = juce::FontOptions (22.0f, juce::Font::bold);
    titleArea = row.removeFromLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (font), title)) + 24);

    for (std::size_t i = top.size(); i-- > 0;)
    {
        top[i].button->setBounds (row.removeFromRight (top[i].width).reduced (0, 2));
        row.removeFromRight (6);
    }

    // The count ("2 / 9") fits 84 px; a longer line ("part 2 · Verse") takes what it needs.
    countArea = count.isEmpty() ? juce::Rectangle<int>()
                                : row.removeFromRight (juce::jmax (84, juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (11.5f)), count)) + 12));

    if (searchShown)
        search.setBounds (row.reduced (0, 1));

    r.removeFromTop (8);

    if (! chips.empty())
    {
        auto chipRow = r.removeFromTop (28);

        for (const auto& c : chips)
        {
            c.button->setBounds (chipRow.removeFromLeft (c.width).reduced (0, 1));
            chipRow.removeFromLeft (4);
        }

        r.removeFromTop (8);
    }

    if (! bottom.empty())
    {
        auto bottomRow = r.removeFromBottom (30);
        r.removeFromBottom (10);

        for (const auto& b : bottom)
        {
            b.button->setBounds (bottomRow.removeFromLeft (b.width));
            bottomRow.removeFromLeft (6);
        }

        hintArea = bottomRow;
    }
    else
    {
        hintArea = r.removeFromBottom (30);
        r.removeFromBottom (10);
    }

    tagArea = {};
    detailArea = {};

    if (tagWidth > 0)
    {
        tagArea = r.removeFromLeft (tagWidth);
        r.removeFromLeft (14);
    }

    if (hasDetail)
    {
        detailArea = r.removeFromRight (juce::jlimit (240, 340, r.getWidth() / 4));
        r.removeFromRight (14);
    }

    bodyArea = r;
    layoutBody();
}

void WindowLayer::paint (juce::Graphics& g)
{
    g.fillAll (palette().panel);

    g.setColour (palette().text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText (title, titleArea, juce::Justification::centredLeft);

    g.setColour (palette().textDim);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText (count, countArea, juce::Justification::centredRight);
    g.drawText (hint, hintArea, juce::Justification::centredRight);

    paintBody (g);
}

bool WindowLayer::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (onClose)
            onClose();
    }
    else
        layerKey (key);

    return true; // nothing under the layer (Cmd+Z, Cmd+arrows, the editor's shortcuts) acts while it is open
}

bool WindowLayer::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (onClose)
            onClose();

        return true;
    }

    return layerKey (key);
}

} // namespace trado::ui
