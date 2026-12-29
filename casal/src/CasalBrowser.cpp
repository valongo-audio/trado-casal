#include "CasalBrowser.h"

#include <algorithm>

namespace casal::ui
{
namespace
{
juce::String joined (const std::vector<std::string>& v)
{
    juce::StringArray a;
    for (const auto& s : v)
        a.add (juce::String::fromUTF8 (s.c_str()));
    return a.joinIntoString (", ");
}
} // namespace

Browser::Browser (Options o, std::vector<browser::Entry> e, std::function<Detail (int)> d, const browser::Filter& start, int currentIndex)
    : trado::ui::WindowLayer (o.title), options (std::move (o)), entries (std::move (e)), detailOf (std::move (d)), filter (start), current (currentIndex)
{
    namespace pal = trado::ui;
    debounce.fire = [this]
    {
        if (onPoint && pointed >= 0 && pointed < (int) entries.size())
            onPoint (pointed);
        repaint();
    };
    tagWidth = options.explore && ! options.exploreOrder.empty() ? 0 : 210;
    hasDetail = true;

    search.setText (juce::String::fromUTF8 (filter.search.c_str()), juce::dontSendNotification);
    const bool hasText = std::any_of (entries.begin(), entries.end(), [] (const browser::Entry& e) { return ! e.text.empty(); });
    search.setTextToShowWhenEmpty ("Search " + juce::String ((int) entries.size()) + " " + options.noun + (entries.size() == 1 ? "" : "s")
                                       + " by " + (options.searchBy.isNotEmpty() ? options.searchBy
                                                                                  : "name, " + options.groupTitle.toLowerCase() + (hasText ? ", tag or description" : " or tag")),
                                   pal::palette().textDim);
    search.onTextChange = [this] { filter.search = search.getText().toStdString(); rebuild(); };

    closeButton.setTooltip ("Close the window and change nothing. Esc");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    useButton.setTooltip ("Apply the shown " + options.noun + ". Double-click or Return do the same");
    useButton.onClick = [this] { use (table.getSelectedRow()); };
    if (options.live)
    {
        closeButton.setButtonText ("Cancel");
        closeButton.setTooltip ("Put everything back as it was and close. Esc");
        useButton.setButtonText ("Done");
        useButton.setTooltip ("Keep the " + options.noun + " that is written and close. Double-click or Return do the same");
    }
    clearButton.setTooltip ("Clear the search, the tags and the origin filters");
    addTop (clearButton, 92); // the same order as Trado's windows: Clear all, Cancel / Close, Done / Apply
    addTop (closeButton, 78);
    addTop (useButton, 96, true);

    if (options.originChips)
        for (auto* chip : { &allChip, &factoryChip, &yoursChip, &songChip })
        {
            addChip (*chip, 92);
            chip->setRadioGroupId (0); // the origin chips combine; "All" is none lit
        }
    allChip.onClick = [this] { filter.factory = filter.yours = filter.song = false; syncChips(); rebuild(); };
    factoryChip.onClick = [this] { filter.factory = factoryChip.getToggleState(); syncChips(); rebuild(); };
    yoursChip.onClick = [this] { filter.yours = yoursChip.getToggleState(); syncChips(); rebuild(); };
    songChip.onClick = [this] { filter.song = songChip.getToggleState(); syncChips(); rebuild(); };
    addChip (favChip, 100);
    favChip.setRadioGroupId (0);
    favChip.setTooltip ("Only the ones you starred");
    favChip.onClick = [this] { filter.favorites = favChip.getToggleState(); rebuild(); };
    if (options.offerFitsKey)
    {
        addChip (fitsChip, 112);
        fitsChip.setRadioGroupId (0);
        fitsChip.setTooltip ("Only the " + options.noun + "s whose chords are all in the key of the song (" + options.keyText + "); a chord marked as borrowed does not count");
        fitsChip.onClick = [this] { filter.fitsKey = fitsChip.getToggleState(); rebuild(); };
    }
    if (options.offerForPart)
    {
        addChip (partChip, 112);
        partChip.setRadioGroupId (0);
        partChip.setTooltip ("Only the " + options.noun + "s the song proposes for this part");
        partChip.onClick = [this] { filter.forPartOnly = partChip.getToggleState(); rebuild(); };
    }
    clearButton.onClick = [this]
    {
        const auto keep = filter.sortColumn;
        const auto forward = filter.forward;
        filter = {};
        filter.sortColumn = keep;
        filter.forward = forward;
        search.setText ("", juce::dontSendNotification);
        if (explore) explore->clearSearchText();
        syncChips();
        rebuild();
    };
    if (options.extraText.isNotEmpty())
    {
        extraButton.setButtonText (options.extraText);
        extraButton.onClick = [this] { if (options.onExtra) options.onExtra(); };
        addBottom (extraButton, 110);
    }
    setHint (options.live ? "A click or up / down write the " + options.noun + " at once" + pal::dot() + "Done keeps it" + pal::dot() + "Cancel or Esc put it back"
                          : "Double-click or Apply chooses" + pal::dot() + "click a header to sort" + pal::dot() + "up / down walk the table");

    tagPane.onToggle = [this] (const std::string& tag)
    {
        for (const auto& line : tagIndex)
            if (line.tag == tag)
            {
                if (line.facet.empty())
                    browser::toggle (filter, line.group, tag);
                else
                    browser::toggleFacet (filter, line.facet, tag);
                break;
            }
        rebuild();
    };
    tagView.setViewedComponent (&tagPane, false);
    tagView.setScrollBarsShown (true, false);
    tagView.setScrollBarThickness (8);
    addAndMakeVisible (tagView);
    if (options.explore)
    {
        const auto& p = pal::palette();
        explore = std::make_unique<pal::ExploreFilters> (p.accent, p.panelRaised, p.text, p.textDim);
        explore->onHeightChange = [this] { resized(); };
        explore->onToggle = [this] (const std::string& value)
        {
            if (! options.exploreOrder.empty()) // the groups of the panel by position: "<n>:<tag>"
            {
                const auto colon = value.find (':');
                const int n = colon == std::string::npos ? -1 : std::atoi (value.c_str());
                if (n < 0 || n >= (int) options.exploreOrder.size()) return;
                const auto name = options.exploreOrder[(size_t) n];
                const auto tag = value.substr (colon + 1);
                if (name == options.groupTitle) browser::toggle (filter, true, tag);
                else browser::toggleFacet (filter, name.toStdString(), tag);
                rebuild();
                return;
            }
            if (value.size() < 2 || value[1] != ':') return;
            const auto tag = value.substr (2);
            if (value[0] == 'g') browser::toggle (filter, true, tag);
            else if (value[0] == 't') browser::toggleFacet (filter, "Type", tag);
            else if (value[0] == 'c') browser::toggleFacet (filter, "Character", tag);
            else return;
            rebuild();
        };
        if (! options.exploreOrder.empty())
        {
            explore->setCompactGroups (options.exploreCompact);
            explore->setInlineGroup (options.exploreInline);
        }
        addAndMakeVisible (*explore);
        addAndMakeVisible (explore->toggleButton());
    }

    auto& header = table.getHeader();
    header.addColumn ("Name", colName, 230, 120, -1, juce::TableHeaderComponent::defaultFlags);
    header.addColumn (options.groupTitle, colGroup, 110, 70, 180, juce::TableHeaderComponent::defaultFlags);
    for (size_t i = 0; i < options.columns.size(); ++i)
        header.addColumn (options.columns[i].title, colExtra + (int) i, options.columns[i].width, 40, 140, juce::TableHeaderComponent::defaultFlags);
    if (options.infoColumn.isNotEmpty())
        header.addColumn (options.infoColumn, colInfo, 190, 90, -1, juce::TableHeaderComponent::notSortable | juce::TableHeaderComponent::visible);
    pal::styleTable (table);
    addAndMakeVisible (table);
    table.getHeader().setSortColumnId (filter.sortColumn >= 3 ? colExtra + filter.sortColumn - 3 : filter.sortColumn == 2 ? colGroup : filter.sortColumn == 1 ? colName : 0,
                                       filter.forward);

    int factoryCount = 0, yoursCount = 0, songCount = 0;
    for (const auto& e : entries)
        (e.origin == browser::Origin::factory ? factoryCount : e.origin == browser::Origin::song ? songCount : yoursCount) += 1;
    allChip.setButtonText ("All " + juce::String ((int) entries.size())); // the chips say how many there are, as Trado's windows do
    factoryChip.setButtonText ("Factory " + juce::String (factoryCount));
    yoursChip.setButtonText ("Yours " + juce::String (yoursCount));
    songChip.setButtonText ("Song " + juce::String (songCount));
    syncChips();
    rebuild();
    if (current >= 0)
        for (size_t r = 0; r < rows.size(); ++r)
            if ((int) rows[r] == current)
                table.selectRow ((int) r);
    applied = current; // what the owner already has
}

void Browser::syncChips()
{
    allChip.setToggleState (! filter.factory && ! filter.yours && ! filter.song, juce::dontSendNotification);
    songChip.setToggleState (filter.song, juce::dontSendNotification);
    factoryChip.setToggleState (filter.factory, juce::dontSendNotification);
    yoursChip.setToggleState (filter.yours, juce::dontSendNotification);
    favChip.setToggleState (filter.favorites, juce::dontSendNotification);
    fitsChip.setToggleState (filter.fitsKey, juce::dontSendNotification);
    partChip.setToggleState (filter.forPartOnly, juce::dontSendNotification);
}

void Browser::rebuild()
{
    if (building)
        return;
    building = true;
    const int keep = shownIndex();
    rows = browser::apply (entries, filter);

    std::vector<trado::ui::TagPane::Item> items;
    tagIndex.clear();
    const auto column = browser::tagColumn (entries, filter, options.facetOrder);
    const bool generic = explore && ! options.exploreOrder.empty();
    std::vector<trado::ui::ExploreFilters::Group> exploreGroups = { { "Type", {} }, { "Genre", {} }, { "Character", {} } };
    if (generic)
    {
        exploreGroups.clear();
        for (const auto& name : options.exploreOrder)
            exploreGroups.push_back ({ name, {} });
    }
    std::string lastTitle = "\x01";
    for (const auto& t : column) // the column comes in blocks: Category, each extra group, Tags
    {
        const std::string title = t.isGroup ? options.groupTitle.toStdString() : t.facet.empty() ? "Tags" : t.facet;
        tagIndex.push_back ({ t.isGroup, t.facet, t.tag });
        if (generic) // a tag of a group the panel does not offer is not a filter of this window
        {
            const auto name = juce::String (t.isGroup ? options.groupTitle.toStdString() : t.facet);
            const int at = (int) (std::find (options.exploreOrder.begin(), options.exploreOrder.end(), name) - options.exploreOrder.begin());
            if (at >= (int) options.exploreOrder.size()) continue;
            exploreGroups[(size_t) at].items.push_back ({ std::to_string (at) + ":" + t.tag, t.tag, t.count, t.ticked });
            continue;
        }
        const int group = t.isGroup ? 1 : t.facet == "Type" ? 0 : t.facet == "Character" ? 2 : -1;
        if (explore && group >= 0)
            exploreGroups[static_cast<std::size_t> (group)].items.push_back ({ std::string (group == 1 ? "g:" : group == 0 ? "t:" : "c:") + t.tag,
                                                                            t.tag, t.count, t.ticked });
        else if (! explore || t.facet != "Role")
        {
            if (title != lastTitle)
                items.push_back ({ true, title, 0, false }), lastTitle = title;
            items.push_back ({ false, t.tag, t.count, t.ticked });
        }
    }
    tagPane.setItems (std::move (items));
    if (explore) explore->setGroups (std::move (exploreGroups));
    tagPane.setSize (tagView.getMaximumVisibleWidth(), tagPane.getContentHeight());

    setCount (juce::String ((int) rows.size()) + " / " + juce::String ((int) entries.size())); // how many pass the filters
    table.updateContent();
    table.deselectAllRows();
    for (size_t r = 0; r < rows.size(); ++r)
        if ((int) rows[r] == keep)
        {
            table.selectRow ((int) r);
            break;
        }
    if (table.getSelectedRow() < 0 && ! rows.empty())
        table.selectRow (0);
    table.repaint();
    building = false;
    if (onPoint && shownIndex() >= 0 && shownIndex() != keep)
    {
        pointed = shownIndex(); // a filter moved the shown row: its preview waits 80 ms as any other
        debounce.startTimer (kPointDelayMs);
    }
    repaint();
    if (onFilterChange)
        onFilterChange (filter);
}

int Browser::shownIndex() const
{
    const int r = table.getSelectedRow();
    return r >= 0 && r < (int) rows.size() ? (int) rows[(size_t) r] : -1;
}

void Browser::use (int row)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    const int index = (int) rows[(size_t) row]; // a copy: the window goes away under it
    if (options.live) // what the table points at is already written: Done keeps it (the owner marks the visit as kept before the window goes)
    {
        if (onUse)
            onUse (index);
        if (onClose)
            onClose();
        return;
    }
    if (onClose)
        onClose();
    if (onUse)
        onUse (index);
}

void Browser::selectedRowsChanged (int row)
{
    repaint();
    if (options.live && ! building && onPreview && row >= 0 && row < (int) rows.size())
    {
        applied = (int) rows[(size_t) row];
        onPreview (applied);
    }
    if (! building && onPoint && row >= 0 && row < (int) rows.size())
    {
        pointed = (int) rows[(size_t) row];
        debounce.startTimer (kPointDelayMs); // each change restarts the wait: only the row that stays 80 ms is built
    }
}

void Browser::cellDoubleClicked (int row, int, const juce::MouseEvent&) { use (row); }

void Browser::sortOrderChanged (int columnId, bool forward)
{
    filter.sortColumn = columnId == colName ? 1 : columnId == colGroup ? 2 : columnId >= colExtra ? 3 + columnId - colExtra : 0;
    filter.forward = forward;
    rebuild();
}

bool Browser::layerKey (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        if (rows.empty())
            return true;
        const int last = (int) rows.size() - 1, at = table.getSelectedRow();
        table.selectRow (at < 0 ? (key == juce::KeyPress::downKey ? 0 : last) : juce::jlimit (0, last, at + (key == juce::KeyPress::downKey ? 1 : -1)));
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        use (table.getSelectedRow() >= 0 ? table.getSelectedRow() : 0);
        return true;
    }
    return false;
}

void Browser::layoutBody()
{
    if (explore)
    {
        auto& rowChip = options.originChips ? allChip : favChip;
        explore->toggleButton().setBounds (getWidth() - 166, rowChip.getY(), 146, rowChip.getHeight());
        auto whole = tagWidth > 0 ? tagArea.getUnion (bodyArea).getUnion (detailArea) : bodyArea.getUnion (detailArea);
        const int h = juce::jmin (explore->preferredHeight (whole.getWidth()), juce::jmax (0, whole.getHeight() - 150));
        explore->setBounds (whole.removeFromTop (h));
        tagArea.removeFromTop (h + 6);
        bodyArea.removeFromTop (h + 6);
        detailArea.removeFromTop (h + 6);
    }
    tagView.setBounds (tagArea);
    tagPane.setSize (tagView.getMaximumVisibleWidth(), tagPane.getContentHeight());
    table.setBounds (bodyArea);
    if (! scrolledToCurrent && table.getHeight() > 0 && table.getSelectedRow() >= 0)
    {
        scrolledToCurrent = true; // once, when the table has a size: the chosen entry is in view
        table.scrollToEnsureRowIsOnscreen (table.getSelectedRow());
    }
}

void Browser::paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected)
{
    trado::ui::paintTableRow (g, row, width, height, selected);
}

void Browser::paintCell (juce::Graphics& g, int row, int columnId, int width, int height, bool selected)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    const auto& e = entries[rows[(size_t) row]];
    const juce::Rectangle<int> r (0, 0, width, height);
    const auto& pal = trado::ui::palette();
    g.setFont (juce::FontOptions (13.5f));
    if (columnId == colName)
    {
        // The star: filled when the entry is a favourite, a faint outline otherwise (a click on it toggles).
        juce::Path star;
        star.addStar ({ 14.0f, (float) height / 2.0f }, 5, 3.0f, 7.0f);
        if (e.favorite)
        {
            g.setColour (pal.accent);
            g.fillPath (star);
        }
        else
        {
            g.setColour (pal.textDim.withAlpha (selected ? 0.8f : 0.4f));
            g.strokePath (star, juce::PathStrokeType (1.1f));
        }
        g.setColour (trado::ui::tableTextColour (selected));
        g.drawText (juce::String::fromUTF8 (e.name.c_str()), r.withTrimmedLeft (28).withTrimmedRight (6), juce::Justification::centredLeft, true);
        if (e.forPart) // a small mark: the song proposes it for this part
        {
            g.setColour (pal.accent);
            g.fillEllipse ((float) width - 14.0f, (float) height / 2.0f - 3.0f, 6.0f, 6.0f);
        }
    }
    else
    {
        const auto text = columnId == colGroup ? juce::String::fromUTF8 (e.group.c_str())
                        : columnId >= colExtra ? (columnId - colExtra < (int) e.cells.size() ? juce::String::fromUTF8 (e.cells[(size_t) (columnId - colExtra)].c_str()) : juce::String())
                                               : joined (e.tags);
        const auto colTitle = columnId >= colExtra && (columnId - colExtra) < (int) options.columns.size()
                            ? options.columns[(size_t) (columnId - colExtra)].title
                            : juce::String();

        // Unified 5-pip Energy meter matching Trado's Presets browser (in Casal's accent palette).
        if (colTitle == "Energy" && text.length() >= 1 && text[0] >= '1' && text[0] <= '5')
        {
            const int level = text[0] - '0';
            for (int i = 0; i < 5; ++i)
            {
                g.setColour (i < level ? pal.accent : pal.textDim.withAlpha (selected ? 0.45f : 0.28f));
                g.fillRoundedRectangle (6.0f + (float) i * 9.0f, (float) height * 0.5f - 4.0f, 6.0f, 8.0f, 1.5f);
            }
            const auto word = text.fromFirstOccurrenceOf (" ", false, false).trim();
            g.setColour (selected ? juce::Colours::white : pal.textDim);
            g.setFont (juce::FontOptions (11.5f));
            g.drawText (word.isNotEmpty() ? word : text, r.withTrimmedLeft (56).withTrimmedRight (4), juce::Justification::centredLeft, true);
        }
        else
        {
            const bool isYours = (colTitle == "Source" && text == "Yours");
            g.setColour (isYours ? pal.accent : (selected ? juce::Colours::white : pal.textDim));
            g.setFont (juce::FontOptions (12.5f, isYours ? juce::Font::bold : juce::Font::plain));
            g.drawText (text.isEmpty() ? juce::String::charToString (0x2014) : text, r.reduced (6, 0), juce::Justification::centredLeft, true);
        }
    }
}

void Browser::cellClicked (int row, int columnId, const juce::MouseEvent& e)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    if (columnId != colName || e.x > 26)
    {
        // A click on a row that already stands selected raises no selection change: the filter leaves the first row selected without applying it,
        // so in live mode the click is what writes it.
        if (options.live && onPreview && (int) rows[(size_t) row] != applied)
        {
            applied = (int) rows[(size_t) row];
            onPreview (applied);
        }
        return;
    }
    const auto index = rows[(size_t) row];
    entries[index].favorite = ! entries[index].favorite;
    if (onFavorite)
        onFavorite ((int) index, entries[index].favorite);
    if (filter.favorites)
        rebuild(); // an entry that is no longer a favourite leaves the list
    else
        table.repaintRow (row);
}

void Browser::paintBody (juce::Graphics& g)
{
    const auto& pal = trado::ui::palette();
    if (rows.empty())
    {
        g.setColour (pal.textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Nothing matches.", table.getBounds().withTrimmedTop (60), juce::Justification::centredTop);
    }
    const int index = shownIndex();
    if (index < 0)
        return;
    const auto& e = entries[(size_t) index];
    const auto detail = detailOf ? detailOf (index) : Detail {};
    auto d = trado::ui::paintDetailHead (g, detailArea, juce::String::fromUTF8 (e.name.c_str()), detail.line);
    if (detail.paint)
        detail.paint (g, d);
}
} // namespace casal::ui
