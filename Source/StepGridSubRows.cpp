#include "StepGrid.h"
#include "StepGridDetail.h"

// StepGrid: the sub-rows under a track (view state kept in EditorMemory), their header and menu, and how they are drawn. The rest of
// the grid is in StepGrid.cpp and the StepGrid*.cpp files.

namespace theme = trado::theme;

namespace
{
/** The "+" button at the right end of the last sub-row header. */
juce::Rectangle<int> plusBounds (juce::Rectangle<int> row)
{
    return { StepGrid::kHeaderWidth - 2 - 26, row.getY() + (row.getHeight() - 20) / 2, 22, 20 };
}
} // namespace

// --- Sub-rows (view state) ---------------------------------------------------

// editorMemory.subRows[v] holds the view packed by trado::subrows::pack (SubRows.h): count, unfolded flag and parameter / lane per sub-row.
void StepGrid::saveView (int voice) const
{
    processorRef.editorMemory.subRows[static_cast<size_t> (voice)].store (trado::subrows::pack (views[static_cast<size_t> (voice)]));
}

void StepGrid::loadViews()
{
    for (int v = 0; v < trado::kMaxRows; ++v)
        views[static_cast<size_t> (v)] = trado::subrows::unpack (processorRef.editorMemory.subRows[static_cast<size_t> (v)].load());
}

void StepGrid::setSubRows (int voice, const std::vector<SubRowSpec>& specs, bool expanded)
{
    if (voice < 0 || voice >= trado::kMaxRows)
        return;

    VoiceView view;

    for (const auto& s : specs)
        if (view.count < kMaxSubRows && view.indexOf (s.param) < 0)
            view.sub[static_cast<size_t> (view.count++)] = { s.param, s.tall };

    view.expanded = expanded && view.count > 0;
    views[static_cast<size_t> (voice)] = view;
    saveView (voice);
    cancelGesture();
    layoutRows();

    if (view.expanded && rowOf[static_cast<size_t> (voice)] >= 0)
        revealTrack (voice);

    repaint();
}

void StepGrid::toggleExpanded (int voice)
{
    auto& view = views[static_cast<size_t> (voice)];
    view.expanded = ! view.expanded;

    if (view.expanded && view.count == 0)
        view.sub[static_cast<size_t> (view.count++)] = { Param::velocity, false };

    saveView (voice);
    cancelGesture();
    layoutRows();

    if (view.expanded)
        revealTrack (voice);

    repaint();
}

void StepGrid::addSubRow (int voice)
{
    auto& view = views[static_cast<size_t> (voice)];

    if (view.count >= kMaxSubRows)
        return;

    for (int p = 0; p < trado::draw::kNumParams; ++p) // the first value not shown yet: Velocity, Chance, Repeat, Offset
        if (view.indexOf (static_cast<Param> (p)) < 0)
        {
            view.sub[static_cast<size_t> (view.count++)] = { static_cast<Param> (p), false };
            break;
        }

    saveView (voice);
    layoutRows();
    revealTrack (voice);
    repaint();
}

void StepGrid::removeSubRow (int voice, int sub)
{
    auto& view = views[static_cast<size_t> (voice)];

    if (sub < 0 || sub >= view.count)
        return;

    for (int i = sub; i + 1 < view.count; ++i)
        view.sub[static_cast<size_t> (i)] = view.sub[static_cast<size_t> (i + 1)];

    --view.count;

    if (view.count == 0)
        view.expanded = false; // no sub-rows left: fold the track

    saveView (voice);
    cancelGesture();
    layoutRows();
    repaint();
}

void StepGrid::showSubRowMenu (int voice, int sub)
{
    const auto view = views[static_cast<size_t> (voice)];

    if (sub < 0 || sub >= view.count)
        return;

    juce::PopupMenu menu;

    for (int p = 0; p < trado::draw::kNumParams; ++p)
    {
        const int at = view.indexOf (static_cast<Param> (p));
        menu.addItem (p + 1, paramName (static_cast<Param> (p)), at < 0 || at == sub, at == sub); // one sub-row per value
    }

    menu.addSeparator();
    menu.addItem (10, "Draw lane (tall)", true, view.sub[static_cast<size_t> (sub)].tall);
    menu.addItem (11, "Remove this sub-row");

    juce::Component::SafePointer<StepGrid> safe (this);
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (subBounds (voice, sub).withWidth (kHeaderWidth))),
                                         [safe, voice, sub] (int result)
                                         {
                                             if (safe == nullptr || result == 0)
                                                 return;

                                             auto& v = safe->views[static_cast<size_t> (voice)];

                                             if (sub >= v.count)
                                                 return;

                                             if (result >= 1 && result <= trado::draw::kNumParams)
                                                 v.sub[static_cast<size_t> (sub)].param = static_cast<Param> (result - 1);
                                             else if (result == 10)
                                                 v.sub[static_cast<size_t> (sub)].tall = ! v.sub[static_cast<size_t> (sub)].tall;
                                             else if (result == 11)
                                             {
                                                 safe->removeSubRow (voice, sub);
                                                 return;
                                             }

                                             safe->saveView (voice);
                                             safe->cancelGesture();
                                             safe->layoutRows();
                                             safe->repaint();
                                         });
}

bool StepGrid::subHeaderMouseDown (const juce::MouseEvent& e, int voice, int sub)
{
    const auto& view = views[static_cast<size_t> (voice)];

    if (onVoiceSelected)
        onVoiceSelected (voice);

    if (sub == view.count - 1 && view.count < kMaxSubRows && plusBounds (subBounds (voice, sub)).contains (e.getPosition()))
        addSubRow (voice);
    else
        showSubRowMenu (voice, sub);

    return true;
}

void StepGrid::paintSubRow (juce::Graphics& g, int v, int sub, bool audible, juce::Colour colour) const
{
    const auto& pattern = processorRef.getPattern();
    const auto& view = views[static_cast<size_t> (v)];
    const auto spec = view.sub[static_cast<size_t> (sub)];
    const auto row = subBounds (v, sub).reduced (0, 1);

    // Header: a slightly darker strip with the value's name and a small arrow; the last sub-row also has the "+".
    g.setColour (theme::background.interpolatedWith (theme::panel, 0.6f));
    g.fillRoundedRectangle (row.withWidth (kHeaderWidth - 2).toFloat(), 5.0f);

    auto label = row.withTrimmedLeft (kPad + kExpandWidth + kGap).withTrimmedRight (30).toFloat();
    g.setColour (colour);
    g.fillRoundedRectangle (label.getX(), label.getCentreY() - 7.0f, 3.0f, 14.0f, 1.5f);
    label.removeFromLeft (9.0f);
    g.setColour (audible ? theme::text : theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (paramName (spec.param), label, juce::Justification::centredLeft);

    if (spec.param == Param::offset) // the unit, quieter, after the name
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText ("ms", label.withTrimmedLeft (56.0f), juce::Justification::centredLeft);
    }

    const float ax = (float) kHeaderWidth - 2.0f - 36.0f, ay = (float) row.getCentreY();
    juce::Path arrow;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (theme::textDim);
    g.fillPath (arrow);

    if (sub == view.count - 1 && view.count < kMaxSubRows)
    {
        const auto plus = plusBounds (subBounds (v, sub)).toFloat();
        g.setColour (theme::panelRaised);
        g.fillRoundedRectangle (plus, 4.0f);
        g.setColour (theme::text);
        g.drawLine (plus.getCentreX() - 4.5f, plus.getCentreY(), plus.getCentreX() + 4.5f, plus.getCentreY(), 1.5f);
        g.drawLine (plus.getCentreX(), plus.getCentreY() - 4.5f, plus.getCentreX(), plus.getCentreY() + 4.5f, 1.5f);
    }

    if (spec.tall) // guide lines at 25, 50 and 75 % of the lane
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f));

        for (int q = 1; q <= 3; ++q)
            g.drawHorizontalLine (row.getY() + row.getHeight() * q / 4, (float) kHeaderWidth, (float) getWidth());
    }

    // Cells: one bar per step with that step's value, drawn also for steps that are off (dimmer).
    const int length = pattern.getEffectiveLength (v);

    for (int column = 0; column < kVisibleSteps; ++column)
    {
        const int s = page * kVisibleSteps + column;
        const auto cell = subCellBounds (v, sub, column).reduced (1.5f, 1.0f);
        const bool on = pattern.get (v, s);
        const int value = valueOf (spec.param, v, s);

        g.setColour (theme::background.interpolatedWith (colour, audible ? (column % 4 == 0 ? 0.20f : 0.12f) : 0.06f));
        g.fillRoundedRectangle (cell, 3.0f);

        if (trado::draw::isBipolar (spec.param))
        {
            // The time offset: a bar from the centre line (0 ms), up = later, down = earlier; the number on the other half so both can be
            // read. A step at 0 has no bar and a quieter number.
            const float cy = cell.getCentreY(), half = cell.getHeight() * 0.5f;
            const auto upper = cell.withHeight (half), lower = cell.withTrimmedTop (half);

            if (value != 0)
            {
                const float barH = juce::jmax (2.0f, (half - 1.5f) * (float) std::abs (value) / (float) trado::draw::maxOf (spec.param));
                g.setColour (theme::background.interpolatedWith (colour, on ? (audible ? 0.95f : 0.3f) : (audible ? 0.42f : 0.18f)));
                g.fillRoundedRectangle (cell.getX(), value > 0 ? cy - barH : cy, cell.getWidth(), barH, juce::jmin (2.0f, barH * 0.5f));
            }

            g.setColour (juce::Colours::white.withAlpha (on ? 0.42f : 0.2f));
            g.fillRect (cell.getX(), cy - 0.5f, cell.getWidth(), 1.0f);

            g.setFont (juce::FontOptions (spec.tall ? 11.0f : 10.5f));
            g.setColour (juce::Colours::white.withAlpha (value == 0 ? (on ? 0.5f : 0.3f) : (on ? 0.95f : 0.55f)));
            auto textBox = value < 0 ? upper : lower;

            if (spec.tall) // next to the centre line, on the side without the bar
                textBox = value < 0 ? juce::Rectangle<float> (cell.getX(), cy - 14.0f, cell.getWidth(), 12.0f)
                                    : juce::Rectangle<float> (cell.getX(), cy + 2.0f, cell.getWidth(), 12.0f);

            g.drawText (paramValueText (spec.param, value), textBox, juce::Justification::centred);
        }
        else
        {
            const float h = juce::jmax (2.0f, cell.getHeight() * trado::draw::fractionOf (spec.param, value));
            g.setColour (theme::background.interpolatedWith (colour, on ? (audible ? 0.95f : 0.3f) : (audible ? 0.42f : 0.18f)));
            g.fillRoundedRectangle (cell.withTrimmedTop (cell.getHeight() - h), juce::jmin (3.0f, h * 0.5f));

            g.setFont (juce::FontOptions (spec.tall ? 11.0f : 10.5f));
            g.setColour (juce::Colours::white.withAlpha (on ? 0.9f : 0.55f));

            if (spec.tall)
            {
                const float ty = cell.getBottom() - h;
                const auto textBox = ty - 13.0f >= cell.getY() ? juce::Rectangle<float> (cell.getX(), ty - 13.0f, cell.getWidth(), 12.0f)
                                                               : juce::Rectangle<float> (cell.getX(), ty + 1.0f, cell.getWidth(), 12.0f);
                g.setColour (ty - 13.0f >= cell.getY() ? juce::Colours::white.withAlpha (on ? 0.85f : 0.5f) : juce::Colours::black.withAlpha (0.8f));
                g.drawText (juce::String (value), textBox, juce::Justification::centred);
            }
            else
            {
                g.drawText (juce::String (value), cell, juce::Justification::centred);
            }
        }

        paintBeyondLength (g, subCellBounds (v, sub, column), cell, colour, s, length, 3.0f);

        if (anchor.voice == v && anchor.step == s && anchor.param == spec.param)
        {
            g.setColour (theme::accent);
            g.fillRect (cell.getX() + 3.0f, cell.getBottom() - 2.0f, cell.getWidth() - 6.0f, 2.0f);
        }

        if (s == playingStep[static_cast<size_t> (v)])
        {
            g.setColour (juce::Colours::white.withAlpha (0.8f));
            g.drawRoundedRectangle (cell.reduced (0.5f), 3.0f, 1.2f);
        }
    }
}
