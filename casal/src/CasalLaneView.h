#pragma once

// One lane of the stack: header, step cells (bars; dots for the on/off lanes Gate and Hold; bars from the middle for
// the signed lanes Octave and Transpose), the lane's own length, a dice and a reset. Right-click (or Alt-click) a cell to lock it:
// a locked cell shows an amber dot and survives the dice and the reset.
#include "CasalCcNames.h"
#include "CasalHarmony.h"
#include "CasalLaneIndex.h"
#include "CasalLookAndFeel.h"
#include "CasalPattern.h"
#include "SharedIcons.h"

#include <functional>

namespace casal::ui
{
class DiceButton : public juce::Button
{
public:
    DiceButton() : juce::Button ("dice") { setTooltip ("Randomize this lane"); }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (down ? rhythm : over ? cell.brighter (0.15f) : cell);
        g.fillRoundedRectangle (r, 4.0f);
        icons->draw (g, shared_icons::Id::dice, r.reduced (2.0f), down ? bg : ink); // the same dice as Trado's
    }

private:
    juce::SharedResourcePointer<shared_icons::IconStore> icons;
};

// The label of a controller in a CC lane: "CC 74 · Space" with the active synth profile's names first, then the usual ones.
inline juce::String controllerLabel (const synth::Profile* profile, int number)
{
    return juce::String::fromUTF8 (ccnames::label (profile, number).c_str());
}

class ResetButton : public juce::Button
{
public:
    ResetButton() : juce::Button ("reset") { setTooltip ("Reset this lane (locked cells stay)"); }

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (down ? rhythm : over ? cell.brighter (0.15f) : cell);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (down ? bg : ink);
        // An open circular arrow: three quarters of a circle with an arrow head at its end.
        const auto c = r.getCentre();
        const float rad = r.getWidth() * 0.27f;
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, rad, rad, 0.0f, juce::MathConstants<float>::pi * 0.25f, juce::MathConstants<float>::pi * 1.75f, true);
        g.strokePath (arc, juce::PathStrokeType (1.6f));
        juce::Path head;
        const auto tip = juce::Point<float> (c.x + rad * std::sin (juce::MathConstants<float>::pi * 0.25f),
                                             c.y - rad * std::cos (juce::MathConstants<float>::pi * 0.25f));
        head.addTriangle (tip.x - 4.0f, tip.y - 2.0f, tip.x + 3.0f, tip.y - 3.0f, tip.x + 1.0f, tip.y + 4.0f);
        g.fillPath (head);
    }
};

// Undo and Redo of the title bar (↶ ↷, the icons Trado draws too). Not the circular arrow of the lane's Reset.
class HistoryButton : public juce::Button
{
public:
    explicit HistoryButton (bool isRedo) : juce::Button (isRedo ? "redo" : "undo"), redo (isRedo) {}

protected:
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (! isEnabled() ? cell.withAlpha (0.5f) : down ? rhythm : over ? cell.brighter (0.15f) : cell);
        g.fillRoundedRectangle (r, 5.0f);
        icons->draw (g, redo ? shared_icons::Id::redo : shared_icons::Id::undo, r.reduced (5.0f),
                     ! isEnabled() ? dim.withAlpha (0.5f) : down ? bg : ink);
    }

private:
    bool redo;
    juce::SharedResourcePointer<shared_icons::IconStore> icons;
};

// Two options side by side, the chosen one lit: Scale | Chord (how a pitch lane reads its value). A click on either half chooses it.
class SegmentedToggle : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onChoose; // 0 = left, 1 = right

    SegmentedToggle (juce::String left, juce::String right) : labels { std::move (left), std::move (right) } {}

    void setChosen (int index)
    {
        if (index != chosen)
        {
            chosen = index;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (cell);
        g.fillRoundedRectangle (r, 5.0f);
        for (int i = 0; i < 2; ++i)
        {
            auto half = r.withWidth (r.getWidth() * 0.5f).translated (r.getWidth() * 0.5f * (float) i, 0.0f).reduced (2.0f);
            if (i == chosen)
            {
                g.setColour (rhythm);
                g.fillRoundedRectangle (half, 4.0f);
            }
            g.setColour (i == chosen ? bg : dim);
            g.setFont (juce::FontOptions (12.5f, i == chosen ? juce::Font::bold : juce::Font::plain));
            g.drawText (labels[(size_t) i], half, juce::Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int index = e.position.x < (float) getWidth() * 0.5f ? 0 : 1;
        if (index != chosen && onChoose)
            onChoose (index);
    }

private:
    juce::String labels[2];
    int chosen = 0;
};

class LaneView : public juce::Component
{
public:
    LaneView (PatternBank& b, int laneIndex, juce::String laneName, juce::String laneSub, juce::Colour colour, std::function<void()> onDice)
        : bank (b), lane (laneIndex), name (std::move (laneName)), sub (std::move (laneSub)), col (colour)
    {
        length.setSliderStyle (juce::Slider::IncDecButtons);
        length.setRange (1, kMaxSteps, 1);
        length.setIncDecButtonsMode (juce::Slider::incDecButtonsDraggable_Vertical);
        length.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 28, 22);
        length.setValue (pattern().length (lane), juce::dontSendNotification);
        length.onValueChange = [this] { pattern().setLength (lane, (int) length.getValue()); repaint(); };
        addAndMakeVisible (length);

        if (lane == PitchA || lane == PitchB)
        {
            modeToggle.setTooltip ("What this lane's number means. Scale: a degree of the key's scale (the same notes whatever the chord: it ignores the chord row). "
                                   "Chord: a note of the chord playing at that step (it follows the chord row). The letters on the bars show the note each step plays.");
            modeToggle.onChoose = [this] (int index) { pattern().editPitchMode (lane, index == 1 ? PitchChord : PitchScale); syncMode(); };
            addAndMakeVisible (modeToggle);
            syncMode();
        }

        if (isCcLane (lane))
        {
            ccTooltip = "The controller number this lane sends (Off = it sends nothing, the default, so turning the lane on moves nothing in the synth). "
                        "A value is sent at the start of a step when it changes: draw the values first, then choose the number. "
                        "The names come from the synth profile in Settings (MIDI OUT).";
            ccButton.onClick = [this] { showControllerMenu(); };
            addAndMakeVisible (ccButton);
            syncController();
        }

        more.setButtonText (juce::String::fromUTF8 ("\xe2\x8b\xaf")); // the three dots of a lane's menu: direction and rotation
        more.setTooltip ("How this lane walks its steps: its direction (forward, reverse, ping-pong, random) and a rotation. It does not change the Gate or the other lanes.");
        more.onClick = [this] { showWalkMenu(); };
        addAndMakeVisible (more);
        addAndMakeVisible (dice);
        dice.onClick = [this, onDice] { onDice(); repaint(); };
        addAndMakeVisible (reset);
        reset.onClick = [this] { resetLane (pattern(), lane); repaint(); };
    }

    // The synth profile of the instance: the names the CC header and menu use; empty function or nullptr = Generic.
    void setProfileSource (std::function<const synth::Profile*()> source)
    {
        profile = std::move (source);
        if (isCcLane (lane))
            syncController(); // label the header now, not at the next timer tick
    }

    // The name of the note a pitch lane's value plays at a global step (the editor resolves the scale or the chord); empty function = no letters.
    std::function<juce::String (int lane, int value, long long globalStep)> noteName;

    // Called by the editor's timer: the playing global step (-1 stopped) and a re-read of the length.
    void tick (long long globalStep)
    {
        const int len = pattern().length (lane);
        if ((int) length.getValue() != len)
            length.setValue (len, juce::dontSendNotification);
        if (isPitch() && modeShown != pattern().getPitchMode (lane))
            syncMode();
        if (isCcLane (lane) && (ccShown != pattern().ccNumber (lane) || profileShown != activeProfile()))
            syncController();
        const int pos = globalStep < 0 ? -1 : laneStepIndex (pattern(), lane, globalStep);
        const uint64_t guideSig = chordGuideSignature();
        if (pos != playPos || (isPitch() && globalStep != stepShown) || guideSig != lastChordGuideSig)
        {
            playPos = pos;
            stepShown = globalStep; // the chord of this step decides the letters of a lane that reads chords
            lastChordGuideSig = guideSig;
            repaint();
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 4);
        auto tail = r.removeFromRight (kTailWidth);
        reset.setBounds (tail.removeFromRight (26).withSizeKeepingCentre (24, 24));
        more.setBounds (tail.removeFromRight (26).withSizeKeepingCentre (24, 24));
        dice.setBounds (tail.removeFromRight (26).withSizeKeepingCentre (24, 24));
        length.setBounds (tail.reduced (2, 0).withSizeKeepingCentre (tail.getWidth() - 2, 24));
        modeToggle.setBounds (10, getHeight() - 30, kHeaderWidth - 22, 22);
        ccButton.setBounds (8, 22, kHeaderWidth - 18, 16);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

        // Vertical lane color bar beside the title for instant visual anchoring (Lanes Option A).
        g.setColour (col.withAlpha (0.90f));
        g.fillRoundedRectangle (4.0f, 9.0f, 2.5f, 14.0f, 1.25f);

        g.setColour (ink);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (name, 12, 6, kHeaderWidth - 14, 18, juce::Justification::centredLeft);
        if (pattern().getDirection (lane) != DirForward || pattern().getRotation (lane) != 0 || pattern().getRateShift (lane) != 0) // this lane does not walk its steps the normal way
        {
            g.setColour (accent);
            g.fillEllipse ((float) kHeaderWidth - 14.0f, 10.0f, 6.0f, 6.0f);
            g.setColour (ink);
        }
        g.setColour (dim.brighter (0.16f));
        g.setFont (juce::FontOptions (10.0f));
        if (! isCcLane (lane))
            g.drawText (isPitch() ? (modeShown == PitchChord ? "follows chords" : "ignores chords") : sub, 12, 22, kHeaderWidth - 14, 14, juce::Justification::centredLeft);
        g.setColour (line);
        g.fillRect (kHeaderWidth, 0, 1, getHeight());

        const int len = pattern().length (lane);
        for (int i = 0; i < kMaxSteps; ++i)
        {
            const auto c = cellBounds (i);
            const bool off = i >= len;
            const bool altBeat = ((i / 4) % 2) == 1;
            g.setColour (off ? cellOff : (altBeat ? cell.brighter (0.04f) : cell));
            g.fillRoundedRectangle (c, 3.0f);

            // Subtle diagonal hatching on steps beyond the lane's loop length so the right half reads as structured unused steps.
            if (off)
            {
                g.setColour (line.withAlpha (0.35f));
                g.drawRoundedRectangle (c.reduced (0.5f), 3.0f, 0.75f);
                juce::Graphics::ScopedSaveState clip (g);
                g.reduceClipRegion (c.reduced (1.0f).toNearestInt());
                g.setColour (line.withAlpha (0.28f));
                for (float d = -c.getHeight(); d < c.getWidth(); d += 7.0f)
                    g.drawLine (c.getX() + d, c.getBottom(), c.getX() + d + c.getHeight(), c.getY(), 1.0f);
            }

            const float v = (float) pattern().step (lane, i) / (float) laneMax (lane);
            g.setColour (col.withAlpha (off ? 0.14f : 0.90f));
            if (isToggle())
            {
                if (v > 0.0f)
                    g.fillEllipse (c.withSizeKeepingCentre (14.0f, 14.0f));
                else
                    g.drawEllipse (c.withSizeKeepingCentre (14.0f, 14.0f), 1.2f);
            }
            else if (isSigned())
            {
                // From the neutral value (the middle of the cell): up for positive, down for negative.
                const float mid = c.getCentreY(), y = c.getY() + c.getHeight() * (1.0f - v);
                if (std::abs (y - mid) > 0.5f)
                    g.fillRoundedRectangle (c.withTop (std::min (y, mid)).withBottom (std::max (y, mid)), 2.0f);
                g.setColour (ink.withAlpha (off ? 0.12f : 0.35f));
                g.fillRect (c.getX() + 1.0f, mid - 0.5f, c.getWidth() - 2.0f, 1.0f);
            }
            else if (v > 0.0f)
                g.fillRoundedRectangle (c.withTrimmedTop (c.getHeight() * (1.0f - v)), 3.0f);

            if (pattern().locked (lane, i))
            {
                // Crisp locked dot with subtle dark halo so it stays legible over any bar.
                g.setColour (bg.withAlpha (off ? 0.45f : 0.85f));
                g.fillEllipse (c.getRight() - 9.0f, c.getY() + 1.5f, 8.0f, 8.0f);
                g.setColour (ink.withAlpha (off ? 0.45f : 0.96f));
                g.fillEllipse (c.getRight() - 8.0f, c.getY() + 2.5f, 6.0f, 6.0f);
            }

            if (isPitch() && noteName && ! off && pattern().getVoiceMode() != VoiceChord) // the note this step plays now (with a chord voice the number is an inversion)
            {
                g.setColour (ink.withAlpha (0.85f));
                g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
                g.drawText (noteName (lane, pattern().step (lane, i), stepShown), c.withHeight (14.0f).translated (0.0f, 2.0f), juce::Justification::centred);
            }

            if (i == playPos)
            {
                g.setColour (ink);
                g.drawRoundedRectangle (c.reduced (0.75f), 3.0f, 1.5f);
            }
        }

        // Colored end-cap marker showing the lane's polyrhythmic loop boundary when length < 32.
        if (len > 0 && len < kMaxSteps)
        {
            const auto lastCell = cellBounds (len - 1);
            const float capX = lastCell.getRight() + 0.5f;
            g.setColour (col.withAlpha (0.85f));
            g.fillRoundedRectangle (capX, 3.0f, 2.0f, (float) getHeight() - 6.0f, 1.0f);
        }

        // Subtle vertical chord-change guides projected onto the lane's active steps.
        const int chordLen = std::max (pattern().chordLength(), 1);
        int chordPos = 0;
        for (int iter = 0; iter < 64 && chordPos < len; ++iter)
        {
            chordPos += chordCellSteps (pattern(), iter % chordLen);
            if (chordPos > 0 && chordPos < len)
            {
                const auto c = cellBounds (chordPos);
                g.setColour (melodyA.withAlpha (0.30f));
                g.fillRect (c.getX() - 1.5f, c.getY(), 1.5f, c.getHeight());
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = indexAt (e.x);
        lockClick = false;
        if (i < 0)
            return;
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) // right-click or Alt-click: lock / unlock, never edit
        {
            lockClick = true;
            pattern().setLocked (lane, i, ! pattern().locked (lane, i));
            const auto locked = pattern().lockedCount (lane) > 0 ? " (" + juce::String (pattern().lockedCount (lane)) + " locked cells stay)" : juce::String();
            dice.setTooltip ("Randomize this lane" + locked);
            reset.setTooltip ("Reset this lane" + locked);
            repaint();
            return;
        }
        paintOn = pattern().step (lane, i) == 0; // on/off lanes: the first click decides whether the drag paints or erases
        apply (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! lockClick) apply (e); }

private:
    uint64_t chordGuideSignature() const
    {
        uint64_t h = 1469598103934665603ull;
        const auto mix = [&h] (int v) { h = (h ^ (uint64_t) (v + 1)) * 1099511628211ull; };
        mix (pattern().stepsPerChord());
        const int n = pattern().chordLength();
        mix (n);
        for (int i = 0; i < n; ++i)
            mix (pattern().chordSteps (i));
        return h;
    }

    static constexpr int kHeaderWidth = 104, kTailWidth = 148;

    bool isPitch() const { return lane == PitchA || lane == PitchB; }
    bool isToggle() const { return laneMax (lane) == 1; }                // Gate, Hold
    bool isSigned() const { return lane == Octave || lane == Transpose || lane == Offset || lane == Bend; }

    // The lane's menu: how it walks its steps. A dot beside the name says it is not the normal way.
    void showWalkMenu()
    {
        juce::PopupMenu menu, rotate;
        const int direction = pattern().getDirection (lane), rotation = pattern().getRotation (lane);
        const char* names[kNumDirections] = { "Forward", "Reverse", "Ping-pong", "Random (repeatable)" };
        for (int d = 0; d < kNumDirections; ++d)
            menu.addItem (100 + d, names[d], true, d == direction);
        for (int r : { 0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, -1, -2, -3, -4, -5, -6, -7, -8, -12, -16, -24 })
            rotate.addItem (1000 + r, r == 0 ? juce::String ("0 (no rotation)") : (r > 0 ? "+" : "") + juce::String (r), true, r == rotation);
        menu.addSeparator();
        menu.addSubMenu ("Rotate by steps", rotate);
        if (canRateLane (lane)) // the lanes that modulate can run slower or faster than the steps
        {
            juce::PopupMenu speed;
            const char* speedNames[5] = { "Divided by 4", "Divided by 2", "As the steps", "Times 2", "Times 4" };
            for (int i = 0; i < 5; ++i)
                speed.addItem (2000 + i, speedNames[i], true, i - 2 == pattern().getRateShift (lane));
            menu.addSubMenu ("Speed", speed);
        }
        menu.addItem (1, "Back to normal", direction != DirForward || rotation != 0 || pattern().getRateShift (lane) != 0);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&more),
                            [safe = juce::Component::SafePointer<LaneView> (this)] (int result)
                            {
                                if (safe == nullptr || result == 0)
                                    return;
                                if (result == 1)
                                {
                                    safe->pattern().setDirection (safe->lane, DirForward);
                                    safe->pattern().setRotation (safe->lane, 0);
                                    safe->pattern().setRateShift (safe->lane, 0);
                                }
                                else if (result >= 2000)
                                    safe->pattern().setRateShift (safe->lane, result - 2002);
                                else if (result >= 900)
                                    safe->pattern().setRotation (safe->lane, result - 1000);
                                else if (result >= 100 && result < 200)
                                    safe->pattern().setDirection (safe->lane, result - 100);
                                safe->repaint();
                            });
    }

    std::function<const synth::Profile*()> profile;
    const synth::Profile* activeProfile() const { return profile ? profile() : nullptr; }

    void syncController()
    {
        ccShown = pattern().ccNumber (lane);
        profileShown = activeProfile();
        const auto text = controllerLabel (profileShown, ccShown);
        ccButton.setButtonText (text);
        ccButton.setTooltip (text + ". " + ccTooltip); // the header is narrow: a long name is read in full here
    }

    // Off, the active profile's controllers with its name as the heading, the usual ones not repeated, then every number in groups of 32.
    void showControllerMenu()
    {
        const auto* active = activeProfile();
        const auto plan = ccnames::menuPlan (active);
        juce::PopupMenu menu, all;
        menu.addItem (1000 + kCcOff, "Off (sends nothing)", true, ccShown == kCcOff);
        if (! plan.profileBlock.empty())
        {
            menu.addSeparator();
            menu.addSectionHeader (juce::String::fromUTF8 (active->name.c_str()));
            for (int n : plan.profileBlock)
                menu.addItem (1000 + n, controllerLabel (active, n), true, n == ccShown);
        }
        menu.addSeparator();
        for (int n : plan.common)
            menu.addItem (1000 + n, controllerLabel (active, n), true, n == ccShown);
        menu.addSeparator();
        for (int group = 0; group < 4; ++group)
        {
            juce::PopupMenu numbers;
            for (int n = group * 32; n < group * 32 + 32; ++n)
                numbers.addItem (1000 + n, controllerLabel (active, n), true, n == ccShown);
            all.addSubMenu (juce::String (group * 32) + " - " + juce::String (group * 32 + 31), numbers);
        }
        menu.addSubMenu ("All numbers", all);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&ccButton),
                            [safe = juce::Component::SafePointer<LaneView> (this)] (int r)
                            {
                                if (safe == nullptr || r < 1000)
                                    return;
                                ccnames::assign (safe->pattern(), safe->lane, r - 1000, safe->activeProfile()); // number and neutral: one edit for the history
                                safe->syncController();
                                safe->repaint();
                            });
    }

    void syncMode()
    {
        modeShown = pattern().getPitchMode (lane);
        modeToggle.setChosen (modeShown == PitchChord ? 1 : 0);
        repaint();
    }

    juce::Rectangle<float> cellBounds (int i) const
    {
        const float x0 = (float) kHeaderWidth + 4.0f, w = (float) (getWidth() - kHeaderWidth - kTailWidth - 12);
        const float cw = w / (float) kMaxSteps;
        return { x0 + cw * (float) i + 1.0f, 4.0f, cw - 2.0f, (float) getHeight() - 8.0f };
    }

    int indexAt (int x) const
    {
        for (int i = 0; i < kMaxSteps; ++i)
            if ((float) x >= cellBounds (i).getX() - 1.0f && (float) x < cellBounds (i).getRight() + 1.0f)
                return i;
        return -1;
    }

    void apply (const juce::MouseEvent& e)
    {
        const int i = indexAt (e.x);
        if (i < 0)
            return;
        if (isToggle())
            pattern().setStep (lane, i, paintOn ? 1 : 0);
        else
        {
            const auto c = cellBounds (i);
            const float v = 1.0f - ((float) e.y - c.getY()) / c.getHeight();
            pattern().setStep (lane, i, (int) std::lround (juce::jlimit (0.0f, 1.0f, v) * (float) laneMax (lane)));
        }
        repaint();
    }

    PatternBank& bank;
    Pattern& pattern() const { return bank.current(); } // the active pattern: what plays and what the editor shows
    int lane;
    juce::String name, sub;
    juce::Colour col;
    juce::Slider length;
    DiceButton dice;
    ResetButton reset;
    bool lockClick = false;
    SegmentedToggle modeToggle { "Scale", "Chord" };
    juce::TextButton ccButton, more;
    int ccShown = -1;
    const synth::Profile* profileShown = nullptr; // the profile the header was last labelled with (a change relabels it)
    juce::String ccTooltip;
    int modeShown = PitchScale;
    int playPos = -1;
    long long stepShown = -1;
    uint64_t lastChordGuideSig = 0;
    bool paintOn = true;
};
} // namespace casal::ui
