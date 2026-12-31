#pragma once

// One lane of the stack: header, step cells (bars; dots for the on/off lanes Gate and Hold; bars from the middle for
// the signed lanes Octave and Transpose), the lane's own length, a dice and a reset. Right-click (or Alt-click) a cell to lock it:
// a locked cell shows an amber dot and survives the dice and the reset.
#include "CasalCcNames.h"
#include "CasalComposeState.h"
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
        juce::Path eraser;
        const auto point = [r] (float x, float y) { return r.getRelativePoint (x, y); };
        eraser.startNewSubPath (point (0.58f, 0.20f));
        eraser.lineTo (point (0.86f, 0.48f));
        eraser.lineTo (point (0.50f, 0.84f));
        eraser.lineTo (point (0.30f, 0.84f));
        eraser.lineTo (point (0.13f, 0.67f));
        eraser.closeSubPath();
        g.strokePath (eraser, juce::PathStrokeType (1.4f));
        g.drawLine ({ point (0.35f, 0.43f), point (0.64f, 0.71f) }, 1.4f);
        g.drawLine ({ point (0.28f, 0.94f), point (0.86f, 0.94f) }, 1.4f);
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

    SegmentedToggle (juce::String left, juce::String right, float font = 12.5f) : labels { std::move (left), std::move (right) }, fontHeight (font) {}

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
            g.setFont (juce::FontOptions (fontHeight, i == chosen ? juce::Font::bold : juce::Font::plain));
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
    float fontHeight;
    int chosen = 0;
};

class LanePlaybackPanel : public juce::Component
{
public:
    LanePlaybackPanel (PatternBank& b, int l, juce::String title, std::function<void()> changed)
        : bank (b), lane (l), heading (std::move (title)), onEdited (std::move (changed))
    {
        const char* const names[] = { "Forward", "Reverse", "Ping-pong", "Random" };
        for (int i = 0; i < kNumDirections; ++i)
        {
            auto& button = directions[(size_t) i];
            button.setButtonText (names[i]);
            button.onClick = [this, i] { bank.current().setDirection (lane, i); edited(); };
            addAndMakeVisible (button);
        }
        directions[DirRandom].setTooltip ("Random, repeatable: the same position always reads the same step.");
        rotation.setSliderStyle (juce::Slider::IncDecButtons);
        rotation.setRange (-kMaxRotation, kMaxRotation, 1);
        rotation.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 52, 24);
        rotation.onValueChange = [this] { bank.current().setRotation (lane, (int) rotation.getValue()); edited(); };
        addAndMakeVisible (rotation);
        const char* const rates[] = { "÷4", "÷2", "×1", "×2", "×4" };
        for (int i = 0; i < 5; ++i)
        {
            auto& button = speeds[(size_t) i];
            button.setButtonText (juce::String::fromUTF8 (rates[i]));
            button.onClick = [this, i] { bank.current().setRateShift (lane, i - 2); edited(); };
            addChildComponent (button);
            button.setVisible (canRateLane (lane));
        }
        normal.onClick = [this]
        {
            bank.current().setDirection (lane, DirForward);
            bank.current().setRotation (lane, 0);
            bank.current().setRateShift (lane, 0);
            edited();
        };
        addAndMakeVisible (normal);
        setSize (250, canRateLane (lane) ? 212 : 180);
        sync();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        r.removeFromTop (44);
        auto row = r.removeFromTop (24);
        for (int i = 0; i < 2; ++i) directions[(size_t) i].setBounds (row.removeFromLeft (115).reduced (2, 0));
        r.removeFromTop (4);
        row = r.removeFromTop (24);
        for (int i = 2; i < 4; ++i) directions[(size_t) i].setBounds (row.removeFromLeft (115).reduced (2, 0));
        r.removeFromTop (8);
        row = r.removeFromTop (24);
        rotation.setBounds (row.removeFromRight (110));
        if (canRateLane (lane))
        {
            r.removeFromTop (8);
            row = r.removeFromTop (24).withTrimmedLeft (60);
            for (auto& button : speeds) button.setBounds (row.removeFromLeft (34).reduced (1, 0));
        }
        normal.setBounds (r.removeFromBottom (26));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (panel);
        g.setColour (ink);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (heading + juce::String::fromUTF8 (" · playback"), 10, 6, 230, 20, juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("DIRECTION", 10, 30, 230, 18, juce::Justification::centredLeft);
        g.drawText ("ROTATE", 10, 114, 70, 24, juce::Justification::centredLeft);
        if (canRateLane (lane)) g.drawText ("SPEED", 10, 146, 60, 24, juce::Justification::centredLeft);
    }

private:
    void sync()
    {
        const auto& p = bank.current();
        for (int i = 0; i < kNumDirections; ++i) directions[(size_t) i].setToggleState (p.getDirection (lane) == i, juce::dontSendNotification);
        for (int i = 0; i < 5; ++i) speeds[(size_t) i].setToggleState (p.getRateShift (lane) == i - 2, juce::dontSendNotification);
        rotation.setValue (p.getRotation (lane), juce::dontSendNotification);
        normal.setEnabled (p.getDirection (lane) != DirForward || p.getRotation (lane) != 0 || p.getRateShift (lane) != 0);
    }
    void edited() { sync(); if (onEdited) onEdited(); }
    PatternBank& bank;
    int lane;
    juce::String heading;
    std::function<void()> onEdited;
    std::array<juce::TextButton, kNumDirections> directions;
    std::array<juce::TextButton, 5> speeds;
    juce::Slider rotation;
    juce::TextButton normal { "Back to normal" };
};

class LaneView : public juce::Component
{
public:
    static constexpr int headerWidth() { return kHeaderWidth; }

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
        more.setTooltip ("Direction, rotation and speed of this lane. Back to normal restores its playback, keeping every step.");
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
        const auto walk = walkSummary();
        if (walk != walkShown) { walkShown = walk; repaint(); }
        const int voice = (pattern().getVoiceMode() == VoiceChord ? 1 : 0) | (pattern().getVoiceLeading() ? 2 : 0);
        if (voice != voiceShown)
        {
            voiceShown = voice;
            modeToggle.setAlpha (pattern().getVoiceMode() == VoiceChord ? 0.4f : 1.0f);
            repaint();
        }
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
        ccButton.setBounds (8, 20, kHeaderWidth - 18, 16);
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
        const auto status = walkSummary();
        const int statusW = status.isEmpty() ? 0 : (int) juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)), status) + 6;
        const auto title = isCcLane (lane) ? "CC " + (pattern().ccNumber (lane) == kCcOff ? juce::String::fromUTF8 ("–") : juce::String (pattern().ccNumber (lane))) : name;
        g.drawText (title, 12, 3, kHeaderWidth - 18 - statusW, 16, juce::Justification::centredLeft, true);
        g.setColour (rhythm);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (status, kHeaderWidth - 8 - statusW, 3, statusW, 16, juce::Justification::centredRight, true);
        g.setColour (dim.brighter (0.16f));
        g.setFont (juce::FontOptions (9.5f));
        if (! isCcLane (lane) || dragStep >= 0)
            g.drawText (dragStep >= 0 ? dragReadout() : laneSubtitle(), 12, 20, kHeaderWidth - 16, 13, juce::Justification::centredLeft, true);
        g.setColour (line);
        g.fillRect (kHeaderWidth, 0, 1, getHeight());

        juce::Graphics::ScopedSaveState gridState (g);
        g.beginTransparencyLayer (laneIsAutomatic (pattern().playedSnapshot(), lane) ? 0.35f : 1.0f);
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
        g.endTransparencyLayer();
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
    void mouseUp (const juce::MouseEvent&) override
    {
        dragStep = -1;
        if (isCcLane (lane)) ccButton.setVisible (true);
        repaint();
    }

#if CASAL_UI_SNAPSHOT
    juce::String readoutForSnapshot() const { return dragStep >= 0 ? dragReadout() : laneSubtitle(); }
#endif

    juce::String laneSubtitle() const
    {
        if (laneIsAutomatic (pattern().playedSnapshot(), lane)) return juce::String::fromUTF8 ("Auto · Smooth");
        if (isPitch())
            return pattern().getVoiceMode() == VoiceChord ? "inversion" : modeShown == PitchChord ? "follows the chords" : "ignores the chords";
        return sub;
    }

    juce::String walkSummary() const
    {
        juce::StringArray bits;
        const char* const dir[] = { "", "Rev", "Ping", "Rnd" };
        if (pattern().getDirection (lane) != DirForward) bits.add (dir[pattern().getDirection (lane)]);
        const int rate = pattern().getRateShift (lane), rot = pattern().getRotation (lane);
        if (rate != 0) bits.add (juce::String::fromUTF8 (rate < 0 ? "÷" : "×") + juce::String (1 << std::abs (rate)));
        if (rot != 0) bits.add ((rot > 0 ? "+" : "") + juce::String (rot));
        return bits.joinIntoString (" ");
    }

    void showPlaybackPanel()
    {
        auto content = std::make_unique<LanePlaybackPanel> (bank, lane, name,
            [safe = juce::Component::SafePointer<LaneView> (this)] { if (safe != nullptr) safe->repaint(); });
        auto* parent = getTopLevelComponent();
        auto& box = juce::CallOutBox::launchAsynchronously (std::move (content), parent->getLocalArea (&more, more.getLocalBounds()), parent);
        box.setDismissalMouseClicksAreAlwaysConsumed (true);
    }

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

    static constexpr int kHeaderWidth = 134, kTailWidth = 148;

    bool isPitch() const { return lane == PitchA || lane == PitchB; }
    bool isToggle() const { return laneMax (lane) == 1; }                // Gate, Hold
    bool isSigned() const { return lane == Octave || lane == Transpose || lane == Offset || lane == Bend; }

    void showWalkMenu() { showPlaybackPanel(); }

    juce::String dragReadout() const
    {
        const int v = pattern().step (lane, dragStep);
        juce::String value = juce::String (v);
        if (isToggle()) value = v == 0 ? "off" : "on";
        else if (lane == Octave) value = juce::String (v - 2);
        else if (lane == Transpose) value = juce::String (v - 24) + " st";
        else if (lane == Offset) value = juce::String (v - 63) + " ms";
        else if (lane == Length || lane == Chance || lane == ProbAB) value += " %";
        return "Step " + juce::String (dragStep + 1) + juce::String::fromUTF8 (" · ") + value;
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
        trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetComponent (&ccButton),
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
        dragStep = i;
        if (isCcLane (lane)) ccButton.setVisible (false);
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
    juce::String ccTooltip, walkShown;
    int modeShown = PitchScale, voiceShown = -1, dragStep = -1;
    int playPos = -1;
    long long stepShown = -1;
    uint64_t lastChordGuideSig = 0;
    bool paintOn = true;
};
} // namespace casal::ui
