#pragma once

#include "CcLanes.h"
#include "HelpSource.h"
#include "PluginProcessor.h"
#include "StepGrid.h"
#include "Theme.h"

#include <array>
#include <cstdint>
#include <functional>

/** Full-grid CC lanes editor page (E17, D130, Option A): 4 spacious lanes stacked vertically in the grid area,
    with each lane's header aligned to StepGrid::kHeaderWidth and its 16 step columns aligned under StepRuler.
    Left-click/drag paints 0..127 values; Shift+drag draws a linear ramp; Alt+click or double-click resets a step to 0;
    right-click opens lane actions (clear, ramps, fill, reset). Every edit wraps in onEditBegin / onEditEnd for undo. */
class CcLanesView : public juce::Component,
                    public juce::TooltipClient,
                    public HelpSource
{
public:
    explicit CcLanesView (TradoProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    juce::String getTooltip() override;
    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

    void setPage (int newPage);
    int getPage() const noexcept { return page; }

    /** Updates the playhead step (0..63, or -1 when stopped / another part is playing) for one lane. */
    void setPlayingStep (int lane, int step);
    void setPlayingStepAll (int step);

    /** Refreshes the view when the underlying Pattern changed externally (state load, undo, part switch). */
    void syncFromPattern();

    /** Called around every pattern mutation so TradoEditor records a single undo step. */
    std::function<void()> onEditBegin, onEditEnd;
    /** Called when lane enablement or lengths change so TradoEditor refreshes the CC button label and page strip. */
    std::function<void()> onLanesChanged;

    // --- Menus and choice helpers (also public for ui_snapshot testing) ------
    juce::PopupMenu buildCcMenu (int lane) const;
    void applyCcMenuChoice (int lane, int id);

    juce::PopupMenu buildChannelMenu (int lane) const;
    void applyChannelMenuChoice (int lane, int id);

    juce::PopupMenu buildLengthMenu (int lane) const;
    void applyLengthMenuChoice (int lane, int id);

    juce::PopupMenu buildLaneContextMenu (int lane) const;
    void applyLaneContextChoice (int lane, int id);

#if TRADO_UI_SNAPSHOT
    // --- Geometry helpers for ui_snapshot synthetic gestures -----------------
    juce::Rectangle<int> stepRectForSnapshot (int lane, int column) const;
    juce::Rectangle<int> enableRectForSnapshot (int lane) const;
    juce::Rectangle<int> ccSelectorRectForSnapshot (int lane) const;
    juce::Rectangle<int> modeSegmentRectForSnapshot (int lane, bool slideHalf) const;
    juce::Rectangle<int> channelRectForSnapshot (int lane) const;
    juce::Rectangle<int> lengthRectForSnapshot (int lane) const;
#endif

    /** Short display label for a CC number (e.g. "Mod" for 1, "Cutoff" for 74, empty if unnamed). */
    static const char* shortCcName (int ccNumber) noexcept;
    /** Full display name for a CC number in menus (e.g. "Modulation", "Cutoff", empty if unnamed). */
    static const char* fullCcName (int ccNumber) noexcept;
    /** Distinct accent colour for each of the 4 CC lanes. */
    static juce::Colour laneColour (int lane) noexcept;

    static constexpr int kLaneGap = 6;
    static constexpr int kVisibleSteps = StepGrid::kVisibleSteps;

private:
    struct LaneLayout
    {
        juce::Rectangle<float> card;
        juce::Rectangle<float> header;
        juce::Rectangle<float> enablePill;
        juce::Rectangle<float> ccPill;
        juce::Rectangle<float> latchHalf;
        juce::Rectangle<float> slideHalf;
        juce::Rectangle<float> channelPill;
        juce::Rectangle<float> lengthPill;
        juce::Rectangle<float> graph;      // full step area right of header
        juce::Rectangle<float> barsArea;   // inner vertical range where 0..127 bars are drawn
    };

    enum class DragKind { none, paint, ramp, erase };

    LaneLayout layoutForLane (int lane) const;
    int laneAtY (float y) const;
    int columnAtX (const LaneLayout&, float x, bool clamp) const;
    int valueAtY (const LaneLayout&, float y) const;

    void showCcMenu (int lane);
    void showChannelMenu (int lane);
    void showLengthMenu (int lane);
    void showLaneContextMenu (int lane, juce::Point<int> screenPos);

    void finishDrag();
    void applyLaneAction (int lane, int actionId);

    TradoProcessor& processorRef;
    int page = 0;
    std::array<int, static_cast<std::size_t> (trado::cc::kNumLanes)> playingStep { -1, -1, -1, -1 };

    // Active mouse drag state (message thread only).
    DragKind dragKind = DragKind::none;
    int dragLane = -1;
    int dragAnchorStep = -1;
    int dragAnchorValue = 0;
    int dragLastStep = -1;
    int dragLastValue = 0;
    int dragCurrentStep = -1;
    int dragCurrentValue = 0;
    std::array<int, static_cast<std::size_t> (trado::kMaxSteps)> dragSnapshot {};
};
