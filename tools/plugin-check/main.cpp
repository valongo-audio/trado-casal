// usage: plugin_check <trado|casal|reza|together> <folder with the VST3s> [folder with the previous version's VST3s]
// Runs under CTest, which gives each subject an empty HOME and inserts the isolation library. See README.md.

#include "Checks.h"
#include "HostedPlugin.h"
#include "Isolation.h"
#include "LinkBus.h"

#include <cstdlib>
#include <dlfcn.h>
#include <unistd.h>

namespace
{
constexpr int kCannotRun = 2;

struct Subject
{
    const char* argument;
    const char* name; // as the report shows it, and as the bundle is called
};

constexpr Subject kSubjects[] { { "trado", "Trado" }, { "casal", "Casal" }, { "reza", "Reza" }, { "together", "Link" } };

const Subject* findSubject (const juce::String& argument)
{
    for (const auto& subject : kSubjects)
        if (argument == subject.argument)
            return &subject;

    return nullptr;
}

/** Without its own HOME and Link segment a run would reach into the user's session. */
bool isIsolated()
{
    return dlsym (RTLD_DEFAULT, plugincheck::kIsolationSymbol) != nullptr && std::getenv ("CFFIXED_USER_HOME") != nullptr;
}

/** The bus never removes its segment; a run removes the one it used. */
void removeLinkSegment()
{
    char name[linkbus::kMaxSegmentName + 1];

    if (linkbus::segmentName (name, plugincheck::kIsolatedPrefix, static_cast<uint32_t> (getpid())))
        linkbus::unlinkSegment (name);
}
} // namespace

int main (int argc, char** argv)
{
    const auto* subject = argc == 3 || argc == 4 ? findSubject (argv[1]) : nullptr;

    if (subject == nullptr)
    {
        std::fprintf (stderr, "usage: plugin_check <trado|casal|reza|together> <vst3 folder> [previous vst3 folder]\n");
        return kCannotRun;
    }

    if (! isIsolated())
    {
        std::fprintf (stderr, "plugin_check: not isolated from your session; run it with plugin-check.sh or ctest\n");
        return kCannotRun;
    }

    juce::File (std::getenv ("CFFIXED_USER_HOME")).getChildFile ("Library/Application Support").createDirectory();
    const juce::ScopedJuceInitialiser_GUI messageThread;

    const auto here = juce::File::getCurrentWorkingDirectory();
    const auto folder = here.getChildFile (argv[2]);
    const juce::String name (subject->name);
    plugincheck::Report report (name);

    const auto run = [&report] (const juce::String& group, const auto& checks)
    {
        try
        {
            checks();
        }
        catch (const std::exception& error)
        {
            report.check ("the " + group + " checks run to the end", false, "no error", error.what());
        }
    };

    if (name == "Link")
    {
        run ("Link", [&]
        {
            plugincheck::checkLink (folder.getChildFile ("Trado.vst3"), folder.getChildFile ("Casal.vst3"), report);
        });
    }
    else
    {
        const auto bundle = folder.getChildFile (name + ".vst3");
        const auto previous = argc == 4 ? here.getChildFile (argv[3]).getChildFile (name + ".vst3") : juce::File();

        run ("playback", [&]
        {
            if (name == "Reza")
                plugincheck::checkDrumSynth (bundle, previous, report);
            else
                plugincheck::checkSequencer (bundle, previous, report);
        });
        run ("saved state", [&] { plugincheck::checkSavedState (bundle, report); });
    }

    removeLinkSegment();
    return report.finish();
}
