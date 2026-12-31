#pragma once

// The Settings window of Casal, opened by the gear of the title bar (or File > Settings...): how this instance is played and routed, not the
// music: the MIDI output channel and what advances the steps, the recall of parts by MIDI, and the input notes (Transpose, Chord follow and their
// range). They stay with the instance (the project), not with the song. A layer over the editor in the frame the plugins share, like Trado's
// settings window. The controls belong to the editor, which keeps them in step with the state: the window only borrows them while it is open.
// Message thread only.
#include "CasalLookAndFeel.h"
#include "SharedIcons.h"
#include "WindowLayer.h"

#include <vector>

namespace casal::ui
{
/** The gear of the title bar: a ring with eight teeth. */
class GearButton : public juce::Button
{
public:
    GearButton() : juce::Button ("settings") { setTooltip ("Settings: MIDI output, recall of parts and input notes"); }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        g.setColour (down ? rhythm : over ? cell.brighter (0.15f) : cell);
        g.fillRoundedRectangle (r, 6.0f);
        icons->draw (g, shared_icons::Id::gear, r.reduced (3.0f), down ? bg : ink); // the same gear as Trado's
    }

private:
    juce::SharedResourcePointer<shared_icons::IconStore> icons;
};

// The layout of Trado's settings window: the label and a compact control on the left, grouped under small headings (MIDI OUT, MIDI IN, DISPLAY),
// and on the right the help of the row the pointer is over (the first one when it is over none): its name, its group and what it does.
class SettingsWindow : public trado::ui::WindowLayer
{
public:
    struct Item
    {
        juce::String heading; // a group title above this row ("" = none)
        juce::String label;
        juce::Component* control;
        juce::String hint;    // what the row does, in the help column; "" = none
    };

    explicit SettingsWindow (std::vector<Item> rows) : trado::ui::WindowLayer ("Settings", false), items (std::move (rows))
    {
        hasDetail = true;
        closeButton.setTooltip ("Close the window. Esc");
        closeButton.onClick = [this] { if (onClose) onClose(); };
        addTop (closeButton, 78, true);
        for (auto& i : items)
        {
            addAndMakeVisible (*i.control); // the controls are the editor's: borrowing them moves them here
            i.control->addMouseListener (this, true);
        }
        setHint ("These settings belong to this instance (the project), not to the song");
    }

    ~SettingsWindow() override
    {
        for (auto& i : items)
            i.control->removeMouseListener (this);
    }

    void mouseEnter (const juce::MouseEvent& e) override { pointAt (e.eventComponent); }
    void mouseMove (const juce::MouseEvent& e) override { pointAt (e.eventComponent); }

protected:
    static constexpr int kRowHeight = 34, kHeadingHeight = 28, kLabelWidth = 170, kColumnGap = 24;

    void layoutBody() override
    {
        const auto placed = place();
        for (size_t k = 0; k < items.size(); ++k)
        {
            auto row = placed[k].row;
            row.removeFromLeft (kLabelWidth);
            const bool slider = dynamic_cast<juce::Slider*> (items[k].control) != nullptr;
            items[k].control->setBounds (row.removeFromLeft (juce::jmin (slider ? 300 : 190, row.getWidth())).reduced (0, 5));
        }
    }

    void paintBody (juce::Graphics& g) override
    {
        const auto& pal = trado::ui::palette();
        const auto placed = place();
        juce::String group;
        for (size_t k = 0; k < items.size(); ++k)
        {
            const auto& i = items[k];
            if (i.heading.isNotEmpty())
            {
                group = i.heading;
                auto head = placed[k].heading;
                g.setColour (pal.textDim);
                g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText (i.heading, head.removeFromBottom (20), juce::Justification::bottomLeft);
            }
            auto row = placed[k].row;
            g.setColour (pal.text);
            g.setFont (juce::FontOptions (13.5f));
            g.drawText (i.label, row.removeFromLeft (kLabelWidth), juce::Justification::centredLeft);
        }

        // The help of the row under the pointer, in the detail column.
        group = {};
        const Item* shown = items.empty() ? nullptr : &items[0];
        for (size_t k = 0; k < items.size(); ++k)
        {
            if (items[k].heading.isNotEmpty())
                group = items[k].heading;
            if ((int) k == hot)
            {
                shown = &items[k];
                break;
            }
        }
        if (shown == nullptr)
            return;
        auto d = detailArea.reduced (16, 14);
        g.setColour (pal.text);
        g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        g.drawText (shown->label, d.removeFromTop (24), juce::Justification::centredLeft);
        g.setColour (pal.textDim);
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (groupOf (*shown), d.removeFromTop (22), juce::Justification::centredLeft);
        g.setColour (pal.text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText (shown->hint, d.toNearestInt(), juce::Justification::topLeft, 12);
    }

private:
    struct Placed
    {
        juce::Rectangle<int> heading, row; // the heading is empty for a row with no group title above it
    };

    // One column while every row fits; in a low window, two, broken before a group title so a group is never split.
    std::vector<Placed> place() const
    {
        const auto body = bodyArea.reduced (28, 12);
        const auto heightOf = [] (const Item& i) { return (i.heading.isNotEmpty() ? kHeadingHeight : 0) + kRowHeight; };
        int total = 0;
        for (const auto& i : items)
            total += heightOf (i);
        const bool two = total > body.getHeight();
        auto column = body;
        if (two)
            column.setWidth ((body.getWidth() - kColumnGap) / 2);

        std::vector<Placed> placed;
        bool second = false;
        int used = 0;
        for (const auto& i : items)
        {
            if (two && ! second && i.heading.isNotEmpty() && used >= total / 2)
            {
                second = true;
                column = body.withTrimmedLeft (column.getWidth() + kColumnGap);
            }
            used += heightOf (i);
            Placed p;
            if (i.heading.isNotEmpty())
                p.heading = column.removeFromTop (kHeadingHeight);
            p.row = column.removeFromTop (kRowHeight);
            placed.push_back (p);
        }
        return placed;
    }

    // The heading a row is under: the last one at or before it.
    juce::String groupOf (const Item& item) const
    {
        juce::String group;
        for (const auto& i : items)
        {
            if (i.heading.isNotEmpty())
                group = i.heading;
            if (&i == &item)
                break;
        }
        return group;
    }

    void pointAt (juce::Component* c)
    {
        for (size_t k = 0; k < items.size(); ++k)
            if (c == items[k].control || items[k].control->isParentOf (c))
            {
                if (hot != (int) k)
                {
                    hot = (int) k;
                    repaint (detailArea);
                }
                return;
            }
    }

    std::vector<Item> items;
    int hot = 0;
    juce::TextButton closeButton { "Close" };
};
} // namespace casal::ui
