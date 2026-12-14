#include "DrummerWidgets.h"
#include "DrummerPanelDetail.h"

#include <algorithm>
#include <cmath>

namespace trado::drummerui
{

namespace live = drummer::live;

namespace
{
/** The grid row whose colour a piece takes (DrumMap.h). */
constexpr int kPieceRow[style::kNumPieces] = { 0, 1, 3, 2, 4, 13, 12, 8, 5 };
constexpr const char* kPieceLabels[style::kNumPieces] = { "Kick", "Snare", "Clap", "Rim", "Hat", "Ride", "Crash", "Toms", "Perc" };
constexpr IconId kPieceIcons[style::kNumPieces] = { IconId::kick, IconId::snare, IconId::clap, IconId::rimshot,
                                                    IconId::hatClosed, IconId::ride, IconId::crash, IconId::tomLow, IconId::rimshot };
} // namespace

// --- ViewSwitch -------------------------------------------------------------------------------------------------------------------

void ViewSwitch::setDrummer (bool on)
{
    if (on != drummer)
    {
        drummer = on;
        repaint();
    }
}

void ViewSwitch::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds();
    g.setColour (theme::panel);
    g.fillRoundedRectangle (r.toFloat(), 4.0f);

    const auto left = r.withWidth (r.getWidth() / 2), right = r.withTrimmedLeft (r.getWidth() / 2);
    g.setColour (theme::accent);
    g.fillRoundedRectangle ((drummer ? right : left).reduced (1).toFloat(), 3.5f);

    drawText (g, left, "Sequencer", drummer ? theme::textDim : juce::Colours::black, 14.0f, juce::Justification::centred, ! drummer);
    drawText (g, right, "Drummer", drummer ? juce::Colours::black : theme::textDim, 14.0f, juce::Justification::centred, drummer);
}

void ViewSwitch::mouseDown (const juce::MouseEvent& e)
{
    const bool wantDrummer = e.x >= getWidth() / 2;

    if (wantDrummer != drummer)
    {
        setDrummer (wantDrummer);

        if (onChange)
            onChange (drummer);
    }
}

// --- XYPad ------------------------------------------------------------------------------------------------------------------------

void XYPad::setZone (std::vector<bool> zone, int cols, int rows, juce::Colour colour)
{
    zoneCells = std::move (zone);
    zoneCols = cols;
    zoneRows = rows;
    zoneColour = colour;
    repaint();
}

void XYPad::setManual (const juce::String& hint)
{
    if (hint != manualHint)
    {
        manualHint = hint;
        repaint();
    }
}

juce::String XYPad::getHelp (juce::Point<int>, bool isDragging)
{
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";

    if (isManual() && ! isDragging)
        return "Sequencer part (no Drummer recipe)" + dot + manualHint;

    if (isDragging)
        return "Simple " + juce::String (getPos().x, 2) + " " + juce::String::charToString (0x2192) + " Complex" + dot
               + "Soft " + juce::String (getPos().y, 2) + " " + juce::String::charToString (0x2192) + " Hard" + dot + "the part is rewritten as you drag";

    return isEnabled() ? "Pad: left simpler, right more complex; down softer, up harder" + dot + "the notches mark where the figure changes"
                       : juce::String();
}

bool XYPad::paintOff (juce::Graphics& g, juce::Rectangle<float> r)
{
    if (! isManual())
        return false;
    {
        // A Sequencer part (no recipe): the pad off, a dashed outline and what a drag would do.
        g.setColour (juce::Colour (0xff18181d));
        g.fillRoundedRectangle (r, 5.0f);
        juce::Path outline, dashed;
        outline.addRoundedRectangle (r.reduced (0.5f), 5.0f);
        const float dashes[] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (juce::Colour (0xff4a4a56));
        g.fillPath (dashed);

        auto text = r.reduced (8.0f, 6.0f);
        g.setColour (theme::text.withMultipliedAlpha (isEnabled() ? 0.85f : 0.5f));
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText ("Sequencer part", text.removeFromTop (text.getHeight() * 0.42f), juce::Justification::centredBottom, true);
        text.removeFromTop (2.0f);
        g.setColour (theme::textDim.withMultipliedAlpha (isEnabled() ? 1.0f : 0.6f));
        g.setFont (juce::FontOptions (10.0f));
        g.drawFittedText (manualHint, text.toNearestInt(), juce::Justification::centredTop, 2, 1.0f);
        return true;
    }
}

void XYPad::paintUnder (juce::Graphics& g, juce::Rectangle<float> r, float alpha)
{
    // Where the piece under the mouse sounds: the cells of the zone, striped in its colour.
    if (zoneCols > 0 && zoneRows > 0 && zoneCells.size() == static_cast<std::size_t> (zoneCols * zoneRows))
    {
        const float cw = r.getWidth() / (float) zoneCols, ch = r.getHeight() / (float) zoneRows;
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());

        for (int row = 0; row < zoneRows; ++row)
            for (int col = 0; col < zoneCols; ++col)
                if (zoneCells[static_cast<std::size_t> (row * zoneCols + col)])
                {
                    const juce::Rectangle<float> cell (r.getX() + cw * (float) col, r.getBottom() - ch * (float) (row + 1), cw + 0.5f, ch + 0.5f);
                    g.setColour (zoneColour.withAlpha (0.22f * alpha));
                    g.fillRect (cell);
                }

        g.setColour (zoneColour.withAlpha (0.35f * alpha));

        for (float d = -r.getHeight(); d < r.getWidth(); d += 8.0f) // stripes over the zone only
            for (int row = 0; row < zoneRows; ++row)
                for (int col = 0; col < zoneCols; ++col)
                    if (zoneCells[static_cast<std::size_t> (row * zoneCols + col)])
                    {
                        const juce::Rectangle<float> cell (r.getX() + cw * (float) col, r.getBottom() - ch * (float) (row + 1), cw + 0.5f, ch + 0.5f);
                        juce::Graphics::ScopedSaveState inner (g);
                        g.reduceClipRegion (cell.toNearestInt());
                        g.drawLine (r.getX() + d, r.getBottom(), r.getX() + d + r.getHeight(), r.getY(), 1.5f);
                    }
    }
}

// --- PieceStrip -------------------------------------------------------------------------------------------------------------------

const char* PieceStrip::pieceLabel (int piece) noexcept { return kPieceLabels[static_cast<std::size_t> (juce::jlimit (0, style::kNumPieces - 1, piece))]; }
IconId PieceStrip::pieceIcon (int piece) noexcept { return kPieceIcons[static_cast<std::size_t> (juce::jlimit (0, style::kNumPieces - 1, piece))]; }

juce::Colour PieceStrip::pieceColour (int piece) noexcept
{
    return juce::Colour (kVoices[static_cast<std::size_t> (kPieceRow[static_cast<std::size_t> (juce::jlimit (0, style::kNumPieces - 1, piece))])].colour);
}

void PieceStrip::setPieces (const std::array<PieceView, style::kNumPieces>& views, const juce::String& styleName)
{
    bool changed = styleName != style;

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto& a = pieces[static_cast<std::size_t> (i)];
        const auto& b = views[static_cast<std::size_t> (i)];
        changed = changed || a.available != b.available || a.on != b.on || a.sounds != b.sounds;
    }

    if (changed)
    {
        pieces = views;
        style = styleName;
        repaint();
    }
}

juce::Rectangle<int> PieceStrip::buttonBounds (int piece) const
{
    const int cell = getWidth() / style::kNumPieces;
    return juce::Rectangle<int> (piece * cell, 0, cell, kButtonHeight).reduced (2, 0);
}

int PieceStrip::pieceAt (juce::Point<int> p) const
{
    for (int i = 0; i < style::kNumPieces; ++i)
        if (buttonBounds (i).withHeight (kButtonHeight + kNameHeight + 2).contains (p))
            return i;

    return -1;
}

void PieceStrip::paint (juce::Graphics& g)
{
    const bool hasStyle = style.isNotEmpty();

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto& p = pieces[static_cast<std::size_t> (i)];
        const auto c = pieceColour (i);
        const auto b = buttonBounds (i).toFloat();
        const float a = ! hasStyle || ! p.available ? 0.32f : 1.0f; // a piece the style lacks: dimmed (on or off, it stays silent)
        const bool on = hasStyle && p.on;
        const bool sounds = on && p.sounds && p.available;

        if (sounds) // plays here: filled
        {
            g.setColour (c.withMultipliedAlpha (a));
            g.fillRoundedRectangle (b, 6.0f);
        }
        else if (on) // on, but nothing to play at the pad's point: outlined and striped
        {
            g.setColour (theme::panel);
            g.fillRoundedRectangle (b, 6.0f);
            {
                juce::Graphics::ScopedSaveState save (g);
                g.reduceClipRegion (b.toNearestInt());
                g.setColour (c.withAlpha (0.32f * a));

                for (float d = -b.getHeight(); d < b.getWidth(); d += 8.0f)
                    g.drawLine (b.getX() + d, b.getBottom(), b.getX() + d + b.getHeight(), b.getY(), 4.0f);
            }
            g.setColour (c.withMultipliedAlpha (a));
            g.drawRoundedRectangle (b.reduced (1.0f), 6.0f, 2.0f);
        }
        else // off
        {
            g.setColour (theme::panelRaised.withMultipliedAlpha (a));
            g.fillRoundedRectangle (b, 6.0f);
        }

        if (i == hovered && hasStyle)
        {
            g.setColour (theme::text.withAlpha (0.5f));
            g.drawRoundedRectangle (b.expanded (1.5f), 7.0f, 1.0f);
        }

        icons.draw (g, pieceIcon (i), b.reduced (8.0f), (sounds ? juce::Colour (0xff17171b) : c.withAlpha (0.9f)).withMultipliedAlpha (a));
        drawText (g, buttonBounds (i).withY (kButtonHeight + 2).withHeight (kNameHeight).expanded (2, 0), pieceLabel (i),
                  theme::textDim.withMultipliedAlpha (a < 1.0f ? 0.5f : 1.0f), 10.5f, juce::Justification::centred);
    }
}

void PieceStrip::mouseDown (const juce::MouseEvent& e)
{
    const int i = pieceAt (e.getPosition());

    if (i < 0 || style.isEmpty())
        return;

    if (onToggle)
        onToggle (i, ! pieces[static_cast<std::size_t> (i)].on);
}

void PieceStrip::mouseMove (const juce::MouseEvent& e)
{
    const int i = pieceAt (e.getPosition());

    if (i != hovered)
    {
        hovered = i;
        repaint();

        if (onHover)
            onHover (i);
    }
}

void PieceStrip::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();

        if (onHover)
            onHover (-1);
    }
}

juce::String PieceStrip::describe (int i) const
{
    const auto& p = pieces[static_cast<std::size_t> (i)];
    const juce::String name (pieceLabel (i));
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";

    if (style.isEmpty())
        return "Choose a style first";
    if (! p.available)
        return style + " has no " + name.toLowerCase() + ": switched on, it stays silent";
    if (! p.on)
        return name + ": off" + dot + "click to switch it on (the Drummer writes its rows)";
    if (! p.sounds)
    {
        const auto hint = silentHint ? silentHint (i) : juce::String();
        return name + ": on, but silent here" + (hint.isNotEmpty() ? ". " + hint : juce::String()) + dot + "click to switch it off";
    }

    return name + ": plays here" + dot + "click to switch it off (the Drummer leaves its rows empty)";
}

juce::String PieceStrip::getTooltip()
{
    const int i = pieceAt (getMouseXYRelative());
    return i >= 0 ? describe (i) + ". The pad shades where it sounds" : juce::String();
}

juce::String PieceStrip::getHelp (juce::Point<int> pos, bool)
{
    const int i = pieceAt (pos);
    return i >= 0 ? describe (i) : juce::String();
}

// --- FillsButtons -----------------------------------------------------------------------------------------------------------------

double FillsButtons::valueOf (int button) noexcept
{
    switch (button)
    {
        case 1: return drummer::kFillsBeatMax;
        case 2: return drummer::kFillsHalfMax;
        case 3: return 1.0;
        default: return 0.0;
    }
}

void FillsButtons::setValue (double wheel)
{
    if (! juce::exactlyEqual (wheel, value))
    {
        value = wheel;
        repaint();
    }
}

void FillsButtons::setPart (int part, int numSteps)
{
    if (part != partNumber || numSteps != steps)
    {
        partNumber = part;
        steps = numSteps;
        repaint();
    }
}

juce::Rectangle<int> FillsButtons::buttonBounds (int button) const
{
    const int w = (getWidth() - 2) / 2;
    return { (button % 2) * (w + 2), 16 + (button / 2) * 26, w, 24 };
}

void FillsButtons::paint (juce::Graphics& g)
{
    const bool dim = steps <= kDefaultSteps || ! isEnabled();
    const float alpha = dim ? 0.38f : 1.0f;
    drawText (g, getLocalBounds().removeFromTop (12), "FILLS  " + juce::String::charToString (0x00b7) + "  PART " + juce::String (partNumber),
              theme::textDim, 10.0f);

    const int active = [this]
    {
        switch (drummer::fillStepsForWheel (value))
        {
            case 0: return 0;
            case 4: return 1;
            case 8: return 2;
            default: return 3;
        }
    }();

    const char* names[] = { "None", "Beat", "Half", "Bar" };

    for (int i = 0; i < 4; ++i)
    {
        const auto b = buttonBounds (i).toFloat();
        g.setColour ((i == active ? theme::accent : theme::panelRaised).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (b, 5.0f);
        drawText (g, b.toNearestInt(), names[i], (i == active ? juce::Colours::black : theme::text).withMultipliedAlpha (alpha), 11.5f,
                  juce::Justification::centred, i == active);
    }
}

void FillsButtons::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < 4; ++i)
        if (buttonBounds (i).contains (e.getPosition()))
        {
            if (onChoose && isEnabled())
                onChoose (valueOf (i));

            return;
        }
}

juce::String FillsButtons::getHelp (juce::Point<int>, bool)
{
    if (steps <= kDefaultSteps)
        return "Fills need 32 or 64 steps: this part has " + juce::String (steps);

    return "Fill at the end of the phrase: none, a beat, half a bar or a whole bar";
}

juce::String FillsButtons::getTooltip()
{
    return getHelp ({}, false) + ". Each part keeps its own";
}

// --- MannerStrip -------------------------------------------------------------------------------------------------------------------

void MannerStrip::setColumns (const std::array<Column, style::kNumPieces>& columns, bool styleChosen)
{
    cols = columns;
    hasStyle = styleChosen;
    repaint();
}

bool MannerStrip::isMute (int piece) const noexcept
{
    return cols[static_cast<std::size_t> (juce::jlimit (0, style::kNumPieces - 1, piece))].notches.empty();
}

juce::Rectangle<int> MannerStrip::columnBounds (int piece) const
{
    const int w = getWidth() / style::kNumPieces;
    return { piece * w, 0, w, getHeight() };
}

juce::Rectangle<int> MannerStrip::sliderBounds (int piece) const
{
    return columnBounds (piece).withTrimmedRight (10).withY (20).withHeight (16);
}

juce::Rectangle<int> MannerStrip::diceBounds (int piece) const
{
    const auto c = columnBounds (piece).withTrimmedRight (10);
    return { c.getCentreX() - 13, 42, 26, 20 };
}

int MannerStrip::columnAt (juce::Point<int> p) const
{
    for (int i = 0; i < style::kNumPieces; ++i)
        if (columnBounds (i).contains (p))
            return i;

    return -1;
}

void MannerStrip::paint (juce::Graphics& g)
{
    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto& c = cols[static_cast<std::size_t> (i)];
        const auto colour = PieceStrip::pieceColour (i);
        const bool usable = hasStyle && c.available;
        const float a = usable ? 1.0f : 0.35f;
        const float sa = usable && ! c.notches.empty() ? 1.0f : 0.38f; // one figure only: the way does nothing here

        drawText (g, columnBounds (i).withHeight (14), PieceStrip::pieceLabel (i), colour.withMultipliedAlpha (a), 11.0f,
                  juce::Justification::centredLeft, true);

        const auto r = sliderBounds (i).toFloat();
        const float cy = r.getCentreY(), x0 = r.getX() + 4.0f, x1 = r.getRight() - 4.0f;
        const float t = (float) (std::clamp (c.manner, -drummer::kMannerRange, drummer::kMannerRange) / (2.0 * drummer::kMannerRange) + 0.5);
        const float cx = (x0 + x1) * 0.5f, px = x0 + t * (x1 - x0);
        g.setColour (theme::panelRaised.withMultipliedAlpha (sa));
        g.fillRoundedRectangle (x0, cy - 2.0f, x1 - x0, 4.0f, 2.0f);
        g.setColour (colour.withMultipliedAlpha (sa));
        g.fillRoundedRectangle (std::min (cx, px), cy - 2.0f, std::abs (px - cx), 4.0f, 2.0f);
        g.setColour (theme::textDim.withMultipliedAlpha (sa));
        g.fillRect (cx - 0.5f, cy - 5.0f, 1.0f, 3.0f); // the centre

        for (const double n : c.notches) // where the figure changes
        {
            g.setColour (juce::Colour (0xffc9c9d1).withMultipliedAlpha (sa));
            g.fillRect (x0 + (x1 - x0) * (float) n - 0.75f, cy - 6.0f, 1.5f, 12.0f);
        }

        g.setColour ((std::abs (c.manner) < 0.001 ? theme::textDim : theme::text).withMultipliedAlpha (sa));
        g.fillEllipse (px - 5.0f, cy - 5.0f, 10.0f, 10.0f);

        const auto d = diceBounds (i).toFloat();
        g.setColour (theme::panelRaised.withMultipliedAlpha (a));
        g.fillRoundedRectangle (d, 4.0f);
        icons.draw (g, IconId::dice, d.withSizeKeepingCentre (14.0f, 14.0f), theme::text.withMultipliedAlpha (a));
    }
}

void MannerStrip::mouseDown (const juce::MouseEvent& e)
{
    dragging = -1;
    const int i = columnAt (e.getPosition());

    if (i < 0 || ! hasStyle || ! cols[static_cast<std::size_t> (i)].available)
        return;

    if (diceBounds (i).contains (e.getPosition()))
    {
        if (onReroll)
            onReroll (i);

        return;
    }

    if (sliderBounds (i).expanded (0, 4).contains (e.getPosition()))
    {
        dragging = i;
        dragStartX = e.position.x;
        dragStartManner = cols[static_cast<std::size_t> (i)].manner;

        if (onBegin)
            onBegin (i);
    }
}

void MannerStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;

    // Relative: the whole track width is the whole range (a click without moving changes nothing).
    const float width = std::max (20.0f, (float) sliderBounds (dragging).getWidth() - 8.0f);
    double m = dragStartManner + (double) (e.position.x - dragStartX) / (double) width * (2.0 * drummer::kMannerRange);
    m = std::clamp (std::round (m * 100.0) / 100.0, -drummer::kMannerRange, drummer::kMannerRange);
    auto& c = cols[static_cast<std::size_t> (dragging)];

    if (! juce::exactlyEqual (m, c.manner))
    {
        c.manner = m;
        repaint();

        if (onMove)
            onMove (dragging, m);
    }
}

void MannerStrip::mouseUp (const juce::MouseEvent&)
{
    if (dragging < 0)
        return;

    const int piece = dragging;
    dragging = -1;

    if (onEnd)
        onEnd (piece);
}

void MannerStrip::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = columnAt (e.getPosition());

    if (i < 0 || dragging != i)
        return;

    // The second press of the double-click already opened a gesture (mouseDown); the reset belongs to it.
    auto& c = cols[static_cast<std::size_t> (i)];

    if (! juce::exactlyEqual (c.manner, 0.0))
    {
        c.manner = 0.0;
        repaint();

        if (onMove)
            onMove (i, 0.0);
    }
}

juce::String MannerStrip::getHelp (juce::Point<int> pos, bool isDragging)
{
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";
    const int i = isDragging ? dragging : columnAt (pos);

    if (i < 0 || ! hasStyle)
        return {};

    const auto& c = cols[static_cast<std::size_t> (i)];
    const juce::String name (PieceStrip::pieceLabel (i));

    if (! c.available)
        return "This style has no " + name.toLowerCase();

    if (! isDragging && diceBounds (i).contains (pos))
        return "Reroll only the " + name.toLowerCase() + ": other choices for it, the other tracks stay as they are";

    const auto value = name + " way " + (c.manner > 0.0 ? "+" : "") + juce::String (c.manner, 2);

    if (c.notches.empty())
        return name + " way does nothing here: one " + name + " figure at this pad position";

    return value + dot + "left simpler, right richer" + dot + "double-click: centre";
}

juce::String MannerStrip::getTooltip()
{
    const int i = columnAt (getMouseXYRelative());

    if (i < 0)
        return {};

    return "Way of " + juce::String (PieceStrip::pieceLabel (i)).toLowerCase()
           + ": left plays its simpler material, right its richer one (centre = follow the pad). It changes only this piece. "
             "The notches mark where its figure changes. Drag sideways; double-click: centre. The die below rerolls only this piece";
}

} // namespace trado::drummerui
