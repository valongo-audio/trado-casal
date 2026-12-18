#pragma once

#include "LiveGenerate.h"
#include "PluginProcessor.h"
#include "Theme.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

/** The body of the Sequencer panel (E10.6, layout C), under BottomPanel's header: Generate for the selected track, on two faces of the same
    height. Basic: the Euclid hits and rotation (with the preview), Random's density, Vary, the dice and Lock. Advanced: the Euclid steps and
    what Random touches. The track's own settings are on the grid's Tracks page. The face is view state (EditorMemory), not saved in the
    project. Writes straight to the Pattern atomics; every generator gesture is one undoable edit. */
class GeneratePanel : public juce::Component
{
public:
    GeneratePanel (TradoProcessor&, trado::icons::Cache&);

    /** Called around each generator gesture, so the editor can undo it as one step. */
    std::function<void()> onEditBegin, onEditEnd;

    /** Called after a generator changed the pattern (the grid has to repaint) and after the lock of a track changed. */
    std::function<void()> onPatternChanged;

    /** Shows the Basic or the Advanced face (remembered in EditorMemory for the session). The switch is in the panel's header (BottomPanel). */
    void setAdvanced (bool advanced);
    bool isAdvanced() const noexcept { return advanced; }

    /** Generates for `voice` (the selected track). */
    void setVoice (int voice);

    /** Refreshes every control from the Pattern and the settings (a host may have loaded a state). Cheap: called from the editor's timer. */
    void sync();

#if TRADO_UI_SNAPSHOT
    /** Makes the seeds of the following gestures a fixed sequence (first, first + 1, ...) instead of random ones, so the snapshot tool's
        results repeat from run to run. 0 = random again. */
    void setSeedsForSnapshot (std::uint32_t first) noexcept { snapshotSeed = first; }
#endif

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateControls();
    void paintPreview (juce::Graphics&) const;
    std::uint32_t newSeed();
    void liveBegin (trado::gen::Mode mode);
    void liveChange (trado::gen::Mode mode);
    void liveEnd();

    /** A text the panel paints (the label left of a control) on one face. */
    struct Caption
    {
        juce::Rectangle<int> area;
        juce::String text;
        bool bold = false;
    };

    TradoProcessor& processorRef;
    trado::icons::Cache& icons;
    int voice = 0;
    bool advanced = false;

    std::vector<Caption> basicCaptions, advancedCaptions; // laid out in resized()
    juce::Rectangle<int> generateCard, trackCard; // the two cards of the body, laid out in resized()
    juce::Rectangle<int> hintArea; // where the track settings are now (or, on a locked track, that the generators skip it)

    // Basic: hits, rotation, density, vary, dice, lock; Advanced: Euclid steps and what Random touches.
    juce::Slider hitsSlider, stepsSlider, rotationSlider, densitySlider, varySlider, feelSlider;
    std::array<std::unique_ptr<trado::theme::IconButton>, 5> touchButtons; // On, Velocity, Chance, Repeat, Condition
    trado::theme::IconButton diceButton { icons, trado::IconId::dice }; // new seed for the live generation
    trado::theme::IconButton lockButton { icons, trado::IconId::lock, "Lock track" };
    juce::Rectangle<int> previewArea;
    bool shownLocked = false;
    std::array<std::uint32_t, 5> shownPreview {}; // hits, steps, rotation, lock and colour the preview was last painted with
    // Live Generate: the gesture of a Generate slider (or the dice) regenerates the track from its state before the gesture.
    trado::gen::LiveSession liveSession;
    trado::gen::Mode liveMode = trado::gen::Mode::randomise; // what the last moved slider generates; the dice repeats it
    std::uint32_t liveSeed = 0;
#if TRADO_UI_SNAPSHOT
    std::uint32_t snapshotSeed = 0; // setSeedsForSnapshot: the next seed, counting up; 0 = random
#endif
    bool updatingGenerate = false; // the controls are being refreshed from the settings: do not write back

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GeneratePanel)
};
