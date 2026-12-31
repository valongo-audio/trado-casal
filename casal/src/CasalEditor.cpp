#include "CasalOctaveControl.h"
#include "CasalEditor.h"
#include "CasalSongView.h"
#include "PartRepeat.h"
#include "CasalPinnedVoice.h"
#include "TopBarLayout.h"
#include "SongFacets.h"
#include "CasalChords.h"
#include "CasalFieldList.h"
#include "CasalChordName.h"
#include "CasalTies.h"
#include "CasalWindowSize.h"
#include "CasalUserSave.h"
#include "CasalExplore.h"
#include "ValongoJucePaths.h"

#include <map>

using namespace casal;
using namespace casal::ui;

namespace
{
constexpr int kMinHeight = 620, kMaxAutoHeight = 800, kScrollBar = 12;
constexpr int kTop = 40;
constexpr int kTransportWidth = 248; // transport and MIDI output, in the header of Live phrase
constexpr int kSongInfoWidth = 236; // the song's name, key and tempo between the song buttons and Compose | Lanes
constexpr int kLaneHeaderHeight = 28, kLaneRulerHeight = 18, kCompactHeight = 32, kLanesPanelHeight = 184;
constexpr int kLaneHeights[kLanes] = { 40, 72, 40, 72, kCompactHeight, kCompactHeight, kCompactHeight, kCompactHeight,
                                       kCompactHeight, kCompactHeight, kCompactHeight, kCompactHeight, kCompactHeight, kCompactHeight, 40, 40, 40 };
const char* const kRateNames[kNumRates] = { "1/4", "1/8", "1/16", "1/32", "1/8 triplet", "1/16 triplet" };
} // namespace

static juce::Colour trackRoleColour (casal::roles::TrackRole role) noexcept;

void CasalEditor::styleSlider (juce::Slider& s, juce::String prefix, juce::String suffix, double lo, double hi)
{
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (lo, hi, 1.0);
    s.setTextBoxIsEditable (false);
    s.textFromValueFunction = [prefix, suffix] (double v) { return prefix + juce::String ((int) v) + suffix; };
    addAndMakeVisible (s);
}

namespace
{
// The interface zoom, as in Trado: the last one chosen is the default of the next instance. Not part of the song or the state.
juce::File zoomFile()
{
    return valongo::userDataDirectory().getChildFile ("Casal").getChildFile ("Zoom.xml");
}

int loadZoom()
{
    const auto file = zoomFile();
    if (! file.existsAsFile() || file.getSize() > 4096)
        return 100;
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName ("CASALZOOM") || xml->getIntAttribute ("version") != 1)
        return 100;
    const int percent = xml->getIntAttribute ("percent");
    return percent == 125 || percent == 150 ? percent : 100;
}

void saveZoom (int percent)
{
    juce::XmlElement root ("CASALZOOM");
    root.setAttribute ("version", 1);
    root.setAttribute ("percent", percent);
    const auto file = zoomFile();
    if (file.getParentDirectory().createDirectory())
        file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine())); // a failure only loses the default of the next instance
}

// View preference (Compose | Lanes, C118): UI-only, never stored in XML state or.casalsong.
juce::File viewPrefFile()
{
    return valongo::userDataDirectory().getChildFile ("Casal").getChildFile ("View.xml");
}

bool loadComposePref()
{
    const auto file = viewPrefFile();
    if (! file.existsAsFile() || file.getSize() > 4096)
        return true; // first open: Compose, until the user switches
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName ("CASALVIEW") || xml->getIntAttribute ("version") != 1)
        return true;
    return xml->getStringAttribute ("mode") != "lanes";
}

void saveComposePref (bool compose)
{
    juce::XmlElement root ("CASALVIEW");
    root.setAttribute ("version", 1);
    root.setAttribute ("mode", compose ? "compose" : "lanes");
    const auto file = viewPrefFile();
    if (file.getParentDirectory().createDirectory())
        file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}
}

// The Synth profile selector: 1 = Generic, 2.. = the table's profiles in order, kSynthMissingId = the state's profile that the table no longer has.
namespace
{
constexpr int kSynthMissingId = 1000;

// The id the state points at when the table does not have it (a user profile that was deleted), or "".
std::string missingSynthProfile (const casal::PatternBank& bank, const casal::synth::Table& table)
{
    const auto& id = bank.getSynthProfile();
    return ! id.empty() && table.find (id) == nullptr ? id : std::string();
}

int synthProfileItemId (const casal::PatternBank& bank, const casal::synth::Table& table)
{
    const auto& id = bank.getSynthProfile();
    if (id.empty())
        return 1;
    for (size_t i = 0; i < table.profiles.size(); ++i)
        if (table.profiles[i].id == id)
            return 2 + (int) i;
    return kSynthMissingId;
}
} // namespace

CasalEditor::CasalEditor (CasalProcessor& p)
    : AudioProcessorEditor (p), casalProcessor (p), bank (p.getBank()), songBase (p.songBase),
      syncedChords (p.syncedChords), syncedKeys (p.syncedKeys), syncedTime (p.syncedTime), diskChanged (p.diskChanged), renameFrom (p.renameFrom),
      progressionFilter (p.browserViews[casal::browserviews::progressions]), styleFilter (p.browserViews[casal::browserviews::styles]),
      songFilter (p.browserViews[casal::browserviews::songs])
{
    // The shared windows and widgets (the sliders, the pad, the buttons of the windows) draw in Casal's colours: its blue, not the amber that
    // Trado uses, so the whole plugin keeps one range of colours. The amber stays for locks, CC and Velocity.
    trado::ui::palette() = { bg, panel, cell, ink, dim, rhythm };

    zoomBox.addItem ("100 %", 100);
    zoomBox.addItem ("125 %", 125);
    zoomBox.addItem ("150 %", 150);
    zoomBox.setSelectedId (loadZoom(), juce::dontSendNotification);
    zoomBox.setTooltip ("How big the whole interface is drawn. The window grows or shrinks with it (not part of the song)");
    zoomBox.onChange = [this] { saveZoom (zoomBox.getSelectedId()); setScaleFactor ((float) zoomBox.getSelectedId() / 100.0f); };
    addChildComponent (zoomBox);
    setScaleFactor ((float) zoomBox.getSelectedId() / 100.0f); // before the first setSize: the host window follows

    setLookAndFeel (&look);

    // The Harmony block: one component, that both views place.
    harmony = std::make_unique<HarmonyBlock> (bank);
    harmony->onKeyStep = [this] (int d) { changeKey (steppedKey (keyOf (pattern().snapshot()), d)); };
    harmony->onKeyOpen = [this] { openBrowser (BrowserKind::Key); };
    harmony->onKeyScope = [this] (bool wholeSong) { setKeyScope (wholeSong); };
    harmony->onKeyNote = [this] (int pc) { casalProcessor.auditionNote (kBaseNote + pc); };
    harmony->onAudition = [this] (int degree, int quality, int before) { casalProcessor.auditionChord (degree, quality, before); };
    harmony->onSilence = [this] { casalProcessor.stopAudition(); };
    harmony->onProgressionStep = [this] (int d) { stepProgression (d); };
    harmony->onProgressionOpen = [this] { openBrowser (BrowserKind::Progression); };
    harmony->onProgressionSave = [this] { saveProgressionDialog(); };
    harmony->onCapture = [this] (bool on) { setCapture (on); };
    harmony->onFromMidi = [this] { detectChordsDialog(); };
    harmony->onBind = [this] (bool on)
    {
        bank.setBindOn (on);
        if (on)
        {
            bank.setTransposeOn (false);
            bank.setFollowOn (false);
        }
        refreshControls();
    };
    harmony->onOwnChords = [this] { toggleOwnChords(); };
    harmony->onTypeOpen = [this] { openBrowser (BrowserKind::Shape); };
    harmony->onLengthOpen = [this] { openBrowser (BrowserKind::Length); };
    harmony->onChordTypeOpen = [this] (int cell) { openBrowser (BrowserKind::ChordType, cell); };
    harmony->onChordLengthOpen = [this] (int cell) { openBrowser (BrowserKind::ChordLength, cell); };
    harmony->onChanged = [this] { updateProgressionButton(); repaint(); };
    harmony->onLayoutChanged = [this] { layoutAfterHarmony(); };
    harmony->onCards = [this] (const std::vector<casal::palette::Card>& cards) // what the white keys of MIDI Bind play
    {
        std::array<casal::BindPad, casal::kMaxBindPads> pads {};
        const int count = std::min ((int) cards.size(), casal::kMaxBindPads);
        for (int i = 0; i < count; ++i)
            pads[(size_t) i] = { (uint8_t) cards[(size_t) i].degree, (uint8_t) cards[(size_t) i].quality, true };
        casalProcessor.setMidiBindPads (pads.data(), count);
    };
    harmony->setKeyScope (casalProcessor.editorKeyWholeSong.load());
    addAndMakeVisible (*harmony);

    // Compose | Lanes view toggle: UI-only preference. New song enters Compose with the Palette open.
    const int savedView = casalProcessor.editorViewMode.load (std::memory_order_relaxed);
    composeView = (savedView < 0) ? loadComposePref() : (savedView == 0);
    viewToggle.setChosen (composeView ? 0 : 1);
    viewToggle.setTooltip ("Compose: focused workspace with Chord Palette, Voice, Clock and large Generate pad. Lanes: full 14-lane polyrhythmic sequencer.");
    viewToggle.onChoose = [this] (int index) { setComposeView (index == 0, true); };
    addAndMakeVisible (viewToggle);

    openLanesButton.setButtonText (juce::String::fromUTF8 ("Edit in Lanes \xe2\x86\x92"));
    openLanesButton.setColour (juce::TextButton::buttonColourId, cell);
    openLanesButton.setColour (juce::TextButton::textColourOffId, rhythm);
    openLanesButton.setTooltip ("Switch to Lanes view to sculpt individual steps and optional modulation lanes.");
    openLanesButton.onClick = [this] { setComposeView (false, true); };
    openLanesButton.setVisible (composeView);
    addChildComponent (openLanesButton);

    styleFilter.facets.erase ("Role"); // discard the retired, hidden facet in existing instances too

    addChildComponent (transportPill);

    inspectorTabs.onSelect = [this] (casal::ui::ComposeTab tab) { selectComposeTab (tab); };
    addChildComponent (inspectorTabs);

    composeCycleCard.onClick = [this] { openCycleWindow(); };
    addChildComponent (composeCycleCard);

    composeSynthProfileBox.setTooltip ("The synth behind this instance. Picking one sets Slide mode and Pitch bend range to what that synth expects and names its controllers in the CC lanes.");
    composeSynthProfileBox.onChange = [this]
    {
        const int id = composeSynthProfileBox.getSelectedId();
        if (id == kSynthMissingId)
            return;
        const auto profileId = id == 1 || id - 2 >= (int) synthTable.profiles.size() ? std::string() : synthTable.profiles[(size_t) (id - 2)].id;
        if (casal::synth::choose (bank, synthTable, profileId) && casalProcessor.keepBrowserViews)
            casal::synth::saveLastChoice (casal::synth::lastChoiceFile(), profileId);
        refreshControls();
        repaint (inspectorBox);
    };
    addChildComponent (composeSynthProfileBox);

    for (int i = 0; i < kCcLanes; ++i)
    {
        const int lane = Cc1 + i;
        ccRows[(size_t) i] = std::make_unique<casal::ui::ComposeCcRow> (bank, lane);
        ccRows[(size_t) i]->onToggle = [this, lane] (bool on)
        {
            casalProcessor.setLaneOnFromEditor (lane, on);
            applyLaneVisibility();
            updateComposeStatus();
        };
        ccRows[(size_t) i]->onOpenMenu = [this, lane, i] { showComposeCcMenu (lane, *ccRows[(size_t) i]); };
        ccRows[(size_t) i]->onEdited = [this] { updateComposeStatus(); };
        addChildComponent (*ccRows[(size_t) i]);
    }

    saveStyleButton.setButtonText ("Save as style...");
    saveStyleButton.setTooltip ("Save the current pattern and voice as a reusable style in your data folder.");
    saveStyleButton.onClick = [this] { saveStyleDialog(); };
    addAndMakeVisible (saveStyleButton);

    laneViewport.setViewedComponent (&laneHolder, false);
    laneViewport.setScrollBarsShown (true, false);
    laneViewport.getVerticalScrollBar().setAutoHide (false);
    laneViewport.setScrollBarThickness (kScrollBar - 2);
    laneViewport.setSingleStepSizes (0, 40);
    addAndMakeVisible (laneViewport);
    foldPanels.setTooltip ("Fold or open Style, Voice and Groove");
    foldPanels.onClick = [this]
    {
        lanesFolded = ! lanesPanelIsFolded();
        resized();
        repaint();
    };
    addChildComponent (foldPanels);
    foldedVoice.onClick = foldedGroove.onClick = [this] { lanesFolded = false; resized(); repaint(); };
    addChildComponent (foldedVoice);
    addChildComponent (foldedGroove);

    struct Def { int lane; const char* name; const char* sub; juce::Colour col; };
    const Def defs[kLanes] = { { Gate, "Gate", "on / off", rhythm }, { PitchA, "Pitch A", "scale degree", melodyA },
                               { ProbAB, "Prob A/B", "chance of B", melodyB }, { PitchB, "Pitch B", "scale degree", melodyB },
                               { Hold, "Hold", "tie to next step", rhythm }, { Slide, "Slide", "glide to the next note", rhythm }, { Length, "Length", "% of the step", rhythm },
                               { Ratchet, "Ratchet", "repeats 1-8", rhythm }, { Chance, "Chance", "% it plays", rhythm },
                               { Octave, "Octave", "-2 .. +2", melodyA }, { Transpose, "Transpose", "-24 .. +24 st", melodyA },
                               { Velocity, "Velocity", "1-127", accent }, { Offset, "Offset", "-63 .. +63 ms", rhythm }, { Bend, "Pitch bend", "-range .. +range", melodyB },
                               { Cc1, "CC 1", "controller", melodyB }, { Cc2, "CC 2", "controller", melodyB }, { Cc3, "CC 3", "controller", melodyB } };
    for (auto& d : defs)
    {
        lanes[(size_t) d.lane] = std::make_unique<LaneView> (bank, d.lane, d.name, d.sub, d.col,
                                                             [this, lane = d.lane]
                                                             {
                                                                 randomizeLane (pattern(), lane, rng);
                                                                 keepTiesAfterRoll (pattern(), lane);
                                                                 repaint();
                                                             });
        laneHolder.addAndMakeVisible (*lanes[(size_t) d.lane]);
        lanes[(size_t) d.lane]->setProfileSource ([this] { return casal::synth::active (bank, synthTable); }); // the CC headers and menu use its names
        if (d.lane == PitchA || d.lane == PitchB)
            lanes[(size_t) d.lane]->noteName = [this] (int lane, int value, long long step)
            {
                // The note a pitch lane's value plays: a degree of the scale, or a note of the chord of that step (the first chord when stopped).
                auto& p = pattern();
                const int pitch = p.getPitchMode (lane) == PitchChord ? chordNote (chordAtStep (p, library->shapes, std::max<long long> (step, 0)), value)
                                                                      : noteFor (p.getRoot(), p.getMode(), value);
                return juce::String (pitchClassName (pitch, prefersFlats (p.getRoot(), p.getMode())));
            };

        if (! isFixedLane (d.lane))
        {
            auto& chip = chips[(size_t) d.lane];
            chip.setButtonText (d.name);
            chip.setClickingTogglesState (true);
            chip.setColour (juce::TextButton::buttonOnColourId, d.col);
            chip.getProperties().set ("laneChip", true);
            chip.getProperties().set ("compactLaneChip", true);
            chip.setTooltip (juce::String ("Show or hide the ") + d.name + " lane. A hidden lane is not played: it has its neutral value.");
            chip.onClick = [this, lane = d.lane]
            {
                casalProcessor.setLaneOnFromEditor (lane, chips[(size_t) lane].getToggleState());
                applyLaneVisibility();
            };
            addAndMakeVisible (chip);
        }
    }

    shownLoads = casalProcessor.getStateLoads();
    shownLivePatches = casalProcessor.getLivePatchWrites();
    shownNoticeSerial = casalProcessor.getLiveNotice().serial;
    gestureWatch.onDown = [this]
    {
        if (casalProcessor.getLiveNotice().state != casal::live::Notice::none)
        {
            casalProcessor.dismissLiveNotice();
            repaint (songInfoBox);
        }
    };
    addMouseListener (&gestureWatch, true);
    shownGeneratorWrites = casalProcessor.getGeneratorWriteCount();
    // The song bar: one block per part, the track this instance plays, "+ Part" and the expand button. It replaces the Band Strip,
    // the numeric part selector and the Parts window.
    {
        const auto colours = songBarColours();
        songBar.setColours (colours);
        songBar.setMinBlockWidth (60.0f);
        songBar.onSelect = [this] (int slot)
        {
            casalProcessor.selectPart (slot); // in Play it waits for its bar line; with Link it publishes
            onActivePatternChanged();
            refreshSongView();
        };
        songBar.onRename = [this] (int slot) { renamePartDialog (slot); };
        songBar.onContext = [this] (int slot) { showPartContextMenu (slot, {}); };
        songBar.onMove = [this] (int from, int to)
        {
            for (int at = from; at != to; at += (to > from ? 1 : -1))
                movePartInSong (at, to > from ? 1 : -1);
        };
        songBar.onAdd = [this] { showAddPartMenu ({}); };
        songBar.onTrack = [this] { showTrackMenu(); };
        songBar.onExpand = [this] { openSongView(); };
        addAndMakeVisible (songBar);
    }

    reloadButton.setTooltip ("The song file changed on disk (another instance saved): load it again. Unsaved changes of this song are discarded (it asks first).");
    reloadButton.onClick = [this] { reloadSong(); };
    reloadButton.setColour (juce::TextButton::buttonColourId, accent.withAlpha (0.25f));
    reloadButton.setColour (juce::TextButton::textColourOffId, accent);
    addChildComponent (reloadButton);

    sync.setColours ({ cell, accent, ink, dim });
    midiHandle.setColours ({ cell, accent, ink, dim });
    sync.setTooltip ("Sync: on, Casal plays when the host plays. Off, it stays silent on Play so the MIDI recorded in the host plays alone. "
                     "Beside it, the host's tempo (dimmed while the host is not calling the plugin: Studio Pro stops calling an FX with the transport stopped).");
    sync.onClick = [this] { casalProcessor.setSyncFromEditor (sync.getToggleState()); };
    addAndMakeVisible (sync);

    linkButton.setTooltip ("Link: on, the Casal instances that have it on follow each other: loading a song or changing part in one does it in the others "
                     "(while playing, on the next bar line). Shows live Link peer count when peers are active. Saved with the project.");
    linkButton.onClick = [this]
    {
        bank.setLinkOn (linkButton.getToggleState());
        casalProcessor.refreshPeerHeartbeat();
        updateSongBar();
    };
    addAndMakeVisible (linkButton);

    clockModeButton.setTooltip ("Clock mode (instance setting, saved with the project, C106): "
                                "Host follows the DAW position and loop. "
                                "Free runs its own counter across DAW loop wraps so longer chord cycles finish, restarting at chord 1 on Stop -> Play and resyncing on manual seek.");
    clockModeButton.onClick = [this]
    {
        bank.setClockMode (clockModeButton.isFree() ? ClockFree : ClockHost);
        updateLoopWarning();
    };
    addAndMakeVisible (clockModeButton);

    loopWarnButton.onClick = [this]
    {
        bank.setClockMode (ClockFree);
        clockModeButton.setFree (true);
        updateLoopWarning();
    };
    addChildComponent (loopWarnButton);

    for (int i = 0; i < 12; ++i) root.addItem (tonicName (i), i + 1);
    for (int i = 0; i < kNumModes; ++i) mode.addItem (scaleDef (i).name, i + 1);
    for (int i = 0; i < kNumRates; ++i) // the rate as chips: a step is this long (T = triplet)
    {
        auto& chip = rateChips[(size_t) i];
        chip.setButtonText (preset::kRates[i]);
        chip.setClickingTogglesState (true);
        chip.setRadioGroupId (11);
        chip.setColour (juce::TextButton::buttonOnColourId, rhythm);
        chip.setColour (juce::TextButton::textColourOnId, bg);
        chip.setTooltip (juce::String (kRateNames[i]) + ": how long a step is. T = triplet. The Gate and the lanes run at this rate.");
        chip.onClick = [this, i] { casalProcessor.setRateFromEditor (i); };
        addAndMakeVisible (chip);
    }
    // Tonic and scale are one selector, "C · Natural minor" (12 x 34): root and mode stay as its hidden models.
    root.onChange = [this] { pattern().setRoot (root.getSelectedId() - 1); updateSelectors(); };
    mode.onChange = [this] { pattern().setMode (mode.getSelectedId() - 1); updateSelectors(); };
    // Voice strip (docs/CASAL.md §4 bis): the chord voice and what shapes it. All names come from the data tables.
    const char* const playAsNames[3] = { "Chords", "Arpeggio", "Notes" };
    const char* const playAsTips[3] = {
        "Chords: every step plays the whole chord of the chord row, with the voicing.",
        "Arpeggio: one note per step, taken from the chord that is playing (it follows the chord row).",
        "Notes: one note per step, a degree of the scale (it ignores the chord row)." };
    for (int i = 0; i < 3; ++i)
    {
        auto& chip = playAsChips[(size_t) i];
        chip.setButtonText (playAsNames[i]);
        chip.setTooltip (playAsTips[i]);
        chip.setClickingTogglesState (true);
        chip.setRadioGroupId (12);
        chip.setColour (juce::TextButton::buttonOnColourId, rhythm);
        chip.setColour (juce::TextButton::textColourOnId, bg);
        chip.onClick = [this, i] { setPlayAs (pattern(), i); updateVoiceEnabled(); refreshControls(); updateSongBar(); repaint (inspectorBox); };
        addAndMakeVisible (chip);
    }
    voicingSel.setHelp ("How the chord is spread over its notes (a list of chord note indices in voicings.json). Click to choose from the list.");
    voicing.onChange = [this] { pattern().editVoice ([id = voicing.getSelectedId() - 1] (casal::VoiceLock& v) { v.voicing = id; }); updateSelectors(); };
    registerStrip.setTooltip ("Where the notes sit: Chords moves the whole chord by octaves to fit inside the band, Notes and Arpeggio fold each note into it (C3 = middle C). The default band (C2-C4) leaves single notes as written; move it and it starts to act. Drag an end to change the lowest or the highest note, the middle to move both.");
    registerStrip.onChange = [this] (int low, int high) { pattern().editVoice ([low, high] (casal::VoiceLock& v) { v.registerLow = low; v.registerHigh = high; }); };
    addAndMakeVisible (registerStrip);
    const auto octaveTip = "Instance transpose after Range, in octave steps. Intermediate semitones from host automation are retained.";
    for (auto* button : { &octaveDown, &octaveUp }) { button->setTooltip (octaveTip); addAndMakeVisible (*button); }
    octaveValue.setJustificationType (juce::Justification::centred);
    octaveValue.setFont (juce::FontOptions (11.0f));
    octaveValue.setTooltip (octaveTip);
    addAndMakeVisible (octaveValue);
    const auto changeOctave = [this] (int direction)
    {
        const int current = bank.getHostTranspose();
        if (casal::octave::canStep (current, direction))
            casalProcessor.setHostTransposeFromEditor (casal::octave::step (current, direction));
        updateOctaveControl();
    };
    octaveDown.onClick = [changeOctave] { changeOctave (-1); };
    octaveUp.onClick = [changeOctave] { changeOctave (1); };
    voiceLeading.setTooltip ("Smooth: each chord takes the inversion closest to the one before (most common notes, least movement, lowest bass); "
                             "the pitch lanes are not used. Off: the pitch lane is the inversion (voice leading).");
    voiceLeading.setColour (juce::ToggleButton::textColourId, ink);
    voiceLeading.setColour (juce::ToggleButton::tickColourId, rhythm);
    voiceLeading.onClick = [this] { pattern().editVoice ([on = voiceLeading.getToggleState()] (casal::VoiceLock& v) { v.voiceLeading = on; }); };
    strumSel.setHelp ("Spreads the notes of the chord in time: the order and the delays come from strums.json. Click to choose from the list.");
    strum.onChange = [this] { casalProcessor.setStrumFromEditor (strum.getSelectedId() - 1); updateSelectors(); };
    passingSel.setHelp ("In the last steps of each chord another chord is played, built from the next one (passing.json). Click to choose from the list.");
    passing.onChange = [this] { pattern().editVoice ([id = passing.getSelectedId() - 1] (casal::VoiceLock& v) { v.passing = id; }); updateSelectors(); };
    bindSelector (voicingSel, voicing, BrowserKind::Voicing);
    bindSelector (strumSel, strum, BrowserKind::Strum);
    bindSelector (passingSel, passing, BrowserKind::Passing);
    for (auto* c : { &voicingSel, &strumSel, &passingSel }) addAndMakeVisible (*c);
    addAndMakeVisible (voiceLeading);
    voiceLockButton.onClick = [this]
    {
        juce::PopupMenu menu;
        const char* labels[] = { "Per part", "All parts", "Pinned" };
        for (int i = 0; i < 3; ++i)
            menu.addItem (i + 1, labels[i], true, (int) bank.lockState() == i);
        trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetComponent (&voiceLockButton),
                                             [safe = juce::Component::SafePointer<CasalEditor> (this)] (int choice)
                                             {
                                                 if (safe == nullptr || choice < 1 || choice > 3) return;
                                                 casal::ui::setVoiceScope (safe->bank, (PatternBank::LockState) (choice - 1));
                                                 safe->refreshControls();
                                                 safe->repaint();
                                             });
    };
    addAndMakeVisible (voiceLockButton);
    velocityLaneButton.setColour (juce::TextButton::textColourOffId, rhythm);
    velocityLaneButton.setTooltip ("Velocity is controlled by its lane. Open that lane in Lanes.");
    velocityLaneButton.onClick = [this]
    {
        setComposeView (false, true);
        laneViewport.setViewPosition (0, lanes[(size_t) Velocity]->getY());
    };
    addChildComponent (velocityLaneButton);

    // MIDI panel: pattern recall and live transpose from input notes.
    const auto noteName = [] (int n) { return juce::String (noteNameBase (n)) + juce::String (noteOctave (n)); };
    recallMode.addItem ("Recall off", RecallOff + 1);
    recallMode.addItem ("Recall now", RecallImmediate + 1);
    recallMode.addItem ("Recall next step", RecallNextStep + 1);
    recallMode.addItem ("Recall next bar", RecallNextBar + 1);
    recallMode.setTooltip ("The 32 input notes pick the part. When the change happens: right away, at the next step or at the next bar.");
    recallMode.onChange = [this] { bank.setRecallMode (recallMode.getSelectedId() - 1); };
    for (int n = 0; n <= 127 - (kRecallNotes - 1); ++n)
        recallNote.addItem ("Notes " + noteName (n) + " - " + noteName (n + kRecallNotes - 1), n + 1);
    recallNote.setTooltip ("The 32 notes that pick part 1 to 32 (C3 = 60). The notes Casal uses are consumed: they do not reach the output.");
    recallNote.onChange = [this] { bank.setRecallNote (recallNote.getSelectedId() - 1); };
    for (int n = 0; n <= 127; ++n)
    {
        transposeLow.addItem (noteName (n), n + 1);
        transposeHigh.addItem (noteName (n), n + 1);
    }
    transposeLow.setTooltip ("Lowest note that transposes. The middle of the range is zero and the last note played stays.");
    transposeHigh.setTooltip ("Highest note that transposes (at most 24 semitones from the middle).");
    transposeLow.onChange  = [this] { bank.setTransposeRange (transposeLow.getSelectedId() - 1, bank.getTransposeHigh()); refreshControls(); };
    transposeHigh.onChange = [this] { bank.setTransposeRange (bank.getTransposeLow(), transposeHigh.getSelectedId() - 1); refreshControls(); };
    inputMode.addItem ("Input off", 1);
    inputMode.addItem ("Transpose", 2);
    inputMode.addItem ("Chord follow", 3);
    inputMode.addItem ("MIDI Bind", 4);
    inputMode.setTooltip ("What the input keys do. Transpose: the last note transposes. Chord follow: held notes are the chord. "
                          "MIDI Bind: white keys starting at C2 trigger the Chord Palette pads with 1 finger.");
    inputMode.onChange = [this]
    {
        const int id = inputMode.getSelectedId();
        const bool bind = (id == 4);
        bank.setBindOn (bind);
        bank.setTransposeOn (! bind && id >= 2);
        bank.setFollowOn (! bind && id == 3);
    };
    advance.addItem ("Advance: Clock", AdvClock + 1);
    advance.addItem ("Advance: MIDI notes", AdvMidi + 1);
    advance.addItem ("Advance: Reset notes", AdvReset + 1);
    advance.setTooltip ("What moves the steps. Clock: the host's. MIDI notes: the clock plays nothing and every note you play plays the next step, "
                        "so the rhythm is yours (swing and Hold do not apply). Reset notes: the clock runs and a note sends the sequence back to its "
                        "first step at the next step. The notes of the recall and transpose ranges keep their jobs; the other notes are consumed "
                        "in these two modes.");
    advance.onChange = [this] { bank.setAdvMode (advance.getSelectedId() - 1); };
    addAndMakeVisible (advance);
    for (auto* c : { &recallMode, &recallNote, &transposeLow, &transposeHigh }) addAndMakeVisible (*c);
    addAndMakeVisible (inputMode);

    styleSlider (swing, "", " %", 50, 75);        // the labels are drawn beside them
    styleSlider (velocity, "", "", 1, 127);
    for (int c = 1; c <= 16; ++c)
        channelBox.addItem (juce::String (c), c); // the MIDI output channel, a combo as in Trado's settings
    styleSlider (humanTime, "", " ms", 0, kMaxHumanizeTime);
    styleSlider (humanVelocity, juce::String::fromUTF8 ("\xc2\xb1"), "", 0, kMaxHumanizeVelocity);
    styleSlider (trackOffset, "", " ms", -kMaxOffsetMs, kMaxOffsetMs);
    humanTime.setDoubleClickReturnValue (true, 0.0);
    humanVelocity.setDoubleClickReturnValue (true, 0.0);
    trackOffset.setDoubleClickReturnValue (true, 0.0);
    humanTime.setTooltip ("Humanize timing: each step is late by 0 to this many ms, a different amount each time but the same in every pass. It never goes ahead of the grid. 0 = off. Double-click: 0.");
    humanVelocity.setTooltip ("Humanize velocity: each note's velocity moves up or down by up to this much, repeatably. 0 = off. Double-click: 0.");
    trackOffset.setTooltip ("Moves every note of this instance, in every part, from -63 ms (ahead) to +63 ms (behind). To line Casal up with a drum track or to make up a delay. It is not saved in the song or in the .mid.");
    for (auto* s : { &swing, &velocity, &trackOffset }) // the sliders of Trado's Groove window
        trado::ui::styleValueSlider (*s);
    trado::ui::styleValueSlider (humanTime, 46);       // the two Humanize sliders share a row: a narrower value box
    trado::ui::styleValueSlider (humanVelocity, 46);
    swing.onValueChange    = [this] { casalProcessor.setSwingFromEditor ((int) swing.getValue()); };
    humanTime.onValueChange     = [this] { casalProcessor.setHumanizeTimingFromEditor ((int) humanTime.getValue()); };
    humanVelocity.onValueChange = [this] { casalProcessor.setHumanizeVelocityFromEditor ((int) humanVelocity.getValue()); };
    trackOffset.onValueChange   = [this] { bank.setTrackOffset ((int) trackOffset.getValue()); };
    synthProfileBox.setTooltip ("The synth behind this instance. Picking one sets Slide mode and Pitch bend range to what that synth expects (once: you can change them after) and names its controllers in the CC lanes. It adds no CC lane and changes none: you choose the number of each lane. Generic: no profile, nothing changes.");
    synthProfileBox.onChange = [this]
    {
        const int id = synthProfileBox.getSelectedId();
        if (id == kSynthMissingId)
            return; // the saved profile the table no longer has: it stays until another is picked
        const auto profileId = id == 1 || id - 2 >= (int) synthTable.profiles.size() ? std::string() : synthTable.profiles[(size_t) (id - 2)].id;
        if (casal::synth::choose (bank, synthTable, profileId) && casalProcessor.keepBrowserViews) // a plugin instance only
            casal::synth::saveLastChoice (casal::synth::lastChoiceFile(), profileId); // a failure only loses it for the next instance
        refreshControls();
    };
    addAndMakeVisible (synthProfileBox);
    fillSynthProfileBox();
    for (int semitones : { 1, 2, 3, 5, 7, 12, 24 })
        bendRange.addItem (juce::String::fromUTF8 ("\xc2\xb1") + juce::String (semitones) + (semitones == 1 ? " semitone" : " semitones"), semitones);
    bendRange.setTooltip ("The pitch bend range your synth uses (most synths: 2, the General MIDI default). The Slide lane bends by the distance between two notes, so it only reaches the next note if the synth's range covers it.");
    bendRange.onChange = [this] { bank.setBendRange (bendRange.getSelectedId()); };
    addAndMakeVisible (bendRange);
    slideMode.addItem ("Pitch bend (any synth)", 1);
    slideMode.addItem ("Portamento (CC 65 and CC 5)", 2);
    slideMode.setTooltip ("How the Slide lane glides. Pitch bend: Casal sweeps the pitch bend to the next note, which any synth follows if its bend range is the one in Settings. Portamento: Casal turns the synth's own portamento on with CC 65 (and sets its time with CC 5) and the synth does the glide: no range to match, but the synth has to answer to those controllers.");
    slideMode.onChange = [this] { bank.setSlideMode (slideMode.getSelectedId() - 1); };
    addAndMakeVisible (slideMode);
    styleSlider (portaTime, "", "", 0, 127);
    trado::ui::styleValueSlider (portaTime);
    portaTime.setDoubleClickReturnValue (true, 40.0);
    portaTime.setTooltip ("The portamento time Slide sends with CC 5 in portamento mode (0 to 127; double-click: 40)");
    portaTime.onValueChange = [this] { bank.setPortaTime ((int) portaTime.getValue()); };    velocity.onValueChange = [this] { pattern().setVelocity ((int) velocity.getValue()); };
    channelBox.onChange = [this] { for (int i = 0; i < kPatterns; ++i) bank.slot (i).setChannel (channelBox.getSelectedId()); }; // the instance's, for every part

    randomAll.setButtonText ("Randomize");
    randomAll.setTooltip ("Randomize the visible lanes with the musical rules: strong steps on chord tones, weak steps as neighbour notes. The key, the chords and the locked cells are never touched.");
    randomAll.onClick = [this] { randomizeAll(); };
    // File menu and MIDI handle in the title bar, as in Trado: Save, Load and Export are in the menu; the handle drags the.mid out.
    fileButton.setTooltip ("File menu: save or load the 32 parts as a song file, import one from the clipboard, save the Chord lane as a progression or the part as a style, and export this part as a .mid");
    fileButton.onClick = [this] { fileMenu(); };
    midiHandle.setTooltip ("Export MIDI using each part's real bars: drag Part or Song to the DAW, click to save, or click the arrow for more options.");
    midiHandle.onClickPart = [this] { exportMidiDialog(); };
    midiHandle.onDragPart = [this] { dragMidiToHost(); };
    midiHandle.onClickSong = [this] { exportSongMidiDialog (false); };
    midiHandle.onDragSong = [this] { dragSongMidiToHost(); };
    midiHandle.onMenu = [this] { trado::ui::menus::show (buildExportMenu(), *this, juce::PopupMenu::Options().withTargetComponent (&midiHandle)); };
    addAndMakeVisible (fileButton);
    addAndMakeVisible (midiHandle);
    // Randomize all lanes is in the File menu now; the button only holds its action.

    // Generate panel: the styles come from styles.json; the pad is density (X) and tension (Y).
    // The style is chosen in the browser, like Trado's Style button: styleBox is only the model (the items and the selection); the button shows its name.
    styleBox.onChange = [this]
    {
        // Choosing a style is the only moment it suggests swing, humanize, register and chord mode: Reroll and the pad regenerate without reapplying them.
        const int chosen = styleBox.getSelectedId() - 1;
        const bool changed = chosen >= 0 && chosen < library->styles.size() && bank.recipe (bank.getActive()).style != library->styles.names.id[(size_t) chosen];
        updateStyleButton();
        generateNow();
        if (changed && library->styles.items[(size_t) chosen].suggested.any())
        {
            auto s = pattern().snapshot();
            applySuggested (s, library->styles.items[(size_t) chosen]);
            pattern().load (s);
            refreshControls();
        }
    };
    pad.onBegin = [this] { casalProcessor.beginPadHostGesture(); };
    pad.onMovePos = [this] (trado::ui::PadPos pos)
    {
        casalProcessor.movePadHostGesture ((int) std::lround (pos.x * 100.0), (int) std::lround (pos.y * 100.0));
    };
    pad.onRelease = [this]
    {
        generateNow();
        casalProcessor.movePadHostGesture (pad.getX(), pad.getY());
        casalProcessor.endPadHostGesture();
    }; // the pad edits the recipe's density and tension and records host automation
    genDice.setTooltip ("Reroll: another seed of the same style. With a recipe, the part is generated again (another variant of the style may be chosen) and Prob A/B and Chance pick other steps; "
                        "the key, the chords and the locked cells stay. Without a recipe only Prob A/B and Chance change, so what you drew is kept.");
    genDice.onClick = [this]
    {
        const auto seed = (uint32_t) rng() & 0x7fffffffu;
        if (bank.recipe (bank.getActive()).has())
            generateNow (seed);
        else
        {
            pattern().setSeed (seed);
            refreshControls();
        }
    };
    genSeedLabel.setColour (juce::Label::textColourId, dim);
    genSeedLabel.setFont (juce::FontOptions (11.0f));
    genSeedLabel.setText ({}, juce::dontSendNotification);
    for (auto* c : { (juce::Component*) &pad, (juce::Component*) &genDice,
                     (juce::Component*) &genSeedLabel })
        addAndMakeVisible (*c);

    undoButton.setTooltip ("Undo the last edit of this part (Cmd+Z). Each part has its own history; a change of key of the whole song is undone in every part");
    redoButton.setTooltip ("Redo what was undone in this part (Shift+Cmd+Z)");
    undoButton.onClick = [this] { undoPart(); };
    redoButton.onClick = [this] { redoPart(); };
    undoButton.setEnabled (false);
    redoButton.setEnabled (false);
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    setWantsKeyboardFocus (true);
    songsButton.setTooltip ("The song loaded in this instance (Presets when there is none). Click to browse the presets: complete songs with named parts, chords and a track for each instrument");
    songsButton.setStyleName ("Presets", false);
    songsButton.onClick = [this] { openBrowser (BrowserKind::Song); };
    addAndMakeVisible (songsButton);
    songPrev.setTooltip ("The previous preset of the list the Presets window shows (with its search and tags). It replaces all the parts, so it asks first when something is written");
    songNext.setTooltip ("The next preset of the list the Presets window shows (with its search and tags). It replaces all the parts, so it asks first when something is written");
    songPrev.onClick = [this] { stepSong (-1); };
    songNext.onClick = [this] { stepSong (1); };
    addAndMakeVisible (songPrev);
    addAndMakeVisible (songNext);
    styleBrowse.setTooltip ("The style of this part: a pattern (or several variants: the seed chooses one) and, optionally, the voice settings. It is part of the part's recipe, which is saved with the song. Click to browse the styles: search, tags and origin.");
    styleBrowse.onClick = [this] { openBrowser (BrowserKind::Style); };
    stylePrev.setTooltip ("The previous style of the list the style browser shows (with its search and tags). Cmd+Left");
    styleNext.setTooltip ("The next style of the list the style browser shows (with its search and tags). Cmd+Right");
    stylePrev.onClick = [this] { stepStyle (-1); };
    styleNext.onClick = [this] { stepStyle (1); };
    for (auto* b : { (juce::Component*) &styleBrowse, (juce::Component*) &stylePrev, (juce::Component*) &styleNext })
        addAndMakeVisible (*b);

    library = casalProcessor.getLibrary();
    harmony->setTable (&library->qualities);
    fillLibraryControls();
    styleBox.setSelectedId (0, juce::dontSendNotification); // empty until the part shows a recipe (syncRecipeControls)
    updateStyleButton();

    // The settings controls are borrowed by the Settings window when it opens; until then they are not in the editor.
    for (auto* c : std::initializer_list<juce::Component*> { &channelBox, &trackOffset, &synthProfileBox, &slideMode, &portaTime, &bendRange, &advance, &recallMode, &recallNote, &inputMode, &transposeLow, &transposeHigh })
        removeChildComponent (c);
    songModeToggle.setTooltip ("Loop: the part you choose plays again and again. Song: at the end of a part the next one plays, and after the last one the first. "
                               "How many bars each part lasts is its own setting (its chords, unless the song says so). Saved with the project");
    songModeToggle.onChoose = [this] (int index) { bank.setSongMode (index == 1); songModeToggle.setChosen (index); };
    followTradoToggle.setTooltip ("Follow Trado's part changes. On (with Link on), the part a Trado asks for comes in here too, and Trado leads the structure: "
                                  "Song mode does not advance by itself. Off, this instance ignores Trado and plays its own parts. Link with other Casal does not change");
    followTradoToggle.onChoose = [this] (int index) { bank.setFollowTrado (index == 1); followTradoToggle.setChosen (index); updateSongBar(); };
    settingsButton.onClick = [this] { openSettingsWindow(); };
    addAndMakeVisible (settingsButton);

    // The width and the height are the user's: 1260 to 2000 wide (1260 to start with), at least 620 high (the lanes scroll).
    setResizeLimits (casal::windowsize::kMinWidth, kMinHeight, casal::windowsize::kMaxWidth, 4000);
    setResizable (true, true);

    shownMask = -1; // force the first layout
    updateComposeVisibility();
    onActivePatternChanged();
    refreshPartNames();
    refreshTracks(); // a state restored by the host may link this instance to a song
    resetUndo();
    updateProgressionButton();
    updateComposeStatus();
    startTimerHz (30);
}

CasalEditor::~CasalEditor()
{
    removeMouseListener (&gestureWatch);
    casalProcessor.stopAudition();
    casalProcessor.setCapturing (false);
    unsavedWindow.deleteAndZero(); // its buttons act on this editor
    setLookAndFeel (nullptr);
}

// Only the rows belong to the scrolling stack; the switches and ruler are fixed.
int CasalEditor::laneContentHeight() const
{
    int h = 0;
    for (int l = 0; l < kLanes; ++l)
        if (pattern().laneOn (l))
            h += kLaneHeights[l] + 4;
    return h;
}

// The height that shows everything (what fits the lanes that are on, or the compact 2-column Compose workspace).
int CasalEditor::desiredHeight() const
{
    // Edit takes its line from what is below; the Palette makes the window grow.
    const int harmonyH = HarmonyBlock::kClosedHeight + (harmony->isPaletteOpen() ? HarmonyBlock::kPaletteHeight : 0);
    const int top = kTop + trado::ui::SongBarView::kHeightCompact + 6 + harmonyH;
    if (composeView)
        return top + 8 + 501 + 10;
    return top + 6 + kLaneHeaderHeight + kLaneRulerHeight + (hasLoopWarning ? 24 : 0) + 14 + kLanesPanelHeight + 8 + 6 + laneContentHeight();
}

// Shows the lanes that are on, syncs the chips and resizes the window to fit (a hidden lane takes no room).
void CasalEditor::applyLaneVisibility()
{
    int mask = 0;
    for (int l = 0; l < kLanes; ++l)
    {
        const bool on = pattern().laneOn (l);
        mask |= on ? 1 << l : 0;
        lanes[(size_t) l]->setVisible (on);
        if (! isFixedLane (l))
            chips[(size_t) l].setToggleState (on, juce::dontSendNotification);
    }
    const bool changed = mask != shownMask;
    shownMask = mask;
    // The window is as high as the lanes need, up to a height that fits a laptop; the rest scrolls. A height the user chose stays.
    const int fit = std::clamp (desiredHeight(), kMinHeight, kMaxAutoHeight);
    if (lastAutoHeight == 0)
    {
        const int remembered = casalProcessor.editorHeight.load();
        lastAutoHeight = fit;
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
#if CASAL_UI_SNAPSHOT
        const int override = casal::windowsize::screenWidthOverride.load();
        const int screen = override > 0 ? override : display != nullptr ? display->userArea.getWidth() : 0;
#else
        const int screen = display != nullptr ? display->userArea.getWidth() : 0;
#endif
        lastAutoWidth = casal::windowsize::startWidth (0, screen);
        setSize (casal::windowsize::startWidth (casalProcessor.editorWidth.load(), screen), remembered >= kMinHeight ? remembered : fit);
    }
    else if (changed && getHeight() == lastAutoHeight)
    {
        lastAutoHeight = fit;
        setSize (getWidth(), fit);
    }
    resized();
    repaint();
}

// The editor always shows the active pattern: after a switch (a click, a recall by MIDI or a loaded state) everything is re-read.
void CasalEditor::onActivePatternChanged()
{
    shownActive = bank.getActive();
    refreshPartNames();
    refreshControls();
    applyLaneVisibility();
    harmony->refresh();
    for (auto& l : lanes)
        l->repaint();
    repaint();
}

// The song bar's parts: a part exists when it has a name or notes or is the one shown. Called whenever a name, a part's
// notes, the structure or the active part may have changed.
void CasalEditor::refreshPartNames()
{
    const int total = totalSongParts();
    for (int i = 0; i < kPatterns; ++i)
        partShown[(size_t) i] = i < total;
    updateSongBar();
    refreshSongView();
    repaint();
}

// The part the user chose last: the one that waits for its bar line, else the one on screen. "+ Part" and Cmd+Up / Down start from it.
int CasalEditor::chosenPart()
{
    const int waiting = casalProcessor.getWaitingPart();
    return waiting >= 0 ? waiting : bank.getActive();
}

// Casal's song bar palette.
trado::ui::SongBarColours CasalEditor::songBarColours() const
{
    trado::ui::SongBarColours colours;
    colours.background = bg;
    colours.panel = panel;
    colours.cell = cell;
    colours.ink = ink;
    colours.dim = dim;
    colours.accent = accent;
    colours.second = melodyA;
    colours.kind = { juce::Colour (0xff6b7385), rhythm, melodyA, melodyB }; // neutral, verse, chorus, other
    return colours;
}

// One part as the song bar (and the expanded view) draws its block: the name, the kind from the name, the bars, any modulation key (E61.13), and the common chords (up to six).
trado::ui::SongBarPart CasalEditor::songBarPartOf (int slot) const
{
    const auto snap = bank.slot (slot).snapshot();
    trado::ui::SongBarPart part;
    const auto name = bank.partName (slot);
    part.name = name.empty() ? "Part " + juce::String (slot + 1) : juce::String::fromUTF8 (name.c_str());
    part.kind = songbar::kindFromName (part.name.toStdString());
    part.naturalBars = naturalBars (snap);
    part.bars = bank.partBars (slot) > 0 ? bank.partBars (slot) : part.naturalBars; // the part's bars in the song, else natural
    const bool flats = prefersFlats (snap.root, snap.mode);
    const int shown = std::min (snap.chordLength, 6);
    std::string chords;
    for (int c = 0; c < shown; ++c)
        chords += (c > 0 ? "  " : "") + chordLabel (library->qualities, snap.root, snap.mode, snap.chordDegree[(size_t) c], snap.chordQuality[(size_t) c],
                                                    snap.harmonize, snap.shape, flats).name;
    if (snap.chordLength > shown)
        chords += " ...";
    part.chords = juce::String::fromUTF8 (chords.c_str());

    if (totalSongParts() > 1)
    {
        const auto baseSnap = bank.slot (0).snapshot();
        if (snap.root != baseSnap.root || snap.mode != baseSnap.mode)
        {
            const juce::String modeName (scaleDef (snap.mode).name);
            part.keyBadge = juce::String (tonicName (snap.root, snap.mode)) + " "
                          + (modeName == "Natural minor" ? juce::String ("minor") : modeName.toLowerCase());
        }
    }
    return part;
}

// The parts, the track label and the Link badge. The block of a part shows its name, its bars (its `bars` in the song, E61.7, else the chord
// lane's cycle in whole bars, `naturalBars`) and the common chords.
void CasalEditor::updateSongBar()
{
    shownPeers = casalProcessor.getPeerSummary();
    linkButton.setPeerCount (bank.getLinkOn() ? shownPeers.linkedInstances : 0);

    const int total = totalSongParts();
    std::vector<trado::ui::SongBarPart> parts;
    parts.reserve ((size_t) total);
    std::string sig;
    for (int slot = 0; slot < total; ++slot)
    {
        auto part = songBarPartOf (slot);
        sig += part.name.toStdString() + "|" + std::to_string (part.bars) + "/" + std::to_string (part.naturalBars) + "|" + std::to_string ((int) part.kind) + "|" + part.keyBadge.toStdString() + "|" + part.chords.toStdString() + "\n";
        parts.push_back (std::move (part));
    }
    if (sig != shownBarSig)
    {
        shownBarSig = sig;
        songBar.setParts (std::move (parts));
        refreshSongView(); // the expanded view shows the same parts
    }

    const auto cur = currentTrackName();
    const int curPlayAs = playAsOf (pattern().getVoiceMode(), pattern().getPitchMode (PitchA));
    songBar.setTrack (juce::String::fromUTF8 (cur.c_str()), "this instance", trackRoleColour (roles::inferRole (cur, curPlayAs)));
    updateSongBarStatus();
}

// What the bar says of the song's state: the part on screen is the chosen one, the one that waits for its bar line is dashed with its `next`
//, and while the host plays, the part that sounds shows the progress through its chord cycle (also in Song mode, the line does
// not count the part's bars yet).
void CasalEditor::updateSongBarStatus()
{
    songbar::Status st;
    st.selected = bank.getActive();
    if (const int waiting = casalProcessor.getWaitingPart(); waiting >= 0 && waiting != st.selected)
        st.waiting = waiting;
    const auto step = casalProcessor.getDisplayStep();
    if (step >= 0 && ticksSinceBlock < 10)
    {
        st.playing = st.selected;
        if (const auto cycle = chordCycleSteps (pattern().snapshot()); cycle > 0)
            st.progress = (float) (step % cycle) / (float) cycle;
    }
    songBar.setStatus (st);
    if (songView != nullptr)
        songView->setStatus (st);
}

// ---- The expanded song bar  ------------------------------------------------------------------------------------------
// What a cell of a track row shows, from the part's pattern and recipe: the style's name, the first 16 steps of the Gate and the line of Pitch A
// (its values where the Gate plays, else all of them).
static casal::ui::SongViewCell songViewCellOf (const Snapshot& snap, const Recipe& rec, const Library& lib)
{
    casal::ui::SongViewCell c;
    c.hasNotes = snapshotHasNotes (snap);
    if (! c.hasNotes)
        return c;
    if (rec.has())
    {
        const int si = lib.styles.names.indexOf (rec.style);
        c.style = si >= 0 ? lib.styles.names.name[(size_t) si] : rec.style;
    }
    casal::ui::fillCellLanes (c, snap.steps[Gate].data(), snap.length[Gate], snap.steps[PitchA].data(), snap.length[PitchA]);
    return c;
}

// The card on the right of every browser: the cell of the song view, drawn on top of the detail column under a small title.
inline constexpr int kBrowserPreviewH = 16 + 3 + 24 + 3 + 46 + 10; // the preview of the browsers: Gate, Pitch A, notes and its padding

static void paintBrowserCard (juce::Graphics& g, juce::Rectangle<int>& area, const juce::String& title, const casal::ui::SongViewCell& cell, juce::Colour colour)
{
    const auto& pal = trado::ui::palette();
    trado::ui::paintSectionTitle (g, area.removeFromTop (20), title);
    casal::ui::paintCellCard (g, area.removeFromTop ((int) casal::ui::kCellCardH), colour, pal.panelRaised, pal.text, cell);
    area.removeFromTop (8);
}

// The cell of a style's first pattern, and the colour of the track role its kind (chords, arpeggio, bass, melody, pad) belongs to.
static casal::ui::SongViewCell cellOfFigure (const Figure& f, const std::string& styleName)
{
    casal::ui::SongViewCell c;
    c.style = styleName;
    if (! f.set[Gate] || f.length[Gate] < 1)
        return c;
    casal::ui::fillCellLanes (c, f.steps[Gate].data(), f.length[Gate], f.steps[PitchA].data(), f.set[PitchA] ? f.length[PitchA] : 0);
    c.hasNotes = c.gateBits != 0;
    return c;
}

static int firstPartWithNotes (const BankSnapshot& b)
{
    for (int i = 0; i < kPatterns; ++i)
        if (snapshotHasNotes (b.patterns[(size_t) i]))
            return i;
    return -1;
}

static casal::roles::TrackRole roleOfKind (int kind) noexcept
{
    using R = casal::roles::TrackRole;
    constexpr R byKind[kNumFigureKinds] = { R::Chords, R::Arp, R::Bass, R::Lead, R::Pad };
    return kind >= 0 && kind < kNumFigureKinds ? byKind[kind] : R::Empty;
}

casal::ui::SongViewModel CasalEditor::buildSongViewModel() const
{
    casal::ui::SongViewModel m;
    const int total = totalSongParts();
    m.songName = songTitle();
    if (m.songName.isNotEmpty() && shownUnsaved)
        m.songName += " *"; // changes not saved
    m.canAddPart = total < kPatterns;
    m.canAddTrack = (int) trackNames.size() < kMaxTracks;
    for (int slot = 0; slot < total; ++slot)
    {
        auto part = songBarPartOf (slot);
        part.style = {}; // the third line of the block is for the song bar; the cells say the style here
        m.parts.push_back (std::move (part));

        const auto snap = bank.slot (slot).snapshot();
        const bool flats = prefersFlats (snap.root, snap.mode);
        std::vector<juce::String> chords;
        for (int c = 0; c < std::min (snap.chordLength, 8); ++c)
            chords.push_back (juce::String::fromUTF8 (chordLabel (library->qualities, snap.root, snap.mode, snap.chordDegree[(size_t) c],
                                                                   snap.chordQuality[(size_t) c], snap.harmonize, snap.shape, flats).name.c_str()));
        m.harmony.push_back (std::move (chords));
    }

    const auto cur = currentTrackName();
    const auto peers = casalProcessor.getPeerSummary();
    std::optional<LoadedSong> parsed;
    if (const auto text = songText(); text.isNotEmpty())
        parsed = readSongFile (text);
    for (size_t ti = 0; ti < trackNames.size(); ++ti)
    {
        casal::ui::SongViewTrack tr;
        tr.name = trackNames[ti];
        const bool mine = tr.name == cur;
        tr.player = mine ? casal::ui::TrackPlayer::thisInstance
                         : peers.liveTracks.count (tr.name) > 0 ? casal::ui::TrackPlayer::anotherInstance : casal::ui::TrackPlayer::nobody;
        int playAs = ti < trackPlayAs.size() ? trackPlayAs[ti] : PlayChords;
        if (mine)
        {
            playAs = playAsOf (pattern().getVoiceMode(), pattern().getPitchMode (PitchA));
            for (int slot = 0; slot < total; ++slot)
                tr.cells.push_back (songViewCellOf (bank.slot (slot).snapshot(), bank.recipe (slot), *library));
        }
        else if (parsed && parsed->trackIndex (tr.name) >= 0)
        {
            const auto& track = parsed->tracks[(size_t) parsed->trackIndex (tr.name)];
            const auto& trLib = parsed->library != nullptr ? *parsed->library : *library;
            for (int slot = 0; slot < total; ++slot)
                tr.cells.push_back (songViewCellOf (track.bank.patterns[(size_t) slot], track.bank.recipes[(size_t) slot], trLib));
        }
        else
            tr.cells.resize ((size_t) total);
        tr.colour = trackRoleColour (roles::inferRole (tr.name, playAs));
        m.tracks.push_back (std::move (tr));
    }
    return m;
}

void CasalEditor::refreshSongView()
{
    if (songView == nullptr)
        return;
    songView->setBackLabel (composeView ? "COMPOSE" : "LANES");
    songView->setModel (buildSongViewModel());
}

// "⤢" of the song bar: the song expanded over the body of the editor (the title bar stays). Nothing of it is saved.
void CasalEditor::openSongView()
{
    if (songView != nullptr)
        return;
    closeLayer();
    songView = std::make_unique<casal::ui::SongView>();
    auto& v = *songView;
    v.setColours (songBarColours());
    v.onSelect = [this] (int slot) { songBar.onSelect (slot); };
    v.onRename = [this] (int slot) { renamePartDialog (slot); };
    v.onContext = [this] (int slot)
    {
        if (songView != nullptr)
            showPartContextMenu (slot, songView->localAreaToGlobal (songView->blockBounds (slot).toNearestInt()));
    };
    v.onMove = [this] (int from, int to) { songBar.onMove (from, to); };
    v.onAddPart = [this] (juce::Rectangle<int> area) { showAddPartMenu (area); };
    v.onCollapse = [this] { closeSongView(); };
    // A click on a cell or on a chord goes back on that part. The track this instance plays does not change: only the track label does that.
    const auto openPart = [this] (int slot)
    {
        closeSongView();
        songBar.onSelect (slot);
    };
    v.onOpenPart = openPart;
    v.onOpenCell = [openPart] (int slot, int) { openPart (slot); };
    v.onCellAction = [this] (int slot, int track, casal::ui::CellAction action, juce::Rectangle<int> area) { songViewCellAction (slot, track, action, area); };
    v.onAddTrack = [this] (int role)
    {
        addTrackByRole (static_cast<casal::roles::TrackRole> (role), false); // the new track is not this instance's
        refreshSongView();
    };
    v.onDragTrack = [this] (int trackIndex) { dragTrackSongMidiToHost (trackIndex, songView.get()); };
    v.onClickTrack = [this] (int trackIndex) { exportTrackSongMidiDialog (trackIndex); };
    v.onDragAllTracks = [this] { dragAllTracksMidiToHost (songView.get()); };
    v.onClickAllTracks = [this] { exportSongMidiDialog (true); };
    addAndMakeVisible (v);
    resized();
    refreshSongView();
    updateSongBarStatus();
    v.toFront (true);
    v.grabKeyboardFocus();
}

void CasalEditor::closeSongView()
{
    if (songView == nullptr)
        return;
    removeChildComponent (songView.get());
    songView.reset();
    repaint();
}

// Edits one cell (a part of a track): the track this instance plays, in the bank and at once; any other track, in the working copy of the song
// (`songWorking`), which Save song writes and the instance that plays that track sees as Reload (C120, rule 1). It never switches the track.
bool CasalEditor::editCell (int slot, const std::string& trackName, const std::function<bool (Snapshot&, Recipe&, const Library&)>& edit)
{
    if (slot < 0 || slot >= kPatterns || library == nullptr)
        return false;
    if (trackName == currentTrackName())
    {
        auto snap = bank.slot (slot).snapshot();
        auto rec = bank.recipe (slot);
        if (! edit (snap, rec, *library))
            return false;
        bank.slot (slot).load (snap);
        bank.setRecipe (slot, rec);
        if (slot == bank.getActive())
        {
            casalProcessor.syncPadToRecipe();
            syncRecipeControls();
            onActivePatternChanged();
        }
        refreshSongView();
        return true;
    }
    if (songText().isEmpty())
        return false;
    ensureWorkingSong(); // this instance's track goes into the working copy first, so the copy is the whole song
    const auto updated = casal::editTrackCell (casalProcessor.songWorking, trackName, slot, edit);
    if (! updated)
        return false;
    casalProcessor.songWorking = *updated;
    refreshTracks(); // the song has changes not saved (*), and the cells are read again
    return true;
}

// A style written into a cell: the pattern the style makes for it (the chords and the key stay) and its recipe.
static bool restyleCell (Snapshot& snap, Recipe& rec, const Library& lib, const std::string& styleId, uint32_t seed, int x, int y)
{
    const int si = lib.styles.names.indexOf (styleId);
    if (si < 0)
        return false;
    auto made = generate (snap, lib.styles.items[(size_t) si], lib.sources(), seed, x, y);
    applySuggested (made, lib.styles.items[(size_t) si]);
    snap = made;
    rec = makeRecipe (styleId, seed, x, y);
    return true;
}

// The tracks' banks as the song has them (this instance's from the live bank, the others from the song as the session holds it).
std::optional<BankSnapshot> CasalEditor::trackBankOf (const std::string& trackName) const
{
    if (trackName == currentTrackName())
        return bank.snapshot();
    if (const auto text = songText(); text.isNotEmpty())
        if (const auto song = readSongFile (text); song && song->trackIndex (trackName) >= 0)
            return instanceBank (*song, song->trackIndex (trackName));
    return std::nullopt;
}

void CasalEditor::songViewCellAction (int slot, int track, casal::ui::CellAction action, juce::Rectangle<int> area)
{
    if (track < 0 || track >= (int) trackNames.size() || slot < 0 || slot >= kPatterns)
        return;
    const auto name = trackNames[(size_t) track];
    const bool own = track < (int) trackOwnHarmony.size() && trackOwnHarmony[(size_t) track];
    const auto bankNow = trackBankOf (name);
    const auto partLabel = [this] (int i)
    {
        const auto n = bank.partName (i);
        return n.empty() ? "Part " + juce::String (i + 1) : juce::String::fromUTF8 (n.c_str());
    };
    const auto safe = juce::Component::SafePointer<CasalEditor> (this);

    if (action == casal::ui::CellAction::reroll)
    {
        const auto role = roles::inferRole (name, track < (int) trackPlayAs.size() ? trackPlayAs[(size_t) track] : PlayChords);
        const uint32_t seed = (uint32_t) (rng() % 0x7fffffffu) + 1;
        editCell (slot, name, [role, seed] (Snapshot& s, Recipe& r, const Library& lib)
        {
            std::string id = r.has() ? r.style : std::string();
            if (id.empty())
                if (const int si = roles::pickStyleForRole (lib, role); si >= 0)
                    id = lib.styles.names.id[(size_t) si];
            return ! id.empty() && restyleCell (s, r, lib, id, seed, r.has() ? r.x : 50, r.has() ? r.y : 50);
        });
    }
    else if (action == casal::ui::CellAction::clear)
    {
        SongLink link;
        link.track = name;
        link.ownHarmony = own;
        editCell (slot, name, [link] (Snapshot& s, Recipe& r, const Library&)
        {
            s = clearedPart (s, link); // the key and the common chords of the part stay
            r = {};
            return true;
        });
    }
    else if (action == casal::ui::CellAction::copyFrom)
    {
        if (! bankNow)
            return;
        juce::PopupMenu menu;
        menu.addSectionHeader ("Copy " + juce::String::fromUTF8 (name.c_str()) + " from");
        bool any = false;
        for (int i = 0; i < totalSongParts(); ++i)
            if (i != slot && snapshotHasNotes (bankNow->patterns[(size_t) i]))
            {
                menu.addItem (100 + i, juce::String (i + 1) + "  " + partLabel (i));
                any = true;
            }
        if (! any)
            menu.addItem (1, "No other part of this track has notes", false);
        trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (area),
                                             [safe, slot, name, own, from = std::make_shared<const BankSnapshot> (*bankNow)] (int r)
                                             {
                                                 if (safe == nullptr || r < 100 || r >= 100 + kPatterns)
                                                     return;
                                                 const auto src = from->patterns[(size_t) (r - 100)];
                                                 const auto srcRec = from->recipes[(size_t) (r - 100)];
                                                 safe->editCell (slot, name, [src, srcRec, own] (Snapshot& s, Recipe& rec, const Library&)
                                                 {
                                                     auto copy = src;
                                                     copy.root = s.root; // the key of a part is the song's; the chords too, unless the track keeps its own
                                                     copy.mode = s.mode;
                                                     if (! own)
                                                         copyChord (copy, s);
                                                     s = copy;
                                                     rec = srcRec;
                                                     return true;
                                                 });
                                             });
    }
    else // Style, or "+ Generate…" of an empty cell: the styles that fit the role of the track, by genre
    {
        const auto role = roles::inferRole (name, track < (int) trackPlayAs.size() ? trackPlayAs[(size_t) track] : PlayChords);
        const int kind = roles::figureKindIndex (roles::specOf (role).figureKind);
        const auto& lib = *library;
        std::map<std::string, juce::PopupMenu> byGenre;
        for (int i = 0; i < lib.styles.size(); ++i)
        {
            if (kind >= 0 && lib.styles.items[(size_t) i].kind != kind)
                continue;
            const std::string genre = i < (int) lib.styles.names.category.size() ? lib.styles.names.category[(size_t) i] : std::string();
            byGenre[genre].addItem (1 + i, juce::String::fromUTF8 (lib.styles.names.name[(size_t) i].c_str()));
        }
        juce::PopupMenu menu;
        menu.addSectionHeader ("Style for " + juce::String::fromUTF8 (name.c_str()) + ", " + partLabel (slot));
        for (auto& [genre, sub] : byGenre)
            menu.addSubMenu (genre.empty() ? juce::String ("Other") : juce::String::fromUTF8 (genre.c_str()), sub);
        if (byGenre.empty())
            menu.addItem (1000000, "No style fits this track", false);
        const uint32_t startSeed = bankNow && bankNow->recipes[(size_t) slot].has() ? bankNow->recipes[(size_t) slot].seed : (uint32_t) (1 + slot);
        const auto recipeNow = bankNow ? bankNow->recipes[(size_t) slot] : Recipe {};
        trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (area),
                                             [safe, slot, name, startSeed, recipeNow, ids = lib.styles.names.id] (int r)
                                             {
                                                 if (safe == nullptr || r < 1 || r > (int) ids.size())
                                                     return;
                                                 const auto id = ids[(size_t) (r - 1)];
                                                 const int x = recipeNow.has() ? recipeNow.x : 50, y = recipeNow.has() ? recipeNow.y : 50;
                                                 safe->editCell (slot, name, [id, startSeed, x, y] (Snapshot& s, Recipe& rec, const Library& l)
                                                 {
                                                     return restyleCell (s, rec, l, id, startSeed, x, y);
                                                 });
                                             });
    }
}

void CasalEditor::stepPartBy (int direction)
{
    for (int i = chosenPart() + direction; i >= 0 && i < kPatterns; i += direction)
        if (partShown[(size_t) i])
        {
            casalProcessor.selectPart (i); // with Link on and in Play, at the next bar line
            onActivePatternChanged();
            refreshSongView();
            return;
        }
}

int CasalEditor::totalSongParts() const
{
    int count = std::max (songCachedParts, bank.getActive() + 1);
    if (const int w = casalProcessor.getWaitingPart(); w >= 0)
        count = std::max (count, w + 1);
    for (int i = 0; i < kPatterns; ++i)
        if (! bank.partName (i).empty() || bank.slot (i).hasNotes())
            count = std::max (count, i + 1);
    return std::clamp (count, 1, kPatterns);
}

std::vector<std::string> CasalEditor::tracksWithNotesAt (int slot) const
{
    std::vector<std::string> out;
    if (slot < 0 || slot >= kPatterns)
        return out;
    const auto cur = currentTrackName();
    const bool curHas = bank.slot (slot).hasNotes();
    const auto& others = songOtherTracksWithNotes[(size_t) slot];
    for (const auto& name : trackNames)
    {
        if (name == cur)
        {
            if (curHas)
                out.push_back (name);
        }
        else if (std::find (others.begin(), others.end(), name) != others.end())
            out.push_back (name);
    }
    return out;
}

void CasalEditor::addPartInSong (int afterSlot)
{
    const int total = totalSongParts();
    if (total >= kPatterns || afterSlot < 0 || afterSlot >= total)
        return;
    const int at = afterSlot + 1;
    if (songText().isNotEmpty())
    {
        const auto base = ensureWorkingSong();
        if (const auto updated = casal::addSongPart (base, afterSlot, total))
            casalProcessor.songWorking = *updated;
    }
    auto snap = bank.snapshot();
    if (! casal::addPart (snap, afterSlot, total))
        return;
    bank.load (snap);
    insertSlotInArray (syncedChords, at, chordKey (snap.patterns[(size_t) at]));
    insertSlotInArray (syncedKeys, at, keyKey (snap.patterns[(size_t) at]));
    insertSlotInArray (partAlternatives, at, std::vector<std::string> {});
    undoHistory.insertSlot (at, PartState { snap.patterns[(size_t) at], snap.recipes[(size_t) at] });
    casalProcessor.onStructuralPartChange();
    refreshTracks();
    refreshPartNames();
    onActivePatternChanged();
}

void CasalEditor::duplicatePartInSong (int slot)
{
    const int total = totalSongParts();
    if (total >= kPatterns || slot < 0 || slot >= total)
        return;
    const int at = slot + 1;
    if (songText().isNotEmpty())
    {
        const auto base = ensureWorkingSong();
        if (const auto updated = casal::duplicateSongPart (base, slot, total))
            casalProcessor.songWorking = *updated;
    }
    auto snap = bank.snapshot();
    if (! casal::duplicatePart (snap, slot, total))
        return;
    bank.load (snap);
    insertSlotInArray (syncedChords, at, syncedChords[(size_t) slot]);
    insertSlotInArray (syncedKeys, at, syncedKeys[(size_t) slot]);
    insertSlotInArray (partAlternatives, at, partAlternatives[(size_t) slot]);
    undoHistory.insertSlot (at, PartState { snap.patterns[(size_t) at], snap.recipes[(size_t) at] });
    casalProcessor.onStructuralPartChange();
    refreshTracks();
    refreshPartNames();
    onActivePatternChanged();
}

void CasalEditor::askDeletePartInSong (int slot)
{
    const int total = totalSongParts();
    if (total <= 1 || slot < 0 || slot >= total)
        return;
    const auto tracks = tracksWithNotesAt (slot);
    if (! bank.slot (slot).hasNotes() && tracks.empty())
        return deletePartInSong (slot);

    const auto name = juce::String::fromUTF8 (bank.partName (slot).c_str());
    juce::String msg = "Delete part " + juce::String (slot + 1) + (name.isNotEmpty() ? " (" + name + ")" : juce::String()) + "?";
    if (trackNames.size() > 1 && ! tracks.empty())
    {
        juce::String list;
        for (size_t i = 0; i < tracks.size(); ++i)
            list += (i > 0 ? ", " : "") + juce::String::fromUTF8 (tracks[i].c_str());
        msg += " It has notes in: " + list + ". Later parts move up across all tracks. This cannot be undone.";
    }
    else
        msg += " Its notes will be removed and later parts move up. This cannot be undone.";

    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete part", msg, "Delete", "Cancel", nullptr,
                                        juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), slot] (int r)
                                        {
                                            if (r == 1 && safe != nullptr)
                                                safe->deletePartInSong (slot);
                                        }));
}

void CasalEditor::deletePartInSong (int slot)
{
    const int total = totalSongParts();
    if (total <= 1 || slot < 0 || slot >= total)
        return;
    if (songText().isNotEmpty())
    {
        const auto base = ensureWorkingSong();
        if (const auto updated = casal::deleteSongPart (base, slot, total))
            casalProcessor.songWorking = *updated;
    }
    auto snap = bank.snapshot();
    if (! casal::deletePart (snap, slot, total))
        return;
    bank.load (snap);
    const auto tailSnap = snap.patterns[(size_t) (kPatterns - 1)];
    removeSlotInArray (syncedChords, slot, chordKey (tailSnap));
    removeSlotInArray (syncedKeys, slot, keyKey (tailSnap));
    removeSlotInArray (partAlternatives, slot, std::vector<std::string> {});
    undoHistory.removeSlot (slot, PartState { tailSnap, Recipe {} });
    casalProcessor.onStructuralPartChange();
    refreshTracks();
    refreshPartNames();
    onActivePatternChanged();
}

void CasalEditor::movePartInSong (int slot, int direction)
{
    const int total = totalSongParts();
    const int dst = slot + direction;
    if ((direction != -1 && direction != 1) || slot < 0 || slot >= total || dst < 0 || dst >= total)
        return;
    if (songText().isNotEmpty())
    {
        const auto base = ensureWorkingSong();
        if (const auto updated = casal::moveSongPart (base, slot, direction, total))
            casalProcessor.songWorking = *updated;
    }
    auto snap = bank.snapshot();
    if (! casal::movePart (snap, slot, direction, total))
        return;
    bank.load (snap);
    std::swap (syncedChords[(size_t) slot], syncedChords[(size_t) dst]);
    std::swap (syncedKeys[(size_t) slot], syncedKeys[(size_t) dst]);
    std::swap (partAlternatives[(size_t) slot], partAlternatives[(size_t) dst]);
    undoHistory.swapSlots (slot, dst);
    casalProcessor.onStructuralPartChange();
    refreshTracks();
    refreshPartNames();
    onActivePatternChanged();
}

void CasalEditor::renamePartDialog (int slot)
{
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Rename part " + juce::String (slot + 1), "Name of the part (Verse, Chorus...). Empty = just the number.",
                                                                         juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("name", juce::String::fromUTF8 (bank.partName (slot).c_str()));
    window->getTextEditor ("name")->setInputRestrictions (kMaxPartName);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window, slot] (int r)
    {
        if (r == 1 && safe != nullptr)
        {
            safe->bank.setPartName (slot, window->getTextEditorContents ("name").trim().toStdString());
            safe->refreshPartNames();
            safe->repaint();
        }
    }), true);
}

// Repeat: `bars` of the part, common to every track of the song; outside the part's undo history, like its name and its place.
void CasalEditor::setPartBarsInSong (int slot, int bars)
{
    if (slot < 0 || slot >= totalSongParts() || bars < 0 || bars > songbar::kMaxPartBars)
        return;
    bank.setPartBars (slot, bars);
    updateSongBar();
}

void CasalEditor::askPartBarsDialog (int slot)
{
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Bars of part " + juce::String (slot + 1),
                                                                         "Bars this part lasts in Song mode (1 to " + juce::String (songbar::kMaxPartBars) + ").", juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("bars", juce::String (songBarPartOf (slot).bars));
    window->getTextEditor ("bars")->setInputRestrictions (2, "0123456789");
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window, slot] (int r)
    {
        const int bars = songbar::parseBars (window->getTextEditorContents ("bars").toStdString());
        if (r == 1 && safe != nullptr && bars > 0)
            safe->setPartBarsInSong (slot, bars);
    }), true);
}

// Right click on a block of the song bar: the operations of a part, each with its confirmation where it loses something.
void CasalEditor::showPartContextMenu (int slot, juce::Rectangle<int> screenArea)
{
    const int total = totalSongParts();
    if (slot < 0 || slot >= total)
        return;
    juce::PopupMenu m;
    m.addItem (1, "Rename...");
    m.addItem (2, "Duplicate", total < kPatterns);
    m.addSeparator();
    // Repeat: while this instance follows a Trado its `bars` do not lead, so the entry says so instead of offering them.
    m.addItem (trado::ui::partrepeat::makeItem (bank.partBars (slot), songBarPartOf (slot).naturalBars, casalProcessor.isFollowingTrado() ? "Trado leads" : "",
                                                [safe = juce::Component::SafePointer<CasalEditor> (this), slot] (int bars) { if (safe != nullptr) safe->setPartBarsInSong (slot, bars); },
                                                [safe = juce::Component::SafePointer<CasalEditor> (this), slot] { if (safe != nullptr) safe->askPartBarsDialog (slot); }));
    m.addSeparator();
    m.addItem (3, "Move earlier", slot > 0);
    m.addItem (4, "Move later", slot + 1 < total);
    m.addSeparator();
    m.addItem (5, "Clear");
    m.addItem (6, "Delete...", total > 1);
    if (screenArea.isEmpty())
        screenArea = songBar.localAreaToGlobal (songBar.blockBounds (slot).toNearestInt());
    trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetScreenArea (screenArea),
                                      [this, slot, safe = juce::Component::SafePointer<CasalEditor> (this)] (int r)
    {
        if (safe == nullptr || r == 0)
            return;
        if (r == 1)
            renamePartDialog (slot);
        else if (r == 2)
            duplicatePartInSong (slot);
        else if (r == 3)
            movePartInSong (slot, -1);
        else if (r == 4)
            movePartInSong (slot, 1);
        else if (r == 5)
        {
            auto& p = bank.slot (slot);
            p.load (clearedPart (p.snapshot(), bank.getSongLink())); // the key and the chords of a song's part stay
            onActivePatternChanged();
            refreshPartNames();
        }
        else if (r == 6)
            askDeletePartInSong (slot);
    });
}

// ---- The song file and its tracks. One instance is one track of a song file: Save re-reads the file and rewrites only this track
// (and the common part names and chord lanes it changed), so several instances of Casal can work on the same song.
juce::File CasalEditor::songFile() const
{
    const auto& path = bank.getSongLink().path;
    return path.empty() ? juce::File() : juce::File (juce::String::fromUTF8 (path.c_str()));
}

juce::String CasalEditor::songText() const
{
    return casalProcessor.songBaseText(); // the working copy, the file, the factory song or the clipboard's (also what Pazo's pull reads)
}

// A song with no file: the factory one the link names (the project keeps its id, so its tracks come back after a reopen), else what this
// session holds (the clipboard's).
juce::var CasalEditor::baseOfSong() const
{
    return casalProcessor.factorySongRoot();
}

juce::String CasalEditor::songTitle() const
{
    const auto link = bank.getSongLink();
    if (! link.name.empty())
        return juce::String::fromUTF8 (link.name.c_str());
    return link.path.empty() ? juce::String() : songFile().getFileNameWithoutExtension(); // a file with no name of its own
}

// Unsaved work: the processor knows it, so the Link can ask with the window closed.
bool CasalEditor::hasUnsaved() const
{
    return casalProcessor.hasUnsaved();
}

bool CasalEditor::needsWarning() const
{
    return casalProcessor.needsWarning();
}

// The edits of the track this instance plays go into the working copy of the song (the file as it is, or the working copy so far, with
// this track and the chords/keys/names it changed written in), so another track can be loaded now and this one comes back as it was; the
// chords it changed are the chords every other track loads. Nothing is written to disk until Save song.
void CasalEditor::keepWorkingCopy()
{
    const auto link = bank.getSongLink();
    const auto base = juce::JSON::parse (songText());
    if (link.track.empty() || ! preset::isJsonObject (base))
        return;
    casalProcessor.songWorking = writeSongFile (base, link.track, link.ownHarmony, bank.snapshot(), *library, syncedChords, syncedKeys, renameFrom);
    renameFrom.clear();
}

// Puts one track of a song in this instance (the processor does the data, so an instance with its window closed can load one too, E42.1)
// and refreshes the view.
void CasalEditor::applySong (casal::LoadedSong song, int track, const juce::File& file, bool keepWorking, const std::string& factoryId)
{
    casalProcessor.applySong (song, track, file, keepWorking, factoryId);
    resetUndo(); // nothing before the song can be undone
    refreshLibrary();
    refreshTracks (keepWorking ? nullptr : &song); // the song just read is the file's text: no need to read it again
    onActivePatternChanged();
}

// New song (as Trado's): all 32 parts go back to a fresh bank and the song link goes away; the instance keeps its own MIDI settings and Sync.
void CasalEditor::newSong()
{
    const auto currentOwner = snapshotOnHeap (bank);
    const auto& current = *currentOwner;
    const auto freshOwner = newBankSnapshot();
    auto& fresh = *freshOwner;
    fresh.patterns[0] = Pattern::newSongSnapshot();
    fresh.sync = current.sync;
    fresh.trackOffset = current.trackOffset;
    fresh.recallMode = current.recallMode;
    fresh.recallNote = current.recallNote;
    fresh.transposeOn = current.transposeOn;
    fresh.followOn = current.followOn;
    fresh.bindOn = current.bindOn;
    fresh.transposeLow = current.transposeLow;
    fresh.transposeHigh = current.transposeHigh;
    fresh.advMode = current.advMode;
    fresh.bendRange = current.bendRange;
    fresh.slideMode = current.slideMode;
    fresh.portaTime = current.portaTime;
    fresh.linkOn = current.linkOn;
    fresh.followTrado = current.followTrado;
    fresh.synthProfile = current.synthProfile;
    fresh.songMode = current.songMode;
    fresh.link = {};
    fresh.wantedTrack = bank.preferredTrack(); // C104
    for (int i = 0; i < kPatterns; ++i)
    {
        syncedChords[(size_t) i] = chordKey (fresh.patterns[(size_t) i]);
        syncedKeys[(size_t) i] = keyKey (fresh.patterns[(size_t) i]);
    }
    const auto carried = carryPinnedVoice (current.pinnedVoice, *casalProcessor.getLibrary(), factoryLibrary()); // C103
    fresh.pinnedVoice = carried.pin;
    casalProcessor.setLibrary (carried.library);
    casalProcessor.clearStarter();
    bank.load (fresh);
    casalProcessor.songWorking.clear();
    casalProcessor.songClean.reset();
    songBase = juce::var();
    resetUndo();
    syncedTime = juce::Time();
    diskChanged = false;
    renameFrom.clear();
    lastProgression = -1;
    refreshLibrary();
    refreshTracks();
    setComposeView (true, false); // New song opens in Compose with the Chord Palette open
    harmony->setPaletteOpen (true);
    onActivePatternChanged();
}

// Loading a song (a template, a file, the clipboard) replaces all 32 parts and cannot be undone: when something is written, ask first (as Trado does).
void CasalEditor::askBeforeReplacing (const juce::String& title, const juce::String& what, std::function<void()> apply, const juce::File& target)
{
    if (! needsWarning())
        return apply();
    const auto safe = juce::Component::SafePointer<CasalEditor> (this);
    unsaved::ask (unsavedWindow, title, what, this,
                  [safe, apply, target]
                  {
                      if (safe != nullptr)
                          safe->saveSong (false, [safe, apply, target]
                          {
                              if (safe != nullptr && (target == juce::File() || safe->songFile() != target))
                                  apply();
                          });
                  },
                  [safe, apply] { if (safe != nullptr) apply(); });
}

void CasalEditor::askNewSong()
{
    if (! needsWarning())
        return newSong();
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "New song",
                                        "All 32 parts of this track are cleared and the song is unlinked, and this cannot be undone. Save it first if you want it back.",
                                        "New song", "Cancel", nullptr,
                                        juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this)] (int r)
                                        {
                                            if (r == 1 && safe != nullptr)
                                                safe->newSong();
                                        }));
}

// New song, guided: File > New song opens the sheet over the editor. Start empty is the New song of before (askNewSong); Create song builds the
// song of the three choices and loads it as any other song: its first track is this instance's, the others wait in the track selector for the other instances.
void CasalEditor::openNewSongSheet()
{
    if (newSongSheet != nullptr || library == nullptr)
        return;
    closeSongView();
    newSongSheet = std::make_unique<casal::ui::NewSongSheet> (songBarColours(), *library, casalProcessor.getHostBpm());
    auto& sheet = *newSongSheet;
    const auto safe = juce::Component::SafePointer<CasalEditor> (this);
    sheet.onClose = [safe] { if (safe != nullptr) safe->closeNewSongSheet(); };
    sheet.onStartEmpty = [safe]
    {
        if (safe == nullptr)
            return;
        safe->closeNewSongSheet();
        safe->askNewSong();
    };
    sheet.onCreate = [safe] { if (safe != nullptr) safe->createGuidedSong(); };
    sheet.onFactory = [safe]
    {
        if (safe == nullptr)
            return;
        safe->closeNewSongSheet();
        safe->openBrowser (BrowserKind::Song);
    };
    addAndMakeVisible (sheet);
    sheet.setBounds (getLocalBounds());
    sheet.toFront (true);
    sheet.grabKeyboardFocus();
}

void CasalEditor::closeNewSongSheet()
{
    if (newSongSheet == nullptr)
        return;
    removeChildComponent (newSongSheet.get());
    // The sheet may be inside one of its own callbacks: it goes at the next turn of the message loop.
    juce::MessageManager::callAsync ([sheet = std::shared_ptr<casal::ui::NewSongSheet> (std::move (newSongSheet))] {});
    repaint();
}

void CasalEditor::createGuidedSong()
{
    if (newSongSheet == nullptr || library == nullptr)
        return;
    const auto choice = newSongSheet->choice ((uint32_t) (rng() % 0x7fffffffu) + 1);
    const bool alsoTrado = newSongSheet->alsoTrado();
    const auto built = casal::newsong::build (choice, *library);
    if (! built)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "New song", "The song could not be made with these choices.");
        return;
    }
    closeNewSongSheet();
    askBeforeReplacing ("New song", "the first track of the new song",
                        [safe = juce::Component::SafePointer<CasalEditor> (this), built = std::make_shared<casal::newsong::Built> (*built), choice, alsoTrado]
                        {
                            if (safe != nullptr)
                                safe->loadGuidedSong (*built, choice, alsoTrado);
                        });
}

// The song of the sheet goes to this instance (its first track) as any song loaded by the user does; the others wait in the selector.
void CasalEditor::loadGuidedSong (const casal::newsong::Built& built, const casal::newsong::Choice& choice, bool alsoTrado)
{
    auto song = readSongFile (built.text);
    if (! song)
        return;
    // the song gets its file first, so Link can name it (a song without file or factory id is never published) and the
    // other instances load it and take the free tracks. Never overwrites: " 2", " 3"... Unwritable: loaded without a file, as before.
    const auto songsDir = userSongsDirectory();
    auto file = songcompanion::freeFile (songsDir, songcompanion::fileNameOf (built.name), ".casalsong");
    if (! (songsDir.createDirectory() && file.replaceWithText (built.text)))
        file = juce::File();
    applySong (std::move (*song), 0, file, false, std::string());
    casalProcessor.linkSongLoaded(); // the user's load: the Link tells the others
    setComposeView (true, false);
    harmony->setPaletteOpen (true);
    if (alsoTrado) // the same parts for Trado, in its folder of songs: it finds them in its Presets window
    {
        songcompanion::Info info;
        info.name = built.name;
        info.genre = choice.genre;
        info.bpm = choice.bpm;
        info.energy = built.energy;
        const auto dir = companionSongDirectory();
        dir.createDirectory();
        const auto file = songcompanion::freeFile (dir, songcompanion::fileNameOf (built.name), ".tradosong");
        file.replaceWithText (songcompanion::tradoSongText (info, built.partNames));
    }
}

// The selector lists the tracks of the linked file (or of the song imported from the clipboard); choosing one loads it here.
void CasalEditor::refreshTracks (const casal::LoadedSong* known)
{
    trackNames.clear();
    trackPlayAs.clear();
    trackOwnHarmony.clear();
    std::optional<LoadedSong> read;
    if (known == nullptr)
        if (const auto text = songText(); text.isNotEmpty())
            if ((read = readSongFile (text)))
                known = &*read;
    const int activeSlot = bank.getActive();
    if (known != nullptr)
    {
        for (const auto& t : known->tracks)
        {
            trackNames.push_back (t.name);
            const auto& pat = t.bank.patterns[(size_t) activeSlot];
            trackPlayAs.push_back (playAsOf (pat.voiceMode, pat.pitchMode[0]));
            trackOwnHarmony.push_back (t.ownHarmony);
        }
        partAlternatives = known->partAlternatives; // what the browser offers under "For this part"
        songCachedParts = songPartCount (*known);
        const auto curName = currentTrackName();
        for (int i = 0; i < kPatterns; ++i)
        {
            songOtherTracksWithNotes[(size_t) i].clear();
            for (const auto& t : known->tracks)
                if (t.name != curName && snapshotHasNotes (t.bank.patterns[(size_t) i]))
                    songOtherTracksWithNotes[(size_t) i].push_back (t.name);
        }
    }
    else
    {
        songCachedParts = 1;
        for (auto& v : songOtherTracksWithNotes)
            v.clear();
    }
    const auto link = bank.getSongLink();
    const auto songName = songTitle();
    shownUnsaved = hasUnsaved();
    songsButton.setStyleName ("Presets", false); // the name of the song is in the box beside it; its * says there are changes not saved
    repaint (songInfoBox);
    const int curPlayAs = playAsOf (pattern().getVoiceMode(), pattern().getPitchMode (PitchA));
    if (! link.track.empty() && std::find (trackNames.begin(), trackNames.end(), link.track) == trackNames.end())
    {
        trackNames.push_back (link.track); // not saved in the file yet (a new name)
        trackPlayAs.push_back (curPlayAs);
        trackOwnHarmony.push_back (link.ownHarmony);
    }
    const auto cur = currentTrackName();
    if (trackNames.empty())
    {
        trackNames.push_back (cur);
        trackPlayAs.push_back (curPlayAs);
        trackOwnHarmony.push_back (link.ownHarmony);
    }
    casalProcessor.refreshPeerHeartbeat();
    updateSongBar();
    refreshSongView();
    reloadButton.setVisible (diskChanged);
    shownLink = link;
    resized();
    repaint();
}

std::string CasalEditor::currentTrackName() const
{
    const auto& t = bank.getSongLink().track;
    return t.empty() ? std::string ("Track 1") : t;
}

juce::var CasalEditor::ensureWorkingSong()
{
    auto link = bank.getSongLink();
    if (link.track.empty())
    {
        link.track = "Track 1";
        bank.setSongLink (link);
    }
    const auto base = casalProcessor.songRootToWrite();
    casalProcessor.songWorking = writeSongFile (base, link.track, link.ownHarmony, bank.snapshot(), *library, syncedChords, syncedKeys, renameFrom);
    renameFrom.clear();
    return juce::JSON::parse (casalProcessor.songWorking);
}

// The colour of a track's role: the dot of the track label of the song bar.
static juce::Colour trackRoleColour (roles::TrackRole role) noexcept
{
    switch (role)
    {
        case roles::TrackRole::Chords: return accent;
        case roles::TrackRole::Bass:   return melodyA;
        case roles::TrackRole::Arp:    return melodyB;
        case roles::TrackRole::Lead:   return melodyA.brighter (0.18f);
        case roles::TrackRole::Pad:    return accent.interpolatedWith (melodyB, 0.45f);
        case roles::TrackRole::Empty:
        default:                       return dim;
    }
}

// The roles a track can be added with  and a custom name: the items of "Add track" in the track menu.
juce::PopupMenu CasalEditor::addTrackRoleItems() const
{
    juce::PopupMenu menu;
    for (int i = 0; i < casal::roles::kNumRoles; ++i)
    {
        const auto& spec = casal::roles::specOf (static_cast<casal::roles::TrackRole> (i));
        menu.addItem (100 + i, juce::String (spec.menuLabel) + "  -  " + spec.description);
    }
    menu.addSeparator();
    menu.addItem (200, "Custom name (empty)...");
    return menu;
}

void CasalEditor::addTrackChoice (int r)
{
    if (r >= 100 && r < 100 + casal::roles::kNumRoles)
        addTrackByRole (static_cast<casal::roles::TrackRole> (r - 100));
    else if (r == 200)
        addTrackDialog();
}

// The arrow of the track label: the only place that changes the track this instance plays. The tracks of the song with their Link
// presence (● somebody plays it, ○ nobody), Add track by role, and what the current track can do.
void CasalEditor::showTrackMenu()
{
    const auto cur = currentTrackName();
    int curIdx = -1;
    for (int i = 0; i < (int) trackNames.size(); ++i)
        if (trackNames[(size_t) i] == cur)
            curIdx = i;

    const bool ownHarm = bank.getSongLink().ownHarmony;
    juce::PopupMenu menu;
    menu.addSectionHeader ("Tracks of this song");
    for (int i = 0; i < (int) trackNames.size(); ++i)
    {
        const auto& name = trackNames[(size_t) i];
        const bool mine = i == curIdx;
        const bool live = mine || shownPeers.liveTracks.count (name) > 0;
        menu.addItem (2000 + i, juce::String::fromUTF8 (live ? "\xe2\x97\x8f  " : "\xe2\x97\x8b  ") + juce::String::fromUTF8 (name.c_str())
                                    + (mine ? "   this instance" : live ? "   another instance" : "   nobody plays it yet"),
                      true, mine);
    }
    menu.addSeparator();
    menu.addSubMenu ("Add track", addTrackRoleItems(), (int) trackNames.size() < kMaxTracks);
    menu.addSeparator();
    menu.addItem (1003, "Rename track...");
    menu.addItem (1002, "Duplicate track", (int) trackNames.size() < kMaxTracks);
    menu.addItem (1004, "Move earlier", curIdx > 0);
    menu.addItem (1005, "Move later", curIdx >= 0 && curIdx + 1 < (int) trackNames.size());
    menu.addItem (1007, "Own chords (this track keeps its own)", true, ownHarm);
    menu.addSeparator();
    menu.addItem (1006, "Delete track...", trackNames.size() > 1);

    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (songBar.localAreaToGlobal (songBar.trackBounds())),
                                         [safe = juce::Component::SafePointer<CasalEditor> (this)] (int r)
                                         {
                                             if (safe == nullptr || r == 0)
                                                 return;
                                             if (r >= 2000 && r < 2000 + kMaxTracks)
                                             {
                                                 if (r - 2000 < (int) safe->trackNames.size() && safe->trackNames[(size_t) (r - 2000)] != safe->currentTrackName())
                                                     safe->switchTrack (safe->trackNames[(size_t) (r - 2000)]);
                                             }
                                             else if (r == 1002)
                                                 safe->duplicateCurrentTrack();
                                             else if (r == 1003)
                                                 safe->renameTrackDialog();
                                             else if (r == 1004)
                                                 safe->moveCurrentTrack (-1);
                                             else if (r == 1005)
                                                 safe->moveCurrentTrack (1);
                                             else if (r == 1006)
                                                 safe->askDeleteTrack();
                                             else if (r == 1007)
                                             {
                                                 safe->toggleOwnChords();
                                             }
                                             else
                                                 safe->addTrackChoice (r);
                                         });
}

void CasalEditor::showAddTrackRoleMenu (juce::Rectangle<int> targetArea)
{
    if ((int) trackNames.size() >= kMaxTracks)
        return;
    auto menu = addTrackRoleItems();
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (targetArea),
                                         [safe = juce::Component::SafePointer<CasalEditor> (this)] (int r)
                                         {
                                             if (safe != nullptr && r != 0)
                                                 safe->addTrackChoice (r);
                                         });
}

void CasalEditor::addTrackByRole (casal::roles::TrackRole role, bool takeIt)
{
    if ((int) trackNames.size() >= kMaxTracks || library == nullptr)
        return;
    const auto& spec = casal::roles::specOf (role);
    const auto name = freeTrackName (trackNames, spec.name);
    const auto base = ensureWorkingSong();

    // Infer preferred genre from active recipe's style category if available.
    std::string genre;
    const auto& rec = bank.recipe (bank.getActive());
    if (rec.has())
        if (const int si = library->styles.names.indexOf (rec.style); si >= 0 && si < (int) library->styles.names.category.size())
            genre = library->styles.names.category[(size_t) si];

    const auto updated = casal::roles::addTrackWithRole (base, name, role, *library, genre);
    if (! updated)
        return;
    casalProcessor.songWorking = *updated;
    if (! takeIt)
        return refreshTracks(); // the expanded view adds a track for another instance: this one keeps its own
    if (const auto song = readSongFile (*updated))
    {
        const int idx = song->trackIndex (name);
        if (idx >= 0)
        {
            applySong (*song, idx, songFile(), true, bank.getSongLink().factory);
            bank.setWantedTrack (name);
            casalProcessor.refreshPeerHeartbeat();
            updateSongBar();
        }
    }
}

void CasalEditor::addTrackDialog()
{
    if ((int) trackNames.size() >= kMaxTracks)
        return;
    const auto suggested = freeTrackName (trackNames, "Track " + std::to_string (trackNames.size() + 1));
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Add track", "Name of the new track (Bass, Lead, Pad...). It starts with empty lanes and shares the song's parts and chords.",
                                                                         juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("name", juce::String::fromUTF8 (suggested.c_str()));
    window->getTextEditor ("name")->setInputRestrictions (kMaxPartName);
    window->addButton ("Add", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window] (int r)
    {
        if (r != 1 || safe == nullptr)
            return;
        const auto name = window->getTextEditorContents ("name").trim().toStdString();
        if (name.empty() || ! validPartName (name))
            return;
        if (std::find (safe->trackNames.begin(), safe->trackNames.end(), name) != safe->trackNames.end())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Track not added",
                                                    "A track named \"" + juce::String::fromUTF8 (name.c_str()) + "\" already exists in this song.");
            return;
        }
        const auto base = safe->ensureWorkingSong();
        const auto updated = casal::addTrack (base, name);
        if (! updated)
            return;
        safe->casalProcessor.songWorking = *updated;
        if (const auto song = readSongFile (*updated))
        {
            const int idx = song->trackIndex (name);
            if (idx >= 0)
            {
                safe->applySong (*song, idx, safe->songFile(), true, safe->bank.getSongLink().factory);
                safe->bank.setWantedTrack (name);
            }
        }
    }), true);
}

void CasalEditor::duplicateCurrentTrack()
{
    if ((int) trackNames.size() >= kMaxTracks)
        return;
    const auto cur = currentTrackName();
    const auto newName = freeTrackName (trackNames, cur);
    const auto base = ensureWorkingSong();
    const auto updated = casal::duplicateTrack (base, cur, newName);
    if (! updated)
        return;
    casalProcessor.songWorking = *updated;
    if (const auto song = readSongFile (*updated))
    {
        const int idx = song->trackIndex (newName);
        if (idx >= 0)
        {
            applySong (*song, idx, songFile(), true, bank.getSongLink().factory);
            bank.setWantedTrack (newName);
        }
    }
}

void CasalEditor::moveCurrentTrack (int direction)
{
    const auto cur = currentTrackName();
    const auto base = ensureWorkingSong();
    const auto updated = casal::moveTrack (base, cur, direction);
    if (! updated)
        return;
    casalProcessor.songWorking = *updated;
    refreshTracks();
}

void CasalEditor::askDeleteTrack()
{
    if (trackNames.size() <= 1)
        return;
    const auto cur = currentTrackName();
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete track",
                                        "Delete track \"" + juce::String::fromUTF8 (cur.c_str())
                                            + "\" from this song? The other tracks and the common chords stay. Save song writes the change to disk.",
                                        "Delete", "Cancel", nullptr,
                                        juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), cur] (int r)
                                        {
                                            if (r != 1 || safe == nullptr)
                                                return;
                                            const auto it = std::find (safe->trackNames.begin(), safe->trackNames.end(), cur);
                                            const int oldIdx = it != safe->trackNames.end() ? (int) (it - safe->trackNames.begin()) : 0;
                                            const auto base = safe->ensureWorkingSong();
                                            const auto updated = casal::deleteTrack (base, cur);
                                            if (! updated)
                                                return;
                                            safe->casalProcessor.songWorking = *updated;
                                            if (const auto song = readSongFile (*updated); song && ! song->tracks.empty())
                                            {
                                                const int nextIdx = std::min (oldIdx, (int) song->tracks.size() - 1);
                                                safe->applySong (*song, nextIdx, safe->songFile(), true, safe->bank.getSongLink().factory);
                                                safe->bank.setWantedTrack (song->tracks[(size_t) nextIdx].name);
                                            }
                                        }));
}

void CasalEditor::switchTrack (const std::string& name)
{
    if (! casalProcessor.songClean || ! sameWork (bank.snapshot(), *casalProcessor.songClean))
        keepWorkingCopy(); // this track's edits (and the chords it changed) are kept: the other track loads them, and this one comes back as it was
    juce::String why;
    const auto song = readSongFile (songText(), &why);
    if (! song || song->trackIndex (name) < 0)
        return refreshTracks();
    applySong (*song, song->trackIndex (name), songFile(), true, bank.getSongLink().factory);
    bank.setWantedTrack (name); // chosen by hand
}

void CasalEditor::reloadSong()
{
    if (hasUnsaved()) // the reload throws the working copy away: ask
        return (void) juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Reload song",
                                                          "The song changed on disk, and this session has changes that are not saved. Reloading loads the file and discards them.",
                                                          "Reload", "Cancel", nullptr,
                                                          juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this)] (int r)
                                                          {
                                                              if (r == 1 && safe != nullptr)
                                                              {
                                                                  safe->casalProcessor.songClean.reset(); // asked: now it loads
                                                                  safe->casalProcessor.songWorking.clear();
                                                                  safe->reloadSong();
                                                              }
                                                          }));
    const auto file = songFile();
    juce::String why;
    const auto song = file.existsAsFile() ? readSongFile (file.loadFileAsString(), &why) : std::nullopt;
    if (! song)
        return (void) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Song not reloaded",
                                                              file.existsAsFile() ? why : "There is no song file to reload.");
    const int track = std::max (0, song->trackIndex (bank.getSongLink().track));
    applySong (*song, track, file);
}

// A change of the file on disk (another instance saved) is noticed about once a second: the Reload button appears.
void CasalEditor::watchSongFile()
{
    const auto file = songFile();
    if (! file.existsAsFile() || syncedTime == juce::Time())
        return;
    const bool changed = file.getLastModificationTime() != syncedTime;
    if (changed != diskChanged)
    {
        diskChanged = changed;
        refreshTracks();
    }
}

void CasalEditor::saveSong (bool ask, std::function<void()> then)
{
    // Save writes the song's own file; a new song, a factory one, one from Pazo or the clipboard, or one whose file is gone, asks where.
    if (! ask && songFile().existsAsFile())
        return (void) saveSongTo (songFile(), false, std::move (then));
    auto start = songFile();
    if (! start.existsAsFile())
    {
        const auto songsDir = userSongsDirectory(); // so it shows as "Yours" in the Presets window
        songsDir.createDirectory();
        auto title = songTitle();
        if (title.isEmpty())
            title = "Casal song";
        else if (! bank.getSongLink().factory.empty())
            title << " copy";
        start = songsDir.getChildFile (juce::File::createLegalFileName (title) + kPresetExtension);
    }
    chooser = std::make_unique<juce::FileChooser> ("Save song as", start, juce::String ("*") + kPresetExtension);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<CasalEditor> (this), then] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (safe == nullptr || file == juce::File())
                                  return;
                              safe->saveSongTo (file.withFileExtension (kPresetExtension), false, then);
                          });
}

bool CasalEditor::saveSongTo (juce::File file, bool confirmed, std::function<void()> then, Existing existing)
{
    const auto fail = [&] (const juce::String& why) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Song not saved", why); return false; };
    auto link = bank.getSongLink();

    // The song to write into. Its own file: the working copy when there is one (the edits of the other tracks are saved too), otherwise the file
    // as it is now (another instance may have written it). Another file is a copy of this song and replaces what was there, unless that is a
    // song with other tracks and the user adds this one to it (several instances share one song file).
    const bool hasWork = casalProcessor.songWorking.isNotEmpty();
    const bool targetIsLinked = file.getFullPathName().toStdString() == link.path;
    if (then && ! targetIsLinked && file.existsAsFile())
        return fail ("Choose a new file to save this song before loading another one.");
    if (! targetIsLinked && file.existsAsFile() && existing == Existing::ask)
    {
        juce::String why;
        const auto song = readSongFile (file.loadFileAsString(), &why);
        if (! song)
            return fail (file.getFileName() + " is not a Casal song that can be read, so it is not overwritten: " + why);
        juce::StringArray others;
        for (const auto& t : song->tracks)
            if (t.name != link.track)
                others.add (juce::String::fromUTF8 (t.name.c_str()));
        if (! others.isEmpty())
        {
            juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::WarningIcon, "Save song as",
                                                   file.getFileName() + " has other tracks (" + others.joinIntoString (", ")
                                                       + "). Replace the file with this song, or add this track to it?",
                                                   "Replace", "Add track", "Cancel", nullptr,
                                                   juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), file, confirmed, then] (int r)
                                                   {
                                                       if (r != 0 && safe != nullptr)
                                                           safe->saveSongTo (file, confirmed, then, r == 1 ? Existing::replace : Existing::addTrack);
                                                   }));
            return false;
        }
        existing = Existing::replace;
    }
    const bool addTrack = ! targetIsLinked && file.existsAsFile() && existing == Existing::addTrack;
    const bool useWorking = hasWork && ! addTrack;
    if (useWorking && targetIsLinked && diskChanged && ! confirmed) // another instance saved since: this would overwrite it
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Save song",
                                            "The song file changed on disk since you started editing (another instance saved it). Saving writes this session's version over it.",
                                            "Save", "Cancel", nullptr,
                                            juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), file, then] (int r)
                                            {
                                                if (r == 1 && safe != nullptr)
                                                    safe->saveSongTo (file, true, then);
                                            }));
        return false;
    }
    juce::var base;
    std::vector<std::string> taken;
    if ((targetIsLinked && ! useWorking && file.existsAsFile()) || addTrack)
    {
        juce::String why;
        const auto song = readSongFile (file.loadFileAsString(), &why);
        if (! song)
            return fail (file.getFileName() + " is not a Casal song that can be read, so it is not overwritten: " + why);
        base = song->root;
        for (const auto& t : song->tracks)
            taken.push_back (t.name);
    }
    else if (const auto text = casalProcessor.songBaseText(); text.isNotEmpty()) // the whole song as this session knows it
    {
        base = juce::JSON::parse (text);
        if (const auto song = readSongFile (text))
            for (const auto& t : song->tracks)
                taken.push_back (t.name);
    }

    if (base.isVoid()) // reopened, no file: the song keeps the name and header the project kept
        base = casalProcessor.keptSongRoot();

    // A copy under a new file goes by that file's name, unless Song info named it.
    const bool takesFileName = ! targetIsLinked && ! addTrack && ! (pendingInfo && ! pendingInfo->name.empty());
    if (pendingInfo)
    {
        if (! preset::isJsonObject (base) || base["format"].toString() != kPresetFormat)
        {
            auto* o = new juce::DynamicObject(); // a new song: the root the writer starts from
            o->setProperty ("format", kPresetFormat);
            o->setProperty ("version", kPresetVersion);
            base = juce::var (o);
        }
        else
            base = juce::JSON::parse (juce::JSON::toString (base, true));
        applySongInfo (base, *pendingInfo);
    }
    if (takesFileName)
    {
        if (! preset::isJsonObject (base) || base["format"].toString() != kPresetFormat)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("format", kPresetFormat);
            o->setProperty ("version", kPresetVersion);
            base = juce::var (o);
        }
        else
            base = juce::JSON::parse (juce::JSON::toString (base, true));
        base.getDynamicObject()->setProperty ("name", file.getFileNameWithoutExtension());
    }
    const bool otherFile = file.getFullPathName().toStdString() != link.path;
    if (link.track.empty())
        link.track = freeTrackName (taken, "Track 1");
    else if (addTrack && std::find (taken.begin(), taken.end(), link.track) != taken.end())
        link.track = freeTrackName (taken, link.track); // another file already has a track of this name: do not replace it
    if (otherFile)
        renameFrom.clear();

    const auto text = writeSongFile (base, link.track, link.ownHarmony, bank.snapshot(), *library, syncedChords, syncedKeys, renameFrom);
    if (! file.replaceWithText (text))
        return fail ("Could not write " + file.getFullPathName());

    link.path = file.getFullPathName().toStdString();
    link.factory.clear();
    link.name = songInfoOf (juce::JSON::parse (text)).name;
    if (link.name.size() > (size_t) kMaxSongPath)
        link.name.clear();
    link.header = songHeaderOf (juce::JSON::parse (text));
    bank.setSongLink (link);
    if (! hasWork || useWorking) // saved into another existing file, the working copy still holds the unsaved edits of the song
    {
        casalProcessor.songWorking.clear();
        casalProcessor.songClean = bank.snapshot();
    }
    pendingInfo.reset();
    songBase = juce::var();
    renameFrom.clear();
    for (int i = 0; i < kPatterns; ++i)
    {
        syncedChords[(size_t) i] = chordKey (bank.slot (i).snapshot());
        syncedKeys[(size_t) i] = keyKey (bank.slot (i).snapshot());
    }
    syncedTime = file.getLastModificationTime();
    diskChanged = false;
    refreshTracks();
    if (then)
    {
        if (hasUnsaved())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Song not loaded",
                                                    "Some changes are still unsaved. Save them before loading another song.");
        else
            then();
    }
    return true;
}

void CasalEditor::loadSongFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open song", songFile().existsAsFile() ? songFile() : userSongsDirectory(),
                                                   juce::String ("*") + kPresetExtension + ";*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<CasalEditor> (this)] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (safe != nullptr && file != juce::File())
                                  safe->openSongFile (file);
                          });
}

void CasalEditor::openSongFile (const juce::File& file)
{
    const auto fail = [] (const juce::String& why)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Song not loaded", why);
    };
    if (! file.existsAsFile() || file.getSize() > 4 * 1024 * 1024)
        return fail ("That file cannot be read (or is too big for a song).");

    juce::String why;
    auto song = readSongFile (file.loadFileAsString(), &why);
    if (! song)
        return fail (why);
    const int track = casalProcessor.trackToTake (*song, file, {}); // chosen, unless taken: a free one
    askBeforeReplacing ("Load song", "the song of the file",
                        [safe = juce::Component::SafePointer<CasalEditor> (this), track, file, shared = std::make_shared<LoadedSong> (std::move (*song))]
                        {
                            if (safe == nullptr)
                                return;
                            safe->applySong (std::move (*shared), track, file);
                            safe->casalProcessor.linkSongLoaded(); // the user's load: the Link tells the others
                        },
                        file);
}

bool CasalEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSongFile (juce::File (f)))
            return true;

    return false;
}

void CasalEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (const auto& f : files) // of several files, the first song counts
        if (const juce::File file (f); isSongFile (file))
        {
            closeLayer(); // an open window (Presets, Settings) would show what was there before
            return openSongFile (file);
        }
}

// What the song says about itself, as Trado's Save song as dialog: description, genre, use, energy, tempo and more tags. Written into the
// file by the next save; every field is optional, and none of it changes a sound (the tempo is the host's).
void CasalEditor::songInfoDialog (std::function<void()> then)
{
    SongInfo start = pendingInfo ? *pendingInfo : SongInfo();
    if (! pendingInfo)
    {
        juce::var root = baseOfSong();
        if (root.isVoid())
            root = casalProcessor.keptSongRoot();
        if (const auto f = songFile(); f.existsAsFile())
            root = juce::JSON::parse (f.loadFileAsString());
        start = songInfoOf (root);
    }
    static const char* const uses[] = { "", "background", "live", "dance", "rehearsal", "video", "game", "workout", "ceremony", "party", "study", "commercial" };
    juce::StringArray useItems { "(none)" };
    for (size_t i = 1; i < std::size (uses); ++i)
        useItems.add (uses[i]);
    if (! start.use.empty() && ! useItems.contains (juce::String::fromUTF8 (start.use.c_str())))
        useItems.add (juce::String::fromUTF8 (start.use.c_str())); // a use of its own, kept
    const juce::StringArray energyItems { "(none)", "1 calm", "2 easy", "3 medium", "4 driving", "5 intense" };
    juce::StringArray more;
    for (size_t i = 1; i < start.tags.size(); ++i)
        more.add (juce::String::fromUTF8 (start.tags[i].c_str()));

    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Song info", "What the Presets window shows and filters by. Every field is optional; the tempo is only information "
                                                                                      "(Casal follows the host's).", juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("name", juce::String::fromUTF8 (start.name.c_str()), "Name");
    window->addTextEditor ("description", juce::String::fromUTF8 (start.description.c_str()), "Description");
    window->addTextEditor ("genre", start.tags.empty() ? juce::String() : juce::String::fromUTF8 (start.tags.front().c_str()), "Genre (one word: rock, house...)");
    window->addComboBox ("use", useItems, "Use");
    window->addComboBox ("energy", energyItems, "Energy");
    window->addTextEditor ("bpm", start.bpm > 0 ? juce::String (start.bpm) : juce::String(), "Tempo it was made for (bpm, 30 to 300)");
    window->addTextEditor ("tags", more.joinIntoString (", "), "More tags (comma separated: dark, driving...)");
    window->getComboBoxComponent ("use")->setSelectedItemIndex (std::max (0, useItems.indexOf (juce::String::fromUTF8 (start.use.c_str()))), juce::dontSendNotification);
    window->getComboBoxComponent ("energy")->setSelectedItemIndex (std::clamp (start.energy, 0, 5), juce::dontSendNotification);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    infoWindow = window;
    infoSongMark = songMark();
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window, then] (int r)
    {
        if (r != 1 || safe == nullptr || safe->songMark() != safe->infoSongMark)
            return;
        SongInfo info;
        info.name = window->getTextEditorContents ("name").trim().toStdString();
        info.description = window->getTextEditorContents ("description").trim().toStdString();
        info.bpm = window->getTextEditorContents ("bpm").trim().getIntValue();
        const auto* use = window->getComboBoxComponent ("use");
        info.use = use->getSelectedItemIndex() > 0 ? use->getText().toStdString() : std::string();
        info.energy = window->getComboBoxComponent ("energy")->getSelectedItemIndex();
        juce::StringArray tags;
        tags.addTokens (window->getTextEditorContents ("genre").trim() + "," + window->getTextEditorContents ("tags"), ",", "");
        for (auto& t : tags)
            if (t.trim().isNotEmpty())
                info.tags.push_back (t.trim().toStdString());
        if (const auto why = validateSongInfo (info); why.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Song info", why);
            return;
        }
        safe->pendingInfo = info;
        if (then)
            then();
    }), true);
}

void CasalEditor::renameTrackDialog()
{
    const auto cur = currentTrackName();
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Rename track", "The name of the track this instance plays in the song (Bass, Chords, Violin...).",
                                                                         juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("name", juce::String::fromUTF8 (cur.c_str()));
    window->getTextEditor ("name")->setInputRestrictions (kMaxPartName);
    window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window] (int r)
    {
        if (r != 1 || safe == nullptr)
            return;
        const auto name = window->getTextEditorContents ("name").trim().toStdString();
        auto link = safe->bank.getSongLink();
        const auto oldName = safe->currentTrackName();
        if (name.empty() || ! validPartName (name) || name == oldName)
            return;
        if (std::find (safe->trackNames.begin(), safe->trackNames.end(), name) != safe->trackNames.end())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Track not renamed",
                                                    "A track named \"" + juce::String::fromUTF8 (name.c_str()) + "\" already exists in this song.");
            return;
        }
        const auto base = safe->ensureWorkingSong();
        if (const auto updated = casal::renameTrack (base, oldName, name))
            safe->casalProcessor.songWorking = *updated;
        link = safe->bank.getSongLink();
        link.track = name;
        safe->bank.setSongLink (link);
        safe->bank.setWantedTrack (name); // the chosen track has a new name
        safe->refreshTracks();
    }), true);
}

// What a chat returned, copied from the clipboard (C27, as Trado's Import song from clipboard): prose around the JSON, a ```json fence,
// typographic quotes and trailing commas are tolerated; anything invalid applies nothing and says why. A song with several tracks is kept
// (the selector lists them) until it is saved to a file.
void CasalEditor::importSongFromClipboard()
{
    const auto text = juce::SystemClipboard::getTextFromClipboard();
    const auto fail = [] (const juce::String& why)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Song not imported", why);
    };
    if (text.trim().isEmpty())
        return fail ("The clipboard is empty. Copy the reply of the chat (the JSON of the song) and try again.");
    if (text.getNumBytesAsUTF8() > (size_t) (4 * 1024 * 1024))
        return fail ("The clipboard text is too big for a song.");

    juce::String why;
    auto loaded = importSong (text, &why);
    if (! loaded)
        return fail (why);
    askBeforeReplacing ("Import song", "the first track of the song in the clipboard",
                        [safe = juce::Component::SafePointer<CasalEditor> (this), song = std::make_shared<LoadedSong> (std::move (*loaded))]
                        {
                            if (safe != nullptr)
                                safe->applySong (std::move (*song), 0, juce::File());
                        });
}

// Export as a.mid. Defaults directly to each part's real Song Mode bars (`defaultPartBars`) and the host's
// tempo and time signature without intermediate dialogs; Custom... offers manual bars/BPM override when needed.
namespace
{
juce::File makeCasalDragTempDir()
{
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Casal-export");
    base.createDirectory();
    for (const auto& old : juce::RangedDirectoryIterator (base, false, "*", juce::File::findDirectories))
        if (juce::Time::getCurrentTime() - old.getFile().getLastModificationTime() > juce::RelativeTime::days (1.0))
            old.getFile().deleteRecursively();

    const auto dir = base.getChildFile (juce::Uuid().toString());
    dir.createDirectory();
    return dir;
}
} // namespace

int CasalEditor::defaultExportBars() const
{
    const int active = bank.getActive();
    return defaultPartBars (pattern().snapshot(), casalProcessor.getHostBeatsPerBar(), bank.partBars (active));
}

double CasalEditor::defaultExportBpm() const
{
    const auto host = casalProcessor.getHostBpm();
    return host > 0.0 ? host : 120.0;
}

juce::String CasalEditor::partExportFileStem (int bars) const
{
    const int active = bank.getActive();
    const int resolvedBars = bars > 0 ? juce::jlimit (1, 256, bars) : defaultExportBars();
    return partMidiFileStem (songTitle(), juce::String::fromUTF8 (currentTrackName().c_str()), active, bank.partName (active), resolvedBars);
}

juce::String CasalEditor::songExportFileStem (int barsPerPart) const
{
    const int totalBars = totalSongBars (bank.snapshot(), barsPerPart, casalProcessor.getHostBeatsPerBar());
    return trackSongMidiFileStem (songTitle(), juce::String::fromUTF8 (currentTrackName().c_str()), totalBars);
}

bool CasalEditor::writePatternMidi (const juce::File& file, int bars, double bpm)
{
    const auto& named = bank.partName (bank.getActive());
    const auto name = named.empty() ? "Casal part " + std::to_string (bank.getActive() + 1) : named;
    return writeMidiFile (exportMidi (pattern(), library->shapes, bars, casalProcessor.getHostBeatsPerBar(), bpm, bank.getBendRange(), bank.getSlideMode(),
                                      bank.getPortaTime(), bank.getHostTranspose() + casalProcessor.getMidiTranspose(), name), file);
}

// The song as `ensureWorkingSong` would write it (the file as it is, or the working copy, with this track written in), but only to read it
// back for the multitrack export: it neither names the track, nor clears `renameFrom`, nor stores the working copy, so the instance does not
// turn into "unsaved" by exporting.
std::optional<casal::LoadedSong> CasalEditor::songForExport (juce::String& why, std::string& trackName) const
{
    auto link = bank.getSongLink();
    if (link.track.empty())
        link.track = "Track 1";
    trackName = link.track;
    const auto text = writeSongFile (casalProcessor.songRootToWrite(), link.track, link.ownHarmony, bank.snapshot(), *library, syncedChords, syncedKeys, renameFrom);
    return readSongFile (text, &why);
}

juce::PopupMenu CasalEditor::buildExportMenu()
{
    const auto safe = juce::Component::SafePointer<CasalEditor> (this);
    const int partBars = defaultExportBars();
    const int songBars = totalSongBars (bank.snapshot(), 0, casalProcessor.getHostBeatsPerBar());
    const bool canMulti = trackNames.size() > 1 || songText().isNotEmpty();

    juce::PopupMenu menu;
    menu.addItem ("Active part (" + juce::String (partBars) + "b)...", true, false, [safe] { if (safe != nullptr) safe->exportMidiDialog(); });
    menu.addItem ("Whole song (" + juce::String (songBars) + "b)...", true, false, [safe] { if (safe != nullptr) safe->exportSongMidiDialog (false); });
    menu.addItem ("Whole song (All tracks, multitrack)...", canMulti, false, [safe] { if (safe != nullptr) safe->exportSongMidiDialog (true); });
    menu.addSeparator();
    menu.addItem ("Custom...", true, false, [safe] { if (safe != nullptr) safe->customExportDialog(); });
    return menu;
}

void CasalEditor::exportMidiDialog (int bars, double bpm)
{
    const int resolvedBars = bars > 0 ? juce::jlimit (1, 256, bars) : defaultExportBars();
    const double resolvedBpm = bpm > 0.0 ? juce::jlimit (20.0, 400.0, bpm) : defaultExportBpm();
    const auto suggestion = exportDirectory.getChildFile (partExportFileStem (resolvedBars) + ".mid");

    chooser = std::make_unique<juce::FileChooser> ("Export part MIDI", suggestion, "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                        [safe = juce::Component::SafePointer<CasalEditor> (this), resolvedBars, resolvedBpm] (const juce::FileChooser& fc)
                        {
                            auto file = fc.getResult();
                            if (safe == nullptr || file == juce::File())
                                return;
                            if (! file.hasFileExtension ("mid"))
                                file = file.withFileExtension ("mid");
                            safe->exportDirectory = file.getParentDirectory();
                            if (! safe->writePatternMidi (file, resolvedBars, resolvedBpm))
                                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI not exported",
                                                                        "Could not write " + file.getFullPathName());
                        });
}

void CasalEditor::exportSongMidiDialog (bool multiTrack, int barsPerPart, double bpm)
{
    const int resolvedBarsPerPart = juce::jlimit (0, 64, barsPerPart);
    const double resolvedBpm = bpm > 0.0 ? juce::jlimit (20.0, 400.0, bpm) : defaultExportBpm();
    const int beatsPerBar = casalProcessor.getHostBeatsPerBar();

    juce::String stem;
    if (multiTrack)
    {
        juce::String why;
        std::string trackName;
        int totalBars = totalSongBars (bank.snapshot(), resolvedBarsPerPart, beatsPerBar);
        if (const auto loaded = songForExport (why, trackName))
        {
            const LiveTrack live { loaded->trackIndex (trackName), &bank, &library->shapes, casalProcessor.getMidiTranspose() };
            totalBars = totalMultiTrackSongBars (*loaded, resolvedBarsPerPart, beatsPerBar, live);
        }
        stem = allTracksMidiFileStem (songTitle(), totalBars);
    }
    else
    {
        stem = songExportFileStem (resolvedBarsPerPart);
    }

    const auto suggestion = exportDirectory.getChildFile (stem + ".mid");
    chooser = std::make_unique<juce::FileChooser> (multiTrack ? "Export multitrack song MIDI" : "Export whole song MIDI", suggestion, "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                        [safe = juce::Component::SafePointer<CasalEditor> (this), multiTrack, resolvedBarsPerPart, resolvedBpm] (const juce::FileChooser& fc)
                        {
                            auto file = fc.getResult();
                            if (safe == nullptr || file == juce::File())
                                return;
                            if (! file.hasFileExtension ("mid"))
                                file = file.withFileExtension ("mid");
                            safe->exportDirectory = file.getParentDirectory();
                            const int bpb = safe->casalProcessor.getHostBeatsPerBar();
                            bool ok = false;
                            if (multiTrack)
                            {
                                juce::String why;
                                std::string trackName;
                                if (const auto loaded = safe->songForExport (why, trackName))
                                {
                                    // This instance's track as it plays (pinned voice, Transpose), C135, C152.
                                    const LiveTrack live { loaded->trackIndex (trackName), &safe->bank, &safe->library->shapes, safe->casalProcessor.getMidiTranspose() };
                                    ok = writeMidiFile (exportMultiTrackSongMidi (*loaded, resolvedBarsPerPart, bpb, resolvedBpm, live), file);
                                }
                                else
                                {
                                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI not exported",
                                                                            "Could not read the song to export: " + why);
                                    return;
                                }
                            }
                            else
                            {
                                ok = writeMidiFile (exportSongMidi (safe->bank, safe->library->shapes, resolvedBarsPerPart, bpb, resolvedBpm,
                                                                    safe->casalProcessor.getMidiTranspose()), file);
                            }
                            if (! ok)
                                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI not exported",
                                                                        "Could not write " + file.getFullPathName());
                        });
}

void CasalEditor::exportTrackSongMidiDialog (int trackIndex)
{
    juce::String why;
    std::string liveTrackName;
    const auto loaded = songForExport (why, liveTrackName);
    const int resolvedIndex = (loaded && trackIndex >= 0 && trackIndex < (int) trackNames.size())
                                  ? loaded->trackIndex (trackNames[(size_t) trackIndex])
                                  : -1;
    if (! loaded || resolvedIndex < 0)
    {
        exportSongMidiDialog (false);
        return;
    }

    const int beatsPerBar = casalProcessor.getHostBeatsPerBar();
    const double bpm = defaultExportBpm();
    const LiveTrack live { loaded->trackIndex (liveTrackName), &bank, &library->shapes, casalProcessor.getMidiTranspose() };
    const int totalBars = totalMultiTrackSongBars (*loaded, 0, beatsPerBar, live);
    const auto trackLabel = juce::String::fromUTF8 (loaded->tracks[(size_t) resolvedIndex].name.c_str());
    const auto suggestion = exportDirectory.getChildFile (trackSongMidiFileStem (songTitle(), trackLabel, totalBars) + ".mid");

    chooser = std::make_unique<juce::FileChooser> ("Export " + trackLabel + " MIDI", suggestion, "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                        [safe = juce::Component::SafePointer<CasalEditor> (this), targetName = loaded->tracks[(size_t) resolvedIndex].name, bpm] (const juce::FileChooser& fc)
                        {
                            auto file = fc.getResult();
                            if (safe == nullptr || file == juce::File())
                                return;
                            if (! file.hasFileExtension ("mid"))
                                file = file.withFileExtension ("mid");
                            safe->exportDirectory = file.getParentDirectory();
                            juce::String err;
                            std::string liveName;
                            if (const auto song = safe->songForExport (err, liveName))
                            {
                                const int idx = song->trackIndex (targetName);
                                if (idx < 0)
                                    return;
                                const LiveTrack lv { song->trackIndex (liveName), &safe->bank, &safe->library->shapes, safe->casalProcessor.getMidiTranspose() };
                                const bool ok = writeMidiFile (exportSongTrackMidi (*song, idx, 0, safe->casalProcessor.getHostBeatsPerBar(), bpm, lv), file);
                                if (! ok)
                                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI not exported",
                                                                            "Could not write " + file.getFullPathName());
                            }
                            else
                            {
                                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI not exported",
                                                                        "Could not read the song to export: " + err);
                            }
                        });
}

void CasalEditor::customExportDialog()
{
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Custom MIDI export",
                                                                         "Override bar length and tempo. Bars = 0 uses each part's real bars.",
                                                                         juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("bars", "0", "Bars per part (0 = auto, 1-64)");
    window->addTextEditor ("tempo", juce::String (defaultExportBpm(), 2), "Tempo in BPM (20-400)");
    window->addButton ("Active part...", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Whole song...", 2);
    if (trackNames.size() > 1 || songText().isNotEmpty())
        window->addButton ("All tracks...", 3);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([window, safe = juce::Component::SafePointer<CasalEditor> (this)] (int result)
    {
        if (safe == nullptr || result <= 0)
            return;
        const int bars = juce::jlimit (0, 64, window->getTextEditorContents ("bars").getIntValue());
        const double bpm = juce::jlimit (20.0, 400.0, window->getTextEditorContents ("tempo").getDoubleValue());
        if (result == 1)
            safe->exportMidiDialog (bars, bpm);
        else if (result == 2)
            safe->exportSongMidiDialog (false, bars, bpm);
        else if (result == 3)
            safe->exportSongMidiDialog (true, bars, bpm);
    }), true);
}

// Drag the .mid out of the window onto the host (as Trado's handle). A temporary file in its own subfolder, named by a UUID, so two
// instances never delete each other's file; subfolders older than a day are swept first.
void CasalEditor::dragMidiToHost()
{
    const int bars = defaultExportBars();
    const auto file = makeCasalDragTempDir().getChildFile (partExportFileStem (bars) + ".mid");
    if (writePatternMidi (file, bars, defaultExportBpm()))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ valongo::externalDragFileEntry (file) }, false, &midiHandle);
}

void CasalEditor::dragSongMidiToHost()
{
    const auto file = makeCasalDragTempDir().getChildFile (songExportFileStem (0) + ".mid");
    const auto midi = exportSongMidi (bank, library->shapes, 0, casalProcessor.getHostBeatsPerBar(), defaultExportBpm(),
                                     casalProcessor.getMidiTranspose());
    if (writeMidiFile (midi, file))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ valongo::externalDragFileEntry (file) }, false, &midiHandle);
}

void CasalEditor::dragTrackSongMidiToHost (int trackIndex, juce::Component* source)
{
    juce::String why;
    std::string liveTrackName;
    const auto loaded = songForExport (why, liveTrackName);
    const int resolvedIndex = (loaded && trackIndex >= 0 && trackIndex < (int) trackNames.size())
                                  ? loaded->trackIndex (trackNames[(size_t) trackIndex])
                                  : -1;
    if (! loaded || resolvedIndex < 0)
    {
        dragSongMidiToHost();
        return;
    }

    const int beatsPerBar = casalProcessor.getHostBeatsPerBar();
    const double bpm = defaultExportBpm();
    const LiveTrack live { loaded->trackIndex (liveTrackName), &bank, &library->shapes, casalProcessor.getMidiTranspose() };
    const int totalBars = totalMultiTrackSongBars (*loaded, 0, beatsPerBar, live);
    const auto trackLabel = juce::String::fromUTF8 (loaded->tracks[(size_t) resolvedIndex].name.c_str());
    const auto file = makeCasalDragTempDir().getChildFile (trackSongMidiFileStem (songTitle(), trackLabel, totalBars) + ".mid");
    const auto midi = exportSongTrackMidi (*loaded, resolvedIndex, 0, beatsPerBar, bpm, live);
    if (writeMidiFile (midi, file))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ valongo::externalDragFileEntry (file) }, false, source != nullptr ? source : &midiHandle);
}

void CasalEditor::dragAllTracksMidiToHost (juce::Component* source)
{
    juce::String why;
    std::string liveTrackName;
    const auto loaded = songForExport (why, liveTrackName);
    if (! loaded)
        return;

    const int beatsPerBar = casalProcessor.getHostBeatsPerBar();
    const double bpm = defaultExportBpm();
    const LiveTrack live { loaded->trackIndex (liveTrackName), &bank, &library->shapes, casalProcessor.getMidiTranspose() };
    const int totalBars = totalMultiTrackSongBars (*loaded, 0, beatsPerBar, live);
    const auto file = makeCasalDragTempDir().getChildFile (allTracksMidiFileStem (songTitle(), totalBars) + ".mid");
    const auto midi = exportMultiTrackSongMidi (*loaded, 0, beatsPerBar, bpm, live);
    if (writeMidiFile (midi, file))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ valongo::externalDragFileEntry (file) }, false, source != nullptr ? source : &midiHandle);
}

void CasalEditor::fileMenu()
{
    juce::PopupMenu m;
    // The same order and names as Trado's File menu: the song loaded, save, import, the .mid files, the folders; then what is Casal's own.
    const auto title = songTitle();
    m.addItem (100, title.isEmpty() ? juce::String ("No song loaded") : "Song: " + title + (bank.getSongLink().factory.empty() ? "" : " (factory)"), false, false);
    m.addSeparator();
    m.addItem (20, "New song");
    m.addItem (2, "Open...");
    m.addSeparator();
    m.addItem (1, "Save");
    m.addItem (9, "Save as...");
    m.addSeparator();
    m.addItem (17, "Song info...");
    m.addItem (4, "Import song from clipboard");
    juce::PopupMenu folders;
    folders.addItem (16, "Songs");
    folders.addItem (6, "User data");
    m.addSubMenu ("Open folder", folders);
    if (const auto discarded = casalProcessor.getUserDataDiscards().size() + synthTable.discarded.size(); discarded > 0)
        m.addItem (7, "User data: " + juce::String ((int) discarded) + " file(s) discarded...");
    m.addSeparator();
    m.addItem (8, "Import a .mid into this part...");
    m.addSubMenu ("Export .mid", buildExportMenu());
    m.addSeparator();
    m.addItem (18, "Randomize all lanes (no style)");
    m.addSeparator();
    m.addItem (14, "Browse presets...");
    m.addItem (15, "Settings...");
    trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetComponent (&fileButton),
                                      [safe = juce::Component::SafePointer<CasalEditor> (this)] (int r)
                                      {
                                          if (safe == nullptr || r == 0 || r == 100)
                                              return;
                                          if (r == 1)
                                              safe->saveSong (false);
                                          else if (r == 9)
                                              safe->saveSong (true);
                                          else if (r == 2)
                                              safe->loadSongFile();
                                          else if (r == 14)
                                              safe->openBrowser (BrowserKind::Song);
                                          else if (r == 15)
                                              safe->openSettingsWindow();
                                          else if (r == 4)
                                              safe->importSongFromClipboard();
                                          else if (r == 6)
                                              safe->openUserDataFolder();
                                          else if (r == 16)
                                              safe->openSongsFolder();
                                          else if (r == 17)
                                              safe->songInfoDialog();
                                          else if (r == 7)
                                              safe->showUserDataDiscards();
                                          else if (r == 8)
                                              safe->importMidiDialog();
                                          else if (r == 18)
                                              safe->randomizeAll();
                                          else if (r == 20)
                                              safe->openNewSongSheet();
                                          else if (r == 21)
                                              safe->exportSongMidiDialog (false);
                                          else if (r == 22)
                                              safe->exportSongMidiDialog (true);
                                          else if (r == 3)
                                              safe->exportMidiDialog();
                                      });
}

// The user's data folder: created with its table folders on the first request, so there is a place to drop files in.
void CasalEditor::openUserDataFolder()
{
    const auto dir = userdata::defaultDirectory();
    for (const auto* table : datafiles::kTables)
        dir.getChildFile (userdata::folderOf (table)).createDirectory();
    dir.getChildFile ("Synths").createDirectory(); // the synth profiles
    if (! dir.startAsProcess())
        dir.revealToUser();
}

// The user's songs folder: created on the first request; what is saved there appears as "Yours" in the Presets window.
void CasalEditor::openSongsFolder()
{
    const auto dir = userSongsDirectory();
    dir.createDirectory();
    if (! dir.startAsProcess())
        dir.revealToUser();
}

// The files of the user's data folder that were not loaded, each with its reason.
void CasalEditor::showUserDataDiscards()
{
    juce::String text;
    for (const auto& d : casalProcessor.getUserDataDiscards())
        text += d.file + ": " + d.reason + "\n";
    for (const auto& d : synthTable.discarded)
        text += "synths/" + d.file + ": " + d.reason + "\n";
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "User data discarded",
                                            text + "\nThe other files were loaded. Fix them and create a new Casal to load them again.");
}

// The browser windows: a layer over the editor in the frame the plugins share. Progressions are the main use (the Progression button and
// its ◀ ▶), then figures and styles from the Generate panel. Choosing writes at once; Esc changes nothing.
void CasalEditor::closeLayer()
{
    if (layer == nullptr)
        return;
    absorbReceivedHarmony(); // Cancel in the style browser keeps what came meanwhile
    if (liveVisit) // a live browser went away without Done (Cancel, Esc, another window): the part is put back as it was
    {
        liveVisit = false;
        if (bank.getActive() == liveVisitSlot)
        {
            const bool strumChanged = pattern().getStrum() != liveVisitStrum;
            pattern().load (liveVisitBefore.snap);
            if (strumChanged)
                casalProcessor.setStrumFromEditor (liveVisitStrum);
            bank.setRecipe (liveVisitSlot, liveVisitBefore.recipe);
            onActivePatternChanged();
        }
        if (liveVisitKeys)
            writeSongKeys (*liveVisitKeys);
    }
    liveVisitKeys.reset();
    layer->setVisible (false);
    removeChildComponent (layer.get());
    juce::MessageManager::callAsync ([owned = std::shared_ptr<trado::ui::WindowLayer> (std::move (layer))] {}); // it may be closing from its own callback
}

std::vector<browser::Entry> CasalEditor::progressionEntries() const
{
    const auto& table = library->progressions;
    const auto snap = pattern().snapshot();
    const auto& alternatives = partAlternatives[(size_t) bank.getActive()];
    const auto& factory = factoryLibrary()->progressions.names;
    std::vector<browser::Entry> out;
    for (int i = 0; i < table.size(); ++i)
    {
        const auto& p = table.items[(size_t) i];
        browser::Entry e;
        e.id = table.names.id[(size_t) i];
        e.name = table.names.name[(size_t) i] + (p.simplified ? " (simplified)" : "");
        e.group = table.names.category[(size_t) i];
        e.tags = p.tags;
        // The songs a progression is known from are in the detail, not in the search: a search for a song would list progressions.
        e.origin = factory.indexOf (e.id) >= 0 ? browser::Origin::factory : table.names.category[(size_t) i] == "song" ? browser::Origin::song : browser::Origin::yours; // "song": the file brought it
        e.fitsKey = progressionFitsKey (p, library->qualities, snap.mode);
        e.forPart = std::find (alternatives.begin(), alternatives.end(), e.id) != alternatives.end();
        out.push_back (std::move (e));
    }
    return out;
}

// The button says which progression the chord lane holds: the one whose chords, steps and default length it matches (any of the library,
// so it also knows one that was loaded with a song). "Progression..." when the lane is its own.
void CasalEditor::updateProgressionButton()
{
    const auto& table = library->progressions;
    const auto& pat = pattern();
    const auto matches = [&] (int i)
    {
        const auto& p = table.items[(size_t) i];
        if (p.length != pat.chordLength() || p.stepsPerChord != pat.stepsPerChord())
            return false;
        for (int c = 0; c < p.length; ++c)
            if (p.degree[(size_t) c] != pat.chordDegree (c) || p.quality[(size_t) c] != pat.chordQuality (c) || p.steps[(size_t) c] != pat.chordSteps (c))
                return false;
        return true;
    };
    int found = -1;
    if (lastProgression >= 0 && lastProgression < table.size() && matches (lastProgression))
        found = lastProgression;
    for (int i = 0; found < 0 && i < table.size(); ++i)
        if (matches (i))
            found = i;
    if (found >= 0)
        harmony->setProgressionName (juce::String::fromUTF8 (table.names.name[(size_t) found].c_str())
                                            + (table.items[(size_t) found].simplified ? " (simplified)" : ""), true);
    else
        harmony->setProgressionName ("Progression...", false);
}

// The songs of the Presets window as browser entries (the factory ones, then the user's); fills `songItems`, which the window and the arrows index.
std::vector<browser::Entry> CasalEditor::songEntries()
{
    songItems = allSongTemplates();
    std::vector<browser::Entry> entries;
    for (const auto& s : songItems)
    {
        browser::Entry e;
        e.origin = s.yours ? browser::Origin::yours : browser::Origin::factory;
        e.id = s.id;
        e.name = s.name;
        e.group = s.category;
        e.tags = s.tags;
        e.text = s.description;
        const int parts = (int) s.partNames.size();
        for (const auto& n : s.partNames)
            e.text += " " + n;
        for (const auto& n : s.trackNames)
            e.text += " " + n;
        const std::string tempo = songfacets::tempoBand (s.bpm), energy = songfacets::energyLabel (s.energy);
        e.text += " " + s.use;
        if (! s.use.empty())
            e.facets.push_back ({ "Use", { s.use } });
        if (! tempo.empty())
            e.facets.push_back ({ "Tempo", { tempo } });
        if (! energy.empty())
            e.facets.push_back ({ "Energy", { energy } });
        e.cells = { s.use, s.bpm > 0 ? std::to_string (s.bpm) : std::string(), energy, parts > 0 ? std::to_string (parts) : std::string(),
                    s.yours ? "Yours" : "Factory" };
        entries.push_back (std::move (e));
    }
    return entries;
}

int CasalEditor::loadedSongIndex() const
{
    const auto link = bank.getSongLink();
    for (size_t i = 0; i < songItems.size(); ++i)
    {
        const auto& s = songItems[i];
        if (s.yours ? s.file.getFullPathName().toStdString() == link.path : ! link.factory.empty() && s.id == link.factory)
            return (int) i;
    }
    return -1;
}

void CasalEditor::stepSong (int direction)
{
    const auto entries = songEntries();
    const int next = browser::step (entries, songFilter, loadedSongIndex(), direction);
    if (next < 0)
        return;
    useSongTemplate (next); // it asks first when something is written: a song replaces all 32 parts and cannot be undone
}

void CasalEditor::stepProgression (int direction)
{
    const auto entries = progressionEntries();
    const int next = browser::step (entries, progressionFilter, lastProgression, direction);
    if (next < 0)
        return;
    lastProgression = next;
    applyProgression (next);
}

// A template song: this instance gets one track, complete (trackFor, C102); the others wait in the selector for the other instances. It
// replaces all 32 parts, so the user is asked first when there is something in them (it cannot be undone).
void CasalEditor::useSongTemplate (int index)
{
    const auto& all = songItems;
    if (index < 0 || index >= (int) all.size())
        return;
    // A copy: saving first can change the list (a new file in the user's folder).
    const auto apply = [safe = juce::Component::SafePointer<CasalEditor> (this), item = all[(size_t) index]]
    {
        if (safe == nullptr)
            return;
        // A song of the user's folder is read again: "Save, then load" may have just written it.
        auto song = readSongFile (item.yours && item.file.existsAsFile() ? item.file.loadFileAsString() : item.text);
        if (! song)
            return;
        // A song of the user's folder stays linked to its file, as with Load song...; a factory one is a new song.
        const auto factoryId = item.yours ? std::string() : item.id;
        const int track = safe->casalProcessor.trackToTake (*song, item.file, factoryId); // chosen, unless taken: a free one
        safe->applySong (std::move (*song), track, item.file, false, factoryId);
        safe->casalProcessor.linkSongLoaded(); // the user's load: the Link tells the others
    };
    bool anything = false;
    for (int i = 0; i < kPatterns; ++i)
        anything = anything || bank.slot (i).hasNotes();
    if (! anything && ! hasUnsaved())
        return apply();
    const auto name = juce::String::fromUTF8 (all[(size_t) index].name.c_str());
    const auto& item = all[(size_t) index];
    askBeforeReplacing ("Load song \"" + name + "\"", "\"" + name + "\"", apply, item.yours ? item.file : juce::File());
}

void CasalEditor::openBrowser (BrowserKind kind, int cell)
{
    const bool same = layer != nullptr && dynamic_cast<casal::ui::Browser*> (layer.get()) != nullptr;
    closeLayer();
    if (same && layer == nullptr && lastBrowserKind == (int) kind)
    {
        lastBrowserKind = -1;
        return; // the same button again closes it
    }
    lastBrowserKind = (int) kind;

    // Styles and progressions saved to the user's folder since this instance was created (by Pazo, another instance or by hand) are listed too.
    if (kind == BrowserKind::Style || kind == BrowserKind::Progression)
        adoptLibrary (usersave::libraryWithNewFiles (*casalProcessor.getLibrary(), userdata::defaultDirectory(), kind == BrowserKind::Style ? "styles" : "progressions"));

    const auto snap = pattern().snapshot();
    const auto keyText = juce::String (tonicName (snap.root, snap.mode)) + " " + scaleDef (snap.mode).name;
    casal::ui::Browser::Options options;
    std::vector<browser::Entry> entries;
    std::function<casal::ui::Browser::Detail (int)> detail;
    browser::Filter* filter = nullptr;
    if (kind >= BrowserKind::Key)
    {
        const auto view = casal::fieldlist::viewOf ((casal::fieldlist::Field) ((int) kind - (int) BrowserKind::Key));
        filter = &casalProcessor.browserViews[(size_t) (casal::browserviews::key + (int) view)];
    }
    cell = std::clamp (cell, 0, std::max (snap.chordLength, 1) - 1);
    std::function<void (int)> use;
    int currentStyle = -1;
    const auto lib = library; // the window may outlive a change of library: it keeps this one
    const auto joinText = [] (const std::vector<std::string>& v, const char* sep)
    {
        juce::StringArray a;
        for (const auto& s : v)
            a.add (juce::String::fromUTF8 (s.c_str()));
        return a.joinIntoString (sep);
    };

    if (kind == BrowserKind::Progression)
    {
        options = { "Progressions", "progression", "Tags", true, ! partAlternatives[(size_t) bank.getActive()].empty(), keyText, {}, {} };
        entries = progressionEntries();
        filter = &progressionFilter;
        detail = [lib, snap, joinText] (int i) -> casal::ui::Browser::Detail
        {
            const auto& p = lib->progressions.items[(size_t) i];
            casal::ui::Browser::Detail d;
            d.line = juce::String::fromUTF8 (lib->progressions.names.category[(size_t) i].c_str()) + trado::ui::dot() + juce::String (p.length)
                     + (p.length == 1 ? " chord" : " chords") + trado::ui::dot() + juce::String (p.stepsPerChord) + " steps each"
                     + (p.scale >= 0 ? trado::ui::dot() + "suggests " + scaleDef (p.scale).name : juce::String());
            d.paint = [lib, snap, joinText, i] (juce::Graphics& g, juce::Rectangle<int> area)
            {
                const auto& p = lib->progressions.items[(size_t) i];
                juce::StringArray names;
                for (int c = 0; c < p.length; ++c)
                    names.add (juce::String::fromUTF8 (chordLabel (lib->qualities, snap.root, snap.mode, p.degree[(size_t) c], p.quality[(size_t) c], Diatonic, 0, prefersFlats (snap.root, snap.mode)).name.c_str())
                               + (p.borrowed[(size_t) c] ? "*" : ""));
                trado::ui::paintSectionTitle (g, area.removeFromTop (20), "IN THE KEY OF THE PART");
                g.setColour (trado::ui::palette().text);
                g.setFont (juce::FontOptions (14.0f));
                const auto text = names.joinIntoString ("   ");
                g.drawFittedText (text, area.removeFromTop (60), juce::Justification::topLeft, 3, 1.0f);
                if (! p.songs.empty())
                {
                    trado::ui::paintSectionTitle (g, area.removeFromTop (22), "SONGS");
                    g.setColour (trado::ui::palette().textDim);
                    g.setFont (juce::FontOptions (12.5f));
                    g.drawFittedText (joinText (p.songs, "\n"), area.removeFromTop (110), juce::Justification::topLeft, 8, 1.0f);
                }
                if (std::any_of (p.borrowed.begin(), p.borrowed.begin() + p.length, [] (bool b) { return b; }))
                {
                    g.setColour (trado::ui::palette().textDim);
                    g.drawFittedText ("* borrowed from another key, on purpose", area.removeFromTop (30), juce::Justification::topLeft, 2, 1.0f);
                }
            };
            return d;
        };
        use = [this] (int i) { lastProgression = i; applyProgression (i); };
    }
    else if (kind == BrowserKind::Song)
    {
        // As Trado's Presets window: Genre, Use, Tempo, Energy and Parts as tags and columns, and the song's own tags.
        options = { "Presets", "preset", {}, false, false, {}, "Load file...", [this] { closeLayer(); loadSongFile(); } };
        options.groupTitle = "Genre";
        options.columns = { { "Use", 84 }, { "BPM", 48 }, { "Energy", 112 }, { "Parts", 48 }, { "Source", 64 } };
        options.facetOrder = { { "Use", {} }, { "Tempo", { "Slow", "Mid", "Fast", "Very fast" } },
                               { "Energy", { "1 calm", "2 easy", "3 medium", "4 driving", "5 intense" } } };
        // The same open panel as Trado's Presets window: Genre, Use and Energy as cards, Tempo beside the filter search; the closed bar shows Use and Tempo.
        options.explore = true;
        options.exploreOrder = { "Genre", "Use", "Energy", "Tempo" };
        options.exploreCompact = { 1, 3 };
        options.exploreInline = 3;
        options.originChips = false; options.searchBy = "name, genre, use or style";
        entries = songEntries();
        currentStyle = loadedSongIndex(); // the window opens on the loaded song
        filter = &songFilter;
        songFilter.facets.erase ("Parts");                                   // a view saved by an older build: Parts, the song tags and the origin chips are not filters here any more
        songFilter.tags.clear();
        songFilter.factory = songFilter.yours = songFilter.song = false;
        detail = [this, joinText] (int i) -> casal::ui::Browser::Detail
        {
            const auto& s = songItems[(size_t) i];
            casal::ui::Browser::Detail d;
            const auto song = std::make_shared<std::optional<LoadedSong>> (readSongFile (s.text)); // read once per selection: the painter runs on every repaint
            d.line = juce::String (s.category) + (s.bpm > 0 ? trado::ui::dot() + juce::String (s.bpm) + " bpm" : juce::String())
                   + (! s.use.empty() ? trado::ui::dot() + juce::String (s.use) : juce::String())
                   + (*song ? trado::ui::dot() + juce::String ((int) (*song)->tracks.size()) + " tracks" : juce::String());
            d.paint = [this, joinText, i, song] (juce::Graphics& g, juce::Rectangle<int> area)
            {
                const auto& tpl = songItems[(size_t) i];
                if (const auto& loaded = *song)
                    for (const auto& track : (*loaded).tracks)
                    {
                        // the first part that has notes in the first track that has any
                        const int slot = firstPartWithNotes (track.bank);
                        if (slot < 0)
                            continue;
                        const auto& trLib = (*loaded).library != nullptr ? *(*loaded).library : *library;
                        paintBrowserCard (g, area, "FIRST PART OF " + juce::String::fromUTF8 (track.name.c_str()).toUpperCase(),
                                          songViewCellOf (track.bank.patterns[(size_t) slot], track.bank.recipes[(size_t) slot], trLib),
                                          trackRoleColour (roles::inferRole (track.name, PlayChords)));
                        break;
                    }
                g.setColour (trado::ui::palette().textDim);
                g.setFont (juce::FontOptions (12.5f));
                g.drawFittedText (juce::String::fromUTF8 (tpl.description.c_str()), area.removeFromTop (64), juce::Justification::topLeft, 4, 1.0f);
                if (const auto& loaded = *song)
                {
                    const auto* song = &*loaded;
                    std::vector<std::pair<juce::String, juce::String>> parts, tracks;
                    for (int p = 0; p < kPatterns; ++p)
                        if (! song->partNames[(size_t) p].empty())
                        {
                            juce::String chords;
                            if (song->partChords[(size_t) p])
                                chords = juce::String (song->partChords[(size_t) p]->chordLength) + " chords";
                            if (song->partKeys[(size_t) p])
                                chords += (chords.isEmpty() ? "" : ", ") + juce::String (tonicName (song->partKeys[(size_t) p]->root, song->partKeys[(size_t) p]->mode)) + " " + scaleDef (song->partKeys[(size_t) p]->mode).name;
                            parts.push_back ({ juce::String::fromUTF8 (song->partNames[(size_t) p].c_str()), chords });
                        }
                    for (const auto& t : song->tracks)
                        tracks.push_back ({ juce::String::fromUTF8 (t.name.c_str()), t.ownHarmony ? "own chords" : "the parts' chords" });
                    trado::ui::paintSectionTitle (g, area.removeFromTop (22), "PARTS");
                    const int h = (int) parts.size() * 22 + 6;
                    trado::ui::paintFacts (g, area.removeFromTop (h), parts);
                    trado::ui::paintSectionTitle (g, area.removeFromTop (22), "TRACKS (ONE INSTANCE EACH)");
                    trado::ui::paintFacts (g, area, tracks);
                }
            };
            return d;
        };
        use = [this] (int i) { useSongTemplate (i); };
    }
    else if (kind == BrowserKind::Style)
    {
        options = { "Styles", "style", "Tags", false, false, {}, {}, {} };
        options.explore = true;
        options.groupTitle = "Genre";
        options.columns = { { "Type", 84 }, { "Energy", 76 }, { "Variants", 64 } };
        options.facetOrder = { { "Type", { "Chords", "Strum", "Arpeggio", "Bass", "Melody", "Pad" } },
                               { "Character", {} },
                               { "Energy", { "1 calm", "2 easy", "3 medium", "4 driving", "5 intense" } },
                               { "Variants", { "1 pattern", "several variants" } },
                               { "Voicing", {} }, { "Strum", {} }, { "Passing chord", {} } };
        entries = styleEntries();
        filter = &styleFilter;
        detail = [lib] (int i) -> casal::ui::Browser::Detail
        {
            const auto& s = lib->styles.items[(size_t) i];
            casal::ui::Browser::Detail d;
            d.line = juce::String (lib->styles.names.category[(size_t) i]) + trado::ui::dot()
                     + (s.kind >= 0 ? juce::String (kFigureKinds[s.kind]) + trado::ui::dot() : juce::String())
                     + (s.energy > 0 ? juce::String (songfacets::energyLabel (s.energy)) + trado::ui::dot() : juce::String())
                     + juce::String (s.numFigures()) + (s.numFigures() == 1 ? " pattern" : " variants") + (s.rate >= 0 ? trado::ui::dot() + preset::kRates[s.rate] : juce::String());
            d.paint = [lib, i] (juce::Graphics& g, juce::Rectangle<int> area)
            {
                const auto& s = lib->styles.items[(size_t) i];
                const auto& f = s.variants.front();
                std::vector<std::pair<juce::String, juce::String>> facts;
                for (int l = 0; l < kLanes; ++l)
                    if (f.set[(size_t) l])
                        facts.push_back ({ preset::kLaneKeys[l], juce::String (f.length[(size_t) l]) + (f.length[(size_t) l] == 1 ? " step" : " steps") });
                facts.push_back ({ "voice", f.voice == VoiceChord ? "chord" : f.voice == VoiceMono ? "one note" : "as the part has it" });
                const bool twoColumns = facts.size() > 6;
                const auto factRows = twoColumns ? (facts.size() + 1) / 2 : facts.size();
                auto factArea = area.removeFromBottom (juce::jmin (area.getHeight(), 20 + 22 * static_cast<int> (factRows)));
                paintBrowserCard (g, area, s.numFigures() > 1 ? "THE FIRST VARIANT" : "THE PATTERN", cellOfFigure (f, lib->styles.names.name[(size_t) i]),
                                  trackRoleColour (roleOfKind (s.kind)));
                if (! s.description.empty() && area.getHeight() > 0)
                {
                    g.setColour (trado::ui::palette().textDim);
                    g.setFont (juce::FontOptions (12.5f));
                    const int reserveVariants = s.numFigures() > 1 ? 50 : 0;
                    auto description = area.removeFromTop (juce::jlimit (0, 70, area.getHeight() - reserveVariants));
                    g.drawFittedText (juce::String::fromUTF8 (s.description.c_str()), description, juce::Justification::topLeft, 5, 1.0f);
                }
                if (s.numFigures() > 1 && area.getHeight() > 20)
                {
                    juce::StringArray names;
                    for (int v = 0; v < s.numFigures(); ++v)
                        names.add (s.variants[(size_t) v].name.empty() ? "Variant " + juce::String (v + 1) : juce::String::fromUTF8 (s.variants[(size_t) v].name.c_str()));
                    trado::ui::paintSectionTitle (g, area.removeFromTop (20), "THE SEED CHOOSES ONE OF");
                    g.setColour (trado::ui::palette().text);
                    g.setFont (juce::FontOptions (13.5f));
                    g.drawFittedText (names.joinIntoString (", "), area.withTrimmedBottom (6), juce::Justification::topLeft, 2, 1.0f);
                }
                trado::ui::paintSectionTitle (g, factArea.removeFromTop (20), s.numFigures() > 1 ? "LANES OF THE FIRST" : "LANES");
                if (twoColumns)
                {
                    auto left = factArea.removeFromLeft (factArea.getWidth() / 2);
                    const auto split = facts.begin() + static_cast<std::ptrdiff_t> (factRows);
                    trado::ui::paintFacts (g, left, { facts.begin(), split });
                    trado::ui::paintFacts (g, factArea, { split, facts.end() });
                }
                else
                    trado::ui::paintFacts (g, factArea, facts);
            };
            return d;
        };
        // C58, as Trado's style window: choosing in the table writes the style at once; Done keeps it, Cancel or Esc put the part back, and the
        // whole visit is one Undo (the history waits while the window is open).
        options.live = true;
        liveVisit = true;
        liveVisitSlot = bank.getActive();
        liveVisitStrum = pattern().getStrum();
        liveVisitBefore = PartState { pattern().snapshot(), bank.recipe (liveVisitSlot) };
        use = [this] (int i)
        {
            if (styleBox.getSelectedId() != i + 1)
                styleBox.setSelectedId (i + 1, juce::sendNotificationSync);
            liveVisit = false;
        };
        const auto& visitRecipe = bank.recipe (liveVisitSlot);
        currentStyle = visitRecipe.has() ? library->styles.names.indexOf (visitRecipe.style) : -1;
    }
    else
    {
        // The lists of the selectors: the same window as Progressions, with the category as the filter and the star of the favourites.
        // Apply, Return or a double click write the choice through the hidden model, which is one step of Undo; Cancel, Esc or a click outside write nothing.
        namespace fl = casal::fieldlist;
        const auto field = (fl::Field) ((int) kind - (int) BrowserKind::Key);
        const auto& factoryLib = *factoryLibrary();
        options.infoColumn = {};
        const auto spell = [snap] (int pc) { return juce::String (pitchClassName (((pc % 12) + 12) % 12, prefersFlats (snap.root, snap.mode))); };
        switch (field)
        {
            case fl::Field::Key:
            {
                options.title = casalProcessor.editorKeyWholeSong.load() ? "Key of the whole song" : "Key of this part";
                options.noun = "key";
                options.groupTitle = "Scale";
                browser::Facet tonics { "Tonic", {} };
                for (int t = 0; t < 12; ++t)
                    tonics.tags.push_back (casal::fieldlist::tonicTag (t));
                options.facetOrder.push_back (tonics);
                entries = fl::keyEntries();
                currentStyle = snap.root * kNumModes + snap.mode;
                if (casalProcessor.editorKeyWholeSong.load())
                {
                    settleEveryPart();
                    liveVisitKeys = songKeysOf (bank);
                }
                use = [this] (int i)
                {
                    const SongKey key { i / kNumModes, i % kNumModes };
                    if (liveVisitKeys) // always from the keys there were: trying several never joins two parts that modulate
                        writeSongKeys (songInKey (*liveVisitKeys, liveVisitSlot, key));
                    else
                        setKey (key.root, key.mode);
                };
                break;
            }
            case fl::Field::Length:
                options.title = "Length of every chord";
                options.noun = "length";
                options.groupTitle = "Fit";
                entries = fl::lengthEntries();
                currentStyle = snap.stepsPerChord - 1;
                use = [this] (int i) { pattern().setStepsPerChord (i + 1); harmony->refresh(); };
                break;
            case fl::Field::Shape:
                options.title = "Type of every chord";
                options.noun = "chord type";
                options.groupTitle = "Size";
                entries = fl::shapeEntries (lib->qualities, factoryLib.qualities, "In key");
                currentStyle = chordedit::defaultType (snap);
                use = [this] (int i)
                {
                    auto s = pattern().snapshot();
                    chordedit::setDefaultType (s, i);
                    pattern().load (s);
                    harmony->refresh();
                };
                break;
            case fl::Field::ChordType: // the type and the length of one chord: the same lists, with Auto or Default first
                options.title = "Type of chord " + juce::String (cell + 1);
                options.noun = "chord type";
                options.groupTitle = "Size";
                entries = fl::shapeEntries (lib->qualities, factoryLib.qualities, "Auto");
                currentStyle = snap.chordQuality[(size_t) cell];
                use = [this, cell] (int i)
                {
                    if (cell < pattern().chordLength())
                        pattern().setChord (cell, pattern().chordDegree (cell), i);
                    harmony->refresh();
                };
                break;
            case fl::Field::ChordLength:
                options.title = "Length of chord " + juce::String (cell + 1);
                options.noun = "length";
                options.groupTitle = "Fit";
                entries = fl::lengthEntries ("Default" + fl::middleDot() + std::to_string (snap.stepsPerChord) + (snap.stepsPerChord == 1 ? " step" : " steps"));
                currentStyle = snap.chordSteps[(size_t) cell];
                use = [this, cell] (int i)
                {
                    if (cell < pattern().chordLength())
                        pattern().setChordSteps (cell, i);
                    harmony->refresh();
                };
                break;
            case fl::Field::Voicing:
                options.title = "Spread";
                options.noun = "spread";
                entries = fl::namedEntries (lib->music.voicings, factoryLib.music.voicings);
                currentStyle = voicing.getSelectedId() - 1;
                use = [this] (int i) { voicing.setSelectedId (i + 1, juce::sendNotificationSync); };
                break;
            case fl::Field::Strum:
                options.title = "Strums";
                options.noun = "strum";
                entries = fl::namedEntries (lib->music.strums, factoryLib.music.strums, "No strum");
                currentStyle = strum.getSelectedId() - 1;
                use = [this] (int i) { strum.setSelectedId (i + 1, juce::sendNotificationSync); };
                break;
            default:
                options.title = "Passing chords";
                options.noun = "passing chord";
                entries = fl::namedEntries (lib->music.passing, factoryLib.music.passing, "No passing chord");
                currentStyle = passing.getSelectedId() - 1;
                use = [this] (int i) { passing.setSelectedId (i + 1, juce::sendNotificationSync); };
                break;
        }
        detail = [lib, snap, field, spell, cell] (int i) -> casal::ui::Browser::Detail
        {
            namespace fl = casal::fieldlist;
            casal::ui::Browser::Detail d;
            using Facts = std::vector<std::pair<juce::String, juce::String>>;
            const auto text = [] (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title, const juce::String& body, int lines)
            {
                trado::ui::paintSectionTitle (g, area.removeFromTop (20), title);
                g.setColour (trado::ui::palette().text);
                g.setFont (juce::FontOptions (14.0f));
                g.drawFittedText (body, area.removeFromTop (22 * lines), juce::Justification::topLeft, lines, 1.0f);
            };
            switch (field)
            {
                case fl::Field::Key:
                {
                    const int t = i / kNumModes, m = i % kNumModes;
                    const auto& sc = scaleDef (m);
                    d.line = juce::String (sc.size) + " notes per octave";
                    d.paint = [text, t, m] (juce::Graphics& g, juce::Rectangle<int> area)
                    {
                        const auto& sc = scaleDef (m);
                        juce::StringArray notes;
                        for (int k = 0; k < sc.size; ++k)
                            notes.add (pitchClassName ((t + sc.semis[k]) % 12, prefersFlats (t, m)));
                        text (g, area, "THE NOTES", notes.joinIntoString ("   "), 2);
                    };
                    break;
                }
                case fl::Field::Length:
                case fl::Field::ChordLength:
                {
                    const int n = field == fl::Field::Length ? i + 1 : i > 0 ? i : snap.stepsPerChord;
                    const std::string fit = fl::lengthCategory (n);
                    d.line = fit == "Fits 16" ? "Fits the 16-step lanes" : fit == "Triplet" ? "A triplet length" : "Drifts against the lanes";
                    d.paint = [text, n] (juce::Graphics& g, juce::Rectangle<int> area)
                    {
                        const int again = fl::chordsToRealign (n);
                        text (g, area, "AGAINST A 16-STEP LANE",
                              again == 1 && n % 16 == 0 ? "Every chord starts together with the lane."
                                                        : "Lane and chords start together again every " + juce::String (again) + (again == 1 ? " chord." : " chords."), 3);
                    };
                    break;
                }
                case fl::Field::Shape:
                case fl::Field::ChordType:
                {
                    // The chord it gives: on the tonic for the default of the lane, on its own degree for one chord (where Auto follows the default).
                    const bool one = field == fl::Field::ChordType;
                    const int degree = one ? snap.chordDegree[(size_t) cell] : 0;
                    const int natural = one ? snap.harmonize : (int) Diatonic;
                    const auto chord = resolveChord (lib->shapes, snap.root, snap.mode, degree, i, natural, snap.shape);
                    const auto name = juce::String::fromUTF8 (chordLabel (lib->qualities, snap.root, snap.mode, degree, i, natural, snap.shape, prefersFlats (snap.root, snap.mode)).name.c_str());
                    if (i == 0)
                        d.line = one ? "Follows Type, the default of the lane" : "Each degree gives its natural chord";
                    else
                    {
                        const auto& q = lib->qualities.items[(size_t) (i - 1)];
                        d.line = juce::String (q.count) + " notes" + trado::ui::dot() + (q.suffix.empty() ? juce::String ("no suffix") : "suffix " + juce::String::fromUTF8 (q.suffix.c_str()));
                    }
                    juce::StringArray notes;
                    for (int k = 0; k < chord.count; ++k)
                        notes.add (spell (chord.root + chord.offset[(size_t) k]));
                    d.paint = [text, name, notes] (juce::Graphics& g, juce::Rectangle<int> area)
                    {
                        text (g, area, "THE NOTES OF " + name, notes.joinIntoString ("   "), 2);
                    };
                    break;
                }
                case fl::Field::Voicing:
                {
                    const auto& v = lib->music.voicingShapes;
                    d.line = juce::String (v.count[(size_t) i]) + " notes";
                    d.paint = [text, lib, i] (juce::Graphics& g, juce::Rectangle<int> area)
                    {
                        const auto& v = lib->music.voicingShapes;
                        juce::StringArray idx;
                        for (int k = 0; k < v.count[(size_t) i]; ++k)
                            idx.add (juce::String (v.index[(size_t) i][(size_t) k] + 1));
                        text (g, area, "CHORD NOTES, LOW TO HIGH (1 = THE ROOT)", idx.joinIntoString ("   "), 2);
                    };
                    break;
                }
                case fl::Field::Strum:
                {
                    if (i == 0)
                    {
                        d.line = "All the notes at once";
                        break;
                    }
                    const int s = i - 1;
                    static const char* const orders[] = { "up", "down", "alternating", "random" };
                    d.line = juce::String (orders[juce::jlimit (0, 3, lib->music.strumShapes.order[(size_t) s])]) + " order";
                    d.paint = [lib, s] (juce::Graphics& g, juce::Rectangle<int> area)
                    {
                        const auto& sh = lib->music.strumShapes;
                        int last = 0;
                        for (int k = 0; k < kMaxVoices; ++k)
                            if (sh.offsetMs[(size_t) s][(size_t) k] != 0 || sh.velocity[(size_t) s][(size_t) k] != 0)
                                last = k;
                        Facts facts;
                        for (int k = 0; k <= last; ++k)
                            facts.push_back ({ "note " + juce::String (k + 1),
                                               juce::String (sh.offsetMs[(size_t) s][(size_t) k]) + " ms" + trado::ui::dot() + "velocity " + (sh.velocity[(size_t) s][(size_t) k] > 0 ? "+" : "") + juce::String (sh.velocity[(size_t) s][(size_t) k]) });
                        trado::ui::paintSectionTitle (g, area.removeFromTop (20), "THE DELAY OF EACH NOTE");
                        trado::ui::paintFacts (g, area, facts);
                    };
                    break;
                }
                default:
                {
                    if (i == 0)
                    {
                        d.line = "The chord plays to its end";
                        break;
                    }
                    const int p = i - 1;
                    d.line = juce::String (lib->music.passingShapes.chance[(size_t) p]) + "% of the time";
                    d.paint = [lib, p] (juce::Graphics& g, juce::Rectangle<int> area)
                    {
                        const auto& ps = lib->music.passingShapes;
                        const int q = ps.quality[(size_t) p], n = ps.amount[(size_t) p];
                        Facts facts;
                        facts.push_back ({ "takes", "the last " + juce::String (ps.steps[(size_t) p]) + (ps.steps[(size_t) p] == 1 ? " step" : " steps") + " of each chord" });
                        facts.push_back ({ "root moves", juce::String (n) + (ps.mode[(size_t) p] == PassDegrees ? (n == 1 || n == -1 ? " degree" : " degrees") : (n == 1 || n == -1 ? " semitone" : " semitones")) });
                        facts.push_back ({ "chord type", q < 0 ? juce::String ("the chord's own") : q == 0 ? juce::String ("Auto") : juce::String::fromUTF8 (lib->qualities.items[(size_t) (q - 1)].name.c_str()) });
                        trado::ui::paintSectionTitle (g, area.removeFromTop (20), "WHAT IT PLAYS");
                        trado::ui::paintFacts (g, area, facts);
                    };
                    break;
                }
            }
            return d;
        };
    }

    // The card of the part as it is now, on top of the detail of progressions and of every selector, and under it the live preview:
    // the part with the highlighted entry applied, in the LIVE PATTERN format. It is built `Browser::kPointDelayMs` after the row stops changing, on a
    // copy: nothing is written to the part. Styles and songs draw their own card.
    struct Preview { int index = -1; casal::ui::PreviewData data; };
    std::shared_ptr<Preview> preview;
    if (kind != BrowserKind::Style && kind != BrowserKind::Song)
    {
        preview = std::make_shared<Preview>();
        const auto partCell = songViewCellOf (snap, bank.recipe (bank.getActive()), *library);
        const auto partColour = trackRoleColour (roles::inferRole (currentTrackName(), playAsOf (pattern().getVoiceMode(), pattern().getPitchMode (PitchA))));
        detail = [this, inner = std::move (detail), partCell, partColour, preview] (int i)
        {
            auto d = inner (i);
            d.paint = [this, paint = std::move (d.paint), partCell, partColour, preview, i] (juce::Graphics& g, juce::Rectangle<int> area)
            {
                paintBrowserCard (g, area, "THE PART NOW", partCell, partColour);
                trado::ui::paintSectionTitle (g, area.removeFromTop (20), "THE PART WITH THIS ONE");
                auto box = area.removeFromTop (kBrowserPreviewH);
                area.removeFromTop (8);
                g.setColour (bg.withAlpha (0.55f)); // as the box of LIVE PATTERN: the cells stand out from it
                g.fillRoundedRectangle (box.toFloat(), 4.5f);
                g.setColour (line);
                g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 4.5f, 1.0f);
                if (preview->index == i && preview->data.valid)
                {
                    const auto& pd = preview->data;
                    paintPatternRows (g, box.reduced (6, 5), pd.snap, pd.marks, -1, -1, &pd);
                }
                if (paint)
                    paint (g, area);
            };
            return d;
        };
    }

    // E71.2 (C131): every list that writes a property of the part works as Styles does. A click or up / down write the choice at once, Done keeps it,
    // Cancel or Esc put the part back, and the whole visit is one Undo (the history waits while the window is open). Songs keep Apply: loading one
    // replaces everything.
    std::function<void (int)> liveApply; // the choice written while the window is open (Styles go through the style box instead)
    if (kind != BrowserKind::Song && kind != BrowserKind::Style)
    {
        options.live = true;
        liveVisit = true;
        liveVisitSlot = bank.getActive();
        liveVisitStrum = pattern().getStrum();
        liveVisitBefore = PartState { pattern().snapshot(), bank.recipe (liveVisitSlot) };
        liveApply = use;
        use = [this, apply = use] (int i)
        {
            apply (i);
            liveVisit = false; // kept
            if (liveVisitKeys)
            {
                undoHistory.recordSong (songKeysOf (bank));
                liveVisitKeys.reset();
            }
        };
    }

    // The favourites (a star on an entry): kept in a file of their own, by kind and id.
    const char* const kindName = kind == BrowserKind::Progression ? "progression" : kind == BrowserKind::Style ? "style" : kind == BrowserKind::Song ? "song"
                                : casal::fieldlist::kFieldNames[(int) kind - (int) BrowserKind::Key];
    auto favoriteKeys = std::make_shared<std::set<std::string>> (favorites::load());
    std::vector<std::string> favoriteOf; // the key of each entry, by index
    for (auto& e : entries)
    {
        favoriteOf.push_back (favorites::keyOf (kindName, e.id));
        e.favorite = favoriteKeys->count (favoriteOf.back()) > 0;
    }
    auto browserWindow = std::make_unique<casal::ui::Browser> (options, std::move (entries), std::move (detail), *filter, currentStyle);
    browserWindow->onFavorite = [favoriteKeys, favoriteOf] (int i, bool on)
    {
        if (on)
            favoriteKeys->insert (favoriteOf[(size_t) i]);
        else
            favoriteKeys->erase (favoriteOf[(size_t) i]);
        favorites::save (*favoriteKeys);
    };
    browserWindow->onUse = std::move (use);
    if (preview != nullptr)
    {
        const auto option = kind == BrowserKind::Progression ? casal::ui::PreviewOption::Progression
                                                             : (casal::ui::PreviewOption) ((int) kind - (int) BrowserKind::Key + 1);
        browserWindow->onPoint = [preview, snap, lib, option, cell] (int i)
        {
            auto copy = snap; // a copy of the part: the part itself is not touched
            casal::ui::applyPreviewOption (copy, option, i, &lib->progressions, cell);
            preview->data = casal::ui::buildPreview (copy, lib->shapes);
            preview->index = i;
        };
        if (const int shown = browserWindow->shownIndex(); shown >= 0)
            browserWindow->onPoint (shown); // the row it opens on: no wait
    }
    if (options.live)
        browserWindow->onPreview = liveApply ? liveApply : [this] (int i) { styleBox.setSelectedId (i + 1, juce::sendNotificationSync); };
    browserWindow->onClose = [this] { closeLayer(); };
    browserWindow->onFilterChange = [this, filter] (const browser::Filter& f)
    {
        *filter = f;
        if (filter == &styleFilter)
            updateStyleButton();
        if (casalProcessor.keepBrowserViews)
            browserviews::save (casalProcessor.browserViews); // a failure only loses it for the next instance
    };
    layer = std::move (browserWindow);
    addAndMakeVisible (*layer);
    layer->setBounds (getLocalBounds());
    layer->toFront (true);
    layer->grabKeyboardFocus();
}

void CasalEditor::applyProgression (int index)
{
    const auto& table = library->progressions;
    if (index < 0 || index >= table.size())
        return;
    auto s = pattern().snapshot();
    const auto& p = table.items[(size_t) index];
    applyProgressionCells (s, p);
    pattern().load (s);
    refreshControls();
    updateProgressionButton();
}

// Undo and redo of the part that is shown: the history is one per part and walks back whatever was done in it: cells, chords, a
// progression, a figure, Generate, Randomize, an import. A change that stops moving (and has no mouse button down) is one edit; the editor
// looks every few ticks. The history is forgotten when a song, a project or a state is loaded.
void CasalEditor::settleUndo()
{
    if (const auto loads = casalProcessor.getStateLoads(); loads != undoClearedAt)
    {
        undoClearedAt = loads;
        resetUndo();
        return;
    }
    absorbReceivedHarmony(); // before looking for edits
    if (liveVisit) // a live browser writes: the whole visit becomes one edit when it is kept (and none when it is cancelled)
        return;
    const bool down = juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown();
    for (int i = 0; i < kPatterns; ++i)
        undoHistory.settle (i, PartState { bank.slot (i).snapshot(), bank.recipe (i) }, down);
    const int slot = bank.getActive();
    undoButton.setEnabled (undoHistory.canUndo (slot));
    redoButton.setEnabled (undoHistory.canRedo (slot));
}

void CasalEditor::resetUndo()
{
    casalProcessor.takeReceivedHarmony(); // the history starts from the bank as it is, with whatever came
    std::array<PartState, kPatterns> now;
    for (int i = 0; i < kPatterns; ++i)
        now[(size_t) i] = { bank.slot (i).snapshot(), bank.recipe (i) };
    undoHistory.reset (now);
    undoClearedAt = casalProcessor.getStateLoads();
    undoButton.setEnabled (false);
    redoButton.setEnabled (false);
}

void CasalEditor::settleEveryPart()
{
    for (int i = 0; i < kPatterns; ++i)
        for (int look = 0; look < 2; ++look) // seen twice: settled
            undoHistory.settle (i, PartState { bank.slot (i).snapshot(), bank.recipe (i) }, false);
}

void CasalEditor::undoPart()
{
    absorbReceivedHarmony();
    if (! liveVisit)
        settleEveryPart(); // the last edit may be of the whole song: what another part has just changed stays on top of it
    const int slot = bank.getActive();
    loadFromHistory (undoHistory.undo (slot, PartState { bank.slot (slot).snapshot(), bank.recipe (slot) }));
}

void CasalEditor::redoPart()
{
    absorbReceivedHarmony();
    if (! liveVisit)
        settleEveryPart();
    loadFromHistory (undoHistory.redo (bank.getActive()));
}

void CasalEditor::loadFromHistory (const PartState* state)
{
    if (state == nullptr)
        return;
    const int slot = bank.getActive();
    bank.slot (slot).load (state->snap);
    bank.setRecipe (slot, state->recipe);
    for (const int other : undoHistory.otherParts()) // a change of key of the whole song: only the key of the others moves
    {
        bank.slot (other).setMode (undoHistory.state (other).snap.mode);
        bank.slot (other).setRoot (undoHistory.state (other).snap.root);
    }
    onActivePatternChanged();
    updateSongBar();
    settleUndo();
}

bool CasalEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
        return undoPart(), true;
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
        return redoPart(), true;
    // Cmd+Left / Cmd+Right: the previous / next style of the style window's list, as in Trado's Drummer.
    if (key == juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::commandModifier, 0))
        return stepStyle (-1), true;
    if (key == juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::commandModifier, 0))
        return stepStyle (1), true;
    if (key == juce::KeyPress::escapeKey && songView != nullptr) // the expanded song view, when the focus is not on it (a menu closed)
        return closeSongView(), true;
    // Cmd+Up / Cmd+Down: the previous / next part, as in Trado.
    const auto stepPartKey = [this] (int dir) { stepPartBy (dir); };
    if (key == juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0))
        return stepPartKey (-1), true;
    if (key == juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0))
        return stepPartKey (1), true;
    return false;
}

// Progression capture. On: the audio thread starts queueing the input notes, and the timer turns them into chords.
void CasalEditor::setCapture (bool on)
{
    captured.clear();
    captureSession.reset();
    casalProcessor.setCapturing (on);
    harmony->setCapturing (on);
}

// Reads the queued notes; every chord that closes with a name is appended to the lane (written at once, so the blocks appear as you play).
void CasalEditor::pumpCapture()
{
    if (! harmony->isCapturing())
        return;
    int note = 0;
    bool on = false;
    bool changed = false;
    while (casalProcessor.popCapturedNote (note, on))
    {
        const auto result = captureSession.note (note, on, pattern().getRoot(), pattern().getMode(), library->qualities);
        if (! (result.closed && result.chord) || captured.size() >= (size_t) kMaxChords)
            continue;
        captured.push_back (*result.chord);
        changed = true;
    }
    if (! changed)
        return;
    auto s = pattern().snapshot();
    applyCapturedProgression (s, captured.data(), (int) captured.size(), s.stepsPerChord);
    pattern().load (s);
    refreshControls();
    harmony->setCapturing (true, (int) captured.size());
    if (captured.size() >= (size_t) kMaxChords)
        setCapture (false); // the lane is full
}

// Import.mid: the notes of the user's file become Gate, Pitch A, Length and Velocity of the active pattern, in the degrees of its
// scale. The dialog says what the import will do (out of the scale, off the grid, chords, too long) before anything is written; the key
// and the chord lane never change.
// The key and the chord lane a MIDI file implies: one reading per half bar, merged, in the major or natural minor scale that holds the most
// chords. The user sees the chords and the key before anything is written, and Undo takes it back.
void CasalEditor::detectChordsDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Detect chords from a MIDI file", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.mid;*.midi");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<CasalEditor> (this)] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (safe == nullptr || file == juce::File())
                                  return;
                              juce::MidiFile midi;
                              if (auto in = file.createInputStream(); in == nullptr || ! midi.readFrom (*in))
                              {
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Chords not detected", "That is not a MIDI file Casal can read.");
                                  return;
                              }
                              const int perHalfBar = std::max (1, (int) std::lround (stepsPerBeat (safe->pattern().getRate())) * 2);
                              auto guess = analysis::detectProgression (midi, safe->library->qualities, perHalfBar);
                              if (! guess)
                              {
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Chords not detected", "No chords found in that file (no notes, or none that make a chord Casal knows).");
                                  return;
                              }
                              juce::String text = juce::String::fromUTF8 (analysis::keyName (guess->root, guess->mode)) + ": ";
                              for (size_t i = 0; i < guess->chords.size() && i < 16; ++i)
                                  text << (i > 0 ? juce::String::fromUTF8 (" \xc2\xb7 ") : juce::String()) << juce::String::fromUTF8 (guess->chords[i].name.c_str());
                              if (guess->chords.size() > 16)
                                  text << " ... (" << (int) guess->chords.size() << " chords)";
                              if (! guess->alsoFits.empty())
                              {
                                  text << "\n\nThe same chords also fit: ";
                                  for (size_t i = 0; i < guess->alsoFits.size() && i < 4; ++i)
                                      text << (i > 0 ? ", " : "") << juce::String::fromUTF8 (analysis::keyName (guess->alsoFits[i].first, guess->alsoFits[i].second));
                              }
                              if (guess->dropped > 0)
                                  text << "\n\n" << guess->dropped << " chord(s) outside that key were left out (the lane keeps degrees of the scale).";
                              text << "\n\nThis sets the key and the chord lane of this part. Undo takes it back.";
                              const int slot = safe->bank.getActive();
                              auto shared = std::make_shared<analysis::ProgressionGuess> (std::move (*guess));
                              juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Chords of " + file.getFileName(), text, "Set key and chords", "Cancel", nullptr,
                                                                  juce::ModalCallbackFunction::create ([safe, shared, slot] (int choice)
                                                                  {
                                                                      if (choice != 1 || safe == nullptr || safe->bank.getActive() != slot)
                                                                          return;
                                                                      auto s = safe->pattern().snapshot();
                                                                      s.root = shared->root;
                                                                      s.mode = shared->mode;
                                                                      s.chordDegree.fill (0);
                                                                      s.chordQuality.fill (0);
                                                                      s.chordSteps.fill (0);
                                                                      const int n = std::min ((int) shared->chords.size(), kMaxChords);
                                                                      for (int i = 0; i < n; ++i)
                                                                      {
                                                                          s.chordDegree[(size_t) i] = (uint8_t) shared->chords[(size_t) i].chord.degree;
                                                                          s.chordQuality[(size_t) i] = (uint8_t) shared->chords[(size_t) i].chord.quality;
                                                                          s.chordSteps[(size_t) i] = (uint8_t) std::clamp (shared->chords[(size_t) i].steps, 1, kMaxStepsPerChord);
                                                                      }
                                                                      s.chordLength = std::max (n, 1);
                                                                      safe->pattern().load (s);
                                                                      safe->onActivePatternChanged();
                                                                  }));
                          });
}

void CasalEditor::importMidiDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Import MIDI", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.mid;*.midi");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<CasalEditor> (this)] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (safe == nullptr || file == juce::File())
                                  return;
                              auto result = std::make_shared<midiimport::Result> (midiimport::importMidiFile (file, safe->pattern().snapshot()));
                              if (! result->ok)
                              {
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MIDI not imported", result->error);
                                  return;
                              }
                              const int slot = safe->bank.getActive();
                              juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Import " + file.getFileName(),
                                                                  midiimport::describe (result->report, result->snapshot.rate), "Import", "Cancel", nullptr,
                                                                  juce::ModalCallbackFunction::create ([safe, result, slot] (int choice)
                                                                  {
                                                                      if (choice != 1 || safe == nullptr || safe->bank.getActive() != slot)
                                                                          return;
                                                                      safe->pattern().load (result->snapshot);
                                                                      safe->clearRecipe();
                                                                      safe->onActivePatternChanged();
                                                                  }));
                          });
}

// The names in the menus come from the instance's library (the factory tables plus what the last preset brought, C26).
void CasalEditor::fillLibraryControls()
{
    const auto& lib = *library;
    voicing.clear (juce::dontSendNotification);
    // The blocks the song brought (not in the factory tables) come last, under their own heading.
    const auto& base = factoryLibrary()->music;
    const auto fromSong = [] (const DataNames& names, const DataNames& factory, int i) { return factory.indexOf (names.id[(size_t) i]) < 0; };
    bool heading = false;
    for (int i = 0; i < lib.music.voicings.size; ++i)
    {
        if (! heading && fromSong (lib.music.voicings, base.voicings, i))
            voicing.addSeparator(), voicing.addSectionHeading ("From the song"), heading = true;
        voicing.addItem (juce::String::fromUTF8 (lib.music.voicings.name[(size_t) i].c_str()), i + 1);
    }
    strum.clear (juce::dontSendNotification);
    strum.addItem ("No strum", 1);
    heading = false;
    for (int i = 0; i < lib.music.strums.size; ++i)
    {
        if (! heading && fromSong (lib.music.strums, base.strums, i))
            strum.addSeparator(), strum.addSectionHeading ("From the song"), heading = true;
        strum.addItem (juce::String::fromUTF8 (lib.music.strums.name[(size_t) i].c_str()), i + 2);
    }
    passing.clear (juce::dontSendNotification);
    passing.addItem ("No passing chord", 1);
    heading = false;
    for (int i = 0; i < lib.music.passing.size; ++i)
    {
        if (! heading && fromSong (lib.music.passing, base.passing, i))
            passing.addSeparator(), passing.addSectionHeading ("From the song"), heading = true;
        passing.addItem (juce::String::fromUTF8 (lib.music.passing.name[(size_t) i].c_str()), i + 2);
    }
    const int chosen = styleBox.getSelectedId();
    styleBox.clear (juce::dontSendNotification);
    for (int i = 0; i < lib.styles.size(); ++i)
        styleBox.addItem (juce::String::fromUTF8 (lib.styles.names.name[(size_t) i].c_str()), i + 1);
    styleBox.setSelectedId (chosen >= 1 && chosen <= lib.styles.size() ? chosen : chosen == 0 ? 0 : 1, juce::dontSendNotification);
    updateStyleButton();
    updateSelectors();
}

// The selectors show their hidden models. A model that holds nothing (an id outside the list) shows the dimmed placeholder.
void CasalEditor::updateSelectors()
{
    const auto show = [] (casal::ui::FieldSelector& sel, const juce::ComboBox& model, const char* placeholder)
    {
        const auto text = model.getText();
        sel.setName (text.isNotEmpty() ? text : juce::String (placeholder), text.isNotEmpty());
    };
    show (voicingSel, voicing, "Spread...");
    if (const int i = voicing.getSelectedId() - 1; i >= 0 && i < library->music.voicingShapes.size)
    {
        const int voices = library->music.voicingShapes.count[(size_t) i];
        voicingSel.setName (voicing.getText() + trado::ui::dot() + juce::String (voices) + (voices == 1 ? " voice" : " voices"));
    }
    show (strumSel, strum, "Strum...");
    show (passingSel, passing, "Passing chord...");
    {   // an edited selector says what the style brings
        const auto edits = voiceEdits();
        const auto edited = [&] (bool on, const juce::String& value) { return on ? " Edited: the style " + edits.styleName + " brings " + value + "." : juce::String(); };
        voicingSel.setHelp ("How the chord is spread over its notes (a list of chord note indices in voicings.json). Click to choose from the list." + edited (edits.voicing, edits.voicingName));
        strumSel.setHelp ("Spreads the notes of the chord in time: the order and the delays come from strums.json. Click to choose from the list." + edited (edits.strum, edits.strumName));
        passingSel.setHelp ("In the last steps of each chord another chord is played, built from the next one (passing.json). Click to choose from the list." + edited (edits.passing, edits.passingName));
    }
    harmony->refresh();
}

// ◀ ▶ walk the model's items without opening anything; the name opens the list in the browser.
void CasalEditor::bindSelector (casal::ui::FieldSelector& sel, juce::ComboBox& model, BrowserKind kind)
{
    sel.onStep = [&model] (int d)
    {
        if (const int id = casal::ui::steppedId (model.getSelectedId(), model.getNumItems(), d); id > 0)
            model.setSelectedId (id, juce::sendNotificationSync);
    };
    sel.onOpen = [this, kind] { openBrowser (kind); };
}

void CasalEditor::setKey (int tonic, int scale)
{
    if (scale != mode.getSelectedId() - 1)
        mode.setSelectedId (scale + 1, juce::sendNotificationSync);
    if (tonic != root.getSelectedId() - 1)
        root.setSelectedId (tonic + 1, juce::sendNotificationSync);
}

void CasalEditor::setKeyScope (bool wholeSong)
{
    casalProcessor.editorKeyWholeSong.store (wholeSong);
    harmony->setKeyScope (wholeSong);
}

void CasalEditor::writeSongKeys (const SongKeys& keys)
{
    for (int i = 0; i < kPatterns; ++i)
    {
        auto& slot = bank.slot (i);
        if (slot.getMode() != keys[(size_t) i].mode)
            slot.setMode (keys[(size_t) i].mode);
        if (slot.getRoot() != keys[(size_t) i].root)
            slot.setRoot (keys[(size_t) i].root);
    }
    refreshControls();
    updateSongBar();
    repaint();
}

void CasalEditor::changeKey (SongKey key)
{
    if (! casalProcessor.editorKeyWholeSong.load())
        return setKey (key.root, key.mode);
    absorbReceivedHarmony();
    settleEveryPart();
    writeSongKeys (songInKey (songKeysOf (bank), bank.getActive(), key));
    undoHistory.recordSong (songKeysOf (bank));
    settleUndo();
}

void CasalEditor::updateStyleButton()
{
    styleBrowse.setStyleName (styleBox.getText().isNotEmpty() ? styleBox.getText() : juce::String ("Style..."), styleBox.getText().isNotEmpty());
    styleFilterSummary.clear();
    const auto& f = styleFilter;
    if (! f.search.empty() || f.favorites || f.factory || f.yours || f.song || f.fitsKey || f.forPartOnly
        || ! f.groups.empty() || ! f.tags.empty() || ! f.facets.empty())
    {
        const auto entries = styleEntries();
        const auto filtered = browser::apply (entries, styleFilter);
        const auto current = std::find (filtered.begin(), filtered.end(), (size_t) std::max (0, styleBox.getSelectedId() - 1));
        const int position = current == filtered.end() ? 0 : (int) std::distance (filtered.begin(), current) + 1;
        styleFilterSummary = "Filter " + juce::String (position) + " / " + juce::String ((int) filtered.size());
        if (const auto type = f.facets.find ("Type"); type != f.facets.end())
            for (const auto& value : type->second)
                styleFilterSummary += trado::ui::dot() + juce::String::fromUTF8 (value.c_str());
    }
    repaint (styleSummaryBox);
}

// After a state is loaded by the host or a preset brings its own data, the menus follow.
void CasalEditor::refreshLibrary()
{
    const auto current = casalProcessor.getLibrary();
    if (current == library)
        return;
    library = current;
    harmony->setTable (&library->qualities);
    fillLibraryControls();
    refreshControls();
}

// A library that only adds entries at the end of its tables: the parts and what plays stay as they are. Null = nothing to do.
void CasalEditor::adoptLibrary (std::shared_ptr<const Library> extended)
{
    if (extended == nullptr)
        return;
    casalProcessor.setLibrary (std::move (extended));
    refreshLibrary();
    updateProgressionButton();
    updateStyleButton();
}

std::vector<browser::Entry> CasalEditor::styleEntries() const
{
    const auto& table = library->styles;
    const auto& factory = factoryLibrary()->styles.names;
    std::vector<browser::Entry> out;
    for (int i = 0; i < table.size(); ++i)
    {
        const auto& s = table.items[(size_t) i];
        browser::Entry e;
        e.id = table.names.id[(size_t) i];
        e.name = table.names.name[(size_t) i];
        e.group = table.names.category[(size_t) i];
        e.tags = s.tags;
        for (const auto& v : s.variants)
            e.text += v.name + " ";
        e.text += s.description;
        // As Trado's style window: Genre is the folder; Type, energy and the number of variants are facets and columns.
        const std::string role = s.kind >= 0 ? kFigureKinds[s.kind] : std::string(), energy = songfacets::energyLabel (s.energy);
        std::vector<std::string> types;
        if (! role.empty())
        {
            auto type = role;
            type[0] = static_cast<char> (std::toupper (static_cast<unsigned char> (type[0])));
            types.push_back (type);
        }
        if (s.strum >= 0) types.push_back ("Strum");
        e.facets.push_back ({ "Type", types });
        e.facets.push_back ({ "Character", casal::explore::character (s) });
        if (! energy.empty())
            e.facets.push_back ({ "Energy", { energy } });
        e.facets.push_back ({ "Variants", { s.numFigures() == 1 ? "1 pattern" : "several variants" } });
        // What the style carries in its voice, to filter by: the voicing, the strum and the passing chord it sets (a style that says nothing leaves them out).
        if (s.voicing >= 0 && s.voicing < library->music.voicings.size)
            e.facets.push_back ({ "Voicing", { library->music.voicings.name[(size_t) s.voicing] } });
        if (s.strum >= 0 && s.strum < library->music.strums.size)
            e.facets.push_back ({ "Strum", { library->music.strums.name[(size_t) s.strum] } });
        if (s.passing >= 0 && s.passing < library->music.passing.size)
            e.facets.push_back ({ "Passing chord", { library->music.passing.name[(size_t) s.passing] } });
        e.cells = { types.empty() ? std::string() : types.size() == 1 ? types.front() : types.front() + " + Strum", energy, std::to_string (s.numFigures()) };
        e.origin = factory.indexOf (e.id) >= 0 ? browser::Origin::factory : table.names.category[(size_t) i] == "song" ? browser::Origin::song : browser::Origin::yours;
        out.push_back (std::move (e));
    }
    return out;
}

// The ◀ ▶ of the style button: the style before or after the one of the part in the list the style browser shows (its search and tags), which
// writes it at once as a recipe, like Trado's.
void CasalEditor::stepStyle (int direction)
{
    const auto entries = styleEntries();
    const int next = browser::step (entries, styleFilter, styleBox.getSelectedId() - 1, direction);
    if (next >= 0)
        styleBox.setSelectedId (next + 1, juce::sendNotificationSync);
}

// The recipe of the part: style, seed and the point of the pad. The combo, the seed and the pad edit the recipe of the ACTIVE part and
// write its figure and voice; the recipe is saved with the part (state, song file, undo). Locked cells survive. Generate never touches the key
// or the chord lane. `newSeed` is New seed's dice.
void CasalEditor::generateNow (std::optional<uint32_t> newSeed)
{
    const auto& styles = library->styles;
    int index = styleBox.getSelectedId() - 1;
    if (index < 0) // a part without a recipe shows no style: the pad or Reroll gives it the last one shown (the first of the list at the start)
        index = lastStyle;
    if (index < 0 || index >= styles.size())
        return;
    const int slot = bank.getActive();
    auto recipe = bank.recipe (slot);
    recipe.style = styles.names.id[(size_t) index];
    recipe.x = pad.getX();
    recipe.y = pad.getY();
    recipe.seed = newSeed ? *newSeed : recipe.has() ? recipe.seed : genSeed;
    genSeed = recipe.seed;
    bank.setRecipe (slot, recipe);
    casalProcessor.syncPadToRecipe();
    pattern().load (generate (pattern().snapshot(), styles.items[(size_t) index], library->sources(), recipe.seed, recipe.x, recipe.y));
    onActivePatternChanged();
}

// Moves the combo, the pad and the seed to the recipe of the shown part. A part without one (drawn by hand, imported) dims the pad: touching
// it, the combo, Generate or New seed gives the part a recipe.
void CasalEditor::syncRecipeControls()
{
    if (pad.isDragging() || styleBox.isPopupActive())
        return;
    const auto& r = bank.recipe (bank.getActive());
    if (r != shownRecipe)
    {
        shownRecipe = r;
        repaint (generateBox); // the description and Variant follow the recipe
        updateSelectors();   // and the "edited" marks of the voice
    }
    if (r.has())
    {
        if (const int index = library->styles.names.indexOf (r.style); index >= 0)
        {
            lastStyle = index;
            if (styleBox.getSelectedId() != index + 1)
                styleBox.setSelectedId (index + 1, juce::dontSendNotification), updateStyleButton();
        }
        if (pad.getX() != r.x || pad.getY() != r.y)
            pad.setPoint (r.x, r.y);
        genSeedLabel.setText ({}, juce::dontSendNotification);
    }
    else
    {
        // No recipe (drawn by hand, imported): the style button is empty, not the last style another part showed.
        if (styleBox.getSelectedId() != 0)
            styleBox.setSelectedId (0, juce::dontSendNotification), updateStyleButton();
        genSeedLabel.setText ("no recipe", juce::dontSendNotification);
    }
    pad.setAlpha (r.has() ? 1.0f : 0.45f);
}

// A figure, Randomize or an import replaces the figure the recipe wrote: the part no longer has that recipe.
void CasalEditor::clearRecipe()
{
    bank.setRecipe (bank.getActive(), {});
    syncRecipeControls();
    updateComposeStatus();
}

void CasalEditor::randomizeAll()
{
    for (int l = 0; l < kLanes; ++l)
        if (pattern().laneOn (l)) // a hidden lane is not played, so there is nothing to randomize
            randomizeLane (pattern(), l, rng);
    keepTiesAfterRoll (pattern(), Gate); // once every lane is rolled
    clearRecipe();
    repaint();
}

// Voicing, register, voice leading and strum only mean something in Chord mode; the passing chord also changes the chord notes a mono
// pitch lane reads, so it stays on.
void CasalEditor::updateVoiceEnabled()
{
    const bool chord = pattern().getVoiceMode() == VoiceChord;
    for (auto* c : { &voicingSel, &strumSel })
        c->setEnabled (chord);
    registerStrip.setEnabled (true); // the Range acts in the three modes: it fits the chord, or folds each note by octaves
    voiceLeading.setEnabled (chord);
}

void CasalEditor::updateOctaveControl()
{
    const int value = bank.getHostTranspose();
    const int octaves = value / 12, remainder = value % 12;
    const auto signedNumber = [] (int n) { return (n > 0 ? "+" : "") + juce::String (n); };
    const auto label = remainder == 0 ? signedNumber (octaves) : signedNumber (octaves) + " oct " + signedNumber (remainder) + " st";
    octaveValue.setText (label, juce::dontSendNotification);
    octaveDown.setEnabled (casal::octave::canStep (value, -1));
    octaveUp.setEnabled (casal::octave::canStep (value, 1));
}

void CasalEditor::refreshControls()
{
    for (int i = 0; i < 12; ++i) // the tonic menu spells each note as the chords of the scale chosen do (Db major, C# minor)
        root.changeItemText (i + 1, tonicName (i, pattern().getMode()));
    root.setText (tonicName (pattern().getRoot(), pattern().getMode()), juce::dontSendNotification);
    for (int i = 0; i < 3; ++i)
        playAsChips[(size_t) i].setToggleState (i == playAsOf (pattern().getVoiceMode(), pattern().getPitchMode (PitchA)), juce::dontSendNotification);
    voicing.setSelectedId (pattern().getVoicing() + 1, juce::dontSendNotification);
    registerStrip.setRange (pattern().getRegisterLow(), pattern().getRegisterHigh());
    updateOctaveControl();
    voiceLeading.setToggleState (pattern().getVoiceLeading(), juce::dontSendNotification);
    strum.setSelectedId (pattern().getStrum() + 1, juce::dontSendNotification);
    passing.setSelectedId (pattern().getPassing() + 1, juce::dontSendNotification);
    updateVoiceEnabled();
    const auto lockState = bank.lockState();
    voiceLockButton.setToggleState (lockState != PatternBank::LockState::Open, juce::dontSendNotification);
    voiceLockButton.setPinned (lockState == PatternBank::LockState::Pinned);
    voiceLockButton.setScopeLabel (lockState == PatternBank::LockState::Open ? "Per part" : lockState == PatternBank::LockState::InSong ? "All parts" : "Pinned");
    voiceLockButton.setTooltip ("Voice scope: Per part keeps each part's voice; All parts uses this voice throughout the song; Pinned also keeps it when loading another song. Outside Undo.");
    sync.setToggleState (casalProcessor.getSyncParameter().get(), juce::dontSendNotification);
    clockModeButton.setFree (bank.getClockMode() == ClockFree);
    linkButton.setToggleState (bank.getLinkOn(), juce::dontSendNotification);
    updateLoopWarning();
    for (int i = 0; i < kNumRates; ++i)
        rateChips[(size_t) i].setToggleState (i == pattern().getRate(), juce::dontSendNotification);
    root.setSelectedId (pattern().getRoot() + 1, juce::dontSendNotification);
    mode.setSelectedId (pattern().getMode() + 1, juce::dontSendNotification);
    updateSelectors();
    swing.setValue (pattern().getSwing(), juce::dontSendNotification);
    velocity.setValue (pattern().getVelocity(), juce::dontSendNotification);
    channelBox.setSelectedId (pattern().getChannel(), juce::dontSendNotification);
    humanTime.setValue (pattern().getHumanizeTime(), juce::dontSendNotification);
    humanVelocity.setValue (pattern().getHumanizeVelocity(), juce::dontSendNotification);
    trackOffset.setValue (bank.getTrackOffset(), juce::dontSendNotification);
    if (synthMissingShown != missingSynthProfile (bank, synthTable))
        fillSynthProfileBox();
    synthProfileBox.setSelectedId (synthProfileItemId (bank, synthTable), juce::dontSendNotification);
    composeSynthProfileBox.setSelectedId (synthProfileItemId (bank, synthTable), juce::dontSendNotification);
    bendRange.setSelectedId (bank.getBendRange(), juce::dontSendNotification);
    slideMode.setSelectedId (bank.getSlideMode() + 1, juce::dontSendNotification);
    portaTime.setValue (bank.getPortaTime(), juce::dontSendNotification);
    advance.setSelectedId (bank.getAdvMode() + 1, juce::dontSendNotification);
    recallMode.setSelectedId (bank.getRecallMode() + 1, juce::dontSendNotification);
    recallNote.setSelectedId (bank.getRecallNote() + 1, juce::dontSendNotification);
    songModeToggle.setChosen (bank.getSongMode() ? 1 : 0);
    followTradoToggle.setChosen (bank.getFollowTrado() ? 1 : 0);
    inputMode.setSelectedId (bank.getBindOn() ? 4 : bank.getFollowOn() ? 3 : bank.getTransposeOn() ? 2 : 1, juce::dontSendNotification);
    transposeLow.setSelectedId (bank.getTransposeLow() + 1, juce::dontSendNotification);
    transposeHigh.setSelectedId (bank.getTransposeHigh() + 1, juce::dontSendNotification);
    syncRecipeControls();
    updateComposeStatus();
}

// The host or the Link replaced the bank: what the window had on top belongs to the song that is gone. The style browser must not put
// "its" part back into the new one, and a Song info not saved yet must not be written into it.
void CasalEditor::takeInLoadedSong()
{
    liveVisit = false;
    liveVisitKeys.reset();
    closeLayer();
    pendingInfo.reset();
    resetUndo();
    refreshLibrary();
    refreshTracks();
    onActivePatternChanged();
}

// Live harmony: what another instance sent is already in the bank. It is not an edit of this one: every state its undo history
// (and the style browser's Cancel) keeps takes it too, so undoing its own work never brings back, or sends, the old chords.
void CasalEditor::absorbReceivedHarmony()
{
    const auto received = casalProcessor.takeReceivedHarmony();
    if (! received.any())
        return;
    const auto now = link::commonOf (bank);
    for (int i = 0; i < kPatterns; ++i)
        if (const int fields = received.part[(size_t) i]; fields != 0)
        {
            const auto take = [&] (PartState& s) { link::writeFields (s.snap, now[(size_t) i], fields); };
            undoHistory.rewrite (i, take);
            if (liveVisit && i == liveVisitSlot)
                take (liveVisitBefore);
            if (liveVisitKeys && (fields & link::KeyField) != 0)
                (*liveVisitKeys)[(size_t) i] = now[(size_t) i].key;
        }
    std::array<bool, kPatterns> used {};
    for (size_t i = 0; i < used.size(); ++i)
        used[i] = now[i].used;
    undoHistory.dropSpentSongEdits (used);
    refreshLibrary(); // a chord quality may have come with them
    onActivePatternChanged();
}

void CasalEditor::timerCallback()
{
    updateOctaveControl(); // host automation can change the parameter while the editor is open
    if (infoWindow != nullptr && songMark() != infoSongMark) // another song, or Pazo changed this one
    {
        infoWindow->exitModalState (0);
        infoWindow = nullptr;
    }
    if (const auto loads = casalProcessor.getStateLoads(); loads != shownLoads)
    {
        shownLoads = loads;
        shownGeneratorWrites = casalProcessor.getGeneratorWriteCount();
        takeInLoadedSong();
    }
    if (const auto writes = casalProcessor.getLivePatchWrites(); writes != shownLivePatches) // a Pazo patch wrote the bank
    {
        shownLivePatches = writes;
        refreshLibrary();
        refreshPartNames();
        syncRecipeControls();
        onActivePatternChanged();
        updateSongBar();
        repaint();
    }
    if (const auto serial = casalProcessor.getLiveNotice().serial; serial != shownNoticeSerial)
    {
        shownNoticeSerial = serial;
        repaint (songInfoBox);
    }
    if (const auto genWrites = casalProcessor.getGeneratorWriteCount(); genWrites != shownGeneratorWrites)
    {
        shownGeneratorWrites = genWrites;
        const int slot = bank.getActive();
        undoHistory.syncCommitted (slot, PartState { bank.slot (slot).snapshot(), bank.recipe (slot) });
        syncRecipeControls();
        refreshControls();
        repaint();
    }
    absorbReceivedHarmony();
    pumpCapture();
    if (++undoTick >= 3) // about ten times a second
    {
        undoTick = 0;
        settleUndo();
        updateProgressionButton();
        updateSongBar(); // the chords and bars of the parts as they are edited
    }
    if (++songTick >= 30) // about once a second: the file on disk, the link, peer presence and names a state loaded by the host may have changed
    {
        songTick = 0;
        watchSongFile();
        if (! (bank.getSongLink() == shownLink) || hasUnsaved() != shownUnsaved) // the link changed, or the * (unsaved work) should appear or go
            refreshTracks();
        else
        {
            const auto peersNow = casalProcessor.getPeerSummary();
            if (peersNow.linkedInstances != shownPeers.linkedInstances || peersNow.liveTracks != shownPeers.liveTracks)
                updateSongBar();
        }
        std::string names;
        for (int i = 0; i < kPatterns; ++i)
            names += bank.partName (i) + "\n";
        if (names != shownNames)
        {
            shownNames = names;
            refreshPartNames();
            repaint();
        }
    }
    // Sync and the host's tempo: dimmed while the host has not called the plugin in the last ~330 ms (a stopped transport in Studio Pro).
    const auto blocks = casalProcessor.getBlockCount();
    ticksSinceBlock = blocks != lastBlockCount ? 0 : std::min (ticksSinceBlock + 1, 1000);
    lastBlockCount = blocks;
    sync.setTempo (casalProcessor.getHostBpm(), ticksSinceBlock < 10);
    refreshLibrary(); // a state loaded by the host can bring other tables
    const auto step = casalProcessor.getDisplayStep();
    {
        // The chord the user is playing, named: the input notes Chord follow or Capture read, from the audio thread's two sets.
        std::array<int, 16> held {};
        int count = 0, total = 0;
        for (int word = 0; word < 2; ++word)
            for (int bit = 0; bit < 64; ++bit)
                if ((casalProcessor.getHeldInput (word) >> bit) & 1u)
                {
                    ++total;
                    if (count < (int) held.size())
                        held[(size_t) count++] = word * 64 + bit;
                }
        juce::String name;
        if (total >= 2)
        {
            const auto found = identifyChord (held.data(), count, library->qualities);
            name = found ? juce::String (chordNameText (*found, library->qualities, prefersFlats (pattern().getRoot(), pattern().getMode()))) : juce::String ("?");
        }
        harmony->tick (step, name);
    }
    for (auto& l : lanes)
        if (l->isVisible())
            l->tick (step);
    if (composeView && step != shownComposeStep)
    {
        shownComposeStep = step;
        repaint (composePreviewBox);
    }
    updateComposeStatus();
    if (! (voicing.isPopupActive()
          || strum.isPopupActive() || passing.isPopupActive() || advance.isPopupActive() || recallMode.isPopupActive() || channelBox.isPopupActive() || recallNote.isPopupActive() || transposeLow.isPopupActive() || transposeHigh.isPopupActive() || inputMode.isPopupActive() || root.isPopupActive() || mode.isPopupActive()))
        refreshControls(); // picks up a state loaded by the host
    const auto loopNow = casalProcessor.getHostLoop();
    const int clockNow = bank.getClockMode();
    if (const auto cycle = cycleSteps (pattern().snapshot()); cycle != shownCycle || loopNow != shownLoop || clockNow != shownClockMode)
    {
        shownCycle = cycle;
        shownLoop = loopNow;
        shownClockMode = clockNow;
        updateLoopWarning();
        repaint();
    }
    if (bank.getActive() != shownActive)
        onActivePatternChanged();
    else
    {
        int mask = 0;
        for (int l = 0; l < kLanes; ++l)
            mask |= pattern().laneOn (l) ? 1 << l : 0;
        if (mask != shownMask)
            applyLaneVisibility();
        updateSongBarStatus(); // the part that sounds, the one that waits and the progress line
    }
}

void CasalEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (ink);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText ("C A S A L", 56, 0, 200, kTop, juce::Justification::centredLeft);

    if (! songInfoBox.isEmpty()) // the song: its name, and the key of the part on screen with the host's tempo
    {
        const auto box = songInfoBox.reduced (0, 4).toFloat();
        g.setColour (cellOff);
        g.fillRoundedRectangle (box, 6.0f);
        if (const auto notice = casalProcessor.getLiveNotice(); notice.state != live::Notice::none)
        {
            // Pazo's notice (E78.0, variant B, C136): the box in two lines until the user's next gesture.
            g.setColour (accent);
            g.fillRoundedRectangle (box.withWidth (3.0f).reduced (0.0f, 5.0f).translated (5.0f, 0.0f), 1.5f);
            auto in = box.reduced (14.0f, 2.0f);
            g.setColour (ink);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText ("Pazo" + juce::String::fromUTF8 (" \xc2\xb7 ") + notice.parts, in.removeFromTop (in.getHeight() * 0.5f + 1.0f),
                        juce::Justification::centredLeft, true);
            g.setColour (accent);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText (live::noticeWhen (notice.state), in, juce::Justification::centredLeft, true);
        }
        else
        {
            const auto name = songTitle();
            const auto snap = pattern().snapshot();
            const juce::String modeName (scaleDef (snap.mode).name);
            juce::String key = juce::String (tonicName (snap.root, snap.mode)) + " " + (modeName == "Natural minor" ? juce::String ("minor") : modeName.toLowerCase());
            auto in = box.reduced (14.0f, 0.0f);
            g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
            g.setColour (name.isNotEmpty() ? ink : dim);
            const auto shownName = name.isNotEmpty() ? name + (shownUnsaved ? " *" : "") : juce::String ("Untitled song");
            const float keyWidth = juce::jmin (in.getWidth() * 0.55f, trado::ui::SongBarView::textWidth (key, 11.5f, false) + 4.0f);
            g.drawText (shownName, in.withTrimmedRight (keyWidth + 8.0f), juce::Justification::centredLeft, true);
            g.setFont (juce::FontOptions (11.5f));
            g.setColour (dim);
            g.drawText (key, in.removeFromRight (keyWidth), juce::Justification::centredRight, true);
        }
    }


    if (composeView || ! lanesPanelIsFolded())
        paintComposeStudioSplit (g);
    else
    {
        g.setColour (panel);
        g.fillRoundedRectangle (foldedPanelBox.toFloat(), 8.0f);
        g.setColour (rhythm);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("STYLE", foldedPanelBox.withTrimmedLeft (10).withWidth (42), juce::Justification::centredLeft);
    }
    if (! composeView)
    {
        g.setColour (rhythm);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("LANES", lanesHeaderBox.withWidth (42), juce::Justification::centredLeft);
        if (hasLoopWarning)
        {
            g.setColour (juce::Colour (0xffe9b653));
            g.setFont (juce::FontOptions (10.5f));
            g.drawText (loopWarningText, loopWarningBox, juce::Justification::centredLeft, true);
        }
        paintLaneRuler (g);
    }
    if (composeView)
        paintComposePreview (g);
}

// The voice the style of the recipe writes at the pad's point (`generate`: voicing and strum when the style says one, the passing chord only from its
// intensity), against the voice of the part. A part without recipe, or one that is not playing chords (Spread and Strum are then off), shows no mark.
CasalEditor::VoiceEdits CasalEditor::voiceEdits()
{
    VoiceEdits e;
    const auto& recipe = bank.recipe (bank.getActive());
    const int index = recipe.has() ? library->styles.names.indexOf (recipe.style) : -1;
    if (index < 0)
        return e;
    const auto& style = library->styles.items[(size_t) index];
    const auto& music = library->music;
    const auto name = [] (const DataNames& names, int i) { return juce::String::fromUTF8 (names.name[(size_t) i].c_str()); };
    e.styleName = juce::String::fromUTF8 (library->styles.names.name[(size_t) index].c_str());
    const bool chord = pattern().getVoiceMode() == VoiceChord;
    if (chord && style.voicing >= 0)
        e.voicing = pattern().getVoicing() != style.voicing, e.voicingName = name (music.voicings, style.voicing);
    if (chord && style.strum >= 0)
        e.strum = pattern().getStrum() != style.strum + 1, e.strumName = name (music.strums, style.strum);
    const int passingWanted = style.passing >= 0 && recipe.y >= style.passingFrom ? style.passing + 1 : 0;
    e.passing = pattern().getPassing() != passingWanted;
    e.passingName = passingWanted > 0 ? name (music.passing, passingWanted - 1) : juce::String ("no passing chord");
    return e;
}

void CasalEditor::setComposeView (bool on, bool persist)
{
    const bool changed = (composeView != on);
    composeView = on;
    casalProcessor.editorViewMode.store (on ? 0 : 1, std::memory_order_relaxed);
    if (persist)
        saveComposePref (on);
    viewToggle.setChosen (on ? 0 : 1);
    if (changed)
        harmony->closeBoth(); // a view opens with Edit and the Palette closed
    updateComposeVisibility();
    updateLoopWarning();
    updateComposeStatus();
    if (changed)
    {
        const int fit = std::clamp (desiredHeight(), kMinHeight, kMaxAutoHeight);
        if (getHeight() == lastAutoHeight || lastAutoHeight == 0)
        {
            lastAutoHeight = fit;
            setSize (getWidth(), fit);
        }
        resized();
        repaint();
    }
}

void CasalEditor::paintComposePreview (juce::Graphics& g)
{
    if (composePreviewBox.getWidth() < 120 || composePreviewBox.getHeight() < 40)
        return;
    g.setColour (bg.withAlpha (0.55f));
    g.fillRoundedRectangle (composePreviewBox.toFloat(), 6.0f);
    g.setColour (line);
    g.drawRoundedRectangle (composePreviewBox.toFloat().reduced (0.5f), 6.0f, 1.0f);

    auto area = composePreviewBox.reduced (8, 5);
    auto hdr = area.removeFromTop (22);
    g.setColour (dim.brighter (0.12f));
    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    const auto titleBox = hdr.removeFromLeft (80);
    g.drawText ("LIVE PHRASE", titleBox, juce::Justification::centredLeft);
    const auto& pat = pattern();
    const auto snap = pat.playedSnapshot();
    if (hasLoopWarning)
    {
        g.setColour (juce::Colour (0xffe9b653));
        g.setFont (juce::FontOptions (10.5f));
        g.drawFittedText (loopWarningText, loopWarningBox, juce::Justification::centredLeft, 1, 0.85f);
    }

    const int steps = std::clamp (std::max (snap.length[Gate], snap.length[PitchA]), 1, kMaxSteps);
    // Beat & chord-name header strip directly above Gate / Pitch A (Compose Option B).
    if (area.getHeight() >= 56)
    {
        auto beatRow = area.removeFromTop (14);
        const float cellW = (float) beatRow.getWidth() / (float) steps;
        const int beats = std::max (1, (steps + 3) / 4);
        const bool flats = prefersFlats (snap.root, snap.mode);
        const auto beatText = [] (int b) { return "Beat " + juce::String (b + 1); };
        const auto beatWidth = [&] (int b) { return trado::ui::SongBarView::textWidth (beatText (b), 9.5f, false) + 4.0f; };
        const auto alphaAt = [&] (int step) { return step < snap.length[Gate] ? 0.90f : 0.45f; };
        const auto entries = library != nullptr ? casal::ui::chordEntries (snap, steps) : std::vector<casal::ui::ChordEntry> {};
        for (int b = 0; b < beats; ++b)
        {
            const float bx = (float) beatRow.getX() + cellW * (float) (b * 4);
            float bw = cellW * (float) std::min (4, steps - b * 4);
            for (const auto& e : entries) // a chord that enters inside the beat keeps its place
                if (e.step > b * 4 && e.step < b * 4 + 4)
                {
                    bw = cellW * (float) (e.step - b * 4);
                    break;
                }
            if (bw < beatWidth (b))
                continue;
            g.setColour (dim.withAlpha (alphaAt (b * 4)));
            g.setFont (juce::FontOptions (9.5f));
            g.drawText (beatText (b), juce::Rectangle<float> (bx + 2.0f, (float) beatRow.getY(), bw - 2.0f, (float) beatRow.getHeight()),
                        juce::Justification::centredLeft, false);
        }
        // Each chord at the step it enters, up to the next beat number or the next chord.
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& e = entries[i];
            const float left = (float) beatRow.getX() + cellW * (float) e.step;
            const bool onBeat = e.step % 4 == 0;
            int end = std::min (steps, (e.step / 4 + 1) * 4);
            if (i + 1 < entries.size())
                end = std::min (end, entries[i + 1].step);
            const float right = (float) beatRow.getX() + cellW * (float) end;
            const bool besideBeat = onBeat && right - left >= beatWidth (e.step / 4);
            const float x = left + (besideBeat ? beatWidth (e.step / 4) + 4.0f : 2.0f);
            if (right - x < 12.0f)
                continue;
            const auto cname = chordLabel (library->qualities, snap.root, snap.mode, snap.chordDegree[(size_t) e.cell],
                                           snap.chordQuality[(size_t) e.cell], snap.harmonize, snap.shape, flats).name;
            g.setColour (melodyA.withAlpha (alphaAt (e.step)));
            g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            g.drawText ((besideBeat ? juce::String::fromUTF8 ("\xc2\xb7 ") : juce::String()) + juce::String::fromUTF8 (cname.c_str()),
                        juce::Rectangle<float> (x, (float) beatRow.getY(), right - x, (float) beatRow.getHeight()), juce::Justification::centredLeft, true);
        }
        area.removeFromTop (2);
    }
    else
    {
        area.removeFromTop (3);
    }

    const long long globalStep = casalProcessor.getDisplayStep();
    paintPatternRows (g, area, snap, casal::ui::chordMarks (snap, steps), globalStep < 0 ? -1 : laneStepIndex (pat, Gate, globalStep),
                      globalStep < 0 ? -1 : laneStepIndex (pat, PitchA, globalStep), nullptr);

    // Crisp vertical loop boundary bar when Gate is shorter than Pitch A.
    if (snap.length[Gate] > 0 && snap.length[Gate] < steps)
    {
        const float cellW = (float) area.getWidth() / (float) steps;
        const float lx = (float) area.getX() + cellW * (float) snap.length[Gate];
        g.setColour (rhythm.withAlpha (0.80f));
        g.fillRoundedRectangle (lx - 0.75f, (float) area.getY(), 1.5f, (float) area.getHeight(), 0.75f);
    }
}

// The LIVE PATTERN rows: Gate, Pitch A and, for the preview of a browser, a row with the notes the engine plays. The editor's own preview
// (paintComposePreview) and the card of the browsers draw the same thing; `notes` is null in the first.
void CasalEditor::paintPatternRows (juce::Graphics& g, juce::Rectangle<int> area, const Snapshot& pat, const std::vector<int>& marks, int gatePlay, int pitchPlay,
                                    const casal::ui::PreviewData* notes)
{
    const int gateLen = pat.length[Gate];
    const int pitchLen = pat.length[PitchA];
    const int steps = std::clamp (std::max (gateLen, pitchLen), 1, kMaxSteps);
    const float cellW = (float) area.getWidth() / (float) steps;
    const auto gateRow = area.removeFromTop (16);
    area.removeFromTop (3);
    const auto pitchRow = notes != nullptr ? area.removeFromTop (24) : area;
    juce::Rectangle<int> notesRow;
    if (notes != nullptr)
    {
        area.removeFromTop (3);
        notesRow = area;
    }

    for (int i = 0; i < steps; ++i)
    {
        const float x = (float) gateRow.getX() + cellW * (float) i;
        const bool gActive = i < gateLen;
        const bool gOn = gActive && pat.steps[Gate][(size_t) i] != 0;
        const auto gc = juce::Rectangle<float> (x + 1.0f, (float) gateRow.getY(), std::max (2.0f, cellW - 2.0f), (float) gateRow.getHeight());
        g.setColour (gActive ? cell : cellOff);
        g.fillRoundedRectangle (gc, 2.5f);
        g.setColour (rhythm.withAlpha (gActive ? (gOn ? 0.95f : 0.35f) : 0.14f));
        if (gOn)
            g.fillEllipse (gc.withSizeKeepingCentre (std::min (8.0f, gc.getWidth() - 2.0f), 8.0f));
        else
            g.drawEllipse (gc.withSizeKeepingCentre (std::min (8.0f, gc.getWidth() - 2.0f), 8.0f), 1.0f);
        if (i == gatePlay)
        {
            g.setColour (ink);
            g.drawRoundedRectangle (gc, 2.5f, 1.1f);
        }

        const bool pActive = i < pitchLen;
        const auto pc = juce::Rectangle<float> (x + 1.0f, (float) pitchRow.getY(), std::max (2.0f, cellW - 2.0f), (float) pitchRow.getHeight());
        g.setColour (pActive ? cell : cellOff);
        g.fillRoundedRectangle (pc, 2.5f);
        const float v = (float) pat.steps[PitchA][(size_t) i] / (float) laneMax (PitchA);
        if (v > 0.0f)
        {
            g.setColour (melodyA.withAlpha (pActive ? (gOn ? 0.9f : 0.45f) : 0.14f));
            g.fillRoundedRectangle (pc.withTrimmedTop (pc.getHeight() * (1.0f - v)), 2.5f);
        }
        else if (pActive && gOn)
        {
            const float velFrac = pat.laneOn[Velocity]
                ? (float) pat.steps[Velocity][(size_t) (i % std::max (pat.length[Velocity], 1))] / 127.0f
                : 0.7f;
            const float rootH = std::clamp (0.28f + 0.42f * velFrac, 0.25f, 0.75f);
            g.setColour (melodyA.withAlpha (0.85f));
            g.fillRoundedRectangle (pc.withTrimmedTop (pc.getHeight() * (1.0f - rootH)), 2.5f);
        }
        if (i == pitchPlay)
        {
            g.setColour (ink);
            g.drawRoundedRectangle (pc, 2.5f, 1.1f);
        }
    }

    // What the engine plays: one small bar per note at its step (a strum pushes it later), low notes at the bottom; the notes of a passing chord in the second colour.
    if (notes != nullptr && ! notesRow.isEmpty())
    {
        g.setColour (cell);
        g.fillRoundedRectangle (notesRow.toFloat(), 2.5f);
        const float rowH = (float) notesRow.getHeight() - 6.0f;
        const float range = (float) (notes->hi - notes->lo + 1);
        const float barH = std::clamp (rowH / range, 2.0f, 4.0f);
        for (const auto& n : notes->notes)
        {
            const float x = (float) notesRow.getX() + cellW * n.step;
            const float y = (float) notesRow.getBottom() - 3.0f - rowH * ((float) (n.note - notes->lo) + 0.5f) / range - barH * 0.5f;
            g.setColour ((n.passing ? melodyB : melodyA).withAlpha (0.92f));
            g.fillRoundedRectangle (x + 1.0f, y, std::max (3.0f, cellW * 0.7f), barH, 1.0f);
        }
    }

    // Subtle vertical chord-change guides projected onto the Compose pattern preview.
    const auto bottom = notes != nullptr ? notesRow.getBottom() : pitchRow.getBottom();
    for (const int pos : marks)
        if (pos > 0 && pos < steps)
        {
            const float gx = (float) gateRow.getX() + cellW * (float) pos;
            g.setColour (melodyA.withAlpha (0.35f));
            g.fillRect (gx - 0.75f, (float) gateRow.getY(), 1.5f, (float) (bottom - gateRow.getY()));
        }
}

// Edit or the Palette opened or closed. A window with the height it gave itself follows; one the user sized keeps it.
void CasalEditor::layoutAfterHarmony()
{
    const int fit = std::clamp (desiredHeight(), kMinHeight, kMaxAutoHeight);
    if (getHeight() == lastAutoHeight)
    {
        lastAutoHeight = fit;
        setSize (getWidth(), fit);
    }
    resized();
    repaint();
}

// Shared chords | Own chords, from the Harmony block and from the menu of the track.
void CasalEditor::toggleOwnChords()
{
    auto link = bank.getSongLink();
    link.ownHarmony = ! link.ownHarmony;
    if (link.track.empty())
        link.track = "Track 1";
    bank.setSongLink (link);
    refreshTracks();
    harmony->refresh();
}

// Save... of the Harmony block: the name, then `saveUserEntry` (the check, the file, the library).
void CasalEditor::saveProgressionDialog()
{
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Save chord lane as progression",
                                                                         "Save the Chord lane of this part as a progression in your data folder (progressions/user), to pick it from Progression.",
                                                                         juce::MessageBoxIconType::NoIcon);
    const auto& pat = pattern();
    window->addTextEditor ("name", juce::String (tonicName (pat.getRoot(), pat.getMode())) + " " + scaleDef (pat.getMode()).name + " prog", "Name:");
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window] (int r)
    {
        const auto name = window->getTextEditorContents ("name").trim();
        if (r != 1 || safe == nullptr || safe->library == nullptr || name.isEmpty())
            return;
        const auto id = usersave::makeId (name, "progression", usersave::factoryIds ("progressions"));
        safe->saveUserEntry ("progressions", usersave::progressionEntry (safe->pattern().snapshot(), safe->library->qualities, id, name), name, false);
    }), true);
}

// The save itself, on the message thread. The entry is checked as the user data check it before anything is written; a factory id is refused, an id of the
// user's own asks before it is replaced. Then the library of this instance is extended in place when that moves no index (`usersave::libraryAfterSave`), so the
// entry is in the browser at once; otherwise the message says it comes with new instances. Nothing here touches the audio thread, a part or the saved state's format.
void CasalEditor::saveUserEntry (const juce::String& table, const juce::var& entry, const juce::String& name, bool replace)
{
    using Status = usersave::SaveResult::Status;
    const auto title = table == "styles" ? juce::String ("Save part as style") : juce::String ("Save chord lane as progression");
    const auto saved = usersave::saveEntry (userdata::defaultDirectory(), table, entry, replace);
    if (saved.status == Status::exists)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, title,
                                            "\"" + name + "\" is already saved in your data folder (" + saved.file.getFileName() + "). Replace it?", "Replace", "Cancel", this,
                                            juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), table, entry, name] (int ok)
                                            {
                                                if (ok != 0 && safe != nullptr)
                                                    safe->saveUserEntry (table, entry, name, true);
                                            }));
        return;
    }
    if (saved.status != Status::saved)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, "Not saved: " + saved.reason);
        return;
    }

    juce::String why;
    const auto extended = usersave::libraryAfterSave (*casalProcessor.getLibrary(), table, saved, &why);
    adoptLibrary (extended);
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title,
                                            "Saved to " + saved.file.getFullPathName() + "\n\n"
                                                + (extended != nullptr ? juce::String ("It is already in the browser of this instance.")
                                                                       : "It appears in new instances (" + why + ")."));
}

namespace
{
// "Verse" -> "Verse 2", "Verse 2" -> "Verse 3": the first number not taken by another part. An unnamed part gives an unnamed copy.
std::string nextCopyName (const std::string& name, const std::vector<std::string>& taken)
{
    if (name.empty())
        return name;
    size_t digits = name.size();
    while (digits > 0 && std::isdigit (static_cast<unsigned char> (name[digits - 1])))
        --digits;
    std::string base = digits > 0 && digits < name.size() && name[digits - 1] == ' ' ? name.substr (0, digits - 1) : name;
    for (int n = 2; n < 1000; ++n)
    {
        const auto suffix = " " + std::to_string (n);
        const auto candidate = base.substr (0, std::min (base.size(), (size_t) kMaxPartName - suffix.size())) + suffix;
        if (std::find (taken.begin(), taken.end(), candidate) == taken.end())
            return candidate;
    }
    return base;
}
} // namespace

// "+ Part": the new part goes behind the chosen one. Variation, Breakdown and Bridge are copies of the
// chosen part with the X / Y moves of C118; Copy of... takes any part of the song.
void CasalEditor::showAddPartMenu (juce::Rectangle<int> screenArea)
{
    const int total = totalSongParts();
    const int chosen = std::clamp (chosenPart(), 0, total - 1);
    const bool room = total < kPatterns;
    const auto label = [this] (int slot)
    {
        const auto name = bank.partName (slot);
        return name.empty() ? "part " + juce::String (slot + 1) : juce::String::fromUTF8 (name.c_str());
    };

    juce::PopupMenu menu;
    menu.addSectionHeader (room ? "ADD A PART AFTER " + label (chosen).toUpperCase() : juce::String ("THE SONG HAS 32 PARTS, THE MOST THERE CAN BE"));
    const auto item = [&menu, room] (int id, const juce::String& title, const juce::String& hint)
    {
        juce::PopupMenu::Item it;
        it.itemID = id;
        it.isEnabled = room;
        it.customComponent = new trado::ui::PartMenuItem (title, hint, ink, dim, accent);
        menu.addItem (std::move (it));
    };
    item (1, "Empty part", "Same key, a chord to start from");
    item (2, "Variation of " + label (chosen), "Same chords, new rhythm (Reroll)");
    item (3, "Breakdown of " + label (chosen), "Same chords, fewer notes, lower");
    item (4, "Bridge", "New chords: pick them in the Palette");

    juce::PopupMenu copies;
    for (int i = 0; i < total; ++i)
        copies.addItem (100 + i, juce::String (i + 1) + "  " + label (i));
    juce::PopupMenu::Item copyItem;
    copyItem.isEnabled = room;
    copyItem.customComponent = new trado::ui::PartMenuItem ("Copy of...", "Any part of this song", ink, dim, accent, true);
    copyItem.subMenu.reset (new juce::PopupMenu (copies));
    menu.addItem (std::move (copyItem));

    if (screenArea.isEmpty())
        screenArea = songBar.localAreaToGlobal (songBar.addBounds());
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (screenArea).withMinimumWidth (330),
                                         [safe = juce::Component::SafePointer<CasalEditor> (this), chosen] (int r)
                                         {
                                             if (safe == nullptr || r == 0)
                                                 return;
                                             if (r == 1)
                                                 safe->addPartInSong (chosen);
                                             else if (r >= 2 && r <= 4)
                                                 safe->derivePartPreset (r, chosen);
                                             else if (r >= 100 && r < 100 + kPatterns)
                                                 safe->copyPartInSong (r - 100, chosen);
                                         });
}

// A copy of `sourceSlot` right behind `afterSlot`, named with the next number ("Verse 2"). The song operations only copy next to the source, so the copy
// is moved the rest of the way with the same ones.
void CasalEditor::copyPartInSong (int sourceSlot, int afterSlot)
{
    const int total = totalSongParts();
    if (total >= kPatterns || sourceSlot < 0 || sourceSlot >= total || afterSlot < 0 || afterSlot >= total)
        return;
    std::vector<std::string> names;
    for (int i = 0; i < total; ++i)
        names.push_back (bank.partName (i));
    const auto name = nextCopyName (bank.partName (sourceSlot), names);
    duplicatePartInSong (sourceSlot);
    int at = sourceSlot + 1;
    if (bank.getActive() != at)
        return; // it did not copy
    const int target = afterSlot + 1; // right behind the chosen part, wherever the copy started
    while (at < target)
        movePartInSong (at++, 1);
    while (at > target)
        movePartInSong (at--, -1);
    bank.setPartName (at, name);
    refreshPartNames();
}

void CasalEditor::derivePartPreset (int preset, int srcSlot)
{
    std::vector<std::string> names;
    for (int i = 0; i < totalSongParts(); ++i)
        names.push_back (bank.partName (i));
    const auto srcName = bank.partName (srcSlot);
    duplicatePartInSong (srcSlot);
    const int dstSlot = bank.getActive();
    if (dstSlot == srcSlot)
        return;

    // Name the derived part cleanly.
    std::string nextName;
    if (preset == 3)
        nextName = "Breakdown";
    else if (preset == 4)
        nextName = "Bridge";
    else
        nextName = nextCopyName (srcName, names);
    if (nextName.size() > (size_t) kMaxPartName)
        nextName.resize ((size_t) kMaxPartName);
    bank.setPartName (dstSlot, nextName);

    // Optional harmonic rotation for Bridge.
    if (preset == 4)
    {
        harmony->rotate (+1);
        harmony->setPaletteOpen (true); // the chords are the point of a bridge: the Palette is there to change them
    }

    const int dx = preset == 2 ? 15 : (preset == 3 ? -25 : 0);
    const int dy = preset == 2 ? 15 : (preset == 3 ? -20 : 15);

    const auto recipe = bank.recipe (dstSlot);
    if (recipe.has() && library != nullptr)
    {
        if (const int si = library->styles.names.indexOf (recipe.style); si >= 0)
        {
            const int nx = std::clamp (recipe.x + dx, 0, 100);
            const int ny = std::clamp (recipe.y + dy, 0, 100);
            const uint32_t nextSeed = recipe.seed + 1u;
            bank.setRecipe (dstSlot, makeRecipe (recipe.style, nextSeed, nx, ny));
            auto snap = generate (pattern().snapshot(), library->styles.items[(size_t) si], library->sources(), nextSeed, nx, ny);
            pattern().load (snap);
            casalProcessor.syncPadToRecipe();
        }
    }
    else
    {
        // Manual part without recipe: adjust unlocked Gate density subtly while respecting cell locks.
        auto snap = pattern().snapshot();
        const int gLen = snap.length[Gate];
        for (int i = 0; i < gLen; ++i)
        {
            if (((snap.locks[Gate] >> i) & 1u) != 0u)
                continue;
            if (dx > 0 && (i % 4 == 2) && snap.steps[Gate][(size_t) i] == 0)
                snap.steps[Gate][(size_t) i] = 1;
            else if (dx < 0 && (i % 2 == 1) && snap.steps[Gate][(size_t) i] != 0)
                snap.steps[Gate][(size_t) i] = 0;
        }
        pattern().load (snap);
    }

    refreshPartNames();
    refreshControls();
    syncRecipeControls();
    repaint();
}

// Save as style... on the Style panel: the name, then `saveUserEntry`.
void CasalEditor::saveStyleDialog()
{
    auto* window = new trado::ui::menus::Dialog (casal::ui::menuColours, "Save part as style",
                                                                         "Save the pattern and voice of this part, with the weights of its Gate, as a style in your data folder (styles/user), to pick it from Style.",
                                                                         juce::MessageBoxIconType::NoIcon);
    const auto partName = bank.partName (bank.getActive());
    window->addTextEditor ("name", partName.empty() ? juce::String ("My style") : juce::String::fromUTF8 (partName.c_str()), "Style name:");
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<CasalEditor> (this), window] (int r)
    {
        const auto name = window->getTextEditorContents ("name").trim();
        if (r != 1 || safe == nullptr || safe->library == nullptr || name.isEmpty())
            return;
        const auto id = usersave::makeId (name, "style", usersave::factoryIds ("styles"));
        safe->saveUserEntry ("styles", usersave::styleEntry (safe->pattern().playedSnapshot(), id, name, safe->bank.getActive() + 1), name, false);
    }), true);
}

void CasalEditor::fillSynthProfileBox()
{
    const auto fillBox = [this] (juce::ComboBox& box)
    {
        box.clear (juce::dontSendNotification);
        box.addItem ("Generic (no profile)", 1);
        bool anyUser = false;
        if (! synthTable.profiles.empty())
            box.addSeparator();
        for (size_t i = 0; i < synthTable.profiles.size(); ++i)
        {
            const auto& p = synthTable.profiles[i];
            if (p.user && ! anyUser)
            {
                anyUser = true;
                box.addSeparator();
            }
            box.addItem (juce::String::fromUTF8 (p.name.c_str()), 2 + (int) i);
        }
        if (! synthMissingShown.empty())
        {
            box.addSeparator();
            box.addItem (juce::String::fromUTF8 (synthMissingShown.c_str()) + " (missing)", kSynthMissingId);
        }
        box.setSelectedId (synthProfileItemId (bank, synthTable), juce::dontSendNotification);
    };
    synthMissingShown = missingSynthProfile (bank, synthTable);
    fillBox (synthProfileBox);
    fillBox (composeSynthProfileBox);
}

// The Settings window: how this instance is played and routed. The controls are the editor's; the window borrows them while it is open.
void CasalEditor::openSettingsWindow()
{
    const bool same = layer != nullptr && dynamic_cast<casal::ui::SettingsWindow*> (layer.get()) != nullptr;
    closeLayer();
    if (same)
        return; // the gear again closes it
    using Item = casal::ui::SettingsWindow::Item;
    std::vector<Item> rows {
        { "MIDI OUT", "Channel", &channelBox, "The MIDI channel the notes are sent on" },
        { {}, "Track offset", &trackOffset, "Moves every note of this instance, in every part: -63 ms (ahead) to +63 ms (behind)" },
        { {}, "Synth profile", &synthProfileBox, "The synth behind this instance: sets Slide mode and Pitch bend range when you pick it, and names its controllers in the CC lanes" },
        { {}, "Slide mode", &slideMode, "How the Slide lane glides: a pitch bend sweep or the synth's own portamento" },
        { {}, "Portamento time", &portaTime, "Sent with CC 5 in portamento mode" },
        { {}, "Pitch bend range", &bendRange, "What your synth uses for pitch bend: the Slide lane needs it to reach the next note" },
        { {}, "What advances the steps", &advance, "The host's clock, each note you play, or the clock with a note that resets" },
        { "RECALL OF PARTS BY MIDI", "When it changes", &recallMode, "32 input notes pick part 1 to 32" },
        { {}, "Notes", &recallNote, "The first of the 32 input notes: one note per part, from the first. The notes Casal uses are consumed, they do not reach the output" },
        { "MIDI IN", "What they do", &inputMode, "Transpose: last note transposes. Chord follow: held notes are the chord. MIDI Bind: white keys from C2 trigger palette chords with 1 finger" },
        { {}, "Range, lowest note", &transposeLow, "The lowest note that transposes or sets the chord. The middle of the range is zero and the last note played stays" },
        { {}, "Range, highest note", &transposeHigh, "The highest note of the range (at most 24 semitones from the middle)" },
        { "SONG", "Loop | Song", &songModeToggle, "Loop: the part you choose repeats. Song: at the end of a part the next one plays, and after the last one the first. How long each part lasts is set per part" },
        { {}, "Follow Trado", &followTradoToggle, "On (the default), the part changes a Trado sends come in here, and with Link on Trado leads the structure (Song mode waits for it). Off, this instance plays on its own. Link with the other Casal stays as it is" },
        { "DISPLAY", "Zoom", &zoomBox, "How big the whole interface is drawn (not part of the song)" } };
    layer = std::make_unique<casal::ui::SettingsWindow> (std::move (rows));
    layer->onClose = [this] { closeLayer(); };
    addAndMakeVisible (*layer);
    layer->setBounds (getLocalBounds());
    layer->toFront (true);
    layer->grabKeyboardFocus();
    refreshControls();
}

void CasalEditor::updateLoopWarning()
{
    const auto loop = casalProcessor.getHostLoop();
    const auto snap = pattern().snapshot();
    const auto mismatch = hostLoopMismatch (snap, loop.looping, loop.loopBeats, loop.beatsPerBar);
    const bool isFree = bank.getClockMode() == ClockFree;
    shownLoop = loop;
    shownClockMode = bank.getClockMode();
    const bool wasVisible = hasLoopWarning;
    hasLoopWarning = mismatch.active && ! isFree;
    if (! mismatch.active)
    {
        loopWarnButton.setVisible (false);
        if (wasVisible && ! composeView) resized();
        repaint (loopWarningBox);
        return;
    }
    const auto cut = casal::ui::loopCut (snap, loop.endPpq);
    const auto label = chordLabel (library->qualities, snap.root, snap.mode, snap.chordDegree[(size_t) cut.cell],
                                    snap.chordQuality[(size_t) cut.cell], snap.harmonize, snap.shape, prefersFlats (snap.root, snap.mode));
    const auto text = "DAW loop ends before " + juce::String::fromUTF8 (label.name.c_str()) + " (step " + juce::String (cut.step + 1) + ")";
    if (text != loopWarningText)
    {
        loopWarningText = text;
        repaint();
    }
    loopWarnButton.setDisplay ("Use Free", false);
    loopWarnButton.setTooltip (loopWarningText + ". Use Free to continue across the DAW loop.");
    loopWarnButton.setVisible (hasLoopWarning);
    if (wasVisible != hasLoopWarning) { if (! composeView) resized(); repaint(); }
}

void CasalEditor::openCycleWindow()
{
    const bool same = layer != nullptr && dynamic_cast<casal::ui::CycleWindow*> (layer.get()) != nullptr;
    closeLayer();
    if (same)
        return; // the same click again closes it
    auto window = std::make_unique<casal::ui::CycleWindow> ([this] { return pattern().snapshot(); },
                                                            [this] { return casalProcessor.getHostLoop(); },
                                                            [this] { return bank.getClockMode(); });
    window->onClose = [this] { closeLayer(); };
    layer = std::move (window);
    addAndMakeVisible (*layer);
    layer->setBounds (getLocalBounds());
    layer->toFront (true);
    layer->grabKeyboardFocus();
}

void CasalEditor::resized()
{
    if (lastAutoHeight != 0 && getHeight() != lastAutoHeight)
        casalProcessor.editorHeight.store (getHeight()); // the user's height, for the next time the editor opens
    if (lastAutoHeight != 0)
        casalProcessor.editorWidth.store (getWidth() == lastAutoWidth ? 0 : getWidth()); // and the width, unless it is the default
    auto r = getLocalBounds().reduced (10, 0);
    auto top = r.removeFromTop (kTop);
    // The right end reads as Trado's: the gear last, Sync next to it (Casal adds Host | Free and Link at its left), then the .mid grip and Undo / Redo.
    // Cycle and the loop warning live in Live phrase (Compose) or the fixed Lanes header.
    namespace bars = topbar::layout; // shared with Trado (common/TopBarLayout.h)
    bars::takeGearAndSync (top, settingsButton, 3, sync, topbar::SyncButton::kWidth, 5); // the gear: MIDI output, recall and input notes
    top.removeFromRight (6);
    clockModeButton.setBounds (top.removeFromRight (casal::ui::ClockModeButton::kWidth).reduced (0, 5));
    top.removeFromRight (6);
    linkButton.setBounds (top.removeFromRight (casal::ui::LinkButton::kWidth).reduced (0, 5));
    top.removeFromRight (8);
    const int midiW = (getWidth() >= 1340) ? bars::kMidiWidth : bars::kMidiCompactWidth;
    midiHandle.setBounds (top.removeFromRight (midiW).reduced (0, 5));
    top.removeFromRight (10);
    bars::takeHistory (top, undoButton, redoButton, 5); // Undo and Redo of the shown part
    fileButton.setBounds (top.removeFromLeft (bars::kIconWidth).reduced (0, 4)); // the menu at the left, like Trado's
    top.removeFromLeft (8);
    top.removeFromLeft (92);
    // The song loaded, beside the title, between its arrows: Trado's Presets place, the style button's look.
    bars::takeSongGroup (top, songPrev, songsButton, songNext, 160, 6, 6);
    top.removeFromLeft (12);
    top.removeFromRight (6);
    reloadButton.setBounds (top.removeFromRight (reloadButton.isVisible() ? 64 : 0).reduced (0, 7));
    constexpr int kViewToggleWidth = 144;
    const int infoW = std::clamp (top.getWidth() - kViewToggleWidth - 10, 140, kSongInfoWidth);
    songInfoBox = top.removeFromLeft (infoW);
    top.removeFromLeft (10);
    const int centerToggleX = (getWidth() - kViewToggleWidth) / 2;
    if (centerToggleX >= top.getX() && centerToggleX + kViewToggleWidth <= top.getRight())
        viewToggle.setBounds (centerToggleX, top.getY() + 5, kViewToggleWidth, top.getHeight() - 10);
    else
        viewToggle.setBounds (top.removeFromLeft (kViewToggleWidth).reduced (0, 5));

    if (songView != nullptr)
        songView->setBounds (getLocalBounds().withTrimmedTop (kTop)); // the expanded song covers the body; the title bar stays
    if (newSongSheet != nullptr)
        newSongSheet->setBounds (getLocalBounds()); // New song covers everything
    // The song bar below the title bar, in Compose and in Lanes.
    songBar.setBounds (r.removeFromTop (trado::ui::SongBarView::kHeightCompact));
    r.removeFromTop (6);

    if (composeView)
    {
        harmony->setBounds (r.removeFromTop (harmony->height()));
        r.removeFromTop (8);
        r.removeFromBottom (10);

        // Live phrase always owns the full width, including at the 620 px floor.
        const int previewH = getHeight() < 700 || r.getHeight() < 310 ? 76 : 110;
        composePreviewBox = r.removeFromBottom (previewH);
        r.removeFromBottom (8);
        auto previewHeader = composePreviewBox.reduced (8, 5).removeFromTop (22);
        previewHeader.removeFromLeft (80);
        transportPill.setBounds (previewHeader.removeFromLeft (kTransportWidth));
        previewHeader.removeFromLeft (6);
        composeCycleCard.setBounds (previewHeader.removeFromLeft (202));
        previewHeader.removeFromLeft (10);
        openLanesButton.setBounds (previewHeader.removeFromRight (126));
        previewHeader.removeFromRight (8);
        loopWarnButton.setBounds (previewHeader.removeFromRight (64));
        previewHeader.removeFromRight (6);
        loopWarningBox = previewHeader;

        compactCompose = r.getHeight() < 240;
        layoutStudioPanels (r, compactCompose);
    }
    else
    {
        composePreviewBox = {};
        harmony->setBounds (r.removeFromTop (harmony->height()));
        r.removeFromTop (6);
        lanesHeaderBox = r.removeFromTop (kLaneHeaderHeight);
        auto header = lanesHeaderBox;
        header.removeFromLeft (42);
        transportPill.setBounds (header.removeFromLeft (210));
        header.removeFromLeft (4);
        composeCycleCard.setBounds (header.removeFromLeft (70).reduced (0, 3));
        header.removeFromLeft (8);
        const juce::Font font (juce::FontOptions (10.5f, juce::Font::bold));
        int totalWidth = 0;
        for (int l = Hold; l < kLanes; ++l)
            totalWidth += (int) std::ceil (juce::GlyphArrangement::getStringWidth (font, chips[(size_t) l].getButtonText())) + 24;
        const float factor = (float) header.getWidth() / std::max (1, totalWidth);
        for (int l = Hold; l < kLanes; ++l)
        {
            const int width = (int) ((std::ceil (juce::GlyphArrangement::getStringWidth (font, chips[(size_t) l].getButtonText())) + 24) * factor);
            chips[(size_t) l].setBounds (header.removeFromLeft (width).reduced (2, 3));
        }
        loopWarningBox = {};
        if (hasLoopWarning)
        {
            auto warning = r.removeFromTop (24);
            loopWarnButton.setBounds (warning.removeFromRight (64).reduced (0, 1));
            loopWarningBox = warning.withTrimmedLeft (42).withTrimmedRight (8);
        }
        laneRulerBox = r.removeFromTop (kLaneRulerHeight);
        r.removeFromBottom (8);
        const bool folded = lanesPanelIsFolded();
        auto panels = r.removeFromBottom (folded ? 36 : kLanesPanelHeight);
        auto handle = r.removeFromBottom (14);
        foldPanels.setBounds (handle.withSizeKeepingCentre (64, 12));
        foldPanels.setButtonText (juce::String::fromUTF8 (folded ? "⌃" : "⌄"));
        r.removeFromBottom (6);
        laneViewport.setBounds (r);
        laneHolder.setSize (r.getWidth() - laneViewport.getScrollBarThickness(), laneContentHeight());
        auto stack = laneHolder.getLocalBounds();
        for (int l = 0; l < kLanes; ++l)
            if (pattern().laneOn (l))
            {
                lanes[(size_t) l]->setBounds (stack.removeFromTop (kLaneHeights[l]));
                stack.removeFromTop (4);
            }
        foldedPanelBox = folded ? panels : juce::Rectangle<int>();
        compactCompose = true;
        // Layout the same controls even while folded, then show just the summary row.
        layoutStudioPanels (panels.withHeight (kLanesPanelHeight), true);
        if (folded)
        {
            auto row = panels.reduced (10, 5);
            row.removeFromLeft (42);
            stylePrev.setBounds (row.removeFromLeft (22)); row.removeFromLeft (4);
            styleBrowse.setBounds (row.removeFromLeft (170)); row.removeFromLeft (4);
            styleNext.setBounds (row.removeFromLeft (22)); row.removeFromLeft (8);
            genDice.setBounds (row.removeFromLeft (90)); row.removeFromLeft (12);
            foldedVoice.setBounds (row.removeFromLeft ((row.getWidth() - 12) / 2));
            row.removeFromLeft (12);
            foldedGroove.setBounds (row);
        }
    }
    updateComposeVisibility();
}

bool CasalEditor::lanesPanelIsFolded() const
{
    const int room = getHeight() - kTop - trado::ui::SongBarView::kHeightCompact - 6 - harmony->height()
                     - 6 - kLaneHeaderHeight - kLaneRulerHeight - (hasLoopWarning ? 24 : 0) - 8 - 14 - 6 - kLanesPanelHeight;
    return room < 32 || lanesFolded.value_or (getHeight() < 700 || room < 240);
}

void CasalEditor::layoutStudioPanels (juce::Rectangle<int> r, bool compact)
{
    compactCompose = compact;
    const auto column = [] (juce::Rectangle<int>& row, int width, juce::Rectangle<int>& caption)
    {
        auto col = row.removeFromLeft (width);
        caption = col.removeFromTop (14);
        row.removeFromLeft (12);
        return col.withHeight (24);
    };

    if (compactCompose)
    {
        // The compact Lanes panels of the approved minimum-height mockup.
        const int styleW = (r.getWidth() - 20) * 28 / 100;
        const int voiceW = (r.getWidth() - 20) * 38 / 100;
        generateBox = r.removeFromLeft (styleW);
        r.removeFromLeft (10);
        inspectorBox = r.removeFromLeft (voiceW);
        r.removeFromLeft (10);
        grooveBox = r;
    }
    else
    {
        generateBox = r.removeFromLeft ((r.getWidth() - 10) * 42 / 100);
        r.removeFromLeft (10);
        inspectorBox = r;
        grooveBox = inspectorBox.removeFromBottom (94);
        inspectorBox.removeFromBottom (8);
    }

    auto style = generateBox.reduced (12, 10);
    auto styleHeader = style.removeFromTop (18);
    saveStyleButton.setBounds (styleHeader.removeFromRight (100));
    styleCaptionBox = styleHeader;
    style.removeFromTop (6);
    if (compactCompose)
    {
        pad.setBounds (style.removeFromLeft (std::min (114, style.getWidth() / 3)));
        style.removeFromLeft (10);
    }
    auto styleRow = style.removeFromTop (compactCompose ? 26 : 34);
    const int arrowW = compactCompose ? 22 : 28;
    stylePrev.setBounds (styleRow.removeFromLeft (arrowW));
    styleRow.removeFromLeft (4);
    styleNext.setBounds (styleRow.removeFromRight (arrowW));
    styleRow.removeFromRight (4);
    styleBrowse.setBounds (styleRow);
    styleBrowse.setCompact (compactCompose ? 11.0f : 13.0f);
    style.removeFromTop (6);
    styleSummaryBox = style.removeFromTop (compactCompose ? 32 : 16);
    style.removeFromTop (compactCompose ? 4 : 6);
    if (compactCompose)
    {
        genDice.setBounds (style.removeFromBottom (28));
        style.removeFromBottom (4);
        variantBox = style.removeFromBottom (18);
        styleDescriptionBox = {};
    }
    else
    {
        auto footer = style.removeFromBottom (34);
        genDice.setBounds (footer.removeFromLeft (footer.getWidth() / 2));
        footer.removeFromLeft (8);
        variantBox = footer;
        style.removeFromBottom (8);
        styleDescriptionBox = style.removeFromTop (32);
        style.removeFromTop (4);
        pad.setBounds (style);
    }
    genSeedLabel.setBounds ({});
    genDice.setFilled (true);

    auto insp = inspectorBox.reduced (12, 10);
    auto header = insp.removeFromTop (26);
    voiceLockButton.setBounds (header.removeFromRight (100));
    header.removeFromRight (8);
    inspectorTabs.setBounds (header.removeFromLeft (std::min (242, header.getWidth())));
    insp.removeFromTop (6);
    inspectorBodyBox = insp;
    const auto placeOct = [this] (juce::Rectangle<int> bounds)
    {
        octaveLabelBox = bounds.removeFromTop (14);
        bounds = bounds.withHeight (24);
        octaveDown.setBounds (bounds.removeFromLeft (24));
        octaveUp.setBounds (bounds.removeFromRight (24));
        octaveValue.setBounds (bounds);
    };
    if (compactCompose)
    {
        auto row1 = insp.removeFromTop (38);
        insp.removeFromTop (4);
        auto row2 = insp.removeFromTop (38);
        insp.removeFromTop (4);
        auto row3 = insp.removeFromTop (38);
        auto smooth = row1.removeFromRight (86);
        voiceLeading.setBounds (column (smooth, smooth.getWidth(), smoothLabelBox));
        row1.removeFromRight (8);
        placeOct (row1.removeFromRight (80));
        row1.removeFromRight (8);
        auto play = column (row1, row1.getWidth(), playAsLabelBox);
        const int chipW = play.getWidth() / 3;
        for (auto& chip : playAsChips) chip.setBounds (play.removeFromLeft (chipW));
        const int half = (row2.getWidth() - 10) / 2;
        registerStrip.setBounds (column (row2, half, registerLabelBox));
        voicingSel.setBounds (column (row2, row2.getWidth(), voicingLabelBox));
        strumSel.setBounds (column (row3, half, strumLabelBox));
        passingSel.setBounds (column (row3, row3.getWidth(), passingLabelBox));
    }
    else
    {
        // Two rows as in Compose; extra height is shared above and between them.
        const int gap = std::max (0, (insp.getHeight() - 76) / 3);
        insp.removeFromTop (gap);
        auto row1 = insp.removeFromTop (38);
        insp.removeFromTop (gap);
        auto row2 = insp.removeFromTop (38);
        placeOct (row1.removeFromRight (88));
        row1.removeFromRight (12);
        auto play = column (row1, std::min (212, row1.getWidth() / 2), playAsLabelBox);
        const int chipW = play.getWidth() / 3;
        for (auto& chip : playAsChips) chip.setBounds (play.removeFromLeft (chipW));
        registerStrip.setBounds (column (row1, row1.getWidth(), registerLabelBox));
        auto smooth = row2.removeFromRight (88);
        voiceLeading.setBounds (column (smooth, smooth.getWidth(), smoothLabelBox));
        row2.removeFromRight (10);
        const int third = (row2.getWidth() - 24) / 3;
        voicingSel.setBounds (column (row2, third, voicingLabelBox));
        strumSel.setBounds (column (row2, third, strumLabelBox));
        passingSel.setBounds (column (row2, row2.getWidth(), passingLabelBox));
    }
    for (auto* sel : { &voicingSel, &strumSel, &passingSel })
        sel->setCompact (20, 3, 11.0f);

    // The Synth tab uses the same inspector space; Groove stays visible below/beside it.
    auto synth = inspectorBodyBox;
    auto synthRow = synth.removeFromTop (38);
    composeSynthProfileBox.setBounds (column (synthRow, (synthRow.getWidth() - 12) / 2, synthProfileLabelBox));
    synthInfoValueBox = column (synthRow, synthRow.getWidth(), synthInfoLabelBox);
    synth.removeFromTop (4);
    ccLanesLabelBox = synth.getHeight() >= 102 ? synth.removeFromTop (14) : juce::Rectangle<int>();
    const int ccH = std::clamp ((synth.getHeight() - 8) / kCcLanes, 20, 48);
    for (auto& row : ccRows) { row->setBounds (synth.removeFromTop (ccH)); synth.removeFromTop (4); }

    auto groove = grooveBox.reduced (12, compactCompose ? 10 : 4);
    auto rateRow = groove.removeFromTop (24);
    rateLabelBox = rateRow.removeFromLeft (compactCompose ? 132 : 128);
    const int rateW = rateRow.getWidth() / kNumRates;
    for (auto& chip : rateChips) chip.setBounds (rateRow.removeFromLeft (rateW));
    const auto slider = [] (juce::Rectangle<int> row, juce::Rectangle<int>& label, juce::Slider& control, int labelW)
    {
        label = row.removeFromLeft (labelW);
        control.setBounds (row);
    };
    groove.removeFromTop (4);
    if (compactCompose)
    {
        const int rowH = std::min (32, groove.getHeight() / 4);
        slider (groove.removeFromTop (rowH), swingLabelBox, swing, 120);
        slider (groove.removeFromTop (rowH), velocityLabelBox, velocity, 120);
        slider (groove.removeFromTop (rowH), humanTimeLabelBox, humanTime, 120);
        slider (groove.removeFromTop (rowH), humanVelocityLabelBox, humanVelocity, 120);
    }
    else
    {
        auto topRow = groove.removeFromTop (28);
        auto left = topRow.removeFromLeft ((topRow.getWidth() - 12) / 2);
        topRow.removeFromLeft (12);
        slider (left, swingLabelBox, swing, 64);
        slider (topRow, velocityLabelBox, velocity, 64);
        auto bottom = groove.removeFromTop (28);
        left = bottom.removeFromLeft ((bottom.getWidth() - 12) / 2);
        bottom.removeFromLeft (12);
        slider (left, humanTimeLabelBox, humanTime, 120);
        slider (bottom, humanVelocityLabelBox, humanVelocity, 120);
    }
    velocityControlBox = velocity.getBounds();
}

void CasalEditor::updateComposeVisibility()
{
    const bool open = composeView || ! lanesPanelIsFolded();
    const bool voice = open && activeComposeTab == casal::ui::ComposeTab::Voice;
    const bool synth = open && activeComposeTab == casal::ui::ComposeTab::Synth;

    laneViewport.setVisible (! composeView);
    openLanesButton.setVisible (composeView);
    transportPill.setVisible (true);
    inspectorTabs.setVisible (open);
    foldPanels.setVisible (! composeView);
    foldedVoice.setVisible (! open);
    foldedGroove.setVisible (! open);
    for (int l = Hold; l < kLanes; ++l) chips[(size_t) l].setVisible (! composeView);
    pad.setVisible (open);
    saveStyleButton.setVisible (open);
    genSeedLabel.setVisible (false);

    for (auto& chip : playAsChips)
        chip.setVisible (voice);
    octaveDown.setVisible (voice);
    octaveUp.setVisible (voice);
    octaveValue.setVisible (voice);
    registerStrip.setVisible (voice);
    voicingSel.setVisible (voice);
    voiceLeading.setVisible (voice);
    strumSel.setVisible (voice);
    passingSel.setVisible (voice);

    for (auto& chip : rateChips)
        chip.setVisible (open);
    humanTime.setVisible (open);
    humanVelocity.setVisible (open);
    composeCycleCard.setVisible (true);
    loopWarnButton.setVisible (hasLoopWarning);
    voiceLockButton.setVisible (voice);
    updateVelocityControl();

    composeSynthProfileBox.setVisible (synth);
    for (auto& row : ccRows)
        if (row != nullptr)
            row->setVisible (synth);

    swing.setVisible (open);
    velocity.setVisible (open);
    velocityLaneButton.setVisible (open && pattern().laneOn (Velocity));
}

void CasalEditor::updateVelocityControl()
{
    const bool lane = pattern().laneOn (Velocity);
    velocity.setEnabled (! lane);
    velocity.setAlpha (lane ? 0.4f : 1.0f);
    const auto textBox = lane ? juce::Slider::NoTextBox : juce::Slider::TextBoxRight;
    if (velocity.getTextBoxPosition() != textBox)
        velocity.setTextBoxStyle (textBox, false, 62, 24);
    velocity.setBounds (lane ? velocityControlBox.withTrimmedRight (64) : velocityControlBox);
    velocityLaneButton.setBounds (velocityControlBox.withTrimmedLeft (std::max (0, velocityControlBox.getWidth() - 62)).withSizeKeepingCentre (58, 22));
    velocityLaneButton.setVisible (lane && (composeView || ! lanesPanelIsFolded()));
}

void CasalEditor::selectComposeTab (casal::ui::ComposeTab tab)
{
    activeComposeTab = tab;
    inspectorTabs.setActiveTab (tab);
    updateComposeVisibility();
    updateComposeStatus();
    repaint (inspectorBox);
}

void CasalEditor::showComposeCcMenu (int lane, juce::Component& target)
{
    const auto* active = casal::synth::active (bank, synthTable);
    const auto plan = ccnames::menuPlan (active);
    const int ccShown = pattern().ccNumber (lane);
    const auto ccLabel = [active] (int n) { return juce::String::fromUTF8 (ccnames::label (active, n).c_str()); };

    juce::PopupMenu menu, all;
    menu.addItem (1000 + kCcOff, "Off (sends nothing)", true, ccShown == kCcOff);
    if (! plan.profileBlock.empty())
    {
        menu.addSeparator();
        menu.addSectionHeader (juce::String::fromUTF8 (active->name.c_str()));
        for (int n : plan.profileBlock)
            menu.addItem (1000 + n, ccLabel (n), true, n == ccShown);
    }
    menu.addSeparator();
    for (int n : plan.common)
        menu.addItem (1000 + n, ccLabel (n), true, n == ccShown);
    menu.addSeparator();
    for (int group = 0; group < 4; ++group)
    {
        juce::PopupMenu numbers;
        for (int n = group * 32; n < group * 32 + 32; ++n)
            numbers.addItem (1000 + n, ccLabel (n), true, n == ccShown);
        all.addSubMenu (juce::String (group * 32) + " - " + juce::String (group * 32 + 31), numbers);
    }
    menu.addSubMenu ("All numbers", all);
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetComponent (&target),
                                         [safe = juce::Component::SafePointer<CasalEditor> (this), lane] (int r)
                                         {
                                             if (safe == nullptr || r < 1000)
                                                 return;
                                             ccnames::assign (safe->pattern(), lane, r - 1000, casal::synth::active (safe->bank, safe->synthTable));
                                             safe->updateComposeStatus();
                                             if (lane >= 0 && lane < kLanes && safe->lanes[(size_t) lane] != nullptr)
                                                 safe->lanes[(size_t) lane]->repaint();
                                         });
}

void CasalEditor::updateComposeStatus()
{
    const auto& pat = pattern();
    const auto snap = pat.snapshot();
    const long long globalStep = casalProcessor.getDisplayStep();
    const bool playing = globalStep >= 0;
    juce::String chordText;
    int stepOneBased = 1;
    const int gateLen = std::max (snap.length[Gate], 1);
    if (playing && library != nullptr)
    {
        const int cell = chordSpanAt (pat, globalStep).cell;
        const auto lbl = chordLabel (library->qualities, snap.root, snap.mode, pat.chordDegree (cell), pat.chordQuality (cell),
                                     snap.harmonize, snap.shape, prefersFlats (snap.root, snap.mode));
        chordText = juce::String::fromUTF8 (lbl.name.c_str());
        stepOneBased = laneStepIndex (pat, Gate, globalStep) + 1;
    }
    const auto* activeSynth = casal::synth::active (bank, synthTable);
    const juce::String synthName = activeSynth != nullptr ? juce::String::fromUTF8 (activeSynth->name.c_str()) : juce::String();
    transportPill.setStatus (playing, chordText, stepOneBased, gateLen, snap.channel, synthName);

    uint64_t rulerSig = 1469598103934665603ull;
    const auto mix = [&rulerSig] (int value) { rulerSig = (rulerSig ^ (uint64_t) (value + 1)) * 1099511628211ull; };
    mix (snap.root); mix (snap.mode); mix (snap.harmonize); mix (snap.shape); mix (snap.stepsPerChord); mix (snap.chordLength);
    for (int c = 0; c < snap.chordLength; ++c)
    {
        mix (snap.chordDegree[(size_t) c]); mix (snap.chordQuality[(size_t) c]); mix (snap.chordSteps[(size_t) c]);
    }
    if (rulerSig != shownRulerSig) { shownRulerSig = rulerSig; if (! composeView) repaint (laneRulerBox); }
    bool relayout = false;
    for (int lane = Cc1; lane < Cc1 + kCcLanes; ++lane)
    {
        const auto text = "CC " + (pat.ccNumber (lane) == kCcOff ? juce::String::fromUTF8 ("–") : juce::String (pat.ccNumber (lane)));
        auto& chip = chips[(size_t) lane];
        if (chip.getButtonText() != text) { chip.setButtonText (text); relayout = true; }
    }
    const auto playedVoice = pat.playedVoice();
    const int v = std::max (0, voicing.getSelectedId() - 1);
    const auto voiceName = playedVoice.voiceMode == VoiceChord ? juce::String ("Chords") : playAsChips[1].getToggleState() ? juce::String ("Arpeggio") : juce::String ("Notes");
    foldedVoice.setButtonText ("VOICE " + voiceName + trado::ui::dot() + (playedVoice.voiceMode == VoiceChord ? voicing.getItemText (v) + trado::ui::dot() : juce::String())
                               + juce::String (juce::MidiMessage::getMidiNoteName (playedVoice.registerLow, true, true, 3)) + " - "
                               + juce::String (juce::MidiMessage::getMidiNoteName (playedVoice.registerHigh, true, true, 3)));
    foldedGroove.setButtonText ("GROOVE " + juce::String (kRateNames[pat.getRate()]) + trado::ui::dot() + "swing " + juce::String (pat.getSwing()) + " %"
                               + trado::ui::dot() + (pat.laneOn (Velocity) ? "velocity by lane" : "velocity " + juce::String (pat.getVelocity())));
    if (relayout && ! composeView) resized();
    int ccCount = 0;
    for (int lane = Cc1; lane < Cc1 + kCcLanes; ++lane)
        if (pat.laneOn (lane) && pat.ccNumber (lane) != kCcOff) ++ccCount;
    inspectorTabs.setCcCount (ccCount);
    updateVelocityControl();

    const auto steps = cycleSteps (snap);
    const auto bars = cycleBars (snap);
    const auto barsText = steps >= kCycleCap ? juce::String ("practically never")
                                             : (bars == std::floor (bars) ? juce::String ((int) bars) : juce::String (bars, 2))
                                               + (bars == 1.0 ? " bar" : " bars");
    juce::StringArray lengths;
    for (int lane = 0; lane < kLanes; ++lane)
        if (pat.laneOn (lane)) lengths.addIfNotAlreadyThere (juce::String (pat.length (lane)));
    const auto stepsText = "Lanes " + lengths.joinIntoString (trado::ui::dot());
    composeCycleCard.setSummary (barsText, stepsText);

    if (activeComposeTab == casal::ui::ComposeTab::Synth)
        for (int i = 0; i < kCcLanes; ++i)
            if (ccRows[(size_t) i] != nullptr)
                ccRows[(size_t) i]->syncFromBank (activeSynth, globalStep);
}

void CasalEditor::paintComposeStudioSplit (juce::Graphics& g)
{
    const auto card = [&g] (juce::Rectangle<int> box)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (box.toFloat(), 8.0f);
        g.setColour (line);
        g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 8.0f, 1.0f);
    };
    card (generateBox);
    card (compactCompose ? inspectorBox : inspectorBox.getUnion (grooveBox));
    if (compactCompose) card (grooveBox);
    else
    {
        g.setColour (panel);
        g.fillRoundedRectangle (grooveBox.toFloat(), 8.0f);
        g.setColour (line);
        g.fillRect (grooveBox.getX() + 12, grooveBox.getY(), grooveBox.getWidth() - 24, 1);
    }
    const auto caption = [&g] (const juce::String& text, juce::Rectangle<int> box, juce::Colour colour = dim)
    {
        g.setColour (colour);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawFittedText (text, box, juce::Justification::centredLeft, 1, 0.85f);
    };
    caption ("STYLE", styleCaptionBox, rhythm);

    const int index = styleBox.getSelectedId() - 1;
    if (index >= 0 && index < library->styles.size())
    {
        const auto& style = library->styles.items[(size_t) index];
        juce::StringArray tags;
        tags.add (juce::String::fromUTF8 (library->styles.names.category[(size_t) index].c_str()));
        for (const auto& tag : style.tags) tags.add (juce::String::fromUTF8 (tag.c_str()));
        if (style.energy > 0) tags.add ("energy " + juce::String (style.energy) + "/5");
        g.setColour (dim);
        g.setFont (juce::FontOptions (10.5f));
        const auto summary = styleFilterSummary.isNotEmpty() ? styleFilterSummary : tags.joinIntoString (trado::ui::dot());
        if (compactCompose) g.drawFittedText (summary, styleSummaryBox, juce::Justification::topLeft, 2, 1.0f);
        else g.drawText (summary, styleSummaryBox, juce::Justification::centredLeft, true);
        if (! styleDescriptionBox.isEmpty())
        {
            g.setColour (ink);
            g.setFont (juce::FontOptions (11.5f));
            g.drawFittedText (juce::String::fromUTF8 (style.description.c_str()), styleDescriptionBox, juce::Justification::topLeft, 2, 1.0f);
        }
        const auto& recipe = bank.recipe (bank.getActive());
        const int variant = pickStyleFigure (style, recipe.has() ? recipe.seed : genSeed);
        const auto& figure = style.variants[(size_t) variant];
        const auto variantText = "Variant " + juce::String (variant + 1) + "/" + juce::String (style.numFigures())
                                 + (figure.name.empty() ? juce::String() : trado::ui::dot() + juce::String::fromUTF8 (figure.name.c_str()));
        g.setColour (cellOff);
        g.fillRoundedRectangle (variantBox.toFloat(), 5.0f);
        g.setColour (dim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText (variantText, variantBox.reduced (compactCompose ? 0 : 8, 0), juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Pick a style to generate", styleSummaryBox, juce::Justification::centredLeft, true);
    }

    if (activeComposeTab == casal::ui::ComposeTab::Voice)
    {
        caption ("PLAY AS", playAsLabelBox);
        // Both views and the chord lane use exactly the same criterion, including Pitch B.
        const bool follows = casal::ui::chordsAreHeard (pattern().playedSnapshot());
        g.setFont (juce::FontOptions (9.5f));
        g.setColour (follows ? melodyA : dim);
        g.drawFittedText (follows ? "follows the chords" : "ignores the chords", playAsLabelBox.withTrimmedLeft (47), juce::Justification::centredLeft, 1, 0.8f);
        caption ("RANGE", registerLabelBox);
        caption ("OCTAVE", octaveLabelBox);
        caption ("SPREAD", voicingLabelBox);
        caption ("STRUM", strumLabelBox);
        caption ("PASSING CHORD", passingLabelBox);
        caption ("CHORD CHANGES", smoothLabelBox);
        const auto edits = voiceEdits();
        const auto mark = [&] (bool on, juce::Rectangle<int> box)
        {
            if (! on) return;
            caption ("edited", box.removeFromRight (35), accent);
        };
        mark (edits.voicing, voicingLabelBox);
        mark (edits.strum, strumLabelBox);
        mark (edits.passing, passingLabelBox);
    }
    else
    {
        caption ("SYNTH PROFILE", synthProfileLabelBox);
        caption ("SLIDE & BEND", synthInfoLabelBox);
        caption ("CC LANES", ccLanesLabelBox);
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ((bank.getSlideMode() == 0 ? "Pitch bend" : "Portamento") + trado::ui::dot()
                    + juce::String::fromUTF8 ("\xc2\xb1") + juce::String (bank.getBendRange()) + " st",
                    synthInfoValueBox, juce::Justification::centredLeft, true);
    }
    caption (juce::String::fromUTF8 ("GROOVE \xc2\xb7 THIS PART"), rateLabelBox.withTrimmedRight (26));
    g.setColour (dim);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("Rate", rateLabelBox.withTrimmedLeft (rateLabelBox.getWidth() - 24), juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (ink);
    g.drawText ("Swing", swingLabelBox, juce::Justification::centredLeft);
    g.drawText ("Humanize timing", humanTimeLabelBox, juce::Justification::centredLeft);
    g.drawText ("Humanize velocity", humanVelocityLabelBox, juce::Justification::centredLeft);
    g.setColour (velocity.isEnabled() ? ink : dim.withAlpha (0.5f));
    g.drawText ("Velocity", velocityLabelBox, juce::Justification::centredLeft);
}

void CasalEditor::paintLaneRuler (juce::Graphics& g)
{
    const float x0 = (float) laneViewport.getX() + casal::ui::LaneView::headerWidth() + 4.0f;
    const float cellW = (float) (laneHolder.getWidth() - casal::ui::LaneView::headerWidth() - 148 - 12) / kMaxSteps;
    for (int i = 0; i < kMaxSteps; ++i)
    {
        auto box = juce::Rectangle<float> (x0 + cellW * i, (float) laneRulerBox.getY(), cellW, (float) laneRulerBox.getHeight());
        if (i % 4 == 0)
        {
            g.setColour (dim);
            g.setFont (juce::FontOptions (9.0f));
            g.drawText (juce::String (i + 1), box, juce::Justification::centredLeft);
        }
        const auto span = chordSpanAt (pattern(), i);
        if (span.pos == 0)
        {
            const auto label = chordLabel (library->qualities, pattern().getRoot(), pattern().getMode(),
                                          pattern().chordDegree (span.cell), pattern().chordQuality (span.cell),
                                          pattern().getHarmonize(), pattern().getShape(), prefersFlats (pattern().getRoot(), pattern().getMode()));
            g.setColour (melodyA);
            g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            const float offset = i % 4 == 0 ? juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (9.0f)), juce::String (i + 1)) + 4.0f : 2.0f;
            g.drawText (juce::String::fromUTF8 (label.name.c_str()), box.translated (offset, 0).withWidth (std::max (0.0f, std::min (90.0f, cellW * std::min (span.len, 4 - i % 4) - offset))), juce::Justification::centredLeft, true);
        }
    }
    g.setColour (dim);
    g.setFont (juce::FontOptions (9.0f));
    g.drawText ("Steps", laneRulerBox.withTrimmedLeft (laneHolder.getWidth() - 148), juce::Justification::centredLeft);
}

// The green reference is the style's suggestion; changing Swing does not move it.
void CasalEditor::paintOverChildren (juce::Graphics& g)
{
    if (! swing.isVisible()) return;
    const int index = styleBox.getSelectedId() - 1;
    if (index < 0 || index >= library->styles.size()) return;
    const int suggestion = library->styles.items[(size_t) index].suggested.swing;
    if (suggestion < 50 || suggestion > 75) return;
    const auto track = swing.getBounds().withTrimmedRight (62 + 4).reduced (8, 0);
    g.setColour (juce::Colour (0xff80c995));
    g.fillEllipse ((float) track.getX() + (float) (suggestion - 50) / 25.0f * (float) track.getWidth() - 2.5f,
                   (float) swing.getY() - 1.0f, 5.0f, 5.0f);
}

#if CASAL_UI_SNAPSHOT
bool CasalEditor::lanesFitForSnapshot (bool five)
{
    const auto fail = [] (const char* why) { std::printf ("Lanes: %s\n", why); return false; };
    if (composeView || ! studioFitsForSnapshot()) return fail ("panel controls");
    if (! laneViewport.getVerticalScrollBar().isVisible() || laneViewport.getHeight() < 32) return fail ("viewport / scrollbar");
    if (harmony->getBottom() > lanesHeaderBox.getY() || lanesHeaderBox.getBottom() > laneRulerBox.getY()
        || laneRulerBox.getBottom() > laneViewport.getY() || laneViewport.getBottom() > foldPanels.getY()) return fail ("fixed frame");
    if (hasLoopWarning && (loopWarningBox.isEmpty() || ! loopWarnButton.isVisible()
        || loopWarningBox.getBottom() > laneRulerBox.getY())) return fail ("loop warning");
    if (lanesPanelIsFolded() && (foldedVoice.getButtonText().isEmpty() || foldedGroove.getButtonText().isEmpty())) return fail ("folded summaries");
    for (int l = Hold; l < kLanes; ++l)
    {
        const auto& chip = chips[(size_t) l];
        if (! chip.isVisible() || ! lanesHeaderBox.contains (chip.getBounds())) return fail ("optional switches");
        if (l > Hold && chip.getX() < chips[(size_t) l - 1].getRight()) return fail ("overlapping switches");
    }
    for (const auto* c : harmony->getChildren())
        if (c->isVisible() && ! harmony->getLocalBounds().contains (c->getBounds())) return fail ("Harmony bounds");
    int full = 0;
    const auto visible = laneViewport.getViewArea();
    for (const auto& lane : lanes)
        if (lane->isVisible() && visible.contains (lane->getBounds())) ++full;
    return ! five || full >= 5 || fail ("fewer than five whole rows");
}
#endif
