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

        auto text = r.reduced (12.0f, 8.0f);
        const bool tall = r.getHeight() > 120.0f;
        g.setColour (theme::text.withMultipliedAlpha (isEnabled() ? 0.85f : 0.5f));
        g.setFont (juce::FontOptions (tall ? 13.5f : 11.5f, juce::Font::bold));
        g.drawText ("Sequencer part", text.removeFromTop (text.getHeight() * 0.44f), juce::Justification::centredBottom, true);
        text.removeFromTop (4.0f);
        g.setColour (theme::textDim.withMultipliedAlpha (isEnabled() ? 1.0f : 0.6f));
        g.setFont (juce::FontOptions (tall ? 11.5f : 10.0f));
        g.drawFittedText (manualHint, text.toNearestInt(), juce::Justification::centredTop, 2, 1.0f);
        return true;
    }
}

void XYPad::paintUnder (juce::Graphics& g, juce::Rectangle<float> r, float alpha)
{
    // Subtle warm radial glow behind the active pad position when spacious.
    if (r.getHeight() > 110.0f)
    {
        const float px = r.getX() + (float) getPos().x * r.getWidth();
        const float py = r.getY() + (float) (1.0 - getPos().y) * r.getHeight();
        const float radius = juce::jmax (r.getWidth(), r.getHeight()) * 0.55f;
        juce::ColourGradient glow (theme::accent.withAlpha (0.14f * alpha), px, py,
                                   theme::accent.withAlpha (0.0f), px + radius, py + radius, true);
        g.setGradientFill (glow);
        g.fillRoundedRectangle (r, 5.0f);

        const auto coordText = "X " + juce::String (getPos().x, 2) + "  " + juce::String::charToString (0x00b7) + "  Y " + juce::String (getPos().y, 2);
        g.setColour (theme::accent.withAlpha (0.85f * alpha));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (coordText, r.toNearestInt().reduced (8, 5).removeFromTop (14), juce::Justification::centredRight, false);
    }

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
    if (getHeight() <= 44)
    {
        // Horizontal 4-way segmented strip (Drummer Option B): "FILLS" caption on the left, 4 segments on the right.
        constexpr int labelW = 46;
        const auto strip = getLocalBounds().withTrimmedLeft (labelW).reduced (2, 2);
        const int x0 = strip.getX() + (strip.getWidth() * button) / 4;
        const int x1 = strip.getX() + (strip.getWidth() * (button + 1)) / 4;
        return { x0, strip.getY(), std::max (20, x1 - x0), strip.getHeight() };
    }

    const int top = 16;
    const int gap = 4;
    const int w = (getWidth() - gap) / 2;
    const int h = std::max (24, (getHeight() - top - gap) / 2);
    return { (button % 2) * (w + gap), top + (button / 2) * (h + gap), w, h };
}

void FillsButtons::paint (juce::Graphics& g)
{
    const bool dim = steps <= kDefaultSteps || ! isEnabled();
    const float alpha = dim ? 0.42f : 1.0f;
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

    if (getHeight() <= 44)
    {
        constexpr int labelW = 46;
        drawText (g, getLocalBounds().removeFromLeft (labelW), "FILLS", theme::textDim, 10.0f, juce::Justification::centredLeft, true);
        const auto outer = getLocalBounds().withTrimmedLeft (labelW).toFloat();
        g.setColour (theme::background.brighter (0.03f));
        g.fillRoundedRectangle (outer, 6.0f);
        g.setColour (theme::panelRaised);
        g.drawRoundedRectangle (outer.reduced (0.5f), 6.0f, 1.0f);

        for (int i = 0; i < 4; ++i)
        {
            const auto b = buttonBounds (i).toFloat().reduced (1.0f, 1.0f);
            if (i == active)
            {
                g.setColour (theme::accent.withAlpha (0.20f * alpha));
                g.fillRoundedRectangle (b, 4.5f);
                g.setColour (theme::accent.withAlpha (0.78f * alpha));
                g.drawRoundedRectangle (b.reduced (0.5f), 4.5f, 1.0f);
            }
            drawText (g, b.toNearestInt(), names[i], (i == active ? theme::text : theme::textDim).withMultipliedAlpha (alpha), 11.5f,
                      juce::Justification::centred, i == active);
        }
        return;
    }

    drawText (g, getLocalBounds().removeFromTop (12), "FILLS  " + juce::String::charToString (0x00b7) + "  PART " + juce::String (partNumber),
              theme::textDim, 10.0f);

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

// --- PieceCardsGrid ---------------------------------------------------------------------------------------------------------------

void PieceCardsGrid::setCards (const std::array<Card, style::kNumPieces>& newCards, const juce::String& styleName)
{
    bool changed = styleName != style;

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto& a = cards[static_cast<std::size_t> (i)];
        const auto& b = newCards[static_cast<std::size_t> (i)];
        changed = changed || a.available != b.available || a.on != b.on || a.sounds != b.sounds
                  || a.locked != b.locked || a.genLocked != b.genLocked || a.hasRows != b.hasRows || a.rerollAvailable != b.rerollAvailable
                  || ! juce::exactlyEqual (a.manner, b.manner) || a.notches != b.notches || a.noteLabel != b.noteLabel;
    }

    if (changed)
    {
        cards = newCards;
        style = styleName;
        repaint();
    }
}

void PieceCardsGrid::setOrder (const std::array<int, style::kNumPieces>& newOrder)
{
    if (newOrder != displayOrder)
    {
        displayOrder = newOrder;
        repaint();
    }
}

bool PieceCardsGrid::isMannerMute (int piece) const noexcept
{
    return cards[static_cast<std::size_t> (juce::jlimit (0, style::kNumPieces - 1, piece))].notches.empty();
}

juce::Rectangle<int> PieceCardsGrid::cardBounds (int piece) const
{
    int slot = piece;
    for (int s = 0; s < style::kNumPieces; ++s)
        if (displayOrder[static_cast<std::size_t> (s)] == piece)
        {
            slot = s;
            break;
        }

    constexpr int cols = 3, rows = 3, gap = 8;
    const int col = slot % cols;
    const int row = slot / cols;
    const int cw = std::max (40, (getWidth() - gap * (cols - 1)) / cols);
    const int ch = std::max (40, (getHeight() - gap * (rows - 1)) / rows);
    const int w = col == cols - 1 ? std::max (cw, getWidth() - col * (cw + gap)) : cw;
    const int h = row == rows - 1 ? std::max (ch, getHeight() - row * (ch + gap)) : ch;
    return { col * (cw + gap), row * (ch + gap), w, h };
}

juce::Rectangle<int> PieceCardsGrid::diceBounds (int piece) const
{
    const auto r = cardBounds (piece).reduced (8, 6);
    return { r.getRight() - 20, r.getY(), 20, 20 };
}

juce::Rectangle<int> PieceCardsGrid::lockBounds (int piece) const
{
    const auto d = diceBounds (piece);
    return { d.getX() - 24, d.getY(), 20, 20 };
}

juce::Rectangle<int> PieceCardsGrid::toggleBounds (int piece) const
{
    const auto l = lockBounds (piece);
    return { l.getX() - 32, l.getY() + 1, 28, 18 };
}

juce::Rectangle<int> PieceCardsGrid::headerToggleBounds (int piece) const
{
    const auto r = cardBounds (piece).reduced (8, 6);
    const auto t = toggleBounds (piece);
    return { r.getX(), r.getY(), std::max (20, t.getX() - r.getX() - 4), 22 };
}

juce::Rectangle<int> PieceCardsGrid::sliderBounds (int piece) const
{
    const auto r = cardBounds (piece).reduced (8, 6);
    const int top = r.getY() + 22;
    const int bottom = r.getBottom() - 15;
    const int cy = (top + bottom) / 2;
    return { r.getX(), cy - 9, r.getWidth(), 18 };
}

int PieceCardsGrid::cardAt (juce::Point<int> p) const
{
    for (int i = 0; i < style::kNumPieces; ++i)
        if (cardBounds (i).contains (p))
            return i;

    return -1;
}

void PieceCardsGrid::paint (juce::Graphics& g)
{
    const bool hasStyle = style.isNotEmpty();

    for (int i = 0; i < style::kNumPieces; ++i)
    {
        const auto& c = cards[static_cast<std::size_t> (i)];
        const auto b = cardBounds (i).toFloat();
        const auto colour = PieceStrip::pieceColour (i);
        const bool usable = hasStyle && c.available;
        const bool noMaterial = hasStyle && ! c.available;
        const bool on = hasStyle && c.on;
        const bool locked = c.locked || c.genLocked;
        const bool sounds = on && c.sounds && c.available;
        const bool hoveredCard = i == hovered;
        const float dimAlpha = ! hasStyle ? 0.42f : noMaterial ? 0.42f : on ? 1.0f : 0.62f;

        // Card surface and border: 3 clear visual tiers (Active -> Silent -> recessed No material).
        const auto bg = sounds     ? theme::background.interpolatedWith (colour, 0.10f)
                      : noMaterial ? theme::background.darker (0.14f)
                                   : theme::background.brighter (on ? 0.03f : 0.0f);
        g.setColour (bg);
        g.fillRoundedRectangle (b, 6.0f);

        juce::Colour border = noMaterial ? theme::panelRaised.withAlpha (0.55f) : theme::panelRaised;
        float borderWidth = 1.0f;
        if (locked)
        {
            border = theme::accent.withAlpha (0.72f);
            borderWidth = 1.2f;
        }
        else if (sounds)
        {
            border = colour.withAlpha (0.62f);
        }
        else if (on && c.available)
        {
            border = colour.withAlpha (0.34f);
        }

        if (hoveredCard)
            border = border.brighter (0.28f);

        g.setColour (border);
        g.drawRoundedRectangle (b.reduced (0.5f), 6.0f, borderWidth);

        // Top row: color dot + piece name.
        const auto hdr = headerToggleBounds (i);
        const float dotR = 4.0f;
        const float dotX = (float) hdr.getX() + dotR;
        const float dotY = (float) hdr.getCentreY();
        if (on && ! noMaterial)
        {
            g.setColour (colour.withMultipliedAlpha (sounds ? 1.0f : 0.80f));
            g.fillEllipse (dotX - dotR, dotY - dotR, dotR * 2.0f, dotR * 2.0f);
        }
        else
        {
            g.setColour (colour.withAlpha (noMaterial ? 0.28f : 0.45f));
            if (noMaterial && c.hasRows)
                g.fillEllipse (dotX - dotR, dotY - dotR, dotR * 2.0f, dotR * 2.0f);
            else
                g.drawEllipse (dotX - dotR + 0.5f, dotY - dotR + 0.5f, dotR * 2.0f - 1.0f, dotR * 2.0f - 1.0f, 1.2f);
        }

        drawText (g, hdr.withTrimmedLeft (14), PieceStrip::pieceLabel (i),
                  theme::text.withMultipliedAlpha (dimAlpha), 12.5f, juce::Justification::centredLeft, true);

        // ON / OFF toggle pill (recessed em-dash when style has no material for this piece, never a bright ON pill).
        const auto tb = toggleBounds (i).toFloat();
        if (noMaterial)
        {
            g.setColour (theme::panelRaised.withAlpha (0.40f));
            g.fillRoundedRectangle (tb, 4.0f);
            g.setColour (theme::panelRaised.withAlpha (0.70f));
            g.drawRoundedRectangle (tb.reduced (0.5f), 4.0f, 1.0f);
            drawText (g, tb.toNearestInt(), juce::String::charToString (0x2014), theme::textDim.withAlpha (0.50f), 10.0f, juce::Justification::centred, false);
        }
        else
        {
            const float toggleAlpha = hasStyle ? 1.0f : 0.35f;
            g.setColour ((on ? colour.withAlpha (sounds ? 0.26f : 0.16f) : theme::panelRaised).withMultipliedAlpha (toggleAlpha));
            g.fillRoundedRectangle (tb, 4.0f);
            g.setColour ((on ? colour.withAlpha (sounds ? 0.80f : 0.50f) : theme::panelRaised.brighter (0.15f)).withMultipliedAlpha (toggleAlpha));
            g.drawRoundedRectangle (tb.reduced (0.5f), 4.0f, 1.0f);
            drawText (g, tb.toNearestInt(), on ? "ON" : "OFF",
                      (on ? theme::text : theme::textDim).withMultipliedAlpha (toggleAlpha), 9.5f, juce::Justification::centred, on);
        }

        // Lock (Keep) button.
        const auto lb = lockBounds (i).toFloat();
        const float lockAlpha = ! c.hasRows ? 0.22f : noMaterial ? 0.32f : 1.0f;
        g.setColour ((locked ? theme::accent.withAlpha (0.24f) : theme::panelRaised).withMultipliedAlpha (lockAlpha));
        g.fillRoundedRectangle (lb, 4.0f);
        if (locked)
        {
            g.setColour (theme::accent.withAlpha (0.75f * lockAlpha));
            g.drawRoundedRectangle (lb.reduced (0.5f), 4.0f, 1.0f);
        }
        icons.draw (g, IconId::lock, lb.reduced (3.5f), (locked ? theme::accent : theme::textDim).withMultipliedAlpha (lockAlpha));

        // Individual Reroll (dice) button.
        const auto db = diceBounds (i).toFloat();
        const float diceAlpha = usable && c.on && c.hasRows && ! locked && c.rerollAvailable ? 1.0f : 0.24f;
        g.setColour (theme::panelRaised.withMultipliedAlpha (diceAlpha));
        g.fillRoundedRectangle (db, 4.0f);
        icons.draw (g, IconId::dice, db.reduced (3.0f), theme::text.withMultipliedAlpha (diceAlpha));

        // Manner bipolar slider.
        const auto sr = sliderBounds (i).toFloat();
        const float cy = sr.getCentreY(), x0 = sr.getX() + 4.0f, x1 = sr.getRight() - 4.0f;
        const float t = (float) (std::clamp (c.manner, -drummer::kMannerRange, drummer::kMannerRange) / (2.0 * drummer::kMannerRange) + 0.5);
        const float cx = (x0 + x1) * 0.5f, px = x0 + t * (x1 - x0);
        const float sa = usable && on && c.hasRows && ! locked && ! c.notches.empty() ? 1.0f : (noMaterial ? 0.22f : 0.32f);

        g.setColour (theme::panelRaised.withMultipliedAlpha (usable ? 0.9f : 0.32f));
        g.fillRoundedRectangle (x0, cy - 2.0f, x1 - x0, 4.0f, 2.0f);
        g.setColour (colour.withMultipliedAlpha (sa));
        g.fillRoundedRectangle (std::min (cx, px), cy - 2.0f, std::abs (px - cx), 4.0f, 2.0f);
        g.setColour (theme::textDim.withMultipliedAlpha (sa));
        g.fillRect (cx - 0.5f, cy - 5.0f, 1.0f, 3.0f);

        for (const double n : c.notches)
        {
            g.setColour (juce::Colour (0xffc9c9d1).withMultipliedAlpha (sa));
            g.fillRect (x0 + (x1 - x0) * (float) n - 0.75f, cy - 5.5f, 1.5f, 11.0f);
        }

        g.setColour ((std::abs (c.manner) < 0.001 ? theme::textDim : theme::text).withMultipliedAlpha (sa));
        g.fillEllipse (px - 4.5f, cy - 4.5f, 9.0f, 9.0f);

        // Footer row: MIDI note + status text.
        auto footer = cardBounds (i).reduced (8, 5).removeFromBottom (14);
        drawText (g, footer.removeFromLeft (footer.getWidth() / 2), c.noteLabel.isNotEmpty() ? c.noteLabel : juce::String ("-"),
                  theme::textDim.withMultipliedAlpha (c.hasRows ? 0.9f : 0.45f), 10.0f, juce::Justification::centredLeft);

        juce::String status = "Off";
        juce::Colour statusCol = theme::textDim;
        if (locked)
        {
            status = "Locked";
            statusCol = theme::accent;
        }
        else if (! hasStyle)
        {
            status = "No style";
        }
        else if (! c.available)
        {
            status = "No material";
        }
        else if (! c.on)
        {
            status = "Off";
        }
        else if (c.sounds)
        {
            status = "Active";
            statusCol = theme::text.withAlpha (0.88f);
        }
        else
        {
            status = "Silent";
            statusCol = theme::textDim;
        }

        drawText (g, footer, status, statusCol.withMultipliedAlpha (dimAlpha < 0.5f ? 0.7f : 1.0f), 10.0f, juce::Justification::centredRight);
    }
}

void PieceCardsGrid::mouseDown (const juce::MouseEvent& e)
{
    dragging = -1;
    const int i = cardAt (e.getPosition());

    if (i < 0)
        return;

    const auto& c = cards[static_cast<std::size_t> (i)];
    const auto p = e.getPosition();

    if (lockBounds (i).expanded (2).contains (p))
    {
        if (c.hasRows && onToggleLock)
            onToggleLock (i);
        return;
    }

    if (diceBounds (i).expanded (2).contains (p))
    {
        if (style.isNotEmpty() && c.available && c.on && c.hasRows && ! c.locked && ! c.genLocked && c.rerollAvailable && onReroll)
            onReroll (i);
        return;
    }

    if (toggleBounds (i).expanded (2).contains (p) || headerToggleBounds (i).contains (p))
    {
        if (style.isNotEmpty() && onToggle)
            onToggle (i, ! c.on);
        return;
    }

    if (sliderBounds (i).expanded (0, 5).contains (p))
    {
        if (style.isNotEmpty() && c.available && c.on && c.hasRows && ! c.locked && ! c.genLocked && ! c.notches.empty())
        {
            dragging = i;
            dragStartX = e.position.x;
            dragStartManner = c.manner;

            if (onMannerBegin)
                onMannerBegin (i);
        }
        return;
    }

    // Clicking anywhere else on the card toggles ON/OFF (except empty corner gaps).
    if (style.isNotEmpty() && onToggle)
        onToggle (i, ! c.on);
}

void PieceCardsGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;

    const float width = std::max (20.0f, (float) sliderBounds (dragging).getWidth() - 8.0f);
    double m = dragStartManner + (double) (e.position.x - dragStartX) / (double) width * (2.0 * drummer::kMannerRange);
    m = std::clamp (std::round (m * 100.0) / 100.0, -drummer::kMannerRange, drummer::kMannerRange);
    auto& c = cards[static_cast<std::size_t> (dragging)];

    if (! juce::exactlyEqual (m, c.manner))
    {
        c.manner = m;
        repaint();

        if (onMannerMove)
            onMannerMove (dragging, m);
    }
}

void PieceCardsGrid::mouseUp (const juce::MouseEvent&)
{
    if (dragging < 0)
        return;

    const int piece = dragging;
    dragging = -1;

    if (onMannerEnd)
        onMannerEnd (piece);
}

void PieceCardsGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = cardAt (e.getPosition());

    if (i < 0 || dragging != i)
        return;

    auto& c = cards[static_cast<std::size_t> (i)];

    if (! juce::exactlyEqual (c.manner, 0.0))
    {
        c.manner = 0.0;
        repaint();

        if (onMannerMove)
            onMannerMove (i, 0.0);
    }
}

void PieceCardsGrid::mouseMove (const juce::MouseEvent& e)
{
    const int i = cardAt (e.getPosition());

    if (i != hovered)
    {
        hovered = i;
        repaint();

        if (onHover)
            onHover (i);
    }
}

void PieceCardsGrid::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();

        if (onHover)
            onHover (-1);
    }
}

juce::String PieceCardsGrid::describePiece (int i) const
{
    const auto& c = cards[static_cast<std::size_t> (i)];
    const juce::String name (PieceStrip::pieceLabel (i));
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";

    if (style.isEmpty())
        return "Choose a style first";
    if (! c.available)
        return style + " has no " + name.toLowerCase() + ": switched on, it stays silent";
    if (! c.on)
        return name + ": off" + dot + "click card or ON/OFF to switch it on";
    if (! c.sounds)
    {
        const auto hint = silentHint ? silentHint (i) : juce::String();
        return name + ": on, but silent here" + (hint.isNotEmpty() ? ". " + hint : juce::String());
    }

    return name + ": plays here" + (c.locked ? " (locked)" : "") + dot + "click to toggle, drag slider for manner";
}

juce::String PieceCardsGrid::getHelp (juce::Point<int> pos, bool isDragging)
{
    const juce::String dot = "  " + juce::String::charToString (0x00b7) + "  ";
    const int i = isDragging ? dragging : cardAt (pos);

    if (i < 0)
        return {};

    const auto& c = cards[static_cast<std::size_t> (i)];
    const juce::String name (PieceStrip::pieceLabel (i));

    if (! isDragging && lockBounds (i).expanded (2).contains (pos))
    {
        if (! c.hasRows)
            return name + ": your kit has no row for this piece";
        return c.locked ? "Unlock " + name.toLowerCase() + ": let XY pad and Reroll rewrite it"
                        : "Lock " + name.toLowerCase() + " (Keep): preserve its hits as a guide during XY pad and Reroll";
    }

    if (! isDragging && diceBounds (i).expanded (2).contains (pos))
    {
        if (style.isEmpty() || ! c.available || ! c.on)
            return describePiece (i);
        if (! c.hasRows)
            return name + ": your kit has no row for this piece";
        if (c.locked || c.genLocked)
            return name + ": unlock its tracks to reroll";
        if (! c.rerollAvailable)
            return name + ": no variation found here; try another pad position or style";
        return "Reroll only " + name.toLowerCase() + ": other choices for it, keeping every other track";
    }

    if (isDragging || sliderBounds (i).expanded (0, 5).contains (pos))
    {
        if (style.isEmpty() || ! c.available)
            return describePiece (i);
        if (! c.on)
            return name + ": switch it on to change its manner";
        if (! c.hasRows)
            return name + ": your kit has no row for this piece";
        if (c.locked || c.genLocked)
            return name + ": unlock its tracks to change its manner";
        const auto value = name + " manner " + (c.manner > 0.0 ? "+" : "") + juce::String (c.manner, 2);
        if (c.notches.empty())
            return name + ": no figure change found along this slider at the current pad position";
        return value + dot + "left simpler, right richer" + dot + "double-click: centre";
    }

    return describePiece (i);
}

juce::String PieceCardsGrid::getTooltip()
{
    const auto pos = getMouseXYRelative();
    return getHelp (pos, false);
}

// --- LiveGroovePreview -------------------------------------------------------------------------------------------------------------

bool LiveGroovePreview::compactRows (std::vector<Row>& rows)
{
    if (rows.size() <= 7)
        return false;

    int counts[3] {};
    for (const auto& row : rows)
        if (row.group > 0 && row.group <= 2)
            ++counts[row.group];

    std::vector<Row> compact;
    int groupIndex[3] { -1, -1, -1 };
    bool grouped = false;
    for (auto& row : rows)
    {
        const int group = row.group;
        if (group < 1 || group > 2 || counts[group] < 2)
        {
            compact.push_back (std::move (row));
            continue;
        }
        if (groupIndex[group] < 0)
        {
            groupIndex[group] = static_cast<int> (compact.size());
            row.label = group == 1 ? "Hat" : "Toms";
            if (group == 2)
                row.colour = juce::Colour (trado::iconColour (IconId::tomLow));
            compact.push_back (std::move (row));
        }
        else
        {
            auto& target = compact[static_cast<std::size_t> (groupIndex[group])];
            for (std::size_t s = 0; s < target.velocities.size(); ++s)
            {
                target.velocities[s] = std::max (target.velocities[s], row.velocities[s]);
                target.accents[s] = target.accents[s] || row.accents[s];
            }
            target.locked = target.locked || row.locked;
            if (target.playingStep < 0)
                target.playingStep = row.playingStep;
            grouped = true;
        }
    }
    rows = std::move (compact);
    return grouped;
}

void LiveGroovePreview::setPreview (int numSteps, std::vector<Row> rows)
{
    numSteps = juce::jlimit (1, kMaxSteps, numSteps);
    if (numSteps != steps || rows != previewRows)
    {
        steps = numSteps;
        previewRows = std::move (rows);
        firstRow = juce::jlimit (0, std::max (0, static_cast<int> (previewRows.size()) - 1), firstRow);
        repaint();
    }
}

void LiveGroovePreview::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const int visible = std::max (1, (getHeight() - 15) / 13);
    const int maxFirst = std::max (0, static_cast<int> (previewRows.size()) - visible);
    firstRow = juce::jlimit (0, maxFirst, firstRow + (wheel.deltaY < 0 ? 1 : (wheel.deltaY > 0 ? -1 : 0)));
    repaint();
}

void LiveGroovePreview::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds();
    if (previewRows.empty())
    {
        drawText (g, r, "No hits in this part yet — choose a style, drag the XY pad, or press Reroll",
                  theme::textDim, 11.5f, juce::Justification::centredLeft);
        return;
    }

    constexpr int labelW = 64, beatH = 15, rowPitch = 14, rowH = 12;
    const int visible = std::max (1, (r.getHeight() - beatH) / rowPitch);
    const int first = std::min (firstRow, std::max (0, static_cast<int> (previewRows.size()) - visible));
    const int shown = std::min (visible, static_cast<int> (previewRows.size()) - first);
    const float gridX = static_cast<float> (r.getX() + labelW);
    const int beats = std::max (1, (steps + 3) / 4);
    const float beatGap = steps > 32 ? 2.5f : 6.0f;
    const float stepGap = steps > 32 ? 1.0f : 2.5f;
    const float totalGaps = static_cast<float> (beats - 1) * beatGap + static_cast<float> (steps - beats) * stepGap;
    const float cellW = std::max (1.0f, (static_cast<float> (r.getRight()) - gridX - totalGaps) / static_cast<float> (steps));
    auto stepX = [&] (int step) { return gridX + static_cast<float> (step) * cellW + static_cast<float> (step / 4) * beatGap
                                     + static_cast<float> (step - step / 4) * stepGap; };

    // Beat step numbers (1, 5, 9, 13...) and subtle beat divider lines (Drummer Option B).
    for (int beat = 0; beat < beats; ++beat)
    {
        const float bx = stepX (beat * 4);
        drawText (g, juce::Rectangle<int> (static_cast<int> (bx), r.getY(), 28, beatH),
                  juce::String (beat * 4 + 1), theme::textDim.withAlpha (0.85f), 9.5f, juce::Justification::centredLeft);
        if (beat > 0)
        {
            g.setColour (theme::panelRaised.withAlpha (0.65f));
            g.fillRect (bx - beatGap * 0.5f - 0.5f, static_cast<float> (r.getY() + beatH), 1.0f, static_cast<float> (shown * rowPitch));
        }
    }

    int playhead = -1;
    for (int i = 0; i < shown; ++i)
    {
        const auto& row = previewRows[static_cast<std::size_t> (first + i)];
        const int y = r.getY() + beatH + i * rowPitch;
        // Color bar tag beside each row label.
        g.setColour (row.colour);
        g.fillRoundedRectangle (static_cast<float> (r.getX()), static_cast<float> (y + 1), 3.0f, static_cast<float> (rowH - 2), 1.5f);
        drawText (g, juce::Rectangle<int> (r.getX() + 7, y, labelW - 12, rowH), row.label, theme::text.withAlpha (0.90f), 10.0f,
                  juce::Justification::centredLeft, true);
        if (row.locked)
        {
            g.setColour (theme::accent.withAlpha (0.75f));
            g.fillEllipse (gridX - 7.0f, static_cast<float> (y) + (rowH - 4.0f) * 0.5f, 4.0f, 4.0f);
        }
        if (playhead < 0 && row.playingStep >= 0 && row.playingStep < steps)
            playhead = row.playingStep;
        for (int step = 0; step < steps; ++step)
        {
            const auto cell = juce::Rectangle<float> (stepX (step), static_cast<float> (y + 1), cellW, static_cast<float> (rowH - 2));
            const auto velocity = row.velocities[static_cast<std::size_t> (step)];
            const bool altBeat = ((step / 4) % 2) == 1;
            g.setColour (velocity > 0 ? row.colour.withMultipliedAlpha (0.50f + 0.50f * velocity / 127.0f)
                                      : theme::background.brighter (altBeat ? 0.06f : 0.03f));
            g.fillRoundedRectangle (cell, 2.0f);
            if (step == row.playingStep)
            {
                g.setColour (theme::accent.withAlpha (0.16f));
                g.fillRoundedRectangle (cell, 2.0f);
                g.setColour (theme::accent.withAlpha (0.75f));
                g.drawRoundedRectangle (cell.reduced (0.5f), 2.0f, 1.0f);
            }
            if (velocity > 0 && row.accents[static_cast<std::size_t> (step)])
            {
                g.setColour (juce::Colours::white.withAlpha (0.55f));
                g.drawRoundedRectangle (cell.reduced (0.5f), 2.0f, 1.0f);
            }
        }
    }
    if (playhead >= 0)
    {
        g.setColour (theme::accent.withAlpha (0.65f));
        const float x = stepX (playhead) + cellW * 0.5f;
        g.drawVerticalLine (static_cast<int> (x), static_cast<float> (r.getY() + beatH),
                            static_cast<float> (r.getY() + beatH + shown * rowPitch - 1));
    }
    if (static_cast<int> (previewRows.size()) > visible)
        drawText (g, juce::Rectangle<int> (static_cast<int> (stepX (steps - 1) + cellW) - 36, r.getY(), 36, beatH),
                  juce::String (first + 1) + "–" + juce::String (first + shown), theme::textDim, 9.0f,
                  juce::Justification::centredRight);
}

} // namespace trado::drummerui
