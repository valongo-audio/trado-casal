#include "StepGrid.h"
#include "StepGridDetail.h"
#include "NoteNames.h"
#include "RowRoleText.h"

// StepGrid: construction, the rows and their widgets, geometry, help, painting, and the playhead and page setters. The rest is split
// by area: StepGridSubRows.cpp, StepGridTracks.cpp (the Tracks page), StepGridEdit.cpp (mouse editing) and StepGridCommands.cpp
// (selection and commands); helpers shared by them are in StepGridDetail.h. The ruler above the grid is StepRuler.

using trado::IconId;
namespace theme = trado::theme;

namespace
{
juce::Colour voiceColour (const trado::Pattern& pattern, int voice)
{
    return juce::Colour (trado::iconColour (pattern.getRowIcon (voice)));
}
} // namespace

// --- StepGrid ---------------------------------------------------------------

StepGrid::StepGrid (TradoProcessor& p, trado::icons::Cache& c) : processorRef (p), icons (c)
{
    playingStep.fill (-1);
    rowOf.fill (0);
    activity.sync (processorRef.getVoiceHits());
    for (int v = 0; v < trado::kMaxRows; ++v)
    {
        rows.push_back (std::make_unique<Row> (icons));
        auto& row = *rows.back();

        row.note.setEditable (true); // click to type a note ("C1", "d#2") or a number 0-127
        row.note.setJustificationType (juce::Justification::centred);
        row.note.setColour (juce::Label::backgroundColourId, theme::panelRaised);
        row.note.setFont (juce::FontOptions (12.5f));
        row.note.onTextChange = [this, v] { commitNote (v); };
        addAndMakeVisible (row.note);

        for (auto* b : { &row.mute, &row.solo })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (*b);
        }

        row.mute.setColour (juce::TextButton::buttonOnColourId, theme::muteOn);
        row.solo.setColour (juce::TextButton::buttonOnColourId, theme::soloOn);
        row.mute.onClick = [this, v] { processorRef.setMuteFromEditor (v, rows[(size_t) v]->mute.getToggleState()); repaint(); };
        row.solo.onClick = [this, v] { processorRef.setSoloFromEditor (v, rows[(size_t) v]->solo.getToggleState()); repaint(); };

        row.expand.setClickingTogglesState (true);
        row.expand.setIconColour (voiceColour (processorRef.getPattern(), v));
        row.expand.setTooltip ("Unfold sub-rows: Velocity, Chance, Note Repeat and time Offset of this track at a glance");
        row.expand.onClick = [this, v] { toggleExpanded (v); };
        addAndMakeVisible (row.expand);
    }

    loadViews();
    syncFromPattern();
}

void StepGrid::rowsChanged()
{
    cancelGesture();
    selected = false;
    anchor = {};
    loadViews(); // the editor has emptied the sub-rows of every row
    numVisible = -1; // force updateVisibleRows to rebuild
    syncFromPattern();
}

void StepGrid::commitNote (int voice)
{
    auto& label = rows[(size_t) voice]->note;
    const int note = trado::parseNote (label.getText().toStdString());

    if (note >= 0)
    {
        beginEdit();
        processorRef.getPattern().setNote (voice, note);
        endEdit();
    }

    // Invalid text falls back to the current note; valid text is normalised ("c#1" -> "C#1").
    label.setText (trado::noteName (processorRef.getPattern().getNote (voice)), juce::dontSendNotification);
}

void StepGrid::syncFromPattern()
{
    const auto& pattern = processorRef.getPattern();

    for (int v = 0; v < trado::kMaxRows; ++v)
    {
        auto& row = *rows[(size_t) v];

        if (! row.note.isBeingEdited())
            row.note.setText (trado::noteName (pattern.getNote (v)), juce::dontSendNotification);

        row.mute.setToggleState (pattern.getMute (v), juce::dontSendNotification);
        row.solo.setToggleState (pattern.getSolo (v), juce::dontSendNotification);

        if (const auto colour = voiceColour (pattern, v); colour.getARGB() != expandColours[static_cast<size_t> (v)]) // the colour follows the row's icon
        {
            expandColours[static_cast<size_t> (v)] = colour.getARGB();
            row.expand.setIconColour (colour);
        }
    }

    updateVisibleRows();
    clampSelection();

    if (const auto key = patternPaintKey(); key != shownPaintKey)
    {
        shownPaintKey = key;
        repaint();
    }
}

std::uint64_t StepGrid::patternPaintKey() const
{
    const auto& pattern = processorRef.getPattern();
    std::uint64_t h = 14695981039346656037ull; // FNV-1a

    const auto mix = [&h] (std::uint64_t value)
    {
        for (int i = 0; i < 8; ++i, value >>= 8)
            h = (h ^ (value & 0xff)) * 1099511628211ull;
    };

    const int slot = pattern.getSelectedPattern();
    const int numRows = pattern.getNumRows();
    mix ((std::uint64_t) slot);
    mix ((std::uint64_t) numRows);
    mix ((std::uint64_t) pattern.getNumSteps());
    mix ((std::uint64_t) page);
    mix (tracksPage ? 1u : 0u);

    for (int v = 0; v < numRows; ++v)
    {
        mix ((std::uint64_t) pattern.getRowIcon (v));
        mix (std::hash<std::string>{} (pattern.getRowName (v)));

        for (const auto role : pattern.getRoles (v))
            mix ((std::uint64_t) (role + 1));

        mix ((pattern.getMute (v) ? 1u : 0u) | (pattern.getSolo (v) ? 2u : 0u) | (pattern.getHidden (v) ? 4u : 0u) | (pattern.getLocked (v) ? 8u : 0u)
             | (drummerLocks && processorRef.getDrummerState().isLocked (slot, v) ? 16u : 0u));
        mix ((std::uint64_t) pattern.getEffectiveLength (v));

        if (tracksPage)
        {
            for (int i = 0; i < kNumTrackColumns; ++i)
            {
                const auto c = static_cast<TrackColumn> (i);
                mix ((std::uint64_t) trackValueText (v, c).hashCode64());
                mix (isTrackValueDefault (v, c) ? 1u : 0u);
            }

            mix ((std::uint64_t) pattern.getLevel (v));
        }
        else
        {
            for (int column = 0; column < kVisibleSteps; ++column)
                mix (pattern.getRaw (v, page * kVisibleSteps + column)); // every value of a cell lives in its bits
        }
    }

    return h;
}

void StepGrid::updateVisibleRows()
{
    // Hidden tracks take no row (on the Tracks page every track has one). A state with every track hidden (the UI never produces it) shows
    // them all instead of an empty grid.
    const auto& pattern = processorRef.getPattern();
    std::array<int, trado::kMaxRows> newVisible {};
    int count = 0;
    const int numRows = pattern.getNumRows(); // the reserved rows past it are not rows

    for (int v = 0; v < numRows; ++v)
        if (tracksPage || ! pattern.getHidden (v))
            newVisible[static_cast<size_t> (count++)] = v;

    if (count == 0)
    {
        for (int v = 0; v < numRows; ++v)
            newVisible[static_cast<size_t> (v)] = v;

        count = numRows;
    }

    if (count == numVisible && newVisible == visibleVoices)
        return;

    numVisible = count;
    visibleVoices = newVisible;
    rowOf.fill (-1);

    for (int i = 0; i < numVisible; ++i)
        rowOf[static_cast<size_t> (visibleVoices[static_cast<size_t> (i)])] = i;

    cancelGesture();
    layoutRows();
    repaint();
}

// --- Geometry ----------------------------------------------------------------

juce::Rectangle<int> StepGrid::rowBounds (int voice) const
{
    if (rowOf[static_cast<size_t> (voice)] < 0)
        return {};

    const auto& l = layout[static_cast<size_t> (voice)];
    return { 0, l.top - scrollY, getWidth(), l.mainHeight };
}

juce::Rectangle<int> StepGrid::addRowBounds() const
{
    return addRowTop < 0 ? juce::Rectangle<int>() : juce::Rectangle<int> (0, addRowTop - scrollY, kHeaderWidth - 2, kAddRowHeight);
}

juce::Rectangle<int> StepGrid::subBounds (int voice, int sub) const
{
    const auto& l = layout[static_cast<size_t> (voice)];
    return { 0, l.subTop[static_cast<size_t> (sub)] - scrollY, getWidth(), l.subHeight[static_cast<size_t> (sub)] };
}

StepGrid::RowHit StepGrid::rowAtY (int y) const
{
    const int content = y + scrollY;

    if (y < 0 || y >= getHeight())
        return {};

    for (int i = 0; i < numVisible; ++i)
    {
        const int v = visibleVoices[static_cast<size_t> (i)];
        const auto& l = layout[static_cast<size_t> (v)];

        if (content < l.top || content >= l.bottom)
            continue;

        if (content < l.top + l.mainHeight)
            return { v, -1 };

        for (int k = 0; k < views[static_cast<size_t> (v)].count; ++k)
            if (content < l.subTop[static_cast<size_t> (k)] + l.subHeight[static_cast<size_t> (k)])
                return { v, k };
    }

    return {};
}

int StepGrid::voiceAtY (int y) const
{
    return rowAtY (y).voice;
}

juce::Rectangle<int> StepGrid::iconBounds (int voice) const
{
    const auto row = rowBounds (voice);
    return { kPad + kExpandWidth + kGap, row.getY(), kIconWidth, row.getHeight() };
}

int StepGrid::iconAt (juce::Point<int> p) const
{
    for (int v = 0; v < trado::kMaxRows; ++v)
        if (rowOf[static_cast<size_t> (v)] >= 0 && iconBounds (v).contains (p))
            return v;

    return -1;
}

juce::Rectangle<int> StepGrid::lockBounds (int voice) const
{
    const auto row = rowBounds (voice);
    return { kPad + kExpandWidth + kGap + kIconWidth + kNameWidth + kGap, row.getY(), kLockWidth, row.getHeight() };
}

int StepGrid::lockAt (juce::Point<int> p) const
{
    if (! drummerLocks)
        return -1;

    for (int v = 0; v < trado::kMaxRows; ++v)
        if (rowOf[static_cast<size_t> (v)] >= 0 && processorRef.getPattern().getRole (v) != trado::Pattern::kNoRole && lockBounds (v).contains (p))
            return v;

    return -1;
}

void StepGrid::setDrummerLocks (bool on)
{
    if (on == drummerLocks)
        return;

    drummerLocks = on;

    for (auto& row : rows) // a narrower note field next to the lock keeps its text readable with a thinner border
        row->note.setBorderSize (on ? juce::BorderSize<int> (1, 2, 1, 2) : juce::BorderSize<int> (1, 5, 1, 5));

    layoutRows();
    repaint();
}

juce::String StepGrid::getTooltip()
{
    const auto p = getMouseXYRelative();

    if (addRowBounds().contains (p))
        return "Add a row at the end of the list (up to 32). Right-click a row's strip to rename it, change its icon or piece, insert or delete it";

    if (iconAt (p) >= 0)
        return "Test note: plays this track's note. Studio Pro only calls the plugin while the transport is running, so start it first";

    if (const int v = lockAt (p); v >= 0)
    {
        const int slot = processorRef.getPattern().getSelectedPattern();
        const auto section = juce::String (slot + 1);
        return processorRef.getDrummerState().isLocked (slot, v)
                   ? "Drummer lock of section " + section + ": the Drummer keeps this track as it is (with hits, it plays around them). "
                     "Editing a track by hand in this view locks it. Click to unlock: the next gesture rewrites it"
                   : "Click to lock this track for the Drummer in section " + section + " (the Generate lock protects it in all the parts)";
    }

    const auto hit = rowAtY (p.y);

    if (tracksPage && p.x >= kHeaderWidth && hit.voice >= 0)
        if (const auto column = trackColumnAt (p.x))
            return trackTooltip (*column);

    if (p.x < kHeaderWidth && hit.sub >= 0)
        return "Sub-row: click to choose its value (Velocity, Chance, Repeat, Offset), make it a draw lane or remove it. The + adds another";

    if (p.x >= kHeaderWidth && hit.voice >= 0 && hit.sub < 0)
        return "Cmd+click on a step that is on: accent on / off (the pattern's accent velocity is in Groove). Cmd+Shift+click: flam on / off (a grace note just before the hit)";

    return p.x < kHeaderWidth && hit.voice >= 0 ? juce::String ("Click to select this track (its settings are on the Tracks page)") : juce::String();
}

juce::String StepGrid::getHelp (juce::Point<int> p, bool dragging)
{
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";

    if (tracksPage)
        return trackHelp (p, dragging);

    if (dragging && (gesture.kind == Gesture::Kind::value || gesture.kind == Gesture::Kind::draw))
        return juce::String (paramName (gesture.param)) + " " + paramValueText (gesture.param, valueOf (gesture.param, gesture.voice, gesture.step))
               + paramUnit (gesture.param) + dot + "Shift: fine" + dot + "Alt+click: " + (gesture.param == Param::offset ? "0" : "default");

    if (dragging)
        return {};

    if (addRowBounds().contains (p))
        return "Add a row at the end of the list" + dot + "right-click a row's strip: rename, icon, piece, insert, delete";

    if (iconAt (p) >= 0)
        return "Test note: plays this track's note (in Studio Pro, only with the transport running)";

    if (lockAt (p) >= 0)
        return "Drummer lock of this part: the Drummer keeps the track as it is" + dot + "click to lock or unlock";

    const auto hit = rowAtY (p.y);

    if (hit.voice < 0)
        return {};

    if (p.x < kHeaderWidth)
        return hit.sub >= 0 ? "Sub-row: click to choose its value, make it a draw lane or remove it" + dot + "+ adds another"
                            : "Click: select the track" + dot + "triangle: sub-rows" + dot + "M / S: mute, solo" + dot + "right-click: edit menu";

    const auto valueHelp = [&] (Param param)
    {
        if (param == Param::offset)
            return "Offset in ms: up = later, down = earlier; adds to the track's (Tracks page)" + dot + "drag up / down" + dot + "Shift: fine" + dot
                   + "Alt+click: 0" + dot + "Shift+click: ramp";

        return "Drag up / down: " + juce::String (paramName (param)).toLowerCase() + dot + "Shift: fine" + dot + "Alt+click: default" + dot
               + "Shift+click: ramp from the last step clicked";
    };

    if (hit.sub >= 0)
        return valueHelp (views[static_cast<std::size_t> (hit.voice)].sub[static_cast<std::size_t> (hit.sub)].param);

    switch (mode)
    {
        case EditMode::step:
            return "Click: on / off" + dot + "drag: paint" + dot + "Cmd+click: accent" + dot + "Cmd+Shift+click: flam" + dot + "right-click: edit menu";
        case EditMode::condition:
            return "Click: the laps it plays on (1:2, first...)" + dot + "Alt+click: always" + dot + "Cmd+click: accent";
        case EditMode::velocity:
        case EditMode::repeat:
        case EditMode::chance:
            break;
    }

    return valueHelp (modeParam());
}

void StepGrid::resized()
{
    layoutRows();
    revealTrack (selectedVoice); // the Drummer panel (or a resize) shortens the grid: keep the selected track in view
}

void StepGrid::clampScroll()
{
    scrollY = trado::gridscroll::clamp (scrollY, contentHeight, getHeight());
}

void StepGrid::revealTrack (int voice)
{
    // Scrolls the minimum so that the track and its unfolded sub-rows are in view (or at least the top of the track if they do not fit).
    if (rowOf[static_cast<size_t> (voice)] < 0)
        return;

    const auto& l = layout[static_cast<size_t> (voice)];
    scrollY = trado::gridscroll::reveal (scrollY, l.top, l.bottom, contentHeight, getHeight());
    layoutRows();
    repaint();
}

void StepGrid::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (contentHeight <= getHeight())
    {
        Component::mouseWheelMove (e, wheel);
        return;
    }

    // Two-finger trackpad scrolling sends many tiny deltas: the accumulator keeps the fractions, so slow gestures are not lost.
    const int pixels = wheelAccumulator.add (wheel.deltaY, wheel.isReversed);

    if (pixels == 0)
        return;

    scrollY += pixels;
    clampScroll();
    layoutRows();
    repaint();
}

void StepGrid::layoutRows()
{
    // Row geometry in content coordinates: the main rows share the height exactly as before (so without sub-rows nothing
    // changes); unfolded tracks add their sub-rows below their main row, and the whole thing scrolls if it is taller than the grid.
    int y = 0;
    const bool addStrip = processorRef.getPattern().getNumRows() < trado::kMaxRows; // room for one more row: the strip that adds it sits at the end
    const int available = getHeight() - (addStrip ? kAddRowHeight : 0);
    const bool fits = numVisible <= 0 || available >= numVisible * kMinMainRowHeight; // otherwise every row has the minimum and the list scrolls

    for (int i = 0; i < numVisible; ++i)
    {
        const int v = visibleVoices[static_cast<size_t> (i)];
        auto& l = layout[static_cast<size_t> (v)];
        const auto& view = views[static_cast<size_t> (v)];

        l.top = y;
        l.mainHeight = fits ? available * (i + 1) / numVisible - available * i / numVisible : kMinMainRowHeight;
        y += l.mainHeight;

        for (int k = 0; k < kMaxSubRows; ++k)
        {
            l.subTop[static_cast<size_t> (k)] = y;
            l.subHeight[static_cast<size_t> (k)] = view.sub[static_cast<size_t> (k)].tall ? kLaneHeight : kSubRowHeight;

            if (view.expanded && ! tracksPage && k < view.count) // the Tracks page has no sub-rows
                y += l.subHeight[static_cast<size_t> (k)];
            else
                l.subHeight[static_cast<size_t> (k)] = 0;
        }

        l.bottom = y;
    }

    addRowTop = addStrip ? y : -1;
    contentHeight = y + (addStrip ? kAddRowHeight : 0);
    clampScroll();

    for (int v = 0; v < trado::kMaxRows; ++v)
    {
        auto& hiddenRow = *rows[static_cast<size_t> (v)];
        const bool shown = rowOf[static_cast<size_t> (v)] >= 0;

        for (juce::Component* c : { static_cast<juce::Component*> (&hiddenRow.expand), static_cast<juce::Component*> (&hiddenRow.note),
                                    static_cast<juce::Component*> (&hiddenRow.mute), static_cast<juce::Component*> (&hiddenRow.solo) })
            c->setVisible (shown);

        if (! shown)
            continue;

        auto bounds = rowBounds (v).withWidth (kHeaderWidth).reduced (kPad, 0);
        const int h = juce::jmin (bounds.getHeight() - 4, 24);
        auto& row = *rows[(size_t) v];

        auto place = [&] (juce::Component& c, int width)
        {
            c.setBounds (bounds.removeFromLeft (width).withSizeKeepingCentre (width, h));
            bounds.removeFromLeft (kGap);
        };

        row.expand.setToggleState (views[static_cast<size_t> (v)].expanded && ! tracksPage, juce::dontSendNotification);
        row.expand.setEnabled (! tracksPage);
        place (row.expand, kExpandWidth);
        bounds.removeFromLeft (kIconWidth + kNameWidth + kGap); // icon and name are painted

        if (drummerLocks) // the Drummer lock is painted at the left of the note field
        {
            bounds.removeFromLeft (kLockWidth + 1);
            place (row.note, kNoteWidth - kLockWidth - 1);
        }
        else
            place (row.note, kNoteWidth);
        place (row.mute, kButtonWidth);
        place (row.solo, kButtonWidth);
    }
}

juce::Rectangle<float> StepGrid::cellBounds (int voice, int column) const
{
    const auto area = getLocalBounds().withTrimmedLeft (kHeaderWidth).toFloat();
    const float w = area.getWidth() / kVisibleSteps;
    const auto row = rowBounds (voice);

    return { area.getX() + w * (float) column, (float) row.getY(), w, (float) row.getHeight() };
}

juce::Rectangle<float> StepGrid::subCellBounds (int voice, int sub, int column) const
{
    const auto area = getLocalBounds().withTrimmedLeft (kHeaderWidth).toFloat();
    const float w = area.getWidth() / kVisibleSteps;
    const auto row = subBounds (voice, sub);

    return { area.getX() + w * (float) column, (float) row.getY(), w, (float) row.getHeight() };
}

bool StepGrid::stepAtX (int x, int& step) const
{
    // Returns the absolute step: page * 16 + column.
    const auto area = getLocalBounds().withTrimmedLeft (kHeaderWidth);

    if (x < area.getX() || x >= area.getRight())
        return false;

    const int column = (x - area.getX()) * kVisibleSteps / area.getWidth();
    step = page * kVisibleSteps + column;
    return column >= 0 && column < kVisibleSteps && step < processorRef.getPattern().getGridSteps();
}

bool StepGrid::cellAt (juce::Point<int> p, int& voice, int& step) const
{
    const auto hit = rowAtY (p.y);

    if (hit.voice < 0 || hit.sub >= 0 || ! stepAtX (p.x, step))
        return false;

    voice = hit.voice;
    return true;
}

// --- Painting ----------------------------------------------------------------

void StepGrid::paint (juce::Graphics& g)
{
    const auto& pattern = processorRef.getPattern();
    const bool anySolo = pattern.anySolo();
    const auto clip = g.getClipBounds();

    for (int v = 0; v < trado::kMaxRows; ++v)
    {
        if (rowOf[static_cast<size_t> (v)] < 0)
            continue; // hidden track: no row, but it keeps sounding

        const auto& l = layout[static_cast<size_t> (v)];

        if (l.bottom - scrollY < clip.getY() || l.top - scrollY > clip.getBottom())
            continue; // scrolled out of view

        const bool audible = pattern.isAudible (v, anySolo);
        const auto colour = voiceColour (pattern, v);
        const auto row = rowBounds (v).reduced (0, 1);

        // Track strip: icon and name in the track colour (dimmed when the track is silent). The selected track is
        // raised and carries a bar in its colour on the left.
        g.setColour (v == selectedVoice ? theme::panelRaised : theme::panel);
        g.fillRoundedRectangle (row.withWidth (kHeaderWidth - 2).toFloat(), 5.0f);

        if (v == selectedVoice)
        {
            g.setColour (colour);
            g.fillRoundedRectangle (row.withWidth (4).toFloat(), 2.0f);
        }

        const auto fg = audible ? colour : colour.withMultipliedSaturation (0.3f).withMultipliedBrightness (0.55f);
        auto text = row.withTrimmedLeft (kPad + kExpandWidth + kGap).toFloat();
        const float iconSize = juce::jmin ((float) kIconWidth, text.getHeight() - 2.0f);

        icons.draw (g, pattern.getRowIcon (v), text.removeFromLeft ((float) kIconWidth).withSizeKeepingCentre (iconSize, iconSize), fg);
        g.setColour (audible ? theme::text : theme::textDim);
        g.setFont (juce::FontOptions (13.0f));
        text.removeFromLeft (3.0f);
        auto nameBox = text.removeFromLeft ((float) kNameWidth);
        const bool twoLines = nameBox.getHeight() >= 23.0f; // the piece of the row  under its name, when the row is tall enough

        g.drawText (juce::String::fromUTF8 (pattern.getRowLabel (v).c_str()), twoLines ? nameBox.removeFromTop (nameBox.getHeight() * 0.6f) : nameBox,
                    juce::Justification::centredLeft, true);

        if (twoLines)
        {
            const auto& roles = pattern.getRoles (v); // every piece of the row, the main one first; the ellipsis keeps a long list inside the strip
            g.setFont (juce::FontOptions (8.5f));
            g.setColour (! roles.empty() ? colour.withAlpha (audible ? 0.9f : 0.45f) : theme::textDim.withAlpha (0.55f));
            g.drawText (! roles.empty() ? juce::String (trado::style::rolesStripText (roles)) : juce::String ("no piece"), nameBox.withTrimmedTop (-2.0f),
                        juce::Justification::centredLeft, true);
        }

        if (const float flash = activity.getLevel (v); flash > 0.0f)
        {
            // a small dot on the upper right of the icon flashes when the track fires a note (it fades in about 270 ms).
            const auto iconBox = iconBounds (v).toFloat();
            const auto dot = juce::Rectangle<float> (iconBox.getRight() - 6.0f, iconBox.getY() + 3.0f, 6.0f, 6.0f);
            g.setColour (colour.withAlpha (flash * 0.3f));
            g.fillEllipse (dot.expanded (2.0f));
            g.setColour (juce::Colours::white.interpolatedWith (colour, 1.0f - flash).withAlpha (0.35f + 0.65f * flash));
            g.fillEllipse (dot);
        }

        if (pattern.getLocked (v))
        {
            // Small lock badge on the lower right of the icon: the generators skip this track (hand edits still work).
            const auto iconBox = iconBounds (v).toFloat();
            icons.draw (g, IconId::lock, juce::Rectangle<float> (iconBox.getRight() - 9.0f, iconBox.getBottom() - 11.0f, 11.0f, 11.0f), theme::accent);
        }

        if (drummerLocks && pattern.getRole (v) != trado::Pattern::kNoRole) // a row without a piece is not the Drummer's: nothing to lock
        {
            // Drummer view: the Drummer lock of the selected section. Locked: lock in the accent colour and a light tint
            // over the strip; unlocked: a faint lock that can be clicked.
            const bool locked = processorRef.getDrummerState().isLocked (pattern.getSelectedPattern(), v);

            if (locked)
            {
                g.setColour (theme::accent.withAlpha (0.10f));
                g.fillRoundedRectangle (row.withWidth (kHeaderWidth - 2).toFloat(), 5.0f);
            }

            const auto box = lockBounds (v).toFloat().withSizeKeepingCentre (12.0f, 12.0f);
            icons.draw (g, IconId::lock, box, locked ? theme::accent : theme::textDim.withAlpha (0.28f));
        }

        if (tracksPage)
        {
            paintTrackRow (g, v, colour);
            continue;
        }

        // Cells. The steps from the track's length on are faded and do not sound; a thin line in the track colour marks where the loop ends.
        const int length = pattern.getEffectiveLength (v);

        for (int column = 0; column < kVisibleSteps; ++column)
        {
            const int s = page * kVisibleSteps + column; // absolute step
            const auto cell = cellBounds (v, column).reduced (1.5f);
            const bool on = pattern.get (v, s);
            const float tint = on ? (audible ? 1.0f : 0.3f) : (audible ? (column % 4 == 0 ? 0.20f : 0.12f) : 0.06f);

            g.setColour (theme::background.interpolatedWith (colour, tint));
            g.fillRoundedRectangle (cell, 4.0f);

            if (on && mode == EditMode::repeat)
            {
                // The cell split into n thin columns, one per part of the step.
                const int n = pattern.getRepeat (v, s);
                const float gap = n > 1 ? 2.0f : 0.0f;
                const float partW = (cell.getWidth() - gap * (float) (n - 1)) / (float) n;

                g.setColour (theme::background.interpolatedWith (colour, audible ? 0.2f : 0.1f));
                g.fillRoundedRectangle (cell, 4.0f);
                g.setColour (theme::background.interpolatedWith (colour, tint));

                for (int k = 0; k < n; ++k)
                    g.fillRoundedRectangle (cell.getX() + (partW + gap) * (float) k, cell.getY(), partW, cell.getHeight(),
                                            juce::jmin (4.0f, partW * 0.5f));
            }
            else if (on && isValueMode())
            {
                // Bar height = the value; the cell behind it is dimmed so the bar reads as the value.
                g.setColour (theme::background.interpolatedWith (colour, audible ? 0.2f : 0.1f));
                g.fillRoundedRectangle (cell, 4.0f);

                const float h = juce::jmax (3.0f, cell.getHeight() * trado::draw::fractionOf (modeParam(), valueOf (modeParam(), v, s)));
                g.setColour (theme::background.interpolatedWith (colour, tint));
                g.fillRoundedRectangle (cell.withTrimmedTop (cell.getHeight() - h), juce::jmin (4.0f, h * 0.5f));
            }

            if (on && pattern.getChance (v, s) < trado::cell::kMaxChance)
            {
                // Small corner mark (any mode): this step does not always sound.
                const float m = 8.0f;
                juce::Path mark;
                mark.addTriangle (cell.getRight() - m - 1.0f, cell.getY() + 1.0f, cell.getRight() - 1.0f, cell.getY() + 1.0f,
                                  cell.getRight() - 1.0f, cell.getY() + m + 1.0f);
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.fillPath (mark);
            }

            if (on && pattern.getAccent (v, s))
            {
                // Small accent-coloured wedge in the top-left corner (any mode): this step is accented.
                const float m = 9.0f;
                juce::Path mark;
                mark.addTriangle (cell.getX() + 1.0f, cell.getY() + 1.0f, cell.getX() + m + 1.0f, cell.getY() + 1.0f,
                                  cell.getX() + 1.0f, cell.getY() + m + 1.0f);
                g.setColour (theme::accent);
                g.fillPath (mark);
            }

            if (on && pattern.getFlam (v, s))
            {
                // Two small ticks on the left edge, a short one (the grace note) and a taller one (the hit): this step has a flam.
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.fillRoundedRectangle (cell.getX() + 3.5f, cell.getCentreY() - 3.0f, 2.0f, 6.0f, 1.0f);
                g.fillRoundedRectangle (cell.getX() + 8.0f, cell.getCentreY() - 6.0f, 2.0f, 12.0f, 1.0f);
            }

            if (on && pattern.getCellLocked (v, s))
            {
                // A small dot in the bottom-right corner: this hit is locked, the Drummer and Generate leave it alone.
                g.setColour (juce::Colours::black.withAlpha (0.75f));
                g.fillEllipse (cell.getRight() - 7.0f, cell.getBottom() - 7.0f, 4.0f, 4.0f);
            }

            const int cond = pattern.getCondition (v, s);

            if (mode == EditMode::condition)
            {
                // The condition of the step as text (steps with "always" show nothing).
                if (cond != trado::condition::kAlways)
                {
                    g.setColour (on ? juce::Colours::black.withAlpha (audible ? 0.85f : 0.5f) : theme::textDim);
                    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
                    g.drawText (trado::condition::kLabels[static_cast<size_t> (cond)], cell, juce::Justification::centred);
                }
            }
            else if (on && cond != trado::condition::kAlways)
            {
                // Small pale-blue wedge in the bottom-left corner (any mode except Condition, which writes the label): this step only plays on some laps.
                const float m = 9.0f;
                juce::Path mark;
                mark.addTriangle (cell.getX() + 1.0f, cell.getBottom() - m - 1.0f, cell.getX() + 1.0f, cell.getBottom() - 1.0f,
                                  cell.getX() + m + 1.0f, cell.getBottom() - 1.0f);
                g.setColour (juce::Colour (0xff6ec6ff));
                g.fillPath (mark);
            }

            if (on && pattern.getRepeat (v, s) > 1)
            {
                // Small diamond in the bottom-right corner (any mode): this step is split into several notes.
                const float r = 4.0f;
                const float cx = cell.getRight() - r - 1.5f, cy = cell.getBottom() - r - 1.5f;
                juce::Path mark;
                mark.startNewSubPath (cx, cy - r);
                mark.lineTo (cx + r, cy);
                mark.lineTo (cx, cy + r);
                mark.lineTo (cx - r, cy);
                mark.closeSubPath();
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.fillPath (mark);
            }

            paintBeyondLength (g, cellBounds (v, column), cell, colour, s, length, 4.0f);

            if (isValueMode() && anchor.voice == v && anchor.step == s && anchor.param == modeParam())
            {
                g.setColour (theme::accent); // the start point of a Shift+click ramp
                g.fillRect (cell.getX() + 4.0f, cell.getBottom() - 3.0f, cell.getWidth() - 8.0f, 2.0f);
            }

            if (s == playingStep[static_cast<size_t> (v)])
            {
                g.setColour (juce::Colours::white);
                g.drawRoundedRectangle (cell.reduced (0.75f), 4.0f, 1.5f);
            }
        }

        for (int k = 0; k < views[static_cast<size_t> (v)].count && views[static_cast<size_t> (v)].expanded; ++k)
            paintSubRow (g, v, k, audible, colour);

        if (selected && v == selectedVoice)
        {
            // The selected steps of this track (the part on the visible page), over the main row and its sub-rows.
            const int c0 = std::max (selection.first - page * kVisibleSteps, 0), c1 = std::min (selection.last - page * kVisibleSteps, kVisibleSteps - 1);

            if (c0 <= c1)
            {
                const auto left = cellBounds (v, c0), right = cellBounds (v, c1);
                const float top = (float) (l.top - scrollY), bottom = (float) (l.bottom - scrollY);
                const juce::Rectangle<float> box (left.getX(), top, right.getRight() - left.getX(), bottom - top);

                g.setColour (theme::accent.withAlpha (0.16f));
                g.fillRoundedRectangle (box.reduced (0.5f), 4.0f);
                g.setColour (theme::accent.withAlpha (0.9f));
                g.drawRoundedRectangle (box.reduced (0.75f), 4.0f, 1.5f);
            }
        }
    }

    if (const auto add = addRowBounds(); ! add.isEmpty() && add.getBottom() > 0 && add.getY() < getHeight()) // the strip that adds a row at the end
    {
        const auto box = add.reduced (0, 1).toFloat();
        g.setColour (theme::panelRaised.withAlpha (0.72f));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (theme::panelRaised.brighter (0.18f));
        g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (theme::text.withAlpha (0.82f));
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (juce::String::charToString (0xff0b) + "  Add row", add, juce::Justification::centred);
    }

    float thumbY = 0.0f, thumbH = 0.0f;

    if (trado::gridscroll::thumb (contentHeight, getHeight(), scrollY, thumbY, thumbH)) // scroll position indicator
    {
        g.setColour (theme::textDim.withAlpha (0.12f));
        g.fillRoundedRectangle ((float) getWidth() - 8.0f, 0.0f, 6.0f, (float) getHeight(), 3.0f);
        g.setColour (theme::textDim.withAlpha (0.75f));
        g.fillRoundedRectangle ((float) getWidth() - 8.0f, thumbY, 6.0f, thumbH, 3.0f);
    }

    paintValueTip (g);
}

void StepGrid::paintBeyondLength (juce::Graphics& g, juce::Rectangle<float> slot, juce::Rectangle<float> cell, juce::Colour colour, int step, int length,
                                  float corner) const
{
    if (step < length)
        return;

    g.setColour (theme::background.withAlpha (0.68f)); // fades the cell towards the background: its data is kept, it just does not play
    g.fillRoundedRectangle (cell.expanded (0.5f), corner);

    if (step == length)
    {
        g.setColour (colour.withAlpha (0.6f));
        g.fillRect (slot.getX() - 1.0f, cell.getY(), 2.0f, cell.getHeight());
    }
}

// --- Playhead, activity, selected track and page ------------------------------

void StepGrid::setPlayingStep (int step)
{
    for (int v = 0; v < trado::kMaxRows; ++v)
        setPlayingStep (v, step);
}

void StepGrid::setPlayingStep (int voice, int step)
{
    auto& shown = playingStep[static_cast<size_t> (voice)];

    if (step != shown)
    {
        const int before = shown;
        shown = step;
        repaintStep (voice, before); // only the two cells whose frame moved, not the whole grid
        repaintStep (voice, step);
    }
}

void StepGrid::repaintStep (int voice, int step)
{
    const int column = step - page * kVisibleSteps;

    if (tracksPage || step < 0 || column < 0 || column >= kVisibleSteps || rowOf[static_cast<size_t> (voice)] < 0)
        return;

    repaint (cellBounds (voice, column).getSmallestIntegerContainer().expanded (1));
}

void StepGrid::tickActivity()
{
    std::array<float, trado::kMaxRows> before {};

    for (int v = 0; v < trado::kMaxRows; ++v)
        before[static_cast<size_t> (v)] = activity.getLevel (v);

    if (! activity.tick (processorRef.getVoiceHits()))
        return;

    for (int v = 0; v < trado::kMaxRows; ++v)
        if (! juce::exactlyEqual (before[static_cast<size_t> (v)], activity.getLevel (v)) && rowOf[static_cast<size_t> (v)] >= 0)
            repaint (iconBounds (v).expanded (2));
}

#if TRADO_UI_SNAPSHOT
void StepGrid::setActivityForSnapshot (int voice, float level)
{
    activity.setLevel (voice, level);
    repaint();
}
#endif

void StepGrid::setSelectedVoice (int voice)
{
    if (voice != selectedVoice)
    {
        selectedVoice = voice;
        revealTrack (voice); // selecting a track brings it (and its sub-rows) into view
        repaint();
    }
}

void StepGrid::setPage (int newPage)
{
    const int maxPage = juce::jmax (0, processorRef.getPattern().getGridSteps() / kVisibleSteps - 1);
    newPage = juce::jlimit (0, maxPage, newPage);

    if (newPage != page)
    {
        page = newPage;
        cancelGesture();
        repaint();
    }
}
