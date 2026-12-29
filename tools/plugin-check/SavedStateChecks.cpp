#include "Checks.h"
#include "HostedPlugin.h"

#include <optional>
#include <random>

namespace plugincheck
{
namespace
{
using Parameter = juce::AudioProcessorParameter;
using Readings = std::map<juce::String, juce::String>; // what the host reads, by parameter

/** Controls a project keeps. What is left out is not part of one, by design. */
bool isProjectSetting (const juce::String& name)
{
    return ! name.startsWith ("MIDI CC") // stand-ins the VST3 wrapper adds for incoming MIDI controllers
           && name != "Bypass"           // the host's own switch
           && name != "Program";         // picks a factory kit; a project keeps that kit's sound (the arrows are checked apart)
}

/** Whether a control takes part in the check that moves them all at once. */
bool movesWithTheRest (const juce::String& name, bool isSequencer)
{
    return isProjectSetting (name)
           && name != "Active Part" // the others would then be read on another part
           && name != "Sync"        // has checks of its own
           && ! (isSequencer && (name.startsWith ("Mute") || name.startsWith ("Solo"))); // silencing has its own checks
}

Readings readControls (HostedPlugin& plugin)
{
    Readings readings;

    for (auto* parameter : plugin.instance().getParameters())
        if (const auto name = parameter->getName (100); ! name.startsWith ("MIDI CC"))
            readings[juce::String (parameter->getParameterIndex()) + " " + name] = parameter->getCurrentValueAsText();

    return readings;
}

/** "name: expected -> got" for every control that differs. */
juce::StringArray differences (const Readings& expected, const Readings& got)
{
    juce::StringArray list;

    for (const auto& [key, value] : got)
        if (const auto found = expected.find (key); found == expected.end() || found->second != value)
            list.add (key + ": " + (found == expected.end() ? juce::String() : found->second) + " -> " + value);

    return list;
}

juce::String summary (const juce::StringArray& list)
{
    constexpr int kShown = 12; // enough to see the pattern without burying the report
    auto shown = list;
    shown.removeRange (kShown, shown.size());
    return juce::String (list.size()) + " differ" + (list.isEmpty() ? juce::String() : ": " + shown.joinIntoString ("; "));
}

/** Moves every control that can move with the others and returns how many did. */
int moveEveryControl (HostedPlugin& plugin, const juce::String& pluginName)
{
    const bool isSequencer = pluginName != "Reza";
    const auto xy = xyPadOf (pluginName);
    std::mt19937 random (7); // fixed: the same values on every run
    std::vector<std::pair<juce::String, float>> pad;
    std::vector<std::pair<Parameter*, float>> rest;

    for (auto* parameter : plugin.instance().getParameters())
    {
        const auto name = parameter->getName (100);

        if (! movesWithTheRest (name, isSequencer))
            continue;

        const float unusual = 0.1f + 0.8f * static_cast<float> (random() % 1000) / 1000.0f; // away from the extremes
        // The XY pad rewrites the part on the message thread: it goes first, and is waited for.
        if (isSequencer && (name == xy.complexity || name == xy.intensity))
            pad.emplace_back (name, unusual);
        else
            rest.emplace_back (parameter, unusual);
    }

    if (! pad.empty())
        plugin.setAndAwaitState (pad);

    for (const auto& [parameter, value] : rest)
        parameter->setValueNotifyingHost (value);

    plugin.deliverControls();
    return static_cast<int> (pad.size() + rest.size());
}

/** Also checks that a damaged project leaves the reopened instance alone. */
void checkControlsSurviveReopening (const juce::File& bundle, Report& report)
{
    HostedPlugin original (bundle), reopened (bundle);
    const int moved = moveEveryControl (original, bundle.getFileNameWithoutExtension());
    const auto expected = readControls (original);
    reopened.restore (original.save());
    reopened.deliverControls();
    auto different = differences (expected, readControls (reopened));
    report.check ("reopening a project keeps every control", different.isEmpty(),
                  "the " + juce::String (moved) + " controls moved before saving, unchanged", summary (different));

    const auto good = reopened.save();
    const juce::MemoryBlock junk ("this is no data", 15);
    const juce::MemoryBlock truncated (good.getData(), good.getSize() / 2);
    reopened.restore (junk);
    reopened.restore (truncated);
    reopened.deliverControls();
    different = differences (expected, readControls (reopened));
    report.check ("a damaged project neither breaks the plug-in nor erases what is there", different.isEmpty(),
                  "every control as before", summary (different));
}

/** A value the host would read differently from the current one, or nothing if there is none. */
std::optional<float> anotherValue (const Parameter& parameter)
{
    for (const float candidate : { 0.8f, 0.2f, 1.0f, 0.0f })
        if (parameter.getText (candidate, 100) != parameter.getCurrentValueAsText())
            return candidate;

    return std::nullopt;
}

// A host saves whenever it needs to, for an undo point say, often right after a control has moved and before any timer
// of the plug-in has run.
void checkControlChangedJustBeforeSaving (const juce::File& bundle, Report& report)
{
    HostedPlugin original (bundle), reopened (bundle);
    const auto untouched = original.save();
    juce::StringArray lost;
    int tried = 0;

    for (auto* parameter : original.instance().getParameters())
    {
        const auto name = parameter->getName (100);

        if (! isProjectSetting (name))
            continue;

        original.restore (untouched);
        const auto value = anotherValue (*parameter);

        if (! value)
        {
            lost.add (name + ": no other value to set");
            continue;
        }

        const auto expected = parameter->getText (*value, 100);
        parameter->setValueNotifyingHost (*value);
        original.processBlock(); // the plug-in receives it; no message is dispatched, so none of its timers runs
        const auto saved = original.save();
        reopened.restore (saved);
        const auto got = reopened.instance().getParameters()[parameter->getParameterIndex()]->getCurrentValueAsText();
        ++tried;

        if (got != expected)
            lost.add (name + ": " + expected + " -> " + got);
    }

    report.check ("a control changed just before saving is kept", lost.isEmpty() && tried > 0,
                  "every control to read back as set", juce::String (tried) + " tried, " + summary (lost));
}

void checkKitArrowsAfterReopening (const juce::File& bundle, Report& report)
{
    HostedPlugin original (bundle), reopened (bundle);
    const int firstKit = original.instance().getCurrentProgram();
    original.set ("Program", 0.4f);
    original.deliverControls();
    const int kit = original.instance().getCurrentProgram();
    reopened.restore (original.save());
    const int shown = reopened.instance().getCurrentProgram();
    report.check ("after reopening a project the kit arrows carry on from its kit", kit != firstKit && shown == kit,
                  original.instance().getProgramName (kit), reopened.instance().getProgramName (shown));
}
} // namespace

void checkSavedState (const juce::File& bundle, Report& report)
{
    const auto name = bundle.getFileNameWithoutExtension();

    checkControlsSurviveReopening (bundle, report);
    checkControlChangedJustBeforeSaving (bundle, report);

    if (name == "Reza")
        checkKitArrowsAfterReopening (bundle, report);
}
} // namespace plugincheck
