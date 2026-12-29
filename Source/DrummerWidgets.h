#pragma once

// The widgets of the Drummer view: the view switch of the top bar, and the pad, the pieces, the fills and the
// ways that DrummerPanel lays out. Each draws what it is given and reports the mouse through its callbacks. Message thread only.

#include "DrumMap.h"
#include "DrummerLive.h"
#include "HelpSource.h"
#include "PanelWidgets.h"
#include "Roles.h"
#include "Theme.h"

#include <array>
#include <functional>
#include <vector>

namespace trado::drummerui
{

/** Sequencer | Drummer, the view selector of the pattern row. Only UI state: the view is not saved in the project. */
class ViewSwitch : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    std::function<void (bool drummer)> onChange;

    void setDrummer (bool on);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    bool drummer = false;
};

/** Trado's XY pad: the shared pad (common/PanelWidgets.h: X = Simple <-> Complex, Y = Soft <-> Hard, notches along the bottom where the
    figure changes along X) with what only the Drummer has: while the mouse is over a piece, the pad shades where that piece sounds, and a
    Sequencer part (no recipe) draws it off. Casal's Generate pad is the same widget. */
class XYPad : public trado::ui::PadView,
              public HelpSource
{
public:
    std::function<void (drummer::live::PadPoint)> onMove;

    void setPoint (drummer::live::PadPoint p) { setPos ({ p.x, p.y }); }

    /** Shades the cells of a `cols` x `rows` grid (row 0 at the bottom) where `zone` is true; an empty zone clears it. */
    void setZone (std::vector<bool> zone, int cols, int rows, juce::Colour colour);

    /** A Sequencer part, one with no Drummer recipe: the pad is drawn off (dashed outline, no grid, no point) with "Sequencer part" and `hint` in the middle.
        An empty hint draws the pad as usual. Whether a drag works is still isEnabled(). */
    void setManual (const juce::String& hint);
    bool isManual() const noexcept { return manualHint.isNotEmpty(); }

    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

protected:
    void paintUnder (juce::Graphics&, juce::Rectangle<float>, float alpha) override;
    bool paintOff (juce::Graphics&, juce::Rectangle<float>) override;
    void moved (trado::ui::PadPos p) override { if (onMove) onMove ({ p.x, p.y }); }

private:
    std::vector<bool> zoneCells;
    int zoneCols = 0, zoneRows = 0;
    juce::Colour zoneColour;
    juce::String manualHint;
};

/** The eight kit pieces (3.2.1) on the Basic face. A click switches a piece on or off; there is no selection. A piece looks one of
    three ways: it sounds (filled), it is on but has nothing to play at the pad's point (outlined and striped), or it is off (grey). A piece
    the style has no material for is dimmed: switched on, it stays silent. Moving over a piece reports it (onHover) so the pad can shade
    where it sounds. */
class PieceStrip : public juce::Component,
                   public juce::TooltipClient,
                   public HelpSource
{
public:
    explicit PieceStrip (icons::Cache& c) : icons (c) {}

    struct PieceView
    {
        bool available = false, on = false;  // available = the style has material for it (else it stays silent)
        bool sounds = false;                 // it has hits in what the Drummer writes at the pad's point
    };

    /** `styleName` empty = no style: everything is dimmed (nothing to play). */
    void setPieces (const std::array<PieceView, style::kNumPieces>& views, const juce::String& styleName);

    std::function<void (int piece, bool on)> onToggle;
    std::function<void (int piece)> onHover; // -1 = the mouse left the pieces

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

    /** Extra words for the help of a piece that is on but silent (where it would sound), set by the panel (E10.6 step 7). */
    std::function<juce::String (int piece)> silentHint;

    static constexpr int kButtonHeight = 38, kNameHeight = 14;

    /** Name, icon and colour of a piece (the colour of its main grid row). */
    static const char* pieceLabel (int piece) noexcept;
    static IconId pieceIcon (int piece) noexcept;
    static juce::Colour pieceColour (int piece) noexcept;
private:
    juce::Rectangle<int> buttonBounds (int piece) const;
    int pieceAt (juce::Point<int>) const;
    juce::String describe (int piece) const;

    icons::Cache& icons;
    std::array<PieceView, style::kNumPieces> pieces {};
    juce::String style;
    int hovered = -1;
};

/** Fills of the selected part (5.5) as four buttons: None, Beat, Half, Bar. A 16-step part is one bar and never has a fill: the buttons
    are dimmed and say why (a click still sets the part's value, for when it grows). */
class FillsButtons : public juce::Component,
                     public juce::TooltipClient,
                     public HelpSource
{
public:
    std::function<void (double)> onChoose; // the wheel value of the chosen button

    void setValue (double wheel);
    void setPart (int part, int numSteps);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

    /** The wheel value each button writes (fillStepsForWheel gives 0, 4, 8 and 16 steps). */
    static double valueOf (int button) noexcept;

#if TRADO_UI_SNAPSHOT
    juce::Rectangle<int> buttonBoundsForSnapshot (int button) const { return buttonBounds (button); }
#endif

private:
    juce::Rectangle<int> buttonBounds (int button) const;

    double value = 0.0;
    int partNumber = 1, steps = kDefaultSteps;
};

/** The way of each piece on the Advanced face (E10.6; D48 variant A, D51): eight bipolar sliders, simpler <- -> richer (-0.5..+0.5),
    added to the pad's X for that piece only. Each has a notch where the piece's figure really changes at the pad's point and is dimmed
    when it never does (or the style lacks the piece); under each, a die that rerolls only that piece. Drag sideways (relative: a click
    without moving changes nothing); double-click: centre. */
class MannerStrip : public juce::Component,
                    public juce::TooltipClient,
                    public HelpSource
{
public:
    explicit MannerStrip (icons::Cache& c) : icons (c) {}

    struct Column
    {
        bool available = false;       // the style has material for the piece
        double manner = 0.0;
        std::vector<double> notches;  // 0..1 along the slider (drummer::preview::mannerNotches)
    };

    void setColumns (const std::array<Column, style::kNumPieces>& columns, bool styleChosen);

    std::function<void (int piece)> onBegin, onEnd, onReroll;
    std::function<void (int piece, double manner)> onMove;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

    /** True when the way of `piece` changes nothing at the pad's point (no notch). */
    bool isMute (int piece) const noexcept;

private:
    juce::Rectangle<int> columnBounds (int piece) const;
    juce::Rectangle<int> sliderBounds (int piece) const;
    juce::Rectangle<int> diceBounds (int piece) const;
    int columnAt (juce::Point<int>) const;

    icons::Cache& icons;
    std::array<Column, style::kNumPieces> cols {};
    bool hasStyle = false;
    int dragging = -1;
    float dragStartX = 0.0f;
    double dragStartManner = 0.0;
};

/** 3x3 Kit Pieces grid (D163): each of the 9 Drummer pieces has a card with ON/OFF toggle, individual Lock (Keep) toggle,
    individual Reroll (dice) button, direct Manner slider (-0.5..+0.5 with figure notches), MIDI note readout, and status. */
class PieceCardsGrid : public juce::Component,
                       public juce::TooltipClient,
                       public HelpSource
{
public:
    explicit PieceCardsGrid (icons::Cache& c) : icons (c) {}

    struct Card
    {
        bool available = false;      // style has material for this piece
        bool on = false;             // recipe.isPieceOn(piece)
        bool sounds = false;         // soundingPieces(plan) includes this piece
        bool locked = false;         // Drummer lock on rows of this piece in this part
        bool genLocked = false;      // Generate lock on rows of this piece
        bool hasRows = true;         // current kit has at least one row for this piece
        bool rerollAvailable = false; // a bounded search found a writable variation
        double manner = 0.0;         // -0.5..+0.5
        std::vector<double> notches; // 0..1 along the slider (drummer::preview::mannerNotches)
        juce::String noteLabel;      // e.g. "C1", "F1-D2", or "-"
    };

    void setCards (const std::array<Card, style::kNumPieces>& newCards, const juce::String& styleName);
    /** Visual slot order of the 9 logical pieces (E87.2: follows the active Note Map and groups No-material cards last). */
    void setOrder (const std::array<int, style::kNumPieces>& newOrder);

    std::function<void (int piece, bool on)> onToggle;
    std::function<void (int piece)> onToggleLock;
    std::function<void (int piece)> onReroll;
    std::function<void (int piece)> onHover; // -1 = mouse left
    std::function<void (int piece)> onMannerBegin, onMannerEnd;
    std::function<void (int piece, double manner)> onMannerMove;
    std::function<juce::String (int piece)> silentHint;

    bool isMannerMute (int piece) const noexcept;

#if TRADO_UI_SNAPSHOT
    juce::Rectangle<int> cardBoundsForSnapshot (int piece) const { return cardBounds (piece); }
    juce::Rectangle<int> toggleBoundsForSnapshot (int piece) const { return toggleBounds (piece); }
    juce::Rectangle<int> lockBoundsForSnapshot (int piece) const { return lockBounds (piece); }
    juce::Rectangle<int> diceBoundsForSnapshot (int piece) const { return diceBounds (piece); }
    juce::Rectangle<int> mannerBoundsForSnapshot (int piece) const { return sliderBounds (piece); }
#endif

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    juce::String getHelp (juce::Point<int> pos, bool dragging) override;

private:
    juce::Rectangle<int> cardBounds (int piece) const;
    juce::Rectangle<int> toggleBounds (int piece) const;
    juce::Rectangle<int> headerToggleBounds (int piece) const;
    juce::Rectangle<int> lockBounds (int piece) const;
    juce::Rectangle<int> diceBounds (int piece) const;
    juce::Rectangle<int> sliderBounds (int piece) const;
    int cardAt (juce::Point<int>) const;
    juce::String describePiece (int piece) const;

    icons::Cache& icons;
    std::array<Card, style::kNumPieces> cards {};
    std::array<int, style::kNumPieces> displayOrder { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    juce::String style;
    int hovered = -1;
    int dragging = -1;
    float dragStartX = 0.0f;
    double dragStartManner = 0.0;
};

/** Compact live pattern preview at the bottom of the Drummer workspace: displays active rows (rows with hits) with their step pills
    and live playhead position. */
class LiveGroovePreview : public juce::Component
{
public:
    struct Row
    {
        juce::String label;
        juce::Colour colour;
        bool locked = false;
        int group = 0; // 1: hats, 2: toms; zero preserves an individual row
        int playingStep = -1;
        std::array<std::uint8_t, kMaxSteps> velocities {};
        std::array<bool, kMaxSteps> accents {};

        bool operator== (const Row& other) const noexcept
        {
            return label == other.label && colour == other.colour && locked == other.locked && group == other.group
                   && playingStep == other.playingStep && velocities == other.velocities && accents == other.accents;
        }
        bool operator!= (const Row& other) const noexcept { return ! (*this == other); }
    };

    static bool compactRows (std::vector<Row>& rows);
    void setPreview (int numSteps, std::vector<Row> rows);
    void paint (juce::Graphics&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    int steps = kDefaultSteps;
    std::vector<Row> previewRows;
    int firstRow = 0;
};

} // namespace trado::drummerui
