#include "Checks.h"
#include "HostedPlugin.h"

#include <random>

namespace plugincheck
{
namespace
{
constexpr int kVoiceNotes[] { 36, 38, 39, 42, 46, 45, 37, 49, 35, 40, 48, 63, 56, 51, 70, 47 }; // the 16 voices in Reza's note map
constexpr int kKickNote = 36;

constexpr int kHardVelocity = 120;
constexpr int kSoftVelocity = 25;
constexpr int kHitBlocks = 40;   // 0.4 s at 48 kHz: the level of a hit is measured over this
constexpr int kTailBlocks = 300; // 3 s for the tail to die before the next hit

constexpr double kSilentVoiceDb = -50.0;   // a voice below this is as good as mute in a mix
constexpr double kAudibleStepDb = 1.0;     // the smallest drop in level that is clearly heard as softer
constexpr double kRestNoiseDb = -90.0;     // near the noise floor of 16-bit audio
constexpr double kQuietKickDb = -40.0;     // the kick is one of the loudest voices: below this something is wrong
constexpr double kSameSoundDb = 0.5;       // a level difference this small is not heard between two versions

/** The level in dBFS of one hit, from a silent start. Sets `invalid` if the audio had a NaN or an infinity. */
double hitLevel (HostedPlugin& plugin, int note, int velocity, bool& invalid)
{
    plugin.clearRecording();
    plugin.sendNoteOn (note, velocity);
    plugin.processBlocks (kHitBlocks);
    const double level = plugin.rmsDecibels();
    invalid = invalid || plugin.hasInvalidAudio();
    plugin.sendNoteOff (note);
    plugin.processBlocks (kTailBlocks);
    return level;
}

void checkVoices (const juce::File& bundle, Report& report)
{
    HostedPlugin plugin (bundle);
    juce::StringArray silent;
    double quietest = 0.0, loudest = -200.0;
    int ignoreVelocity = 0;
    bool invalid = false;

    for (const int note : kVoiceNotes)
    {
        const double hard = hitLevel (plugin, note, kHardVelocity, invalid);
        const double soft = hitLevel (plugin, note, kSoftVelocity, invalid);

        if (hard < kSilentVoiceDb)
            silent.add (juce::String (note));

        quietest = juce::jmin (quietest, hard);
        loudest = juce::jmax (loudest, hard);

        if (soft >= hard - kAudibleStepDb)
            ++ignoreVelocity;
    }

    report.check ("all 16 voices sound", silent.isEmpty(), "every voice above -50 dBFS",
                  "between " + juce::String (quietest, 1) + " and " + juce::String (loudest, 1) + " dBFS, silent notes: "
                      + (silent.isEmpty() ? juce::String ("none") : silent.joinIntoString (" ")));
    report.check ("playing softly sounds softer", ignoreVelocity == 0, "every voice quieter at low velocity",
                  juce::String (ignoreVelocity) + " voices with no difference");
    report.check ("never produces invalid audio", ! invalid, "finite samples",
                  invalid ? "a NaN or an infinity" : "finite samples");

    plugin.processBlocks (1500); // 16 s: longer than any tail
    plugin.clearRecording();
    plugin.processBlocks (100);
    report.check ("is silent at rest", plugin.rmsDecibels() < kRestNoiseDb, "below -90 dBFS",
                  juce::String (plugin.rmsDecibels(), 1) + " dBFS");
}

void checkAllVoicesAtOnce (const juce::File& bundle, Report& report)
{
    HostedPlugin plugin (bundle);

    for (const int note : kVoiceNotes)
        plugin.sendNoteOn (note, 127);

    plugin.processBlocks (60); // 0.6 s: past the attack and the loudest part of every voice
    report.check ("all 16 voices at once do not clip", plugin.peakGain() <= 1.0 && ! plugin.hasInvalidAudio(),
                  "a peak of 0 dBFS at most",
                  "a peak of " + juce::String (juce::Decibels::gainToDecibels (plugin.peakGain()), 2) + " dBFS");
}

void checkSampleRates (const juce::File& bundle, Report& report)
{
    for (const double sampleRate : { 44100.0, 96000.0, 192000.0 })
    {
        HostedPlugin plugin (bundle, sampleRate, 256);
        bool invalid = false;
        const double level = hitLevel (plugin, kKickNote, kHardVelocity, invalid);
        report.check ("the kick sounds at " + juce::String (sampleRate, 0) + " Hz", level > kQuietKickDb && ! invalid,
                      "above -40 dBFS", juce::String (level, 1) + " dBFS");
    }
}

void checkPreviousVersionProject (const juce::File& bundle, const juce::File& previous, Report& report)
{
    if (previous == juce::File())
    {
        report.skip (kPreviousVersionContract, "no previous version given");
        return;
    }

    HostedPlugin old (previous);
    std::mt19937 random (3); // fixed: the same project on every run

    for (auto* parameter : old.instance().getParameters())
    {
        const auto name = parameter->getName (100);

        if (! name.startsWith ("MIDI CC") && (name.contains ("Tune") || name.contains ("Decay")))
            parameter->setValueNotifyingHost (0.3f + 0.4f * static_cast<float> (random() % 100) / 100.0f); // away from the extremes
    }

    old.deliverControls();
    HostedPlugin current (bundle);
    current.restore (old.save());
    double worst = 0.0;
    bool invalid = false;

    for (const int note : kVoiceNotes)
        worst = juce::jmax (worst, std::abs (hitLevel (old, note, 110, invalid) - hitLevel (current, note, 110, invalid)));

    report.check (kPreviousVersionContract, worst < kSameSoundDb && ! invalid, "every voice within 0.5 dB of the previous version",
                  "a largest difference of " + juce::String (worst, 2) + " dB" + (invalid ? ", with invalid audio" : ""));
}
} // namespace

void checkDrumSynth (const juce::File& bundle, const juce::File& previous, Report& report)
{
    checkVoices (bundle, report);
    checkAllVoicesAtOnce (bundle, report);
    checkSampleRates (bundle, report);
    checkPreviousVersionProject (bundle, previous, report);
}
} // namespace plugincheck
