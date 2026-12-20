#pragma once

// The panel under the grid. One panel for both views: in Sequencer it holds Generate (GeneratePanel), in Drummer
// the Drummer panel. It owns what the two share: the background, the colour bar on the left and the 28 px header, which has the title
// of the mode ("Generate · track" for the selected track, or "Drummer · number · name" of the selected part), the status line, the Basic | Advanced switch and
// the fold chevron. Folded, only the header is left, so the status line stays in sight. It never writes the pattern: the editor
// answers its callbacks.

#include "HelpSource.h"
#include "Theme.h"

#include <functional>

/** The panel's header and its status line. The status line shows one message at a time, by priority: a transient one (about 4 s, for
    "nothing happened"), else the help of the control under the mouse (and the value while it is dragged), else the fixed notice. */
class BottomPanel : public juce::Component,
                    public juce::TooltipClient,
                    private juce::Timer
{
public:
    BottomPanel();

    /** The two bodies (owned by the editor); only the one of the current mode is shown, under the header. */
    void setBodies (juce::Component& sequencer, juce::Component& drummer);
    void setSequencerBody (juce::Component& sequencer);

    void setDrummerMode (bool drummer);

    /** Folded = only the header; the editor resizes the window. */
    void setOpen (bool open);
    bool isOpen() const noexcept { return open; }

    /** The face the switch shows (the editor keeps it in the body: GeneratePanel or DrummerState). */
    void setAdvanced (bool advanced);

    /** Title of the Sequencer header: "Generate · " and the selected track. */
    void setTrack (int voice, juce::Colour colour, const juce::String& name);

    /** Title of the Drummer header: the selected part, as its number and name. */
    void setPart (int slot, const juce::String& name);

    /** The status line's fixed notice: the first one is shown, with "+n" when there are more; the tooltip lists them all. */
    void setNotices (const juce::StringArray& notices, bool warning);

    /** The current song in the status line (bug 20): shown while nothing else is ("" = none). */
    void setSong (const juce::String& text);

    /** Drummer only: what the next gesture keeps ("Rewrites 13 · keeps SD"), right of the status line. */
    void setKeep (const juce::String& text);

    /** The help of the control under the mouse ("" = none): shown while there is no transient message. */
    void setHelp (const juce::String& text);

    /** A short message that wins over everything for kTransientMs, e.g. a gesture that changed nothing. */
    void showTransient (const juce::String& text);

    /** What the status line shows now (used by the snapshot tool). */
    juce::String getStatusText() const;

    static constexpr int kTransientMs = 4000;

    std::function<void (bool advanced)> onFaceChanged;
    std::function<void()> onFold; // the chevron: fold or unfold
    std::function<juce::String()> keepTooltip; // asked when the mouse is over the keep text

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    static constexpr int kHeaderHeight = 28;
    static constexpr int kHeight = 124; // open, at the default size: the header and a body of 96 px

private:
    /** The fold button: a chevron down while open (folds), up while folded (unfolds). */
    class Chevron : public juce::Button
    {
    public:
        Chevron() : juce::Button ("Fold") {}
        bool pointsUp = false;

    protected:
        void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
    };

    void timerCallback() override; // the transient message is over
    void layoutHeader();
    juce::Colour barColour() const;
    void paintStatus (juce::Graphics&) const;

    juce::Component* sequencerBody = nullptr;
    juce::Component* drummerBody = nullptr;
    trado::theme::FaceSwitch faceSwitch;
    Chevron chevron;

    bool drummerMode = false, open = true;
    int voice = 0, part = 0;
    juce::Colour trackColour { juce::Colours::grey };
    juce::String trackName;
    juce::String partName, keep, help, transient, song;
    juce::StringArray notices;
    bool noticeWarning = false;
    juce::Rectangle<int> titleArea, statusArea, keepArea;
};

/** Feeds the status line's help: listens to the mouse over the whole editor and asks the component under it (or its nearest
    parent that answers) what it does: a HelpSource first, then a named slider's value while it is dragged, then the first sentence of the
    tooltip. */
class StatusHelp : public juce::MouseListener
{
public:
    StatusHelp (BottomPanel& panelToFeed, juce::Component& editorRoot) : panel (panelToFeed), root (editorRoot) {}

    /** Optional mirror target (used by the dedicated Drummer workspace) and optional component whose own tooltip shouldn't overwrite status. */
    std::function<void (const juce::String&)> onHelp;
    juce::Component* suppressTarget = nullptr;

    /** The help for component `c` at `rootPos` (the editor's coordinates), walking up its parents to the editor. Public for the
        snapshot tool. */
    juce::String helpFor (juce::Component* c, juce::Point<int> rootPos, bool dragging) const;

    void mouseEnter (const juce::MouseEvent& e) override { update (e, false); }
    void mouseMove (const juce::MouseEvent& e) override { update (e, false); }
    void mouseDrag (const juce::MouseEvent& e) override { update (e, true); }
    void mouseUp (const juce::MouseEvent& e) override { update (e, false); }
    void mouseExit (const juce::MouseEvent&) override
    {
        panel.setHelp ({});
        if (onHelp)
            onHelp ({});
    }

private:
    void update (const juce::MouseEvent&, bool dragging);

    BottomPanel& panel;
    juce::Component& root;
};
