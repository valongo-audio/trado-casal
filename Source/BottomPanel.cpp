#include "BottomPanel.h"

#include "DrumMap.h"

namespace theme = trado::theme;

namespace
{
void drawWarning (juce::Graphics& g, float cx, float cy)
{
    juce::Path tri;
    tri.addTriangle (cx - 7.0f, cy + 6.0f, cx + 7.0f, cy + 6.0f, cx, cy - 7.0f);
    g.setColour (theme::accent);
    g.fillPath (tri);
    g.setColour (theme::background);
    g.fillRect (cx - 0.75f, cy - 3.0f, 1.5f, 5.0f);
    g.fillRect (cx - 0.75f, cy + 3.0f, 1.5f, 1.5f);
}
} // namespace

BottomPanel::BottomPanel()
{
    faceSwitch.setTooltip ("Basic: what you change often. Advanced: the rest. The panel keeps its height; the face is not saved in the project");
    faceSwitch.onChange = [this] (bool adv)
    {
        if (onFaceChanged)
            onFaceChanged (adv);
    };
    addAndMakeVisible (faceSwitch);

    chevron.onClick = [this]
    {
        if (onFold)
            onFold();
    };
    addAndMakeVisible (chevron);
    setOpen (true);
}

void BottomPanel::setBodies (juce::Component& sequencer, juce::Component& drummer)
{
    sequencerBody = &sequencer;
    drummerBody = &drummer;
    addChildComponent (sequencer);
    if (&drummer != &sequencer)
        addChildComponent (drummer);
    setDrummerMode (drummerMode);
}

void BottomPanel::setSequencerBody (juce::Component& sequencer)
{
    sequencerBody = &sequencer;
    drummerBody = nullptr;
    addChildComponent (sequencer);
    setDrummerMode (drummerMode);
}

void BottomPanel::setDrummerMode (bool drummer)
{
    drummerMode = drummer;

    if (sequencerBody != nullptr)
        sequencerBody->setVisible (open && ! drummer);
    if (drummerBody != nullptr)
        drummerBody->setVisible (open && drummer);

    layoutHeader();
    repaint();
}

void BottomPanel::setOpen (bool shouldBeOpen)
{
    open = shouldBeOpen;
    chevron.pointsUp = ! open;
    chevron.repaint();
    chevron.setTooltip (open ? "Fold the panel: only this header stays" : "Unfold the panel");
    faceSwitch.setEnabled (open);
    setDrummerMode (drummerMode);
}

void BottomPanel::setAdvanced (bool advanced)
{
    faceSwitch.setAdvanced (advanced);
}

void BottomPanel::setTrack (int newVoice, juce::Colour colour, const juce::String& name)
{
    if (newVoice != voice || colour != trackColour || name != trackName)
    {
        voice = newVoice;
        trackColour = colour;
        trackName = name;
        repaint();
    }
}

void BottomPanel::setPart (int slot, const juce::String& name)
{
    if (slot != part || name != partName)
    {
        part = slot;
        partName = name;
        repaint (titleArea);
    }
}

void BottomPanel::setNotices (const juce::StringArray& list, bool warning)
{
    if (list != notices || warning != noticeWarning)
    {
        notices = list;
        noticeWarning = warning;
        repaint (statusArea);
    }
}

void BottomPanel::setSong (const juce::String& text)
{
    if (text != song)
    {
        song = text;
        repaint (statusArea);
    }
}

void BottomPanel::setKeep (const juce::String& text)
{
    if (text != keep)
    {
        keep = text;
        layoutHeader();
        repaint (getLocalBounds().removeFromTop (kHeaderHeight));
    }
}

void BottomPanel::setHelp (const juce::String& text)
{
    if (text != help)
    {
        help = text;

        if (transient.isEmpty())
            repaint (statusArea);
    }
}

void BottomPanel::showTransient (const juce::String& text)
{
    transient = text;
    startTimer (kTransientMs);
    repaint (statusArea);
}

void BottomPanel::timerCallback()
{
    stopTimer();
    transient.clear();
    repaint (statusArea);
}

juce::String BottomPanel::getStatusText() const
{
    if (transient.isNotEmpty())
        return transient;
    if (help.isNotEmpty())
        return help;
    return notices.isEmpty() ? juce::String() : notices[0];
}

juce::Colour BottomPanel::barColour() const
{
    return drummerMode ? theme::accent : trackColour;
}

void BottomPanel::layoutHeader()
{
    auto head = getLocalBounds().removeFromTop (kHeaderHeight).withTrimmedLeft (16).withTrimmedRight (10);
    chevron.setBounds (head.removeFromRight (28).withSizeKeepingCentre (28, 20));
    head.removeFromRight (8);
    faceSwitch.setBounds (head.removeFromRight (theme::FaceSwitch::kWidth).withSizeKeepingCentre (theme::FaceSwitch::kWidth, theme::FaceSwitch::kHeight));
    head.removeFromRight (10);
    keepArea = drummerMode && keep.isNotEmpty() ? head.removeFromRight (juce::jmin (170, head.getWidth() / 3)) : juce::Rectangle<int>();

    if (! keepArea.isEmpty())
        head.removeFromRight (10);

    titleArea = head.removeFromLeft (drummerMode ? 150 : 120);
    statusArea = head;
}

void BottomPanel::resized()
{
    layoutHeader();
    const auto body = getLocalBounds().withTrimmedTop (kHeaderHeight);

    for (auto* b : { sequencerBody, drummerBody })
        if (b != nullptr)
            b->setBounds (body);
}

void BottomPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (theme::panel);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (barColour());
    g.fillRoundedRectangle (bounds.getX(), bounds.getY() + 6.0f, 4.0f, bounds.getHeight() - 12.0f, 2.0f);

    if (open)
    {
        g.setColour (theme::panelRaised);
        g.drawHorizontalLine (kHeaderHeight, 10.0f, bounds.getWidth() - 10.0f);
    }

    // Title of the mode.
    auto title = titleArea;

    if (drummerMode)
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Drummer", title.removeFromLeft (56), juce::Justification::centredLeft);
        const auto number = juce::String (part + 1);
        const auto chip = title.removeFromLeft (number.length() > 1 ? 22 : 16).withSizeKeepingCentre (number.length() > 1 ? 22 : 16, 16);
        g.setColour (theme::accent);
        g.fillRoundedRectangle (chip.toFloat(), 3.0f);
        g.setColour (juce::Colours::black);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (number, chip, juce::Justification::centred);
        title.removeFromLeft (6);
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (partName, title, juce::Justification::centredLeft, true);
    }
    else
    {
        // "Generate · CH": what the panel does, to which track (the colour bar on the left is the track's).
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        const juce::String mode ("Generate");
        const int modeWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), mode) + 6;
        g.drawText (mode, title.removeFromLeft (modeWidth), juce::Justification::centredLeft);
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (juce::String::charToString (0x00b7) + " " + trackName, title, juce::Justification::centredLeft, true);
    }

    paintStatus (g);

    if (! keepArea.isEmpty())
    {
        g.setColour (theme::textDim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (keep, keepArea, juce::Justification::centredRight, true);
    }
}

void BottomPanel::paintStatus (juce::Graphics& g) const
{
    auto r = statusArea;
    g.setFont (juce::FontOptions (12.0f));

    if (transient.isNotEmpty()) // a pill, so it reads as an answer to what you just did
    {
        const int w = juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), transient) + 18);
        const auto pill = r.withWidth (w).withSizeKeepingCentre (w, 20).toFloat();
        g.setColour (theme::accent.withAlpha (0.16f));
        g.fillRoundedRectangle (pill, 4.0f);
        g.setColour (theme::text);
        g.drawText (transient, pill.reduced (9.0f, 0.0f), juce::Justification::centredLeft, true);
        return;
    }

    if (help.isNotEmpty())
    {
        g.setColour (theme::textDim);
        g.drawText (help, r, juce::Justification::centredLeft, true);
        return;
    }

    if (notices.isEmpty())
    {
        g.setColour (theme::textDim.withAlpha (0.8f));
        g.drawText (song, r, juce::Justification::centredLeft, true); // the current song, when there is nothing else to say (bug 20)
        return;
    }

    // The first fixed notice and how many more there are.
    if (noticeWarning)
    {
        drawWarning (g, (float) r.getX() + 7.0f, (float) r.getCentreY());
        r.removeFromLeft (20);
    }

    const auto more = notices.size() > 1 ? juce::String::charToString (0x00b7) + " +" + juce::String (notices.size() - 1) : juce::String();
    const int moreWidth = more.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), more) + 8;
    g.setColour (noticeWarning ? theme::text : theme::textDim);
    g.drawText (notices[0], r.withTrimmedRight (moreWidth), juce::Justification::centredLeft, true);

    if (moreWidth > 0)
    {
        const int used = juce::jmin (r.getWidth() - moreWidth, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), notices[0]) + 6);
        g.setColour (theme::textDim);
        g.drawText (more, r.withTrimmedLeft (used).withWidth (moreWidth), juce::Justification::centredLeft, false);
    }
}

void BottomPanel::mouseDown (const juce::MouseEvent& e)
{
    // A click on the notices lists them all ("+n"), for when the tooltip is too slow to wait for.
    if (! statusArea.contains (e.getPosition()) || notices.size() < 2 || transient.isNotEmpty())
        return;

    juce::PopupMenu menu;

    for (const auto& n : notices)
        menu.addItem (n, false, false, nullptr);

    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (statusArea.getWidth()));
}

juce::String BottomPanel::getTooltip()
{
    const auto pos = getMouseXYRelative();

    if (statusArea.contains (pos) && ! notices.isEmpty() && transient.isEmpty())
        return notices.size() > 1 ? notices.joinIntoString ("\n")
                                  : notices[0] + (noticeWarning ? ". The Drummer does not change it: the notice goes away when the cause is corrected" : "");

    if (keepArea.contains (pos) && keepTooltip)
        return keepTooltip();

    return {};
}

void BottomPanel::Chevron::paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (theme::panelRaised.brighter (isButtonDown ? 0.2f : isMouseOver ? 0.12f : 0.0f));
    g.fillRoundedRectangle (r, 4.0f);

    const float cx = r.getCentreX(), cy = r.getCentreY(), w = 5.0f, h = 3.0f;
    juce::Path p;
    p.startNewSubPath (cx - w, pointsUp ? cy + h : cy - h);
    p.lineTo (cx, pointsUp ? cy - h : cy + h);
    p.lineTo (cx + w, pointsUp ? cy + h : cy - h);
    g.setColour (theme::text.withAlpha (0.85f));
    g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// --- StatusHelp ---------------------------------------------------------------------------------------------------------------------

namespace
{
/** The first sentence of a tooltip: up to the first ". " (the status line has room for one line). */
juce::String firstSentence (const juce::String& tip)
{
    const int end = tip.indexOf (". ");
    return end > 0 ? tip.substring (0, end) : tip;
}
} // namespace

juce::String StatusHelp::helpFor (juce::Component* c, juce::Point<int> rootPos, bool dragging) const
{
    for (; c != nullptr && c != &root; c = c->getParentComponent())
    {
        if (auto* source = dynamic_cast<HelpSource*> (c))
            if (const auto text = source->getHelp (c->getLocalPoint (&root, rootPos), dragging); text.isNotEmpty())
                return text;

        if (auto* slider = dynamic_cast<juce::Slider*> (c); slider != nullptr && dragging && slider->getName().isNotEmpty())
            return slider->getName() + " " + slider->getTextFromValue (slider->getValue()) + "  " + juce::String::charToString (0x00b7)
                   + "  double-click: default";

        if (auto* client = dynamic_cast<juce::TooltipClient*> (c))
            if (const auto tip = client->getTooltip(); tip.isNotEmpty())
                return firstSentence (tip);
    }

    return {};
}

void StatusHelp::update (const juce::MouseEvent& e, bool dragging)
{
    // The event's component is the one under the mouse (or, while dragging, the one the drag began on).
    const auto pos = e.getEventRelativeTo (&root).getPosition();
    auto* c = e.eventComponent;
    const auto text = (c == &panel || c == suppressTarget) ? juce::String() : helpFor (c, pos, dragging);
    panel.setHelp (text); // over the header itself: let the notices show
    if (onHelp)
        onHelp (text);
}
