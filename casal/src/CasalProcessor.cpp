#include "CasalProcessor.h"
#include "CasalStarter.h"
#include "CasalSynthProfiles.h"
#include "HostTrackName.h"
#include "CasalPinnedVoice.h"
#include "CasalMusicData.h"
#if ! CASAL_PROCESSOR_NO_EDITOR
 #include "CasalEditor.h"
#endif
#include "CasalSong.h"
#include "CasalSongTemplates.h"
#include "CasalState.h"

#include <cstring>

CasalProcessor::BusesProperties CasalProcessor::buses()
{
    // The MIDI FX (AU) has no audio at all.
    if (JucePlugin_IsMidiEffect != 0)
        return {};

    // FX: stereo in, stereo out. The audio is passed through untouched; the plugin only adds MIDI output.
    return BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
}

CasalProcessor::CasalProcessor()
    : AudioProcessor (buses())
{
    // Host parameters: zero-copy wrappers directly over PatternBank / Pattern atomics.
    addParameter (syncParameter = new juce::AudioParameterBool ({ "sync", 1 }, "Sync", true));
    addParameter (activePartParameter = new CasalActivePartParameter (bank, handoff, lastPlaying));
    addParameter (muteParameter = new casal::BankBoolParameter (
        bank, "mute", "Mute", false,
        [] (const casal::PatternBank& b) noexcept { return b.getMuted(); },
        [] (casal::PatternBank& b, bool on) noexcept { b.setMuted (on); }));

    addParameter (swingParameter = new casal::BankIntParameter (
        bank, "swing", "Swing", 50, 75, 50, " %",
        [] (const casal::PatternBank& b) noexcept { return b.current().getSwing(); },
        [] (casal::PatternBank& b, int v) noexcept { b.current().setSwing (v); }));

    addParameter (humanizeVelParameter = new casal::BankIntParameter (
        bank, "humanizeVel", "Humanize Velocity", 0, casal::kMaxHumanizeVelocity, 0, "",
        [] (const casal::PatternBank& b) noexcept { return b.current().getHumanizeVelocity(); },
        [] (casal::PatternBank& b, int v) noexcept { b.current().setHumanizeVelocity (v); }));

    addParameter (humanizeTimeParameter = new casal::BankIntParameter (
        bank, "humanizeTime", "Humanize Timing", 0, casal::kMaxHumanizeTime, 0, " ms",
        [] (const casal::PatternBank& b) noexcept { return b.current().getHumanizeTime(); },
        [] (casal::PatternBank& b, int v) noexcept { b.current().setHumanizeTime (v); }));

    addParameter (rateParameter = new casal::RateParameter (bank));
    addParameter (strumParameter = new casal::StrumParameter (bank));

    addParameter (transposeParameter = new casal::BankIntParameter (
        bank, "transpose", "Transpose", casal::kMinHostTranspose, casal::kMaxHostTranspose, 0, " st",
        [] (const casal::PatternBank& b) noexcept { return b.getHostTranspose(); },
        [] (casal::PatternBank& b, int v) noexcept { b.setHostTranspose (v); }));

    addParameter (padXParameter = new casal::PadAxisParameter (bank, "padX", "Generate Complexity", false));
    addParameter (padYParameter = new casal::PadAxisParameter (bank, "padY", "Generate Intensity", true));

    struct OptionalLaneParamSpec { int lane; const char* id; const char* name; };
    constexpr OptionalLaneParamSpec kOptionalLanes[] = {
        { casal::Hold,      "laneHold",      "Lane: Hold" },
        { casal::Slide,     "laneSlide",     "Lane: Slide" },
        { casal::Length,    "laneLength",    "Lane: Length" },
        { casal::Ratchet,   "laneRatchet",   "Lane: Ratchet" },
        { casal::Chance,    "laneChance",    "Lane: Chance" },
        { casal::Octave,    "laneOctave",    "Lane: Octave" },
        { casal::Transpose, "laneTranspose", "Lane: Transpose" },
        { casal::Velocity,  "laneVelocity",  "Lane: Velocity" },
        { casal::Offset,    "laneOffset",    "Lane: Offset" },
        { casal::Bend,      "laneBend",      "Lane: Pitch Bend" },
        { casal::Cc1,       "laneCc1",       "Lane: CC 1" },
        { casal::Cc2,       "laneCc2",       "Lane: CC 2" },
        { casal::Cc3,       "laneCc3",       "Lane: CC 3" },
    };
    for (const auto& spec : kOptionalLanes)
    {
        auto* p = new casal::LaneToggleParameter (bank, spec.lane, spec.id, spec.name);
        laneToggleParameters[(size_t) spec.lane] = p;
        addParameter (p);
    }

    bank.slot (0).load (casal::Pattern::newSongSnapshot());
    syncPadToRecipe();
    for (auto* p : std::initializer_list<juce::AudioProcessorParameter*> { swingParameter, humanizeVelParameter, humanizeTimeParameter,
                                                                          rateParameter, strumParameter })
        partParameters.add (p);
    for (auto* p : laneToggleParameters)
        if (p != nullptr)
            partParameters.add (p);
    // The embedded tables plus the user's data folder, parsed now (allocates), so the audio thread only reads them. A state loaded later
    // brings its own library (with those entries inside), so after this the folder only adds: opening the style or progression browser appends the files that are new.
    auto user = casal::userdata::load (casal::userdata::defaultDirectory());
    userDiscards = std::move (user.discarded);
    const auto lib = user.custom.isEmpty() ? nullptr : casal::buildLibrary (user.custom);
    setLibrary (lib != nullptr ? lib : casal::factoryLibrary());
}

CasalProcessor::~CasalProcessor()
{
    stopTimer();
    if (peerSlot >= 0)
        peerBus.vacate (peerSlot, peerToken);
}

void CasalProcessor::setLibrary (std::shared_ptr<const casal::Library> lib)
{
    if (lib == nullptr || lib == library)
        return;
    kept.push_back (lib);
    if (kept.size() > 64) // a bounded list: only a block that started before the last 63 changes could still read the oldest
        kept.erase (kept.begin());
    library = lib;
    shapes.store (&lib->shapes, std::memory_order_release);
}

void CasalProcessor::setSyncFromEditor (bool on)
{
    syncParameter->beginChangeGesture();
    syncParameter->setValueNotifyingHost (on ? 1.0f : 0.0f);
    syncParameter->endChangeGesture();
}

void CasalProcessor::setMutedFromEditor (bool on)
{
    muteParameter->setBoolNotifyingHost (on);
}

void CasalProcessor::setSwingFromEditor (int value)
{
    swingParameter->setIntNotifyingHost (value);
}

void CasalProcessor::setHumanizeVelocityFromEditor (int value)
{
    humanizeVelParameter->setIntNotifyingHost (value);
}

void CasalProcessor::setHumanizeTimingFromEditor (int value)
{
    humanizeTimeParameter->setIntNotifyingHost (value);
}

void CasalProcessor::setRateFromEditor (int rate)
{
    rateParameter->setRateNotifyingHost (rate);
}

void CasalProcessor::setStrumFromEditor (int strum)
{
    if (strum >= 0 && strum <= strumParameter->getMaxAutomatableStrum())
        strumParameter->setStrumNotifyingHost (strum);
    else
    {
        bank.current().editVoice ([strum] (casal::VoiceLock& v) { v.strum = strum; });
        // User-defined strums lie beyond the host's fixed range: report its
        // clamped value without setting it back and losing the actual selection.
        strumParameter->beginChangeGesture();
        strumParameter->sendValueChangedMessageToListeners (strumParameter->getValue());
        strumParameter->endChangeGesture();
    }
}

void CasalProcessor::setHostTransposeFromEditor (int semitones)
{
    transposeParameter->setIntNotifyingHost (semitones);
}

void CasalProcessor::setLaneOnFromEditor (int lane, bool on)
{
    if (lane >= 0 && lane < casal::kLanes && laneToggleParameters[(size_t) lane] != nullptr)
        laneToggleParameters[(size_t) lane]->setBoolNotifyingHost (on);
    else
        bank.current().setLaneOn (lane, on);
}

void CasalProcessor::beginPadHostGesture()
{
    if (padHostGestureOpen)
        return;

    padHostGestureOpen = true;
    padXParameter->beginChangeGesture();
    padYParameter->beginChangeGesture();
}

void CasalProcessor::movePadHostGesture (int x0_100, int y0_100)
{
    // A host that saves the state from inside these notifications must not regenerate the cells the editor writes itself.
    const juce::ScopedValueSetter<bool> sending (padEditorSending, true);
    const float fx = static_cast<float> (std::clamp (x0_100, 0, 100)) * 0.01f;
    const float fy = static_cast<float> (std::clamp (y0_100, 0, 100)) * 0.01f;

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

    // Editor owns manual writes (with undo): acknowledge so the processor timer does not re-apply.
    seenPadGeneration = bank.getPadGeneration();
    generatorService.resetAutomation();
}

void CasalProcessor::endPadHostGesture()
{
    if (! padHostGestureOpen)
        return;

    padHostGestureOpen = false;
    padXParameter->endChangeGesture();
    padYParameter->endChangeGesture();
    seenPadGeneration = bank.getPadGeneration();
}

void CasalProcessor::syncPadToRecipe()
{
    const int target = bank.getActive();
    lastPadSyncSlot = target;
    const auto& r = bank.recipe (target);
    if (r.has())
        bank.syncPadAtomics (r.x, r.y);
    else
        bank.syncPadAtomics (50, 50);
    seenPadGeneration = bank.getPadGeneration();
}

bool CasalProcessor::processPadAutomation (double nowSec)
{
    const int target = bank.getActive();
    const unsigned gen = bank.getPadGeneration();
    bool wrote = false;

    if (gen != seenPadGeneration)
    {
        seenPadGeneration = gen;
        lastPadSyncSlot = target;
        if (library != nullptr)
            wrote = generatorService.applyPadAutomation (bank, *library, target,
                                                         static_cast<double> (bank.getPadX()),
                                                         static_cast<double> (bank.getPadY()),
                                                         nowSec);
    }
    else if (generatorService.hasPending())
    {
        if (library != nullptr)
            wrote = generatorService.flushPending (bank, *library, nowSec);
    }
    else if (target != lastPadSyncSlot)
    {
        syncPadToRecipe();
    }

    if (wrote)
        generatorWriteCount.fetch_add (1, std::memory_order_relaxed);

    return wrote;
}

void CasalProcessor::flushPadAutomation()
{
    // Cells and recipes are only written on the message thread; a save from another thread takes the state as it is.
    if (padEditorSending || ! juce::MessageManager::existsAndIsCurrentThread())
        return;

    if (bank.getPadGeneration() == seenPadGeneration && ! generatorService.hasPending())
        return;

    generatorService.releaseRateLimit();
    processPadAutomation (juce::Time::getMillisecondCounterHiRes() * 0.001);
}

void CasalProcessor::auditionChord (int degree, int quality, int previousCell)
{
    if (library == nullptr)
        return;
    const auto& pat = bank.current();
    const auto& sh = library->shapes;
    casal::Voicing prev;
    const casal::Voicing* prevPtr = nullptr;
    if (pat.getVoiceLeading() && previousCell >= 0 && previousCell < pat.chordLength())
    {
        prev = casal::leadChain (pat, sh, previousCell);
        prevPtr = &prev;
    }
    const auto req = casal::buildChordAudition (pat, sh, degree, quality, pat.getChannel(),
                                                prevPtr, bank.getHostTranspose(), auditionStrumCounter++);
    auditionQueue.push (req);
}

void CasalProcessor::auditionNote (int midiNote)
{
    const auto& pat = bank.current();
    const auto req = casal::buildNoteAudition (midiNote + bank.getHostTranspose(), pat.getVelocity(), pat.getChannel());
    auditionQueue.push (req);
}

void CasalProcessor::stopAudition()
{
    auditionQueue.pushStop();
}

void CasalProcessor::setMidiBindPads (const casal::BindPad* pads, int count)
{
    midiBindTable.setPads (pads, count);
}

void CasalProcessor::syncMidiBindDefaults()
{
    midiBindTable.setDiatonicDefaults (bank.current().getMode());
}

void CasalProcessor::prepareToPlay (double, int)
{
    engine.reset();
    audition.prepare (auditionQueue);
    midiBind.reset();
    lastBindOn = false;
    follow.reset();
    midiTranspose.store (0, std::memory_order_relaxed);
    midiAdvance.stopAll ([] (const casal::Event&, int) {});
    recall.origin = 0;
    recall.resetStep = -1;
    recall.wasPlaying = false;
    freeClock.reset();
    lastAdvMode = casal::AdvClock;
    thruScratch.ensureSize (32 * 1024); // allocates here, so processBlock can rebuild the input without allocating
}

void CasalProcessor::releaseResources()
{
}

bool CasalProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (JucePlugin_IsMidiEffect != 0)
        return out.isDisabled() && layouts.getMainInputChannelSet().isDisabled();

    // Pass-through needs the same layout on both sides.
    return out == layouts.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void CasalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // REAL-TIME: no allocation, no locks, no I/O in this function.
    juce::ScopedNoDenormals noDenormals;
    blockCount.fetch_add (1, std::memory_order_relaxed);

    // Audio and the incoming MIDI pass through untouched; the engine only adds notes.
    casal::Transport transport;
    casal::HostBlock hostBlock;
    double beatsPerBar = 4.0;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto ppq = position->getPpqPosition())
            {
                transport.playing = position->getIsPlaying();
                transport.ppq = *ppq;
                transport.bpm = position->getBpm().orFallback (120.0);
                if (position->getBpm().hasValue())
                    hostBpm.store (transport.bpm, std::memory_order_relaxed);
                if (const auto sig = position->getTimeSignature())
                    if (sig->denominator > 0)
                        beatsPerBar = sig->numerator * 4.0 / sig->denominator;
                hostBlock.looping = position->getIsLooping();
                if (const auto loop = position->getLoopPoints())
                {
                    hostBlock.hasLoop = true;
                    hostBlock.loopStart = loop->ppqStart;
                    hostBlock.loopEnd = loop->ppqEnd;
                }
            }

    // Capture true host transport playing state before Sync/Mute clear it: audition is strictly Stop-only.
    const bool hostPlayingNow = transport.playing;
    // Sync off or Mute on: the sequencer sees a stopped transport (flushing held notes cleanly with noteOff).
    bank.setSync (syncParameter->get());
    if (! bank.getSync() || bank.getMuted())
        transport.playing = false;

    const int numSamples = buffer.getNumSamples();
    const double sampleRate = getSampleRate();
    const double ppqPerSample = sampleRate > 0.0 && transport.bpm > 0.0 ? transport.bpm / 60.0 / sampleRate : 0.0;
    const bool clocked = transport.playing && ppqPerSample > 0.0;
    const double hostPpq = transport.ppq;
    const double blockPpq = numSamples * ppqPerSample;
    hostBlock.playing = transport.playing;
    hostBlock.ppq = hostPpq;
    hostBlock.blockPpq = blockPpq;

    // Free clock mode: substitutes transport.ppq without touching CasalEngine.h.
    // Publish host loop points atomically for the UI mismatch notice.
    hostLoop.publish (hostBlock, beatsPerBar);
    const int clockMode = bank.getClockMode();
    const auto clockStep = freeClock.advance (clockMode, hostBlock);
    transport.ppq = clockStep.ppq;
    if (transportDiag.isEnabled())
        transportDiag.push ({ hostPpq, transport.ppq, hostBlock.loopStart, hostBlock.loopEnd, transport.bpm, numSamples, clockMode,
                              (uint8_t) (transport.playing ? 1 : 0), (uint8_t) (hostBlock.looping ? 1 : 0),
                              (uint8_t) (hostBlock.hasLoop ? 1 : 0), (uint8_t) clockStep.event });

    // Link: where the host is, for the message thread to place a part change in Play; and the part that was asked for, which waits for
    // its bar line in `recall` (stopped, it changes at once). In Free mode, `atPpq` (in host ppq) is translated into the engine's clock.
    lastPpq.store (hostPpq + blockPpq, std::memory_order_relaxed);
    lastBpm.store (transport.bpm, std::memory_order_relaxed);
    lastBeatsPerBar.store (beatsPerBar, std::memory_order_relaxed);
    lastPlaying.store (clocked, std::memory_order_relaxed);
    handoff.take (bank, recall, clocked, hostPpq, transport.ppq, beatsPerBar,
                  hostBlock.looping, hostBlock.hasLoop, hostBlock.loopStart, hostBlock.loopEnd);

    // Song mode: when the last bar of the part begins, the next part waits for the bar line at its end, as a ▼ would.
    // The count runs in the engine's clock (Free does not see the host loop); Link gets the bar line in host quarter notes.
    const bool songOn = bank.getSongMode() && ! (bank.getLinkOn() && bank.getFollowTrado() && linkFollowsTrado.load (std::memory_order_relaxed));
    if (songMode.beforeBlock (bank, recall, clocked, transport.ppq, blockPpq, beatsPerBar, songParts.load (std::memory_order_relaxed), songOn))
    {
        songAskPart.store (songMode.lastAskedPart(), std::memory_order_relaxed);
        songAskHostPpq.store (hostPpq + (songMode.lastAskedAt() - transport.ppq), std::memory_order_relaxed);
        songAskCount.fetch_add (1, std::memory_order_release);
    }

    // Input notes (they pass through): a note of the 12-note range asks for a pattern; the notes of the transpose range are tracked
    // by `follow`: a lone note sets the live transposition (the middle note is zero, and the last one stays) and, with Chord
    // follow on, two or more held notes are the chord. Both are read once per block.
    const bool recallOn = bank.getRecallMode() != casal::RecallOff, transposeOn = bank.getTransposeOn(), followOn = bank.getFollowOn();
    const bool bindOn = bank.getBindOn();
    casal::FollowSettings fs;
    fs.low = bank.getTransposeLow();
    fs.high = bank.getTransposeHigh();
    fs.transposeOn = transposeOn && ! bindOn;
    fs.followOn = followOn && ! bindOn;
    if (! fs.transposeOn && ! fs.followOn) // input off (or MIDI Bind): a transposition left latched goes away
        follow.reset();
    const bool capturingNow = capturing.load (std::memory_order_relaxed);
    const int recallFirst = bank.getRecallNote();
    const bool rangeOn = fs.transposeOn || fs.followOn;
    const int adv = bank.getAdvMode();
    const auto& shapesNow = *shapes.load (std::memory_order_acquire);
    const bool bindEmit = bindOn && ! hostPlayingNow && ! bank.getMuted();
    const int bindNumPads = midiBindTable.count();
    const auto isBindKey = [&] (int note)
    {
        return bindOn && ! (recallOn && note >= recallFirst && note < recallFirst + casal::kPatterns)
            && casal::padForWhiteKey (note, casal::kDefaultBindStartNote, bindNumPads) >= 0;
    };
    const auto emitToMidi = [&midi] (const casal::Event& e, int sample)
    {
        midi.addEvent (e.bend ? juce::MidiMessage::pitchWheel (e.channel, e.note)
                       : e.cc ? juce::MidiMessage::controllerEvent (e.channel, e.note, e.velocity)
                       : e.on ? juce::MidiMessage::noteOn (e.channel, e.note, (juce::uint8) e.velocity)
                              : juce::MidiMessage::noteOff (e.channel, e.note),
                       sample);
    };

    // Another way to advance: what sounded because of the old one ends now.
    if (adv != lastAdvMode)
    {
        casal::Transport stopped;
        const int closing = engine.process (bank.current(), shapesNow, stopped, sampleRate, 1, events.data());
        for (int i = 0; i < closing; ++i)
            emitToMidi (events[(size_t) i], 0);
        midiAdvance.stopAll (emitToMidi);
        recall.origin = 0;
        recall.resetStep = -1;
        lastAdvMode = adv;
    }

    // Is this note-on/off one Casal uses? Recall notes, MIDI Bind white keys, the transpose / chord follow range, and (MIDI and Reset modes) every other note.
    const auto usedNote = [&] (int note)
    {
        return (recallOn && note >= recallFirst && note < recallFirst + casal::kPatterns) || isBindKey (note)
            || (rangeOn && note >= fs.low && note <= fs.high)
            || (adv != casal::AdvClock && casal::isAdvanceNote (note, recallOn, recallFirst, rangeOn, fs.low, fs.high));
    };

    // The input notes held for the display: Chord follow, MIDI Bind, or Capture.
    const bool showHeld = fs.followOn || bindOn || capturingNow;
    uint64_t shownWords[2] = { heldInput[0].load (std::memory_order_relaxed), heldInput[1].load (std::memory_order_relaxed) };
    if (! showHeld)
        shownWords[0] = shownWords[1] = 0;

    std::array<casal::Event, casal::MidiBindState::kMaxEvents> bindEvents {};
    int nBind = 0;
    if (! bindOn && lastBindOn)
        midiBind.allNotesOff (0, bindEvents.data(), nBind, (int) bindEvents.size(), &captureQueue, capturingNow, showHeld ? shownWords : nullptr);
    else if (bindOn && ! bindEmit)
        midiBind.cutSounding (0, bindEvents.data(), nBind, (int) bindEvents.size());
    lastBindOn = bindOn;

    std::array<int, 64> advanceAt {};  // MIDI mode: the samples where an input note asks for the next step
    int advances = 0;
    bool consumed = false;
    for (const auto metadata : midi)
    {
        if (metadata.numBytes < 2)
            continue;
        const int status = metadata.data[0] & 0xf0, d1 = metadata.data[1];
        const bool noteOn = status == 0x90 && metadata.numBytes >= 3 && metadata.data[2] != 0;
        const int sampleInBlock = std::clamp (metadata.samplePosition, 0, std::max (numSamples - 1, 0));
        consumed = consumed || ((status == 0x80 || status == 0x90) && usedNote (d1));
        const bool inRecall = recallOn && d1 >= recallFirst && d1 < recallFirst + casal::kPatterns;
        if (bindOn && (status == 0x80 || status == 0x90) && isBindKey (d1))
        {
            if (noteOn)
                midiBind.handleNoteOn (d1, casal::kDefaultBindStartNote, midiBindTable, bank.current(), shapesNow,
                                       bank.getHostTranspose(), bindEmit, sampleRate, sampleInBlock,
                                       bindEvents.data(), nBind, (int) bindEvents.size(),
                                       &captureQueue, capturingNow, showHeld ? shownWords : nullptr);
            else
                midiBind.handleNoteOff (d1, casal::kDefaultBindStartNote, midiBindTable, sampleInBlock,
                                        bindEvents.data(), nBind, (int) bindEvents.size(),
                                        &captureQueue, capturingNow, showHeld ? shownWords : nullptr);
            continue;
        }
        if (showHeld && (status == 0x80 || status == 0x90) && d1 >= 0 && d1 < 128)
        {
            const bool read = capturingNow ? ! inRecall : (d1 >= fs.low && d1 <= fs.high);
            if (read)
            {
                const uint64_t bit = uint64_t (1) << (d1 & 63);
                shownWords[d1 >> 6] = noteOn ? (shownWords[d1 >> 6] | bit) : (shownWords[d1 >> 6] & ~bit);
            }
        }
        else if (showHeld && status == 0xb0 && (d1 == 123 || d1 == 120))
            shownWords[0] = shownWords[1] = 0;
        if (capturingNow && (status == 0x80 || status == 0x90) && ! inRecall)
            captureQueue.push (d1, noteOn); // the notes of the recall range pick patterns: they are not chords
        if (noteOn)
        {
            if (recallOn)
                casal::recallRequest (bank, recall, d1, transport.playing && ppqPerSample > 0.0,
                                      transport.ppq + sampleInBlock * ppqPerSample, beatsPerBar);
            if (fs.transposeOn || fs.followOn)
                follow.noteOn (d1, fs);
            if (adv != casal::AdvClock && casal::isAdvanceNote (d1, recallOn, recallFirst, rangeOn, fs.low, fs.high))
            {
                if (adv == casal::AdvMidi && advances < (int) advanceAt.size())
                    advanceAt[(size_t) advances++] = sampleInBlock;
                else if (adv == casal::AdvReset)
                    casal::resetRequest (bank, recall, transport.playing && ppqPerSample > 0.0, transport.ppq + sampleInBlock * ppqPerSample);
            }
        }
        else if (status == 0x80 || status == 0x90)
            follow.noteOff (d1, fs);
        else if (status == 0xb0 && (d1 == 123 || d1 == 120)) // All Notes Off / All Sound Off: nothing is held any more
        {
            follow.allNotesOff();
            midiBind.allNotesOff (sampleInBlock, bindEvents.data(), nBind, (int) bindEvents.size(),
                                  &captureQueue, capturingNow, showHeld ? shownWords : nullptr);
        }
    }

    if (bindEmit)
        midiBind.flushPending (numSamples, bindEvents.data(), nBind, (int) bindEvents.size());

    heldInput[0].store (shownWords[0], std::memory_order_relaxed);
    heldInput[1].store (shownWords[1], std::memory_order_relaxed);

    // The notes Casal uses are consumed, as in Trado's MIDI FX; everything else passes, in order and at its sample.
    if (consumed)
    {
        int bytes = 0;
        for (const auto metadata : midi)
        {
            const int status = metadata.numBytes >= 2 ? metadata.data[0] & 0xf0 : 0;
            const bool used = (status == 0x80 || status == 0x90) && usedNote (metadata.data[1]);
            const int cost = (int) (sizeof (juce::int32) + sizeof (juce::uint16)) + metadata.numBytes;
            if (! used && bytes + cost <= 32 * 1024) // past the reserved room the rest is dropped instead of allocating
            {
                thruScratch.addEvent (metadata.data, metadata.numBytes, metadata.samplePosition);
                bytes += cost;
            }
        }
        midi.clear();
        for (const auto metadata : thruScratch)
            midi.addEvent (metadata.data, metadata.numBytes, metadata.samplePosition);
        thruScratch.clear();
    }

    const int played = fs.transposeOn ? follow.transpose() : 0;
    midiTranspose.store (played, std::memory_order_relaxed);
    transport.transpose = played + bank.getHostTranspose(); // live transposition (MIDI + host parameter)
    transport.trackOffset = bank.getTrackOffset();
    transport.bendRange = bank.getBendRange();
    transport.slideMode = bank.getSlideMode();
    transport.portaTime = bank.getPortaTime();
    if (follow.chordActive (fs.followOn))
    {
        transport.follow = true;
        transport.followChord = follow.chord();
    }
    else if (bindOn && midiBind.chordActive())
    {
        transport.follow = true;
        transport.followChord = midiBind.chord();
    }

    // Emit MIDI Bind chord events  before sequencer so Play transitions flush noteOffs cleanly.
    for (int i = 0; i < nBind; ++i)
        emitToMidi (bindEvents[(size_t) i], bindEvents[(size_t) i].sample);

    // Stop-only MIDI audition: processed before the sequencer so a Play transition flushes sounding audition noteOffs first.
    {
        std::array<casal::Event, casal::Audition::kMaxEvents> auditionEvents {};
        const bool allowAudition = ! hostPlayingNow && ! bank.getMuted();
        const int nAud = audition.process (auditionQueue, allowAudition, sampleRate, numSamples,
                                           auditionEvents.data(), (int) auditionEvents.size());
        for (int i = 0; i < nAud; ++i)
            emitToMidi (auditionEvents[(size_t) i], auditionEvents[(size_t) i].sample);
    }

    // In MIDI mode the host clock plays nothing (a recall still changes the pattern); each input note plays the next step.
    // A part of a Pazo patch that waits: stopped, or once it no longer plays, it comes in now; playing, at the boundary where
    // a part asked for would: the end of the part in Song mode (also when a Trado leads), else the next bar line, and never later than a
    // part change already waiting. A jump back before it (a host loop) brings it in at once, as C97 does with a part.
    double patchAt = -1.0;
    if (liveStage.state() == casal::live::Stage::armed)
    {
        const int waitingSlot = liveStage.slot();
        const bool jumped = recall.wasPlaying && transport.ppq < recall.lastEnd - 0.01;
        if (liveStage.armSerial() != liveArmSeen)
        {
            liveArmSeen = liveStage.armSerial();
            liveLoopAt = casal::live::nextBarLine (transport.ppq, beatsPerBar);
        }
        if (! clocked || waitingSlot != bank.getActive() || jumped)
        {
            if (liveStage.begin()) // before anything of this block plays
                liveStage.land (bank);
        }
        else
        {
            const auto& count = songMode.count();
            patchAt = bank.getSongMode() && count.isRunning() && count.countedPart() == waitingSlot
                        ? count.endPpq (casal::songBars (bank, waitingSlot, beatsPerBar), beatsPerBar)
                        : liveLoopAt;
            if (recall.pending >= 0 && recall.pending != waitingSlot)
                patchAt = std::min (patchAt, recall.atPpq);
            patchAt = std::max (patchAt, 0.0);
        }
    }
    const auto landPatch = [this]
    {
        if (liveStage.begin())
            liveStage.land (bank);
    };
    casal::processBlockWithRecall (engine, bank, recall, shapesNow, transport, sampleRate, numSamples, events.data(), emitToMidi,
                                   adv != casal::AdvMidi, patchAt, landPatch);
    songMode.afterBlock (bank, recall, beatsPerBar); // a part that came in starts its bar count where it landed
    handoff.publish (recall); // the editor blinks the part that waits
    if (adv == casal::AdvMidi)
    {
        if (! transport.playing)
            midiAdvance.stopAll (emitToMidi);
        else
        {
            for (int i = 0; i < advances; ++i)
                midiAdvance.trigger (engine, bank.current(), shapesNow, transport, sampleRate, advanceAt[(size_t) i], events.data());
            midiAdvance.flush (numSamples, emitToMidi);
        }
    }

    const auto& pattern = bank.current();
    long long shown = -1;
    if (transport.playing)
        shown = adv == casal::AdvMidi ? midiAdvance.lastStep()
                                      : std::max (0LL, (long long) std::floor (transport.ppq * casal::stepsPerBeat (pattern.getRate())) - recall.origin);
    displayStep.store (shown, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* CasalProcessor::createEditor()
{
#if CASAL_PROCESSOR_NO_EDITOR
    return nullptr;
#else
    return new CasalEditor (*this);
#endif
}

void CasalProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    flushPadAutomation(); // hosts take undo snapshots before the timer has applied the last Pad X / Y change
    bank.setSync (syncParameter->get());
    auto snap = bank.snapshot();
    snap.active = handoff.requestedPart (snap.active); // keeps state consistent with ActivePartParameter::getValue()
    if (auto xml = casal::writeState (snap, library->custom, &library->music))
        copyXmlToBinary (*xml, destData);
}

void CasalProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    loadState (data, sizeInBytes);
    markLinkSeen(); // Link: what the mailbox holds is older than this state (accepted or not): it is not applied
    // a state the host loads (a project, a duplicated track) is what this instance plays. A host may also hand a new instance a
    // blank state (no song, nothing written) as it inserts it, before or after the join ran: that one leaves (or puts back) the join
    // pending, for 3 s from now. Only a plugin instance (startLink) joins.
    joinPending = linkFile != juce::File() && bank.getSongLink().track.empty() && casal::link::isBlank (*snapshotOnHeap (bank));
    joinStartedAt = juce::Time::getMillisecondCounter();
    linkFollowsTrado.store (false, std::memory_order_relaxed); // Song mode: a Trado leads again only once it sends something
}

void CasalProcessor::loadState (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);

    // Another version or an invalid document: rejected whole, the current state stays.
    // The library first (the patterns name their voicing, strum and passing chord by key, and the keys are looked up in it), then the bank.
    const auto custom = casal::stateLibraryText (xml.get());
    const auto lib = custom.isEmpty() ? casal::factoryLibrary() : casal::buildLibrary (custom);
    if (lib == nullptr)
        return; // the custom data is not valid: the state is rejected whole
    const auto snapshot = casal::readState (xml.get(), nullptr, &lib->music);
    if (! snapshot)
        return;

    cancelLiveStage(); // so does a part of a Pazo patch that waited
    clearStarter();
    setLibrary (lib);
    handoff.cancel(); // a part that waited belongs to the state that goes away
    bank.load (*snapshot);
    if (! snapshot->link.track.empty())
        lastHostTrackName.clear();
    else if (! lastHostTrackName.empty())
        hostTrackDirty.store (true, std::memory_order_release);
    generatorService.resetAutomation();
    syncPadToRecipe();
    resetHarmonyReference();
    stateLoads.fetch_add (1, std::memory_order_relaxed);
    partParameters.markAllTold(); // the host re-reads every value after loading a state
    *syncParameter = snapshot->sync; // the host re-reads the parameter
}

// The data part of loading one track of a song: the bank, the library, the link, the working copy and what Save song needs.
void CasalProcessor::applySong (const casal::LoadedSong& song, int track, const juce::File& file, bool keepWorking, const std::string& factoryId)
{
    using namespace casal;
    if (! keepWorking)
        songWorking.clear(); // a song loaded from elsewhere replaces the working copy
    const auto currentOwner = snapshotOnHeap (bank);
    const auto& current = *currentOwner;
    const std::unique_ptr<BankSnapshot> loadedOwner (new BankSnapshot (instanceBank (song, track)));
    auto& loaded = *loadedOwner;
    if (keepWorking && current.active < songPartCount (song))
        loaded.active = current.active; // a track change within the same song keeps its playing part
    for (auto& p : loaded.patterns) // the MIDI channel is the destination, not the song's: every part keeps the instance's
        p.channel = current.patterns[(size_t) std::clamp (current.active, 0, kPatterns - 1)].channel;
    const auto& t = song.tracks[(size_t) std::clamp (track, 0, (int) song.tracks.size() - 1)];
    loaded.sync = current.sync;           // the host's
    loaded.muted = current.muted;         // instance performance mute
    loaded.hostTranspose = current.hostTranspose; // instance performance transpose
    loaded.clockMode = current.clockMode; // Free/Host is the instance's
    loaded.trackOffset = current.trackOffset; // the latency of this synth
    loaded.recallMode = current.recallMode; // the performance settings stay the instance's
    loaded.recallNote = current.recallNote;
    loaded.transposeOn = current.transposeOn;
    loaded.followOn = current.followOn;
    loaded.transposeLow = current.transposeLow;
    loaded.transposeHigh = current.transposeHigh;
    loaded.linkOn = current.linkOn;       // Link is the instance's
    loaded.songMode = current.songMode;   // Loop | Song is the instance's; the bars are the song's
    loaded.followTrado = current.followTrado; // so is Follow Trado
    loaded.synthProfile = current.synthProfile; // and the synth profile: the song does not know the synth
    if (! t.hasSettings)                  // a song that says what changes its MIDI sets it; one that does not leaves the instance's own
    {
        loaded.advMode = current.advMode;
        loaded.bendRange = current.bendRange;
        loaded.slideMode = current.slideMode;
        loaded.portaTime = current.portaTime;
    }
    loaded.link = { file == juce::File() ? std::string() : file.getFullPathName().toStdString(), t.name, t.ownHarmony,
                    songInfoOf (song.root).name, file == juce::File() ? factoryId : std::string(), songHeaderOf (song.root) };
    if (loaded.link.name.size() > (size_t) kMaxSongPath)
        loaded.link.name.clear(); // an absurd name is not kept in the project
    for (int i = 0; i < kPatterns; ++i)
    {
        syncedChords[(size_t) i] = chordKey (loaded.patterns[(size_t) i]);
        syncedKeys[(size_t) i] = keyKey (loaded.patterns[(size_t) i]);
    }
    loaded.wantedTrack = bank.preferredTrack(); // falling to another track does not change the chosen one
    if (loaded.wantedTrack.empty())
        loaded.wantedTrack = t.name;
    const auto carried = carryPinnedVoice (current.pinnedVoice, *library, song.library); // the instance's pin outlives the song
    loaded.pinnedVoice = carried.pin;
    cancelLiveStage(); // and so does a part of a Pazo patch that waited
    clearStarter();
    setLibrary (carried.library);
    handoff.cancel(); // a part that waited belongs to the song that goes away
    bank.load (loaded);
    generatorService.resetAutomation();
    syncPadToRecipe();
    resetHarmonyReference();
    songBase = file == juce::File() ? song.root : juce::var();
    songClean = bank.snapshot(); // what the song says: the baseline of "unsaved"
    lastHostTrackName.clear();
    if (! keepWorking) // switching tracks keeps what was noticed about the file on disk: the working copy is older than any change there
    {
        syncedTime = file.existsAsFile() ? file.getLastModificationTime() : juce::Time();
        diskChanged = false;
    }
    renameFrom.clear();
}

// Unsaved work. A song is loaded when the instance has a track name; its work is unsaved when the bank differs from what was last loaded
// or saved, or when a working copy holds the edits of other tracks. Without that marker (a project just loaded) nothing is known, so the
// old rule applies: anything written asks before it is replaced.
bool CasalProcessor::hasUnsaved() const
{
    if (bank.getSongLink().track.empty())
        return false;
    if (songWorking.isNotEmpty())
        return true;
    return songClean && ! casal::sameWork (bank.snapshot(), *songClean);
}

bool CasalProcessor::needsWarning() const
{
    if (isUntouchedStarter())
        return false;
    if (! bank.getSongLink().track.empty() && songClean)
        return hasUnsaved();
    // Without a saved baseline, even an empty-looking bank can contain edited settings.
    return true;
}

bool CasalProcessor::applyStarterStyle()
{
    const auto lib = getLibrary();
    if (! lib || ! casal::starter::writeStarterStyle (bank, *lib))
        return false;
    starterActive = true;
    starterBaseline = bank.snapshot();
    syncPadToRecipe();
    return true;
}

void CasalProcessor::clearStarter() noexcept
{
    starterActive = false;
    starterBaseline = {};
}

bool CasalProcessor::isUntouchedStarter() const
{
    return starterActive && casal::starter::isUntouchedStarter (*snapshotOnHeap (bank), starterBaseline);
}

// Versions before C121 kept one heartbeat file per instance here. Once, at start: only their files, then the folder if it is empty.
static void removeLegacyPeersFolder (const juce::File& dir)
{
    if (! dir.isDirectory())
        return;
    for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFiles))
        if (const auto f = entry.getFile(); f.hasFileExtension ("json") || f.hasFileExtension ("tmp"))
            f.deleteFile();
    dir.deleteFile(); // only succeeds when empty
}

// ---- Link. Everything here runs on the message thread; the timer works with the window closed.
void CasalProcessor::startLinkWith (const juce::File& mailbox, const char* segment, bool withTimer)
{
    linkFile = mailbox;
    harmonyFile = casal::link::harmonyFileFor (mailbox);
    const auto casalDir = mailbox.getParentDirectory().getChildFile ("Casal"); // the mailbox is …/Valongo Audio/link.json
    liveDir = mailbox.getParentDirectory().getChildFile ("live");               // Pazo's exchange folder
    if (segment != nullptr && std::strlen (segment) <= linkbus::kMaxSegmentName)
        std::strcpy (peerSegment, segment);
    else
        linkbus::defaultSegmentName (peerSegment);
    removeLegacyPeersFolder (casalDir.getChildFile ("peers"));
    std::fill (std::begin (peerSeen), std::end (peerSeen), linkbus::kNeverSeen);
    diagFlagFile = casalDir.getChildFile ("transport-diag.on");
    diagLogFile = casalDir.getChildFile ("transport-diag.log");
    diagLastCheck = 0;
    resetHarmonyReference();
    linkSelf = juce::Uuid().toString().substring (0, 16).toStdString(); // a new one for every instance, never saved
    markLinkSeen();
    joinPending = true; // a new instance looks for a live song once the bus is open
    joinStartedAt = juce::Time::getMillisecondCounter();
    refreshPeerHeartbeat();
    if (withTimer)
        startTimer (33); // ~30 Hz: serves both Link polling and Pad XY automation
}

void CasalProcessor::markLinkSeen()
{
    if (linkFile == juce::File())
        return;
    mailboxWatch.rebase (peerBus, linkbus::Generation::mailbox); // generations first, then the files
    harmonyWatch.rebase (peerBus, linkbus::Generation::harmony);
    pullWatch.rebase (peerBus, linkbus::Generation::pull);       // a pull or push from before is not answered
    pushWatch.rebase (peerBus, linkbus::Generation::push);
    linkStamp = casal::link::stampOf (linkFile);
    if (const auto m = casal::link::readMailbox (linkFile))
        linkSeen = m->id;
    harmonyStamp = casal::link::stampOf (harmonyFile);
    if (const auto m = casal::link::readHarmonyFile (harmonyFile))
        harmonySeenId = m->id;
}

bool CasalProcessor::hostPlaying() const
{
    // Studio Pro stops calling processBlock when its transport stops: the last block's "playing" is only believed while blocks still come.
    return lastPlaying.load (std::memory_order_relaxed) && juce::Time::getMillisecondCounter() - linkBlocksAt < 250;
}

void CasalProcessor::noteBlocks()
{
    if (const auto blocks = blockCount.load (std::memory_order_relaxed); blocks != linkBlocks)
    {
        linkBlocks = blocks;
        linkBlocksAt = juce::Time::getMillisecondCounter();
    }
}

int CasalProcessor::getWaitingPart()
{
    noteBlocks();
    const int part = hostPlaying() ? handoff.waiting() : -1;
    return part == bank.getActive() ? -1 : part;
}

void CasalProcessor::settleWaitingPart()
{
    noteBlocks();
    if (! hostPlaying())
        if (const int part = handoff.waiting(); part >= 0)
            switchNow (part);
}

void CasalProcessor::switchNow (int part)
{
    handoff.cancel(); // the latest choice wins over one that still waited
    bank.setActive (part);
    syncPadToRecipe();
}

void CasalProcessor::updateTrackProperties (const TrackProperties& properties)
{
    AudioProcessor::updateTrackProperties (properties);
    const std::string nextTrack = properties.name.has_value() ? hosttrack::sanitize (*properties.name, (size_t) casal::kMaxPartName) : std::string {};
    {
        std::lock_guard<std::mutex> lock (hostTrackMutex);
        pendingHostTrackName = nextTrack;
        hostTrackDirty.store (true, std::memory_order_release);
    }
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread())
        syncPendingHostTrack();
}

void CasalProcessor::syncPendingHostTrack()
{
    if (! hostTrackDirty.exchange (false, std::memory_order_acq_rel))
        return;
    std::string nextTrack;
    {
        std::lock_guard<std::mutex> lock (hostTrackMutex);
        nextTrack = pendingHostTrackName;
    }
    if (nextTrack.empty() || ! casal::validPartName (nextTrack))
        return;
    auto link = bank.getSongLink();
    const bool isDefaultOrInherited = link.track.empty()
                                   || link.track == "Track 1"
                                   || (! lastHostTrackName.empty() && link.track == lastHostTrackName);
    if (! isDefaultOrInherited)
        return;
    if (link.track != nextTrack)
    {
        link.track = nextTrack;
        bank.setSongLink (std::move (link));
        if (bank.getWantedTrack().empty() || bank.getWantedTrack() == "Track 1"
            || (! lastHostTrackName.empty() && bank.getWantedTrack() == lastHostTrackName))
            bank.setWantedTrack (nextTrack);
    }
    lastHostTrackName = nextTrack;
}

void CasalProcessor::timerCallback()
{
    syncPendingHostTrack();
    processPadAutomation (juce::Time::getMillisecondCounterHiRes() * 0.001);
    settleWaitingPart();
    followMailbox(); // first: a song that arrives is the one its harmony is about
    followSongMode();
    followHarmony();
    sendHarmony();
    pollPeers();
    followLive();
    joinLiveSong();
    partParameters.tell (! hostPlaying()); // after everything above that may have written the part
    flushTransportDiag();
}

void CasalProcessor::refreshPeerHeartbeat()
{
    peerLastPulse = 0;
    pollPeers();
}

void CasalProcessor::pollPeers()
{
    if (peerSegment[0] == '\0' || linkSelf.empty())
        return;
    const auto nowTick = juce::Time::getMillisecondCounter();
    if (peerLastPulse != 0 && nowTick - peerLastPulse < (juce::uint32) casal::peers::kHeartbeatMs)
        return;
    peerLastPulse = nowTick;

    // Memory only: if the bus cannot be opened there is no presence, and never a fallback to disk.
    const int64_t now = linkbus::nowMs();
    if (peerBus.state() == linkbus::OpenState::closed)
        peerBus.open (peerSegment, now);
    else
        peerBus.poll (now);
    if (! peerBus.ready())
        return;
    peerBus.reap (now, peerReap);

    const auto& l = bank.getSongLink();
    if (bank.getLinkOn())
    {
        casal::peers::Peer me;
        me.id = linkSelf;
        me.song = { l.path, l.factory, l.name };
        me.track = l.track.empty() ? bank.preferredTrack() : l.track;
        me.playAs = casal::playAsOf (bank.current().getVoiceMode(), bank.current().getPitchMode (casal::PitchA));
        linkbus::Presence mine;
        if (casal::peers::presenceOf (mine, me))
        {
            liveStateOf (mine); // the part, Loop | Song, Play and editRev
            if (peerToken == 0)
                peerToken = linkbus::makeToken();
            if (peerSlot < 0)
            {
                peerSlot = peerBus.claim (peerToken, now, mine);
                if (peerSlot >= 0)
                    peerPublished = mine;
            }
            else if (std::memcmp (&peerPublished, &mine, sizeof (mine)) != 0)
            {
                const auto r = peerBus.publish (peerSlot, peerToken, mine);
                if (r == linkbus::WriteResult::ok)
                    peerPublished = mine;
                else if (r == linkbus::WriteResult::lost)
                    peerSlot = -1; // freed as dead (a long stall): claim again on the next pulse
            }
            if (peerSlot >= 0 && ! peerBus.beat (peerSlot, peerToken, now))
                peerSlot = -1;
        }
    }
    else if (peerSlot >= 0)
    {
        peerBus.vacate (peerSlot, peerToken);
        peerSlot = -1;
    }

    peerSummary = casal::peers::summarizeFor (l, readPeersFromBus(), now);
}

// a new instance, blank and with Link on, takes the song the live instances play (the most played), on a free track, and the
// majority active part of its live peers. Once, within 3 s of startLink; no echo.
void CasalProcessor::joinLiveSong()
{
    using namespace casal;
    if (! joinPending)
        return;
    if (juce::Time::getMillisecondCounter() - joinStartedAt > 3000 || peerBus.state() == linkbus::OpenState::unavailable)
    {
        joinPending = false;
        return;
    }
    if (! peerBus.ready())
        return; // still opening: try on a later tick
    joinPending = false;
    if (! bank.getLinkOn() || ! bank.getSongLink().track.empty() || ! (link::isBlank (*snapshotOnHeap (bank)) || isUntouchedStarter()))
        return;
    const auto now = linkbus::nowMs();
    const auto livePeers = readPeersFromBus();
    const auto song = peers::songToJoin (livePeers, linkSelf, now);
    if (! song)
        return;
    link::Message m;
    m.song = *song;
    const juce::ScopedValueSetter<bool> applying (linkApplying, true);
    if (! linkLoadSong (m))
        return;
    if (const auto part = peers::partToJoin (livePeers, *song, linkSelf, now, link::partCount (bank)))
        switchNow (*part);
}

int CasalProcessor::trackToTake (const casal::LoadedSong& song, const juce::File& file, const std::string& factoryId)
{
    std::vector<std::string> names;
    for (const auto& t : song.tracks)
        names.push_back (t.name);
    casal::SongLink target;
    target.path = file == juce::File() ? std::string() : file.getFullPathName().toStdString();
    target.factory = file == juce::File() ? factoryId : std::string();
    const auto taken = bank.getLinkOn() ? casal::peers::liveTracksFor (target, readPeersFromBus(), linkbus::nowMs(), casal::peers::kTtlMs, linkSelf)
                                        : std::set<std::string>();
    return std::max (0, casal::peers::trackToTake (names, taken, bank.preferredTrack()));
}

std::vector<casal::peers::Peer> CasalProcessor::readPeersFromBus()
{
    std::vector<casal::peers::Peer> out;
    if (! peerBus.ready())
        return out;
    for (int i = 0; i < linkbus::kSlots; ++i)
    {
        if (peerBus.ownerOf (i) == 0)
        {
            peerSeen[i] = linkbus::kNeverSeen;
            continue;
        }
        if (peerBus.read (i, peerSeen[i], peerCopy[i]) == linkbus::ReadResult::unavailable)
            continue;
        if (peerSeen[i] == linkbus::kNeverSeen) // busy on every attempt and never read: skip it this tick
            continue;
        if (auto p = casal::peers::peerFromPresence (peerCopy[i], peerBus.heartbeatOf (i)))
            out.push_back (std::move (*p));
    }
    return out;
}

void CasalProcessor::flushTransportDiag()
{
    if (diagFlagFile == juce::File())
        return;
    const auto now = juce::Time::getMillisecondCounter();
    if (diagLastCheck == 0 || now - diagLastCheck >= 1000)
    {
        diagLastCheck = now;
        const bool on = diagFlagFile.existsAsFile();
        transportDiag.setEnabled (on);
        if (! on)
        {
            transportDiag.clear();
            return;
        }
    }
    if (! transportDiag.isEnabled())
        return;
    casal::TransportDiagSample s;
    juce::String out;
    while (transportDiag.pop (s))
    {
        out << juce::String (s.hostPpq, 4) << "\t"
            << juce::String (s.effectivePpq, 4) << "\t"
            << (int) s.playing << "\t"
            << (int) s.looping << "\t"
            << (int) s.hasLoop << "\t"
            << juce::String (s.loopStart, 4) << "\t"
            << juce::String (s.loopEnd, 4) << "\t"
            << s.numSamples << "\t"
            << juce::String (s.bpm, 2) << "\t"
            << s.clockMode << "\t"
            << (int) s.event << "\n";
    }
    if (out.isEmpty())
        return;
    if (diagLogFile.existsAsFile() && diagLogFile.getSize() > 4 * 1024 * 1024)
        return; // bounded log size in case the flag file is left behind
    if (! diagLogFile.existsAsFile())
    {
        diagLogFile.getParentDirectory().createDirectory();
        diagLogFile.appendText ("hostPpq\teffectivePpq\tplaying\tlooping\thasLoop\tloopStart\tloopEnd\tnumSamples\tbpm\tclockMode\tevent\n");
    }
    diagLogFile.appendText (out);
}

void CasalProcessor::followMailbox()
{
    using namespace casal;
    // With the bus  the mailbox is read only when its generation changes: two memory loads, no stat(). Without the bus (or on
    // the tick that first sees it) the old check applies: its date and size.
    const auto poll = mailboxWatch.poll (peerBus, linkbus::Generation::mailbox);
    if (poll == linkbus::GenerationWatch::Poll::unchanged)
        return;
    if (poll == linkbus::GenerationWatch::Poll::noBus)
    {
        const auto stamp = link::stampOf (linkFile);
        if (stamp == linkStamp)
            return;
        linkStamp = stamp;
    }
    const auto m = link::readMailbox (linkFile);
    if (! m)
        return;
    const link::Instance me { bank.getLinkOn(), bank.getFollowTrado(), linkSelf, linkSeen, bank.getSongLink(),
                              bank.getSongLink().track.empty() && (link::isBlank (*snapshotOnHeap (bank)) || isUntouchedStarter()), link::partCount (bank) };
    linkSeen = m->id;
    if (bank.getLinkOn() && bank.getFollowTrado() && m->source == link::Source::trado && m->id != me.lastSeen)
        linkFollowsTrado.store (true, std::memory_order_relaxed); // with Link, Trado leads; Song mode does not advance by itself
    const auto verdict = link::decide (*m, me);
    if (verdict == link::Verdict::ignore)
        return;
    const juce::ScopedValueSetter<bool> applying (linkApplying, true); // nothing done while applying is published (no echo)
    if (verdict == link::Verdict::song && ! linkLoadSong (*m))
        return;
    if (m->part < link::partCount (bank)) // a song that has no such part stays on the part it loaded with
        linkGoToPart (m->part, m->atPpq);
}

// ---- Live harmony: the names, keys and chords the instances with the same song share as they are edited.
void CasalProcessor::resetHarmonyReference()
{
    harmonyReference = harmonyLast = casal::link::commonOf (bank);
    harmonyArmed = true;
    receivedHarmony = {};
}

void CasalProcessor::followHarmony()
{
    using namespace casal;
    const auto poll = harmonyWatch.poll (peerBus, linkbus::Generation::harmony); // as followMailbox
    if (poll == linkbus::GenerationWatch::Poll::unchanged)
        return;
    if (poll == linkbus::GenerationWatch::Poll::noBus)
    {
        const auto stamp = link::stampOf (harmonyFile);
        if (stamp == harmonyStamp)
            return;
        harmonyStamp = stamp;
    }
    const auto m = link::readHarmonyFile (harmonyFile);
    if (! m || m->id == harmonySeenId)
        return;
    harmonySeenId = m->id;
    const auto& l = bank.getSongLink();
    if (! bank.getLinkOn() || m->from == linkSelf || ! link::sameSong (m->song, l))
        return;
    const auto in = link::readIncoming (*m, library, l.ownHarmony);
    if (! in || ! in->mask.any())
        return;
    setLibrary (in->library); // before the chords that name a quality it brought
    link::applyIncoming (bank, *in);
    link::takeFields (harmonyReference, link::commonOf (bank), in->mask); // what came is not an edit of this instance
    for (size_t i = 0; i < (size_t) kPatterns; ++i)
        receivedHarmony.part[i] = (uint8_t) (receivedHarmony.part[i] | in->mask.part[i]);
}

// Compares what the bank shares with the reference, so any way of editing counts (and it works with the window closed).
void CasalProcessor::sendHarmony()
{
    using namespace casal;
    if (! canPublishLink()) // Link off or no song others can name: what changes now is never sent later
    {
        // Idle: nothing is copied per tick. What the bank holds when publishing starts again becomes the reference below.
        harmonyArmed = false;
        return;
    }
    if (! harmonyArmed) // first tick able to publish: what the bank has now is not an edit to send
    {
        harmonyReference = harmonyLast = casal::link::commonOf (bank);
        harmonyArmed = true;
    }
    const auto now = link::commonOf (bank);
    const bool own = bank.getSongLink().ownHarmony;
    if (own)
        for (size_t i = 0; i < (size_t) kPatterns; ++i)
            harmonyReference[i].chord = now[i].chord; // turning Own harmony off sends nothing by itself
    const auto changed = link::changedFields (harmonyReference, now, own);
    const auto time = juce::Time::getMillisecondCounter();
    if (! (now == harmonyLast))
    {
        harmonyLast = now;
        harmonyStillSince = time;
        return;
    }
    if (! changed.any() || time - harmonyStillSince < (juce::uint32) link::kHarmonyQuietMs)
        return;
    auto m = link::harmonyMessage (changed, bank, *library);
    const auto& l = bank.getSongLink();
    m.from = linkSelf;
    m.id = linkSelf + ":" + std::to_string (++linkCount);
    m.song = { l.path, l.factory, l.name };
    if (link::writeHarmonyFile (harmonyFile, m))
    {
        harmonySeenId = m.id;
        peerBus.announce (linkbus::Generation::harmony, linkbus::nowMs()); // after the rename: the others read the file now
    }
    link::takeFields (harmonyReference, now, changed);
}

// The song a message names, in this instance's track (the same name, else the same position): the data part of a load, as by hand.
bool CasalProcessor::linkLoadSong (const casal::link::Message& m)
{
    using namespace casal;
    std::optional<LoadedSong> song;
    juce::File file;
    if (! m.song.path.empty())
    {
        const auto path = juce::String::fromUTF8 (m.song.path.c_str());
        if (! juce::File::isAbsolutePath (path))
            return false;
        file = juce::File (path);
        if (! file.existsAsFile() || file.getSize() > 4 * 1024 * 1024)
            return false;
        song = readSongFile (file.loadFileAsString());
    }
    else
        for (const auto& t : factorySongTemplates())
            if (t.id == m.song.factory)
            {
                song = readSongFile (t.text);
                break;
            }
    if (! song || song->tracks.empty())
        return false;
    std::vector<std::string> names;
    for (const auto& t : song->tracks)
        names.push_back (t.name);
    const bool blankJoin = bank.getSongLink().track.empty() && link::isBlank (*snapshotOnHeap (bank));
    SongLink targetSong;
    targetSong.path = m.song.path;
    targetSong.factory = m.song.factory;
    targetSong.name = m.song.name;
    const auto live = peers::liveTracksFor (targetSong, readPeersFromBus(), linkbus::nowMs());
    const int track = peers::pickFreeTrack (names, live, bank.preferredTrack(), currentTrackPosition(), blankJoin);
    if (track < 0)
        return false;
    applySong (*song, track, file, false, file == juce::File() ? m.song.factory : std::string());
    refreshPeerHeartbeat();
    stateLoads.fetch_add (1, std::memory_order_relaxed); // an open editor forgets its undo history, as after a state the host loads
    return true;
}

int CasalProcessor::currentTrackPosition() const
{
    using namespace casal;
    const auto& l = bank.getSongLink();
    juce::String text;
    if (const auto path = juce::String::fromUTF8 (l.path.c_str()); path.isNotEmpty())
    {
        if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
            text = juce::File (path).loadFileAsString();
    }
    else if (! l.factory.empty())
    {
        for (const auto& t : factorySongTemplates())
            if (t.id == l.factory)
                text = t.text;
    }
    else if (! songBase.isVoid())
        text = juce::JSON::toString (songBase, true);
    const auto song = text.isEmpty() ? std::nullopt : readSongFile (text);
    return song ? song->trackIndex (renameFrom.empty() ? l.track : renameFrom) : -1; // a track renamed since the last save has its old name there
}

// Song mode, message thread: how many parts the song has (what Link counts), Link off forgets the Trado that led, and a
// part Song mode asked for goes out by Link like a change of part by the user, at the bar line where it comes in.
void CasalProcessor::followSongMode()
{
    songParts.store (casal::link::partCount (bank), std::memory_order_relaxed);
    if (! bank.getLinkOn() || ! bank.getFollowTrado()) // cutting the tie hands the structure back to this instance
        linkFollowsTrado.store (false, std::memory_order_relaxed);
    const unsigned asked = songAskCount.load (std::memory_order_acquire);
    if (asked == songAskSeen)
        return;
    songAskSeen = asked;
    if (bank.getSongMode() && ! isFollowingTrado() && hostPlaying())
        publishLink (songAskPart.load (std::memory_order_relaxed), songAskHostPpq.load (std::memory_order_relaxed));
}

// A part a message asks for (or the user, with Link on): in Play it waits for its bar line in processBlock; stopped, at once.
void CasalProcessor::linkGoToPart (int part, std::optional<double> atPpq)
{
    if (atPpq && hostPlaying())
        handoff.ask (part, *atPpq);
    else
        switchNow (part);
}

bool CasalProcessor::canPublishLink() const
{
    const auto& l = bank.getSongLink();
    return linkFile != juce::File() && ! linkApplying && bank.getLinkOn() && (! l.path.empty() || ! l.factory.empty());
}

void CasalProcessor::publishLink (int part, std::optional<double> atPpq, bool includeSong)
{
    if (linkFile == juce::File() || linkApplying || ! bank.getLinkOn())
        return;
    const auto& l = bank.getSongLink();
    casal::link::Message m;
    m.from = linkSelf;
    m.id = linkSelf + ":" + std::to_string (++linkCount);
    if (includeSong)
        m.song = { l.path, l.factory, l.name };
    m.part = part;
    m.atPpq = atPpq;
    if (casal::link::writeMailbox (linkFile, m))
    {
        linkSeen = m.id;
        peerBus.announce (linkbus::Generation::mailbox, linkbus::nowMs()); // after the rename
    }
}

void CasalProcessor::linkSongLoaded()
{
    if (canPublishLink())
        publishLink (bank.getActive(), std::nullopt, true);
}

void CasalProcessor::selectPart (int part)
{
    part = std::clamp (part, 0, casal::kPatterns - 1);
    if (linkFile != juce::File() && ! linkApplying && bank.getLinkOn() && hostPlaying())
    {
        // With Link on and in Play, this instance too waits for the bar line it sends to the others.
        const double at = casal::link::barLineAhead (lastPpq.load (std::memory_order_relaxed), lastBpm.load (std::memory_order_relaxed),
                                                     lastBeatsPerBar.load (std::memory_order_relaxed));
        linkGoToPart (part, at);
        publishLink (part, at);
        activePartParameter->notifyFromEditor (part);
        return;
    }
    switchNow (part);
    publishLink (part, std::nullopt);
    activePartParameter->notifyFromEditor (part);
}

void CasalProcessor::onStructuralPartChange()
{
    handoff.cancel();
    generatorService.resetAutomation();
    syncPadToRecipe();
    resetHarmonyReference();
    if (activePartParameter != nullptr)
        activePartParameter->notifyFromEditor (bank.getActive());
}

// ---- Pazo's live Pull/Push. Message thread; the timer runs it with the window closed too.

juce::var CasalProcessor::factorySongRoot() const
{
    if (const auto& id = bank.getSongLink().factory; ! id.empty())
        for (const auto& t : casal::factorySongTemplates())
            if (t.id == id)
                if (const auto song = casal::readSongFile (t.text))
                    return song->root;
    return songBase;
}

juce::String CasalProcessor::songBaseText() const
{
    if (songWorking.isNotEmpty()) // the song as this session has it (the edits of every track), before what is on disk
        return songWorking;
    if (const auto& path = bank.getSongLink().path; ! path.empty())
        if (const juce::File f (juce::String::fromUTF8 (path.c_str())); f.existsAsFile())
            return f.loadFileAsString();
    const auto base = factorySongRoot();
    return base.isVoid() ? juce::String() : juce::JSON::toString (base, true);
}

juce::var CasalProcessor::keptSongRoot() const
{
    const auto& l = bank.getSongLink();
    return l.name.empty() && l.header.empty() ? juce::var() : casal::songRootNamed (l.name, l.header);
}

juce::var CasalProcessor::songRootToWrite() const
{
    const auto base = juce::JSON::parse (songBaseText());
    return base.isVoid() ? keptSongRoot() : base;
}

casal::BankSnapshot CasalProcessor::effectiveBank() const
{
    auto b = bank.snapshot();
    if (liveStage.isArmed() && liveWaiting.slot >= 0)
    {
        const auto i = (size_t) liveWaiting.slot;
        b.patterns[i] = liveWaiting.next;
        b.names[i] = liveWaiting.name;
        b.recipes[i] = liveWaiting.recipe;
        b.bars[i] = liveWaiting.bars;
    }
    return b;
}

// The song as `songForExport` writes it (the editor's): the base with this track written in, the part that waits already as it will be.
juce::String CasalProcessor::liveSongText() const
{
    auto link = bank.getSongLink();
    if (link.track.empty())
        link.track = "Track 1";
    return casal::writeSongFile (songRootToWrite(), link.track, link.ownHarmony, effectiveBank(), *library, syncedChords, syncedKeys, renameFrom);
}

void CasalProcessor::fillTracked (casal::live::Tracked& t) const
{
    const auto b = effectiveBank();
    t.patterns = b.patterns;
    t.names = b.names;
    t.recipes = b.recipes;
    t.bars = b.bars;
    t.voiceLock = b.voiceLock.pack();
    t.link = b.link;
    t.library = library.get();
    t.working = songWorking.hashCode64();
}

void CasalProcessor::refreshEditRev()
{
    fillTracked (trackedNow);
    if (trackedKnown && trackedNow == trackedSeen)
        return;
    std::swap (trackedSeen, trackedNow);
    if (trackedKnown)
        ++editRev;
    trackedKnown = true;
}

void CasalProcessor::liveStateOf (linkbus::Presence& p) const
{
    linkbus::setLiveState (p, bank.getActive(), bank.getSongMode(), hostPlaying(), editRev);
}

// The live fields between heartbeats: Pazo's `list` reads editRev to see an edit made after its pull.
void CasalProcessor::publishLiveState()
{
    if (peerSlot < 0 || ! peerBus.ready())
        return;
    auto mine = peerPublished;
    liveStateOf (mine);
    if (std::memcmp (&mine, &peerPublished, sizeof (mine)) == 0)
        return;
    const auto r = peerBus.publish (peerSlot, peerToken, mine);
    if (r == linkbus::WriteResult::ok)
        peerPublished = mine;
    else if (r == linkbus::WriteResult::lost)
        peerSlot = -1;
}

void CasalProcessor::setNotice (const juce::String& parts, int state)
{
    liveNotice.parts = parts;
    liveNotice.state = state;
    ++liveNotice.serial;
}

void CasalProcessor::dismissLiveNotice()
{
    if (liveNotice.state == casal::live::Notice::none)
        return;
    liveNotice.state = casal::live::Notice::none;
    ++liveNotice.serial;
}

// What goes with the waiting part once it plays: its name, recipe and bars. Not an edit (editRev already counted the patch).
void CasalProcessor::landWaiting()
{
    if (liveWaiting.slot < 0)
        return;
    const int i = liveWaiting.slot;
    bank.setPartName (i, liveWaiting.name);
    bank.setRecipe (i, liveWaiting.recipe);
    bank.setPartBars (i, liveWaiting.bars);
    liveWaiting.slot = -1;
    if (i == bank.getActive())
        syncPadToRecipe();
    resetHarmonyReference(); // the chords that came in are not an edit to send by Link
    ++livePatchWrites;
}

void CasalProcessor::cancelLiveStage()
{
    if (liveStage.cancel (bank) == casal::live::Stage::applied)
        landWaiting(); // it landed just before: keep what goes with it
    liveWaiting.slot = -1;
}

void CasalProcessor::followLiveStage()
{
    using casal::live::Stage;
    if (liveStage.state() == Stage::armed)
    {
        noteBlocks();
        const int i = liveWaiting.slot;
        if (i >= 0 && bank.slot (i).snapshot() != liveStage.before())
        {
            // The user edited the waiting part: the patch for it goes (the user wins); the audio thread may have landed it meanwhile.
            if (liveStage.begin())
                liveStage.drop (bank);
        }
        else if (! hostPlaying() && liveStage.begin())
            liveStage.land (bank); // stopped (Studio Pro stops calling processBlock): it comes in now
    }
    const int done = liveStage.take();
    if (done == Stage::applied)
    {
        landWaiting();
        if (liveNotice.state == casal::live::Notice::waiting)
            setNotice (liveNotice.parts, casal::live::Notice::applied);
    }
    else if (done == Stage::edited)
    {
        // Said in the next snapshot (Pazo offers to apply it again) and in the notice; no acknowledgement outside a push.
        auto* o = new juce::DynamicObject();
        o->setProperty ("gen", liveWaiting.gen);
        o->setProperty ("parts", juce::Array<juce::var> { juce::var (liveWaiting.label) });
        o->setProperty ("reason", "user_edit");
        lastPatchCancelled = juce::var (o);
        setNotice (liveWaiting.label, casal::live::Notice::cancelled);
        liveWaiting.slot = -1;
        ++livePatchWrites;
    }
}

void CasalProcessor::followLive()
{
    if (liveDir == juce::File() || linkSelf.empty())
        return;
    followLiveStage();
    const auto pull = pullWatch.poll (peerBus, linkbus::Generation::pull);
    const auto push = pushWatch.poll (peerBus, linkbus::Generation::push);
    if (peerSlot < 0) // no presence (Link off, or no bus): pazo-link does not list this instance, so it waits for nothing from it
        return;
    if (++editRevTick >= 8 || ! trackedKnown) // ~4 times a second, and before every pull and push
    {
        editRevTick = 0;
        refreshEditRev();
    }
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
    publishLiveState();
}

void CasalProcessor::writeLiveSnapshot()
{
    casal::live::SnapshotInfo info;
    info.id = linkSelf;
    info.kind = "casal";
    info.gen = (juce::int64) peerBus.generation (linkbus::Generation::pull);
    info.editRev = editRev;
    const auto& link = bank.getSongLink();
    info.track = link.track.empty() ? std::string ("Track 1") : link.track;
    info.songName = link.name;
    info.activePart = bank.getActive();
    info.songMode = bank.getSongMode();
    info.playing = hostPlaying();
    info.synthProfile = bank.getSynthProfile();
    const auto payload = juce::JSON::parse (liveSongText());
    if (casal::live::writeAtomically (casal::live::snapshotFile (liveDir, linkSelf), casal::live::snapshotJson (info, payload, lastPatchCancelled)))
        lastPatchCancelled = juce::var(); // said once
}

void CasalProcessor::takeLivePatch()
{
    const auto file = casal::live::patchFile (liveDir, linkSelf);
    if (! file.existsAsFile())
        return; // this push is not for this instance
    const auto text = file.loadFileAsString();
    file.deleteFile();
    const auto gen = (juce::int64) peerBus.generation (linkbus::Generation::push);
    const auto ack = [&] (const juce::String& json) { casal::live::writeAtomically (casal::live::ackFile (liveDir, linkSelf), json); };

    juce::String why;
    const auto patch = casal::live::readPatch (text, linkSelf, why);
    if (! patch)
        return ack (casal::live::ackJson (linkSelf, "error", gen, std::nullopt, (juce::int64) editRev, why));
    if (patch->editRev != (juce::int64) editRev) // edited since Pazo's pull: nothing is overwritten, Pazo asks in its chat
        return ack (casal::live::ackJson (linkSelf, "conflict", gen, std::nullopt, (juce::int64) editRev));
    const auto song = casal::readSongFile (juce::JSON::toString (patch->payload), &why);
    if (! song)
        return ack (casal::live::ackJson (linkSelf, "error", gen, std::nullopt, (juce::int64) editRev, why));
    const auto& link = bank.getSongLink();
    const std::string currentTrack = link.track.empty() ? std::string ("Track 1") : link.track;
    int track = song->trackIndex (currentTrack);
    if (track < 0 && song->tracks.size() == 1)
        track = 0;
    if (track < 0)
        return ack (casal::live::ackJson (linkSelf, "error", gen, std::nullopt, (juce::int64) editRev, "the patch has no track of this instance"));
    std::optional<std::string> resolvedProfile;
    std::optional<casal::synth::Table> synthTable;
    if (patch->synthProfile)
    {
        const auto wanted = juce::String::fromUTF8 (patch->synthProfile->c_str()).trim();
        if (wanted.isEmpty() || wanted.equalsIgnoreCase ("generic"))
        {
            resolvedProfile = std::string();
        }
        else
        {
            synthTable = casal::synth::loadTable (casal::synth::defaultDirectory());
            for (const auto& p : synthTable->profiles)
            {
                if (juce::String::fromUTF8 (p.id.c_str()).equalsIgnoreCase (wanted)
                    || juce::String::fromUTF8 (p.name.c_str()).equalsIgnoreCase (wanted))
                {
                    resolvedProfile = p.id;
                    break;
                }
            }
            if (! resolvedProfile)
                return ack (casal::live::ackJson (linkSelf, "error", gen, std::nullopt, (juce::int64) editRev,
                                                  "unknown synth profile: " + wanted));
        }
    }
    const auto status = applyLivePatch (*song, track, gen, patch->songMode, resolvedProfile, synthTable ? &*synthTable : nullptr);
    ack (casal::live::ackJson (linkSelf, status, gen, (juce::int64) editRev));
}

// The patch, a whole.casalsong, on this instance's track: the parts that do not play change now and the playing one at its
// boundary (stopped, now); one change of the state (editRev + 1, and one undo step in each part it changed, as the editor sees it).
// The song becomes the working copy (unsaved: the file on disk is not touched). Returns "applied" or "queued".
juce::String CasalProcessor::applyLivePatch (const casal::LoadedSong& song, int track, juce::int64 gen,
                                             std::optional<bool> songMode,
                                             const std::optional<std::string>& synthProfile,
                                             const void* synthTablePtr)
{
    using namespace casal;
    cancelLiveStage(); // a part that still waited for an earlier patch: this one was checked against the same editRev and replaces it
    clearStarter();
    const auto currentOwner = snapshotOnHeap (bank);
    const auto& current = *currentOwner;
    const std::unique_ptr<BankSnapshot> targetOwner (new BankSnapshot (instanceBank (song, track)));
    auto& target = *targetOwner;
    for (auto& p : target.patterns) // the MIDI channel is the destination, the instance's (as applySong)
        p.channel = current.patterns[(size_t) std::clamp (current.active, 0, kPatterns - 1)].channel;

    // Tables that sound different (a custom voicing, quality, strum or passing chord changed): the indices the playing part reads could
    // mean something else, so the whole patch comes in now, as a song does (provisional, C136).
    bool sameSound = true;
    if (song.library != nullptr && song.library->custom != library->custom)
    {
        const auto carried = carryPinnedVoice (bank.pinnedVoice(), *library, song.library);
        sameSound = std::memcmp (&carried.library->shapes, &library->shapes, sizeof (ChordShapes)) == 0;
        setLibrary (carried.library);
        bank.setPinnedVoice (carried.pin);
    }

    const int playing = bank.getActive();
    const int parts = songPartCount (song);
    const bool removedPlaying = playing >= parts;
    if (removedPlaying)
        switchNow (parts - 1); // the removed part has no boundary to wait for; Trado also falls back to the last surviving part
    const bool wait = sameSound && ! removedPlaying && hostPlaying();
    juce::StringArray changed;
    for (int i = 0; i < kPatterns; ++i)
    {
        const auto u = (size_t) i;
        const bool notes = target.patterns[u] != current.patterns[u];
        if (! notes && target.names[u] == current.names[u] && target.recipes[u] == current.recipes[u] && target.bars[u] == current.bars[u])
            continue;
        const auto label = live::partLabel (target.names[u], i);
        if (i == playing && wait && notes)
        {
            bank.slot (i).prepare (target.patterns[u]);
            liveWaiting = { i, target.patterns[u], target.names[u], target.recipes[u], target.bars[u], gen, label };
            liveStage.arm (i, current.patterns[u]);
            changed.add (label);
            continue;
        }
        if (notes)
            bank.slot (i).load (target.patterns[u]);
        bank.setPartName (i, target.names[u]);
        bank.setRecipe (i, target.recipes[u]);
        bank.setPartBars (i, target.bars[u]);
        changed.add (label);
    }
    bank.setVoiceLock (target.voiceLock);
    const std::string prevTrack = current.link.track.empty() ? std::string ("Track 1") : current.link.track;
    const std::string& nextTrack = song.tracks[(size_t) std::clamp (track, 0, (int) song.tracks.size() - 1)].name;
    auto updatedLink = bank.getSongLink();
    if (! nextTrack.empty() && casal::validPartName (nextTrack) && nextTrack != prevTrack)
    {
        const bool hasBackingSong = ! updatedLink.path.empty() || ! updatedLink.factory.empty();
        if (hasBackingSong)
        {
            if (renameFrom.empty())
                renameFrom = prevTrack;
            else if (renameFrom == nextTrack)
                renameFrom.clear();
        }
        updatedLink.track = nextTrack;
        if (bank.getWantedTrack().empty() || bank.getWantedTrack() == prevTrack)
            bank.setWantedTrack (nextTrack);
        lastHostTrackName.clear();
        changed.add ("Track " + juce::String::fromUTF8 (nextTrack.c_str()));
    }
    // The project keeps the song's name and header in the link; the working copy, which also has them, is not saved.
    auto songName = songInfoOf (song.root).name;
    if (songName.size() > (size_t) kMaxSongPath)
        songName.clear();
    // A song of another name is another song: the file (or factory song) of the previous one is not its own, so Save asks for a new
    // one instead of writing over it. Compared with what the pull said.
    if (songName != songInfoOf (songRootToWrite()).name
        && (! updatedLink.path.empty() || ! updatedLink.factory.empty()))
    {
        updatedLink.path.clear();
        updatedLink.factory.clear();
        renameFrom.clear();
    }
    if (songName != updatedLink.name)
    {
        updatedLink.name = songName;
        if (updatedLink.track.empty())
            updatedLink.track = prevTrack; // a state with a song name and no track is not valid
        changed.add ("Song name");
    }
    updatedLink.header = songHeaderOf (song.root);
    if (! updatedLink.header.empty() && updatedLink.track.empty())
        updatedLink.track = prevTrack;
    if (updatedLink.header != songHeaderOf (songRootToWrite())) // against the song it had: a project saved without header is no change
        changed.add ("Song info");
    if (! (updatedLink == bank.getSongLink()))
        bank.setSongLink (std::move (updatedLink));
    if (songMode && *songMode != bank.getSongMode())
    {
        bank.setSongMode (*songMode);
        changed.add (*songMode ? "Song mode" : "Loop mode");
    }
    if (synthProfile && *synthProfile != bank.getSynthProfile())
    {
        const casal::synth::Table emptyTable;
        const auto& table = synthTablePtr != nullptr ? *static_cast<const casal::synth::Table*> (synthTablePtr) : emptyTable;
        if (casal::synth::choose (bank, table, *synthProfile))
            changed.add ("Synth profile");
    }
    if (removedPlaying)
        songParts.store (link::partCount (bank), std::memory_order_relaxed);
    songWorking = juce::JSON::toString (song.root, true); // the other tracks too, as Pazo left them
    syncPadToRecipe();
    resetHarmonyReference(); // not an edit to send by Link: Pazo patches every instance it changes
    ++livePatchWrites;
    // One change of the state, counted here and not again when the waiting part lands.
    fillTracked (trackedSeen);
    trackedKnown = true;
    if (! changed.isEmpty())
    {
        ++editRev;
        setNotice (changed.joinIntoString (", "), liveStage.isArmed() ? live::Notice::waiting : live::Notice::applied);
    }
    return liveStage.isArmed() ? "queued" : "applied";
}

// The entry point JUCE looks for in every plugin.
void CasalProcessor::applyLastSynthChoice()
{
    casal::synth::applyLastChoice (bank, casal::synth::loadTable (casal::synth::defaultDirectory()), casal::synth::lastChoiceFile());
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    auto* processor = new CasalProcessor();
    processor->keepBrowserViews = true;
    processor->browserViews = casal::browserviews::load();
    processor->applyLastSynthChoice();
    processor->applyStarterStyle();
    processor->startLink (casal::link::defaultMailbox()); // only a plugin instance reads and writes the user's mailbox
    return processor;
}
