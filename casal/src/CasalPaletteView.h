#pragma once

// The Chord Palette of the Harmony block: three tabs of cards (Degrees | Borrowed | Ideas). A press plays the card's chord and picks it; the two
// buttons at the top say what they would do with it ("Add Bb after Eb", "Replace Eb with Bb"). A double click adds it and Alt+click replaces the
// chosen chord, without the buttons. Every card of a tab is shown: they share the width.
#include "CasalHarmonyWidgets.h"
#include "CasalMidiBind.h"
#include "CasalPalette.h"

#include <algorithm>
#include <array>
#include <functional>
#include <vector>

namespace casal::ui
{

class PaletteView : public juce::Component
{
public:
    static constexpr int kHeaderHeight = 24, kCardHeight = 56;
    static constexpr int kHeight = kHeaderHeight + 6 + kCardHeight;

    PaletteView()
    {
        addButton.setTooltip ("Add the card's chord after the chosen one, with the default length. Also: double-click the card");
        replaceButton.setTooltip ("Put the card's chord in the place of the chosen one, which keeps its length. Also: Alt+click the card");
        addButton.onClick = [this] { if (const auto* card = pickedCard(); card != nullptr && onAdd) onAdd (palette::Card (*card)); };
        replaceButton.onClick = [this] { if (const auto* card = pickedCard(); card != nullptr && onReplace) onReplace (palette::Card (*card)); };
        addAndMakeVisible (addButton);
        addAndMakeVisible (replaceButton);
        updateButtons();
    }

    ~PaletteView() override { stopAudition(); }

    std::function<void (const palette::Card&)> onAuditionStart;
    std::function<void()> onAuditionStop;
    std::function<void (const palette::Card&)> onAdd, onReplace;
    std::function<void()> onTabChanged;

    palette::Tab activeTab() const noexcept { return tab; }
    const std::vector<palette::Card>& cards() const noexcept { return cardList; }

    /** The cards of the tab, and the name of the chosen chord of the lane, which the buttons say. */
    void setCards (std::vector<palette::Card> nextCards, const juce::String& chosenChord, bool roomForMore)
    {
        cardList = std::move (nextCards);
        chosen = chosenChord;
        canAdd = roomForMore;
        if (pickedCard() == nullptr)
            clearPick();
        updateButtons();
        repaint();
    }

    void clearPick()
    {
        pickDegree = pickQuality = -1;
        updateButtons();
        repaint();
    }

    void setShowBindKeys (bool on)
    {
        if (showBindKeys != on)
        {
            showBindKeys = on;
            repaint();
        }
    }

#if CASAL_UI_SNAPSHOT
    void setTabForSnapshot (palette::Tab next) { chooseTab (next); }
    juce::Rectangle<int> tabBoundsForSnapshot (int idx) const { return tabBounds (idx).toNearestInt(); }
    juce::Rectangle<float> cardBoundsForSnapshot (int cardIdx) const
    {
        return cardIdx >= 0 && cardIdx < (int) cardList.size() ? layoutOf().cards[(size_t) cardIdx] : juce::Rectangle<float>();
    }
    void setHoverForSnapshot (int cardIdx, bool pressed = false)
    {
        hovered = cardIdx;
        if (pressed && cardIdx >= 0 && cardIdx < (int) cardList.size())
            pick (cardList[(size_t) cardIdx], cardIdx);
        repaint();
    }
    juce::String addTextForSnapshot() const { return addButton.isEnabled() ? addButton.getButtonText() : juce::String(); }
    juce::String replaceTextForSnapshot() const { return replaceButton.isEnabled() ? replaceButton.getButtonText() : juce::String(); }
    void addForSnapshot() { addButton.onClick(); }
    void replaceForSnapshot() { replaceButton.onClick(); }
#endif

    void resized() override { placeButtons(); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (captionColour());
        g.setFont (juce::FontOptions (11.2f, juce::Font::bold));
        g.drawText ("PALETTE", 0, 0, 56, kHeaderHeight, juce::Justification::centredLeft);

        const auto box = tabsBox();
        g.setColour (cellOff);
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (line);
        g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, 1.0f);
        for (int i = 0; i < palette::kNumTabs; ++i)
        {
            const bool on = (int) tab == i;
            const auto b = tabBounds (i);
            if (on)
            {
                g.setColour (accent);
                g.fillRoundedRectangle (b, 4.0f);
            }
            g.setColour (on ? bg : dim);
            g.setFont (juce::FontOptions (HarmonyButton::kFont, on ? juce::Font::bold : juce::Font::plain));
            g.drawText (palette::tabLabel ((palette::Tab) i), b.toNearestInt(), juce::Justification::centred, false);
        }
        const int hintLeft = (int) box.getRight() + 10;
        if (const int room = addButton.getX() - 8 - hintLeft; room >= 200)
        {
            g.setColour (dim);
            g.setFont (juce::FontOptions (HarmonyButton::kSmallFont));
            g.drawText ("Click a card to hear and choose it", hintLeft, 0, room, kHeaderHeight, juce::Justification::centredRight, true);
        }

        if (cardList.empty())
        {
            g.setColour (dim);
            g.setFont (juce::FontOptions (HarmonyButton::kFont));
            g.drawText ("No suggestions for this key", getLocalBounds().withTrimmedTop (kHeaderHeight + 6), juce::Justification::centred);
            return;
        }
        const auto layout = layoutOf();
        for (const auto& title : layout.titles)
        {
            g.setColour (dim);
            g.setFont (juce::FontOptions (11.8f));
            g.drawFittedText (title.text, title.box, juce::Justification::centredLeft, 3, 0.85f);
        }
        for (int i = 0; i < (int) cardList.size(); ++i)
            paintCard (g, layout.cards[(size_t) i], cardList[(size_t) i], i);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (const int idx = hitCard (e.position); idx != hovered)
        {
            hovered = idx;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        for (int i = 0; i < palette::kNumTabs; ++i)
            if (tabBounds (i).contains (e.position))
                return chooseTab ((palette::Tab) i);
        const int idx = hitCard (e.position);
        if (idx < 0)
            return;
        const auto card = cardList[(size_t) idx]; // a copy: replacing the chord makes the cards again
        sounding = true;
        if (onAuditionStart)
            onAuditionStart (card);
        if (e.mods.isAltDown())
        {
            if (onReplace)
                onReplace (card);
        }
        else
            pick (card, idx);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown())
            return;
        if (const int idx = hitCard (e.position); idx >= 0 && canAdd && onAdd)
            onAdd (palette::Card (cardList[(size_t) idx]));
    }

    void mouseUp (const juce::MouseEvent&) override { stopAudition(); }

private:
    struct Title { juce::String text; juce::Rectangle<int> box; };
    struct Layout
    {
        std::vector<juce::Rectangle<float>> cards;
        std::vector<Title> titles;
    };

    static juce::Colour captionColour() { return dim.brighter (0.12f); }

    juce::Rectangle<float> tabsBox() const { return { 60.0f, 0.0f, 76.0f * (float) palette::kNumTabs + 4.0f, (float) kHeaderHeight }; }
    juce::Rectangle<float> tabBounds (int i) const { return tabsBox().reduced (2.0f).withWidth (76.0f).translated (76.0f * (float) i, 0.0f); }

    void chooseTab (palette::Tab next)
    {
        if (tab == next)
            return;
        tab = next;
        clearPick();
        if (onTabChanged)
            onTabChanged();
        repaint();
    }

    // The cards of a group share a heading at their left; every card of the tab has the same width.
    Layout layoutOf() const
    {
        Layout out;
        const int n = (int) cardList.size();
        if (n == 0)
            return out;
        int groups = 1, headed = cardList[0].group.empty() ? 0 : 1;
        for (int i = 1; i < n; ++i)
            if (cardList[(size_t) i].group != cardList[(size_t) i - 1].group)
                ++groups, ++headed;
        const float titleW = 58.0f, gap = 5.0f, groupGap = 10.0f;
        const float w = ((float) getWidth() - titleW * (float) headed - gap * (float) (n - 1) - groupGap * (float) (groups - 1)) / (float) n;
        float x = 0.0f;
        const float y = (float) (kHeaderHeight + 6);
        for (int i = 0; i < n; ++i)
        {
            const bool first = i == 0 || cardList[(size_t) i].group != cardList[(size_t) i - 1].group;
            if (first && i > 0)
                x += groupGap;
            if (first && ! cardList[(size_t) i].group.empty())
            {
                out.titles.push_back ({ juce::String::fromUTF8 (cardList[(size_t) i].group.c_str()), juce::Rectangle<float> (x, y, titleW - 4.0f, (float) kCardHeight).toNearestInt() });
                x += titleW;
            }
            out.cards.push_back ({ x, y, w, (float) kCardHeight });
            x += w + gap;
        }
        return out;
    }

    int hitCard (juce::Point<float> pos) const
    {
        const auto layout = layoutOf();
        for (int i = 0; i < (int) layout.cards.size(); ++i)
            if (layout.cards[(size_t) i].contains (pos))
                return i;
        return -1;
    }

    bool isPicked (const palette::Card& c) const { return c.degree == pickDegree && c.quality == pickQuality; }

    const palette::Card* pickedCard() const
    {
        for (const auto& c : cardList)
            if (isPicked (c))
                return &c;
        return nullptr;
    }

    void pick (const palette::Card& card, int index)
    {
        pickDegree = card.degree;
        pickQuality = card.quality;
        pickIndex = index;
        updateButtons();
        repaint();
    }

    void stopAudition()
    {
        if (! sounding)
            return;
        sounding = false;
        if (onAuditionStop)
            onAuditionStop();
    }

    void updateButtons()
    {
        const auto* card = pickedCard();
        const auto name = card != nullptr ? juce::String::fromUTF8 (card->name.c_str()) : juce::String();
        addButton.setButtonText (card != nullptr ? "Add " + name + " after " + chosen : "Add after " + chosen);
        replaceButton.setButtonText (card != nullptr ? "Replace " + chosen + " with " + name : "Replace " + chosen);
        addButton.setEnabled (card != nullptr && canAdd);
        replaceButton.setEnabled (card != nullptr);
        addButton.setLook (card != nullptr && canAdd ? HarmonyButton::Look::filled : HarmonyButton::Look::plain);
        placeButtons();
    }

    void placeButtons()
    {
        auto top = getLocalBounds().removeFromTop (kHeaderHeight);
        replaceButton.setBounds (top.removeFromRight (std::max (148, replaceButton.idealWidth (9))));
        top.removeFromRight (4);
        addButton.setBounds (top.removeFromRight (std::max (148, addButton.idealWidth (9))));
        repaint (getLocalBounds().removeFromTop (kHeaderHeight));
    }

    void paintCard (juce::Graphics& g, juce::Rectangle<float> b, const palette::Card& card, int index) const
    {
        const bool picked = isPicked (card) && (pickIndex == index || ! pickIndexHolds());
        g.setColour (picked ? juce::Colour (0xff343b4b) : index == hovered ? cell.brighter (0.06f) : cell);
        g.fillRoundedRectangle (b, 5.0f);
        g.setColour (card.borrowed ? accent : melodyA.withAlpha (0.5f));
        g.fillRoundedRectangle (b.withWidth (3.0f), 1.5f);
        g.setColour (picked ? ink : line);
        g.drawRoundedRectangle (b.reduced (picked ? 1.0f : 0.5f), 5.0f, picked ? 2.0f : 1.0f);

        auto text = b.withTrimmedLeft (9.0f).withTrimmedRight (5.0f).reduced (0.0f, 4.0f);
        auto top = text.removeFromTop (17.0f);
        if (card.current)
        {
            g.setColour (accent);
            g.setFont (juce::FontOptions (10.6f, juce::Font::bold));
            g.drawText ("now", top.removeFromRight (24.0f).toNearestInt(), juce::Justification::centredRight, false);
        }
        const bool key = showBindKeys && index < kMaxBindPads;
        const juce::Font romanFont (juce::FontOptions (14.0f, juce::Font::bold));
        const auto roman = juce::String::fromUTF8 (card.roman.c_str());
        const float romanW = std::min (juce::GlyphArrangement::getStringWidth (romanFont, roman) + 1.0f, top.getWidth() - (key ? 18.0f : 0.0f));
        g.setColour (ink);
        g.setFont (romanFont);
        g.drawFittedText (roman, top.removeFromLeft (romanW).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
        if (key)
        {
            char keyName[8] {};
            formatWhiteKeyLabel (index, keyName);
            g.setColour (accent);
            g.setFont (juce::FontOptions (10.6f, juce::Font::bold));
            g.drawText (keyName, top.withTrimmedLeft (top.getWidth() > 24.0f ? 5.0f : 1.0f).toNearestInt(), juce::Justification::centredLeft, false);
        }
        g.setColour (melodyA);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawFittedText (juce::String::fromUTF8 (card.name.c_str()), text.removeFromTop (16.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.2f));
        g.drawFittedText (juce::String::fromUTF8 (card.hint.c_str()), text.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
    }

    // The card clicked is the one marked, although the same chord can be in two groups; when the cards change under it, any that is that chord.
    bool pickIndexHolds() const { return pickIndex >= 0 && pickIndex < (int) cardList.size() && isPicked (cardList[(size_t) pickIndex]); }

    palette::Tab tab = palette::Tab::Degrees;
    std::vector<palette::Card> cardList;
    juce::String chosen;
    bool canAdd = true;
    HarmonyButton addButton, replaceButton;
    int hovered = -1, pickIndex = -1, pickDegree = -1, pickQuality = -1;
    bool sounding = false, showBindKeys = false;
};

} // namespace casal::ui
