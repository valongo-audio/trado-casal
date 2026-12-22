#include "StylePicker.h"

#include "DrummerPanel.h"

#include <algorithm>
#include <cstdlib>

namespace trado::drummerui
{

using ui::styleTextButton;

namespace
{
juce::String utf8 (const std::string& s)
{
    return juce::String::fromUTF8 (s.c_str());
}

juce::String nameOf (const style::Style& st)
{
    return utf8 (st.name.empty() ? st.id : st.name);
}

const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";

juce::String tagsText (const std::vector<std::string>& tags)
{
    juce::StringArray names;

    for (const auto& t : tags)
        names.add (utf8 (t));

    return names.isEmpty() ? juce::String ("none") : names.joinIntoString (", ");
}

juce::String piecesText (std::uint32_t pieces)
{
    juce::StringArray names;

    for (int p = 0; p < style::kNumPieces; ++p)
        if ((pieces >> p) & 1u)
            names.add (PieceStrip::pieceLabel (p)); // the names the panel shows (Hat, not hihat)

    return names.isEmpty() ? juce::String ("none") : names.joinIntoString (dot);
}

juce::String feelText (const style::Style& st)
{
    return utf8 (style::feelSummary (st));
}

juce::String grooveText (const style::Style& st)
{
    const auto& gr = st.suggested;

    if (! gr.swing && ! gr.humanizeVelocity && ! gr.humanizeTiming)
        return "straight, no humanize";

    juce::StringArray parts;
    parts.add (gr.swing ? "swing " + juce::String (*gr.swing) + " %" : juce::String ("straight"));
    if (gr.humanizeVelocity) parts.add ("humanize " + juce::String (*gr.humanizeVelocity));
    if (gr.humanizeTiming) parts.add (juce::String (*gr.humanizeTiming) + " ms");
    return parts.joinIntoString (dot);
}

int countBits (std::uint32_t v)
{
    int n = 0;

    for (; v != 0; v &= v - 1)
        ++n;

    return n;
}
} // namespace

juce::String originName (const style::LibraryEntry& e)
{
    switch (style::originOf (e))
    {
        case style::Origin::yours: return "Yours";
        case style::Origin::song:  return "Song";
        case style::Origin::factory: break;
    }

    return "Factory";
}

juce::String styleSummary (const style::LibraryEntry& e)
{
    const int pieces = countBits (style::piecesWithMaterial (e.style));
    const auto& sw = e.style.suggested.swing;
    return originName (e) + dot + juce::String (pieces) + (pieces == 1 ? " piece" : " pieces") + dot
           + (sw && *sw > 50 ? "swing " + juce::String (*sw) + " %" : juce::String ("straight"));
}

// --- StylePicker -------------------------------------------------------------------------------------------------------------------

StylePicker::StylePicker (const style::Library& lib, style::StyleFilter& f, const std::string& currentId, int part)
    : library (lib), current (currentId), shown (currentId), partNumber (part), filter (f)
{
    setWantsKeyboardFocus (true);

    search.setColour (juce::TextEditor::backgroundColourId, theme::panelRaised);
    search.setColour (juce::TextEditor::textColourId, theme::text);
    search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    search.setColour (juce::TextEditor::focusedOutlineColourId, theme::accent);
    search.setFont (juce::FontOptions (14.0f));
    search.setText (utf8 (filter.search), juce::dontSendNotification);
    search.onTextChange = [this] { filter.search = search.getText().toStdString(); filterChanged(); };
    search.onEscapeKey = [this] { if (onCancel) onCancel(); };
    search.addKeyListener (this);
    addAndMakeVisible (search);

    // The origin chips combine: Factory, Yours and Song are lit one by one and "All" is none lit.
    for (auto* b : { &allButton, &factoryButton, &yoursButton, &songButton })
    {
        b->setClickingTogglesState (true);
        styleTextButton (*b, false);
        addAndMakeVisible (*b);
    }

    allButton.onClick = [this] { filter.sources = {}; syncSourceButtons(); filterChanged(); };
    factoryButton.onClick = [this] { filter.sources.factory = factoryButton.getToggleState(); syncSourceButtons(); filterChanged(); };
    yoursButton.onClick = [this] { filter.sources.yours = yoursButton.getToggleState(); syncSourceButtons(); filterChanged(); };
    songButton.onClick = [this] { filter.sources.song = songButton.getToggleState(); syncSourceButtons(); filterChanged(); };
    songButton.setTooltip ("The styles that came with the loaded song: they belong to it and win over a style with the same id");
    syncSourceButtons();

    saveToYoursButton.onClick = [this] { if (onSaveToYours && ! shown.empty()) onSaveToYours (shown); };
    saveToYoursButton.setTooltip ("Copy this style to your styles folder, so it is available in any project (the song keeps its own)");
    styleTextButton (saveToYoursButton, false);
    addChildComponent (saveToYoursButton);

    clearButton.onClick = [this] { clearAll(); };
    clearButton.setTooltip ("Empty the search, untick every tag and show all the styles");
    cancelButton.onClick = [this] { if (onCancel) onCancel(); };
    cancelButton.setTooltip ("Close and give back what the part had when this window opened. Esc");
    doneButton.onClick = [this] { if (onDone) onDone(); };
    doneButton.setTooltip ("Close and keep the style chosen: everything written while browsing is one undo step. Return");

    for (auto* b : { &clearButton, &cancelButton })
    {
        styleTextButton (*b, false);
        addAndMakeVisible (*b);
    }

    styleTextButton (doneButton, true);
    addAndMakeVisible (doneButton);

    tagPane.onToggle = [this] (const std::string& tag) { toggleTag (tag); };
    tagView.setViewedComponent (&tagPane, false);
    tagView.setScrollBarsShown (true, false);
    tagView.setScrollBarThickness (8);
    addAndMakeVisible (tagView);
    explore.onToggle = [this] (const std::string& key)
    {
        if (key.rfind ("p:", 0) == 0)
        {
            const int piece = std::atoi (key.c_str() + 2);
            if (piece >= 0 && piece < style::kNumPieces) filter.pieces ^= (1u << piece);
            filterChanged();
            return;
        }
        if (key.rfind ("c:", 0) != 0) { toggleTag (key); return; }
        const auto tag = key.substr (2);
        const auto it = std::find (filter.character.begin(), filter.character.end(), tag);
        if (it == filter.character.end()) filter.character.push_back (tag); else filter.character.erase (it);
        filterChanged();
    };
    explore.setCompactGroups ({ 1, 3 }); // closed bar: Genre and Tempo; the nine pieces discriminate little
    explore.onHeightChange = [this] { resized(); };
    addAndMakeVisible (explore);
    addAndMakeVisible (explore.toggleButton());

    auto& header = table.getHeader();
    header.addColumn ("Name", colName, 330, 140, -1, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Genre", colGenre, 78, 60, 200, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Tempo", colTempo, 52, 46, 120, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Feel", colFeel, 130, 60, 240, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Swing", colSwing, 52, 46, 100, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Pieces", colPieces, 52, 46, 100, juce::TableHeaderComponent::defaultFlags);
    header.setStretchToFitActive (true);
    header.setColour (juce::TableHeaderComponent::backgroundColourId, theme::panel);
    header.setColour (juce::TableHeaderComponent::textColourId, theme::textDim);
    header.setColour (juce::TableHeaderComponent::outlineColourId, theme::background);
    header.setColour (juce::TableHeaderComponent::highlightColourId, theme::panelRaised);

    const int sortColumn = filter.sortKey == style::SortKey::genre ? colGenre : filter.sortKey == style::SortKey::tempo ? colTempo
                         : filter.sortKey == style::SortKey::feel ? colFeel : filter.sortKey == style::SortKey::swing ? colSwing
                         : filter.sortKey == style::SortKey::pieces ? colPieces : colName;
    header.setSortColumnId (sortColumn, filter.ascending);

    table.setHeaderHeight (26);
    table.setRowHeight (24);
    table.setMultipleSelectionEnabled (false);
    table.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, theme::textDim.withMultipliedAlpha (0.6f));
    tagView.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, theme::textDim.withMultipliedAlpha (0.6f));
    table.setColour (juce::ListBox::backgroundColourId, theme::background.brighter (0.04f));
    table.setColour (juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (table);

    reloadButton.setTooltip ("Read your styles folder again (a style you edited, added or fixed). The cells of the part do not change");
    folderButton.setTooltip ("Open your styles folder in the Finder (it is created if it does not exist). Your .json styles go there");
    reloadButton.onClick = [this] { if (onReload) onReload(); };
    folderButton.onClick = [this] { if (onOpenFolder) onOpenFolder(); };

    for (auto* b : { &reloadButton, &folderButton })
    {
        styleTextButton (*b, false);
        addAndMakeVisible (*b);
    }

    refresh();
}

StylePicker::~StylePicker()
{
    search.removeKeyListener (this);
}

void StylePicker::parentSizeChanged()
{
    if (auto* parent = getParentComponent())
        setBounds (parent->getLocalBounds());
}

void StylePicker::refresh()
{
    int factory = 0, yours = 0, song = 0;

    for (const auto& e : library.styles)
    {
        switch (style::originOf (e))
        {
            case style::Origin::factory: ++factory; break;
            case style::Origin::yours:   ++yours; break;
            case style::Origin::song:    ++song; break;
        }
    }

    const int total = factory + yours + song;
    allButton.setButtonText ("All " + juce::String (total));
    factoryButton.setButtonText ("Factory " + juce::String (factory));
    yoursButton.setButtonText ("Yours " + juce::String (yours));
    songButton.setButtonText ("Song " + juce::String (song));
    songButton.setVisible (song > 0 || filter.sources.song); // only when the loaded song brought styles of its own
    resized();
    search.setTextToShowWhenEmpty ("Search " + juce::String (total) + " styles by name, description or tag", theme::textDim);

    if (library.find (shown) == nullptr)
        shown = library.find (current) != nullptr ? current : (library.styles.empty() ? std::string() : library.styles.front().style.id);

    style::dropMissingTags (filter, library);
    rebuildRows();
    updateDetailButtons();
    repaint();
}

void StylePicker::toggleTag (const std::string& tag)
{
    const auto it = std::find (filter.tags.begin(), filter.tags.end(), tag);

    if (it != filter.tags.end())
        filter.tags.erase (it);
    else
        filter.tags.push_back (tag);

    filterChanged();
}

void StylePicker::clearAll()
{
    filter.tags.clear();
    filter.character.clear();
    filter.pieces = 0;
    filter.search.clear();
    filter.sources = {};
    search.setText ({}, juce::dontSendNotification);
    explore.clearSearchText();
    syncSourceButtons();
    filterChanged();
}

void StylePicker::filterChanged()
{
    rebuildRows();

    if (onFilterChange)
        onFilterChange();
}

void StylePicker::syncSourceButtons()
{
    factoryButton.setToggleState (filter.sources.factory, juce::dontSendNotification);
    yoursButton.setToggleState (filter.sources.yours, juce::dontSendNotification);
    songButton.setToggleState (filter.sources.song, juce::dontSendNotification);
    allButton.setToggleState (! filter.sources.any(), juce::dontSendNotification);
}

void StylePicker::updateDetailButtons()
{
    const auto* e = shownEntry();
    saveToYoursButton.setVisible (e != nullptr && e->fromSong && onSaveToYours != nullptr);
}

void StylePicker::rebuildTags()
{
    std::vector<TagPane::Item> items;
    std::vector<trado::ui::ExploreFilters::Group> groups = { { "Pieces", {} }, { "Genre", {} }, { "Character", {} }, { "Tempo", {} } };
    for (int piece = 0; piece < style::kNumPieces; ++piece)
    {
        auto candidate = filter;
        candidate.pieces |= 1u << piece; // what the list would keep with this piece ticked too
        int count = 0;
        for (const auto& entry : library.styles) count += style::passes (entry, candidate) ? 1 : 0;
        groups[0].items.push_back ({ "p:" + std::to_string (piece), PieceStrip::pieceLabel (piece), count, (filter.pieces & (1u << piece)) != 0 });
    }

    for (int g = 0; g < style::kNumTagGroups; ++g)
    {
        const auto group = static_cast<style::TagGroup> (g);
        const auto tags = style::tagsOfGroup (library, group);

        if (tags.empty())
            continue;

        // Explore owns genre, tempo and character. Keep legacy selected tags
        // in the sidebar so existing selections can still be removed.
        const bool legacySelected = group != style::TagGroup::genre && group != style::TagGroup::tempo
            && std::any_of (tags.begin(), tags.end(), [this] (const auto& t) { return style::hasTagIn (filter.tags, t); });
        const bool showSidebar = legacySelected;
        if (showSidebar)
            items.push_back ({ true, style::groupName (group), 0, false });

        // The number is what the list would keep with this tag ticked too; a tag that would empty it is greyed out.
        for (const auto& t : tags)
        {
            const auto count = style::countWithTag (library, filter, t);
            const auto selected = style::hasTagIn (filter.tags, t);
            if (showSidebar)
                items.push_back ({ false, t, count, selected });
            const int target = group == style::TagGroup::tempo ? 3 : group == style::TagGroup::genre ? 1 : 2;
            if (target == 2)
            {
                auto candidate = filter;
                candidate.character = { t };
                int characterCount = 0;
                for (const auto& entry : library.styles) characterCount += style::passes (entry, candidate) ? 1 : 0;
                groups[2].items.push_back ({ "c:" + t, t, characterCount, style::hasTagIn (filter.character, t) });
            }
            else if (target >= 0) groups[static_cast<std::size_t> (target)].items.push_back ({ t, t, count, selected });
        }
    }

    hasSidebar = ! items.empty();
    tagPane.setItems (std::move (items));
    explore.setGroups (std::move (groups));
}

void StylePicker::rebuildRows()
{
    rows = style::filtered (library, filter);
    rebuildTags();
    resized();
    table.updateContent();
    int selectedRow = -1;

    for (std::size_t r = 0; r < rows.size(); ++r)
        if (library.styles[rows[r]].style.id == shown)
            selectedRow = static_cast<int> (r);

    const juce::ScopedValueSetter<bool> guard (selecting, true); // pointing at the style is not choosing it

    if (selectedRow >= 0)
        table.selectRow (selectedRow, false, true);
    else
        table.deselectAllRows();

    table.repaint();
    repaint();
}

const style::LibraryEntry* StylePicker::shownEntry() const
{
    return library.find (shown);
}

std::string StylePicker::getShownId() const
{
    return shownEntry() != nullptr ? shown : std::string();
}

void StylePicker::choose (const std::string& id)
{
    if (library.find (id) == nullptr)
        return;

    shown = id;
    updateDetailButtons();

    if (id != current)
    {
        current = id;

        if (onChoose)
            onChoose (id);
    }

    table.repaint();
    repaint (detailArea);
}

void StylePicker::showStyle (const std::string& id)
{
    if (library.find (id) == nullptr)
        return;

    choose (id);
    rebuildRows();
}

void StylePicker::moveSelection (int step)
{
    if (rows.empty())
        return;

    const int last = static_cast<int> (rows.size()) - 1;
    int at = table.getSelectedRow();
    at = at < 0 ? (step > 0 ? 0 : last) : juce::jlimit (0, last, at + step);
    table.selectRow (at); // selectedRowsChanged chooses it
}

bool StylePicker::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        moveSelection (key == juce::KeyPress::downKey ? 1 : -1);
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        if (! rows.empty() && table.getSelectedRow() < 0)
            choose (library.styles[rows.front()].style.id);

        if (onDone)
            onDone();

        return true;
    }

    return false;
}

bool StylePicker::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (onCancel)
            onCancel();
    }
    else if (key == juce::KeyPress::returnKey)
    {
        if (onDone)
            onDone();
    }

    return true; // nothing under the layer (Cmd+Z, Cmd+arrows, shortcuts of the editor) acts while it is open
}

void StylePicker::selectedRowsChanged (int row)
{
    if (selecting || row < 0 || row >= static_cast<int> (rows.size()))
        return;

    choose (library.styles[rows[static_cast<std::size_t> (row)]].style.id); // a click chooses: the part is written at once
}

void StylePicker::returnKeyPressed (int row)
{
    selectedRowsChanged (row);

    if (onDone)
        onDone();
}

void StylePicker::cellDoubleClicked (int row, int, const juce::MouseEvent&)
{
    selectedRowsChanged (row);

    if (onDone)
        onDone();
}

void StylePicker::sortOrderChanged (int columnId, bool forwards)
{
    const auto nextKey = columnId == colGenre ? style::SortKey::genre : columnId == colTempo ? style::SortKey::tempo
                       : columnId == colFeel ? style::SortKey::feel : columnId == colSwing ? style::SortKey::swing
                       : columnId == colPieces ? style::SortKey::pieces : style::SortKey::name;

    if (nextKey == filter.sortKey && forwards == filter.ascending)
        return;

    filter.sortKey = nextKey;
    filter.ascending = forwards;
    filterChanged();
}

void StylePicker::resized()
{
    auto r = getLocalBounds().reduced (16, 12);

    auto top = r.removeFromTop (34);
    titleArea = top.removeFromLeft (84);
    doneButton.setBounds (top.removeFromRight (96).reduced (0, 2));
    top.removeFromRight (6);
    cancelButton.setBounds (top.removeFromRight (78).reduced (0, 2));
    top.removeFromRight (6);
    clearButton.setBounds (top.removeFromRight (84).reduced (0, 2));
    countArea = top.removeFromRight (84);
    search.setBounds (top.reduced (0, 1));
    r.removeFromTop (8);

    auto sourceRow = r.removeFromTop (28);
    allButton.setBounds (sourceRow.removeFromLeft (72).reduced (0, 1));
    sourceRow.removeFromLeft (4);
    factoryButton.setBounds (sourceRow.removeFromLeft (92).reduced (0, 1));
    sourceRow.removeFromLeft (4);
    yoursButton.setBounds (sourceRow.removeFromLeft (80).reduced (0, 1));
    sourceRow.removeFromLeft (4);
    songButton.setBounds (sourceRow.removeFromLeft (80).reduced (0, 1));
    explore.toggleButton().setBounds (sourceRow.removeFromRight (146).reduced (0, 1));
    r.removeFromTop (8);

    auto bottom = r.removeFromBottom (30);
    r.removeFromBottom (10);
    reloadButton.setBounds (bottom.removeFromLeft (80));
    bottom.removeFromLeft (6);
    folderButton.setBounds (bottom.removeFromLeft (124));
    bottom.removeFromLeft (12);
    writesArea = bottom;

    explore.setBounds (r.removeFromTop (juce::jmin (explore.preferredHeight (r.getWidth()), juce::jmax (0, r.getHeight() - 150))));
    r.removeFromTop (6);

    const int tagWidth = hasSidebar ? 210 : 0, detailWidth = juce::jlimit (240, 340, r.getWidth() / 4);
    auto left = r.removeFromLeft (tagWidth);
    tagView.setVisible (hasSidebar);
    tagView.setBounds (left);
    tagPane.setSize (tagView.getMaximumVisibleWidth(), tagPane.getContentHeight());
    if (hasSidebar) r.removeFromLeft (14);
    auto right = r.removeFromRight (detailWidth);
    r.removeFromRight (14);
    table.setBounds (r);
    discardedArea = library.discarded.empty() ? juce::Rectangle<int>() : right.removeFromBottom (18);
    saveToYoursButton.setBounds (right.removeFromBottom (30).reduced (0, 1)); // shown only for a style of the song (updateDetailButtons)
    right.removeFromBottom (6);
    detailArea = right;
}

void StylePicker::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);

    g.setColour (theme::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("Styles", titleArea, juce::Justification::centredLeft);

    g.setColour (theme::textDim);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText (juce::String (static_cast<int> (rows.size())) + " / " + juce::String (static_cast<int> (library.styles.size())),
                countArea, juce::Justification::centredRight);
    g.drawText ("Writes part " + juce::String (partNumber) + dot + "Done = one undo step" + dot + "Esc gives it back", writesArea,
                juce::Justification::centredRight);

    if (! discardedArea.isEmpty())
    {
        const int n = static_cast<int> (library.discarded.size());
        g.setColour (theme::accent);
        g.drawText (juce::String (n) + (n == 1 ? " file" : " files") + " not loaded (hover for why)", discardedArea, juce::Justification::centredLeft, true);
    }

    if (rows.empty())
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (library.styles.empty() ? "No styles found" : "No style matches", table.getBounds().withTrimmedTop (60), juce::Justification::centredTop);
    }

    const auto* e = shownEntry();

    if (e == nullptr)
        return;

    auto d = detailArea;
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    g.drawFittedText (nameOf (e->style), d.removeFromTop (44), juce::Justification::topLeft, 2, 1.0f);
    g.setColour (theme::textDim);
    g.setFont (juce::FontOptions (11.0f));
    const bool outsideFilter = std::none_of (rows.begin(), rows.end(), [this] (std::size_t row) { return library.styles[row].style.id == shown; });
    if (outsideFilter)
    {
        g.setColour (theme::accent);
        g.drawText ("Current style" + dot + "outside filter", d.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (theme::textDim);
    }
    g.drawText (originName (*e) + dot + (e->fromSong ? juce::String ("travels with the song") : utf8 (e->fileName)) + dot + "schema " + juce::String (e->style.schema),
                d.removeFromTop (18), juce::Justification::centredLeft, true);
    d.removeFromTop (10);

    // This is a deterministic example at the style's starting XY, not the current part or its locked rows.
    const auto source = e->style.id + "\n" + e->text;
    if (! previewReady || previewSource != source)
    {
        previewSource = source;
        previewPlan = drummer::generate (e->style, drummer::startControls (e->style), 0, style::kBarSteps);
        previewReady = true;
    }
    if (d.getHeight() >= 160)
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText ("EXAMPLE GROOVE - START XY", d.removeFromTop (19), juce::Justification::centredLeft);
        auto grid = d.removeFromTop (juce::jlimit (35, 100, d.getHeight() - 125));
        int visible = 0;
        for (int role = 0; role < style::kNumRoles; ++role)
            if (previewPlan.hits (static_cast<style::Role> (role)) > 0)
                ++visible;
        const int rowHeight = juce::jmax (4, juce::jmin (16, grid.getHeight() / juce::jmax (1, visible)));
        for (int role = 0; role < style::kNumRoles && grid.getHeight() >= rowHeight; ++role)
        {
            const auto r = static_cast<style::Role> (role);
            if (previewPlan.hits (r) == 0)
                continue;
            auto row = grid.removeFromTop (rowHeight);
            g.setColour (theme::textDim);
            g.setFont (juce::FontOptions (juce::jmin (11.0f, static_cast<float> (rowHeight))));
            g.drawText (juce::String (style::roleName (r)).replaceCharacter ('_', ' ').toUpperCase(), row.removeFromLeft (76), juce::Justification::centredLeft, true);
            const float width = static_cast<float> (row.getWidth()) / static_cast<float> (style::kBarSteps);
            for (int step = 0; step < style::kBarSteps; ++step)
            {
                const auto& cell = previewPlan.at (r, step);
                g.setColour (cell.on ? theme::accent.withMultipliedAlpha (0.5f + 0.5f * cell.velocity / 127.0f)
                                     : theme::textDim.withAlpha (0.12f));
                g.fillRoundedRectangle (static_cast<float> (row.getX()) + static_cast<float> (step) * width, static_cast<float> (row.getY()) + 1.0f,
                                        juce::jmax (1.0f, width - 2.0f), static_cast<float> (rowHeight - 2), 2.0f);
            }
        }
        d.removeFromTop (12);
    }

    // The facts at the bottom, the description above them with the rest of the room.
    auto facts = d.removeFromBottom (5 * 22);
    d.removeFromBottom (10);
    g.setColour (juce::Colour (0xffd6d6dc));
    g.setFont (juce::FontOptions (12.5f));
    g.drawFittedText (utf8 (e->style.description), d, juce::Justification::topLeft, juce::jmax (1, d.getHeight() / 18), 1.0f);

    const auto& st = e->style;
    const juce::String rowsText[5][2] = {
        { "Starts at", "X " + juce::String (st.start.x, 2) + dot + "Y " + juce::String (st.start.y, 2) },
        { "Pieces", piecesText (style::piecesWithMaterial (st)) },
        { "Suggests", grooveText (st) },
        { "Timing", feelText (st) },
        { "Tags", tagsText (st.tags) } };

    for (const auto& row : rowsText)
    {
        auto line = facts.removeFromTop (22);
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (row[0], line.removeFromLeft (70), juce::Justification::centredLeft);
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (row[1], line, juce::Justification::centredLeft, true);
    }
}

void StylePicker::paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected)
{
    if (selected)
    {
        g.setColour (theme::panelRaised.brighter (0.08f));
        g.fillRect (0, 0, width, height);
    }
    else if (row % 2 == 1)
    {
        g.setColour (juce::Colours::white.withAlpha (0.02f));
        g.fillRect (0, 0, width, height);
    }
}

void StylePicker::paintCell (juce::Graphics& g, int row, int columnId, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;

    const auto& e = library.styles[rows[static_cast<std::size_t> (row)]];
    const auto& st = e.style;
    const juce::Rectangle<int> r (0, 0, width, height);

    g.setColour (selected ? juce::Colours::white : juce::Colour (0xffd6d6dc));
    g.setFont (juce::FontOptions (12.5f));

    switch (columnId)
    {
        case colName:
        {
            if (st.id == current) // the style in use
            {
                g.setColour (theme::accent);
                g.fillEllipse (8.0f, static_cast<float> (height) * 0.5f - 3.0f, 6.0f, 6.0f);
                g.setColour (selected ? juce::Colours::white : juce::Colour (0xffd6d6dc));
            }

            const int yoursWidth = e.fromUser || e.fromSong ? 44 : 0;
            g.drawText (nameOf (st), r.withTrimmedLeft (22).withTrimmedRight (yoursWidth + 6), juce::Justification::centredLeft, true);

            if (e.fromUser || e.fromSong)
            {
                g.setColour (theme::accent.withMultipliedAlpha (0.8f));
                g.setFont (juce::FontOptions (10.5f));
                g.drawText (originName (e), r.withTrimmedRight (6), juce::Justification::centredRight);
            }

            break;
        }

        case colGenre: g.drawText (utf8 (style::tagsOfStyle (st, style::TagGroup::genre)), r.reduced (4, 0), juce::Justification::centredLeft, true); break;
        case colTempo: g.drawText (utf8 (style::tagsOfStyle (st, style::TagGroup::tempo)), r.reduced (4, 0), juce::Justification::centredLeft, true); break;
        case colFeel:  g.drawText (utf8 (style::tagsOfStyle (st, style::TagGroup::feel)), r.reduced (4, 0), juce::Justification::centredLeft, true); break;

        case colSwing:
        {
            const int sw = style::swingOf (st);
            g.setColour (theme::textDim);
            g.drawText (sw > 50 ? juce::String (sw) + " %" : juce::String ("-"), r.reduced (4, 0), juce::Justification::centredLeft);
            break;
        }

        case colPieces:
            g.setColour (theme::textDim);
            g.drawText (juce::String (style::piecesOf (st)), r.reduced (4, 0), juce::Justification::centredLeft);
            break;

        default: break;
    }
}

juce::String StylePicker::getTooltip()
{
    if (! discardedArea.contains (getMouseXYRelative()))
        return {};

    juce::StringArray lines;

    for (const auto& d : library.discarded)
        lines.add (utf8 (d.fileName) + ": " + utf8 (d.reason));

    return lines.joinIntoString ("\n");
}

} // namespace trado::drummerui
