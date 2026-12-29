#include "Checks.h"
#include "Notes.h"

#include <set>

namespace plugincheck
{
namespace
{
constexpr double kFourBars = 16.0; // beats of four bars of 4/4

// 1/40 of a beat. Timing offsets are set in milliseconds, so measured in beats they grow with the tempo.
constexpr int kTempoToleranceTicks = 24;
// About 3 ms at 120 bpm: onsets land on whole samples, and those differ with the buffer and the sample rate.
constexpr int kRoundingToleranceTicks = 6;
// One onset on a block edge may move to the other side of it: it then counts once on each side.
constexpr int kEdgeUnmatched = 2;

constexpr float kEmptyPart = 1.0f / 31.0f; // "Active Part" for the second of the 32 parts, empty in a new instance
constexpr float kFirstPart = 0.0f;
constexpr int kTradoTracks = 14;           // tracks with a Mute and a Solo of their own in a new instance

Onsets playFourBars (HostedPlugin& plugin)
{
    plugin.playFrom (0.0, kFourBars);
    return firstFourBars (plugin);
}

juce::String noneHanging() { return "no hanging notes"; }

juce::String hanging (const HostedPlugin& plugin) { return juce::String (plugin.hangingNotes()) + " hanging notes"; }

void checkPlayAndStop (const juce::File& bundle, Report& report)
{
    HostedPlugin plugin (bundle);
    plugin.playFrom (0.0, kFourBars);
    report.check ("a new instance plays when the transport starts", plugin.noteOns() > 0,
                  "notes in the first four bars", juce::String (plugin.noteOns()) + " notes");
    plugin.stop();
    report.check ("stopping leaves no note hanging", plugin.hangingNotes() == 0, noneHanging(), hanging (plugin));
}

void checkSameNotesInAnySetup (const juce::File& bundle, Report& report)
{
    HostedPlugin original (bundle);
    const auto state = original.save();
    const auto reference = playFourBars (original);

    const auto compare = [&] (HostedPlugin& plugin, const juce::String& contract, int tolerance, int allowed)
    {
        const auto played = playFourBars (plugin);
        const int unmatched = unmatchedOnsets (reference, played, tolerance);
        report.check (contract, unmatched <= allowed, "the notes it plays at 120 bpm, 48 kHz and a buffer of 512",
                      describeDifference (reference, played, unmatched));
    };

    for (const double bpm : { 60.0, 90.0, 174.0 })
    {
        HostedPlugin plugin (bundle);
        plugin.restore (state);
        plugin.transport.bpm = bpm;
        compare (plugin, "plays the same at " + juce::String (bpm, 0) + " bpm", kTempoToleranceTicks, 0);
    }

    for (const int blockSize : { 32, 441, 2048 })
    {
        HostedPlugin plugin (bundle, HostedPlugin::kSampleRate, blockSize);
        plugin.restore (state);
        compare (plugin, "plays the same with a buffer of " + juce::String (blockSize), kRoundingToleranceTicks, kEdgeUnmatched);
    }

    for (const double sampleRate : { 44100.0, 96000.0 })
    {
        HostedPlugin plugin (bundle, sampleRate);
        plugin.restore (state);
        compare (plugin, "plays the same at " + juce::String (sampleRate, 0) + " Hz", kRoundingToleranceTicks, kEdgeUnmatched);
    }
}

void checkLoopsAndJumps (const juce::File& bundle, Report& report)
{
    // Positions off the grid, so that the transport leaves while notes are sounding.
    HostedPlugin plugin (bundle);
    plugin.start (0.0);

    for (int pass = 0; pass < 4; ++pass)
    {
        plugin.play (8.0);
        plugin.transport.ppq = 0.0;
    }

    plugin.play (3.3);
    plugin.transport.ppq = 21.7; // forwards, into the middle of a bar
    plugin.play (5.0);
    plugin.transport.ppq = 2.1; // and back
    plugin.play (2.2);
    plugin.stop();
    report.check ("loops and jumps leave no note hanging", plugin.hangingNotes() == 0, noneHanging(), hanging (plugin));
}

void checkStopMidNote (const juce::File& bundle, Report& report)
{
    HostedPlugin plugin (bundle);
    constexpr int kSearchBlocks = 400; // a little over 4 s of audio: long enough to meet a sounding note
    int stopsMidNote = 0, worst = 0;

    for (const double at : { 1.0, 4.3, 9.6 })
    {
        plugin.playFrom (0.0, at);

        for (int i = 0; i < kSearchBlocks && plugin.hangingNotes() == 0; ++i)
            plugin.processBlock();

        if (plugin.hangingNotes() > 0)
            ++stopsMidNote;

        plugin.stop();
        worst = juce::jmax (worst, plugin.hangingNotes());
    }

    report.check ("stopping in the middle of a note ends it", worst == 0 && stopsMidNote == 3,
                  "3 stops with a note sounding, none left hanging",
                  juce::String (stopsMidNote) + " stops with a note sounding, " + juce::String (worst) + " left hanging");
}

void checkLoopPasses (const juce::File& bundle, Report& report)
{
    HostedPlugin plugin (bundle);
    plugin.start (0.0);
    int passes[3] {};

    for (auto& pass : passes)
    {
        plugin.clearRecording();
        plugin.play (kFourBars);
        pass = plugin.noteOns();
        plugin.transport.ppq = 0.0;
    }

    // The first pass may hold one more: the note on the downbeat that follows the loop.
    const bool steady = passes[0] > 0 && passes[1] == passes[2] && passes[0] >= passes[1] && passes[0] - passes[1] <= 1;
    report.check ("a loop neither loses nor repeats notes", steady, "the same number of notes on every pass",
                  juce::String (passes[0]) + "/" + juce::String (passes[1]) + "/" + juce::String (passes[2]) + " notes");
}

void checkTimeSignatures (const juce::File& bundle, Report& report)
{
    for (const auto& [numerator, denominator] : { std::pair<int, int> { 3, 4 }, { 7, 8 }, { 5, 4 } })
    {
        HostedPlugin plugin (bundle);
        plugin.transport.timeSigNum = numerator;
        plugin.transport.timeSigDen = denominator;
        plugin.playFrom (0.0, numerator * 4.0 / denominator * 4); // four bars
        const int played = plugin.noteOns();
        plugin.stop();
        report.check ("plays in " + juce::String (numerator) + "/" + juce::String (denominator),
                      played > 0 && plugin.hangingNotes() == 0, "notes and no hanging notes",
                      juce::String (played) + " notes, " + hanging (plugin));
    }
}

void checkSync (const juce::File& bundle, Report& report)
{
    {
        HostedPlugin plugin (bundle);
        plugin.set ("Sync", 0.0f);
        plugin.deliverControls();
        plugin.playFrom (0.0, 8.0);
        const int off = plugin.noteOns();
        plugin.set ("Sync", 1.0f);
        plugin.deliverControls();
        plugin.playFrom (0.0, 8.0);
        report.check ("Sync off silences it and Sync on brings it back", off == 0 && plugin.noteOns() > 0,
                      "no notes, then notes", juce::String (off) + " then " + juce::String (plugin.noteOns()) + " notes");
    }

    HostedPlugin plugin (bundle);
    plugin.playFrom (0.0, 3.05);
    plugin.set ("Sync", 0.0f);
    plugin.processBlocks (40); // about 0.4 s, still playing
    report.check ("turning Sync off while playing leaves no note hanging", plugin.hangingNotes() == 0, noneHanging(),
                  hanging (plugin));
}

void checkPartChanges (const juce::File& bundle, Report& report)
{
    {
        HostedPlugin plugin (bundle);
        plugin.set ("Active Part", kEmptyPart);
        plugin.deliverControls();
        plugin.playFrom (0.0, 8.0);
        const int inEmptyPart = plugin.noteOns();
        plugin.set ("Active Part", kFirstPart);
        plugin.deliverControls();
        plugin.playFrom (0.0, 8.0);
        report.check ("an empty part is silent and going back plays again", inEmptyPart == 0 && plugin.noteOns() > 0,
                      "no notes, then notes",
                      juce::String (inEmptyPart) + " then " + juce::String (plugin.noteOns()) + " notes");
    }

    HostedPlugin plugin (bundle);
    plugin.playFrom (0.0, 6.1);
    plugin.set ("Active Part", kEmptyPart);
    plugin.play (6.0);
    plugin.stop();
    report.check ("changing part while playing leaves no note hanging", plugin.hangingNotes() == 0, noneHanging(),
                  hanging (plugin));
}

void checkTradoMuteAndSolo (const juce::File& bundle, Report& report)
{
    HostedPlugin plugin (bundle);
    const auto setTracks = [&] (const juce::String& control, float value)
    {
        for (int track = 1; track <= kTradoTracks; ++track)
            plugin.set (control + " " + juce::String (track), value);
    };

    setTracks ("Mute", 1.0f);
    plugin.deliverControls();
    plugin.playFrom (0.0, kFourBars);
    report.check ("muting every track silences it", plugin.noteOns() == 0, "no notes",
                  juce::String (plugin.noteOns()) + " notes");

    setTracks ("Mute", 0.0f);
    plugin.set ("Solo 1", 1.0f);
    plugin.deliverControls();
    plugin.playFrom (0.0, kFourBars);
    std::set<int> pitches;

    for (const auto& note : plugin.recordedNotes())
        if (note.on)
            pitches.insert (note.pitch);

    report.check ("solo leaves a single instrument", pitches.size() == 1, "1 pitch",
                  juce::String (static_cast<int> (pitches.size())) + " pitches");
}

void checkCasalMuteAndTranspose (const juce::File& bundle, Report& report)
{
    {
        HostedPlugin plugin (bundle);
        plugin.set ("Mute", 1.0f);
        plugin.deliverControls();
        plugin.playFrom (0.0, kFourBars);
        report.check ("mute silences it", plugin.noteOns() == 0, "no notes", juce::String (plugin.noteOns()) + " notes");
    }

    HostedPlugin original (bundle), transposed (bundle);
    transposed.restore (original.save());
    const auto plain = playFourBars (original);
    transposed.set ("Transpose", 36.0f / 48.0f); // +12 on the -24..+24 scale
    transposed.deliverControls();
    const auto raised = playFourBars (transposed);
    bool oneOctaveUp = plain.size() == raised.size() && ! plain.empty();

    for (size_t i = 0; oneOctaveUp && i < plain.size(); ++i)
        oneOctaveUp = raised[i].pitch == plain[i].pitch + 12 && raised[i].velocity == plain[i].velocity;

    report.check ("Transpose +12 raises every note by one octave", oneOctaveUp, "the same notes, 12 semitones higher",
                  juce::String (static_cast<int> (plain.size())) + " notes, "
                      + juce::String (static_cast<int> (raised.size())) + " transposed");
}

void checkPad (const juce::File& bundle, const XyPad& pad, Report& report)
{
    {
        HostedPlugin plugin (bundle);
        plugin.setAndAwaitState ({ { pad.complexity, 0.1f }, { pad.intensity, 0.1f } });
        const auto low = playFourBars (plugin);
        plugin.stop();
        plugin.setAndAwaitState ({ { pad.complexity, 0.9f }, { pad.intensity, 0.8f } });
        const auto high = playFourBars (plugin);
        plugin.stop();
        int unmatched = unmatchedOnsets (low, high, kRoundingToleranceTicks);
        report.check ("complexity and intensity change what plays", unmatched > 0, "different notes",
                      describeDifference (low, high, unmatched));

        HostedPlugin reopened (bundle);
        reopened.restore (plugin.save());
        const float kept = reopened.parameter (pad.intensity).getValue();
        report.check ("reopening a project keeps the intensity", std::abs (kept - 0.8f) < 0.011f, // one step of the 0-100 scale
                      "0.80", juce::String (kept, 2));
        const auto again = playFourBars (reopened);
        unmatched = unmatchedOnsets (high, again, kRoundingToleranceTicks);
        report.check ("a reopened project sounds the same", unmatched == 0, "the notes heard before saving",
                      describeDifference (high, again, unmatched));
    }

    HostedPlugin plugin (bundle);
    plugin.setAndAwaitState ({ { pad.intensity, 0.05f } });
    const auto soft = playFourBars (plugin);
    plugin.stop();
    plugin.setAndAwaitState ({ { pad.intensity, 0.95f } });
    const auto hard = playFourBars (plugin);
    const int unmatched = unmatchedOnsets (soft, hard, kRoundingToleranceTicks);
    report.check ("intensity alone changes what plays", unmatched > 0, "different notes",
                  describeDifference (soft, hard, unmatched));
}

void checkManyInstances (const juce::File& bundle, const XyPad& pad, Report& report)
{
    constexpr int kCopies = 6;
    HostedPlugin original (bundle);
    original.setAndAwaitState ({ { pad.intensity, 0.8f } });
    const auto state = original.save();
    std::vector<std::unique_ptr<HostedPlugin>> copies;

    for (int i = 0; i < kCopies; ++i)
    {
        copies.push_back (std::make_unique<HostedPlugin> (bundle));
        copies.back()->restore (state);
    }

    const auto reference = playFourBars (original);
    int same = 0;

    for (auto& copy : copies)
        same += unmatchedOnsets (reference, playFourBars (*copy), 0) == 0 ? 1 : 0;

    copies.clear(); // closing them is part of what is checked
    report.check ("six copies open at once sound the same", same == kCopies, "6 copies playing the same notes",
                  juce::String (same) + " copies playing the same notes");
}

void checkPreviousVersionProject (const juce::File& bundle, const juce::File& previous, const XyPad& pad, Report& report)
{
    if (previous == juce::File())
    {
        report.skip (kPreviousVersionContract, "no previous version given");
        return;
    }

    HostedPlugin old (previous);
    old.setAndAwaitState ({ { pad.complexity, 0.8f }, { pad.intensity, 0.7f } });
    const auto state = old.save();
    const auto before = playFourBars (old);
    HostedPlugin current (bundle);
    current.restore (state);
    const auto after = playFourBars (current);
    const int unmatched = unmatchedOnsets (before, after, kRoundingToleranceTicks);
    report.check (kPreviousVersionContract, unmatched == 0 && ! before.empty(), "the notes the previous version played",
                  describeDifference (before, after, unmatched));
}
} // namespace

void checkSequencer (const juce::File& bundle, const juce::File& previous, Report& report)
{
    const auto name = bundle.getFileNameWithoutExtension();
    const bool isTrado = name == "Trado";
    const auto pad = xyPadOf (name);

    checkPlayAndStop (bundle, report);
    checkSameNotesInAnySetup (bundle, report);
    checkLoopsAndJumps (bundle, report);
    checkStopMidNote (bundle, report);
    checkLoopPasses (bundle, report);
    checkTimeSignatures (bundle, report);
    checkSync (bundle, report);
    checkPartChanges (bundle, report);

    if (isTrado)
        checkTradoMuteAndSolo (bundle, report);
    else
        checkCasalMuteAndTranspose (bundle, report);

    checkPad (bundle, pad, report);
    checkManyInstances (bundle, pad, report);
    checkPreviousVersionProject (bundle, previous, pad, report);
}
} // namespace plugincheck
