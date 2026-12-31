#include "CcLanesView.h"

#include <algorithm>
#include <cmath>

namespace theme = trado::theme;
namespace cc = trado::cc;

namespace
{
struct CommonCc
{
    int number;
    const char* shortName;
    const char* fullName;
};

constexpr std::array<CommonCc, 10> kCommonCcs {{
    { 1,  "Mod",    "Modulation" },
    { 2,  "Breath", "Breath" },
    { 7,  "Vol",    "Volume" },
    { 10, "Pan",    "Pan" },
    { 11, "Expr",   "Expression" },
    { 64, "Sust",   "Sustain" },
    { 71, "Res",    "Resonance" },
    { 72, "Rel",    "Release" },
    { 73, "Atk",    "Attack" },
    { 74, "Cutoff", "Cutoff" }
}};

// Popup menu IDs (non-zero, non-overlapping ranges).
constexpr int kCcNumberBase = 1000;   // 1000 + ccNumber (0..127)
constexpr int kActionClear = 2001;
constexpr int kActionFill64 = 2002;
constexpr int kActionRampUp = 2003;
constexpr int kActionRampDown = 2004;
constexpr int kActionResetLane = 2005;
constexpr int kActionToggleEnable = 2006;
constexpr int kActionToggleMode = 2007;

constexpr int kChannelGlobal = 3000;
constexpr int kChannelBase = 3001;    // 3001..3016 -> ch 1..16

constexpr int kLengthFollow = 4000;
constexpr int kLengthBase = 4001;     // 4001..4064 -> len 1..64

constexpr std::array<int, 10> kQuickLengths { 4, 6, 8, 12, 16, 20, 24, 32, 48, 64 };

const juce::Colour kGraphBg { 0xff1c1c22 };
const juce::Colour kBorder { 0xff363640 };
const juce::Colour kGridGuide { 0xff282832 };

int linearInterp (int step0, int val0, int step1, int val1, int step) noexcept
{
    if (step0 == step1)
        return std::clamp (val1, cc::kMinValue, cc::kMaxValue);

    const float t = static_cast<float> (step - step0) / static_cast<float> (step1 - step0);
    return std::clamp (static_cast<int> (std::lround (static_cast<float> (val0) + (static_cast<float> (val1 - val0)) * t)),
                       cc::kMinValue, cc::kMaxValue);
}
} // namespace

CcLanesView::CcLanesView (TradoProcessor& p) : processorRef (p)
{
}

const char* CcLanesView::shortCcName (int ccNumber) noexcept
{
    for (const auto& entry : kCommonCcs)
        if (entry.number == ccNumber)
            return entry.shortName;

    return "";
}

const char* CcLanesView::fullCcName (int ccNumber) noexcept
{
    for (const auto& entry : kCommonCcs)
        if (entry.number == ccNumber)
            return entry.fullName;

    return "";
}

juce::Colour CcLanesView::laneColour (int lane) noexcept
{
    switch (lane)
    {
        case 0:  return juce::Colour (0xff3fb7c9u); // cyan
        case 1:  return juce::Colour (0xffe8a33du); // amber
        case 2:  return juce::Colour (0xff9d79e6u); // violet
        default: return juce::Colour (0xff63b87au); // green
    }
}

void CcLanesView::setPage (int newPage)
{
    const int maxPage = juce::jmax (0, processorRef.getPattern().getCcGridSteps() / kVisibleSteps - 1);
    const int clamped = juce::jlimit (0, maxPage, newPage);

    if (clamped != page)
    {
        finishDrag();
        page = clamped;
        repaint();
    }
}

void CcLanesView::setPlayingStep (int lane, int step)
{
    if (! cc::isValidLane (lane))
        return;

    const auto idx = static_cast<std::size_t> (lane);

    if (playingStep[idx] != step)
    {
        playingStep[idx] = step;
        repaint();
    }
}

void CcLanesView::setPlayingStepAll (int step)
{
    bool changed = false;

    for (auto& s : playingStep)
    {
        if (s != step)
        {
            s = step;
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void CcLanesView::syncFromPattern()
{
    setPage (page);
    repaint();
}

CcLanesView::LaneLayout CcLanesView::layoutForLane (int lane) const
{
    LaneLayout l;
    const auto bounds = getLocalBounds().toFloat();

    if (! cc::isValidLane (lane) || bounds.isEmpty())
        return l;

    const float totalGap = static_cast<float> (kLaneGap * (cc::kNumLanes - 1));
    const float laneH = juce::jmax (56.0f, (bounds.getHeight() - totalGap) / static_cast<float> (cc::kNumLanes));
    const float y = bounds.getY() + (laneH + static_cast<float> (kLaneGap)) * static_cast<float> (lane);

    l.card = { bounds.getX(), y, bounds.getWidth(), laneH };

    const float headerW = static_cast<float> (StepGrid::kHeaderWidth);
    l.header = { l.card.getX(), l.card.getY(), juce::jmax (0.0f, headerW - 6.0f), l.card.getHeight() };
    l.graph = { l.card.getX() + headerW, l.card.getY(), juce::jmax (0.0f, l.card.getWidth() - headerW), l.card.getHeight() };
    l.barsArea = l.graph.withTrimmedTop (15.0f).withTrimmedBottom (4.0f);

    // Two centred rows of compact controls inside the left header card.
    const float innerX = l.header.getX() + 10.0f;
    const float innerW = juce::jmax (0.0f, l.header.getWidth() - 18.0f);
    const float row1H = 26.0f;
    const float row2H = 24.0f;
    const float rowGap = 7.0f;
    const float stackH = row1H + rowGap + row2H;
    const float topY = l.header.getY() + std::floor ((l.header.getHeight() - stackH) * 0.5f);

    // Row 1: ON/OFF pill + CC number selector pill.
    constexpr float enableW = 44.0f;
    constexpr float gap = 6.0f;
    l.enablePill = { innerX, topY, enableW, row1H };
    l.ccPill = { innerX + enableW + gap, topY, juce::jmax (0.0f, innerW - enableW - gap), row1H };

    // Row 2: Latch|Slide segmented pill + Ch pill + Len pill.
    const float row2Y = topY + row1H + rowGap;
    constexpr float modeW = 94.0f;
    constexpr float chW = 58.0f;
    const float lenW = juce::jmax (0.0f, innerW - modeW - chW - 2.0f * gap);

    l.latchHalf = { innerX, row2Y, modeW * 0.5f, row2H };
    l.slideHalf = { innerX + modeW * 0.5f, row2Y, modeW * 0.5f, row2H };
    l.channelPill = { innerX + modeW + gap, row2Y, chW, row2H };
    l.lengthPill = { innerX + modeW + gap + chW + gap, row2Y, lenW, row2H };

    return l;
}

int CcLanesView::laneAtY (float y) const
{
    for (int lane = 0; lane < cc::kNumLanes; ++lane)
    {
        const auto l = layoutForLane (lane);

        if (y >= l.card.getY() && y <= l.card.getBottom())
            return lane;
    }

    return -1;
}

int CcLanesView::columnAtX (const LaneLayout& l, float x, bool clamp) const
{
    if (l.graph.getWidth() <= 0.0f)
        return -1;

    if (! clamp && (x < l.graph.getX() || x > l.graph.getRight()))
        return -1;

    const float rel = (x - l.graph.getX()) / l.graph.getWidth();
    const int col = static_cast<int> (std::floor (rel * static_cast<float> (kVisibleSteps)));
    return juce::jlimit (0, kVisibleSteps - 1, col);
}

int CcLanesView::valueAtY (const LaneLayout& l, float y) const
{
    if (l.barsArea.getHeight() <= 0.0f)
        return 0;

    const float t = 1.0f - juce::jlimit (0.0f, 1.0f, (y - l.barsArea.getY()) / l.barsArea.getHeight());
    return juce::jlimit (cc::kMinValue, cc::kMaxValue, static_cast<int> (std::lround (t * static_cast<float> (cc::kMaxValue))));
}

void CcLanesView::resized()
{
}

void CcLanesView::paint (juce::Graphics& g)
{
    const auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    const juce::String caret = juce::String::charToString (0x25be);

    for (int lane = 0; lane < cc::kNumLanes; ++lane)
    {
        const auto l = layoutForLane (lane);

        if (l.card.isEmpty())
            continue;

        const bool enabled = pattern.getCcEnabled (lane);
        const int ccNum = pattern.getCcNumber (lane);
        const int ch = pattern.getCcChannel (lane);
        const auto mode = pattern.getCcMode (lane);
        const int ownLen = pattern.getCcLength (lane);
        const int effLen = pattern.getEffectiveCcLengthAt (slot, lane);
        const auto col = laneColour (lane);
        const auto accent = enabled ? col : col.withAlpha (0.35f);

        // --- Left header card ------------------------------------------------
        g.setColour (enabled ? theme::panel : theme::panel.withAlpha (0.70f));
        g.fillRoundedRectangle (l.header, 5.0f);
        g.setColour (kBorder.withAlpha (enabled ? 0.85f : 0.45f));
        g.drawRoundedRectangle (l.header.reduced (0.5f), 5.0f, 1.0f);

        // Colour accent bar on the left edge of the header.
        g.setColour (accent);
        g.fillRoundedRectangle (l.header.getX() + 1.0f, l.header.getY() + 6.0f, 3.0f, l.header.getHeight() - 12.0f, 1.5f);

        // ON / OFF pill.
        g.setColour (enabled ? col : theme::panelRaised);
        g.fillRoundedRectangle (l.enablePill, 4.0f);
        g.setColour (enabled ? theme::background : theme::textDim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (enabled ? "ON" : "OFF", l.enablePill, juce::Justification::centred, false);

        // CC selector pill.
        g.setColour (theme::panelRaised);
        g.fillRoundedRectangle (l.ccPill, 4.0f);
        g.setColour (kBorder.withAlpha (0.75f));
        g.drawRoundedRectangle (l.ccPill.reduced (0.5f), 4.0f, 1.0f);

        const char* shortName = shortCcName (ccNum);
        juce::String ccText = "CC " + juce::String (ccNum);
        if (*shortName != 0)
            ccText += "  " + juce::String (shortName);

        g.setColour (enabled ? theme::text : theme::textDim);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (ccText, l.ccPill.reduced (8.0f, 0.0f).withTrimmedRight (12.0f), juce::Justification::centredLeft, true);
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText (caret, l.ccPill.reduced (6.0f, 0.0f), juce::Justification::centredRight, false);

        // Latch | Slide segmented pill.
        const auto modeBounds = l.latchHalf.getUnion (l.slideHalf);
        g.setColour (theme::background.withAlpha (0.75f));
        g.fillRoundedRectangle (modeBounds, 4.0f);

        const bool isSlide = mode == cc::Mode::slide;
        const auto activeHalf = isSlide ? l.slideHalf : l.latchHalf;
        g.setColour (enabled ? col.withAlpha (0.26f) : theme::panelRaised);
        g.fillRoundedRectangle (activeHalf.reduced (1.5f), 3.0f);

        g.setColour (kBorder.withAlpha (0.75f));
        g.drawRoundedRectangle (modeBounds.reduced (0.5f), 4.0f, 1.0f);

        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        const auto offSelectedText = theme::textDim.interpolatedWith (theme::text, 0.35f);
        g.setColour (! isSlide ? (enabled ? col : offSelectedText) : theme::textDim);
        g.drawText ("Latch", l.latchHalf, juce::Justification::centred, false);
        g.setColour (isSlide ? (enabled ? col : offSelectedText) : theme::textDim);
        g.drawText ("Slide", l.slideHalf, juce::Justification::centred, false);

        // Channel pill.
        g.setColour (theme::panelRaised);
        g.fillRoundedRectangle (l.channelPill, 4.0f);
        g.setColour (kBorder.withAlpha (0.65f));
        g.drawRoundedRectangle (l.channelPill.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (ch == cc::kFollowGlobalChannel ? theme::textDim : (enabled ? theme::text : theme::textDim));
        g.setFont (juce::FontOptions (10.5f));
        const juce::String chText = ch == cc::kFollowGlobalChannel ? "Ch G" : ("Ch " + juce::String (ch));
        g.drawText (chText, l.channelPill.reduced (4.0f, 0.0f), juce::Justification::centred, false);

        // Length pill.
        g.setColour (theme::panelRaised);
        g.fillRoundedRectangle (l.lengthPill, 4.0f);
        g.setColour (kBorder.withAlpha (0.65f));
        g.drawRoundedRectangle (l.lengthPill.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (ownLen == cc::kFollowPartLength ? theme::textDim : (enabled ? theme::text : theme::textDim));
        const juce::String lenText = ownLen == cc::kFollowPartLength ? "Len Part" : ("Len " + juce::String (ownLen));
        g.drawText (lenText, l.lengthPill.reduced (4.0f, 0.0f), juce::Justification::centred, false);

        // --- Right step graph area -------------------------------------------
        g.setColour (kGraphBg);
        g.fillRoundedRectangle (l.graph, 5.0f);
        g.setColour (kBorder.withAlpha (enabled ? 0.70f : 0.40f));
        g.drawRoundedRectangle (l.graph.reduced (0.5f), 5.0f, 1.0f);

        // Subtle horizontal 25 / 50 / 75 % reference guides.
        g.setColour (kGridGuide);

        for (float frac : { 0.25f, 0.50f, 0.75f })
        {
            const float gy = l.barsArea.getBottom() - l.barsArea.getHeight() * frac;
            g.drawHorizontalLine (juce::roundToInt (gy), l.graph.getX() + 2.0f, l.graph.getRight() - 2.0f);
        }

        const float colW = l.graph.getWidth() / static_cast<float> (kVisibleSteps);
        const int baseStep = page * kVisibleSteps;

        // Beat separators (every 4 columns).
        for (int c = 1; c < kVisibleSteps; ++c)
        {
            const float gx = l.graph.getX() + colW * static_cast<float> (c);
            g.setColour (c % 4 == 0 ? kBorder.withAlpha (0.75f) : kGridGuide.withAlpha (0.60f));
            g.drawVerticalLine (juce::roundToInt (gx), l.graph.getY() + 2.0f, l.graph.getBottom() - 2.0f);
        }

        // Draw step bars and numeric readouts.
        juce::Path curve;
        bool curveStarted = false;

        for (int c = 0; c < kVisibleSteps; ++c)
        {
            const int step = baseStep + c;
            const bool inLoop = step < effLen;
            const int val = pattern.getCcValueAt (slot, lane, step);
            const float frac = static_cast<float> (val) / static_cast<float> (cc::kMaxValue);

            const float cellX = l.graph.getX() + colW * static_cast<float> (c);
            const juce::Rectangle<float> colRect (cellX, l.graph.getY(), colW, l.graph.getHeight());

            if (! inLoop)
            {
                g.setColour (theme::background.withAlpha (0.52f));
                g.fillRect (colRect.reduced (0.5f, 1.0f));
            }
            else if ((c / 4) % 2 == 1)
            {
                g.setColour (theme::panel.withAlpha (0.18f));
                g.fillRect (colRect.reduced (0.5f, 1.0f));
            }

            const float barTop = l.barsArea.getBottom() - l.barsArea.getHeight() * frac;
            const float barH = l.barsArea.getBottom() - barTop;

            if (val > 0)
            {
                const juce::Rectangle<float> barRect (cellX + 2.5f, barTop, juce::jmax (2.0f, colW - 5.0f), barH);
                const float fillAlpha = enabled ? (inLoop ? 0.34f : 0.14f) : (inLoop ? 0.13f : 0.06f);
                g.setColour (col.withAlpha (fillAlpha));
                g.fillRoundedRectangle (barRect, 2.0f);

                const float capAlpha = enabled ? (inLoop ? 0.95f : 0.35f) : (inLoop ? 0.38f : 0.18f);
                g.setColour (col.withAlpha (capAlpha));
                g.fillRect (barRect.getX(), barTop, barRect.getWidth(), juce::jmin (2.0f, juce::jmax (1.5f, barH)));
            }

            // Small numeric readout at the top of the column.
            g.setFont (juce::FontOptions (9.5f));
            const float textAlpha = val > 0 ? (enabled && inLoop ? 0.85f : 0.38f) : (inLoop ? 0.25f : 0.12f);
            g.setColour (theme::text.withAlpha (textAlpha));
            g.drawText (juce::String (val), juce::Rectangle<float> (cellX, l.graph.getY() + 2.0f, colW, 12.0f), juce::Justification::centred, false);

            // Overlay curve across active in-loop columns.
            if (inLoop)
            {
                const float cx = cellX + colW * 0.5f;

                if (isSlide)
                {
                    if (! curveStarted)
                    {
                        curve.startNewSubPath (cx, barTop);
                        curveStarted = true;
                    }
                    else
                    {
                        curve.lineTo (cx, barTop);
                    }
                }
                else
                {
                    if (! curveStarted)
                    {
                        curve.startNewSubPath (cellX + 2.0f, barTop);
                        curveStarted = true;
                    }
                    else
                    {
                        curve.lineTo (cellX + 2.0f, barTop);
                    }

                    curve.lineTo (cellX + colW - 2.0f, barTop);
                }
            }

            // Playhead highlight on the currently playing step of this lane.
            if (playingStep[static_cast<std::size_t> (lane)] == step && inLoop)
            {
                g.setColour (juce::Colours::white.withAlpha (enabled ? 0.85f : 0.35f));
                g.drawRoundedRectangle (colRect.reduced (1.5f, 1.5f), 3.0f, 1.6f);
            }
        }

        if (curveStarted)
        {
            g.setColour (col.withAlpha (enabled ? 0.82f : 0.28f));
            g.strokePath (curve, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Loop end boundary marker when the lane loops mid-page.
        if (effLen > baseStep && effLen < baseStep + kVisibleSteps)
        {
            const float bx = l.graph.getX() + colW * static_cast<float> (effLen - baseStep);
            g.setColour (col.withAlpha (enabled ? 0.70f : 0.30f));
            g.fillRect (bx - 1.0f, l.graph.getY() + 2.0f, 2.0f, l.graph.getHeight() - 4.0f);
        }
    }
}

void CcLanesView::mouseDown (const juce::MouseEvent& e)
{
    const auto pt = e.position;
    const int lane = laneAtY (pt.y);

    if (lane < 0)
        return;

    const auto l = layoutForLane (lane);

    if (e.mods.isPopupMenu())
    {
        showLaneContextMenu (lane, e.getScreenPosition());
        return;
    }

    // Header control hit tests.
    if (l.enablePill.contains (pt))
    {
        if (onEditBegin) onEditBegin();
        auto& pattern = processorRef.getPattern();
        pattern.setCcEnabled (lane, ! pattern.getCcEnabled (lane));
        if (onEditEnd) onEditEnd();
        if (onLanesChanged) onLanesChanged();
        repaint();
        return;
    }

    if (l.ccPill.contains (pt))
    {
        showCcMenu (lane);
        return;
    }

    if (l.latchHalf.contains (pt))
    {
        auto& pattern = processorRef.getPattern();

        if (pattern.getCcMode (lane) != cc::Mode::latch)
        {
            if (onEditBegin) onEditBegin();
            pattern.setCcMode (lane, cc::Mode::latch);
            if (onEditEnd) onEditEnd();
            repaint();
        }

        return;
    }

    if (l.slideHalf.contains (pt))
    {
        auto& pattern = processorRef.getPattern();

        if (pattern.getCcMode (lane) != cc::Mode::slide)
        {
            if (onEditBegin) onEditBegin();
            pattern.setCcMode (lane, cc::Mode::slide);
            if (onEditEnd) onEditEnd();
            repaint();
        }

        return;
    }

    if (l.channelPill.contains (pt))
    {
        showChannelMenu (lane);
        return;
    }

    if (l.lengthPill.contains (pt))
    {
        showLengthMenu (lane);
        return;
    }

    // Step graph gestures.
    if (! l.graph.contains (pt))
        return;

    const int col = columnAtX (l, pt.x, false);

    if (col < 0)
        return;

    const int step = page * kVisibleSteps + col;

    if (step < 0 || step >= trado::kMaxSteps)
        return;

    auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();

    if (onEditBegin)
        onEditBegin();

    dragLane = lane;
    dragAnchorStep = step;
    dragLastStep = step;
    dragCurrentStep = step;

    if (e.mods.isAltDown())
    {
        dragKind = DragKind::erase;
        dragAnchorValue = 0;
        dragLastValue = 0;
        dragCurrentValue = 0;
        pattern.setCcValueAt (slot, lane, step, 0);
    }
    else if (e.mods.isShiftDown())
    {
        dragKind = DragKind::ramp;

        for (int s = 0; s < trado::kMaxSteps; ++s)
            dragSnapshot[static_cast<std::size_t> (s)] = pattern.getCcValueAt (slot, lane, s);

        const int v = valueAtY (l, pt.y);
        dragAnchorValue = v;
        dragLastValue = v;
        dragCurrentValue = v;
        pattern.setCcValueAt (slot, lane, step, v);
    }
    else
    {
        dragKind = DragKind::paint;
        const int v = valueAtY (l, pt.y);
        dragAnchorValue = v;
        dragLastValue = v;
        dragCurrentValue = v;
        pattern.setCcValueAt (slot, lane, step, v);
    }

    repaint();
}

void CcLanesView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragKind == DragKind::none || ! cc::isValidLane (dragLane))
        return;

    const auto l = layoutForLane (dragLane);
    const int col = columnAtX (l, e.position.x, true);

    if (col < 0)
        return;

    const int step = juce::jlimit (0, trado::kMaxSteps - 1, page * kVisibleSteps + col);
    auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();

    if (dragKind == DragKind::erase)
    {
        const int lo = std::min (dragLastStep, step);
        const int hi = std::max (dragLastStep, step);

        for (int s = lo; s <= hi; ++s)
            pattern.setCcValueAt (slot, dragLane, s, 0);

        dragLastStep = step;
        dragCurrentStep = step;
        dragCurrentValue = 0;
    }
    else if (dragKind == DragKind::ramp)
    {
        const int v = valueAtY (l, e.position.y);

        // Restore snapshot first so sweeping back and forth keeps a clean straight ramp.
        for (int s = 0; s < trado::kMaxSteps; ++s)
            pattern.setCcValueAt (slot, dragLane, s, dragSnapshot[static_cast<std::size_t> (s)]);

        const int lo = std::min (dragAnchorStep, step);
        const int hi = std::max (dragAnchorStep, step);

        for (int s = lo; s <= hi; ++s)
            pattern.setCcValueAt (slot, dragLane, s, linearInterp (dragAnchorStep, dragAnchorValue, step, v, s));

        dragLastStep = step;
        dragLastValue = v;
        dragCurrentStep = step;
        dragCurrentValue = v;
    }
    else if (dragKind == DragKind::paint)
    {
        const int v = valueAtY (l, e.position.y);
        const int lo = std::min (dragLastStep, step);
        const int hi = std::max (dragLastStep, step);

        for (int s = lo; s <= hi; ++s)
            pattern.setCcValueAt (slot, dragLane, s, linearInterp (dragLastStep, dragLastValue, step, v, s));

        dragLastStep = step;
        dragLastValue = v;
        dragCurrentStep = step;
        dragCurrentValue = v;
    }

    repaint();
}

void CcLanesView::mouseUp (const juce::MouseEvent&)
{
    finishDrag();
}

void CcLanesView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto pt = e.position;
    const int lane = laneAtY (pt.y);

    if (lane < 0)
        return;

    const auto l = layoutForLane (lane);

    if (! l.graph.contains (pt))
        return;

    const int col = columnAtX (l, pt.x, false);

    if (col < 0)
        return;

    const int step = page * kVisibleSteps + col;

    if (step >= 0 && step < trado::kMaxSteps)
    {
        if (onEditBegin) onEditBegin();
        processorRef.getPattern().setCcValueAt (processorRef.getPattern().getSelectedPattern(), lane, step, 0);
        if (onEditEnd) onEditEnd();
        repaint();
    }
}

void CcLanesView::finishDrag()
{
    if (dragKind == DragKind::none)
        return;

    dragKind = DragKind::none;
    dragLane = -1;

    if (onEditEnd)
        onEditEnd();
}

juce::PopupMenu CcLanesView::buildCcMenu (int lane) const
{
    juce::PopupMenu menu;

    if (! cc::isValidLane (lane))
        return menu;

    const int current = processorRef.getPattern().getCcNumber (lane);

    menu.addSectionHeader ("Common MIDI CC");

    for (const auto& entry : kCommonCcs)
        menu.addItem (kCcNumberBase + entry.number,
                      "CC " + juce::String (entry.number) + " - " + juce::String (entry.fullName),
                      true, current == entry.number);

    menu.addSeparator();
    menu.addSectionHeader ("All CC (0-127)");

    for (int group = 0; group < 4; ++group)
    {
        const int lo = group * 32;
        const int hi = lo + 31;
        juce::PopupMenu sub;

        for (int n = lo; n <= hi; ++n)
        {
            const char* name = fullCcName (n);
            juce::String label = "CC " + juce::String (n);
            if (*name != 0)
                label += " - " + juce::String (name);
            sub.addItem (kCcNumberBase + n, label, true, current == n);
        }

        menu.addSubMenu (juce::String (lo) + "-" + juce::String (hi), sub);
    }

    menu.addSeparator();
    menu.addItem (kActionRampUp, "Ramp 0 -> 127");
    menu.addItem (kActionRampDown, "Ramp 127 -> 0");
    menu.addItem (kActionFill64, "Fill 64 (center)");
    menu.addItem (kActionClear, "Clear lane (all 0)");
    menu.addSeparator();
    menu.addItem (kActionResetLane, "Reset lane defaults");

    return menu;
}

void CcLanesView::applyCcMenuChoice (int lane, int id)
{
    if (! cc::isValidLane (lane) || id <= 0)
        return;

    if (id >= kCcNumberBase && id < kCcNumberBase + 128)
    {
        const int ccNum = id - kCcNumberBase;
        auto& pattern = processorRef.getPattern();

        if (pattern.getCcNumber (lane) != ccNum)
        {
            if (onEditBegin) onEditBegin();
            pattern.setCcNumber (lane, ccNum);
            if (onEditEnd) onEditEnd();
            repaint();
        }

        return;
    }

    applyLaneAction (lane, id);
}

juce::PopupMenu CcLanesView::buildChannelMenu (int lane) const
{
    juce::PopupMenu menu;

    if (! cc::isValidLane (lane))
        return menu;

    const auto& pattern = processorRef.getPattern();
    const int current = pattern.getCcChannel (lane);
    const int globalCh = pattern.getMidiChannel();

    menu.addItem (kChannelGlobal, "Global (Ch " + juce::String (globalCh) + ")", true, current == cc::kFollowGlobalChannel);
    menu.addSeparator();

    for (int ch = 1; ch <= 16; ++ch)
        menu.addItem (kChannelBase + (ch - 1), "Channel " + juce::String (ch), true, current == ch);

    return menu;
}

void CcLanesView::applyChannelMenuChoice (int lane, int id)
{
    if (! cc::isValidLane (lane) || id <= 0)
        return;

    int newCh = cc::kFollowGlobalChannel;

    if (id == kChannelGlobal)
        newCh = cc::kFollowGlobalChannel;
    else if (id >= kChannelBase && id < kChannelBase + 16)
        newCh = (id - kChannelBase) + 1;
    else
        return;

    auto& pattern = processorRef.getPattern();

    if (pattern.getCcChannel (lane) != newCh)
    {
        if (onEditBegin) onEditBegin();
        pattern.setCcChannel (lane, newCh);
        if (onEditEnd) onEditEnd();
        repaint();
    }
}

juce::PopupMenu CcLanesView::buildLengthMenu (int lane) const
{
    juce::PopupMenu menu;

    if (! cc::isValidLane (lane))
        return menu;

    const auto& pattern = processorRef.getPattern();
    const int current = pattern.getCcLength (lane);

    menu.addItem (kLengthFollow, "Follow part (" + juce::String (pattern.getNumSteps()) + " steps)", true, current == cc::kFollowPartLength);
    menu.addSeparator();

    for (int len : kQuickLengths)
        menu.addItem (kLengthBase + (len - 1), juce::String (len) + " steps", true, current == len);

    menu.addSeparator();

    for (int group = 0; group < 4; ++group)
    {
        const int lo = group * 16 + 1;
        const int hi = lo + 15;
        juce::PopupMenu sub;

        for (int len = lo; len <= hi; ++len)
            sub.addItem (kLengthBase + (len - 1), juce::String (len), true, current == len);

        menu.addSubMenu ("All (" + juce::String (lo) + "-" + juce::String (hi) + ")", sub);
    }

    return menu;
}

void CcLanesView::applyLengthMenuChoice (int lane, int id)
{
    if (! cc::isValidLane (lane) || id <= 0)
        return;

    int newLen = cc::kFollowPartLength;

    if (id == kLengthFollow)
        newLen = cc::kFollowPartLength;
    else if (id >= kLengthBase && id < kLengthBase + trado::kMaxSteps)
        newLen = (id - kLengthBase) + 1;
    else
        return;

    auto& pattern = processorRef.getPattern();

    if (pattern.getCcLength (lane) != newLen)
    {
        if (onEditBegin) onEditBegin();
        pattern.setCcLength (lane, newLen);
        if (onEditEnd) onEditEnd();
        if (onLanesChanged) onLanesChanged();
        repaint();
    }
}

juce::PopupMenu CcLanesView::buildLaneContextMenu (int lane) const
{
    juce::PopupMenu menu;

    if (! cc::isValidLane (lane))
        return menu;

    const auto& pattern = processorRef.getPattern();
    const bool enabled = pattern.getCcEnabled (lane);
    const bool isSlide = pattern.getCcMode (lane) == cc::Mode::slide;

    menu.addSectionHeader ("Lane " + juce::String (lane + 1) + " (CC " + juce::String (pattern.getCcNumber (lane)) + ")");
    menu.addItem (kActionToggleEnable, enabled ? "Disable lane" : "Enable lane");
    menu.addItem (kActionToggleMode, isSlide ? "Switch to Latch" : "Switch to Slide");
    menu.addSeparator();
    menu.addItem (kActionRampUp, "Ramp 0 -> 127");
    menu.addItem (kActionRampDown, "Ramp 127 -> 0");
    menu.addItem (kActionFill64, "Fill 64 (center)");
    menu.addItem (kActionClear, "Clear lane (all 0)");
    menu.addSeparator();
    menu.addItem (kActionResetLane, "Reset lane defaults");

    return menu;
}

void CcLanesView::applyLaneContextChoice (int lane, int id)
{
    applyLaneAction (lane, id);
}

void CcLanesView::applyLaneAction (int lane, int id)
{
    if (! cc::isValidLane (lane))
        return;

    auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    const int effLen = pattern.getEffectiveCcLengthAt (slot, lane);

    if (id == kActionToggleEnable)
    {
        if (onEditBegin) onEditBegin();
        pattern.setCcEnabled (lane, ! pattern.getCcEnabled (lane));
        if (onEditEnd) onEditEnd();
        if (onLanesChanged) onLanesChanged();
        repaint();
    }
    else if (id == kActionToggleMode)
    {
        if (onEditBegin) onEditBegin();
        pattern.setCcMode (lane, pattern.getCcMode (lane) == cc::Mode::slide ? cc::Mode::latch : cc::Mode::slide);
        if (onEditEnd) onEditEnd();
        repaint();
    }
    else if (id == kActionClear)
    {
        if (onEditBegin) onEditBegin();

        for (int s = 0; s < trado::kMaxSteps; ++s)
            pattern.setCcValueAt (slot, lane, s, 0);

        if (onEditEnd) onEditEnd();
        repaint();
    }
    else if (id == kActionFill64)
    {
        if (onEditBegin) onEditBegin();

        for (int s = 0; s < effLen; ++s)
            pattern.setCcValueAt (slot, lane, s, 64);

        if (onEditEnd) onEditEnd();
        repaint();
    }
    else if (id == kActionRampUp || id == kActionRampDown)
    {
        if (onEditBegin) onEditBegin();

        const int v0 = id == kActionRampUp ? 0 : cc::kMaxValue;
        const int v1 = id == kActionRampUp ? cc::kMaxValue : 0;

        for (int s = 0; s < effLen; ++s)
            pattern.setCcValueAt (slot, lane, s, linearInterp (0, v0, juce::jmax (0, effLen - 1), v1, s));

        if (onEditEnd) onEditEnd();
        repaint();
    }
    else if (id == kActionResetLane)
    {
        if (onEditBegin) onEditBegin();
        pattern.setCcEnabled (lane, false);
        pattern.setCcNumber (lane, cc::kDefaultNumbers[static_cast<std::size_t> (lane)]);
        pattern.setCcChannel (lane, cc::kFollowGlobalChannel);
        pattern.setCcMode (lane, cc::Mode::latch);
        pattern.setCcLength (lane, cc::kFollowPartLength);

        for (int s = 0; s < trado::kMaxSteps; ++s)
            pattern.setCcValueAt (slot, lane, s, 0);

        if (onEditEnd) onEditEnd();
        if (onLanesChanged) onLanesChanged();
        repaint();
    }
}

void CcLanesView::showCcMenu (int lane)
{
    const auto l = layoutForLane (lane);
    const auto self = juce::Component::SafePointer<CcLanesView> (this);
    const auto target = localAreaToGlobal (l.ccPill.toNearestInt());

    trado::ui::menus::show (buildCcMenu (lane), *this, juce::PopupMenu::Options().withTargetScreenArea (target),
                                                       [self, lane] (int id)
                                                       {
                                                           if (self != nullptr && id != 0)
                                                               self->applyCcMenuChoice (lane, id);
                                                       });
}

void CcLanesView::showChannelMenu (int lane)
{
    const auto l = layoutForLane (lane);
    const auto self = juce::Component::SafePointer<CcLanesView> (this);
    const auto target = localAreaToGlobal (l.channelPill.toNearestInt());

    trado::ui::menus::show (buildChannelMenu (lane), *this, juce::PopupMenu::Options().withTargetScreenArea (target),
                                                            [self, lane] (int id)
                                                            {
                                                                if (self != nullptr && id != 0)
                                                                    self->applyChannelMenuChoice (lane, id);
                                                            });
}

void CcLanesView::showLengthMenu (int lane)
{
    const auto l = layoutForLane (lane);
    const auto self = juce::Component::SafePointer<CcLanesView> (this);
    const auto target = localAreaToGlobal (l.lengthPill.toNearestInt());

    trado::ui::menus::show (buildLengthMenu (lane), *this, juce::PopupMenu::Options().withTargetScreenArea (target),
                                                           [self, lane] (int id)
                                                           {
                                                               if (self != nullptr && id != 0)
                                                                   self->applyLengthMenuChoice (lane, id);
                                                           });
}

void CcLanesView::showLaneContextMenu (int lane, juce::Point<int> screenPos)
{
    const auto self = juce::Component::SafePointer<CcLanesView> (this);

    trado::ui::menus::show (buildLaneContextMenu (lane), *this, juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
                                                                [self, lane] (int id)
                                                                {
                                                                    if (self != nullptr && id != 0)
                                                                        self->applyLaneContextChoice (lane, id);
                                                                });
}

juce::String CcLanesView::getTooltip()
{
    return "CC lanes: draw MIDI CC values per step (0-127). Drag to paint, Shift+drag for a ramp, Alt+click or double-click to reset to 0, right-click for lane actions";
}

juce::String CcLanesView::getHelp (juce::Point<int> pos, bool dragging)
{
    const auto& pattern = processorRef.getPattern();

    if (dragging && dragKind != DragKind::none && cc::isValidLane (dragLane))
    {
        const int ccNum = pattern.getCcNumber (dragLane);
        const juce::String prefix = "Lane " + juce::String (dragLane + 1) + " (CC " + juce::String (ccNum) + "): ";

        if (dragKind == DragKind::ramp)
            return prefix + "Ramp step " + juce::String (dragAnchorStep + 1) + " (" + juce::String (dragAnchorValue)
                 + ") -> step " + juce::String (dragCurrentStep + 1) + " (" + juce::String (dragCurrentValue) + ")";

        if (dragKind == DragKind::erase)
            return prefix + "Reset step " + juce::String (dragCurrentStep + 1) + " to 0";

        return prefix + "Step " + juce::String (dragCurrentStep + 1) + " = " + juce::String (dragCurrentValue);
    }

    const auto pt = pos.toFloat();
    const int lane = laneAtY (pt.y);

    if (lane < 0)
        return {};

    const auto l = layoutForLane (lane);

    if (l.enablePill.contains (pt))
        return "Lane " + juce::String (lane + 1) + ": enable or disable MIDI CC emission (independent of drum mutes/solos)";

    if (l.ccPill.contains (pt))
        return "Choose the MIDI CC number (0-127) for lane " + juce::String (lane + 1) + ", or fill/ramp/clear the lane";

    if (l.latchHalf.contains (pt))
        return "Latch: emits CC only when the value changes, on start or after a transport jump";

    if (l.slideHalf.contains (pt))
        return "Slide: interpolates linearly toward the next step (up to 8 CC messages per step)";

    if (l.channelPill.contains (pt))
        return "MIDI channel for this CC lane: Global follows Trado's output channel, or choose 1-16";

    if (l.lengthPill.contains (pt))
        return "Loop length of this CC lane: Follow part, or an independent 1-64 step polymetric loop";

    if (l.graph.contains (pt))
    {
        const int col = columnAtX (l, pt.x, false);

        if (col >= 0)
        {
            const int step = page * kVisibleSteps + col;
            const int val = pattern.getCcValueAt (pattern.getSelectedPattern(), lane, step);
            return "Lane " + juce::String (lane + 1) + " (CC " + juce::String (pattern.getCcNumber (lane))
                 + ") step " + juce::String (step + 1) + ": " + juce::String (val)
                 + "  |  Drag: draw  |  Shift+drag: ramp  |  Alt+click: 0  |  Right-click: lane menu";
        }
    }

    return {};
}

#if TRADO_UI_SNAPSHOT
juce::Rectangle<int> CcLanesView::stepRectForSnapshot (int lane, int column) const
{
    const auto l = layoutForLane (lane);

    if (l.graph.isEmpty() || column < 0 || column >= kVisibleSteps)
        return {};

    const float colW = l.graph.getWidth() / static_cast<float> (kVisibleSteps);
    return juce::Rectangle<float> (l.graph.getX() + colW * static_cast<float> (column), l.barsArea.getY(), colW, l.barsArea.getHeight()).toNearestInt();
}

juce::Rectangle<int> CcLanesView::enableRectForSnapshot (int lane) const
{
    return layoutForLane (lane).enablePill.toNearestInt();
}

juce::Rectangle<int> CcLanesView::ccSelectorRectForSnapshot (int lane) const
{
    return layoutForLane (lane).ccPill.toNearestInt();
}

juce::Rectangle<int> CcLanesView::modeSegmentRectForSnapshot (int lane, bool slideHalf) const
{
    const auto l = layoutForLane (lane);
    return (slideHalf ? l.slideHalf : l.latchHalf).toNearestInt();
}

juce::Rectangle<int> CcLanesView::channelRectForSnapshot (int lane) const
{
    return layoutForLane (lane).channelPill.toNearestInt();
}

juce::Rectangle<int> CcLanesView::lengthRectForSnapshot (int lane) const
{
    return layoutForLane (lane).lengthPill.toNearestInt();
}
#endif
