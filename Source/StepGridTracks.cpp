#include "StepGrid.h"
#include "TrackColumns.h"

// StepGrid: the Tracks page (E10.6, layout C), where each row shows its track's settings in columns instead of the step cells: the
// columns, their values and how they are drawn, edited and explained. The rest of the grid is in StepGrid.cpp and the StepGrid*.cpp files.

using trado::IconId;
namespace theme = trado::theme;

namespace
{
const char* directionName (int dir)
{
    static const char* names[] = { "Forward", "Backward", "Ping-pong", "Random" };
    return names[juce::jlimit (0, 3, dir)];
}

/** Rotation as the Tracks page shows it: the shortest way, "+3" to the right or "-2" to the left of the track's loop. */
juce::String rotationText (int rotation, int numSteps)
{
    const int r = rotation % numSteps;

    if (r == 0)
        return "0";

    return r <= numSteps / 2 ? "+" + juce::String (r) : "-" + juce::String (numSteps - r);
}

static_assert (trado::trackcols::kCount == StepGrid::kNumTrackColumns, "TrackColumns.h and StepGrid::TrackColumn must list the same columns");
static_assert (static_cast<int> (StepGrid::TrackColumn::offset) == trado::trackcols::offset && static_cast<int> (StepGrid::TrackColumn::channel) == trado::trackcols::channel && static_cast<int> (StepGrid::TrackColumn::hide) == trado::trackcols::hide);

/** A time offset as the Tracks page shows it: "0", or signed with the unit ("+5 ms", or a true minus sign (U+2212) and "8 ms"). */
juce::String offsetText (int ms)
{
    if (ms == 0)
        return "0";

    return (ms > 0 ? juce::String ("+") : juce::String::charToString (0x2212)) + juce::String (std::abs (ms)) + " ms";
}

const juce::Colour kDefaultValueText { 0xff6c6c76 }; // a value at its default: quieter than textDim, so the ones that differ stand out

/** What the Tracks page writes for "follows the part" (Track steps, Rate) and "no group" (Choke). */
juce::String dash()
{
    return juce::String::charToString (0x2014);
}
} // namespace

// --- Tracks page --------------------------------------------------------------

juce::Range<float> StepGrid::trackColumnSpan (TrackColumn c, float width)
{
    const auto span = trado::trackcols::span (static_cast<int> (c), width);
    return { span.start, span.end };
}

const char* StepGrid::trackColumnTitle (TrackColumn c)
{
    return trado::trackcols::kTitles[static_cast<size_t> (c)];
}

juce::Rectangle<float> StepGrid::trackValueBounds (int voice, TrackColumn c) const
{
    const auto row = rowBounds (voice).toFloat();
    const auto span = trackColumnSpan (c, (float) (getWidth() - kHeaderWidth));
    const float h = c == TrackColumn::level ? 18.0f : 22.0f;
    return { (float) kHeaderWidth + span.getStart(), row.getCentreY() - h * 0.5f, span.getLength(), juce::jmin (h, row.getHeight() - 4.0f) };
}

std::optional<StepGrid::TrackColumn> StepGrid::trackColumnAt (int x) const
{
    const float cx = (float) (x - kHeaderWidth), width = (float) (getWidth() - kHeaderWidth);

    for (int i = 0; i < kNumTrackColumns; ++i)
    {
        const auto c = static_cast<TrackColumn> (i);

        if (trackColumnSpan (c, width).expanded (2.0f).contains (cx))
            return c;
    }

    return std::nullopt;
}

juce::String StepGrid::trackValueText (int v, TrackColumn c) const
{
    const auto& pattern = processorRef.getPattern();

    switch (c)
    {
        case TrackColumn::level:      return juce::String (pattern.getLevel (v)) + " %";
        case TrackColumn::trackSteps: return pattern.getTrackLength (v) == trado::tracklen::kFollowPattern ? dash() : juce::String (pattern.getTrackLength (v));
        case TrackColumn::rate:
        {
            const int r = pattern.getTrackRate (v);
            return r == trado::rate::kFollowPattern ? dash() : juce::String (trado::rate::kLabels[static_cast<size_t> (r)]);
        }
        case TrackColumn::direction:  return directionName (pattern.getDirection (v));
        case TrackColumn::rotate:     return rotationText (pattern.getRotation (v), pattern.getEffectiveLength (v));
        case TrackColumn::choke:      return pattern.getChoke (v) == 0 ? dash() : juce::String (pattern.getChoke (v));
        case TrackColumn::noteLength:
        {
            const int n = pattern.getTrackNoteLength (v);
            return n == trado::notelen::kFollowGlobal ? juce::String ("Auto") : juce::String (n) + " %";
        }
        case TrackColumn::swing:
        {
            const int n = pattern.getTrackSwing (v);
            return n == trado::groove::kFollowGlobalSwing ? juce::String ("Auto") : juce::String (n) + " %";
        }
        case TrackColumn::offset:     return offsetText (pattern.getTrackOffset (v));
        case TrackColumn::channel:    return pattern.getTrackChannel (v) == trado::trkchan::kFollow ? dash() : juce::String (pattern.getTrackChannel (v));
        case TrackColumn::lock:
        case TrackColumn::hide:       break;
    }

    return {};
}

bool StepGrid::isTrackValueDefault (int v, TrackColumn c) const
{
    const auto& pattern = processorRef.getPattern();

    switch (c)
    {
        case TrackColumn::level:      return pattern.getLevel (v) == trado::level::kDefault;
        case TrackColumn::trackSteps: return pattern.getTrackLength (v) == trado::tracklen::kFollowPattern;
        case TrackColumn::rate:       return pattern.getTrackRate (v) == trado::rate::kFollowPattern;
        case TrackColumn::direction:  return pattern.getDirection (v) == trado::direction::kForward;
        case TrackColumn::rotate:     return pattern.getRotation (v) % pattern.getEffectiveLength (v) == 0;
        case TrackColumn::choke:      return pattern.getChoke (v) == pattern.getDefaultChoke (v); // CH and OH start in group 1
        case TrackColumn::noteLength: return pattern.getTrackNoteLength (v) == trado::notelen::kFollowGlobal;
        case TrackColumn::lock:       return ! pattern.getLocked (v);
        case TrackColumn::hide:       return ! pattern.getHidden (v);
        case TrackColumn::swing:      return pattern.getTrackSwing (v) == trado::groove::kFollowGlobalSwing;
        case TrackColumn::offset:     return pattern.getTrackOffset (v) == trado::nudge::kDefaultMs;
        case TrackColumn::channel:    return pattern.getTrackChannel (v) == trado::trkchan::kFollow;
    }

    return true;
}

void StepGrid::paintTrackRow (juce::Graphics& g, int v, juce::Colour colour) const
{
    // One value box per column, aligned with the row. A value that is not the default is raised and bright; a hidden track is dimmed
    // (it is here so it can be shown again).
    const auto& pattern = processorRef.getPattern();
    const bool hidden = pattern.getHidden (v);

    if (hidden)
        g.beginTransparencyLayer (0.38f);

    for (int i = 0; i < kNumTrackColumns; ++i)
    {
        const auto c = static_cast<TrackColumn> (i);
        const auto box = trackValueBounds (v, c);
        const bool changed = ! isTrackValueDefault (v, c);

        if (c == TrackColumn::level)
        {
            // A bar of 0..150 % in the track's colour, with a mark at 100 %.
            const float fraction = (float) pattern.getLevel (v) / (float) trado::level::kMax;
            g.setColour (colour.withAlpha (0.14f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (colour.withAlpha (changed ? 0.8f : 0.5f));
            g.fillRoundedRectangle (box.withWidth (juce::jmax (box.getHeight() * 0.5f, box.getWidth() * fraction)), 4.0f);
            g.setColour (theme::background.withAlpha (0.55f));
            g.fillRect (box.getX() + box.getWidth() * (float) trado::level::kDefault / (float) trado::level::kMax - 0.5f, box.getY() + 3.0f, 1.0f, box.getHeight() - 6.0f);
            g.setColour (juce::Colour (0xff111111).withAlpha (changed ? 1.0f : 0.7f));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (trackValueText (v, c), box.withTrimmedLeft (6.0f), juce::Justification::centredLeft, false);
            continue;
        }

        g.setColour (changed ? theme::panelRaised : theme::panel);
        g.fillRoundedRectangle (box, 5.0f);

        if (c == TrackColumn::lock)
        {
            icons.draw (g, IconId::lock, box.withSizeKeepingCentre (12.0f, 12.0f), changed ? theme::accent : juce::Colour (0xff55555e));
            continue;
        }

        if (c == TrackColumn::hide)
        {
            if (changed)
            {
                icons.draw (g, IconId::hide, box.withSizeKeepingCentre (16.0f, 16.0f), theme::textDim);
            }
            else
            {
                g.setColour (juce::Colour (0xff55555e));
                g.fillEllipse (box.withSizeKeepingCentre (3.0f, 3.0f));
            }

            continue;
        }

        g.setColour (changed ? theme::text : kDefaultValueText);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (trackValueText (v, c), box.reduced (4.0f, 0.0f), juce::Justification::centred, true);
    }

    if (hidden)
        g.endTransparencyLayer();

    if (v == selectedVoice)
    {
        // The selected track: an amber outline over its columns (the strip is raised, as on the step page).
        const auto row = rowBounds (v).toFloat();
        g.setColour (theme::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (juce::Rectangle<float> ((float) kHeaderWidth - 2.0f, row.getY() + 0.75f, (float) getWidth() - (float) kHeaderWidth + 2.0f, row.getHeight() - 1.5f),
                                6.0f, 1.5f);
    }
}

void StepGrid::mouseDownTrackValue (const juce::MouseEvent& e, int voice, TrackColumn c)
{
    // One gesture per kind of column: a vertical drag for the numbers, a list for the choices, a click that cycles the direction and a
    // click for the switches. Every change of a setting is one undoable edit; Lock and Hide are not undoable (as in the rest of the UI).
    auto& pattern = processorRef.getPattern();
    ++menuTicket;

    switch (c)
    {
        case TrackColumn::level:
        case TrackColumn::trackSteps:
        case TrackColumn::rotate:
        case TrackColumn::swing:
        case TrackColumn::offset:
            beginEdit();
            gesture.kind = Gesture::Kind::setting;
            gesture.dragged = false;
            gesture.voice = voice;
            gesture.column = c;
            gesture.start = gesture.last = e.getPosition();
            gesture.remainder = 0.0f;
            break;

        case TrackColumn::rate:
        case TrackColumn::choke:
        case TrackColumn::noteLength:
        case TrackColumn::channel:
            showTrackValueMenu (voice, c);
            break;

        case TrackColumn::direction:
            beginEdit();
            pattern.setDirection (voice, (pattern.getDirection (voice) + 1) % trado::direction::kCount);
            endEdit();
            break;

        case TrackColumn::lock:
            pattern.setLocked (voice, ! pattern.getLocked (voice));
            break;

        case TrackColumn::hide:
        {
            int visible = 0;

            for (int v = 0; v < pattern.getNumRows(); ++v)
                visible += pattern.getHidden (v) ? 0 : 1;

            if (! pattern.getHidden (voice) && visible <= 1)
            {
                if (onTransient) // the step page always keeps one track
                    onTransient ("The last visible track cannot be hidden");
            }
            else
                pattern.setHidden (voice, ! pattern.getHidden (voice));

            break;
        }
    }

    repaint();
}

void StepGrid::mouseDragTrackValue (const juce::MouseEvent& e)
{
    // Relative vertical drag, up = more. Level: 1 px = 1 %; Track steps: 4 px a step; Swing: 4 px a %; Offset: 2 px a ms (up = later);
    // Rotate: 6 px a step. Shift is about 6 times finer.
    auto& pattern = processorRef.getPattern();
    const int voice = gesture.voice;

    if (! gesture.dragged) // a press that has not moved 3 px is still a click: it opens the menu on release
    {
        if (e.getPosition().getDistanceFrom (gesture.start) < 3)
            return;

        gesture.dragged = true;
    }

    const bool fine = e.mods.isShiftDown();
    const float scale = gesture.column == TrackColumn::level ? (fine ? 0.15f : 1.0f)
                      : gesture.column == TrackColumn::trackSteps || gesture.column == TrackColumn::swing ? (fine ? 0.04f : 0.25f)
                      : gesture.column == TrackColumn::offset ? (fine ? 0.08f : 0.5f)
                                                              : (fine ? 0.03f : 1.0f / 6.0f);
    gesture.remainder += (float) (gesture.last.y - e.y) * scale;
    gesture.last = e.getPosition();

    const int whole = (int) gesture.remainder; // truncates toward zero
    gesture.remainder -= (float) whole;

    if (whole == 0)
        return;

    if (gesture.column == TrackColumn::rotate)
    {
        pattern.rotate (voice, whole); // wraps round the track's loop
    }
    else if (gesture.column == TrackColumn::swing)
    {
        // Starts from the swing the track really plays with: a track in Auto starts at the selected part's swing.
        const int current = pattern.getEffectiveSwing (voice);
        const int next = juce::jlimit (trado::groove::kMinSwing, trado::groove::kMaxSwing, current + whole);

        if (next != current + whole)
            gesture.remainder = 0.0f;

        pattern.setTrackSwing (voice, next);
    }
    else if (gesture.column == TrackColumn::offset)
    {
        const int current = pattern.getTrackOffset (voice);
        const int next = juce::jlimit (trado::nudge::kMinMs, trado::nudge::kMaxMs, current + whole);

        if (next != current + whole)
            gesture.remainder = 0.0f;

        pattern.setTrackOffset (voice, next);
    }
    else
    {
        // Track steps starts from the length the track really has, so dragging a track that follows the part starts at the part's Steps.
        const bool level = gesture.column == TrackColumn::level;
        const int current = level ? pattern.getLevel (voice) : pattern.getEffectiveLength (voice);
        const int lo = level ? trado::level::kMin : trado::tracklen::kMin, hi = level ? trado::level::kMax : trado::tracklen::kMax;
        const int next = juce::jlimit (lo, hi, current + whole);

        if (next != current + whole)
            gesture.remainder = 0.0f; // hit a limit: do not store up distance that would delay the way back

        if (level)
            pattern.setLevel (voice, next);
        else
            pattern.setTrackLength (voice, next);
    }

    repaint();
}

void StepGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! tracksPage || e.x < kHeaderWidth)
        return;

    ++menuTicket; // the click that came first was the start of this double-click: no menu

    const auto hit = rowAtY (e.y);
    const auto column = trackColumnAt (e.x);

    if (hit.voice >= 0 && column && hasTrackDefault (*column))
        setTrackValueToDefault (hit.voice, *column);
}

bool StepGrid::hasTrackDefault (TrackColumn c) noexcept
{
    return c == TrackColumn::level || c == TrackColumn::trackSteps || c == TrackColumn::rotate || c == TrackColumn::swing || c == TrackColumn::offset;
}

void StepGrid::showTrackResetMenu (int voice, TrackColumn c)
{
    juce::PopupMenu menu;
    menu.addItem (1, "Reset value (default)");
    juce::Component::SafePointer<StepGrid> safe (this);
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (trackValueBounds (voice, c).toNearestInt())),
                                         [safe, voice, c] (int result)
                                         {
                                             if (safe != nullptr && result == 1)
                                                 safe->setTrackValueToDefault (voice, c);
                                         });
}

void StepGrid::setTrackValueToDefault (int voice, TrackColumn c)
{
    auto& pattern = processorRef.getPattern();
    cancelGesture();
    beginEdit();

    if (c == TrackColumn::level)
        pattern.setLevel (voice, trado::level::kDefault);
    else if (c == TrackColumn::trackSteps)
        pattern.setTrackLength (voice, trado::tracklen::kFollowPattern);
    else if (c == TrackColumn::rotate)
        pattern.setRotation (voice, 0);
    else if (c == TrackColumn::swing)
        pattern.setTrackSwing (voice, trado::groove::kFollowGlobalSwing);
    else if (c == TrackColumn::offset)
        pattern.setTrackOffset (voice, trado::nudge::kDefaultMs);

    endEdit();
    repaint();
}

juce::PopupMenu StepGrid::buildTrackValueMenu (int voice, TrackColumn c) const
{
    const auto& pattern = processorRef.getPattern();
    juce::PopupMenu menu;

    // Level, Track steps, Swing: id 1 = the default (100 % / the part's / Auto), id 100 + n = n. Rotate: id 1 = 0, id 200 + d = d steps.
    auto addNumbers = [&menu] (std::initializer_list<int> values, int current, const juce::String& suffix)
    {
        bool listed = false;

        for (const int n : values)
        {
            menu.addItem (100 + n, juce::String (n) + suffix, true, current == n);
            listed = listed || current == n;
        }

        if (! listed && current >= 0) // a value loaded from a state that the list does not have (-1: none, the track follows)
            menu.addItem (100 + current, juce::String (current) + suffix, true, true);
    };

    if (c == TrackColumn::level)
    {
        const int own = pattern.getLevel (voice);
        menu.addItem (1, juce::String (trado::level::kDefault) + " % (default)", true, own == trado::level::kDefault);
        menu.addSeparator();
        addNumbers ({ 0, 25, 50, 75, 100, 125, 150 }, own, " %");
    }
    else if (c == TrackColumn::trackSteps)
    {
        const int own = pattern.getTrackLength (voice);
        menu.addItem (1, "Part (" + juce::String (pattern.getNumSteps()) + ")", true, own == trado::tracklen::kFollowPattern);
        menu.addSeparator();
        addNumbers ({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 24, 32, 48, 64 }, own == trado::tracklen::kFollowPattern ? -1 : own, {});
    }
    else if (c == TrackColumn::swing)
    {
        const int own = pattern.getTrackSwing (voice);
        menu.addItem (1, "Auto (" + juce::String (pattern.getSwing()) + " %, Groove)", true, own == trado::groove::kFollowGlobalSwing);
        menu.addSeparator();
        addNumbers ({ 50, 54, 58, 62, 66, 70, 75 }, own == trado::groove::kFollowGlobalSwing ? -1 : own, " %");
    }
    else if (c == TrackColumn::rotate)
    {
        const int n = pattern.getEffectiveLength (voice), r = pattern.getRotation (voice) % n;
        const int now = r <= n / 2 ? r : r - n; // the signed shift the cell shows
        menu.addItem (1, "0 (default)", true, now == 0);
        menu.addSeparator();

        for (const int d : { 1, 2, 3, 4, -1, -2, -3, -4 })
            menu.addItem (200 + d, (d > 0 ? "+" : "") + juce::String (d), true, now == d);

        if (now > 4 || now < -4)
            menu.addItem (200 + now, (now > 0 ? "+" : "") + juce::String (now), true, true);
    }
    else if (c == TrackColumn::offset) // id 1 = 0 ms, id 1000 + ms = ms (signed)
    {
        const int own = pattern.getTrackOffset (voice);
        menu.addItem (1, "0 ms (default)", true, own == 0);
        menu.addSeparator();
        bool listed = own == 0;

        for (const int ms : { -30, -20, -15, -10, -5, 5, 10, 15, 20, 30 })
        {
            if (ms == 5)
                menu.addSeparator(); // earlier above, later below

            menu.addItem (1000 + ms, offsetText (ms) + (ms < 0 ? " (earlier)" : " (later)"), true, own == ms);
            listed = listed || own == ms;
        }

        if (! listed) // a value set by dragging that the list does not have
            menu.addItem (1000 + own, offsetText (own), true, true);
    }
    else if (c == TrackColumn::rate) // id 1 = the part's rate, id r + 2 = rate r
    {
        const int own = pattern.getTrackRate (voice);
        menu.addItem (1, juce::String ("Part (") + trado::rate::kLabels[static_cast<size_t> (pattern.getPatternRate())] + ")", true, own == trado::rate::kFollowPattern);

        for (int r = 0; r < trado::rate::kCount; ++r)
        {
            if (r == 4)
                menu.addSeparator(); // the triplets

            menu.addItem (r + 2, trado::rate::kLabels[static_cast<size_t> (r)] + juce::String (r >= 4 ? " (triplet)" : ""), true, own == r);
        }
    }
    else if (c == TrackColumn::channel) // id 1 = the instance's channel, id ch + 1 = channel ch (1..16)
    {
        const int own = pattern.getTrackChannel (voice);
        menu.addItem (1, "Global (channel " + juce::String (pattern.getMidiChannel()) + ", Gear panel)", true, own == trado::trkchan::kFollow);
        menu.addSeparator();

        for (int ch = 1; ch <= 16; ++ch)
            menu.addItem (ch + 1, "Channel " + juce::String (ch), true, own == ch);
    }
    else if (c == TrackColumn::choke) // id 1 = none, id g + 1 = group g
    {
        const int group = pattern.getChoke (voice);
        menu.addItem (1, "None", true, group == 0);

        for (int g = 1; g <= trado::kMaxChokeGroup; ++g)
            menu.addItem (g + 1, "Group " + juce::String (g), true, group == g);
    }
    else if (c == TrackColumn::noteLength) // id 1 = Auto, id 100 + n = n %
    {
        const int own = pattern.getTrackNoteLength (voice);
        menu.addItem (1, "Auto (" + juce::String (pattern.getNoteLength()) + " %, Groove)", true, own == trado::notelen::kFollowGlobal);
        bool listed = own == trado::notelen::kFollowGlobal;

        for (int n : { 10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90, 100 })
        {
            menu.addItem (100 + n, juce::String (n) + " %", true, own == n);
            listed = listed || own == n;
        }

        if (! listed) // a value loaded from a state that the list does not have
            menu.addItem (100 + own, juce::String (own) + " %", true, true);
    }

    return menu;
}

void StepGrid::applyTrackMenuChoice (int voice, TrackColumn c, int id)
{
    auto& pattern = processorRef.getPattern();

    if (id <= 0)
        return;

    beginEdit();

    if (c == TrackColumn::level)
        pattern.setLevel (voice, id == 1 ? trado::level::kDefault : id - 100);
    else if (c == TrackColumn::trackSteps)
        pattern.setTrackLength (voice, id == 1 ? trado::tracklen::kFollowPattern : id - 100);
    else if (c == TrackColumn::swing)
        pattern.setTrackSwing (voice, id == 1 ? trado::groove::kFollowGlobalSwing : id - 100);
    else if (c == TrackColumn::rotate)
    {
        pattern.setRotation (voice, 0);

        if (id != 1)
            pattern.rotate (voice, id - 200);
    }
    else if (c == TrackColumn::rate)
        pattern.setTrackRate (voice, id == 1 ? trado::rate::kFollowPattern : id - 2);
    else if (c == TrackColumn::choke)
        pattern.setChoke (voice, id - 1);
    else if (c == TrackColumn::noteLength)
        pattern.setTrackNoteLength (voice, id == 1 ? trado::notelen::kFollowGlobal : id - 100);
    else if (c == TrackColumn::offset)
        pattern.setTrackOffset (voice, id == 1 ? trado::nudge::kDefaultMs : id - 1000);
    else if (c == TrackColumn::channel)
        pattern.setTrackChannel (voice, id == 1 ? trado::trkchan::kFollow : id - 1);

    endEdit();
    repaint();
}

void StepGrid::showTrackValueMenu (int voice, TrackColumn c)
{
    juce::Component::SafePointer<StepGrid> safe (this);
    trado::ui::menus::show (buildTrackValueMenu (voice, c), *this, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (trackValueBounds (voice, c).toNearestInt())),
                                                                   [safe, voice, c] (int result)
                                                                   {
                                                                       if (safe != nullptr)
                                                                           safe->applyTrackMenuChoice (voice, c, result);
                                                                   });
}

juce::String StepGrid::chokeHint (int voice) const
{
    const auto& pattern = processorRef.getPattern();
    const int group = pattern.getChoke (voice);

    if (group == 0)
        return "cuts nobody";

    juce::String others;

    for (int v = 0; v < pattern.getNumRows(); ++v)
        if (v != voice && pattern.getChoke (v) == group)
            others += (others.isEmpty() ? "" : ", ") + juce::String::fromUTF8 (pattern.getRowLabel (v).c_str());

    return others.isEmpty() ? "alone in its group" : "cuts " + others;
}

juce::String StepGrid::trackHelp (juce::Point<int> p, bool dragging) const
{
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";
    const juce::String drag = dot + "click: choose" + dot + "drag up / down" + dot + "Shift: fine" + dot + "double-click: ";

    if (dragging && gesture.kind == Gesture::Kind::setting)
        return juce::String (trackColumnTitle (gesture.column)).replace ("Steps", "Track steps") + " " + trackValueText (gesture.voice, gesture.column) + dot
               + "Shift: fine";

    if (dragging)
        return {};

    if (iconAt (p) >= 0)
        return "Test note: plays this track's note (in Studio Pro, only with the transport running)";

    if (lockAt (p) >= 0)
        return "Drummer lock of this part: the Drummer keeps the track as it is" + dot + "click to lock or unlock";

    const auto hit = rowAtY (p.y);

    if (hit.voice < 0)
        return {};

    if (p.x < kHeaderWidth)
        return "Click: select the track" + dot + "M / S: mute, solo";

    const auto column = trackColumnAt (p.x);

    if (! column)
        return {};

    const auto& pattern = processorRef.getPattern();
    const int v = hit.voice;
    const auto value = trackValueText (v, *column);

    switch (*column)
    {
        case TrackColumn::level:
            return "Level " + value + ": scales the velocity of its notes" + drag + "100 %";
        case TrackColumn::trackSteps:
            return (pattern.getTrackLength (v) == trado::tracklen::kFollowPattern ? "Track steps: follows the part's " + juce::String (pattern.getNumSteps())
                                                                                  : "Track steps: loops over " + value)
                   + drag + "the part's";
        case TrackColumn::rate:
            return (pattern.getTrackRate (v) == trado::rate::kFollowPattern
                        ? juce::String ("Rate: the part's (") + trado::rate::kLabels[static_cast<size_t> (pattern.getPatternRate())] + ")"
                        : "Rate " + value + ": its own speed")
                   + dot + "click: choose";
        case TrackColumn::direction:
            return "Direction: " + value + dot + "click: the next one (forward, backward, ping-pong, random)";
        case TrackColumn::rotate:
            return "Rotate " + value + ": its steps shifted round its loop" + drag + "0";
        case TrackColumn::choke:
            return (pattern.getChoke (v) == 0 ? juce::String ("Choke: none, it neither cuts nor is cut")
                                              : "Choke group " + value + ": " + chokeHint (v))
                   + dot + "click: choose the group";
        case TrackColumn::noteLength:
            return (pattern.getTrackNoteLength (v) == trado::notelen::kFollowGlobal ? "Note length: Auto, the Groove panel's " + juce::String (pattern.getNoteLength()) + " %"
                                                                                    : "Note length: " + value + " of a part")
                   + dot + "click: choose";
        case TrackColumn::lock:
            return (pattern.getLocked (v) ? "Locked: Generate and the Drummer skip it, hand edits still work" : "Lock: Generate and the Drummer would skip it")
                   + dot + "click: lock / unlock";
        case TrackColumn::hide:
            return (pattern.getHidden (v) ? "Hidden: not on the step page, still sounding" : "Hide: off the step page, still sounding")
                   + dot + "click: hide / show (one track always stays)";
        case TrackColumn::swing:
            return (pattern.getTrackSwing (v) == trado::groove::kFollowGlobalSwing ? "Swing: Auto, the Groove panel's " + juce::String (pattern.getSwing()) + " %"
                                                                                   : "Swing " + value + ": its own, the Groove panel's does not apply")
                   + drag + "Auto";
        case TrackColumn::channel:
            return (pattern.getTrackChannel (v) == trado::trkchan::kFollow ? "MIDI channel: the instance's (" + juce::String (pattern.getMidiChannel()) + ")"
                                                                          : "MIDI channel " + value + ": its own")
                   + dot + "click: choose";
        case TrackColumn::offset:
            return (pattern.getTrackOffset (v) == 0 ? juce::String ("Offset 0 (on the grid)") : "Offset " + value + (pattern.getTrackOffset (v) < 0 ? " (earlier)" : " (later)"))
                   + ": shifts every note of this track, in ms; adds to the step's own offset" + drag + "0";
    }

    return {};
}

juce::String StepGrid::trackTooltip (TrackColumn c) const
{
    switch (c)
    {
        case TrackColumn::level:
            return "Level of this track: scales the velocity of all its notes (and of its test note), 0 to 150 %. Drag up or down, Shift for fine steps. "
                   "Click to choose a value. Double-click: 100 %";
        case TrackColumn::trackSteps:
            return "Track steps: the steps this track loops over, 1 to 64 (polymeter). A dash = it follows the part's Steps. Steps beyond it are faded on "
                   "the step page and do not play. Click to choose, or drag up or down; double-click: follow the part again";
        case TrackColumn::rate:
            return "Rate of this track. A dash = it follows the part's rate. Click to choose";
        case TrackColumn::direction:
            return "Playback direction of this track. Click to cycle: forward, backward, ping-pong, random";
        case TrackColumn::rotate:
            return "Rotation: this track's steps shifted round its loop, + to the right and - to the left. Click to choose, or drag up or down; double-click: 0";
        case TrackColumn::choke:
            return "Choke group: when a track of a group plays a note, the other tracks of the same group are cut at that moment (closed hat over open hat). "
                   "A dash = this track neither cuts nor is cut. Default: CH and OH in group 1. Click to choose";
        case TrackColumn::noteLength:
            return "Note length of this track, as a share of its part (a step, or the n-th of a Note Repeat step). Auto follows the value of each song part "
                   "(Groove panel). 100 % ends the note where the next one starts. Click to choose";
        case TrackColumn::lock:
            return "Lock this track: the Generate sliders, the dice and the Drummer skip it. Hand edits (painting, paste, clear...) still work. "
                   "It is the same lock as Lock track in the Generate panel";
        case TrackColumn::hide:
            return "Hide this track from the step page. A hidden track keeps sounding; it stays here, dimmed, to be shown again. One track always stays visible";
        case TrackColumn::swing:
            return "Swing of this track: delays its every second step, at its own rate. 50 % is straight, 66 % the triplet feel, 75 % the maximum. "
                   "Auto follows the Swing of each song part (Groove panel). Click to choose, or drag up or down (from the swing it plays now), Shift for fine steps. Double-click: Auto";
        case TrackColumn::channel:
            return "MIDI channel of this track, 1 to 16. A dash = it follows the output channel of the instance (Gear panel). Give each drum its own channel "
                   "to play one drum per channel of a multitimbral instrument (Omnisphere parts, one MPC 3 DrumSynth per track, SampleTank, Kontakt). "
                   "The same in every part. Click to choose";
        case TrackColumn::offset:
            return "Offset: shifts every note of this track, in ms; adds to the step's own offset (the Offset sub-row). -63 to +63 ms: minus plays ahead of the grid, "
                   "plus laid back. The same in every part. Click to choose, or drag up or down, Shift for fine steps. Double-click: 0";
    }

    return {};
}

void StepGrid::setTracksPage (bool on)
{
    if (on == tracksPage)
        return;

    tracksPage = on;
    anchor = {};
    cancelGesture();
    numVisible = -1; // the set of rows changes (every track has one on the Tracks page): lay them out again
    updateVisibleRows();
    revealTrack (selectedVoice);
    repaint();
}
