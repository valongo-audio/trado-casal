#pragma once

// One line per contract checked; a failure says what was expected and what happened.

#include <juce_core/juce_core.h>

#include <cstdio>

namespace plugincheck
{
class Report
{
public:
    explicit Report (juce::String pluginName) : plugin (std::move (pluginName)) {}

    void check (const juce::String& contract, bool passed, const juce::String& expected, const juce::String& got)
    {
        ++checks;

        if (passed)
        {
            print ("PASS  " + plugin + ": " + contract + "  [" + got + "]");
            return;
        }

        ++failures;
        print ("FAIL  " + plugin + ": " + contract + "\n        expected: " + expected + "\n        got:      " + got);
    }

    void skip (const juce::String& contract, const juce::String& why)
    {
        print ("SKIP  " + plugin + ": " + contract + "  [" + why + "]");
    }

    /** Prints the totals and returns the exit status of the run. */
    int finish() const
    {
        print ("== " + plugin + ": " + juce::String (checks) + " checks, " + juce::String (failures) + " failed");
        return failures == 0 ? 0 : 1;
    }

private:
    static void print (const juce::String& line)
    {
        std::printf ("%s\n", line.toRawUTF8());
        std::fflush (stdout); // a plug-in that crashes must not take the lines before it
    }

    const juce::String plugin;
    int checks = 0, failures = 0;
};
} // namespace plugincheck
