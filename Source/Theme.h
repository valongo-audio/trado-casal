#pragma once

#include "Icons.h"
#include "../common/MenuLook.h"

#include <functional>

namespace trado::theme
{

inline const juce::Colour background { 0xff17171b };
inline const juce::Colour panel { 0xff24242b };      // strips and idle buttons
inline const juce::Colour panelRaised { 0xff2f2f38 };
inline const juce::Colour text { 0xffe6e6ea };
inline const juce::Colour textDim { 0xff8d8d98 };
inline const juce::Colour accent { 0xffe8a33d };     // selected mode, focus
inline const juce::Colour muteOn { 0xffd9534f };
inline const juce::Colour soloOn { 0xff5cb85c };

/** Colours a horizontal slider with its value box on the right in the plugin's theme (accent track, raised value box). */
void styleSlider (juce::Slider&);

/** The colours of Trado's menus and dialog lists. */
inline const trado::ui::menus::Palette menuColours { juce::Colour (0xff1e1e24), juce::Colour (0xff474752), panelRaised, juce::Colour (0xff3a3a45),
                                                     text, textDim, accent, background };

/** Dark theme for the stock widgets (menus, combo box, labels, text buttons). */
class LookAndFeel : public trado::ui::menus::Look
{
public:
    LookAndFeel();
};

/** A flat button with an optional line icon and/or text. Toggle buttons light up in the accent colour
    (`onColour`); disabled buttons are drawn dimmed, which is how not-yet-functional controls look. */
class IconButton : public juce::Button
{
public:
    IconButton (icons::Cache&, IconId, juce::String label = {});

    void setIconColour (juce::Colour c) { if (c != iconColour) { iconColour = c; repaint(); } }
    /** Fill of the button when it is off (default: `panel`; use `panelRaised` on top of a panel). */
    void setOffColour (juce::Colour c) { if (c != offColour) { offColour = c; repaint(); } }
    void setLabel (juce::String l) { if (l != label) { label = std::move (l); repaint(); } } // timers call these on every tick

protected:
    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;

private:
    icons::Cache& cache;
    IconId icon;
    juce::String label;
    juce::Colour onColour { theme::accent };
    juce::Colour offColour { theme::panel };
    juce::Colour iconColour { theme::text };
};

/** Basic | Advanced: which face of a bottom panel is shown. A click on a half chooses it; the face changes, the panel keeps its height. */
class FaceSwitch : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    std::function<void (bool advanced)> onChange;

    void setAdvanced (bool on);
    bool isAdvanced() const noexcept { return advanced; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int kWidth = 156, kHeight = 20;

private:
    juce::Rectangle<float> half (bool advancedHalf) const;

    bool advanced = false;
};

} // namespace trado::theme
