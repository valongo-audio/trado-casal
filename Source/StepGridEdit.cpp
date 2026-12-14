#include "StepGrid.h"
#include "StepGridDetail.h"
#include "DrummerLocks.h"

// StepGrid: editing with the mouse. A press on a cell, a sub-row or a draw lane starts a gesture that paints steps, drags a value or
// draws a lane (with a Shift+click ramp), as one undoable edit. The rest of the grid is in StepGrid.cpp and the StepGrid*.cpp files.

namespace theme = trado::theme;

// --- Editing -----------------------------------------------------------------

void StepGrid::beginEdit()
{
    if (! editOpen)
    {
        editOpen = true;

        if (onEditBegin)
            onEditBegin();
    }
}

void StepGrid::endEdit()
{
    if (editOpen)
    {
        editOpen = false;

        if (onEditEnd)
            onEditEnd();
    }
}

void StepGrid::cancelGesture()
{
    endEdit();
    gesture = {};
    stepPainting = false;
}

void StepGrid::paintCell (juce::Point<int> p)
{
    int voice = 0, step = 0;

    if (gesture.sub >= 0) // painting along a sub-row: it stays on the track it started on
    {
        voice = gesture.voice;

        if (! stepAtX (p.x, step))
            return;
    }
    else if (! cellAt (p, voice, step))
    {
        return;
    }

    if (processorRef.getPattern().get (voice, step) != paintValue)
    {
        processorRef.getPattern().set (voice, step, paintValue);
        markByHand (voice, step);
        repaint();
    }
}

bool StepGrid::isValueMode() const noexcept
{
    return mode == EditMode::velocity || mode == EditMode::chance || mode == EditMode::repeat;
}

StepGrid::Param StepGrid::modeParam() const noexcept
{
    return mode == EditMode::repeat ? Param::repeat : mode == EditMode::chance ? Param::chance : Param::velocity;
}

int StepGrid::valueOf (Param p, int voice, int step) const
{
    return trado::draw::read (processorRef.getPattern(), p, voice, step);
}

void StepGrid::setValue (Param p, int voice, int step, int value)
{
    trado::draw::write (processorRef.getPattern(), p, voice, step, value);
    markByHand (voice, step);
}

void StepGrid::markByHand (int voice, int step)
{
    auto& pattern = processorRef.getPattern();
    pattern.setCellLocked (voice, step, pattern.get (voice, step));
}

void StepGrid::setMode (EditMode newMode)
{
    mode = newMode;
    anchor = {};
    cancelGesture();
    repaint();
}

void StepGrid::mouseDown (const juce::MouseEvent& e)
{
    cancelGesture();
    grabKeyboardFocus(); // so the editor's keyboard shortcuts work (the host may still keep the keys: SPEC-v2 §10.2)

    if (! e.mods.isPopupMenu() && addRowBounds().contains (e.getPosition()))
    {
        if (onAddRow)
            onAddRow();

        return;
    }

    if (e.mods.isPopupMenu()) // right click (or Ctrl+click): the editing menu, for the track under the pointer
    {
        const auto hit = rowAtY (e.y);

        if (hit.voice < 0)
            return;

        if (onVoiceSelected)
            onVoiceSelected (hit.voice);

        if (e.x < kHeaderWidth && hit.sub < 0 && onRowMenu) // the row's strip: rename, icon, piece, insert, delete
        {
            onRowMenu (hit.voice);
            return;
        }

        if (tracksPage) // the editing menu acts on steps, which this page does not show; a value column gets "Reset value" (the double click)
        {
            if (e.x >= kHeaderWidth)
                if (const auto column = trackColumnAt (e.x); column && hasTrackDefault (*column))
                    showTrackResetMenu (hit.voice, *column);

            return;
        }

        std::optional<Param> param = activeParam();

        if (hit.sub >= 0 && e.x >= kHeaderWidth)
            param = views[static_cast<size_t> (hit.voice)].sub[static_cast<size_t> (hit.sub)].param;

        showEditMenu (juce::PopupMenu::Options(), param);
        return;
    }

    if (const int testVoice = iconAt (e.getPosition()); testVoice >= 0)
    {
        processorRef.requestTestNote (testVoice);
        return;
    }

    if (const int lockVoice = lockAt (e.getPosition()); lockVoice >= 0)
    {
        // Not an undoable edit: the Drummer lock belongs to the Drummer state, not to the cells.
        trado::drummer::locks::toggleLock (processorRef.getDrummerState(), processorRef.getPattern().getSelectedPattern(), lockVoice);
        repaint();

        if (onDrummerLockChanged)
            onDrummerLockChanged();

        return;
    }

    const auto hit = rowAtY (e.y);

    if (tracksPage) // a click anywhere on a row selects its track; on a value it is also that column's gesture
    {
        if (hit.voice < 0)
            return;

        if (onVoiceSelected)
            onVoiceSelected (hit.voice);

        if (e.x >= kHeaderWidth)
            if (const auto column = trackColumnAt (e.x))
                mouseDownTrackValue (e, hit.voice, *column);

        return;
    }

    if (e.x < kHeaderWidth) // anywhere else on a strip selects the track (the note, M and S are widgets and take their own clicks)
    {
        if (hit.voice < 0)
            return;

        if (hit.sub >= 0)
            subHeaderMouseDown (e, hit.voice, hit.sub);
        else if (onVoiceSelected)
            onVoiceSelected (hit.voice);

        return;
    }

    int step = 0;

    if (hit.voice < 0 || ! stepAtX (e.x, step))
        return;

    if (e.mods.isCommandDown() && e.mods.isShiftDown()) // Cmd+Shift+click: flam on / off (Cmd alone is the accent, Shift alone the ramp)
    {
        toggleFlam (hit.voice, step);
        return;
    }

    if (e.mods.isCommandDown()) // Cmd+click: accent on / off, in any mode and in sub-rows too (Shift+click is the ramp)
    {
        toggleAccent (hit.voice, step);
        return;
    }

    if (hit.sub >= 0) // a cell of a sub-row: same gestures as a cell in a value mode, on that row's value (a lane draws)
    {
        const auto& spec = views[static_cast<size_t> (hit.voice)].sub[static_cast<size_t> (hit.sub)];

        if (spec.tall)
            mouseDownLane (e, hit.voice, step, hit.sub, spec.param);
        else
            mouseDownValue (e, hit.voice, step, hit.sub, spec.param);

        return;
    }

    if (isValueMode())
    {
        mouseDownValue (e, hit.voice, step, -1, modeParam());
        return;
    }

    if (mode == EditMode::condition) // click: the list of conditions; Alt+click: back to "always"
    {
        if (e.mods.isAltDown())
            setConditionOfRange (hit.voice, { step, step }, trado::condition::kAlways);
        else
            showConditionMenu (hit.voice, step);

        return;
    }

    paintValue = ! processorRef.getPattern().get (hit.voice, step);
    stepPainting = true;
    beginEdit();
    paintCell (e.getPosition());
}

void StepGrid::mouseDownValue (const juce::MouseEvent& e, int voice, int step, int sub, Param param)
{
    auto& pattern = processorRef.getPattern();

    if (e.mods.isAltDown()) // Alt + click: back to the default value
    {
        beginEdit();
        setValue (param, voice, step, trado::draw::defaultOf (param));
        endEdit();
        anchor = { voice, step, param };
        repaint();
        return;
    }

    // Shift+click on another step of the same track and value: a ramp from the anchor, decided on release (Shift only changes
    // something while dragging, so a Shift+click that does not move is free for this).
    const int rampFrom = e.mods.isShiftDown() && rampAnchorFor (voice, param, step) ? anchor.step : -1;

    beginEdit();
    gesture.kind = Gesture::Kind::undecided;
    gesture.voice = voice;
    gesture.step = step;
    gesture.sub = sub;
    gesture.param = param;
    gesture.start = gesture.last = e.getPosition();
    gesture.rampFrom = rampFrom;

    if (rampFrom < 0)
        anchor = { voice, step, param };

    if (rampFrom >= 0)
    {
        paintValue = ! pattern.get (voice, step); // only if the gesture turns into a drag; the step itself is left alone
    }
    else if (pattern.get (voice, step))
    {
        paintValue = false; // if the gesture turns into a horizontal drag it erases
        gesture.toggleOffOnRelease = true;
    }
    else
    {
        paintValue = true; // the click turns the step on; dragging on can paint or set its value
        pattern.set (voice, step, true);
        markByHand (voice, step);
    }

    repaint();
}

void StepGrid::mouseDragValue (const juce::MouseEvent& e)
{
    using Kind = Gesture::Kind;

    if (gesture.kind == Kind::none)
        return;

    if (gesture.kind == Kind::draw)
    {
        mouseDragLane (e);
        return;
    }

    if (gesture.kind == Kind::undecided)
    {
        const auto d = e.getPosition() - gesture.start;

        if (std::abs (d.x) < 3 && std::abs (d.y) < 3)
            return;

        gesture.toggleOffOnRelease = false;

        if (gesture.rampFrom >= 0) // it moved: not a ramp click after all
        {
            gesture.rampFrom = -1;
            anchor = { gesture.voice, gesture.step, gesture.param };
        }

        if (std::abs (d.x) > std::abs (d.y))
        {
            gesture.kind = Kind::paint;
            paintCell (gesture.start); // an "on" origin is erased with the rest of the stroke
        }
        else
        {
            gesture.kind = Kind::value;
        }
    }

    if (gesture.kind == Kind::paint)
    {
        paintCell (e.getPosition());
        return;
    }

    // Relative vertical drag: 1 px = 1 unit, 0.15 with Shift. Note Repeat has only 4 values, so it takes
    // kPixelsPerRepeat px per whole step and ignores Shift. The origin cell stays the target.
    const bool isRepeat = gesture.param == Param::repeat;
    const float scale = isRepeat ? 1.0f / kPixelsPerRepeat : (e.mods.isShiftDown() ? 0.15f : 1.0f);
    gesture.remainder += (float) (gesture.last.y - e.y) * scale;
    gesture.last = e.getPosition();

    const int whole = (int) gesture.remainder; // truncates toward zero
    gesture.remainder -= (float) whole;

    const int current = valueOf (gesture.param, gesture.voice, gesture.step);
    const int next = juce::jlimit (trado::draw::minOf (gesture.param), trado::draw::maxOf (gesture.param), current + whole);

    if (next != current + whole)
        gesture.remainder = 0.0f; // hit a limit: do not store up distance that would delay the way back

    setValue (gesture.param, gesture.voice, gesture.step, next);
    repaint();
}

bool StepGrid::rampAnchorFor (int voice, Param param, int step) const noexcept
{
    return anchor.voice == voice && anchor.param == param && anchor.step >= 0 && anchor.step != step;
}

void StepGrid::applyRamp (int voice, Param param, int fromStep, int toStep)
{
    beginEdit();
    trado::draw::fillRamp (param, fromStep, valueOf (param, voice, fromStep), toStep, valueOf (param, voice, toStep),
                           processorRef.getPattern().getGridSteps(),
                           [&] (int s, int value) { setValue (param, voice, s, value); });
    anchor = { voice, toStep, param }; // the next Shift+click continues from here
    repaint();
}

void StepGrid::mouseDownLane (const juce::MouseEvent& e, int voice, int step, int sub, Param param)
{
    const auto row = subBounds (voice, sub);
    const float raw = trado::draw::rawFromHeight (param, (float) (e.y - row.getY()), (float) row.getHeight());

    if (e.mods.isAltDown()) // Alt + click: back to the default value of that step
    {
        beginEdit();
        setValue (param, voice, step, trado::draw::defaultOf (param));
        endEdit();
        anchor = { voice, step, param };
        repaint();
        return;
    }

    if (e.mods.isShiftDown() && rampAnchorFor (voice, param, step)) // in a lane Shift has no fine adjust, so the ramp is immediate
    {
        applyRamp (voice, param, anchor.step, step);
        endEdit();
        return;
    }

    beginEdit();
    gesture.kind = Gesture::Kind::draw;
    gesture.voice = voice;
    gesture.step = gesture.lastStep = step;
    gesture.sub = sub;
    gesture.param = param;
    gesture.lastRaw = raw;
    gesture.start = gesture.last = e.getPosition();
    anchor = { voice, step, param };
    setValue (param, voice, step, trado::draw::quantise (param, raw));
    repaint();
}

void StepGrid::mouseDragLane (const juce::MouseEvent& e)
{
    // The cursor may leave the lane sideways or vertically: x is clamped to the first / last column, y to the lane's ends.
    const auto row = subBounds (gesture.voice, gesture.sub);
    const auto area = getLocalBounds().withTrimmedLeft (kHeaderWidth);
    const int x = juce::jlimit (area.getX(), area.getRight() - 1, e.x);
    int step = 0;

    if (! stepAtX (x, step))
    {
        // Past the last step of the pattern (a page that is not full cannot happen with 16/32/64): stay on the last one.
        step = processorRef.getPattern().getGridSteps() - 1;
    }

    const float raw = trado::draw::rawFromHeight (gesture.param, (float) (e.y - row.getY()), (float) row.getHeight());
    const auto param = gesture.param;
    const int voice = gesture.voice;

    // Every step between the previous event and this one gets a value on the straight line between the two readings: no gaps.
    trado::draw::fillLine (param, gesture.lastStep, gesture.lastRaw, step, raw, processorRef.getPattern().getGridSteps(),
                           [&] (int s, int value) { setValue (param, voice, s, value); });

    gesture.lastStep = gesture.step = step;
    gesture.lastRaw = raw;
    repaint();
}

void StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (gesture.kind == Gesture::Kind::setting)
        mouseDragTrackValue (e);
    else if (gesture.kind != Gesture::Kind::none)
        mouseDragValue (e);
    else if (stepPainting)
        paintCell (e.getPosition());
}

void StepGrid::mouseUp (const juce::MouseEvent&)
{
    if (gesture.kind == Gesture::Kind::undecided && gesture.rampFrom >= 0)
        applyRamp (gesture.voice, gesture.param, gesture.rampFrom, gesture.step);
    else if (gesture.kind == Gesture::Kind::undecided && gesture.toggleOffOnRelease)
    {
        processorRef.getPattern().set (gesture.voice, gesture.step, false);
        markByHand (gesture.voice, gesture.step);
    }

    // A click (not a drag) on a number of the Tracks page opens its menu, like the other columns; after the double-click time, so that a
    // double-click can still put the value back to its default.
    const bool openMenu = gesture.kind == Gesture::Kind::setting && ! gesture.dragged;
    const int menuVoice = gesture.voice;
    const auto menuColumn = gesture.column;

    cancelGesture();
    repaint();

    if (openMenu)
    {
        juce::Component::SafePointer<StepGrid> safe (this);
        const int ticket = ++menuTicket;
        juce::Timer::callAfterDelay (juce::jmin (300, juce::MouseEvent::getDoubleClickTimeout()), [safe, ticket, menuVoice, menuColumn]
                                     {
                                         if (safe != nullptr && safe->menuTicket == ticket)
                                             safe->showTrackValueMenu (menuVoice, menuColumn);
                                     });
    }
}

void StepGrid::paintValueTip (juce::Graphics& g) const
{
    if (gesture.kind != Gesture::Kind::value && gesture.kind != Gesture::Kind::draw)
        return;

    const auto value = paramValueText (gesture.param, valueOf (gesture.param, gesture.voice, gesture.step));
    const auto text = juce::String (paramName (gesture.param)) + " " + value + paramUnit (gesture.param);
    const int column = gesture.step - page * kVisibleSteps;
    const auto cell = gesture.sub >= 0 ? subCellBounds (gesture.voice, gesture.sub, column) : cellBounds (gesture.voice, column);
    auto tip = juce::Rectangle<float> (92.0f, 22.0f).withCentre ({ cell.getCentreX(), cell.getY() - 14.0f });
    tip = tip.withX (juce::jlimit (0.0f, (float) getWidth() - tip.getWidth(), tip.getX()))
             .withY (juce::jmax (0.0f, tip.getY()));

    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.fillRoundedRectangle (tip, 4.0f);
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (text, tip, juce::Justification::centred);
}
