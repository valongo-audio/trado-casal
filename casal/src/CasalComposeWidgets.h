#pragma once

// UI components for Casal's Compose "Studio Split" view (C146):
// - ComposeRoleChips: All / Chords / Arp / Bass / Melody / Pad filter chips wired to styleFilter
// - ComposeTransportPill: live transport & MIDI Out status pill in the Harmony strip
// - ComposeInspectorTabs: VOICE / GROOVE & CLOCK (with active dot) / SYNTH · CC tab bar
// - ComposeCycleCard: clickable cycle readout in GROOVE & CLOCK
// - ComposeCcRow: CC lane toggle, profile-named controller selector, and interactive step strip in SYNTH · CC
// Message thread only.
#include "CasalCcNames.h"
#include "CasalLookAndFeel.h"
#include "CasalPattern.h"

#include <array>
#include <functional>
#include <string>

namespace casal::ui
{
enum class ComposeTab { Voice = 0, Groove = 1, Synth = 2 };

class ComposeRoleChips : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    static constexpr int kCount = 6;
    std::function<void (const std::string& role)> onSelect;

    ComposeRoleChips()
    {
        setTooltip ("Filter styles by musical role (All, Chords, Arp, Bass, Melody, Pad). Syncs with Style < > stepping and the Style browser.");
    }

    void setSelectedRole (const std::string& role)
    {
        if (selectedRole != role)
        {
            selectedRole = role;
            repaint();
        }
    }

    const std::string& getSelectedRole() const noexcept { return selectedRole; }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < kCount; ++i)
        {
            const auto b = chipBounds (i).toFloat();
            const bool active = (selectedRole == kIds[i]);
            const bool over = (hoverIndex == i);
            g.setColour (active ? rhythm : over ? cell.brighter (0.14f) : cell);
            g.fillRoundedRectangle (b, 5.0f);
            if (! active)
            {
                g.setColour (line);
                g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, 1.0f);
            }
            g.setColour (active ? bg : over ? ink : dim);
            g.setFont (juce::FontOptions (11.5f, active ? juce::Font::bold : juce::Font::plain));
            g.drawText (kLabels[i], b, juce::Justification::centred, false);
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
        const std::string next = kIds[idx];
        if (selectedRole != next)
        {
            selectedRole = next;
            repaint();
            if (onSelect)
                onSelect (selectedRole);
        }
    }

private:
    static inline constexpr const char* kLabels[kCount] = { "All", "Chords", "Arp", "Bass", "Melody", "Pad" };
    static inline constexpr const char* kIds[kCount]    = { "", "chords", "arpeggio", "bass", "melody", "pad" };
    static inline constexpr int kWidths[kCount]         = { 42, 62, 46, 50, 62, 44 };
    static constexpr int kGap = 5;

    juce::Rectangle<int> chipBounds (int index) const
    {
        int x = 0;
        for (int i = 0; i < index; ++i)
            x += kWidths[i] + kGap;
        const int avail = std::max (0, getWidth() - x);
        return { x, 0, std::min (kWidths[index], avail), getHeight() };
    }

    int indexAt (juce::Point<float> p) const
    {
        for (int i = 0; i < kCount; ++i)
            if (chipBounds (i).toFloat().contains (p))
                return i;
        return -1;
    }

    std::string selectedRole;
    int hoverIndex = -1;
};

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
                     + "Step " + juce::String (stepOneBased) + "/" + juce::String (totalSteps)
                     + juce::String::fromUTF8 (" \xc2\xb7 MIDI Out");
        }
        else
        {
            nextText = juce::String::fromUTF8 ("Press Play in DAW \xc2\xb7 MIDI Out");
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
        g.setColour (cellOff);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (playing ? melodyA.withAlpha (0.55f) : line);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        auto in = r.reduced (8.0f, 0.0f);
        const auto dot = in.removeFromLeft (7.0f).withSizeKeepingCentre (7.0f, 7.0f);
        g.setColour (playing ? melodyA : juce::Colour (0xffd6a656));
        g.fillEllipse (dot);
        in.removeFromLeft (6.0f);

        g.setColour (playing ? ink : dim);
        g.setFont (juce::FontOptions (11.5f, playing ? juce::Font::bold : juce::Font::plain));
        g.drawText (text, in, juce::Justification::centredLeft, true);
    }

private:
    bool playing = false;
    juce::String text { juce::String::fromUTF8 ("Press Play in DAW \xc2\xb7 MIDI Out") };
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

    void setGrooveModified (bool on)
    {
        if (grooveModified != on)
        {
            grooveModified = on;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (cellOff);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

        const char* const labels[3] = { "VOICE", "GROOVE & CLOCK", "SYNTH \xc2\xb7 CC" };
        for (int i = 0; i < 3; ++i)
        {
            const auto b = tabBounds (i).toFloat().reduced (2.0f);
            const bool active = ((int) tab == i);
            const bool over = (hoverIndex == i);
            if (active)
            {
                g.setColour (cell);
                g.fillRoundedRectangle (b, 4.5f);
                g.setColour (rhythm);
                g.fillRect (b.getX() + 6.0f, b.getBottom() - 2.0f, std::max (0.0f, b.getWidth() - 12.0f), 2.0f);
            }
            else if (over)
            {
                g.setColour (cell.withAlpha (0.45f));
                g.fillRoundedRectangle (b, 4.5f);
            }

            const auto label = juce::String::fromUTF8 (labels[i]);
            g.setColour (active ? ink : over ? ink.withAlpha (0.85f) : dim);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            if (i == 1 && grooveModified)
            {
                const float textW = juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)), label);
                const float cx = b.getCentreX() + textW * 0.5f + 5.0f;
                g.drawText (label, b.translated (-4.0f, 0.0f), juce::Justification::centred, false);
                g.setColour (melodyA);
                g.fillEllipse (cx - 2.5f, b.getCentreY() - 2.5f, 5.0f, 5.0f);
            }
            else
            {
                g.drawText (label, b, juce::Justification::centred, false);
            }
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
        const int x0 = (w * i) / 3;
        const int x1 = (w * (i + 1)) / 3;
        return { x0, 0, x1 - x0, getHeight() };
    }

    int indexAt (juce::Point<float> p) const
    {
        for (int i = 0; i < 3; ++i)
            if (tabBounds (i).toFloat().contains (p))
                return i;
        return -1;
    }

    ComposeTab tab = ComposeTab::Voice;
    bool grooveModified = false;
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

        auto in = getLocalBounds().reduced (9, 0);
        g.setColour (accent);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (main, in.removeFromLeft (in.getWidth() / 2), juce::Justification::centredLeft, true);
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (detail, in, juce::Justification::centredRight, true);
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
