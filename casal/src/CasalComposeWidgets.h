#pragma once

// Compose tabs, Live phrase readouts and the editable Synth / CC rows (W5.4).
// Message thread only.
#include "CasalCcNames.h"
#include "CasalLookAndFeel.h"
#include "CasalPattern.h"

#include <array>
#include <functional>
#include <string>

namespace casal::ui
{
enum class ComposeTab { Voice = 0, Synth = 1 };

class ComposeTransportPill : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    ComposeTransportPill()
    {
        setTooltip ("Transport & MIDI Out status. Casal emits MIDI notes and CC when the DAW transport plays (or on input notes in MIDI advance modes).");
    }

    void setStatus (bool playingNow, const juce::String& chordText, int stepOneBased, int totalSteps, int channel, const juce::String& synthName)
    {
        juce::String nextText;
        if (playingNow)
        {
            nextText = (chordText.isNotEmpty() ? chordText + juce::String::fromUTF8 (" \xc2\xb7 ") : juce::String())
                     + "Step " + juce::String (stepOneBased) + "/" + juce::String (totalSteps);
        }
        else
        {
            nextText = "Press Play in DAW";
        }
        const juce::String nextSub = synthName.isNotEmpty()
            ? synthName + " (Ch " + juce::String (channel) + ")"
            : "MIDI Ch " + juce::String (channel);
        if (playing != playingNow || text != nextText || subText != nextSub)
        {
            playing = playingNow;
            text = nextText;
            subText = nextSub;
            setTooltip ("Transport & MIDI Out (" + subText + ").");
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        auto in = r.reduced (0.0f, 0.0f);
        const auto dot = in.removeFromLeft (7.0f).withSizeKeepingCentre (7.0f, 7.0f);
        g.setColour (playing ? melodyA : juce::Colour (0xffd6a656));
        g.fillEllipse (dot);
        in.removeFromLeft (6.0f);

        g.setColour (playing ? ink : dim);
        g.setFont (juce::FontOptions (11.5f, playing ? juce::Font::bold : juce::Font::plain));
        g.drawText (text + juce::String::fromUTF8 (" \xc2\xb7 ") + subText, in, juce::Justification::centredLeft, true);
    }

private:
    bool playing = false;
    juce::String text { "Press Play in DAW" };
    juce::String subText { "MIDI Ch 1" };
};

class ComposeInspectorTabs : public juce::Component
{
public:
    std::function<void (ComposeTab)> onSelect;

    void setActiveTab (ComposeTab t)
    {
        if (tab != t)
        {
            tab = t;
            repaint();
        }
    }

    ComposeTab activeTab() const noexcept { return tab; }

    void setCcCount (int n) { if (ccCount != n) { ccCount = n; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (cellOff);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

        const juce::String labels[2] = { "VOICE", juce::String::fromUTF8 ("SYNTH \xc2\xb7 CC") + (ccCount > 0 ? juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (ccCount) : juce::String()) };
        for (int i = 0; i < 2; ++i)
        {
            const auto b = tabBounds (i).toFloat().reduced (2.0f);
            const bool active = ((int) tab == i);
            const bool over = (hoverIndex == i);
            if (active)
            {
                g.setColour (rhythm);
                g.fillRoundedRectangle (b, 4.5f);
            }
            else if (over)
            {
                g.setColour (cell.withAlpha (0.45f));
                g.fillRoundedRectangle (b, 4.5f);
            }

            g.setColour (active ? bg : over ? ink : dim);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (labels[i], b, juce::Justification::centred, false);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int idx = indexAt (e.position);
        if (idx != hoverIndex)
        {
            hoverIndex = idx;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hoverIndex >= 0)
        {
            hoverIndex = -1;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int idx = indexAt (e.position);
        if (idx < 0)
            return;
        const auto next = static_cast<ComposeTab> (idx);
        if (tab != next)
        {
            tab = next;
            repaint();
            if (onSelect)
                onSelect (tab);
        }
    }

private:
    juce::Rectangle<int> tabBounds (int i) const
    {
        const int w = getWidth();
        const int x0 = (w * i) / 2;
        const int x1 = (w * (i + 1)) / 2;
        return { x0, 0, x1 - x0, getHeight() };
    }

    int indexAt (juce::Point<float> p) const
    {
        for (int i = 0; i < 2; ++i)
            if (tabBounds (i).toFloat().contains (p))
                return i;
        return -1;
    }

    ComposeTab tab = ComposeTab::Voice;
    int ccCount = 0;
    int hoverIndex = -1;
};

class ComposeCycleCard : public juce::Button
{
public:
    ComposeCycleCard() : juce::Button ("Cycle")
    {
        setTooltip ("How often all active lanes and chords line up again. Click for full per-lane alignment details.");
    }

    void setSummary (const juce::String& mainText, const juce::String& detailText)
    {
        if (main != mainText || detail != detailText)
        {
            main = mainText;
            detail = detailText;
            setTooltip ("Cycle " + main + ". " + detail + ". Click for full per-lane alignment details.");
            repaint();
        }
    }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (cell.brighter (down ? 0.12f : over ? 0.07f : 0.0f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (over ? rhythm.withAlpha (0.6f) : line);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        g.setColour (rhythm);
        g.setFont (juce::FontOptions (9.5f));
        g.drawText ((getWidth() < 100 ? main : detail + juce::String::fromUTF8 (" \xe2\x86\x92 cycle ") + main) + juce::String::fromUTF8 (" \xe2\x80\xba"),
                    getLocalBounds().reduced (6, 0), juce::Justification::centredLeft, true);
    }

private:
    juce::String main { "1 bar" }, detail { "16 steps" };
};

class ComposeCcRow : public juce::Component
{
public:
    std::function<void (bool on)> onToggle;
    std::function<void()> onOpenMenu;
    std::function<void()> onEdited;

    ComposeCcRow (PatternBank& b, int laneIndex) : bank (b), lane (laneIndex)
    {
        toggle.setClickingTogglesState (true);
        toggle.setColour (juce::TextButton::buttonColourId, cellOff);
        toggle.setColour (juce::TextButton::buttonOnColourId, melodyB);
        toggle.setColour (juce::TextButton::textColourOffId, dim);
        toggle.setColour (juce::TextButton::textColourOnId, bg);
        toggle.setTooltip ("Enable or mute this CC lane. Muted lanes send nothing.");
        toggle.onClick = [this]
        {
            if (onToggle)
                onToggle (toggle.getToggleState());
            syncFromBank (lastProfile, lastStep);
        };
        addAndMakeVisible (toggle);

        controllerButton.setColour (juce::TextButton::buttonColourId, cell);
        controllerButton.setColour (juce::TextButton::textColourOffId, ink);
        controllerButton.setTooltip ("Choose which MIDI CC number this lane controls.");
        controllerButton.onClick = [this]
        {
            if (onOpenMenu)
                onOpenMenu();
        };
        addAndMakeVisible (controllerButton);
    }

    void syncFromBank (const synth::Profile* profile, long long globalStep)
    {
        const auto& pat = bank.current();
        const bool on = pat.laneOn (lane);
        const int cc = pat.ccNumber (lane);
        const int len = pat.length (lane);
        const int play = globalStep < 0 ? -1 : laneStepIndex (pat, lane, globalStep);

        uint64_t sig = 1469598103934665603ull;
        const auto mix = [&sig] (int v) { sig = (sig ^ (uint64_t) (v + 1)) * 1099511628211ull; };
        mix (on ? 1 : 0);
        mix (cc);
        mix (len);
        mix (play);
        for (int i = 0; i < len; ++i)
            mix (pat.step (lane, i));

        if (sig == lastSig && profile == lastProfile)
            return;

        lastSig = sig;
        lastProfile = profile;
        lastStep = globalStep;
        playPos = play;
        laneLength = len;
        laneEnabled = on;
        ccNumber = cc;
        for (int i = 0; i < kMaxSteps; ++i)
            values[(size_t) i] = pat.step (lane, i);

        toggle.setToggleState (on, juce::dontSendNotification);
        toggle.setButtonText (on ? "On" : "Off");

        const auto labelText = juce::String::fromUTF8 (ccnames::label (profile, cc).c_str());
        controllerButton.setButtonText (labelText);
        controllerButton.setTooltip (labelText + " (click to change CC number)");
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        toggle.setBounds (r.removeFromLeft (38).reduced (0, 6));
        r.removeFromLeft (6);
        controllerButton.setBounds (r.removeFromLeft (150).reduced (0, 6));
        r.removeFromLeft (6);
        stepsLabelBox = r.removeFromRight (36);
        stripBox = r.reduced (0, 3);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (panel.brighter (0.04f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        g.setColour (line);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);

        g.setColour (dim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText (juce::String (laneLength) + " st", stepsLabelBox, juce::Justification::centred, false);

        if (stripBox.getWidth() < 20 || stripBox.getHeight() < 10)
            return;

        const bool active = laneEnabled && ccNumber != kCcOff;
        const float cellW = (float) stripBox.getWidth() / (float) std::max (laneLength, 1);
        for (int i = 0; i < laneLength; ++i)
        {
            const auto cellRect = juce::Rectangle<float> ((float) stripBox.getX() + cellW * (float) i + 1.0f,
                                                        (float) stripBox.getY(),
                                                        std::max (2.0f, cellW - 2.0f),
                                                        (float) stripBox.getHeight());
            g.setColour (active ? cell : cellOff);
            g.fillRoundedRectangle (cellRect, 2.5f);

            const float frac = (float) values[(size_t) i] / 127.0f;
            if (frac > 0.0f)
            {
                const float barH = std::max (2.0f, cellRect.getHeight() * frac);
                g.setColour (melodyB.withAlpha (active ? 0.88f : 0.28f));
                g.fillRoundedRectangle (cellRect.withTop (cellRect.getBottom() - barH), 2.5f);
            }

            if (i == playPos && active)
            {
                g.setColour (ink);
                g.drawRoundedRectangle (cellRect, 2.5f, 1.1f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (stripBox.contains (e.getPosition()))
        {
            dragging = true;
            paintStepAt (e.position);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging)
            paintStepAt (e.position);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
    }

private:
    void paintStepAt (juce::Point<float> p)
    {
        if (stripBox.isEmpty() || laneLength <= 0)
            return;
        const int step = std::clamp ((int) ((p.x - (float) stripBox.getX()) / (float) stripBox.getWidth() * (float) laneLength),
                                     0, laneLength - 1);
        const float normY = 1.0f - std::clamp ((p.y - (float) stripBox.getY()) / (float) stripBox.getHeight(), 0.0f, 1.0f);
        const int val = std::clamp ((int) std::lround (normY * 127.0f), 0, 127);

        auto& pat = bank.current();
        if (! pat.laneOn (lane) && onToggle)
            onToggle (true);
        pat.setStep (lane, step, val);
        if (onEdited)
            onEdited();
        syncFromBank (lastProfile, lastStep);
    }

    PatternBank& bank;
    int lane = Cc1;
    juce::TextButton toggle { "Off" }, controllerButton { "CC" };
    juce::Rectangle<int> stripBox, stepsLabelBox;
    const synth::Profile* lastProfile = nullptr;
    long long lastStep = -2;
    uint64_t lastSig = 0;
    int playPos = -1, laneLength = 16, ccNumber = 1;
    bool laneEnabled = false, dragging = false;
    std::array<int, kMaxSteps> values {};
};
} // namespace casal::ui
