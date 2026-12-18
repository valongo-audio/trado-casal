#include "GeneratePanel.h"

using trado::IconId;
namespace theme = trado::theme;

namespace
{
juce::Colour voiceColour (const trado::Pattern& pattern, int voice)
{
    return juce::Colour (trado::iconColour (pattern.getRowIcon (voice)));
}
} // namespace

GeneratePanel::GeneratePanel (TradoProcessor& p, trado::icons::Cache& c) : processorRef (p), icons (c)
{
    // --- Generate  ---
    auto setupSlider = [this] (juce::Slider& slider, const char* name, double lo, double hi, const char* suffix, int boxWidth, const char* tip)
    {
        slider.setName (name);
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, boxWidth, 22);
        slider.setRange (lo, hi, 1.0);
        slider.setNumDecimalPlacesToDisplay (0);
        slider.setTextValueSuffix (suffix);
        theme::styleSlider (slider);
        slider.setTooltip (tip);
        addChildComponent (slider);
    };

    setupSlider (hitsSlider, "Hits", 0, 16, "", 30, "Euclid: number of hits spread as evenly as possible over the steps. Double-click: 4");
    setupSlider (stepsSlider, "Euclid steps", 1, trado::kMaxSteps, "", 30, "Euclid: length of the rhythm in steps (it repeats over the part). Double-click: follow the part length");
    setupSlider (rotationSlider, "Rotation", 0, 15, "", 30, "Euclid: shifts the rhythm to the right. Double-click: 0");
    setupSlider (densitySlider, "Density", 0, 100, " %", 42, "Randomise: share of the steps that end up on. Double-click: 50 %");
    setupSlider (varySlider, "Vary", 0, 100, " %", 42, "Variation: share of the steps that are mutated (not regenerated). Double-click: 25 %");
    setupSlider (feelSlider, "Feel", 0, 100, " %", 42, "Euclid: how much the steps it writes vary in velocity (0 = all equal, so it sounds mechanical). Double-click: 30 %");
    feelSlider.setDoubleClickReturnValue (true, 30);
    hitsSlider.setDoubleClickReturnValue (true, 4);
    stepsSlider.setDoubleClickReturnValue (true, trado::kDefaultSteps);
    rotationSlider.setDoubleClickReturnValue (true, 0);
    densitySlider.setDoubleClickReturnValue (true, 50);
    varySlider.setDoubleClickReturnValue (true, 25);

    hitsSlider.onValueChange = [this]
    {
        if (! updatingGenerate)
            processorRef.editorMemory.generate.hits = juce::roundToInt (hitsSlider.getValue());

        repaint (previewArea);
        liveChange (trado::gen::Mode::euclid);
    };
    stepsSlider.onValueChange = [this]
    {
        if (updatingGenerate)
            return;

        auto& g = processorRef.editorMemory.generate;
        g.steps = juce::roundToInt (stepsSlider.getValue());
        g.stepsFollowLength = g.steps == processorRef.getPattern().getEffectiveLength (voice); // choosing the length itself (or double-click) follows it again
        updateControls();
        liveChange (trado::gen::Mode::euclid);
    };
    rotationSlider.onValueChange = [this]
    {
        if (! updatingGenerate)
            processorRef.editorMemory.generate.rotation = juce::roundToInt (rotationSlider.getValue());

        repaint (previewArea);
        liveChange (trado::gen::Mode::euclid);
    };
    densitySlider.onValueChange = [this]
    {
        if (updatingGenerate)
            return;

        processorRef.setGenerateDensityFromEditor (juce::roundToInt (densitySlider.getValue()));
        liveChange (trado::gen::Mode::randomise);
    };
    varySlider.onValueChange = [this]
    {
        if (updatingGenerate)
            return;

        processorRef.editorMemory.generate.variation = juce::roundToInt (varySlider.getValue());
        liveChange (trado::gen::Mode::vary);
    };

    feelSlider.onValueChange = [this]
    {
        if (updatingGenerate)
            return;

        processorRef.editorMemory.generate.feel = juce::roundToInt (feelSlider.getValue());
        liveChange (trado::gen::Mode::euclid);
    };

    // A drag is one live gesture (one undo entry); a double-click, the wheel or the keyboard is a gesture of one change.
    const std::pair<juce::Slider*, trado::gen::Mode> liveSliders[] = { { &hitsSlider, trado::gen::Mode::euclid }, { &stepsSlider, trado::gen::Mode::euclid },
                                                                       { &rotationSlider, trado::gen::Mode::euclid }, { &densitySlider, trado::gen::Mode::randomise },
                                                                       { &varySlider, trado::gen::Mode::vary },
                                                                       { &feelSlider, trado::gen::Mode::euclid } };

    for (const auto& [slider, sliderMode] : liveSliders)
    {
        slider->onDragStart = [this, m = sliderMode] { liveBegin (m); };
        slider->onDragEnd = [this] { liveEnd(); };
    }

    static const char* touchNames[] = { "On", "Vel", "Chance", "Repeat", "Cond" };
    static const char* touchTips[] = { "Randomise and vary may switch steps on and off", "... and may change the velocity of the steps that are on",
                                       "... and may change their chance", "... and may change their Note Repeat",
                                       "... and may change their step condition" };

    for (size_t i = 0; i < touchButtons.size(); ++i)
    {
        auto b = std::make_unique<theme::IconButton> (icons, IconId::count, touchNames[i]);
        b->setClickingTogglesState (true);
        b->setOffColour (theme::panelRaised);
        b->setTooltip (touchTips[i]);
        b->onClick = [this, i]
        {
            auto& touch = processorRef.editorMemory.generate.touch;
            const bool on = touchButtons[i]->getToggleState();
            (i == 0 ? touch.on : i == 1 ? touch.velocity : i == 2 ? touch.chance : i == 3 ? touch.repeat : touch.condition) = on;
            updateControls();
        };
        addChildComponent (*b);
        touchButtons[i] = std::move (b);
    }

    diceButton.setTooltip ("New seed: regenerates this track again with the same settings (Random, or Vary if that was the last slider moved). One undo step");
    diceButton.onClick = [this]
    {
        const auto mode = liveMode == trado::gen::Mode::vary ? trado::gen::Mode::vary : trado::gen::Mode::randomise;
        liveBegin (mode);
        liveChange (mode);
        liveEnd();
    };
    lockButton.setClickingTogglesState (true);
    lockButton.setTooltip ("Lock this track: the Generate sliders, the dice and the Drummer skip it. Hand edits (painting, paste, clear...) still work. "
                           "The Tracks page has the same lock in its Lock column");
    lockButton.onClick = [this]
    {
        processorRef.getPattern().setLocked (voice, lockButton.getToggleState());
        updateControls();

        if (onPatternChanged)
            onPatternChanged();
    };

    for (auto* b : { &diceButton, &lockButton })
    {
        b->setOffColour (theme::panelRaised);
        addChildComponent (*b);
    }

    setVoice (0);
    const bool remembered = processorRef.editorMemory.sequencerAdvanced.load();
    advanced = ! remembered; // so that setAdvanced does its work once
    setAdvanced (remembered);
}

std::uint32_t GeneratePanel::newSeed()
{
#if TRADO_UI_SNAPSHOT
    if (snapshotSeed != 0)
        return snapshotSeed++;
#endif

    return static_cast<std::uint32_t> (juce::Random::getSystemRandom().nextInt());
}

void GeneratePanel::liveBegin (trado::gen::Mode mode)
{
    if (liveSession.active())
        return;

    liveMode = mode;
    liveSeed = newSeed(); // one seed per gesture: the result only depends on the slider values

    if (onEditBegin)
        onEditBegin();

    liveSession.begin (processorRef.getPattern(), voice);
}

void GeneratePanel::liveEnd()
{
    if (! liveSession.active())
        return;

    liveSession.end();

    if (onEditEnd)
        onEditEnd();
}

void GeneratePanel::liveChange (trado::gen::Mode mode)
{
    liveMode = mode;
    const bool single = ! liveSession.active(); // no drag in progress: this change is a whole gesture

    if (single)
    {
        liveSeed = newSeed();
        liveBegin (mode);
    }

    const auto& g = processorRef.editorMemory.generate;
    trado::gen::LiveSettings settings;
    settings.hits = g.hits;
    settings.steps = g.steps;
    settings.rotation = g.rotation;
    settings.touch = g.touch;
    settings.density = processorRef.getPattern().getGenerateDensity();
    settings.variation = g.variation;
    settings.feel = g.feel;

    if (liveSession.update (processorRef.getPattern(), mode, settings, liveSeed) > 0 && onPatternChanged)
        onPatternChanged();

    if (single)
        liveEnd();
}

void GeneratePanel::setAdvanced (bool adv)
{
    if (adv == advanced)
        return;

    advanced = adv;
    processorRef.editorMemory.sequencerAdvanced.store (adv);

    for (auto* c : std::initializer_list<juce::Component*> { &hitsSlider, &rotationSlider, &densitySlider, &varySlider, &diceButton, &lockButton })
        c->setVisible (! adv);

    stepsSlider.setVisible (adv);
    feelSlider.setVisible (adv);

    for (auto& b : touchButtons)
        b->setVisible (adv);

    updateControls();
    repaint();
}

void GeneratePanel::updateControls()
{
    auto& g = processorRef.editorMemory.generate;
    auto& pattern = processorRef.getPattern();

    if (g.stepsFollowLength)
        g.steps = pattern.getEffectiveLength (voice); // the track's own length, or the pattern's

    g.steps = juce::jlimit (1, trado::kMaxSteps, g.steps);
    g.hits = juce::jlimit (0, g.steps, g.hits);
    g.rotation = juce::jlimit (0, g.steps - 1, g.rotation);

    const juce::ScopedValueSetter<bool> guard (updatingGenerate, true);
    hitsSlider.setRange (0, g.steps, 1.0);
    rotationSlider.setRange (0, juce::jmax (1, g.steps - 1), 1.0);
    hitsSlider.setValue (g.hits, juce::dontSendNotification);
    stepsSlider.setValue (g.steps, juce::dontSendNotification);
    stepsSlider.setDoubleClickReturnValue (true, pattern.getEffectiveLength (voice));
    rotationSlider.setValue (g.rotation, juce::dontSendNotification);
    densitySlider.setValue (pattern.getGenerateDensity(), juce::dontSendNotification);
    varySlider.setValue (g.variation, juce::dontSendNotification);
    feelSlider.setValue (g.feel, juce::dontSendNotification);

    const bool flags[] = { g.touch.on, g.touch.velocity, g.touch.chance, g.touch.repeat, g.touch.condition };

    for (size_t i = 0; i < touchButtons.size(); ++i)
        touchButtons[i]->setToggleState (flags[i], juce::dontSendNotification);

    const bool locked = pattern.getLocked (voice);
    lockButton.setToggleState (locked, juce::dontSendNotification);
    lockButton.setLabel (locked ? "Locked" : "Lock track");
    diceButton.setEnabled (! locked && g.touch.any());

    if (locked != shownLocked)
    {
        shownLocked = locked;
        repaint (hintArea);
    }

    const std::array<std::uint32_t, 5> preview { (std::uint32_t) g.hits, (std::uint32_t) g.steps, (std::uint32_t) g.rotation, locked ? 1u : 0u,
                                                 voiceColour (pattern, voice).getARGB() };

    if (preview != shownPreview) // the editor's timer calls this 30 times a second
    {
        shownPreview = preview;

        if (! advanced)
            repaint (previewArea);
    }
}

void GeneratePanel::setVoice (int newVoice)
{
    voice = juce::jlimit (0, processorRef.getPattern().getNumRows() - 1, newVoice);
    repaint();
    sync();
}

void GeneratePanel::sync()
{
    updateControls();
}

void GeneratePanel::paint (juce::Graphics& g)
{
    // The background, the colour bar and the header ("Generate · track") belong to the panel around this body (BottomPanel). The body is two cards
    // with a small title, like the boxes of Casal's bottom panel: what generates, and what belongs to the track.
    for (const auto& card : { generateCard, trackCard })
    {
        g.setColour (theme::panelRaised.withAlpha (0.55f));
        g.fillRoundedRectangle (card.toFloat(), 7.0f);
    }

    g.setColour (theme::textDim);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("G E N E R A T E", generateCard.getX() + 12, generateCard.getY() + 3, 120, 14, juce::Justification::centredLeft);
    g.drawText ("T R A C K", trackCard.getX() + 12, trackCard.getY() + 3, 120, 14, juce::Justification::centredLeft);

    for (const auto& c : advanced ? advancedCaptions : basicCaptions)
    {
        g.setColour (c.bold ? theme::text : theme::textDim);
        g.setFont (juce::FontOptions (12.0f, c.bold ? juce::Font::bold : juce::Font::plain));
        g.drawText (c.text, c.area, juce::Justification::centredLeft, true);
    }

    // Where the track's own settings went, or (on a locked track) why the generators do nothing.
    const bool locked = processorRef.getPattern().getLocked (voice);
    g.setColour (locked ? theme::accent : theme::textDim);
    g.setFont (juce::FontOptions (locked ? 11.5f : 10.5f));
    g.drawFittedText (locked ? juce::String ("Track locked: generators skip it")
                             : advanced ? juce::String ("Track settings: Tracks page (row 2). Basic: Euclid hits and rotation, Random, the dice and Lock.")
                                        : juce::String ("Track settings: Tracks page (row 2). Advanced: Euclid steps and what Random touches."),
                      hintArea, juce::Justification::topLeft, 2);

    if (! advanced)
        paintPreview (g);
}

void GeneratePanel::paintPreview (juce::Graphics& g) const
{
    const auto& pattern = processorRef.getPattern();
    const auto& settings = processorRef.editorMemory.generate;
    const bool locked = pattern.getLocked (voice);
    const auto colour = voiceColour (processorRef.getPattern(), voice);

    // Preview of the euclidean rhythm: one cell per step, hits in the track's colour (the rhythm repeats over the pattern).
    trado::gen::euclid::Bits bits;
    trado::gen::euclid::rhythm (settings.hits, settings.steps, settings.rotation, bits);
    const int n = settings.steps;
    const float gap = n > 32 ? 1.0f : 2.0f;
    const float w = ((float) previewArea.getWidth() - gap * (float) (n - 1)) / (float) n;

    for (int i = 0; i < n; ++i)
    {
        const juce::Rectangle<float> c ((float) previewArea.getX() + (w + gap) * (float) i, (float) previewArea.getY(), w, (float) previewArea.getHeight());
        const auto idle = theme::background.interpolatedWith (colour, i % 4 == 0 ? 0.22f : 0.12f);
        g.setColour (bits[static_cast<size_t> (i)] ? (locked ? colour.withAlpha (0.35f) : colour) : idle);
        g.fillRoundedRectangle (c, juce::jmin (3.0f, w * 0.4f));
    }
}

void GeneratePanel::resized()
{
    // Layout C at 990 px: Generate on the left (two rows), Lock and the hint on the right. Advanced keeps the same height.
    const int w = getWidth();
    const int r1 = 26, r2 = 54;
    const int side = w - 16 - 290; // the right column: Lock and the hint
    const int gr = side - 24;      // right edge of the Generate rows
    generateCard = { 8, 3, side - 12 - 8, getHeight() - 8 };
    trackCard = { side - 4, 3, w - 8 - (side - 4), getHeight() - 8 };

    basicCaptions.clear();
    advancedCaptions.clear();

    // --- Basic: Euclid hits and rotation with the preview, Random density and vary with the dice, and Lock.
    basicCaptions.push_back ({ { 16, r1, 52, 22 }, "Euclid", true });
    basicCaptions.push_back ({ { 16, r2, 56, 22 }, "Random", true });

    // Three columns after the captions: hits / density, rotation / vary, preview / dice. The sliders take what the width leaves.
    const int colA = 76, room = gr - colA;
    const int wA = juce::roundToInt (room * 0.37), wB = juce::roundToInt (room * 0.31);
    const int colB = colA + wA + 12, colC = colB + wB + 12;
    basicCaptions.push_back ({ { colA, r1, 30, 22 }, "Hits", false });
    hitsSlider.setBounds (colA + 32, r1, wA - 32, 22);
    basicCaptions.push_back ({ { colA, r2, 50, 22 }, "Density", false });
    densitySlider.setBounds (colA + 52, r2, wA - 52, 22);
    basicCaptions.push_back ({ { colB, r1, 26, 22 }, "Rot", false });
    rotationSlider.setBounds (colB + 30, r1, wB - 30, 22);
    basicCaptions.push_back ({ { colB, r2, 30, 22 }, "Vary", false });
    varySlider.setBounds (colB + 32, r2, wB - 32, 22);
    previewArea = { colC, r1 + 5, juce::jmax (16, juce::jmin (gr - colC, 180)), 12 };
    diceButton.setBounds (colC, r2 - 2, 30, 26);
    lockButton.setBounds (side + 8, r1 - 2, 110, 24);
    hintArea = { side + 8, r2 + 2, 282, 30 };

    // --- Advanced: what Random touches, then the Euclid steps.
    advancedCaptions.push_back ({ { 16, r1, 56, 22 }, "Random", true });
    const int touchWidths[] = { 36, 36, 52, 52, 52 };
    int tx = colA;

    for (size_t i = 0; i < touchButtons.size(); ++i)
    {
        touchButtons[i]->setBounds (tx, r1, touchWidths[i], 22);
        tx += touchWidths[i] + 3;
    }

    advancedCaptions.push_back ({ { 16, r2, 56, 22 }, "Euclid", true });
    advancedCaptions.push_back ({ { colA, r2, 36, 22 }, "Steps", false });
    const int stepsW = juce::jmin (200, (gr - colA - 40) / 2);
    stepsSlider.setBounds (colA + 40, r2, stepsW, 22);
    const int feelX = colA + 40 + stepsW + 16;
    advancedCaptions.push_back ({ { feelX, r2, 34, 22 }, "Feel", false });
    feelSlider.setBounds (feelX + 36, r2, juce::jmax (40, gr - feelX - 36), 22);
}
