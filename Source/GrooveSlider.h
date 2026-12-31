#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace trado::ui
{
/** A groove slider. JUCE reports every wheel or trackpad event as a drag of its own: continuesScroll() is true inside the events that follow
    another one closely, so the whole scroll becomes one undo step (GrooveGesture::end). */
class GrooveSlider final : public juce::Slider
{
public:
    using juce::Slider::Slider;
    static constexpr int kScrollGapMs = 500;

    void mouseDown (const juce::MouseEvent& e) override
    {
        lastScroll = {};
        juce::Slider::mouseDown (e);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        continuing = (e.eventTime - lastScroll).inMilliseconds() < kScrollGapMs;
        lastScroll = e.eventTime;
        juce::Slider::mouseWheelMove (e, wheel);
        continuing = false;
    }

    bool continuesScroll() const noexcept { return continuing; }

private:
    juce::Time lastScroll;
    bool continuing = false;
};
} // namespace trado::ui
