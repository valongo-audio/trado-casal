#include "PopupPanels.h"
#include "NoteNames.h"
#include "Parts.h"

#include <tuple>

using trado::IconId;
namespace theme = trado::theme;

// --- GroovePanel -------------------------------------------------------------

GroovePanel::GroovePanel (trado::Pattern& p, TradoProcessor* proc)
    : trado::ui::WindowLayer ("Groove", false),
      pattern (p),
      processor (proc),
      slot (p.getSelectedPattern()),
      rows { { { "Timing", "Swing", "Delays every second step of a track: 50 % is straight, 66 % is the triplet feel, 75 % is the maximum.", "Tracks page, Swing" },
               { nullptr, "Humanize timing", "Random delay of every note, up to this many ms. It only delays, never plays early.", nullptr },
               { "Velocity", "Humanize velocity", "Random velocity offset of every note, up to +/- this value.", nullptr },
               { nullptr, "Beat emphasis", "Velocity added to the notes on the beat (quarter notes), and half of it to the ones on the off-beat 8th. 0 changes nothing.", nullptr },
               { nullptr, "Accent velocity", "Velocity of the accented steps (Cmd+click on a step). It replaces the step's own velocity.", nullptr },
               { "Notes", "Note length", "How long every note lasts, as a share of its part (a step, or the n-th of a Note Repeat step). 50 % is half.", "Tracks page, Length" },
               { nullptr, "Flam time", "How long before the hit its grace note sounds, in ms (steps with a flam: Cmd+Shift+click). The grace note has 60 % of the hit's velocity. "
                                       "It is left out on the first step after a start or a jump.", nullptr } } }
{
    namespace groove = trado::groove;

    struct Spec { double min, max, def; const char* suffix; };
    const std::array<Spec, 7> specs { { { groove::kMinSwing, groove::kMaxSwing, groove::kDefaultSwing, " %" },
                                        { 0, groove::kMaxHumanizeTiming, groove::kDefaultHumanizeTiming, " ms" },
                                        { 0, groove::kMaxHumanizeVelocity, groove::kDefaultHumanizeVelocity, "" },
                                        { 0, groove::kMaxBeatEmphasis, groove::kDefaultBeatEmphasis, "" },
                                        { groove::kMinAccentVelocity, groove::kMaxAccentVelocity, groove::kDefaultAccentVelocity, "" },
                                        { trado::notelen::kMin, trado::notelen::kMax, trado::notelen::kDefault, " %" },
                                        { trado::flam::kMinMs, trado::flam::kMaxMs, trado::flam::kDefaultMs, " ms" } } };

    hasDetail = true;

    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto& slider = rows[i].slider;
        slider.setName (rows[i].name); // the status line says "Swing 62 %" while it is dragged
        slider.setRange (specs[i].min, specs[i].max, 1.0);
        slider.setNumDecimalPlacesToDisplay (0);
        slider.setTextValueSuffix (specs[i].suffix);
        slider.setDoubleClickReturnValue (true, specs[i].def);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 24);
        trado::theme::styleSlider (slider);
        slider.setTooltip (rows[i].tip);
        slider.onDragStart = [this, i] { touch (static_cast<int> (i)); beginEdit(); };
        slider.onDragEnd = [this, &slider] { endEdit (slider.continuesScroll()); };
        addAndMakeVisible (slider);

        rows[i].rangeText = juce::String (juce::roundToInt (specs[i].min)) + " to " + juce::String (juce::roundToInt (specs[i].max)) + specs[i].suffix;
        rows[i].defaultText = juce::String (juce::roundToInt (specs[i].def)) + specs[i].suffix;
    }

    // Beat emphasis is an amount added to the velocity: "+8" (0 stays "0").
    rows[3].slider.textFromValueFunction = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (juce::roundToInt (v)); };
    rows[3].slider.updateText();

    // Each slider writes the part the window shows (never "whatever is selected now"), so a write can never land on a part it does not show.
    // When it matches the selected part and a processor is attached, notify the host as a gesture.
    static constexpr trado::undo::GrooveField fields[] = {
        trado::undo::GrooveField::swing, trado::undo::GrooveField::humanizeTiming, trado::undo::GrooveField::humanizeVelocity,
        trado::undo::GrooveField::beatEmphasis, trado::undo::GrooveField::accentVelocity,
        trado::undo::GrooveField::noteLength, trado::undo::GrooveField::flamTime };
    for (size_t i = 0; i < rows.size(); ++i)
        rows[i].slider.onValueChange = [this, i]
        {
            touch (static_cast<int> (i));
            setValue (fields[i], juce::roundToInt (rows[i].slider.getValue()));
        };

    applyAllButton.setTooltip ("Give every part this part's groove and rate. One undo step in each changed part's history");
    applyAllButton.onClick = [this]
    {
        const auto values = pattern.getGrooveAt (slot);
        bool changed = false;
        for (int target = 0; target < pattern.getNumParts(); ++target)
            if (target != slot)
            {
                trado::undo::GrooveGesture copy;
                copy.begin (target);
                copy.setAll (pattern, values);
                if (processor != nullptr) changed = copy.end (processor->editorMemory.undoStacks) || changed;
            }
        if (changed && onEdited) onEdited();
        applyAllButton.setEnabled (false);
    };
    closeButton.setTooltip ("Close the window. Esc");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addTop (applyAllButton, 140);
    addTop (closeButton, 96, true);
    setHint ("Double-click a slider to reset it" + trado::ui::dot() + "values are written as you move them");

    sync();
    setCount (partText());
    startTimerHz (10);
}

void GroovePanel::beginEdit()
{
    if (! edit.isOpen()) edit.begin (slot);
}

void GroovePanel::endEdit (bool joinPrevious)
{
    if (processor != nullptr)
    {
        if (edit.end (processor->editorMemory.undoStacks, joinPrevious) && onEdited) onEdited();
    }
    else edit.cancel();
}

void GroovePanel::setValue (trado::undo::GrooveField field, int value)
{
    const bool single = ! edit.isOpen();
    beginEdit();
    if (edit.set (pattern, field, value) && processor != nullptr && edit.slot() == pattern.getSelectedPattern())
    {
        using trado::undo::GrooveField;
        if (field == GrooveField::swing) processor->setSwingFromEditor (value);
        if (field == GrooveField::humanizeTiming) processor->setHumanizeTimingFromEditor (value);
        if (field == GrooveField::humanizeVelocity) processor->setHumanizeVelocityFromEditor (value);
        if (field == GrooveField::accentVelocity) processor->setAccentVelocityFromEditor (value);
    }
    if (single) endEdit();
}

juce::String GroovePanel::partText() const
{
    const auto& name = pattern.getPatternName (slot);
    return "part " + juce::String (slot + 1) + (name.empty() ? juce::String() : trado::ui::dot() + juce::String::fromUTF8 (name.c_str()));
}

void GroovePanel::touch (int row)
{
    if (row == touched)
        return;

    touched = row;
    repaint();
}

void GroovePanel::sync()
{
    rows[0].slider.setValue (pattern.getSwingAt (slot), juce::dontSendNotification);
    rows[1].slider.setValue (pattern.getHumanizeTimingAt (slot), juce::dontSendNotification);
    rows[2].slider.setValue (pattern.getHumanizeVelocityAt (slot), juce::dontSendNotification);
    rows[3].slider.setValue (pattern.getBeatEmphasisAt (slot), juce::dontSendNotification);
    rows[4].slider.setValue (pattern.getAccentVelocityAt (slot), juce::dontSendNotification);
    rows[5].slider.setValue (pattern.getNoteLengthAt (slot), juce::dontSendNotification);
    rows[6].slider.setValue (pattern.getFlamTimeAt (slot), juce::dontSendNotification);
    applyAllButton.setEnabled (trado::parts::grooveDiffers (pattern, slot)); // lit only when some part has another groove
}

void GroovePanel::timerCallback()
{
    // The selection moved while the window is open (a control note, the host): show and edit the new part. Otherwise only the button follows.
    if (const int selected = pattern.getSelectedPattern(); selected != slot && ! edit.isOpen())
    {
        slot = selected;
        sync();
        setCount (partText());
        repaint();
    }
    else
    {
        // Sync sliders if host automation updated the selected part's groove, without fighting an active mouse drag.
        const int vals[7] = { pattern.getSwingAt (slot), pattern.getHumanizeTimingAt (slot), pattern.getHumanizeVelocityAt (slot),
                              pattern.getBeatEmphasisAt (slot), pattern.getAccentVelocityAt (slot), pattern.getNoteLengthAt (slot),
                              pattern.getFlamTimeAt (slot) };

        for (size_t i = 0; i < rows.size(); ++i)
            if (! rows[i].slider.isMouseButtonDown() && juce::roundToInt (rows[i].slider.getValue()) != vals[i])
                rows[i].slider.setValue (vals[i], juce::dontSendNotification);

        applyAllButton.setEnabled (trado::parts::grooveDiffers (pattern, slot));
    }
}

/** The selected part's groove differs from the default (the button shows the part being edited, like the window). */
bool GroovePanel::isActive (const trado::Pattern& p)
{
    const auto g = p.getGroove();
    return g.swing != trado::groove::kDefaultSwing || g.humanizeVelocity != trado::groove::kDefaultHumanizeVelocity
        || g.humanizeTiming != trado::groove::kDefaultHumanizeTiming || g.accentVelocity != trado::groove::kDefaultAccentVelocity
        || g.beatEmphasis != trado::groove::kDefaultBeatEmphasis || p.getNoteLength() != trado::notelen::kDefault
        || p.getFlamTime() != trado::flam::kDefaultMs;
}

void GroovePanel::layoutBody()
{
    auto area = bodyArea.withWidth (juce::jmin (bodyArea.getWidth(), 640));

    for (auto& row : rows)
    {
        if (row.heading != nullptr)
            area.removeFromTop (kHeadingHeight);

        row.slider.setBounds (area.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).reduced (0, 6));
    }
}

void GroovePanel::paintBody (juce::Graphics& g)
{
    namespace theme = trado::theme;
    auto area = bodyArea.withWidth (juce::jmin (bodyArea.getWidth(), 640));

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];

        if (row.heading != nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold).withKerningFactor (0.05f));
            g.drawText (juce::String (row.heading).toUpperCase(), area.removeFromTop (kHeadingHeight).withTrimmedTop (8), juce::Justification::bottomLeft);
        }

        const auto line = area.removeFromTop (kRowHeight);

        if (static_cast<int> (i) == touched) // the control the detail column speaks about
        {
            g.setColour (theme::panelRaised.withAlpha (0.55f));
            g.fillRoundedRectangle (line.toFloat().expanded (6.0f, -1.0f), 5.0f);
        }

        g.setColour (theme::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (row.name, line.withWidth (kLabelWidth - 10), juce::Justification::centredLeft);
    }

    const auto& row = rows[static_cast<std::size_t> (touched)];
    const char* group = touched < 2 ? "Timing" : touched < 5 ? "Velocity" : "Notes";
    auto d = trado::ui::paintDetailHead (g, detailArea, row.name, juce::String (group) + trado::ui::dot() + "default " + row.defaultText);
    auto facts = d.removeFromBottom (4 * 22);
    g.setColour (trado::ui::tableTextColour (false));
    g.setFont (juce::FontOptions (13.5f));
    g.drawFittedText (row.tip, d, juce::Justification::topLeft, juce::jmax (1, d.getHeight() / 18), 1.0f);
    trado::ui::paintFacts (g, facts, { { "Range", row.rangeText }, { "Part", juce::String (slot + 1) + (pattern.getPatternName (slot).empty() ? juce::String() : trado::ui::dot() + juce::String::fromUTF8 (pattern.getPatternName (slot).c_str())) },
                                       { "Per track", row.perTrack != nullptr ? juce::String (row.perTrack) : juce::String ("no") }, { "Others", "Apply to all parts" } });
}

// --- TwoWaySwitch --------------------------------------------------------------

juce::Rectangle<float> TwoWaySwitch::half (int index) const
{
    auto r = getLocalBounds().toFloat();
    const float w = r.getWidth() * 0.5f;
    return r.withWidth (w).translated (w * static_cast<float> (index), 0.0f).reduced (2.0f);
}

void TwoWaySwitch::setChosen (int index)
{
    if (index != chosen)
    {
        chosen = index;
        repaint();
    }
}

void TwoWaySwitch::paint (juce::Graphics& g)
{
    namespace theme = trado::theme;
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    g.setColour (theme::background.brighter (0.03f).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);

    for (int i = 0; i < 2; ++i)
    {
        const bool on = i == chosen;

        if (on)
        {
            g.setColour (theme::accent.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (half (i), 4.0f);
        }

        g.setColour ((on ? juce::Colours::black : theme::textDim).withMultipliedAlpha (alpha));
        g.setFont (juce::FontOptions (12.0f, on ? juce::Font::bold : juce::Font::plain));
        g.drawText (labels[i], half (i), juce::Justification::centred, false);
    }
}

void TwoWaySwitch::mouseDown (const juce::MouseEvent& e)
{
    const int index = half (1).getX() - 2.0f <= e.position.x ? 1 : 0;

    if (index != chosen && isEnabled() && onChoose)
        onChoose (index);
}

// --- GearPanel ---------------------------------------------------------------

GearPanel::GearPanel (TradoProcessor& p, std::function<juce::PopupMenu()> noteMapMenu, std::function<juce::String()> noteMapName)
    : trado::ui::WindowLayer ("Settings", false), processor (p), buildNoteMapMenu (std::move (noteMapMenu)), currentNoteMap (std::move (noteMapName))
{
    const bool granted = TradoProcessor::inputFlagGranted();
    hasDetail = true;

    closeButton.setTooltip ("Close the window. Esc");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addTop (closeButton, 96, true);
    setHint ("Changes apply as you make them (they are not part of undo)");

    for (int ch = 1; ch <= 16; ++ch)
        outChannel.addItem (juce::String (ch), ch); // item id == channel

    outChannel.setTooltip ("MIDI channel the notes are sent on (General MIDI drums use 10)");
    outChannel.onChange = [this] { processor.getPattern().setMidiChannel (outChannel.getSelectedId()); };
    addAndMakeVisible (outChannel);

    noteMapButton.setTooltip ("Which note each of the tracks plays: General MIDI, one track per pad from C1 (Drum Rack), an engine's map or one of "
                              "your own. Shows the map the tracks follow (Custom when you changed notes by hand); new instances start with the last one you chose");
    noteMapButton.onClick = [this]
    {
        if (buildNoteMapMenu)
            trado::ui::menus::show (buildNoteMapMenu(), *this, juce::PopupMenu::Options().withTargetComponent (noteMapButton));
    };
    trado::ui::styleTextButton (noteMapButton, false);
    addAndMakeVisible (noteMapButton);

    inEnabled.setButtonText ({});
    inEnabled.setTooltip ("Reacts to the MIDI the host sends: notes equal to a track's note play it, and the control notes act (see the right)");
    inEnabled.onClick = [this] { processor.getPattern().setInputEnabled (inEnabled.getToggleState()); };
    addAndMakeVisible (inEnabled);

    inChannel.addItem ("Omni", 1); // item id == channel + 1
    for (int ch = 1; ch <= 16; ++ch)
        inChannel.addItem (juce::String (ch), ch + 1);

    inChannel.setTooltip ("Only react to this input channel (Omni = every channel)");
    inChannel.onChange = [this] { processor.getPattern().setInputChannel (inChannel.getSelectedId() - 1); };
    addAndMakeVisible (inChannel);

    for (int n = 0; n <= trado::midiin::kMaxBase; ++n)
        inBase.addItem (juce::String (trado::noteName (n)) + "  (" + juce::String (n) + ")", n + 1); // item id == note + 1

    inBase.setTooltip ("First of the " + juce::String (trado::midiin::kControlCount) + " control notes: mute of tracks, reset, part select (1-32); the two after them transpose the output down and up a semitone. A track's own note plays that track instead");
    inBase.onChange = [this] { processor.getPattern().setInputBase (inBase.getSelectedId() - 1); };
    addAndMakeVisible (inBase);

    zoomBox.addItem ("100 %", 100);
    zoomBox.addItem ("125 %", 125);
    zoomBox.addItem ("150 %", 150);
    zoomBox.setTooltip ("How big the whole interface is drawn. The window grows or shrinks with it (not part of the project)");
    zoomBox.onChange = [this] { if (onZoom) onZoom (zoomBox.getSelectedId()); };
    addAndMakeVisible (zoomBox);

    songMode.setTooltip ("Loop: the part you choose repeats. Song: at the end of a part the next one plays, and after the last one the first. "
                         "How long each part lasts is set per part. Saved with the project");
    songMode.onChoose = [this] (int index) { processor.getPattern().setSongMode (index == 1); songMode.setChosen (index); };
    addAndMakeVisible (songMode);

    sendToCasal.setTooltip ("Send the part changes (also the ones Song mode asks for) to the Casal instances that follow Trado. Off silences all of them at once; "
                            "Trado keeps playing and Song mode keeps advancing here. Each Casal can also stop following on its own. Saved with the project");
    sendToCasal.onChoose = [this] (int index) { processor.getPattern().setSendToCasal (index == 1); sendToCasal.setChosen (index); };
    addAndMakeVisible (sendToCasal);
    addMouseListener (this, true);

    inEnabled.setEnabled (granted);
    inChannel.setEnabled (granted);
    inBase.setEnabled (granted);

    sync();
    lastEvents = processor.getInputEventCount();
    startTimerHz (4);
}

void GearPanel::sync()
{
    const auto& pattern = processor.getPattern();
    outChannel.setSelectedId (pattern.getMidiChannel(), juce::dontSendNotification);
    inEnabled.setToggleState (pattern.getInputEnabled(), juce::dontSendNotification);
    inChannel.setSelectedId (pattern.getInputChannel() + 1, juce::dontSendNotification);
    inBase.setSelectedId (pattern.getInputBase() + 1, juce::dontSendNotification);
    zoomBox.setSelectedId (processor.editorMemory.zoomPercent.load(), juce::dontSendNotification);
    songMode.setChosen (pattern.getSongMode() ? 1 : 0);
    sendToCasal.setChosen (pattern.getSendToCasal() ? 1 : 0);

    if (const auto name = currentNoteMap ? currentNoteMap() : juce::String ("Choose..."); noteMapButton.getButtonText() != name)
        noteMapButton.setButtonText (name);
}

void GearPanel::timerCallback()
{
    sync(); // the map's name follows a choice in the menu, an undo or a note changed by hand

    const auto events = processor.getInputEventCount();
    const int transpose = processor.getPattern().getTranspose();

    if (events != lastEvents || transpose != lastTranspose)
    {
        lastEvents = events;
        lastTranspose = transpose;
        repaint (detailArea);
    }
}

void GearPanel::pointAt (int what)
{
    if (helpOf != what)
    {
        helpOf = what;
        repaint (detailArea);
    }
}

void GearPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).getPosition();
    pointAt (songMode.getBounds().contains (p) ? 1 : sendToCasal.getBounds().contains (p) ? 2 : 0);
}

void GearPanel::mouseExit (const juce::MouseEvent&) { pointAt (0); }

void GearPanel::layoutBody()
{
    auto a = bodyArea.withWidth (juce::jmin (bodyArea.getWidth(), 640));
    a.removeFromTop (kHeadingHeight);
    outChannel.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (90).reduced (0, 5));
    noteMapButton.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (260).reduced (0, 5)); // a map's name can be long
    a.removeFromTop (kHeadingHeight);
    inEnabled.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (40).reduced (0, 8));
    inChannel.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (90).reduced (0, 5));
    inBase.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (130).reduced (0, 5));
    a.removeFromTop (kHeadingHeight);
    songMode.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (150).reduced (0, 5));
    sendToCasal.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (110).reduced (0, 5));
    a.removeFromTop (kHeadingHeight);
    zoomBox.setBounds (a.removeFromTop (kRowHeight).withTrimmedLeft (kLabelWidth).withWidth (110).reduced (0, 5));
}

void GearPanel::paintBody (juce::Graphics& g)
{
    namespace theme = trado::theme;
    const bool granted = TradoProcessor::inputFlagGranted();
    auto a = bodyArea.withWidth (juce::jmin (bodyArea.getWidth(), 640));

    const auto heading = [&] (const char* t)
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold).withKerningFactor (0.05f));
        g.drawText (juce::String (t).toUpperCase(), a.removeFromTop (kHeadingHeight).withTrimmedTop (8), juce::Justification::bottomLeft);
    };

    const auto label = [&] (const char* t, bool active)
    {
        g.setColour (active ? theme::text : theme::textDim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (t, a.removeFromTop (kRowHeight).withWidth (kLabelWidth), juce::Justification::centredLeft);
    };

    heading ("MIDI out");
    label ("Channel", true);
    label ("Note map", true);
    heading ("MIDI in");
    label ("Enabled", granted);
    label ("Channel", granted);
    label ("Base note", granted);
    heading ("Song");
    label ("Loop | Song", true);
    label ("Pazo Link", true);
    heading ("Display");
    label ("Zoom", true);

    if (helpOf != 0) // the pointer is over one of the two song switches
    {
        auto d = trado::ui::paintDetailHead (g, detailArea, helpOf == 1 ? "Loop | Song" : "Pazo Link", "Song");
        g.setColour (trado::ui::tableTextColour (false));
        g.setFont (juce::FontOptions (13.5f));
        g.drawFittedText (helpOf == 1
                              ? "Loop: the part you choose repeats. Song: at the end of a part the next one plays, and after the last one the first. "
                                "How many bars each part lasts is set per part (the bars of the song bar); without them, its length in steps."
                              : "On (the default), Pazo can find and edit this Trado instance live. Part changes also reach connected Casal instances that follow Trado. "
                                "Off disconnects this instance from Link; Trado keeps playing and Song mode keeps advancing.",
                          d, juce::Justification::topLeft, juce::jmax (1, d.getHeight() / 18), 1.0f);
        return;
    }

    const auto base = processor.getPattern().getInputBase();
    auto d = trado::ui::paintDetailHead (g, detailArea, "MIDI in", "Control notes and pads");
    auto facts = d.removeFromBottom (3 * 22);
    g.setColour (trado::ui::tableTextColour (false));
    g.setFont (juce::FontOptions (13.5f));
    const int lastNote = std::min (127, base + trado::midiin::kBlockCount - 1); // a base of 80 or 81 cuts the two transpose notes
    const int transpose = processor.getPattern().getTranspose();
    g.drawFittedText ("Control notes " + juce::String (trado::noteName (base)) + " to " + juce::String (trado::noteName (lastNote))
                          + ": mute 1-14, reset, parts 1-32, then transpose -1 and +1 semitone. A track's own note plays it as a pad, with the velocity received.",
                      d, juce::Justification::topLeft, juce::jmax (1, d.getHeight() / 18), 1.0f);
    trado::ui::paintFacts (g, facts, { { "Host events", granted ? "received: " + juce::String (processor.getInputEventCount()) : juce::String ("-") },
                                       { "Input", granted ? juce::String ("on in this build") : juce::String ("needs the MIDI input flag") },
                                       { "Transpose", (transpose > 0 ? "+" : "") + juce::String (transpose) + " semitones" } });
}

// --- Presets window  -------------------------------------------------------------------------------------------

PresetPicker::PresetPicker (std::function<std::vector<Entry>()> listPresets) : trado::ui::WindowLayer ("Presets"), list (std::move (listPresets))
{
    namespace pl = trado::presetlist;
    hasDetail = true;

    search.onTextChange = [this] { filter.search = search.getText(); rebuildRows(); };

    closeButton.setTooltip ("Close the window. Esc");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    applyButton.setTooltip ("Load the selected song. Double-click or Return do the same");
    applyButton.onClick = [this] { apply (table.getSelectedRow()); };
    clearButton.setTooltip ("Empty the search, untick every tag and the favourites, and show all the songs");
    clearButton.onClick = [this]
    {
        filter.clearTags();
        filter.search = {};
        search.setText ({}, juce::dontSendNotification);
        explore.clearSearchText();
        rebuildRows();
    };
    addTop (clearButton, 92); // the same order as Casal's window: Clear all, Close, Apply
    addTop (closeButton, 78);
    addTop (applyButton, 96, true);

    saveSongButton.setTooltip ("Save the song to its file (without one it asks where): every part as a song, each with the configuration it has (a Drummer recipe, plus the steps you placed over it; or the steps). "
                               "Track settings and the note map are not stored");
    savePartButton.setTooltip ("Save part as song: the selected part alone as a song of 1 part. Loading it can replace one part");
    deleteButton.setTooltip ("Delete the selected song of yours from disk (the factory songs stay)");
    loadFileButton.setTooltip ("Open a .tradosong file from anywhere on disk (you can also drop one on the window)");
    saveFileButton.setTooltip ("Save the whole song (every part) to another .tradosong file; it is the song's file from then on");
    saveSongButton.onClick = [this] { if (onSaveSong) onSaveSong(); };
    savePartButton.onClick = [this] { if (onSavePartAsSong) onSavePartAsSong(); };
    deleteButton.onClick = [this] { deleteRow (table.getSelectedRow()); };
    loadFileButton.onClick = [this] { if (onLoadFile) onLoadFile(); };
    saveFileButton.onClick = [this] { if (onSaveFile) onSaveFile(); };
    addBottom (saveSongButton, 92);
    addBottom (savePartButton, 134);
    addBottom (deleteButton, 72);
    addBottom (loadFileButton, 100);
    addBottom (saveFileButton, 100);
    setHint ("Double-click or Apply loads" + trado::ui::dot() + "Delete key removes");

    addChip (favoritesChip, 100);
    favoritesChip.setRadioGroupId (0); // a chip that combines with the filters, as in Casal's windows
    favoritesChip.setTooltip ("Only the songs you starred");
    favoritesChip.onClick = [this] { filter.toggle (pl::Group::lists, pl::kFavoritesTag); rebuildRows(); };

    explore.onToggle = [this] (const std::string& key)
    {
        const auto colon = key.find (':');

        if (colon == std::string::npos)
            return;

        const int group = std::atoi (key.c_str());
        const auto tag = key.substr (colon + 1);

        if (group >= 0 && group < static_cast<int> (kShownGroups.size()))
            filter.toggle (kShownGroups[static_cast<std::size_t> (group)], tag);

        rebuildRows();
    };
    explore.setCompactGroups ({ 1, 3 }); // the closed bar: Use and Tempo; Genre, Energy and the lists are in the open panel
    explore.setInlineGroup (3);
    explore.onHeightChange = [this] { resized(); };
    addAndMakeVisible (explore);
    addAndMakeVisible (explore.toggleButton());

    auto& header = table.getHeader();
    header.addColumn ("", colFavorite, 28, 28, 28, juce::TableHeaderComponent::visible); // the star: not sortable
    header.addColumn ("Name", colName, 190, 120, -1, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Genre", colGenre, 78, 56, 130, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Use", colUse, 94, 70, 130, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("BPM", colBpm, 48, 42, 80, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Energy", colEnergy, 114, 96, 136, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Parts", colParts, 58, 48, 100, juce::TableHeaderComponent::defaultFlags);
    header.addColumn ("Source", colSource, 80, 60, 120, juce::TableHeaderComponent::defaultFlags);
    header.setSortColumnId (colName, true);
    trado::ui::styleTable (table);
    addAndMakeVisible (table);

    refresh();
}

void PresetPicker::refresh()
{
    all = list ? list() : std::vector<Entry>();

    // A tag remembered from another session that no song has now would filter with nothing to untick: drop it. So would a tag of a group this window
    // no longer offers (Feel, Parts, Source: a view saved by an older build).
    for (int g = 0; g < trado::presetlist::kNumGroups; ++g)
    {
        const auto group = static_cast<trado::presetlist::Group> (g);
        auto& ticked = filter.ticked[static_cast<std::size_t> (g)];

        if (std::find (kShownGroups.begin(), kShownGroups.end(), group) == kShownGroups.end())
        {
            ticked.clear();
            continue;
        }

        if (group == trado::presetlist::Group::lists) // the window shows no lists: only the Favorites chip lives in this group
        {
            for (auto it = ticked.begin(); it != ticked.end();)
                it = *it == trado::presetlist::kFavoritesTag ? std::next (it) : ticked.erase (it);
            continue;
        }

        const auto offered = trado::presetlist::availableTags (all, group);

        for (auto it = ticked.begin(); it != ticked.end();)
            it = std::find (offered.begin(), offered.end(), *it) == offered.end() ? ticked.erase (it) : std::next (it);
    }

    search.setTextToShowWhenEmpty ("Search " + juce::String (static_cast<int> (all.size())) + (all.size() == 1 ? " song" : " songs") + " by name, genre, use or style", trado::theme::textDim);
    rebuildRows();
}

void PresetPicker::rebuildTags()
{
    namespace pl = trado::presetlist;
    std::vector<trado::ui::ExploreFilters::Group> groups;

    for (std::size_t i = 0; i < kShownGroups.size(); ++i)
    {
        const auto group = kShownGroups[i];

        if (group == pl::Group::lists)
            continue; // not offered as a card (the Favorites chip is the favourites)

        trado::ui::ExploreFilters::Group out { pl::groupName (group), {} };

        for (const auto& tag : pl::availableTags (all, group))
        {
            out.items.push_back ({ std::to_string (i) + ":" + tag, tag, pl::countWith (all, filter, group, tag), filter.isTicked (group, tag) });
        }

        groups.push_back (std::move (out));
    }

    favoritesChip.setToggleState (filter.isTicked (pl::Group::lists, pl::kFavoritesTag), juce::dontSendNotification);
    explore.setGroups (std::move (groups));
}

void PresetPicker::setView (const trado::presetlist::View& view)
{
    namespace pl = trado::presetlist;
    filter = view.filter;
    sortKey = view.key;
    ascending = view.ascending;
    lastNotified = getView();
    search.setText (filter.search, juce::dontSendNotification);

    const int column = sortKey == pl::SortKey::parts ? colParts : sortKey == pl::SortKey::source ? colSource : sortKey == pl::SortKey::genre ? colGenre
                     : sortKey == pl::SortKey::use ? colUse : sortKey == pl::SortKey::energy ? colEnergy : sortKey == pl::SortKey::bpm ? colBpm : colName;
    table.getHeader().setSortColumnId (column, ascending); // goes through sortOrderChanged, which rebuilds the rows
    refresh();                                              // and tags no song has any more are dropped
}

void PresetPicker::notifyView()
{
    if (const auto now = getView(); ! (now == lastNotified))
    {
        lastNotified = now;

        if (onViewChanged)
            onViewChanged (now);
    }
}

void PresetPicker::rebuildRows()
{
    rows = trado::presetlist::filter (all, filter);
    trado::presetlist::sortBy (rows, sortKey, ascending);
    rebuildTags();
    setCount (juce::String (static_cast<int> (rows.size())) + " / " + juce::String (static_cast<int> (all.size())));
    table.updateContent();

    const juce::ScopedValueSetter<bool> guard (selecting, true); // pointing at a song is not choosing it
    int selectedRow = -1;

    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].name == selectedName && rows[i].factory == selectedFactory)
            selectedRow = static_cast<int> (i);

    if (selectedRow >= 0)
        table.selectRow (selectedRow, false, true);
    else
        table.deselectAllRows();

    table.repaint();
    updateButtons();
    repaint();
    notifyView();
}

const PresetPicker::Entry* PresetPicker::selectedEntry() const noexcept
{
    const int row = table.getSelectedRow();
    return row >= 0 && row < static_cast<int> (rows.size()) ? &rows[static_cast<std::size_t> (row)] : nullptr;
}

void PresetPicker::updateButtons()
{
    // Delete acts on the selected row; with none selected it has nothing to do. A factory song is part of the plugin: never deleted.
    const auto* e = selectedEntry();
    deleteButton.setEnabled (e != nullptr && trado::presetlist::canDelete (*e));
    applyButton.setEnabled (e != nullptr);

    // What Apply does is said once, where the buttons are, and only when it matters: a whole song replaces everything and is not undone.
    const auto dot = trado::ui::dot();
    setHint (e == nullptr || e->parts <= 0 ? "Double-click or Apply loads" + dot + "Delete key removes"
             : e->parts == 1 ? juce::String ("Apply asks: replace one part or the whole song")
                             : juce::String ("Apply replaces the whole song and cannot be undone (Cmd+Z does not bring it back)"));
}

void PresetPicker::selectedRowsChanged (int)
{
    if (const auto* e = selectedEntry())
    {
        selectedName = e->name;
        selectedFactory = e->factory;
    }

    updateButtons();
    repaint (detailArea);
}

void PresetPicker::sortOrderChanged (int columnId, bool forwards)
{
    namespace pl = trado::presetlist;
    sortKey = columnId == colParts ? pl::SortKey::parts : columnId == colSource ? pl::SortKey::source : columnId == colGenre ? pl::SortKey::genre
            : columnId == colUse ? pl::SortKey::use : columnId == colEnergy ? pl::SortKey::energy : columnId == colBpm ? pl::SortKey::bpm : pl::SortKey::name;
    ascending = forwards;
    rebuildRows();
}

void PresetPicker::cellClicked (int row, int columnId, const juce::MouseEvent& e)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;

    const auto entry = rows[static_cast<std::size_t> (row)]; // a copy: the list is rebuilt by what the callbacks do

    if (e.mods.isPopupMenu())
    {
        if (buildRowMenu)
            trado::ui::menus::show (buildRowMenu (entry), *this, juce::PopupMenu::Options());

        return;
    }

    if (columnId == colFavorite && onToggleFavorite)
        onToggleFavorite (entry);
}

void PresetPicker::apply (int row)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;

    const auto entry = rows[static_cast<std::size_t> (row)]; // a copy: the window goes away under it

    if (onClose)
        onClose();

    if (onLoad)
        onLoad (entry);
}

void PresetPicker::deleteRow (int row)
{
    if (row >= 0 && row < static_cast<int> (rows.size()) && onDelete)
        onDelete (rows[static_cast<std::size_t> (row)]);
}

void PresetPicker::moveSelection (int step)
{
    if (rows.empty())
        return;

    const int last = static_cast<int> (rows.size()) - 1;
    const int at = table.getSelectedRow();
    table.selectRow (at < 0 ? (step > 0 ? 0 : last) : juce::jlimit (0, last, at + step));
}

bool PresetPicker::layerKey (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        moveSelection (key == juce::KeyPress::downKey ? 1 : -1);
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        apply (table.getSelectedRow() >= 0 ? table.getSelectedRow() : 0);
        return true;
    }

    return false;
}

void PresetPicker::layoutBody()
{
    explore.toggleButton().setBounds (getWidth() - 166, favoritesChip.getY(), 146, favoritesChip.getHeight());
    auto whole = bodyArea.getUnion (detailArea);
    const int h = juce::jmin (explore.preferredHeight (whole.getWidth()), juce::jmax (0, whole.getHeight() - 150));
    explore.setBounds (whole.removeFromTop (h));
    bodyArea.removeFromTop (h + 6);
    detailArea.removeFromTop (h + 6);
    table.setBounds (bodyArea);

    if (scrollToSelected && table.getHeight() > 0 && table.getSelectedRow() >= 0)
    {
        scrollToSelected = false;
        table.scrollToEnsureRowIsOnscreen (table.getSelectedRow());
    }
}

void PresetPicker::paintCell (juce::Graphics& g, int row, int columnId, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int> (rows.size()))
        return;

    namespace theme = trado::theme;
    const auto& e = rows[static_cast<std::size_t> (row)];
    const juce::Rectangle<int> r (0, 0, width, height);
    g.setFont (juce::FontOptions (13.5f));

    switch (columnId)
    {
        case colFavorite:
        {
            juce::Path star;
            star.addStar (r.getCentre().toFloat(), 5, 3.2f, 7.0f);
            g.setColour (e.favorite ? theme::accent : theme::textDim.withAlpha (selected ? 0.8f : 0.4f));

            if (e.favorite)
                g.fillPath (star);
            else
                g.strokePath (star, juce::PathStrokeType (1.0f));

            break;
        }

        case colName:
            g.setColour (e.parts > 0 ? trado::ui::tableTextColour (selected) : theme::textDim);
            g.drawText (e.name, r.withTrimmedLeft (8).withTrimmedRight (6), juce::Justification::centredLeft, true);
            break;

        case colGenre:
            g.setColour (selected ? juce::Colours::white : theme::textDim);
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (e.genre.isEmpty() ? juce::String::charToString (0x2014) : e.genre, r.reduced (6, 0), juce::Justification::centredLeft, true);
            break;

        case colUse:
            g.setColour (selected ? juce::Colours::white : theme::textDim);
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (e.use.isEmpty() ? juce::String::charToString (0x2014) : e.use, r.reduced (6, 0), juce::Justification::centredLeft, true);
            break;

        case colEnergy:
        {
            if (e.energy <= 0)
            {
                g.setColour (theme::textDim.withAlpha (0.65f));
                g.setFont (juce::FontOptions (12.5f));
                g.drawText (juce::String::charToString (0x2014), r.reduced (6, 0), juce::Justification::centredLeft);
                break;
            }
            // Five amber pips + unified label matching Casal ("1 calm" .. "5 intense").
            for (int i = 0; i < 5; ++i)
            {
                const bool lit = i < e.energy;
                g.setColour (lit ? theme::accent : theme::textDim.withAlpha (selected ? 0.45f : 0.28f));
                g.fillRoundedRectangle (6.0f + (float) i * 9.0f, (float) height * 0.5f - 4.0f, 6.0f, 8.0f, 1.5f);
            }
            g.setColour (selected ? juce::Colours::white : theme::textDim);
            g.setFont (juce::FontOptions (11.5f));
            g.drawText (juce::String (trado::presetlist::energyLabel (e.energy)), r.withTrimmedLeft (56).withTrimmedRight (4),
                        juce::Justification::centredLeft, true);
            break;
        }

        case colBpm:
            g.setColour (selected ? juce::Colours::white : theme::textDim);
            g.drawText (e.bpm > 0 ? juce::String (e.bpm) : juce::String::charToString (0x2014), r.reduced (6, 0), juce::Justification::centredLeft);
            break;

        case colParts:
            g.setColour (e.parts > 1 ? theme::accent : selected ? juce::Colours::white : theme::textDim);
            g.drawText (e.parts > 0 ? juce::String (e.parts) : juce::String::charToString (0x2014), r.reduced (6, 0), juce::Justification::centredLeft);
            break;

        case colSource:
            g.setColour (e.factory ? theme::textDim : theme::accent.withMultipliedAlpha (0.8f));
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (e.factory ? "Factory" : "Yours", r.reduced (6, 0), juce::Justification::centredLeft);
            break;

        default: break;
    }
}

void PresetPicker::paintBody (juce::Graphics& g)
{
    namespace theme = trado::theme;

    if (rows.empty())
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (all.empty() ? "No songs yet. Save the song or one part as a song." : "Nothing matches.", table.getBounds().withTrimmedTop (60), juce::Justification::centredTop);
    }

    const auto* e = selectedEntry();

    if (e == nullptr)
        return;

    const auto& dot = trado::ui::dot();
    auto d = trado::ui::paintDetailHead (g, detailArea, e->name,
                                         e->parts <= 0 ? juce::String (e->factory ? "Factory" : "Yours") + dot + "not loadable"
                                                       : (e->genre.isEmpty() ? juce::String() : e->genre + dot) + (e->use.isEmpty() ? juce::String() : e->use + dot)
                                                             + (e->energy > 0 ? juce::String (trado::presetlist::energyLabel (e->energy)) + dot : juce::String()) + (e->bpm > 0 ? juce::String (e->bpm) + " bpm" + dot : juce::String())
                                                             + juce::String (e->parts) + (e->parts == 1 ? " part" : " parts") + dot + (e->factory ? "Factory" : "Yours")
                                                             + (e->file != juce::File() ? dot + e->file.getFileName() : juce::String()));

    if (e->parts <= 0) // a file that does not load says why
    {
        g.setColour (theme::accent);
        g.setFont (juce::FontOptions (13.5f));
        g.drawFittedText (e->reason.isEmpty() ? juce::String ("This file cannot be loaded.") : e->reason, d, juce::Justification::topLeft, juce::jmax (1, d.getHeight() / 18), 1.0f);
        return;
    }

    // What the song says, its feel and the styles it uses, then its parts with the room that is left. What Apply does is in the hint, by the buttons.
    if (e->description.isNotEmpty())
    {
        g.setColour (trado::ui::tableTextColour (false));
        g.setFont (juce::FontOptions (13.5f));
        g.drawFittedText (e->description, d.removeFromTop (72), juce::Justification::topLeft, 4, 1.0f);
    }

    if (! e->feel.empty() || ! e->styles.empty())
    {
        juce::String feel;

        for (const auto& f : e->feel)
            feel += (feel.isEmpty() ? "" : ", ") + juce::String::fromUTF8 (f.c_str());

        juce::String styles;

        for (const auto& st : e->styles)
            styles += (styles.isEmpty() ? "" : ", ") + st;

        trado::ui::paintSectionTitle (g, d.removeFromTop (22), "Feel and styles");
        g.setColour (trado::ui::tableTextColour (false));
        g.setFont (juce::FontOptions (12.0f));
        g.drawFittedText ((feel.isEmpty() ? juce::String() : feel + "\n") + styles, d.removeFromTop (54), juce::Justification::topLeft, 3, 1.0f);
    }

    trado::ui::paintSectionTitle (g, d.removeFromTop (22), "Parts");
    const int room = juce::jmax (1, d.getHeight() / 20);
    const int shown = static_cast<int> (e->partLines.size()) > room ? room - 1 : static_cast<int> (e->partLines.size());

    for (int i = 0; i < shown; ++i)
    {
        const auto& p = e->partLines[static_cast<std::size_t> (i)];
        auto line = d.removeFromTop (20);
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String (i + 1), line.removeFromLeft (22), juce::Justification::centredLeft);
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (12.0f));
        const int nameW = juce::jlimit (76, 124, line.getWidth() * 44 / 100);
        g.drawText (p.name.isEmpty() ? juce::String::charToString (0x2014) : p.name, line.removeFromLeft (nameW), juce::Justification::centredLeft, true);
        line.removeFromLeft (8);
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (juce::String (p.steps) + " st", line.removeFromLeft (38), juce::Justification::centredRight);
        line.removeFromLeft (10);
        g.drawText (p.what, line, juce::Justification::centredLeft, true);
    }

    if (shown < static_cast<int> (e->partLines.size()))
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("and " + juce::String (static_cast<int> (e->partLines.size()) - shown) + " more", d.removeFromTop (20).withTrimmedLeft (20), juce::Justification::centredLeft);
    }
}
