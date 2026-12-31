#pragma once

#include "AudioProcessors.h"
#include "HostParamWatch.h"

#include "Activity.h"
#include "ActivePartParam.h"
#include "DiagLog.h"
#include "HostTrackName.h"
#include "TradoLink.h"
#include "TradoLiveEdit.h"
#include "Audition.h"
#include "DrummerBatch.h"
#include "DrummerService.h"
#include "DrummerState.h"
#include "Generate.h"
#include "HostParameters.h"
#include "MidiInput.h"
#include "SongMode.h"
#include "Pattern.h"
#include "PresetList.h"
#include "Scheduler.h"
#include "StyleFilter.h"
#include "Undo.h"

#include <mutex>

// Set by juce_add_plugin (NEEDS_MIDI_INPUT). Tools that compile this file outside the plugin target (the UI snapshot) do not get it: 0 there.
#ifndef JucePlugin_WantsMidiInput
 #define JucePlugin_WantsMidiInput 0
#endif

// Set by juce_add_plugin (IS_MIDI_EFFECT): 1 in Trado MIDI, the AU for Logic's MIDI FX slot; 0 in the VST3 and outside the plugins.
#ifndef JucePlugin_IsMidiEffect
 #define JucePlugin_IsMidiEffect 0
#endif

/** Sync as a host parameter: automatable, and its value lives in the Pattern's atomic, so the state, the UI and the automation
    share one source of truth. setValue may come from any thread (the audio one, with automation): it is one relaxed store. */
class HostSyncParameter : public juce::AudioProcessorParameterWithID
{
public:
    explicit HostSyncParameter (trado::Pattern& p) : juce::AudioProcessorParameterWithID (juce::ParameterID { "sync", 1 }, "Sync"), pattern (p) {}

    float getValue() const override { return pattern.getHostSync() ? 1.0f : 0.0f; }
    void setValue (float v) override { pattern.setHostSync (v >= 0.5f); }
    float getDefaultValue() const override { return 1.0f; }
    int getNumSteps() const override { return 2; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return true; }
    juce::String getText (float v, int) const override { return v >= 0.5f ? "On" : "Off"; }
    juce::StringArray getAllValueStrings() const override { return { "Off", "On" }; }

    float getValueForText (const juce::String& text) const override
    {
        const auto t = text.trim().toLowerCase();
        return t == "on" || t == "1" || t == "yes" || t == "true" ? 1.0f : 0.0f;
    }

private:
    trado::Pattern& pattern;
};

/** Active part as a host parameter: automatable, 32 discrete parts ("1".."32"), and its value lives in
    Pattern's atomic so the state, the UI, MIDI input and automation share one source of truth. setValue may come from
    any thread (the audio thread, with automation): it is one relaxed store; Scheduler follows it at the switch boundary. */
class ActivePartParameter : public juce::AudioProcessorParameterWithID
{
public:
    explicit ActivePartParameter (trado::Pattern& p)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { activepart::kParamId, activepart::kParamVersion }, activepart::kParamName),
          pattern (p)
    {}

    float getValue() const override { return activepart::slotToNormalised (pattern.getSelectedPattern()); }
    void setValue (float v) override { pattern.setSelectedPattern (activepart::normalisedToSlot (v)); }
    float getDefaultValue() const override { return 0.0f; }
    int getNumSteps() const override { return activepart::kNumParts; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return false; }
    bool isMetaParameter() const override { return true; } // switching active part changes per-part groove parameter values (auval)

    juce::String getText (float v, int) const override
    {
        return juce::String (activepart::normalisedToSlot (v) + 1);
    }

    juce::StringArray getAllValueStrings() const override
    {
        juce::StringArray strings;

        for (int i = 1; i <= activepart::kNumParts; ++i)
            strings.add (juce::String (i));

        return strings;
    }

    float getValueForText (const juce::String& text) const override
    {
        return activepart::textToNormalised (text.toRawUTF8());
    }

private:
    trado::Pattern& pattern;
};

class TradoProcessor : public juce::AudioProcessor,
                       private juce::Timer
{
public:
    TradoProcessor();
    ~TradoProcessor() override;

    // --- AudioProcessor -----------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Trado"; }
    void updateTrackProperties (const TrackProperties& properties) override;
    // Tied to the NEEDS_MIDI_INPUT flag of juce_add_plugin (JucePlugin_WantsMidiInput): while the flag is FALSE the host sends us no MIDI and the
    // input features  are inert; nothing else changes when the flag is granted.
    bool acceptsMidi() const override           { return JucePlugin_WantsMidiInput != 0; }
    bool producesMidi() const override          { return true; }
    bool isMidiEffect() const override          { return kMidiEffect; }

    /** True in Trado MIDI (the AU MIDI FX, D67): no audio buses, and what comes in passes on to the instrument (see processBlock). */
    static constexpr bool kMidiEffect = JucePlugin_IsMidiEffect != 0;
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** Sync from the editor's button: a host gesture, so the host records it as automation and sees the change. */
    void setHostSyncFromEditor (bool on);

    /** Active part from the editor (selector, arrows, picker, keyboard): a host gesture so the host records it as automation. */
    void setSelectedPatternFromEditor (int slot);

    /** Groove, density, mute and solo edits from the UI: host gestures so the host records automation. */
    void setSwingFromEditor (int value);
    void setHumanizeVelocityFromEditor (int value);
    void setHumanizeTimingFromEditor (int value);
    void setAccentVelocityFromEditor (int value);
    void setGenerateDensityFromEditor (int value);
    void setMuteFromEditor (int voice, bool on);
    void setSoloFromEditor (int voice, bool on);

    /** Pad XY host gestures from DrummerPanel: bidirectional automation recording without double-writing. */
    void beginPadHostGesture();
    void movePadHostGesture (double x, double y);
    void endPadHostGesture();
    /** Syncs Pad XY atomics to the selected part's recipe without triggering an automation rewrite. */
    void syncPadToRecipe();
    /** Message-thread Drummer automation step (<= 30 Hz); called by timerCallback() and directly by deterministic unit tests. */
    bool processPadAutomation (double nowSec);

    /** Processor-owned Drummer engine service (message thread only, E12.3). */
    trado::drummer::DrummerService& getDrummerService() noexcept { return drummerService; }
    unsigned getDrummerWriteCount() const noexcept { return drummerWriteCount.load (std::memory_order_relaxed); }

    /** Link: enabled only in plugin instances (createPluginFilter), never in tools/snapshots. */
    void startLink (const juce::File& mailbox, const char* segment = nullptr); // segment: tests only (see LinkPublisher::start)

    /** Zero-telemetry local diagnostic log. The message thread performs all writes.
        Enabled only in plugin instances (createPluginFilter) or explicitly in unit tests. */
    void enableDiagLog (const juce::File& logFile, bool lastNoteMapRestoreFailed = false);
    void logDiag (diaglog::Level level, const juce::String& category, const juce::String& message) const noexcept;
    /** Tests only: one Link step of the timer, and what it publishes in the bus. */
    void markHostParametersTold() { partParameters.markAllTold(); }
    void runLinkTimerStep() { flushDiagnostics(); publishLinkIfChanged(); tellHostPartParameters(); }
    const std::string& getLinkId() const noexcept { return linkPublisher.selfId(); }

    /** Pazo's live Pull/Push (E78.5, D144; message thread). The counter that goes up with every change of the state (published in the bus),
        the informative notice of the song bar (until the user's next click) and a counter the editor watches to refresh after a patch. */
    std::uint32_t getEditRev() const noexcept { return editRev; }
    liveedit::Notice getLiveNotice() const { return liveNotice; }
    void dismissLiveNotice();
    unsigned getLivePatchWrites() const noexcept { return livePatchWrites; }
    std::string getLiveNoteMapPreference() const { return liveNoteMapPreference; }
    void clearLiveNoteMapPreference() { liveNoteMapPreference.clear(); }
    std::string currentNoteMapName() const;
    std::string linkTrackName() const; // the host's track name for Pazo, "Drums" without one
    void setLiveKitDirectoryForTests (const juce::File& dir) { liveKitDirOverride = dir; }
    bool isLivePatchWaiting() const noexcept { return liveStage.isArmed(); }
    /** Resyncs the publisher's observed part without writing to the mailbox (used after state load or structural song/part edits). */
    void syncLinkObservedPart();

    /** The step grid. The editor writes to it; processBlock only reads. */
    trado::Pattern& getPattern() noexcept { return pattern; }

    /** The Drummer's settings, saved with the project as <DRUMMER/>. MESSAGE THREAD ONLY: the editor and
        get/setStateInformation use it; processBlock never reads it (the Drummer reaches the audio only through the cells it writes). */
    trado::drummer::DrummerState& getDrummerState() noexcept { return drummerState; }
    const trado::drummer::DrummerState& getDrummerState() const noexcept { return drummerState; }

    /** Column the track is reading (the one that sounds) at the start of the last block, or -1 when stopped / in pre-roll.
        Each track has its own rate, direction and rotation, so each has its own playhead (SPEC-v2 §6, decision 30). */
    int getTrackStep (int voice) const noexcept
    {
        return voice >= 0 && voice < trado::kMaxRows ? trackStep[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed) : -1;
    }

    /** Column a CC lane is reading at the start of the last block, or -1 when stopped / in pre-roll. */
    int getCcStep (int lane) const noexcept
    {
        return trado::cc::isValidLane (lane) ? ccStep[static_cast<std::size_t> (lane)].load (std::memory_order_relaxed) : -1;
    }

    /** The part (0..kNumPatterns-1) the last block played, or -1 when the transport was not running. The UI shows a part change as pending while
        this differs from the selected part. */
    int getPlayingPattern() const noexcept { return playingPattern.load (std::memory_order_relaxed); }

    /** Where the part that plays came in, in quarter notes (Scheduler::getSwitchPpq). Only for the thread that calls processBlock:
        pazo-midi places its part markers with it (E79.2). */
    double getSwitchPpq() const noexcept { return scheduler.getSwitchPpq(); }

    /** Window size and panel fold state of the editor, kept while the plugin instance lives so closing and reopening the
        window restores them. Not saved in the project. Width / height 0 = never set. */
    struct EditorMemory
    {
        std::atomic<int> width { 0 }, height { 0 }; // the editor size in its own (unzoomed) points
        bool keepWindowSize = false;                 // only a plugin instance writes the user's WindowSize.xml and View.xml, not the tools or the tests
        std::atomic<int> zoomPercent { 100 };        // the interface zoom (100, 125 or 150): the editor is drawn at this scale, the layout is unchanged; a new instance starts with the last one chosen (Zoom.xml)
        std::atomic<bool> panelOpen { true }; // the bottom panel (Sequencer or Drummer) unfolded
        std::atomic<bool> drummerView { false }; // Sequencer | Drummer: not saved in the project; a new instance starts with the last one chosen (View.xml)
        std::atomic<bool> sequencerAdvanced { false }; // the face of the Sequencer panel, Generate (Basic | Advanced, E10.6); the Drummer's is DrummerState::advanced
        trado::presetlist::View presetsView; // the Presets window's search, tags and order (bug 21): kept while the host runs and in PresetsView.xml for the next instance
        std::atomic<bool> starter { false };         // the instance still holds the starter style: a restored project clears it
        std::uint64_t starterFingerprint = 0;        // its content as first seen by an editor: while unchanged, replacing it asks nothing
        std::atomic<bool> tracksPage { false }; // the grid shows the Tracks page (the settings of every track) instead of the step cells
        std::atomic<bool> ccPage { false };     // the grid area shows the CC lanes page  instead of the drum step grid

        /** Sub-rows of each track as the grid encodes them (unfolded flag, count and parameter / lane per sub-row). 0 = none. */
        std::array<std::atomic<std::uint32_t>, trado::kMaxRows> subRows {};

        /** Undo history of the pattern edits, one per part: Cmd+Z undoes the last edit made in the
            part you are looking at. Message thread only: it allocates, and processBlock never touches it. It outlives the editor window,
            and is emptied when the host loads a state (see `stateLoads` and `undoClearedAt`), even if that happens while the window is closed. */
        std::array<trado::undo::UndoStack, static_cast<std::size_t> (trado::kNumPatterns)> undoStacks;

        /** Settings of the Generate panel. Message thread only; they are not saved in the project.
            `stepsFollowLength` keeps the euclid "steps" at the pattern length until the user chooses their own. */
        struct GenerateSettings
        {
            trado::gen::Touch touch { true, false, false, false, false }; // what to touch: by default only the steps that are on
            int hits = 4, steps = 16, rotation = 0;
            bool stepsFollowLength = true;
            int variation = 25; // % (density lives in Pattern::getGenerateDensity(), D129)
            int feel = 30;      // %: the velocity variation the euclidean generator gives the steps it writes (bug 13)
        };

        GenerateSettings generate;

        /** The style window's filter (source, search, ticked tags; D63), which the Drummer panel's < > walk too. Message thread only;
            it survives closing the window or the editor and is not saved in the project. */
        trado::style::StyleFilter styleFilter;

        /** The recipe the last Drummer gesture used: dragging the pad on a manual part starts its recipe from a copy of it
            (drummer::live::startRecipe). No style = none yet. Message thread only; not saved in the project, emptied when the host loads a state. */
        trado::drummer::Recipe lastRecipe;

        /** Counts setStateInformation calls (any thread); the editor clears the history when it sees the number differ from `undoClearedAt`. */
        std::atomic<unsigned> stateLoads { 0 };

        /** `stateLoads` as it was the last time the history was cleared (trado::undo::historyStale). Lives here, not in the editor, so a
            state load that happens while the window is closed is still caught the next time an editor opens and checks it. */
        std::atomic<unsigned> undoClearedAt { 0 };
    };

    EditorMemory editorMemory;

    /** Test note: sounds the track's current note for a fixed time, even with the transport stopped.
        Safe from the message thread: it only bumps an atomic counter that processBlock compares. */
    void requestTestNote (int voice) noexcept
    {
        if (voice >= 0 && voice < trado::kMaxRows)
            testRequests[static_cast<std::size_t> (voice)].fetch_add (1, std::memory_order_relaxed);
    }

    /** Panic: noteOff for every sounding / pending note plus All Sound Off and All Notes Off on the MIDI channel. */
    void requestPanic() noexcept { panicRequests.fetch_add (1, std::memory_order_relaxed); }

    /** Diagnostics: total processBlock calls, and MIDI events actually added to the output buffer.
        Free-running counters written by the audio thread (relaxed), read by the UI timer; wrap-around is harmless. */
    unsigned getBlockCount() const noexcept     { return blockCount.load (std::memory_order_relaxed); }
    unsigned getMidiEventCount() const noexcept { return midiEventCount.load (std::memory_order_relaxed); }

    /** MIDI input diagnostics: events the host delivered to us (any kind, whether or not the input is enabled). Stays 0 while the plugin
        is built without NEEDS_MIDI_INPUT or the host does not feed a FX. Free-running, relaxed. */
    unsigned getInputEventCount() const noexcept { return inputEventCount.load (std::memory_order_relaxed); }

    /** True when the build declares MIDI input (JucePlugin_WantsMidiInput): the UI marks the input settings as pending while it is false. */
    static constexpr bool inputFlagGranted() noexcept { return JucePlugin_WantsMidiInput != 0; }

    /** Last tempo the host reported (120 until it reports one): the MIDI export  writes it as the file's tempo. */
    double getLastBpm() const noexcept { return lastBpm.load (std::memory_order_relaxed); }
    /** Last time-signature bar length in quarter notes the host reported (4.0 until it reports one). */
    double getLastBeatsPerBar() const noexcept { return lastBeatsPerBar.load (std::memory_order_relaxed); }
    /** False until the host has given a tempo (20-400 BPM): until then getLastBpm() is only the 120 BPM fallback. */
    bool isBpmKnown() const noexcept { return bpmKnown.load (std::memory_order_relaxed); }

    /** Per-track noteOn counters: free-running, written by the audio thread (relaxed), read by the UI timer. */
    const trado::VoiceHits& getVoiceHits() const noexcept { return voiceHits; }

private:
    static BusesProperties buses(); // stereo pass-through, or none in the MIDI FX
    void flushPadAutomation();      // message thread: applies a pending Pad X / Y change now, before a state save

    trado::VoiceHits voiceHits;
    trado::Pattern pattern;
    trado::drummer::DrummerState drummerState; // message thread only (holds a std::string); never touched by processBlock
    trado::drummer::DrummerService drummerService; // message thread only (style library + <= 30 Hz pad automation, E12.3)
    HostSyncParameter* syncParameter = nullptr;             // owned by the AudioProcessor (addParameter)
    ActivePartParameter* activePartParameter = nullptr;     // owned by the AudioProcessor (addParameter, E44.1)
    trado::PatternIntParameter* swingParameter = nullptr;
    trado::PatternIntParameter* humanizeVelParameter = nullptr;
    trado::PatternIntParameter* humanizeTimeParameter = nullptr;
    trado::PatternIntParameter* accentParameter = nullptr;
    trado::PatternIntParameter* generateDensityParameter = nullptr;
    trado::PadAxisParameter* padXParameter = nullptr;
    trado::PadAxisParameter* padYParameter = nullptr;
    std::array<trado::TrackBoolParameter*, static_cast<std::size_t> (trado::kDefaultRows)> muteParameters {};
    std::array<trado::TrackBoolParameter*, static_cast<std::size_t> (trado::kDefaultRows)> soloParameters {};
    unsigned seenPadGeneration = 0; // message thread: last Pattern::padGeneration processed or sent by the editor
    int lastPadSyncSlot = -1;       // message thread: last target part synced into Pad XY atomics
    bool padHostGestureOpen = false;
    // Swing, Humanize, Accent, Density and every mute and solo. Not Sync, Part or the pad: a host echoing the pad back would regenerate.
    valongo::HostParamWatch<5 + 2 * trado::kDefaultRows> partParameters;
    void tellHostPartParameters() { partParameters.tell (! hostPlaying()); }
    bool padEditorSending = false;  // message thread: the editor is notifying the host of its own pad change
    std::atomic<unsigned> drummerWriteCount { 0 }; // bumped whenever DrummerService writes cells (editor repaints grid)
    trado::Scheduler scheduler;
    trado::songmode::SongMode songMode; // the bar count of the part that plays (audio thread)
    std::array<std::atomic<int>, static_cast<std::size_t> (trado::kMaxRows)> trackStep {};
    std::array<std::atomic<int>, static_cast<std::size_t> (trado::cc::kNumLanes)> ccStep {};
    trado::VoiceChannels voiceChannels; // so a noteOff follows its noteOn
    trado::Audition audition;
    trado::Audition::Output auditionOut; // reused every block: processBlock never allocates it
    std::array<std::atomic<unsigned>, static_cast<std::size_t> (trado::kMaxRows)> testRequests {};
    std::atomic<unsigned> panicRequests { 0 };
    std::atomic<int> playingPattern { -1 };
    std::atomic<unsigned> blockCount { 0 };
    std::atomic<unsigned> midiEventCount { 0 };
    std::atomic<double> lastBpm { 120.0 };
    std::atomic<bool> bpmKnown { false };
    std::atomic<unsigned> inputEventCount { 0 };
    double currentSampleRate = 44100.0; // audio thread only (set in prepareToPlay)
    trado::midiin::Router midiInRouter;
    trado::midiin::PadList padHits; // reused every block

    // MIDI FX only: the incoming events Trado does not use, kept while the buffer is rebuilt (midiin::readInput). Reserved in
    // prepareToPlay; past kThruBytes the rest of a block's unused input is dropped instead of growing the buffer on the audio thread.
    static constexpr int kThruBytes = 32768;
    juce::MidiBuffer thruEvents;
    static_assert (std::atomic<double>::is_always_lock_free, "std::atomic<double> must be lock-free");
    static_assert (std::atomic<unsigned>::is_always_lock_free, "std::atomic<unsigned> must be lock-free");
    trado::EventList events; // reused every block: processBlock never allocates it

    // Link: audio thread publishes host position atomically; the message thread exchanges part changes.
    std::atomic<double> lastHostPpq { 0.0 };
    std::atomic<double> lastBeatsPerBar { 4.0 };
    std::atomic<double> linkPartAt { -1.0 };
    std::atomic<int> linkPartTarget { -1 };
    std::atomic<bool> lastPlaying { false };
    trado::link::LinkPublisher linkPublisher; // message thread only
    mutable std::mutex hostTrackMutex; // the host may name the track from any thread (never the audio one)
    std::string hostTrackName;
    unsigned linkBlocks = 0;                  // message thread: last blockCount seen moving
    juce::uint32 linkBlocksAt = 0;            // message thread: timestamp of last blockCount advance
    void timerCallback() override;
    void noteBlocks();
    bool hostPlaying() const;
    void publishLinkIfChanged();
    void publishPresence();
    std::uint64_t stateFingerprint();
    static std::uint64_t fingerprintOf (const trado::Pattern& p, const trado::drummer::DrummerState& ds);
    void refreshEditRev();

    // editRev: goes up when the fingerprint of the state changes. Message thread.
    std::uint32_t editRev = 0;
    std::uint64_t editRevSeen = 0;
    bool editRevKnown = false;
    int editRevTick = 0;

    // Pazo's live Pull/Push. Message thread, except liveStage (shared with the audio thread, lock-free) and the two audio members.
    void followLive();
    void followLiveStage();
    void landWaiting();
    void cancelLiveStage();
    void writeLiveSnapshot();
    void takeLivePatch();
    juce::String applyLivePatch (const trado::drummer::batch::BatchResult& plan, juce::int64 gen,
                                 const trado::rows::Layout* kitLayout = nullptr, int kitChannel = 0,
                                 const std::string& kitName = {}, std::optional<bool> songMode = std::nullopt, const std::string& songName = {},
                                 const trado::songfile::SongMeta& songMeta = {});
    void setLiveNotice (const juce::String& parts, int state);
    const trado::Pattern* waitingView (const trado::drummer::DrummerState*& state); // the state with the waiting part landed, or nullptr
    juce::File effectiveKitDirectory() const;

    juce::File liveDir;                                // <mailbox folder>/live
    linkbus::GenerationWatch pullWatch, pushWatch;
    trado::live::Stage liveStage;                      // the playing part of a patch, until its boundary
    struct Waiting
    {
        int slot = -1;
        std::string name;
        trado::drummer::Recipe recipe;
        double fills = 0.0;
        std::uint32_t locks = 0;
        juce::int64 gen = 0;
        juce::String label;
        trado::undo::SectionGesture gesture;           // opened when it is armed, recorded when it lands: one undo step of that part
    } liveWaiting;
    liveedit::Notice liveNotice;
    unsigned livePatchWrites = 0;
    std::string liveNoteMapPreference;                 // last note map applied via Link (tie-breaker for matchingName)
    juce::File liveKitDirOverride;                     // optional test override for user note maps
    juce::var lastPatchCancelled;                      // said once, in the next snapshot
    std::unique_ptr<trado::Pattern> overlayPattern;    // waitingView's copy (allocated once, message thread)
    trado::drummer::DrummerState overlayState;
    trado::EventList eventsTail;                       // audio thread: the block after the boundary sample
    double liveExpectedPpq = 0.0;                      // audio thread: where the last block ended (a jump lands the waiting part at once)
    bool liveExpectedKnown = false;

    // The factory configures this before starting the timer. Only the message thread writes to the log.
    diaglog::Logger diagLog;
    bool diagStartupLogged = false;
    bool diagLastNoteMapRestoreFailed = false;
    std::atomic<unsigned> diagStateRejections { 0 };
    void flushDiagnostics();
    void writeDiagStartup();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TradoProcessor)
};
