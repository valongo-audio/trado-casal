#include "StepRuler.h"
#include "StepGrid.h"

namespace theme = trado::theme;

// --- StepRuler ---------------------------------------------------------------

int StepRuler::stepAt (int x, bool clampToEnds) const
{
    const int n = grid.getNumStepsForRuler();
    const int w = getWidth();

    if (w <= 0)
        return -1;

    int column = x * StepGrid::kVisibleSteps / w;

    if (! clampToEnds && (x < 0 || column >= StepGrid::kVisibleSteps))
        return -1;

    column = juce::jlimit (0, StepGrid::kVisibleSteps - 1, column);
    return juce::jmin (grid.getPage() * StepGrid::kVisibleSteps + column, n - 1);
}

void StepRuler::paint (juce::Graphics& g)
{
    if (! ccMode && grid.isTracksPage())
    {
        // The titles of the Tracks page's columns, over them.
        g.setFont (juce::FontOptions (10.5f).withKerningFactor (0.05f));
        g.setColour (theme::textDim);

        for (int i = 0; i < StepGrid::kNumTrackColumns; ++i)
        {
            const auto c = static_cast<StepGrid::TrackColumn> (i);
            const auto span = StepGrid::trackColumnSpan (c, (float) getWidth());
            g.drawText (juce::String (StepGrid::trackColumnTitle (c)).toUpperCase(),
                        juce::Rectangle<float> (span.getStart(), 0.0f, span.getLength(), (float) getHeight()), juce::Justification::centred, false);
        }

        return;
    }

    const float w = (float) getWidth() / (float) StepGrid::kVisibleSteps;
    const int n = ccMode ? ccNumSteps : grid.getNumStepsForRuler();
    const int pageIdx = ccMode ? ccPageIndex : grid.getPage();
    g.setFont (juce::FontOptions (11.0f));

    for (int column = 0; column < StepGrid::kVisibleSteps; ++column)
    {
        const int s = pageIdx * StepGrid::kVisibleSteps + column;

        if (s >= n)
            break;

        const auto box = juce::Rectangle<float> (w * (float) column, 0.0f, w, (float) getHeight()).reduced (1.5f, 1.0f);
        const bool sel = ! ccMode && grid.hasSelection() && grid.getSelection().contains (s);

        g.setColour (sel ? theme::accent : (column % 4 == 0 ? theme::panelRaised : theme::panel));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (sel ? theme::background : (column % 4 == 0 ? theme::text : theme::textDim));
        g.drawText (juce::String (s + 1), box, juce::Justification::centred);
    }
}

void StepRuler::mouseDown (const juce::MouseEvent& e)
{
    grid.grabKeyboardFocus(); // for the editor's shortcuts

    if (ccMode || grid.isTracksPage()) // no drum step selection on the Tracks or CC page
        return;

    const int step = stepAt (e.x, false);

    if (step < 0)
        return;

    if (e.mods.isShiftDown() && grid.hasSelection() && anchorStep >= 0)
    {
        grid.selectRange (anchorStep, step); // extend from the step last clicked
        return;
    }

    if (grid.hasSelection() && grid.getSelection().first == step && grid.getSelection().last == step)
    {
        grid.clearSelection(); // clicking the only selected step again
        anchorStep = -1;
        return;
    }

    anchorStep = step;
    grid.selectRange (step, step);
}

void StepRuler::mouseDrag (const juce::MouseEvent& e)
{
    if (anchorStep >= 0 && ! e.mods.isShiftDown() && ! ccMode && ! grid.isTracksPage())
        grid.selectRange (anchorStep, stepAt (e.x, true));
}

juce::String StepRuler::getTooltip()
{
    if (ccMode)
        return "Step numbers of the current page, aligned with the 4 CC lanes below";

    if (grid.isTracksPage())
        return {};

    return "Click or drag to select steps of the selected track, Shift+click to extend; right-click a track for copy, paste and range operations";
}
