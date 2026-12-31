#include "StepGrid.h"
#include "StepGridDetail.h"

// StepGrid: the step selection and the commands that act on it or on the selected track: copy, cut, paste,
// duplicate, clear, accent, flam, conditions, range operations, rotate, lock, mute and solo, and the Edit menu. The rest of the grid
// is in StepGrid.cpp and the StepGrid*.cpp files.

// --- Selection and editing commands -----------------------------------------------------------------------

void StepGrid::notifySelection()
{
    repaint();

    if (onSelectionChanged)
        onSelectionChanged();
}

void StepGrid::selectRange (int stepA, int stepB)
{
    const auto r = trado::range::normalised (stepA, stepB, processorRef.getPattern().getGridSteps());

    if (! selected || r.first != selection.first || r.last != selection.last)
    {
        selected = true;
        selection = r;
        notifySelection();
    }
}

void StepGrid::clearSelection()
{
    if (selected)
    {
        selected = false;
        notifySelection();
    }
}

void StepGrid::selectAllSteps()
{
    selectRange (0, processorRef.getPattern().getEffectiveLength (selectedVoice) - 1); // the loop of the selected track
}

void StepGrid::clampSelection()
{
    if (! selected)
        return;

    const int n = processorRef.getPattern().getGridSteps();

    if (selection.first >= n)
        clearSelection();
    else if (selection.last >= n)
        selectRange (selection.first, n - 1);
}

bool StepGrid::rangeForCommand (trado::range::Range& out) const
{
    out = selected ? selection : trado::range::Range { 0, processorRef.getPattern().getEffectiveLength (selectedVoice) - 1 }; // no selection: the track's loop
    return out.length() > 0;
}

bool StepGrid::canPaste() const
{
    return trado::clip::fromText (juce::SystemClipboard::getTextFromClipboard().toStdString()).has_value();
}

void StepGrid::copySteps()
{
    trado::range::Range r;

    if (rangeForCommand (r))
        juce::SystemClipboard::copyTextToClipboard (trado::clip::toText (trado::clip::capture (processorRef.getPattern(), selectedVoice, r)));
}

void StepGrid::copyTrack (int voice)
{
    const auto& pattern = processorRef.getPattern();

    if (voice >= 0 && voice < pattern.getNumRows())
        juce::SystemClipboard::copyTextToClipboard (trado::clip::toText (trado::clip::capture (pattern, voice, { 0, pattern.getEffectiveLength (voice) - 1 })));
}

void StepGrid::pasteTrack (int voice)
{
    const auto clip = trado::clip::fromText (juce::SystemClipboard::getTextFromClipboard().toStdString());

    if (! clip || voice < 0 || voice >= processorRef.getPattern().getNumRows())
        return;

    beginEdit();
    trado::clip::paste (processorRef.getPattern(), voice, 0, *clip);
    endEdit();
    repaint();
}

void StepGrid::clearTrack (int voice)
{
    if (voice < 0 || voice >= processorRef.getPattern().getNumRows())
        return;

    beginEdit();
    trado::clip::clearTrack (processorRef.getPattern(), voice);
    endEdit();
    repaint();
}

void StepGrid::clearSteps()
{
    beginEdit();

    if (selected) // the selected steps; with none, the whole track
        trado::clip::clear (processorRef.getPattern(), selectedVoice, selection);
    else
        trado::clip::clearTrack (processorRef.getPattern(), selectedVoice);

    endEdit();
    repaint();
}

void StepGrid::toggleAccent (int voice, int step)
{
    auto& pattern = processorRef.getPattern();

    if (! pattern.get (voice, step)) // an accent belongs to a step that sounds
        return;

    beginEdit();
    pattern.setAccent (voice, step, ! pattern.getAccent (voice, step));
    markByHand (voice, step);
    endEdit();
    repaint();
}

void StepGrid::toggleFlam (int voice, int step)
{
    auto& pattern = processorRef.getPattern();

    if (! pattern.get (voice, step)) // a flam belongs to a step that sounds
        return;

    beginEdit();
    pattern.setFlam (voice, step, ! pattern.getFlam (voice, step));
    markByHand (voice, step);
    endEdit();
    repaint();
}

void StepGrid::setConditionOfRange (int voice, trado::range::Range range, int code)
{
    auto& pattern = processorRef.getPattern();
    const int last = std::min (range.last, pattern.getGridSteps() - 1);

    beginEdit();

    for (int st = std::max (0, range.first); st <= last; ++st)
    {
        pattern.setCondition (voice, st, code);
        markByHand (voice, st);
    }

    endEdit();
    repaint();
}

void StepGrid::showConditionMenu (int voice, int step)
{
    using namespace trado::condition;
    const auto& pattern = processorRef.getPattern();

    // The whole selection when the step is part of it (the selection belongs to the selected track), otherwise just this step.
    const bool whole = selected && voice == selectedVoice && selection.contains (step);
    const auto range = whole ? selection : trado::range::Range { step, step };
    const int current = pattern.getCondition (voice, step);

    juce::PopupMenu menu;
    menu.addSectionHeader (whole ? "Condition of the selected steps" : "Condition of this step");

    for (int c = 0; c < kCount; ++c)
    {
        if (c == k1of2 || c == k1of3 || c == k1of4 || c == kFirst)
            menu.addSeparator();

        menu.addItem (c + 1, kNames[static_cast<size_t> (c)], true, c == current);
    }

    juce::Component::SafePointer<StepGrid> safe (this);
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options(),
                                         [safe, voice, range] (int result)
                                         {
                                             if (safe != nullptr && result > 0)
                                                 safe->setConditionOfRange (voice, range, result - 1);
                                         });
}

void StepGrid::toggleLockOfSelectedTrack()
{
    auto& pattern = processorRef.getPattern();
    pattern.setLocked (selectedVoice, ! pattern.getLocked (selectedVoice));
    repaint();
}

void StepGrid::toggleAccentOfSelection()
{
    trado::range::Range r;

    if (! rangeForCommand (r))
        return;

    auto& pattern = processorRef.getPattern();
    const int last = std::min (r.last, pattern.getGridSteps() - 1);
    bool allAccented = true, anyOn = false;

    for (int st = r.first; st <= last; ++st)
        if (pattern.get (selectedVoice, st))
        {
            anyOn = true;
            allAccented = allAccented && pattern.getAccent (selectedVoice, st);
        }

    if (! anyOn)
        return;

    beginEdit();

    for (int st = r.first; st <= last; ++st)
        if (pattern.get (selectedVoice, st))
        {
            pattern.setAccent (selectedVoice, st, ! allAccented); // all accented: clear them; otherwise accent them all
            markByHand (selectedVoice, st);
        }

    endEdit();
    repaint();
}

void StepGrid::toggleFlamOfSelection()
{
    trado::range::Range r;

    if (! rangeForCommand (r))
        return;

    auto& pattern = processorRef.getPattern();
    const int last = std::min (r.last, pattern.getGridSteps() - 1);
    bool allFlams = true, anyOn = false;

    for (int st = r.first; st <= last; ++st)
        if (pattern.get (selectedVoice, st))
        {
            anyOn = true;
            allFlams = allFlams && pattern.getFlam (selectedVoice, st);
        }

    if (! anyOn)
        return;

    beginEdit();

    for (int st = r.first; st <= last; ++st)
        if (pattern.get (selectedVoice, st))
        {
            pattern.setFlam (selectedVoice, st, ! allFlams); // all flams: clear them; otherwise give them all
            markByHand (selectedVoice, st);
        }

    endEdit();
    repaint();
}

void StepGrid::cutSteps()
{
    trado::range::Range r;

    if (! rangeForCommand (r))
        return;

    copySteps();
    beginEdit(); // it clears what it copied (with no selection, the track's loop), not the steps past it
    trado::clip::clear (processorRef.getPattern(), selectedVoice, r);
    endEdit();
    repaint();
}

int StepGrid::pasteStartStep() const
{
    return trado::clip::pasteStart (selected, selection, page, kVisibleSteps, processorRef.getPattern().getGridSteps());
}

void StepGrid::pasteSteps()
{
    const auto clip = trado::clip::fromText (juce::SystemClipboard::getTextFromClipboard().toStdString());

    if (! clip)
        return;

    beginEdit();
    const auto written = trado::clip::paste (processorRef.getPattern(), selectedVoice, pasteStartStep(), *clip);
    endEdit();

    if (written.length() > 0)
        selectRange (written.first, written.last);

    repaint();
}

void StepGrid::duplicateSteps()
{
    if (! selected)
        return;

    beginEdit();
    const auto written = trado::clip::duplicate (processorRef.getPattern(), selectedVoice, selection);
    endEdit();

    if (written.length() > 0)
        selectRange (written.first, written.last);

    repaint();
}

void StepGrid::toggleMuteOfSelectedTrack()
{
    auto& row = *rows[static_cast<size_t> (selectedVoice)];
    row.mute.setToggleState (! row.mute.getToggleState(), juce::dontSendNotification);
    processorRef.setMuteFromEditor (selectedVoice, row.mute.getToggleState());
    repaint();
}

void StepGrid::toggleSoloOfSelectedTrack()
{
    auto& row = *rows[static_cast<size_t> (selectedVoice)];
    row.solo.setToggleState (! row.solo.getToggleState(), juce::dontSendNotification);
    processorRef.setSoloFromEditor (selectedVoice, row.solo.getToggleState());
    repaint();
}

void StepGrid::applyRangeOp (RangeOp op, Param p)
{
    if (! selected)
        return;

    const int voice = selectedVoice;
    const auto r = selection;
    auto get = [this, voice, p] (int s) { return valueOf (p, voice, s); };
    auto set = [this, voice, p] (int s, int value) { setValue (p, voice, s, value); };

    beginEdit();

    switch (op)
    {
        case RangeOp::rampUp:   trado::range::ramp (p, r, true, set); break;
        case RangeOp::rampDown: trado::range::ramp (p, r, false, set); break;
        case RangeOp::flat:     trado::range::flat (p, r, get (r.first), set); break; // every step takes the value of the first
        case RangeOp::random:   trado::range::randomise (p, r, ++randomSeed, voice, set); break;
        case RangeOp::plus:     trado::range::nudge (p, r, +1, get, set); break;
        case RangeOp::minus:    trado::range::nudge (p, r, -1, get, set); break;
        case RangeOp::invert:   trado::range::invert (p, r, get, set); break;
        case RangeOp::reset:    trado::range::flat (p, r, trado::draw::defaultOf (p), set); break; // the same value Alt+click writes
    }

    endEdit();
    repaint();
}

std::optional<trado::draw::Param> StepGrid::activeParam() const noexcept
{
    if (isValueMode())
        return modeParam();

    return std::nullopt;
}

void StepGrid::showEditMenu (const juce::PopupMenu::Options& options, std::optional<Param> param)
{
    enum { copy = 1, cut, paste, duplicate, clear, selectAll, selectNone, accent, flamItem, lock, condBase = 100, opBase = 20 };

    constexpr int kRangeOps = static_cast<int> (RangeOp::reset) + 1;
    const bool any = selected;
    juce::PopupMenu menu;

    auto add = [&menu] (int id, const char* text, const char* shortcut, bool enabled)
    {
        juce::PopupMenu::Item item (text);
        item.itemID = id;
        item.isEnabled = enabled;

        if (shortcut != nullptr)
            item.shortcutKeyDescription = shortcut;

        menu.addItem (item);
    };

    add (copy, any ? "Copy steps" : "Copy track", "Cmd+C", true);
    add (cut, any ? "Cut steps" : "Cut track", "Cmd+X", true);
    const juce::String pasteLabel = "Paste at step " + juce::String (pasteStartStep() + 1);
    add (paste, pasteLabel.toRawUTF8(), "Cmd+V", canPaste());
    add (duplicate, "Duplicate selection", "Cmd+D", any);
    add (clear, any ? "Clear steps" : "Clear track", "Delete", true);
    menu.addSeparator();
    add (selectAll, "Select all steps", "Cmd+A", true);
    add (selectNone, "Select none", "Esc", any);
    menu.addSeparator();
    add (accent, any ? "Accent on / off (selected steps)" : "Accent: select steps first (or Cmd+click a step)", nullptr, any);

    add (flamItem, any ? "Flam on / off (selected steps)" : "Flam: select steps first (or Cmd+Shift+click a step)", nullptr, any);

    juce::PopupMenu conditions;

    for (int c = 0; c < trado::condition::kCount; ++c)
        conditions.addItem (condBase + c, trado::condition::kNames[static_cast<size_t> (c)], any);

    menu.addSubMenu (any ? "Condition (selected steps)" : "Condition (select steps first)", conditions, any);
    add (lock, processorRef.getPattern().getLocked (selectedVoice) ? "Unlock track (generators may change it)" : "Lock track (generators skip it)", nullptr, true);
    menu.addSeparator();

    // The time offset says what its range operations do in ms: +/- 6 ms, invert = later <-> earlier.
    const bool offset = param == Param::offset;
    const juce::String nudgeMs = juce::String (trado::range::nudgeAmount (Param::offset)) + " ms";
    const juce::String opNames[kRangeOps] = { offset ? "Ramp up (earlier to later)" : "Ramp up", offset ? "Ramp down (later to earlier)" : "Ramp down",
                                     "Flat (first step's value)", "Random",
                                     offset ? "+" + nudgeMs + " (later)" : "+10 %", offset ? "-" + nudgeMs + " (earlier)" : "-10 %",
                                     offset ? "Invert (earlier <-> later)" : "Invert", "Reset value (default)" };
    juce::PopupMenu ops;

    for (int i = 0; i < kRangeOps; ++i)
    {
        if (i == kRangeOps - 1)
            ops.addSeparator();

        ops.addItem (opBase + i, opNames[i], param.has_value() && any);
    }

    menu.addSubMenu (param ? juce::String ("Range: ") + paramName (*param) + (any ? "" : " (select steps first)")
                           : juce::String ("Range (needs a value mode)"),
                     ops, param.has_value() && any);

    juce::Component::SafePointer<StepGrid> safe (this);
    trado::ui::menus::show (menu, *this, options,
                                         [safe, param] (int result)
                                         {
                                             if (safe == nullptr || result == 0)
                                                 return;

                                             switch (result)
                                             {
                                                 case copy:       safe->copySteps(); break;
                                                 case cut:        safe->cutSteps(); break;
                                                 case paste:      safe->pasteSteps(); break;
                                                 case duplicate:  safe->duplicateSteps(); break;
                                                 case clear:      safe->clearSteps(); break;
                                                 case selectAll:  safe->selectAllSteps(); break;
                                                 case selectNone: safe->clearSelection(); break;
                                                 case accent:     safe->toggleAccentOfSelection(); break;
                                                 case flamItem:   safe->toggleFlamOfSelection(); break;
                                                 case lock:       safe->toggleLockOfSelectedTrack(); break;
                                                 default:
                                                     if (result >= condBase && result < condBase + trado::condition::kCount)
                                                     {
                                                         if (safe->hasSelection())
                                                             safe->setConditionOfRange (safe->getSelectedVoice(), safe->getSelection(), result - condBase);

                                                         break;
                                                     }

                                                     if (param && result >= opBase && result < opBase + kRangeOps)
                                                         safe->applyRangeOp (static_cast<RangeOp> (result - opBase), *param);
                                                     break;
                                             }
                                         });
}
