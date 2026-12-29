#include "Checks.h"
#include "Notes.h"

#include "CasalState.h"

namespace plugincheck
{
namespace
{
constexpr double kBarLine = 4.0;        // where Casal has to change part, in beats
constexpr double kChangeAt = 1.0;       // where Trado changes it: three beats ahead, ample time for the message to arrive
constexpr double kEnd = 8.0;
constexpr double kBarLineSlack = 0.01;  // beats: absorbs the rounding of the added block lengths around the bar line
constexpr int kToleranceTicks = 6;      // about 3 ms at 120 bpm: onsets land on whole samples
constexpr float kSecondPart = 1.0f / 31.0f;

/** `hostState` (a new Casal's) with two parts that cannot be mistaken for each other: its own first part, and the same a
    tritone up. A hosted VST3's state is the host's XML around the plug-in's own bytes. */
juce::MemoryBlock withTwoParts (const juce::MemoryBlock& hostState, int activePart)
{
    const auto host = juce::AudioProcessor::getXmlFromBinary (hostState.getData(), static_cast<int> (hostState.getSize()));
    auto* component = host != nullptr ? host->getChildByName ("IComponent") : nullptr;
    juce::MemoryBlock own;

    if (component == nullptr || ! own.fromBase64Encoding (component->getAllSubText()))
        throw std::runtime_error ("unexpected layout of Casal's hosted state");

    juce::String library; // the styles and voicings that the project carries
    auto bank = casal::readState (juce::AudioProcessor::getXmlFromBinary (own.getData(), static_cast<int> (own.getSize())).get(), &library);

    if (! bank)
        throw std::runtime_error ("Casal's state does not read back");

    bank->patterns[1] = bank->patterns[0];
    bank->patterns[1].root = (bank->patterns[0].root + 6) % 12;
    bank->active = activePart;

    own.reset();
    juce::AudioProcessor::copyXmlToBinary (*casal::writeState (*bank, library), own);
    component->deleteAllChildElements();
    component->addTextElement (own.toBase64Encoding());

    juce::MemoryBlock result;
    juce::AudioProcessor::copyXmlToBinary (*host, result);
    return result;
}

Onsets partAlone (const juce::File& casal, const juce::MemoryBlock& state, double from, double to)
{
    HostedPlugin plugin (casal);
    plugin.restore (state);
    plugin.playFrom (0.0, kEnd);
    return onsetsBetween (plugin.recordedNotes(), from, to);
}
} // namespace

void checkLink (const juce::File& tradoBundle, const juce::File& casalBundle, Report& report)
{
    const auto blank = HostedPlugin (casalBundle).save();
    const auto onFirstPart = withTwoParts (blank, 0);
    const double line = kBarLine - kBarLineSlack;
    const auto firstPart = partAlone (casalBundle, onFirstPart, 0.0, line);
    const auto secondPart = partAlone (casalBundle, withTwoParts (blank, 1), line, kEnd);

    if (firstPart.empty() || secondPart.empty())
        throw std::runtime_error ("a part of the two-part Casal project is silent");

    // Both in one process, as a host without plug-in sandboxing loads them; Link is on in a new instance.
    HostedPlugin casal (casalBundle), trado (tradoBundle);
    casal.restore (onFirstPart);
    casal.clearRecording();
    const auto processBoth = [&]
    {
        casal.processBlock();
        trado.processBlock();
    };

    casal.transport.playing = trado.transport.playing = true;

    while (casal.transport.ppq < kChangeAt)
        processBoth();

    const auto before = casal.save();
    trado.set ("Active Part", kSecondPart);
    // Casal's saved state names the part it was asked for as soon as the message arrives, before playing it. Both keep
    // playing meanwhile: the message travels on their message-thread timers.
    const bool told = waitFor ([&] { return casal.save() != before; }, processBoth);
    const double toldAt = casal.transport.ppq;

    while (casal.transport.ppq < kEnd)
        processBoth();

    const auto heard = [&] (const Onsets& expected, double from, double to, const juce::String& contract)
    {
        const auto played = onsetsBetween (casal.recordedNotes(), from, to);
        const int unmatched = unmatchedOnsets (expected, played, kToleranceTicks);
        report.check (contract, unmatched == 0, "the notes of that part on its own",
                      describeDifference (expected, played, unmatched)
                          + (told ? ", told at beat " + juce::String (toldAt, 2) : juce::String (", Casal was never told")));
    };

    heard (firstPart, 0.0, line, "Casal plays its part up to the bar line after Trado changes part");
    heard (secondPart, line, kEnd, "Casal plays Trado's new part from the bar line");
}
} // namespace plugincheck
