#pragma once

// The X/Y pad of the Generate panel: X is complexity (Simple to Complex), Y is intensity and tension (Soft to Hard), both 0-100. Since C64
// it is the pad Trado's Drummer draws too (common/PanelWidgets.h); this only keeps Casal's whole numbers. Dragging moves the point; the generator
// runs when the mouse is released (so the pattern is not rewritten on every pixel). Message thread only.
#include "PanelWidgets.h"
#include "SharedIcons.h"

#include <functional>

namespace casal::ui
{
/** The Reroll button of the Generate panel: the dice and the word, on the raised colour of the shared widgets, so it reads as a
    button that does something (another seed of the same style) and not as a lane's dice. */
class RerollButton : public juce::Button
{
public:
    RerollButton() : juce::Button ("Reroll") {}

    void setFilled (bool on) { filled = on; repaint(); }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto& pal = trado::ui::palette();
        const auto r = getLocalBounds().toFloat();
        g.setColour ((filled ? pal.accent : pal.panelRaised).brighter (down ? 0.12f : over ? 0.07f : 0.0f));
        g.fillRoundedRectangle (r, 5.0f);

        const auto textColour = filled ? pal.background : pal.text;
        icons->draw (g, shared_icons::Id::dice, juce::Rectangle<float> (r.getX() + 8.0f, r.getCentreY() - 9.0f, 18.0f, 18.0f), textColour); // Trado's dice
        g.setColour (textColour);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("Reroll", getLocalBounds().withTrimmedLeft (32), juce::Justification::centredLeft);
    }

private:
    bool filled = false;
    juce::SharedResourcePointer<shared_icons::IconStore> icons;
};

class GeneratePad : public trado::ui::PadView
{
public:
    std::function<void()> onRelease;

    GeneratePad()
    {
        setTooltip ("Simple to Complex (left to right): how many notes. Soft to Hard (bottom to top): how loud and how tense. Drag, then let go to generate.");
        onEnd = [this] { if (onRelease) onRelease(); };
    }

    int getX() const { return (int) std::lround (getPos().x * 100.0); }
    int getY() const { return (int) std::lround (getPos().y * 100.0); }
    void setPoint (int newX, int newY) { setPos ({ juce::jlimit (0, 100, newX) / 100.0, juce::jlimit (0, 100, newY) / 100.0 }); }
};
} // namespace casal::ui
