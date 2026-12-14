#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class StepGrid;

/** Row of step numbers above the grid: click selects a step, dragging selects a range, Shift+click extends it from the
    step last clicked, clicking the only selected step again clears the selection. The selection itself lives in the StepGrid
    (it is a range of steps of the selected track); this only draws it and turns the mouse into `selectRange` calls. */
class StepRuler : public juce::Component,
                  public juce::TooltipClient
{
public:
    explicit StepRuler (StepGrid& g) : grid (g) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    /** While the CC page is active, the ruler draws step numbers aligned with the CC lanes without drum step selection. */
    void setCcMode (bool on, int numSteps, int page)
    {
        if (ccMode != on || ccNumSteps != numSteps || ccPageIndex != page)
        {
            ccMode = on;
            ccNumSteps = numSteps;
            ccPageIndex = page;
            repaint();
        }
    }

private:
    int stepAt (int x, bool clampToEnds) const; // absolute step of the column under x, or -1

    StepGrid& grid;
    int anchorStep = -1;
    bool ccMode = false;
    int ccNumSteps = 16;
    int ccPageIndex = 0;
};
