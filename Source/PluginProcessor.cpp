#include "PluginProcessor.h"
#include "DrummerStarter.h"
#if ! TRADO_PROCESSOR_NO_EDITOR
 #include "PluginEditor.h"
#endif
#include "MidiThru.h"
#include "PatternState.h"
#include "Presets.h"
#include "Parts.h"
#include "SongFileParse.h"
#include "SongLibrary.h"
#include "TrackSettings.h"

namespace
{
constexpr const char* kUnnamedLiveSong = "Trado song"; // what a pull calls a song that has no name yet
}

TradoProcessor::BusesProperties TradoProcessor::buses()
{
    // The MIDI FX  has no audio at all.
    if (kMidiEffect)
        return {};

    // FX: stereo in, stereo out. The audio is passed through untouched; the plugin only adds MIDI output.
    return BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
}

TradoProcessor::TradoProcessor()
    : AudioProcessor (buses())
{
    for (auto& step : trackStep)
        step.store (-1, std::memory_order_relaxed);

    for (auto& step : ccStep)
        step.store (-1, std::memory_order_relaxed);

    addParameter (syncParameter = new HostSyncParameter (pattern));
    addParameter (activePartParameter = new ActivePartParameter (pattern));

    // groove of selected part, generate density, and mute/solo x14 (zero-copy wrappers over Pattern atomics).
    addParameter (swingParameter = new trado::PatternIntParameter (
        pattern, "swing", "Swing", trado::groove::kMinSwing, trado::groove::kMaxSwing, trado::groove::kDefaultSwing, " %",
        [] (const trado::Pattern& p) noexcept { return p.getSwing(); },
        [] (trado::Pattern& p, int v) noexcept { return p.setSwing (v); }));

    addParameter (humanizeVelParameter = new trado::PatternIntParameter (
        pattern, "humanizeVel", "Humanize Velocity", 0, trado::groove::kMaxHumanizeVelocity, trado::groove::kDefaultHumanizeVelocity, "",
        [] (const trado::Pattern& p) noexcept { return p.getHumanizeVelocity(); },
        [] (trado::Pattern& p, int v) noexcept { return p.setHumanizeVelocity (v); }));

    addParameter (humanizeTimeParameter = new trado::PatternIntParameter (
        pattern, "humanizeTime", "Humanize Timing", 0, trado::groove::kMaxHumanizeTiming, trado::groove::kDefaultHumanizeTiming, " ms",
        [] (const trado::Pattern& p) noexcept { return p.getHumanizeTiming(); },
        [] (trado::Pattern& p, int v) noexcept { return p.setHumanizeTiming (v); }));

    addParameter (accentParameter = new trado::PatternIntParameter (
        pattern, "accent", "Accent Velocity", trado::groove::kMinAccentVelocity, trado::groove::kMaxAccentVelocity, trado::groove::kDefaultAccentVelocity, "",
        [] (const trado::Pattern& p) noexcept { return p.getAccentVelocity(); },
        [] (trado::Pattern& p, int v) noexcept { return p.setAccentVelocity (v); }));

    addParameter (generateDensityParameter = new trado::PatternIntParameter (
        pattern, "generateDensity", "Generate Density", trado::gendensity::kMin, trado::gendensity::kMax, trado::gendensity::kDefault, " %",
        [] (const trado::Pattern& p) noexcept { return p.getGenerateDensity(); },
        [] (trado::Pattern& p, int v) noexcept { return p.setGenerateDensity (v); }));

    for (int v = 0; v < trado::kDefaultRows; ++v)
        addParameter (muteParameters[static_cast<std::size_t> (v)] = new trado::TrackBoolParameter (pattern, v, false));

    for (int v = 0; v < trado::kDefaultRows; ++v)
        addParameter (soloParameters[static_cast<std::size_t> (v)] = new trado::TrackBoolParameter (pattern, v, true));

    // Drummer Pad XY (Complexity / Intensity) over lock-free Pattern atomics.
    addParameter (padXParameter = new trado::PadAxisParameter (pattern, "padX", "Drummer Complexity", false));
    addParameter (padYParameter = new trado::PadAxisParameter (pattern, "padY", "Drummer Intensity", true));

    for (auto* p : { swingParameter, humanizeVelParameter, humanizeTimeParameter, accentParameter, generateDensityParameter })
        partParameters.add (p);
    for (auto* p : muteParameters)
        partParameters.add (p);
    for (auto* p : soloParameters)
        partParameters.add (p);
}

TradoProcessor::~TradoProcessor()
{
    stopTimer();
}

void TradoProcessor::setHostSyncFromEditor (bool on)
{
    syncParameter->beginChangeGesture();
    syncParameter->setValueNotifyingHost (on ? 1.0f : 0.0f);
    syncParameter->endChangeGesture();
}

void TradoProcessor::setSelectedPatternFromEditor (int slot)
{
    if (! trado::isValidPatternSlot (slot))
        return;

    linkPartTarget.store (-1, std::memory_order_release);
    activePartParameter->beginChangeGesture();
    activePartParameter->setValueNotifyingHost (activepart::slotToNormalised (slot));
    activePartParameter->endChangeGesture();
    publishLinkIfChanged();
}

void TradoProcessor::setSwingFromEditor (int value)
{
    swingParameter->setIntNotifyingHost (value);
}

void TradoProcessor::setHumanizeVelocityFromEditor (int value)
{
    humanizeVelParameter->setIntNotifyingHost (value);
}

void TradoProcessor::setHumanizeTimingFromEditor (int value)
{
    humanizeTimeParameter->setIntNotifyingHost (value);
}

void TradoProcessor::setAccentVelocityFromEditor (int value)
{
    accentParameter->setIntNotifyingHost (value);
}

void TradoProcessor::setGenerateDensityFromEditor (int value)
{
    generateDensityParameter->setIntNotifyingHost (value);
}

void TradoProcessor::setMuteFromEditor (int voice, bool on)
{
    if (voice >= 0 && voice < trado::kDefaultRows)
        muteParameters[static_cast<std::size_t> (voice)]->setBoolNotifyingHost (on);
    else
        pattern.setMute (voice, on);
}

void TradoProcessor::setSoloFromEditor (int voice, bool on)
{
    if (voice >= 0 && voice < trado::kDefaultRows)
        soloParameters[static_cast<std::size_t> (voice)]->setBoolNotifyingHost (on);
    else
        pattern.setSolo (voice, on);
}

void TradoProcessor::beginPadHostGesture()
{
    if (padHostGestureOpen)
        return;

    padHostGestureOpen = true;
    padXParameter->beginChangeGesture();
    padYParameter->beginChangeGesture();
}

void TradoProcessor::movePadHostGesture (double x, double y)
{
    // A host that saves the state from inside these notifications must not regenerate the cells the editor writes itself.
    const juce::ScopedValueSetter<bool> sending (padEditorSending, true);
    const float fx = static_cast<float> (trado::drummer::live::clampUnit (x));
    const float fy = static_cast<float> (trado::drummer::live::clampUnit (y));

    if (padHostGestureOpen)
    {
        padXParameter->setValueNotifyingHost (fx);
        padYParameter->setValueNotifyingHost (fy);
    }
    else
    {
        padXParameter->beginChangeGesture();
        padYParameter->beginChangeGesture();
        padXParameter->setValueNotifyingHost (fx);
        padYParameter->setValueNotifyingHost (fy);
        padXParameter->endChangeGesture();
        padYParameter->endChangeGesture();
    }

    // Editor already wrote the cells (with undo): acknowledge so the processor timer does not re-apply.
    seenPadGeneration = pattern.getPadGeneration();
    drummerService.resetAutomation();
}

void TradoProcessor::endPadHostGesture()
{
    if (! padHostGestureOpen)
        return;

    padHostGestureOpen = false;
    padXParameter->endChangeGesture();
    padYParameter->endChangeGesture();
    seenPadGeneration = pattern.getPadGeneration();
}

void TradoProcessor::syncPadToRecipe()
{
    const int playing = playingPattern.load (std::memory_order_relaxed);
    const int target = trado::isValidPatternSlot (playing) ? playing : pattern.getSelectedPattern();
    lastPadSyncSlot = target;

    if (drummerState.hasRecipe (target))
    {
        const auto& r = drummerState.recipe (target);
        pattern.syncPadAtomics (r.complexity, r.intensity);
    }
    else
    {
        pattern.syncPadAtomics (trado::drummer::DrummerLimits::kDefaultComplexity, trado::drummer::DrummerLimits::kDefaultIntensity);
    }

    seenPadGeneration = pattern.getPadGeneration();
}

bool TradoProcessor::processPadAutomation (double nowSec)
{
    const int playing = playingPattern.load (std::memory_order_relaxed);
    const int target = trado::isValidPatternSlot (playing) ? playing : pattern.getSelectedPattern();
    const unsigned gen = pattern.getPadGeneration();
    bool wrote = false;

    if (gen != seenPadGeneration)
    {
        seenPadGeneration = gen;
        lastPadSyncSlot = target;
        wrote = drummerService.applyPadAutomation (pattern, drummerState, target,
                                                   static_cast<double> (pattern.getPadX()),
                                                   static_cast<double> (pattern.getPadY()),
                                                   nowSec);
    }
    else if (drummerService.hasPending())
    {
        wrote = drummerService.flushPending (pattern, drummerState, nowSec);
    }
    else if (target != lastPadSyncSlot)
    {
        syncPadToRecipe();
    }

    if (wrote)
        drummerWriteCount.fetch_add (1, std::memory_order_relaxed);

    return wrote;
}

void TradoProcessor::flushPadAutomation()
{
    // Cells and recipes are only written on the message thread; a save from another thread takes the state as it is.
    if (padEditorSending || ! juce::MessageManager::existsAndIsCurrentThread())
        return;

    if (pattern.getPadGeneration() == seenPadGeneration && ! drummerService.hasPending())
        return;

    drummerService.releaseRateLimit();
    processPadAutomation (juce::Time::getMillisecondCounterHiRes() * 0.001);
}

void TradoProcessor::startLink (const juce::File& mailbox, const char* segment)
{
    linkPublisher.start (mailbox, pattern.getSelectedPattern(), {}, segment);
    liveDir = mailbox == juce::File() ? juce::File() : mailbox.getParentDirectory().getChildFile ("live"); // Pazo's exchange folder
    startTimer (33); // ~30 Hz: serves both Link polling and Drummer Pad XY automation
}

void TradoProcessor::enableDiagLog (const juce::File& logFile, bool lastNoteMapRestoreFailed)
{
    diagLog.configure (logFile);
    diagLastNoteMapRestoreFailed = lastNoteMapRestoreFailed;
    flushDiagnostics();
}

void TradoProcessor::flushDiagnostics()
{
    if (! juce::MessageManager::existsAndIsCurrentThread() || ! diagLog.isEnabled())
        return;

    if (! diagStartupLogged)
    {
        diagStartupLogged = true;
        writeDiagStartup();
        if (diagLastNoteMapRestoreFailed)
            diagLog.warn ("kit.load", "failed to restore last note map");
    }

    if (const auto count = diagStateRejections.exchange (0, std::memory_order_relaxed); count != 0)
        diagLog.warn ("state.load", "rejected outside message thread count=" + juce::String (count));
}

void TradoProcessor::writeDiagStartup()
{
#ifdef JucePlugin_VersionString
    const juce::String version (JucePlugin_VersionString);
#else
    const juce::String version ("1.0.0");
#endif
    const juce::String format = kMidiEffect ? "AU_MIDI_FX" : "VST3";
#if ! TRADO_PROCESSOR_NO_EDITOR
    const auto* rawHost = juce::PluginHostType().getHostDescription();
    const juce::String host = (rawHost != nullptr && rawHost[0] != '\0') ? juce::String::fromUTF8 (rawHost) : juce::String ("Unknown");
#else
    const juce::String host ("Headless");
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    const juce::String arch ("arm64");
#elif defined(__x86_64__) || defined(_M_X64)
    const juce::String arch ("x86_64");
#else
    const juce::String arch ("unknown");
#endif
    const auto os = juce::SystemStats::getOperatingSystemName();

    diagLog.info ("startup",
                  "version=" + version
                      + " format=" + format
                      + " host=" + diaglog::quoteField (host)
                      + " os=" + diaglog::quoteField (os)
                      + " arch=" + arch);
}

void TradoProcessor::logDiag (diaglog::Level level, const juce::String& category, const juce::String& message) const noexcept
{
    diagLog.log (level, category, message);
}

void TradoProcessor::syncLinkObservedPart()
{
    linkPartTarget.store (-1, std::memory_order_release);
    linkPublisher.syncObserved (pattern.getSelectedPattern());
}

void TradoProcessor::noteBlocks()
{
    if (const auto blocks = blockCount.load (std::memory_order_relaxed); blocks != linkBlocks)
    {
        linkBlocks = blocks;
        linkBlocksAt = juce::Time::getMillisecondCounter();
    }
}

bool TradoProcessor::hostPlaying() const
{
    // Studio Pro stops calling processBlock when its transport stops: trust lastPlaying only while blocks keep arriving.
    return lastPlaying.load (std::memory_order_relaxed) && juce::Time::getMillisecondCounter() - linkBlocksAt < 250;
}

void TradoProcessor::publishLinkIfChanged()
{
    noteBlocks();
    linkPublisher.setSending (pattern.getSendToCasal()); // off, nothing is written
    const auto incoming = linkPublisher.receiveCasal();
    if (incoming && incoming->part < pattern.getNumParts())
    {
        linkPartAt.store (hostPlaying() ? incoming->atPpq.value_or (-2.0) : -1.0, std::memory_order_relaxed);
        linkPartTarget.store (incoming->part, std::memory_order_release);
        pattern.setSelectedPattern (incoming->part);
        linkPublisher.syncObserved (incoming->part); // do not echo the received selection
    }
    else if (const int linked = linkPartTarget.load (std::memory_order_acquire);
             linked >= 0 && linked != pattern.getSelectedPattern())
        linkPartTarget.store (-1, std::memory_order_release); // a local selection superseded Link
    const int playing = playingPattern.load (std::memory_order_relaxed);
    const int slotForLength = (playing >= 0 && playing < trado::kNumPatterns) ? playing : pattern.getSelectedPattern();
    linkPublisher.publishIfChanged (pattern.getSelectedPattern(),
                                    hostPlaying(),
                                    pattern.getSwitchMode(),
                                    lastHostPpq.load (std::memory_order_relaxed),
                                    lastBeatsPerBar.load (std::memory_order_relaxed),
                                    pattern.getNumStepsAt (slotForLength),
                                    pattern.getPatternRateAt (slotForLength));
    if (linkPublisher.lastWriteFailed())
        logDiag (diaglog::Level::warn, "link.mailbox", "failed to write part change to Link mailbox");
    publishPresence();
}

// The saved state without what is not an edit of the music or the setup: performance (selected part, Sync, mute, solo, Song mode,
// Generate density), the MIDI input and Link settings, view flags and the saved mark.
std::uint64_t TradoProcessor::fingerprintOf (const trado::Pattern& p, const trado::drummer::DrummerState& ds)
{
    juce::MemoryBlock block;
    trado::state::write (p, ds, block);
    auto xml = juce::parseXML (block.toString());
    if (xml == nullptr)
        return 0;

    for (const char* name : { "active", "sync", "songMode", "linkSend", "gendensity", "inenabled", "inchannel", "inbase", "songSaved" })
        xml->removeAttribute (name);

    for (auto* child : xml->getChildIterator())
    {
        for (const char* name : { "mute", "solo", "hidden", "advanced" })
            child->removeAttribute (name);
    }

    return static_cast<std::uint64_t> (xml->toString().hashCode64());
}

// With a part waiting for its boundary, the state counts as it will be once it lands: its landing is not a change of its own.
std::uint64_t TradoProcessor::stateFingerprint()
{
    const trado::drummer::DrummerState* ds = nullptr;
    if (const auto* view = waitingView (ds))
        return fingerprintOf (*view, *ds);
    return fingerprintOf (pattern, drummerState);
}

void TradoProcessor::refreshEditRev()
{
    const auto now = stateFingerprint();
    if (editRevKnown && now != editRevSeen)
        ++editRev;
    editRevSeen = now;
    editRevKnown = true;
}

void TradoProcessor::updateTrackProperties (const TrackProperties& properties)
{
    AudioProcessor::updateTrackProperties (properties);
    auto name = properties.name.has_value() ? hosttrack::sanitize (*properties.name) : std::string {};
    const std::lock_guard<std::mutex> lock (hostTrackMutex);
    hostTrackName = std::move (name);
}

std::string TradoProcessor::linkTrackName() const
{
    const std::lock_guard<std::mutex> lock (hostTrackMutex);
    return hostTrackName.empty() ? std::string ("Drums") : hostTrackName;
}

void TradoProcessor::publishPresence()
{
    if (! linkPublisher.isActive())
        return;

    followLive();
    linkPublisher.publishPresence (linkTrackName(), drummerState.song.name, pattern.getSelectedPattern(), pattern.getSongMode(), hostPlaying(),
                                   editRev, linkbus::nowMs());
}

// --- Pazo's live Pull/Push (E78.5, D144; the rule is Casal's, C136) ----------------------------------------------------------------

const trado::Pattern* TradoProcessor::waitingView (const trado::drummer::DrummerState*& state)
{
    if (liveWaiting.slot < 0 || ! liveStage.isArmed())
        return nullptr;

    juce::MemoryBlock block;
    trado::state::write (pattern, drummerState, block);
    if (overlayPattern == nullptr)
        overlayPattern = std::make_unique<trado::Pattern>();
    overlayState = {};
    if (! trado::state::read (*overlayPattern, overlayState, block.getData(), static_cast<int> (block.getSize())))
        return nullptr;

    const int i = liveWaiting.slot;
    liveStage.next().writeTo (*overlayPattern, i);
    overlayPattern->setPatternName (i, liveWaiting.name);
    overlayState.recipe (i) = liveWaiting.recipe;
    overlayState.fills[static_cast<std::size_t> (i)] = liveWaiting.fills;
    overlayState.locks[static_cast<std::size_t> (i)] = liveWaiting.locks;
    state = &overlayState;
    return overlayPattern.get();
}

void TradoProcessor::setLiveNotice (const juce::String& parts, int state)
{
    liveNotice.parts = parts;
    liveNotice.state = state;
    ++liveNotice.serial;
}

void TradoProcessor::dismissLiveNotice()
{
    if (liveNotice.state == liveedit::Notice::none)
        return;
    liveNotice.state = liveedit::Notice::none;
    ++liveNotice.serial;
}

// What goes with the waiting part once it plays: its name, recipe, Fills wheel and Drummer locks, and its undo step (cells and recipe, D81).
// Not an edit: editRev already counted the patch.
void TradoProcessor::landWaiting()
{
    if (liveWaiting.slot < 0)
        return;
    const int i = liveWaiting.slot;
    pattern.setPatternName (i, liveWaiting.name);
    drummerState.recipe (i) = liveWaiting.recipe;
    drummerState.fills[static_cast<std::size_t> (i)] = liveWaiting.fills;
    drummerState.locks[static_cast<std::size_t> (i)] = liveWaiting.locks;
    std::uint32_t rows = 0;
    liveWaiting.gesture.end (pattern, editorMemory.undoStacks, rows, &drummerState);
    liveWaiting.slot = -1;
    syncPadToRecipe();
    ++livePatchWrites;
}

void TradoProcessor::cancelLiveStage()
{
    if (liveStage.cancel() == trado::live::Stage::applied)
        landWaiting(); // it landed just before: keep what goes with it
    liveWaiting.gesture.cancel();
    liveWaiting.slot = -1;
}

void TradoProcessor::followLiveStage()
{
    using trado::live::Stage;
    if (liveStage.state() == Stage::armed)
    {
        noteBlocks();
        if (! liveStage.before().sameAs (pattern, liveStage.slot()))
        {
            // The user edited the waiting part: the patch for it goes (the user wins); the audio thread may have landed it meanwhile.
            if (liveStage.begin())
                liveStage.drop();
        }
        else if (! hostPlaying() && liveStage.begin())
            liveStage.land (pattern); // stopped (Studio Pro stops calling processBlock): it comes in now
    }

    const int done = liveStage.take();
    if (done == Stage::applied)
    {
        landWaiting();
        if (liveNotice.state == liveedit::Notice::waiting)
            setLiveNotice (liveNotice.parts, liveedit::Notice::applied);
    }
    else if (done == Stage::edited)
    {
        // Said in the next snapshot (Pazo offers to apply it again) and in the notice; no acknowledgement outside a push.
        lastPatchCancelled = liveedit::cancelledJson (liveWaiting.gen, liveWaiting.label);
        setLiveNotice (liveWaiting.label, liveedit::Notice::cancelled);
        liveWaiting.gesture.cancel();
        liveWaiting.slot = -1;
        ++livePatchWrites;
    }
}

void TradoProcessor::followLive()
{
    followLiveStage();
    const auto& bus = linkPublisher.getBus();
    const auto pull = pullWatch.poll (bus, linkbus::Generation::pull);
    const auto push = pushWatch.poll (bus, linkbus::Generation::push);

    if (! linkPublisher.isSending())
        return;

    if (! editRevKnown || ++editRevTick >= 8) // ~4 times a second, and before every pull and push
    {
        editRevTick = 0;
        refreshEditRev();
    }

    if (liveDir == juce::File() || ! linkPublisher.hasPresence()) // pazo-link does not list this instance: it waits for nothing from it
        return;

    if (pull == linkbus::GenerationWatch::Poll::changed)
    {
        refreshEditRev();
        writeLiveSnapshot();
    }

    if (push == linkbus::GenerationWatch::Poll::changed)
    {
        refreshEditRev();
        takeLivePatch();
    }
}

juce::File TradoProcessor::effectiveKitDirectory() const
{
    return liveKitDirOverride != juce::File() ? liveKitDirOverride : trado::presets::defaultKitDirectory();
}

std::string TradoProcessor::currentNoteMapName() const
{
    auto maps = trado::notemap::factoryMaps();
    const auto kitDir = effectiveKitDirectory();
    if (kitDir.isDirectory())
    {
        auto users = trado::presets::userMaps (kitDir);
        maps.insert (maps.end(), users.begin(), users.end());
    }
    std::string preferred = liveNoteMapPreference;
    if (preferred.empty() && liveKitDirOverride == juce::File())
        preferred = trado::presets::loadLastNoteMap (trado::presets::defaultLastNoteMapFile()).name.toStdString();
    const auto name = trado::notemap::matchingName (trado::notemap::current (pattern), maps, preferred);
    return name.empty() ? std::string ("Custom") : name;
}

void TradoProcessor::writeLiveSnapshot()
{
    const auto& self = linkPublisher.selfId();
    liveedit::SnapshotInfo info;
    info.id = self;
    info.kind = "trado";
    info.gen = static_cast<juce::int64> (linkPublisher.getBus().generation (linkbus::Generation::pull));
    info.editRev = editRev;
    info.track = linkTrackName();
    info.songName = drummerState.song.name;
    info.activePart = pattern.getSelectedPattern();
    info.songMode = pattern.getSongMode();
    info.playing = hostPlaying();
    info.noteMap = currentNoteMapName();

    // The song in memory (unsaved edits included), with a waiting part as it will be; named as the song, or "Trado song" before it has a name.
    const trado::drummer::DrummerState* ds = &drummerState;
    const trado::Pattern* view = waitingView (ds);
    if (view == nullptr)
    {
        view = &pattern;
        ds = &drummerState;
    }
    auto name = trado::songfile::songNameFrom (juce::String::fromUTF8 (drummerState.song.name.c_str()));
    if (name.empty())
        name = kUnnamedLiveSong;
    // The styles of the user's Drummer folder a recipe names, from the library when it is loaded (a factory style is carried without it).
    const trado::songfile::UserStyles user { drummerService.loadedLibrary(), trado::style::defaultUserDirectory() };
    const auto payload = juce::JSON::parse (juce::String::fromUTF8 (trado::songfile::songText (*view, *ds, name, user, &drummerState.song.meta).c_str()));
    if (payload.isVoid())
        logDiag (diaglog::Level::warn, "link.pull", "failed to serialize song snapshot gen=" + juce::String (info.gen));

    if (liveedit::writeAtomically (liveedit::snapshotFile (liveDir, self), liveedit::snapshotJson (info, payload, lastPatchCancelled)))
        lastPatchCancelled = juce::var(); // said once
    else
        logDiag (diaglog::Level::warn, "link.pull",
                 "failed to write live snapshot gen=" + juce::String (info.gen) + " dir=" + diaglog::quoteField (liveDir.getFullPathName()));
}

void TradoProcessor::takeLivePatch()
{
    const auto& self = linkPublisher.selfId();
    const auto file = liveedit::patchFile (liveDir, self);
    if (! file.existsAsFile())
        return; // this push is not for this instance
    const auto text = file.loadFileAsString();
    file.deleteFile();
    const auto gen = static_cast<juce::int64> (linkPublisher.getBus().generation (linkbus::Generation::push));
    const auto rev = static_cast<juce::int64> (editRev);
    const auto ack = [&] (const juce::String& json)
    {
        if (! liveedit::writeAtomically (liveedit::ackFile (liveDir, self), json))
            logDiag (diaglog::Level::warn, "link.push",
                     "failed to write ack gen=" + juce::String (gen) + " dir=" + diaglog::quoteField (liveDir.getFullPathName()));
    };

    juce::String why;
    const auto patch = liveedit::readPatch (text, self, "trado", why);
    if (! patch)
    {
        logDiag (diaglog::Level::warn, "link.push", "invalid patch gen=" + juce::String (gen) + " reason=" + diaglog::quoteField (why));
        return ack (liveedit::ackJson (self, "error", gen, std::nullopt, rev, why));
    }
    if (patch->editRev != rev) // edited since Pazo's pull: nothing is overwritten, Pazo asks in its chat
    {
        logDiag (diaglog::Level::warn, "link.push",
                 "conflict gen=" + juce::String (gen) + " patchRev=" + juce::String (patch->editRev) + " currentRev=" + juce::String (rev));
        return ack (liveedit::ackJson (self, "conflict", gen, std::nullopt, rev));
    }

    const auto parsed = trado::songfile::parseAndValidate (juce::JSON::toString (patch->payload).toStdString());
    if (! parsed.parsed || ! parsed.report.ok())
    {
        juce::String message = "the payload is not a valid Trado song";
        for (const auto& issue : parsed.report.issues)
            if (issue.severity == trado::style::Severity::error)
            {
                message = juce::String::fromUTF8 ((issue.path + ": " + issue.message).c_str());
                break;
            }
        logDiag (diaglog::Level::warn, "link.push", "invalid song payload gen=" + juce::String (gen) + " reason=" + diaglog::quoteField (message));
        return ack (liveedit::ackJson (self, "error", gen, std::nullopt, rev, message));
    }

    std::optional<trado::rows::Layout> kitLayout;
    int kitChannel = 0;
    std::string resolvedKitName;
    trado::drummer::batch::Rows targetRows = trado::drummer::batch::rowsOf (pattern);

    if (patch->noteMap)
    {
        const auto wanted = juce::String::fromUTF8 (patch->noteMap->c_str()).trim();
        if (wanted.isEmpty())
            return ack (liveedit::ackJson (self, "error", gen, std::nullopt, rev, "note_map must not be empty"));

        std::vector<trado::KitRow> resolvedRows;
        bool found = false;
        for (const auto& map : trado::notemap::factoryMaps())
        {
            if (juce::String::fromUTF8 (map.name.c_str()).equalsIgnoreCase (wanted))
            {
                resolvedRows = map.rows;
                resolvedKitName = map.name;
                found = true;
                break;
            }
        }
        if (! found)
        {
            const auto kitDir = effectiveKitDirectory();
            if (kitDir.isDirectory())
            {
                for (const auto& name : trado::presets::listKits (kitDir))
                {
                    if (name.equalsIgnoreCase (wanted))
                    {
                        trado::state::Kit kit;
                        if (trado::presets::parseKitFile (kitDir, name, kit) && trado::notemap::isValid (kit.rows))
                        {
                            resolvedRows = std::move (kit.rows);
                            kitChannel = kit.channel;
                            resolvedKitName = name.toStdString();
                            found = true;
                            break;
                        }
                    }
                }
            }
        }
        if (! found || ! trado::notemap::isValid (resolvedRows))
            return ack (liveedit::ackJson (self, "error", gen, std::nullopt, rev, "unknown note map: " + wanted));

        kitLayout = trado::rows::planKit (pattern, resolvedRows, &drummerState).layout;
        targetRows = {};
        targetRows.count = static_cast<int> (kitLayout->rows.size());
        for (int r = 0; r < targetRows.count; ++r)
        {
            const auto u = static_cast<std::size_t> (r);
            targetRows.id[u] = kitLayout->rows[u].id;
            targetRows.roles[u] = kitLayout->rows[u].roles;
            targetRows.name[u] = kitLayout->rows[u].name;
        }
    }

    const auto plan = trado::drummer::batch::plan (parsed.value, targetRows);
    if (! plan.ok())
    {
        const auto err = juce::String::fromUTF8 (plan.error.c_str());
        logDiag (diaglog::Level::warn, "link.push", "batch plan failed gen=" + juce::String (gen) + " reason=" + diaglog::quoteField (err));
        return ack (liveedit::ackJson (self, "error", gen, std::nullopt, rev, err));
    }

    const auto status = applyLivePatch (plan, gen, kitLayout ? &*kitLayout : nullptr, kitChannel, resolvedKitName, patch->songMode, parsed.value.name,
                                        trado::songfile::metaOf (parsed.value));
    ack (liveedit::ackJson (self, status, gen, static_cast<juce::int64> (editRev)));
}

// The patch, a whole.tradosong planned on this instance's rows: the parts that do not play change now and the playing one at its
// boundary by the part change mode (stopped, now); one undo step in each part it changed (cells and recipe, D81). The song's own styles,
// its instruments without a row and the track settings come in now (they are common to every part). If the patch drops the playing part,
// all of it comes in now. One change of the state: editRev + 1 when anything changed. Returns "applied" or "queued".
juce::String TradoProcessor::applyLivePatch (const trado::drummer::batch::BatchResult& plan, juce::int64 gen,
                                             const trado::rows::Layout* kitLayout, int kitChannel,
                                             const std::string& kitName, std::optional<bool> songMode, const std::string& songName,
                                             const trado::songfile::SongMeta& songMeta)
{
    using trado::live::PartContent;
    cancelLiveStage(); // a part that still waited for an earlier patch: this one was checked against the same editRev and replaces it

    bool any = false;
    bool instanceSettingChanged = false;
    const auto revBefore = editRev;
    juce::StringArray changed;

    if (kitLayout != nullptr)
    {
        const bool rowsChanged = ! (trado::rows::capture (pattern, &drummerState) == *kitLayout);
        if (rowsChanged)
        {
            trado::rows::restore (pattern, *kitLayout, &drummerState);
            any = true;
            instanceSettingChanged = true;
        }
        if (kitChannel != 0 && pattern.getMidiChannel() != kitChannel)
        {
            pattern.setMidiChannel (kitChannel);
            any = true;
            instanceSettingChanged = true;
        }
        if (! kitName.empty() && kitName != liveNoteMapPreference)
        {
            liveNoteMapPreference = kitName;
            instanceSettingChanged = true;
        }
        if (rowsChanged || instanceSettingChanged)
            changed.add ("Note map");
    }

    if (songMode && *songMode != pattern.getSongMode())
    {
        pattern.setSongMode (*songMode);
        any = true;
        instanceSettingChanged = true;
        changed.add (*songMode ? "Song mode" : "Loop mode");
    }

    // Under another name the patch is another song: it is the current one now, with no file of its own, so Save asks before writing.
    // Compared as a file would be named: the pull says that, and "Trado song" for a song that has no name yet.
    const auto fileName = [] (const std::string& name) { return trado::songfile::songNameFrom (juce::String::fromUTF8 (name.c_str())); };
    const auto incoming = songName == kUnnamedLiveSong ? std::string() : songName;

    if (fileName (songName) != fileName (drummerState.song.name) && fileName (incoming) != fileName (drummerState.song.name))
    {
        drummerState.song = { incoming, false, 0, ! incoming.empty(), songMeta };
        any = true;
        instanceSettingChanged = true;
        changed.add ("Song name");
    }
    else if (! songMeta.empty() && trado::songfile::over (drummerState.song.meta, songMeta) != drummerState.song.meta) // a patch that says nothing about the song leaves it as it was
    {
        drummerState.song.meta = trado::songfile::over (drummerState.song.meta, songMeta);
        any = true;
        instanceSettingChanged = true;
        changed.add ("Song info");
    }

    auto& stacks = editorMemory.undoStacks;
    const int oldCount = pattern.getNumParts();
    const int newCount = static_cast<int> (plan.parts.size());
    int playing = hostPlaying() ? playingPattern.load (std::memory_order_relaxed) : -1;
    if (playing >= newCount)
        playing = -1;

    if (drummerState.songStyles != plan.songStyles || drummerState.keptStyles != plan.keptStyles || drummerState.unmapped != plan.unmapped)
    {
        drummerState.songStyles = plan.songStyles;
        drummerState.keptStyles = plan.keptStyles;
        drummerState.unmapped = plan.unmapped;
        any = true;
    }

    for (int r = 0; r < plan.rows.count; ++r)
        if (trado::trackSettingsOf (pattern, r) != plan.settings[static_cast<std::size_t> (r)])
        {
            trado::applyTrackSettings (pattern, r, plan.settings[static_cast<std::size_t> (r)]);
            any = true;
        }

    PartContent now, next;

    for (int i = 0; i < newCount; ++i)
    {
        const auto u = static_cast<std::size_t> (i);
        const auto& part = plan.parts[u];
        PartContent::capture (pattern, i, now);
        next.rows = plan.rows.count;
        next.cells = part.cells;
        next.length = part.length;
        next.groove = part.groove;
        next.bars = part.bars;
        const bool content = next != now;

        if (! content && i < oldCount && part.name == pattern.getPatternName (i) && part.recipe == drummerState.recipe (i)
            && ! (part.fills < drummerState.fills[u] || part.fills > drummerState.fills[u]) && part.locks == drummerState.locks[u])
            continue;

        const auto label = liveedit::partLabel (part.name, i);
        changed.add (label);

        if (i == playing && content)
        {
            liveWaiting.slot = i;
            liveWaiting.name = part.name;
            liveWaiting.recipe = part.recipe;
            liveWaiting.fills = part.fills;
            liveWaiting.locks = part.locks;
            liveWaiting.gen = gen;
            liveWaiting.label = label;
            liveWaiting.gesture.begin (pattern, i, &drummerState);
            liveStage.arm (i, now, next);
            continue;
        }

        trado::undo::SectionGesture gesture;
        gesture.begin (pattern, i, &drummerState);
        next.writeTo (pattern, i);
        pattern.setPatternName (i, part.name);
        drummerState.recipe (i) = part.recipe;
        drummerState.fills[u] = part.fills;
        drummerState.locks[u] = part.locks;
        std::uint32_t rows = 0;
        gesture.end (pattern, stacks, rows, &drummerState);
    }

    for (int i = newCount; i < oldCount; ++i) // parts the patch does not have
    {
        trado::parts::blankPart (pattern, drummerState, stacks, i);
        any = true;
    }

    if (newCount != oldCount)
    {
        pattern.setNumParts (newCount);
        if (pattern.getSelectedPattern() >= newCount)
            pattern.setSelectedPattern (newCount - 1);
        syncLinkObservedPart(); // a structural change does not drag Casal
    }

    syncPadToRecipe();
    ++livePatchWrites;
    refreshEditRev(); // one change of the state, counted here and not again when the waiting part lands
    if (instanceSettingChanged && editRev == revBefore)
        ++editRev;

    if (! changed.isEmpty())
        setLiveNotice (changed.joinIntoString (", "), liveStage.isArmed() ? liveedit::Notice::waiting : liveedit::Notice::applied);
    else if (any)
        setLiveNotice ("song", liveedit::Notice::applied);

    return liveStage.isArmed() ? "queued" : "applied";
}

void TradoProcessor::timerCallback()
{
    flushDiagnostics();
    processPadAutomation (juce::Time::getMillisecondCounterHiRes() * 0.001);
    publishLinkIfChanged();
    tellHostPartParameters(); // after everything above that may have written the part
}

void TradoProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    scheduler.prepare (sampleRate);
    audition.prepare (sampleRate);
    voiceChannels.fill (pattern.getMidiChannel());
    thruEvents.ensureSize (static_cast<size_t> (kThruBytes));

    // Clicks made while no block was running (e.g. before the host prepared us) must not fire a late note.
    trado::Audition::Requests seen;

    for (std::size_t i = 0; i < seen.test.size(); ++i)
        seen.test[i] = testRequests[i].load (std::memory_order_relaxed);

    seen.panic = panicRequests.load (std::memory_order_relaxed);
    audition.syncTo (seen);
}

void TradoProcessor::releaseResources()
{
}

bool TradoProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (kMidiEffect)
        return out.isDisabled() && layouts.getMainInputChannelSet().isDisabled();

    // Pass-through needs the same layout on both sides.
    return out == layouts.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void TradoProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // REAL-TIME: no allocation, no locks, no I/O in this function.
    juce::ScopedNoDenormals noDenormals;

    blockCount.fetch_add (1, std::memory_order_relaxed); // proof of life for the UI, even with the transport stopped

    // Audio: left untouched (pass-through). Same in/out layout, so the buffer already holds the output. The MIDI FX has no audio of its own:
    // whatever buffer its wrapper hands over leaves silent.
    if (kMidiEffect)
        buffer.clear();

    trado::Transport transport;

    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
        {
            // Without a ppq position there is nothing to sync to: behave as stopped.
            if (const auto ppq = position->getPpqPosition())
            {
                transport.playing = position->getIsPlaying();
                transport.ppq = *ppq;
            }

            if (const auto bpm = position->getBpm())
            {
                transport.bpm = *bpm;

                if (*bpm >= 20.0 && *bpm <= 400.0)
                {
                    lastBpm.store (*bpm, std::memory_order_relaxed);
                    bpmKnown.store (true, std::memory_order_relaxed);
                }
            }

            // Bar length for the pattern change "at the bar" (4/4 when the host gives no time signature).
            if (const auto signature = position->getTimeSignature())
                if (signature->numerator > 0 && signature->denominator > 0)
                    transport.beatsPerBar = signature->numerator * 4.0 / signature->denominator;
        }
    }

    // MIDI input: the host delivers events here only if the plugin declares NEEDS_MIDI_INPUT (JucePlugin_WantsMidiInput);
    // without the flag the buffer arrives empty and nothing below happens. Read the raw bytes: MidiBuffer's iterator hands out a MidiMessage
    // copy, which allocates for a sysex.
    padHits.count = 0;

    if (! midi.isEmpty())
    {
        // The MIDI FX sits before the instrument, so what comes in is also the region recorded on that track: with Sync off it is not
        // read at all and passes on untouched; with Sync on, what Trado does not use passes on. The VST3 consumes all of it.
        const bool inputOn = pattern.getInputEnabled() && (! kMidiEffect || pattern.getHostSync());
        inputEventCount.fetch_add (trado::midiin::readInput (midi, thruEvents, kThruBytes, inputOn, kMidiEffect, midiInRouter, pattern, padHits),
                                   std::memory_order_relaxed);
    }

    // Snapshot raw host transport position before MIDI reset shift for Trado -> Casal Link (E44.3, D128; lock-free atomics only).
    const double rawHostPpq = transport.ppq;
    const double rawBlockPpq = (transport.playing && transport.bpm > 0.0 && currentSampleRate > 0.0)
                                   ? (buffer.getNumSamples() * transport.bpm / 60.0 / currentSampleRate)
                                   : 0.0;
    lastHostPpq.store (rawHostPpq + rawBlockPpq, std::memory_order_relaxed);
    lastBeatsPerBar.store (transport.beatsPerBar, std::memory_order_relaxed);
    lastPlaying.store (transport.playing && pattern.getHostSync() && rawBlockPpq > 0.0, std::memory_order_relaxed);

    // A reset note moves the origin of the ppq the scheduler sees (the host's own position is not touched).
    if (transport.playing && transport.bpm > 0.0 && currentSampleRate > 0.0)
        transport = midiInRouter.shift (transport, buffer.getNumSamples() * transport.bpm / 60.0 / currentSampleRate);
    else
        transport = midiInRouter.shift (transport, 0.0);

    // Test notes and panic first: they run on the block-start state of the scheduler and do not depend on the transport.
    trado::Audition::Requests requests;

    for (std::size_t i = 0; i < requests.test.size(); ++i)
        requests.test[i] = testRequests[i].load (std::memory_order_relaxed);

    requests.panic = panicRequests.load (std::memory_order_relaxed);
    audition.process (requests, pattern, scheduler, buffer.getNumSamples(), auditionOut);

    // Pads played from the MIDI input: same voices, choke and levels as a test note, but at the event's sample, with its velocity and the note length.
    const double padBpm = lastBpm.load (std::memory_order_relaxed);

    for (int i = 0; i < padHits.count; ++i)
    {
        const auto& hit = padHits.hits[static_cast<std::size_t> (i)];
        audition.trigger (hit.voice, hit.velocity, hit.offset, trado::midiin::padLengthSamples (pattern, hit.voice, padBpm, currentSampleRate),
                          pattern, scheduler, buffer.getNumSamples(), auditionOut);
    }

    // Host sync off: the sequencer sees a stopped transport, so the host's own MIDI plays alone. The stop flushes the sounding notes.
    if (! pattern.getHostSync())
        transport.playing = false;

    // Song mode: when the last bar of the part begins, the next part is selected (the path of ▼ and the MIDI part notes) and
    // the scheduler brings it in at the switch mode's boundary; the Link timer publishes the new selection as any other.
    const double songBlockPpq = (transport.playing && transport.bpm > 0.0 && currentSampleRate > 0.0)
                                    ? buffer.getNumSamples() * transport.bpm / 60.0 / currentSampleRate
                                    : 0.0;
    songMode.beforeBlock (pattern, scheduler.getPlayingSlot(), transport.playing, transport.ppq, songBlockPpq, transport.beatsPerBar);

    scheduler.setTranspose (pattern.getTranspose());

    // Pazo's patch for the playing part: it lands at the boundary of the part change mode (SPEC §3.6), so the block is cut at
    // that sample and the scheduler plays the two pieces as two blocks; at once when the transport stops or jumps, in immediate mode or when
    // that part no longer plays. No allocation, no lock: one atomic store per cell, as an edit.
    const int numSamples = buffer.getNumSamples();
    const bool rolling = transport.playing && transport.bpm > 0.0 && currentSampleRate > 0.0 && std::isfinite (transport.ppq);
    const double ppqPerSample = rolling ? transport.bpm / 60.0 / currentSampleRate : 0.0;
    const int linkedPart = linkPartTarget.load (std::memory_order_acquire);
    const double linkedHostAt = linkPartAt.load (std::memory_order_relaxed);
    const double targetHostAt = linkedHostAt >= 0.0 && linkedHostAt < rawHostPpq - 1.0e-9
                                    ? linkbox::barLineAtOrAfter (rawHostPpq, transport.beatsPerBar) : linkedHostAt;
    const double linkedAt = linkedHostAt == -2.0 ? transport.ppq
                            : linkedHostAt >= 0.0 ? transport.ppq + std::max (0.0, targetHostAt - rawHostPpq) : -1.0;
    int landAt = -1;

    if (liveStage.state() == trado::live::Stage::armed)
    {
        const int slot = liveStage.slot();
        const bool jumped = rolling && liveExpectedKnown && std::abs (transport.ppq - liveExpectedPpq) > 1.0e-3;

        if (! rolling || jumped || scheduler.getPlayingSlot() != slot)
            landAt = 0;
        else
            landAt = trado::live::landingSample (pattern.getSwitchMode(), transport.ppq, ppqPerSample, numSamples, transport.beatsPerBar,
                                                 pattern.getNumStepsAt (slot), pattern.getPatternRateAt (slot));
    }

    if (landAt == 0 && liveStage.begin())
        liveStage.land (pattern);

    if (landAt > 0)
    {
        scheduler.process (pattern, transport, landAt, events, linkedAt, linkedPart);
        if (liveStage.begin())
            liveStage.land (pattern);
        auto rest = transport;
        rest.ppq += landAt * ppqPerSample;
        scheduler.process (pattern, rest, numSamples - landAt, eventsTail, linkedAt, linkedPart);
        for (int i = 0; i < eventsTail.count; ++i)
        {
            auto e = eventsTail.events[static_cast<std::size_t> (i)];
            e.offset += landAt;
            events.insert (e);
        }
    }
    else
        scheduler.process (pattern, transport, numSamples, events, linkedAt, linkedPart);

    if (linkedPart >= 0 && pattern.getSelectedPattern() == linkedPart && (! rolling || scheduler.getPlayingSlot() == linkedPart))
    {
        int expected = linkedPart;
        linkPartTarget.compare_exchange_strong (expected, -1, std::memory_order_relaxed);
    }

    liveExpectedKnown = rolling;
    liveExpectedPpq = transport.ppq + numSamples * ppqPerSample;
    songMode.afterBlock (pattern, scheduler.getPlayingSlot(), scheduler.getSwitchPpq(), transport.ppq, transport.beatsPerBar);

    // Playhead per track, for the UI: the data column each track is reading at the start of this block (-1 = stopped / pre-roll).
    // Same maths as the scheduler (trackColumn), so it follows rate, direction and rotation; the length and the rate (of a track that follows the
    // part, E31.10) are the ones of the part playing after this block.
    const bool running = transport.playing && transport.ppq >= 0.0;
    const int playingSlot = scheduler.getPlayingSlot();
    playingPattern.store (running ? playingSlot : -1, std::memory_order_relaxed);

    const int numRows = pattern.getNumRows();

    for (int v = 0; v < trado::kMaxRows; ++v)
    {
        int column = -1;

        if (running && v < numRows)
        {
            const auto k = static_cast<long long> (std::floor (transport.ppq * trado::rate::stepsPerBeat (pattern.getEffectiveRateAt (playingSlot, v))));
            column = trado::Scheduler::trackColumn (v, k, pattern.getEffectiveLengthAt (playingSlot, v), pattern.getDirection (v), pattern.getRotation (v));
        }

        trackStep[static_cast<std::size_t> (v)].store (column, std::memory_order_relaxed);
    }

    const double partSpb = trado::rate::stepsPerBeat (pattern.getPatternRateAt (playingSlot));

    for (int lane = 0; lane < trado::cc::kNumLanes; ++lane)
    {
        int col = -1;

        if (running)
        {
            const int len = pattern.getEffectiveCcLengthAt (playingSlot, lane);

            if (len > 0)
            {
                const auto k = static_cast<long long> (std::floor (transport.ppq * partSpb));
                col = static_cast<int> (((k % len) + len) % len);
            }
        }

        ccStep[static_cast<std::size_t> (lane)].store (col, std::memory_order_relaxed);
    }

    // The incoming events were consumed above when the input is on; otherwise the buffer is empty (no MIDI input flag) or left as the host gave it.
    // addEvent can still grow the buffer on the first events; the scheduler's fixed cap (EventList::kCapacity) bounds that.
    const int channel = pattern.getMidiChannel();
    unsigned added = 0; // events the buffer accepted this block

    // A channel change while a note is sounding must not strand its noteOff on the new channel (VoiceChannels).
    for (const trado::EventList* list : { &auditionOut.notes, &events })
    {
        for (int i = 0; i < list->count; ++i)
        {
            const auto& e = list->events[static_cast<std::size_t> (i)];

            if (e.isCc)
            {
                const int ccChan = (e.channel >= 1 && e.channel <= 16) ? e.channel : channel;
                added += midi.addEvent (juce::MidiMessage::controllerEvent (ccChan, e.note, e.velocity), e.offset) ? 1u : 0u;
                continue;
            }

            const int voiceChannel = voiceChannels.resolve (e, pattern.getVoiceChannel (e.voice));

            const bool accepted = midi.addEvent (e.isNoteOn ? juce::MidiMessage::noteOn (voiceChannel, e.note, static_cast<juce::uint8> (e.velocity))
                                                 : juce::MidiMessage::noteOff (voiceChannel, e.note, juce::uint8 (0)),
                                      e.offset);
            added += accepted ? 1u : 0u;

            if (e.isNoteOn && accepted)
                voiceHits.hit (e.voice); // sequencer and test notes: the track's dot flashes
        }
    }

    for (int i = 0; i < auditionOut.numCc; ++i)
    {
        const auto& cc = auditionOut.cc[static_cast<std::size_t> (i)];

        // Panic (all notes off and the like): on the instance's channel and on every channel a track has of its own.
        unsigned sent = 1u << (channel - 1);
        added += midi.addEvent (juce::MidiMessage::controllerEvent (channel, cc.controller, cc.value), cc.offset);

        for (int v = 0, rows = pattern.getNumRows(); v < rows; ++v)
        {
            const int own = pattern.getVoiceChannel (v);

            if ((sent & (1u << (own - 1))) == 0)
            {
                sent |= 1u << (own - 1);
                added += midi.addEvent (juce::MidiMessage::controllerEvent (own, cc.controller, cc.value), cc.offset);
            }
        }
    }

    if (added != 0)
        midiEventCount.fetch_add (added, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* TradoProcessor::createEditor()
{
#if TRADO_PROCESSOR_NO_EDITOR
    return nullptr;
#else
    return new TradoEditor (*this);
#endif
}

void TradoProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Pattern::names and drummerState hold std::string: reading or writing them from another thread while the message thread
    // writes a name or the Drummer state (Debug only; see ARQUITECTURA.md §2) would race.
    JUCE_ASSERT_MESSAGE_THREAD
    flushPadAutomation(); // hosts take undo snapshots before the timer has applied the last Pad X / Y change
    trado::state::write (pattern, drummerState, destData);
}

void TradoProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    JUCE_ASSERT_MESSAGE_THREAD
    // An invalid state leaves the pattern and the Drummer state as they were. Loading never regenerates cells.
    const bool onMessageThread = juce::MessageManager::existsAndIsCurrentThread();
    juce::String stateError;
    if (trado::state::read (pattern, drummerState, data, sizeInBytes, onMessageThread ? &stateError : nullptr))
    {
        cancelLiveStage(); // a part waiting for Pazo's patch belongs to the state that was there
        editorMemory.starter = false; // restored content is someone's work: replacing it asks first
        drummerService.resetAutomation();
        syncPadToRecipe();
        partParameters.markAllTold(); // the host re-reads every value after loading a state
    }
    else if (onMessageThread)
    {
        logDiag (diaglog::Level::warn, "state.load",
                 "rejected bytes=" + juce::String (sizeInBytes) + " reason=" + diaglog::quoteField (stateError));
    }
    else
    {
        diagStateRejections.fetch_add (1, std::memory_order_relaxed);
    }
    syncLinkObservedPart();                                        // loading a project state never broadcasts a part jump to Casal
    editorMemory.stateLoads.fetch_add (1, std::memory_order_relaxed); // the undo history no longer matches the pattern
}

// Plugin entry point
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    // A new instance starts with the last note map chosen in any instance; a saved project's state replaces it right after. Only here,
    // not in the constructor, so the tools that build a processor (the UI snapshot) never read the user's settings.
    auto* processor = new TradoProcessor();
    const auto lastMap = trado::presets::loadLastNoteMap (trado::presets::defaultLastNoteMapFile());
    const bool lastNoteMapRestoreFailed = lastMap.name.isNotEmpty()
        && ! trado::presets::applyLastNoteMap (processor->getPattern(), lastMap, trado::presets::defaultKitDirectory());
    processor->enableDiagLog (trado::presets::baseDirectory().getChildFile ("Logs").getChildFile ("trado.log"),
                              lastNoteMapRestoreFailed);

    if (const int zoom = trado::presets::loadZoom (trado::presets::defaultZoomFile()); zoom != 0) // the interface zoom of the last instance
        processor->editorMemory.zoomPercent.store (zoom);

    processor->editorMemory.presetsView = trado::presets::loadPresetsView (trado::presets::defaultPresetsViewFile()); // the Presets window as the last instance left it

    const auto window = trado::presets::loadWindowSize (trado::presets::defaultWindowSizeFile()); // the window as it was last closed
    processor->editorMemory.width.store (window.width);
    processor->editorMemory.height.store (window.height);
    processor->editorMemory.drummerView.store (trado::presets::loadDrummerView (trado::presets::defaultViewFile()));
    processor->editorMemory.keepWindowSize = true;

    if (trado::drummer::writeStarterStyle (processor->getPattern(), processor->getDrummerState()))
    {
        processor->editorMemory.starter = true;
        processor->syncPadToRecipe();
        processor->markHostParametersTold(); // the host has not read any value yet
    }

    processor->startLink (linkbox::defaultMailbox()); // publish active part changes for Casal instances with Link on

    return processor;
}
