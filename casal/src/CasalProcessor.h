#pragma once

#include "ActivePartParam.h"
#include "CasalAudition.h"
#include "CasalMidiBind.h"
#include "CasalBrowserViews.h"
#include "CasalAdvance.h"
#include "CasalCaptureQueue.h"
#include "CasalEngine.h"
#include "CasalFollow.h"
#include "CasalFreeClock.h"
#include "CasalGeneratorService.h"
#include "CasalHarmonyLink.h"
#include "CasalHostParameters.h"
#include "CasalLibrary.h"
#include "CasalLink.h"
#include "CasalLiveEdit.h"
#include "CasalPeers.h"
#include "CasalPartHandoff.h"
#include "CasalSongMode.h"
#include "CasalPattern.h"
#include "CasalUserData.h"

#include "AudioProcessors.h"
#include "HostParamWatch.h"

#ifndef JucePlugin_IsMidiEffect
 #define JucePlugin_IsMidiEffect 0
#endif

// Casal, a melodic polyrhythmic MIDI sequencer. One class for both formats:
// Casal (VST3, stereo audio passed through untouched) and Casal MIDI (AU MIDI FX for Logic, no audio).
// The audio and the incoming MIDI pass through untouched; the engine only adds notes to the MIDI output.
#include <mutex>
#include <optional>

namespace casal { struct LoadedSong; }

/** Active part as a host parameter: automatable, 32 discrete parts ("1".."32"), sharing one source of truth
    with PatternBank::active and PartHandoff (no value copy). Stopped, setValue switches immediately; playing, it queues
    Next bar via PartHandoff (immediate on a bar line), independent of Settings' Recall mode and never publishing to Link. */
class CasalActivePartParameter : public juce::AudioProcessorParameterWithID
{
public:
    CasalActivePartParameter (casal::PatternBank& b, casal::PartHandoff& h, const std::atomic<bool>& playingFlag)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { activepart::kParamId, activepart::kParamVersion }, activepart::kParamName),
          bank (b), handoff (h), playing (playingFlag)
    {}

    float getValue() const override
    {
        return activepart::slotToNormalised (handoff.requestedPart (bank.getActive()));
    }

    void setValue (float v) override
    {
        if (editorNotifying())
            return;

        const int part = activepart::normalisedToSlot (v);

        if (! playing.load (std::memory_order_relaxed))
        {
            handoff.cancel();
            bank.setActive (part);
            return;
        }

        if (part != handoff.requestedPart (bank.getActive()))
            handoff.askNextBar (part);
    }

    float getDefaultValue() const override { return 0.0f; }
    int getNumSteps() const override { return activepart::kNumParts; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return false; }
    bool isMetaParameter() const override { return true; } // switching active part changes per-part swing/rate/strum/lane parameters (auval)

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

    /** Wraps setValueNotifyingHost for an editor gesture on the calling (message) thread without re-entering setValue. */
    void notifyFromEditor (int part)
    {
        struct Scope
        {
            bool& flag;
            bool prev;
            explicit Scope (bool& f) : flag (f), prev (f) { flag = true; }
            ~Scope() { flag = prev; }
        };

        const Scope guard (editorNotifying());
        beginChangeGesture();
        setValueNotifyingHost (activepart::slotToNormalised (part));
        endChangeGesture();
    }

private:
    static bool& editorNotifying() noexcept
    {
        static thread_local bool flag = false;
        return flag;
    }

    casal::PatternBank& bank;
    casal::PartHandoff& handoff;
    const std::atomic<bool>& playing;
};

class CasalProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    CasalProcessor();
    ~CasalProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    void updateTrackProperties (const TrackProperties& properties) override;
    bool acceptsMidi() const override           { return JucePlugin_WantsMidiInput != 0; }
    bool producesMidi() const override          { return true; }
    bool isMidiEffect() const override          { return JucePlugin_IsMidiEffect != 0; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override                         { return 1; }
    int getCurrentProgram() override                      { return 0; }
    void setCurrentProgram (int) override                 {}
    const juce::String getProgramName (int) override      { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    casal::PatternBank& getBank() { return bank; }
    // The unsaved work on the song this instance is linked to (C84; message thread only, kept while the editor is closed, not saved in the project):
    // the working copy of the song file (the other tracks' edits, kept when the track is switched) and the bank as it was last loaded or saved.
    juce::String songWorking;
    juce::var songBase; // a song with no file (a factory one, the clipboard): the base of its first save and what the track selector reads
    // The browser windows as they were left: kept here while the editor is closed, and in a file for the next instance.
    casal::browserviews::Views browserViews;
    bool keepBrowserViews = false; // only a plugin instance reads and writes the user's file, not the tools or the tests
    void applyLastSynthChoice();   // a new plugin instance starts with the last synth profile picked (a project's state loads afterwards)
    std::optional<casal::BankSnapshot> songClean;
    // What Save song needs to write this track later (message thread; kept while the editor is closed): the chordKey and keyKey of each
    // part when this instance last loaded or saved (see writeSongFile), the file's modification time then, whether the file changed on
    // disk since, and the name the track has in the file if the user renamed it since.
    std::array<std::string, casal::kPatterns> syncedChords, syncedKeys;
    juce::Time syncedTime;
    bool diskChanged = false;
    std::string renameFrom;
    // Puts one track of a song in this instance (message thread; the editor need not be open): its patterns with the song's common chord
    // lanes and part names, the song's library and the link to the file. The instance keeps its own MIDI settings and Sync. `keepWorking`:
    // a track switch, which keeps the working copy and what was noticed about the file on disk. The editor refreshes its view after it.
    void applySong (const casal::LoadedSong& song, int track, const juce::File& file, bool keepWorking = false, const std::string& factoryId = {});
    // Unsaved work (C84; message thread, with or without the editor): a song is loaded and this track or its working copy has changes not
    // saved to the file; and whether replacing the song would lose something.
    bool hasUnsaved() const;
    bool needsWarning() const;

    // Starter style on fresh open (C146): applies pop-piano-blocks to part 1; while untouched, replacing it asks no confirmation.
    bool applyStarterStyle();
    void clearStarter() noexcept;
    bool isUntouchedStarter() const;
    // Link (C95, docs/CASAL.md §5; message thread). `startLink` turns the mailbox on (only a plugin instance does: not the tools or the
    // tests) and takes what is in it as seen. The editor calls the other two on the user's actions only, never on a message received:
    // the user loaded a song with a file or from the factory (publishes it with its active part), and the user picked a part in the
    // selector (with Link on and in Play every instance, this one too, changes at the same bar line; otherwise at once).
    // `segment` (tests only): another bus than the user's. Pazo's live folder is `live/` next to the mailbox.
    void startLink (const juce::File& mailbox, const char* segment = nullptr) { startLinkWith (mailbox, segment, true); }
    // The same without the timer, for the tests: they call runLinkTimerStep themselves.
    void startLinkForTests (const juce::File& mailbox, const char* segment) { startLinkWith (mailbox, segment, false); }
    void linkSongLoaded();
    void selectPart (int part);
    casal::peers::Summary getPeerSummary() const { return peerSummary; }
    void refreshPeerHeartbeat();
    std::vector<casal::peers::Peer> readPeersFromBus(); // the live-or-not slots of the bus as Peers (heartbeat = updatedMs), from memory
    // The track a song the user loads takes: the chosen one unless another live instance plays it, else a free one.
    int trackToTake (const casal::LoadedSong& song, const juce::File& file, const std::string& factoryId);
    // Called after structural part edits (add/duplicate/delete/move, C110): cancels pending handoff, resets the live-harmony
    // reference so shifted slots are not broadcast via Link, and syncs the host Active Part parameter.
    void onStructuralPartChange();
    // Live harmony: what came from other instances since the editor last asked (it rewrites its undo history with it), and a
    // count that moves each time something comes.
    casal::link::FieldMask takeReceivedHarmony() { return std::exchange (receivedHarmony, {}); }
    // A part chosen that waits for its boundary: from the selector or a Link message, or by MIDI. -1 none; the editor blinks it.
    int getWaitingPart();
    // Song mode: with Link on and a message from Trado since Link was turned on or the state loaded, the instance follows
    // Trado and does not advance by itself even in Song mode.
    bool isFollowingTrado() const { return bank.getLinkOn() && bank.getFollowTrado() && linkFollowsTrado.load (std::memory_order_relaxed); }
    // Message thread (the Link timer calls it): publishes the part count Song mode reads and sends its requests by Link.
    void followSongMode();
    // Where the part that plays came in, in the engine's quarter notes. Only for the thread that calls processBlock: pazo-midi
    // places its part markers with it.
    double getSwitchPpq() const noexcept { return recall.lastSwitchPpq; }
    // Studio Pro stops calling processBlock when its transport stops: what still waited takes effect here (the Link timer calls it).
    void settleWaitingPart();
    juce::AudioParameterBool& getSyncParameter() { return *syncParameter; }
    void setSyncFromEditor (bool on);
    // Bidirectional host gestures from CasalEditor (C112, mirrors Trado D129): writes the atomic and notifies the host.
    void setMutedFromEditor (bool on);
    void setSwingFromEditor (int value);
    void setHumanizeVelocityFromEditor (int value);
    void setHumanizeTimingFromEditor (int value);
    void setRateFromEditor (int rate);
    void setStrumFromEditor (int strum);
    void setHostTransposeFromEditor (int semitones);
    void setLaneOnFromEditor (int lane, bool on);
    void beginPadHostGesture();
    void movePadHostGesture (int x0_100, int y0_100);
    void endPadHostGesture();
    void syncPadToRecipe();
    // Message-thread Pad XY automation step (<= 30 Hz); called by timerCallback() and directly by deterministic unit tests.
    bool processPadAutomation (double nowSec);
    unsigned getGeneratorWriteCount() const noexcept { return generatorWriteCount.load (std::memory_order_relaxed); }
    // Global step being played (for the editor's lights), or -1 when stopped.
    long long getDisplayStep() const { return displayStep.load (std::memory_order_relaxed); }
    // The input notes held right now that Chord follow or Capture read, as two 64-bit sets (note n is bit n % 64 of word n / 64).
    // The transposition played by MIDI that is sounding (0 while the input does not transpose): the .mid export adds it.
    int getMidiTranspose() const
    {
        return bank.getTransposeOn() && ! bank.getBindOn() ? midiTranspose.load (std::memory_order_relaxed) : 0;
    }
    uint64_t getHeldInput (int word) const { return heldInput[(size_t) word].load (std::memory_order_relaxed); }

    // Progression capture: while on, the audio thread queues the input notes for the editor to name.
    void setCapturing (bool on)
    {
        if (on)
            captureQueue.clear();
        capturing.store (on, std::memory_order_relaxed);
    }
    bool popCapturedNote (int& note, bool& on) { return captureQueue.pop (note, on); }
    // Stop-only MIDI audition (C116, message thread -> audio thread lock-free queue).
    void auditionChord (int degree, int quality, int previousCell = -1);
    void auditionNote (int midiNote);
    void stopAudition();
    // MIDI Bind white-key pad table (C119, message thread -> wait-free audio atomics).
    void setMidiBindPads (const casal::BindPad* pads, int count);
    void syncMidiBindDefaults();
    // The library in use (factory tables + the custom data of the last preset loaded, C26). Message thread. Setting it hands the audio
    // thread the new numbers through an atomic pointer; the old libraries stay alive (a bounded list) so a block that is still reading
    // one never sees it freed.
    std::shared_ptr<const casal::Library> getLibrary() const { return library; }
    // Bumped by every state the host loads (message thread): the editor forgets its undo history when it changes.
    unsigned getStateLoads() const { return stateLoads.load (std::memory_order_relaxed); }
    void setLibrary (std::shared_ptr<const casal::Library> lib);
    // The files of the user's data folder that were not loaded when this instance was created, with the reason.
    const std::vector<casal::userdata::Discard>& getUserDataDiscards() const { return userDiscards; }
    // The host's tempo as last seen by the audio thread (0 = not known yet), for the editor's MIDI export.
    double getHostBpm() const { return hostBpm.load (std::memory_order_relaxed); }
    // The host's bar in quarter notes as last seen by processBlock (4 until it gives a time signature), rounded to whole beats 1..16 for the
    // editor's MIDI export, which writes the time signature as N/4.
    int getHostBeatsPerBar() const
    {
        const double b = lastBeatsPerBar.load (std::memory_order_relaxed);
        return std::isfinite (b) ? std::clamp ((int) std::lround (b), 1, 16) : 4;
    }
    // The host's loop state and length as last seen by processBlock (E53.2, lock-free).
    casal::HostLoopInfo getHostLoop() const noexcept { return hostLoop.read(); }
    // How many blocks the host has called (the editor sees whether it is calling now, for the tempo next to Sync).
    unsigned getBlockCount() const { return blockCount.load (std::memory_order_relaxed); }
    // The window height the user chose (0 = fit the lanes); the editor keeps it between openings. Not part of the state.
    std::atomic<int> editorHeight { 0 };
    // The window width the user chose (0 = the default for the screen, E65.1); kept like the height, outside the state.
    std::atomic<int> editorWidth { 0 };
    std::atomic<bool> editorKeyWholeSong { true }; // what a change of key reaches: the whole song or this part (C153); not saved
    std::atomic<int> editorViewMode { -1 }; // -1 = load View.xml preference, 0 = Compose, 1 = Lanes
    // One Link timer step (message thread). The timer calls it; the idle-cost bench test calls it directly.
    void runLinkTimerStep() { timerCallback(); }

    // Pazo's live Pull/Push (E78.3, C136; message thread). The id in the bus and in live/ (empty before startLink), the counter that goes up
    // on every change of the state (an edit, a patch or an undo; looked at every few ticks and before every pull and push), the song as a
    // snapshot writes it (the bank with a part that waits already in it), and the notice of the title bar, which the editor hides on the
    // user's next gesture. `getLivePatchWrites` moves each time a patch writes the bank (and when its waiting part lands).
    const std::string& getLiveId() const { return linkSelf; }
    uint32_t getEditRev() const { return editRev; }
    void refreshEditRev();
    juce::String liveSongText() const;
    casal::live::Notice getLiveNotice() const { return liveNotice; }
    void dismissLiveNotice();
    unsigned getLivePatchWrites() const { return livePatchWrites; }
    // The song as this session has it before this track is written into it: the working copy, the linked file, the factory song it came
    // from or what was imported (the editor's songText uses it too).
    juce::String songBaseText() const;
    juce::var factorySongRoot() const; // the factory song the link names, else songBase
    juce::var keptSongRoot() const;    // what the project kept of a song with no file (name and header), else void
    juce::var songRootToWrite() const; // songBaseText() parsed, else keptSongRoot()

private:
    static BusesProperties buses();
    void flushPadAutomation();                   // message thread: applies a pending Pad X / Y change now, before a state save
    void loadState (const void* data, int sizeInBytes);
    void startLinkWith (const juce::File& mailbox, const char* segment, bool withTimer);
    void timerCallback() override;               // Link: looks at the mailbox
    void markLinkSeen();                         // what the mailbox holds now is not applied
    bool canPublishLink() const;
    void publishLink (int part, std::optional<double> atPpq, bool includeSong = false);
    bool linkLoadSong (const casal::link::Message& m);
    void followMailbox();                        // a song or a part of another instance
    void followHarmony();                        // names, keys and chords of another instance with the same song
    void sendHarmony();                          // this instance's, once an edit stays still
    void pollPeers();                            // Link peer presence heartbeat & live track scan (C117, message thread)
    void joinLiveSong();                         // a blank new instance loads the song the live peers play (once)
    void resetHarmonyReference();                // what the bank has now is not an edit to send
    void linkGoToPart (int part, std::optional<double> atPpq);
    void switchNow (int part);
    void noteBlocks();                           // when processBlock was last seen running
    void syncPendingHostTrack();                 // adopts DAW track name while instance has no explicit song track
    int currentTrackPosition() const;            // the position of this instance's track in its song (-1 unknown)
    void flushTransportDiag();                   // optional flag-gated transport log for Logic (C106, message thread)
    // Pazo's live Pull/Push, message thread.
    void followLive();                           // the waiting part, editRev, pull and push, and the live state in the bus
    void followLiveStage();                      // a waiting part that landed or was dropped; stopped, it lands now
    void writeLiveSnapshot();
    void takeLivePatch();
    juce::String applyLivePatch (const casal::LoadedSong& song, int track, juce::int64 gen,
                                 std::optional<bool> songMode = std::nullopt,
                                 const std::optional<std::string>& synthProfile = std::nullopt,
                                 const void* synthTable = nullptr); // "applied" or "queued"
    void cancelLiveStage();                      // forgets the waiting part quietly (a newer patch, a song or a state)
    void landWaiting();                          // what goes with the waiting part once it played
    void liveStateOf (linkbus::Presence& p) const;
    void publishLiveState();
    void fillTracked (casal::live::Tracked& t) const;
    void setNotice (const juce::String& parts, int state);
    casal::BankSnapshot effectiveBank() const;   // the bank with the waiting part as it will be

    casal::PatternBank bank;
    casal::Engine engine;
    casal::AuditionQueue auditionQueue;          // message thread -> audio thread stop-only audition
    casal::Audition audition;                    // audio thread only
    uint32_t auditionStrumCounter = 0;           // message thread only: alternates strum direction on consecutive clicks
    casal::MidiBindTable midiBindTable;          // wait-free white-key chord pad table
    casal::MidiBindState midiBind;               // audio thread only
    bool lastBindOn = false;                     // audio thread only: flushes bind notes when mode turns off
    casal::FreeClock freeClock;                  // Free clock counter (C106, audio thread only)
    casal::HostLoopAtomic hostLoop;              // audio thread -> message thread host loop info
    casal::TransportDiagRing transportDiag;      // audio thread -> message thread optional diagnostic ring
    std::array<casal::Event, casal::Engine::kMaxEvents> events {};
    juce::AudioParameterBool* syncParameter = nullptr;          // owned by the processor (addParameter)
    CasalActivePartParameter* activePartParameter = nullptr;    // owned by the processor (addParameter, E44.2)
    casal::BankBoolParameter* muteParameter = nullptr;          // owned by the processor (addParameter, C112)
    casal::BankIntParameter* swingParameter = nullptr;
    casal::BankIntParameter* humanizeVelParameter = nullptr;
    casal::BankIntParameter* humanizeTimeParameter = nullptr;
    casal::RateParameter* rateParameter = nullptr;
    casal::StrumParameter* strumParameter = nullptr;
    casal::BankIntParameter* transposeParameter = nullptr;
    casal::PadAxisParameter* padXParameter = nullptr;
    casal::PadAxisParameter* padYParameter = nullptr;
    std::array<casal::LaneToggleParameter*, casal::kLanes> laneToggleParameters {};
    valongo::HostParamWatch<5 + casal::kLanes> partParameters; // the five values and every lane that has a toggle
    casal::GeneratorService generatorService; // message thread only (<= 30 Hz pad automation, C112)
    unsigned seenPadGeneration = 0;           // message thread: last PatternBank::padGen processed or sent by editor
    int lastPadSyncSlot = -1;                 // message thread: last active slot synced into Pad XY atomics
    bool padHostGestureOpen = false;
    bool padEditorSending = false;            // message thread: the editor is notifying the host of its own pad change
    std::atomic<unsigned> generatorWriteCount { 0 }; // bumped whenever GeneratorService writes cells (editor repaints)
    std::atomic<long long> displayStep { -1 };
    std::atomic<int> midiTranspose { 0 }; // follow.transpose() for the message thread
    std::array<std::atomic<uint64_t>, 2> heldInput {}; // the input notes held that Chord follow or Capture read, for the Chord row to name
    // Recall by MIDI (audio thread only): the pattern asked for and the position (quarter notes) where it takes effect.
    casal::RecallState recall;
    std::shared_ptr<const casal::Library> library;                       // message thread
    std::atomic<unsigned> stateLoads { 0 };
    std::vector<casal::userdata::Discard> userDiscards;                  // message thread
    std::vector<std::shared_ptr<const casal::Library>> kept;             // libraries the audio thread may still be reading
    std::atomic<const casal::ChordShapes*> shapes { nullptr };           // what processBlock reads
    casal::MidiAdvance midiAdvance;                                      // MIDI advance mode: the steps the input notes played (audio thread)
    int lastAdvMode = casal::AdvClock;                                   // to close what sounds when the mode changes (audio thread)
    juce::MidiBuffer thruScratch;                                        // the input that is not used, while the block's buffer is rebuilt
    casal::NoteQueue captureQueue;      // input notes for a capture: the audio thread pushes, the editor pops
    std::atomic<bool> capturing { false };
    std::atomic<double> hostBpm { 0.0 };
    std::atomic<unsigned> blockCount { 0 };
    casal::MidiFollow follow; // input notes held in the transpose range: Transpose by MIDI and Chord follow (audio thread only)

    // Link. Message thread: the mailbox (none = off), this instance's random `from` (not saved), how many messages it wrote, the
    // id last seen, the mailbox's date and size when last read, and the flag that keeps a message being applied from being published.
    juce::File linkFile;
    // Presence: this instance's slot in the shared-memory bus, no disk. Message thread only.
    linkbus::Bus peerBus;
    char peerSegment[linkbus::kMaxSegmentName + 1] {};
    uint32_t peerToken = 0;
    int peerSlot = -1;
    linkbus::Presence peerPublished {};       // what the slot holds (valid with peerSlot >= 0)
    linkbus::ReapMemory peerReap;
    uint32_t peerSeen[linkbus::kSlots];       // per slot: the sequence last read, and the copy read then
    linkbus::Presence peerCopy[linkbus::kSlots];
    juce::uint32 peerLastPulse = 0;
    bool joinPending = false;                 // set by startLink and by a blank setStateInformation, cleared by the first try or by any other state
    juce::uint32 joinStartedAt = 0;
    casal::peers::Summary peerSummary;
    std::string linkSelf, linkSeen;
    int linkCount = 0;
    casal::link::Stamp linkStamp;                 // the fallback check, only when the bus is not usable
    linkbus::GenerationWatch mailboxWatch, harmonyWatch; // the generations last seen in the bus
    bool linkApplying = false;
    // Live harmony, message thread: the second file, what was last sent or received, what the last look found and since when,
    // and what came in that the editor has not taken.
    juce::File harmonyFile;
    casal::link::Stamp harmonyStamp;
    std::string harmonySeenId;
    casal::link::Common harmonyReference, harmonyLast;
    juce::uint32 harmonyStillSince = 0;
    bool harmonyArmed = false; // the reference follows the bank; false while nothing can be published (no copy per tick)
    casal::link::FieldMask receivedHarmony;
    casal::PartHandoff handoff; // the part that waits for its bar line: message thread <-> audio thread
    // Audio thread -> message thread: where the host was at the end of the last block, its tempo and bar, and whether it plays.
    std::atomic<double> lastPpq { 0.0 }, lastBpm { 120.0 }, lastBeatsPerBar { 4.0 };
    std::atomic<bool> lastPlaying { false };
    // Song mode. Audio thread: the bar count. Message thread -> audio: how many parts the song has and whether a Trado
    // leads this instance by Link (then it does not advance by itself). Audio -> message: the part Song mode asked for last, where (host
    // quarter notes) and a counter that moves on each request, for the timer to send it by Link.
    casal::SongMode songMode;
    std::atomic<int> songParts { 1 };
    std::atomic<bool> linkFollowsTrado { false };
    std::atomic<int> songAskPart { -1 };
    std::atomic<double> songAskHostPpq { 0.0 };
    std::atomic<unsigned> songAskCount { 0 };
    unsigned songAskSeen = 0; // message thread
    unsigned linkBlocks = 0;          // message thread: the block count when the timer last saw it move, and when
    juce::uint32 linkBlocksAt = 0;
    juce::File diagFlagFile, diagLogFile; // message thread: transport-diag.on / transport-diag.log next to link.json
    juce::uint32 diagLastCheck = 0;
    bool hostPlaying() const;         // message thread: in Play, and the host is still calling processBlock

    // Pazo's live Pull/Push. Message thread unless said: the live folder, the generations seen, editRev and the state it was
    // counted on, the part that waits and what goes with it, what to say in the next snapshot, and the notice.
    juce::File liveDir;
    linkbus::GenerationWatch pullWatch, pushWatch;
    uint32_t editRev = 0;
    casal::live::Tracked trackedSeen, trackedNow;
    bool trackedKnown = false;
    int editRevTick = 0;
    casal::live::Stage liveStage;               // message thread <-> audio thread
    casal::live::Waiting liveWaiting;
    juce::var lastPatchCancelled;
    casal::live::Notice liveNotice;
    unsigned livePatchWrites = 0;
    unsigned liveArmSeen = 0;                   // audio thread: the arm it computed `liveLoopAt` for
    double liveLoopAt = -1.0;                   // audio thread: the bar line a waiting part comes in at in Loop
    bool starterActive = false;                 // message thread: instance began with starter style (C146)
    casal::BankSnapshot starterBaseline;        // message thread: snapshot when starter was applied
    std::mutex hostTrackMutex;
    std::string pendingHostTrackName;
    std::atomic<bool> hostTrackDirty { false };
    std::string lastHostTrackName;              // message thread: last track name adopted from DAW

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CasalProcessor)
};
