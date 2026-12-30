#pragma once

// Collapsible Chord Palette drawer: sits between KEY and the CHORDS bar.
// 4 tabs (In key | Color | Borrowed | Next) with tactile chord pads:
// - Left-click press & hold: auditions the chord in Stop through the active Voice (release sends noteOff).
// - '+' corner button or double-click: appends the chord to the Chord lane.
// - Alt+click: replaces the currently selected chord block in the Chord lane.
#include "CasalLookAndFeel.h"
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
    static constexpr int kHeight = 98;
    static constexpr int kHeaderHeight = 26;
    static constexpr int kMaxVisibleCards = 12;

    PaletteView()
    {
        for (int i = 0; i < palette::kNumTabs; ++i)
        {
            auto& b = tabButtons[(size_t) i];
            b.setButtonText (palette::tabLabel (static_cast<palette::Tab> (i)));
            b.setClickingTogglesState (true);
            b.setRadioGroupId (7401);
            b.setColour (juce::TextButton::buttonColourId, cell);
            b.setColour (juce::TextButton::buttonOnColourId, accent);
            b.setColour (juce::TextButton::textColourOffId, dim);
            b.setColour (juce::TextButton::textColourOnId, bg);
            b.onClick = [this, i]
            {
                const auto next = static_cast<palette::Tab> (i);
                if (tab != next)
                {
                    tab = next;
                    scrollOffset = 0;
                    if (onTabChanged)
                        onTabChanged();
                }
            };
            addAndMakeVisible (b);
        }
        tabButtons[0].setToggleState (true, juce::dontSendNotification);

        prevBtn.setButtonText (juce::String::fromUTF8 ("\xe2\x97\x80"));
        nextBtn.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xb6"));
        for (auto* nav : { &prevBtn, &nextBtn })
        {
            nav->setColour (juce::TextButton::buttonColourId, cell);
            nav->setColour (juce::TextButton::textColourOffId, ink);
            addChildComponent (*nav);
        }
        prevBtn.onClick = [this] { scrollBy (-4); };
        nextBtn.onClick = [this] { scrollBy (+4); };
    }

    ~PaletteView() override
    {
        stopPressedAudition();
    }

    palette::Tab activeTab() const noexcept { return tab; }
    const std::vector<palette::Card>& cards() const noexcept { return cardList; }

#if CASAL_UI_SNAPSHOT
    void setTabForSnapshot (palette::Tab next)
    {
        const int idx = std::clamp (static_cast<int> (next), 0, palette::kNumTabs - 1);
        tabButtons[(size_t) idx].setToggleState (true, juce::dontSendNotification);
        if (tab != next)
        {
            tab = next;
            scrollOffset = 0;
            if (onTabChanged)
                onTabChanged();
        }
        repaint();
    }
    juce::Rectangle<int> tabBoundsForSnapshot (int idx) const
    {
        if (idx < 0 || idx >= palette::kNumTabs)
            return {};
        return tabButtons[(size_t) idx].getBounds();
    }
    juce::Rectangle<float> cardBoundsForSnapshot (int cardIdx) const
    {
        const int vis = visibleCount();
        const int end = std::min ((int) cardList.size(), scrollOffset + vis);
        if (cardIdx < scrollOffset || cardIdx >= end)
            return {};
        return cardBounds (cardIdx - scrollOffset, end - scrollOffset);
    }
    void setHoverForSnapshot (int cardIdx, bool pressed = false, bool onPlus = false)
    {
        hoveredIndex = cardIdx;
        hoveredPlus = onPlus;
        pressedIndex = pressed ? cardIdx : -1;
        pressedOnPlus = pressed && onPlus;
        repaint();
    }
#endif

    void setShowBindKeys (bool on)
    {
        if (showBindKeys != on)
        {
            showBindKeys = on;
            repaint();
        }
    }

    void setCards (std::vector<palette::Card> nextCards)
    {
        cardList = std::move (nextCards);
        const int maxOffset = std::max (0, (int) cardList.size() - visibleCount());
        scrollOffset = std::clamp (scrollOffset, 0, maxOffset);
        updateNavButtons();
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 5);
        auto top = r.removeFromTop (kHeaderHeight - 4);
        top.removeFromLeft (94); // aligns with the header column ("PALETTE")
        for (int i = 0; i < palette::kNumTabs; ++i)
        {
            tabButtons[(size_t) i].setBounds (top.removeFromLeft (78));
            top.removeFromLeft (4);
        }
        nextBtn.setBounds (top.removeFromRight (22));
        top.removeFromRight (4);
        prevBtn.setBounds (top.removeFromRight (22));
        top.removeFromRight (8);
        hintBox = top;
        updateNavButtons();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

        g.setColour (dim);
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ("PALETTE", 10, 6, 86, 18, juce::Justification::centredLeft);

        if (hintBox.getWidth() >= 180)
        {
            g.setColour (dim.withAlpha (0.85f));
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (juce::String::fromUTF8 ("Click: audition  \xc2\xb7  + / 2x click: add  \xc2\xb7  Alt+click: replace"),
                        hintBox, juce::Justification::centredRight, true);
        }

        const auto area = padsArea();
        if (cardList.empty())
        {
            g.setColour (dim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("No suggestions for this key", area, juce::Justification::centred);
            return;
        }

        const int vis = visibleCount();
        const int end = std::min ((int) cardList.size(), scrollOffset + vis);
        for (int i = scrollOffset; i < end; ++i)
        {
            const auto& card = cardList[(size_t) i];
            const auto b = cardBounds (i - scrollOffset, end - scrollOffset);
            const bool isPressed = (pressedIndex == i);
            const bool isHovered = (hoveredIndex == i);

            g.setColour (isPressed ? cell.brighter (0.18f) : (isHovered ? cell.brighter (0.08f) : cell));
            g.fillRoundedRectangle (b, 5.0f);

            // Left stripe: blue accent for borrowed/secondary, teal melodyA for diatonic.
            g.setColour (card.borrowed ? accent.withAlpha (0.85f) : melodyA.withAlpha (0.55f));
            g.fillRoundedRectangle (b.withWidth (3.0f), 1.5f);

            if (isPressed)
            {
                g.setColour (ink);
                g.drawRoundedRectangle (b.reduced (0.75f), 5.0f, 1.5f);
            }
            else if (card.current)
            {
                g.setColour (accent.withAlpha (0.75f));
                g.drawRoundedRectangle (b.reduced (0.75f), 5.0f, 1.2f);
            }
            else
            {
                g.setColour (line);
                g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);
            }

            // '+' quick-append pill in top-right corner.
            const auto plus = plusButtonBounds (b);
            const bool plusHot = (isHovered && hoveredPlus);
            g.setColour (plusHot ? accent : bg.withAlpha (0.65f));
            g.fillRoundedRectangle (plus, 3.5f);
            g.setColour (plusHot ? bg : ink);
            g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
            g.drawText ("+", plus.toNearestInt(), juce::Justification::centred, false);

            // Text: Roman numeral, chord name, short contextual hint.
            auto text = b.reduced (7.0f, 4.0f);
            auto topRow = text.removeFromTop (16.0f);
            topRow.removeFromRight (plus.getWidth() + 3.0f);
            g.setColour (ink);
            g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 (card.roman.c_str()), topRow.toNearestInt(), juce::Justification::centredLeft, true);

            auto midRow = text.removeFromTop (17.0f);
            g.setColour (card.borrowed ? accent : melodyA);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 (card.name.c_str()), midRow.toNearestInt(), juce::Justification::centredLeft, true);

            if (! card.hint.empty() && text.getHeight() >= 10.0f)
            {
                auto botRow = text;
                if (showBindKeys && i < kMaxBindPads)
                {
                    char keyBuf[8] {};
                    formatWhiteKeyLabel (i, keyBuf);
                    const auto keyBadge = botRow.removeFromRight (24.0f).withHeight (13.0f);
                    g.setColour (accent.withAlpha (0.22f));
                    g.fillRoundedRectangle (keyBadge, 3.0f);
                    g.setColour (accent);
                    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
                    g.drawText (keyBuf, keyBadge.toNearestInt(), juce::Justification::centred, false);
                    botRow.removeFromRight (2.0f);
                }
                g.setColour (dim);
                g.setFont (juce::FontOptions (9.5f));
                g.drawText (juce::String::fromUTF8 (card.hint.c_str()), botRow.toNearestInt(), juce::Justification::centredLeft, true);
            }
            else if (showBindKeys && i < kMaxBindPads && text.getHeight() >= 10.0f)
            {
                char keyBuf[8] {};
                formatWhiteKeyLabel (i, keyBuf);
                const auto keyBadge = text.removeFromRight (24.0f).withHeight (13.0f);
                g.setColour (accent.withAlpha (0.22f));
                g.fillRoundedRectangle (keyBadge, 3.0f);
                g.setColour (accent);
                g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
                g.drawText (keyBuf, keyBadge.toNearestInt(), juce::Justification::centred, false);
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        bool onPlus = false;
        const int idx = hitCard (e.position, onPlus);
        if (idx != hoveredIndex || onPlus != hoveredPlus)
        {
            hoveredIndex = idx;
            hoveredPlus = onPlus;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hoveredIndex >= 0)
        {
            hoveredIndex = -1;
            hoveredPlus = false;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        bool onPlus = false;
        const int idx = hitCard (e.position, onPlus);
        if (idx < 0 || idx >= (int) cardList.size())
            return;

        pressedIndex = idx;
        pressedOnPlus = onPlus;
        const auto card = cardList[(size_t) idx];
        if (onAuditionStart)
            onAuditionStart (card);
        if (onPlus)
        {
            if (onAppend)
                onAppend (card);
        }
        else if (e.mods.isAltDown())
        {
            if (onReplaceSelected)
                onReplaceSelected (card);
        }
        repaint();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown())
            return;
        bool onPlus = false;
        const int idx = hitCard (e.position, onPlus);
        if (idx < 0 || idx >= (int) cardList.size() || onPlus)
            return;
        if (onAppend)
            onAppend (cardList[(size_t) idx]);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        stopPressedAudition();
    }

    std::function<void (const palette::Card&)> onAuditionStart;
    std::function<void ()> onAuditionStop;
    std::function<void (const palette::Card&)> onAppend;
    std::function<void (const palette::Card&)> onReplaceSelected;
    std::function<void ()> onTabChanged;

private:
    void stopPressedAudition()
    {
        if (pressedIndex >= 0)
        {
            pressedIndex = -1;
            pressedOnPlus = false;
            if (onAuditionStop)
                onAuditionStop();
            repaint();
        }
    }

    juce::Rectangle<int> padsArea() const
    {
        return getLocalBounds().reduced (10, 6).withTrimmedTop (kHeaderHeight);
    }

    int visibleCount() const
    {
        const int w = std::max (1, padsArea().getWidth());
        return std::clamp (w / 92, 5, kMaxVisibleCards);
    }

    juce::Rectangle<float> cardBounds (int slot, int shownCount) const
    {
        const auto area = padsArea().toFloat();
        const int n = std::max (shownCount, 1);
        const float gap = 6.0f;
        const float maxCardW = 166.0f;
        const float w = std::min (maxCardW, (area.getWidth() - gap * (float) (n - 1)) / (float) n);
        return { area.getX() + (w + gap) * (float) slot, area.getY(), w, area.getHeight() };
    }

    static juce::Rectangle<float> plusButtonBounds (const juce::Rectangle<float>& card)
    {
        return { card.getRight() - 22.0f, card.getY() + 4.0f, 18.0f, 18.0f };
    }

    int hitCard (juce::Point<float> pos, bool& onPlus) const
    {
        onPlus = false;
        const int vis = visibleCount();
        const int end = std::min ((int) cardList.size(), scrollOffset + vis);
        for (int i = scrollOffset; i < end; ++i)
        {
            const auto b = cardBounds (i - scrollOffset, end - scrollOffset);
            if (b.contains (pos))
            {
                onPlus = plusButtonBounds (b).contains (pos);
                return i;
            }
        }
        return -1;
    }

    void scrollBy (int delta)
    {
        const int maxOffset = std::max (0, (int) cardList.size() - visibleCount());
        scrollOffset = std::clamp (scrollOffset + delta, 0, maxOffset);
        updateNavButtons();
        repaint();
    }

    void updateNavButtons()
    {
        const int vis = visibleCount();
        const bool scrollable = (int) cardList.size() > vis;
        prevBtn.setVisible (scrollable);
        nextBtn.setVisible (scrollable);
        prevBtn.setEnabled (scrollOffset > 0);
        nextBtn.setEnabled (scrollOffset + vis < (int) cardList.size());
    }

    palette::Tab tab = palette::Tab::InKey;
    std::array<juce::TextButton, palette::kNumTabs> tabButtons;
    juce::TextButton prevBtn, nextBtn;
    juce::Rectangle<int> hintBox;
    std::vector<palette::Card> cardList;
    int scrollOffset = 0;
    int hoveredIndex = -1;
    bool hoveredPlus = false;
    int pressedIndex = -1;
    bool pressedOnPlus = false;
    bool showBindKeys = false;
};

} // namespace casal::ui
