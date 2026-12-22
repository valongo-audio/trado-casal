#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace trado::ui
{
// Message-thread filter panel shared by the style browsers. Its owner supplies the
// actual counts and filter semantics; selecting a chip never edits musical data.
class ExploreFilters final : public juce::Component
{
public:
    struct Item { std::string key, label; int count = 0; bool selected = false; };
    struct Group { juce::String title; std::vector<Item> items; };

    explicit ExploreFilters (juce::Colour accentColour, juce::Colour surfaceColour, juce::Colour textColour, juce::Colour dimColour)
        : accent (accentColour), surface (surfaceColour), text (textColour), dim (dimColour)
    {
        toggle.setButtonText ("Explore filters");
        toggle.setColour (juce::TextButton::buttonColourId, surface);
        toggle.setColour (juce::TextButton::textColourOffId, text);
        toggle.onClick = [this] { expanded = ! expanded; refresh(); if (onHeightChange) onHeightChange(); };
        toggle.setTooltip ("Show or hide all filter categories");
        for (auto& more : moreButtons)
        {
            more.setColour (juce::TextButton::buttonColourId, surface);
            more.setColour (juce::TextButton::textColourOffId, text);
            more.onClick = [this] { expanded = true; refresh(); if (onHeightChange) onHeightChange(); };
            addChildComponent (more);
        }
        search.setTextToShowWhenEmpty ("Search filters...", dim);
        search.setColour (juce::TextEditor::backgroundColourId, surface);
        search.setColour (juce::TextEditor::textColourId, text);
        search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::focusedOutlineColourId, accent.withAlpha (0.7f));
        search.setFont (juce::FontOptions (12.0f));
        search.onTextChange = [this] { rebuildButtons(); resized(); repaint(); if (expanded && onHeightChange) onHeightChange(); };
        addChildComponent (search);
        clearSearch.setButtonText (juce::String::charToString (0x00d7));
        clearSearch.setTooltip ("Clear filter search");
        clearSearch.setColour (juce::TextButton::buttonColourId, surface);
        clearSearch.setColour (juce::TextButton::textColourOffId, dim);
        clearSearch.onClick = [this] { clearSearchText(); };
        addChildComponent (clearSearch);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (7);
        addChildComponent (viewport);
    }

    std::function<void (const std::string&)> onToggle;
    std::function<void()> onHeightChange;

    void setGroups (std::vector<Group> next)
    {
        const int oldHeight = preferredHeight();
        groups = std::move (next);
        rebuildButtons();
        refresh();
        if (expanded && preferredHeight() != oldHeight && onHeightChange) onHeightChange();
    }

    /** Which groups the closed bar shows, in order (default Casal: 0 and 2). */
    void setCompactGroups (std::vector<int> next) { compactGroups = std::move (next); resized(); }
    /** The group shown beside the filter search in the open panel (default 3); every other group is a card. -1 = all cards. */
    void setInlineGroup (int index) { inlineGroup = index; rebuildButtons(); resized(); }
    juce::TextButton& toggleButton() noexcept { return toggle; }
    void clearSearchText() { search.clear(); }
    int preferredHeight (int availableWidth = -1) const noexcept
    {
        if (! expanded) return 58;
        // Reserve scrollbar width when measuring: this also avoids a wrap/scrollbar feedback loop.
        const int width = availableWidth >= 0 ? availableWidth : getWidth();
        const int cardsHeight = const_cast<ExploreFilters*> (this)->layoutCards (juce::jmax (1, width - 7), false);
        return juce::jmin (232, 26 + 6 + juce::jmax (60, cardsHeight));
    }
    void resized() override
    {
        auto bounds = getLocalBounds();
        if (expanded)
        {
            titleAreas.clear();
            for (auto& b : moreButtons) b.setVisible (false);
            for (auto& b : buttons) if (! b.full) b.widget->setVisible (false);
        }
        else
        {
            for (auto& b : buttons) if (b.full && b.group == inlineGroup) b.widget->setVisible (false);
            auto compact = bounds;
            layoutCompact (compact);
        }
        search.setVisible (expanded);
        viewport.setVisible (expanded);
        clearSearch.setVisible (expanded);
        if (expanded)
        {
            auto topRow = bounds.removeFromTop (26);
            auto searchRow = topRow.removeFromLeft (juce::jmin (320, topRow.getWidth())).reduced (1);
            clearSearch.setBounds (searchRow.removeFromRight (26));
            search.setBounds (searchRow);
            if (inlineGroup >= 0 && inlineGroup < static_cast<int> (groups.size()))
            {
                topRow.removeFromLeft (12);
                titleAreas.push_back ({ topRow.removeFromLeft (50), groups[static_cast<std::size_t> (inlineGroup)].title.toUpperCase() });
                for (auto& b : buttons)
                    if (b.full && b.group == inlineGroup)
                    {
                        const int w = buttonWidth (*b.widget);
                        const bool fits = topRow.getWidth() >= w;
                        b.widget->setVisible (fits);
                        if (fits)
                        {
                            b.widget->setBounds (topRow.removeFromLeft (w).withSizeKeepingCentre (w, 22));
                            topRow.removeFromLeft (4);
                        }
                    }
            }
            bounds.removeFromTop (6);
            viewport.setBounds (bounds);
            layoutExpanded (viewport.getMaximumVisibleWidth());
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        for (const auto& title : titleAreas)
            g.drawText (title.second, title.first, juce::Justification::centredLeft, true);
    }

private:
    struct Button { std::unique_ptr<juce::TextButton> widget; int group = 0; bool full = false; };
    struct FullContent final : juce::Component
    {
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> titles;
        juce::Colour dim, surface;
        std::vector<juce::Rectangle<int>> cards;
        void paint (juce::Graphics& g) override
        {
            for (const auto& card : cards)
            {
                g.setColour (surface.withAlpha (0.45f));
                g.fillRoundedRectangle (card.toFloat(), 5.0f);
                g.setColour (dim.withAlpha (0.22f));
                g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 5.0f, 1.0f);
            }
            g.setColour (dim);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            for (const auto& title : titles)
                g.drawText (title.second, title.first, juce::Justification::centredLeft, true);
        }
    } content;

    void addItem (const Item& item, int group, bool full)
    {
        auto button = std::make_unique<juce::TextButton> (juce::String::fromUTF8 (item.label.c_str()) + "  " + juce::String (item.count));
        button->setColour (juce::TextButton::buttonColourId, surface);
        button->setColour (juce::TextButton::buttonOnColourId, accent);
        button->setColour (juce::TextButton::textColourOffId, text);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        button->setToggleState (item.selected, juce::dontSendNotification);
        button->setEnabled (item.count > 0 || item.selected);
        button->setTooltip ("Filter by " + juce::String::fromUTF8 (item.label.c_str()));
        const auto key = item.key;
        button->onClick = [safe = juce::Component::SafePointer<ExploreFilters> (this), key]
        {
            // Rebuilding the panel may destroy this button; defer until its click has returned.
            juce::MessageManager::callAsync ([safe, key] { if (safe != nullptr && safe->onToggle) safe->onToggle (key); });
        };
        auto* raw = button.get();
        if (full && group != inlineGroup) content.addAndMakeVisible (raw); else addAndMakeVisible (raw);
        buttons.push_back ({ std::move (button), group, full });
    }

    void rebuildButtons()
    {
        buttons.clear();
        const auto query = search.getText().trim();
        for (int group = 0; group < static_cast<int> (groups.size()); ++group)
        {
            auto items = groups[static_cast<std::size_t> (group)].items;
            std::stable_sort (items.begin(), items.end(), [] (const Item& a, const Item& b) { return a.selected && ! b.selected; });
            for (const auto& item : items)
            {
                addItem (item, group, false);
                if (item.selected || query.isEmpty() || juce::String::fromUTF8 (item.label.c_str()).containsIgnoreCase (query))
                    addItem (item, group, true);
            }
        }
    }

    static int buttonWidth (const juce::TextButton& button)
    {
        return juce::jlimit (55, 180, juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (12.0f)), button.getButtonText())) + 24);
    }

    void layoutCompact (juce::Rectangle<int> area)
    {
        titleAreas.clear();
        for (auto& b : moreButtons) b.setVisible (false);
        for (auto& b : buttons) if (! b.full) b.widget->setVisible (false);
        for (int group : compactGroups)
        {
            if (group >= static_cast<int> (groups.size()) || group >= static_cast<int> (moreButtons.size())) continue;
            auto row = area.removeFromTop (27);
            titleAreas.push_back ({ row.removeFromLeft (82), groups[static_cast<std::size_t> (group)].title.toUpperCase() });
            std::vector<Button*> items;
            for (auto& b : buttons) if (! b.full && b.group == group) items.push_back (&b);
            int selected = 0, selectedWidth = 0;
            for (auto* b : items) if (b->widget->getToggleState()) { ++selected; selectedWidth += buttonWidth (*b->widget) + 4; }
            const int available = row.getWidth();
            const bool reserveMore = selected < static_cast<int> (items.size());
            const int selectedSpace = juce::jmax (0, available - (reserveMore ? 74 : 0));
            int x = row.getX(), shown = 0;
            for (auto* b : items)
            {
                int width = buttonWidth (*b->widget);
                if (b->widget->getToggleState() && selectedWidth > selectedSpace && selectedWidth > 0)
                    width = juce::jmax (1, (width + 4) * selectedSpace / selectedWidth - 4);
                if (! b->widget->getToggleState() && x + width + 74 > row.getRight()) break;
                b->widget->setBounds (x, row.getY(), width, 22);
                b->widget->setVisible (true);
                x += width + 4;
                ++shown;
            }
            if (shown < static_cast<int> (items.size()))
            {
                auto& more = moreButtons[static_cast<std::size_t> (group)];
                more.setButtonText ("+" + juce::String (static_cast<int> (items.size()) - shown) + " more");
                more.setBounds (x, row.getY(), juce::jmin (70, row.getRight() - x), 22);
                more.setVisible (true);
            }
        }
    }

    /** The cards (every group but the inline one) in rows of up to three; returns the height they need. With `place` it also sets the buttons,
        the titles and the card frames. */
    int layoutCards (int width, bool place)
    {
        if (place) { content.titles.clear(); content.cards.clear(); content.dim = dim; content.surface = surface; }
        std::vector<int> cards;
        for (int group = 0; group < static_cast<int> (groups.size()); ++group)
            if (group != inlineGroup) cards.push_back (group);
        const int columns = juce::jmax (1, juce::jmin (3, static_cast<int> (cards.size())));
        const int columnWidth = juce::jmax (1, width / columns);
        int top = 0;
        for (int start = 0; start < static_cast<int> (cards.size()); start += columns)
        {
            int rowHeight = 0;
            for (int i = start; i < juce::jmin (start + columns, static_cast<int> (cards.size())); ++i)
            {
                const int column = i - start, group = cards[static_cast<std::size_t> (i)];
                const int left = column * columnWidth + 12, right = (column + 1) * columnWidth - 12;
                if (place) content.titles.push_back ({ { left, top + 5, right - left, 22 }, groups[static_cast<std::size_t> (group)].title.toUpperCase() });
                int x = left, y = top + 30;
                for (auto& b : buttons)
                {
                    if (! b.full || b.group != group) continue;
                    const int w = juce::jmin (buttonWidth (*b.widget), juce::jmax (1, right - left));
                    if (x + w > right && x > left) { x = left; y += 26; }
                    if (place) b.widget->setBounds (x, y, w, 22);
                    x += w + 4;
                }
                if (place) content.cards.push_back ({ left - 8, top, right - left + 16, y - top + 30 });
                rowHeight = juce::jmax (rowHeight, y + 30 - top);
            }
            top += rowHeight + 8;
        }
        return juce::jmax (0, top - 8);
    }

    void layoutExpanded (int width)
    {
        const int height = layoutCards (width, true);
        content.setSize (width, juce::jmax (viewport.getHeight(), height));
        content.repaint();
    }

    void refresh()
    {
        int active = 0;
        for (const auto& group : groups) for (const auto& item : group.items) active += item.selected ? 1 : 0;
        toggle.setButtonText (expanded ? "Close filters" : "Explore filters" + (active > 0 ? " (" + juce::String (active) + ")" : juce::String()));
        toggle.setColour (juce::TextButton::buttonColourId, active > 0 && ! expanded ? accent.withAlpha (0.35f) : surface);
        resized(); repaint();
    }
    juce::Colour accent, surface, text, dim;
    juce::TextButton toggle;
    std::array<juce::TextButton, 8> moreButtons;
    std::vector<int> compactGroups { 0, 2 };
    int inlineGroup = 3; // the group shown in the row of the filter search (one that is short: Tempo); -1 = none
    juce::TextButton clearSearch;
    juce::TextEditor search;
    juce::Viewport viewport;
    std::vector<Group> groups;
    std::vector<Button> buttons;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> titleAreas;
    bool expanded = false;
};
} // namespace trado::ui
