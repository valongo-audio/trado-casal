// Development tool, NOT part of the plugins: opens the real editor (Trado or Casal, chosen at build time) in a window, runs a simulated
// host for a few seconds idle and a few seconds playing, and reports how much of the window is repainted per second. A transparent
// component on top of the editor is painted with every repaint of anything under it, so its clip areas are what the editor redraws.
// Usage: trado_repaint_probe [seconds-per-phase] / casal_repaint_probe [seconds-per-phase]

#include PROBE_PROCESSOR_HEADER
#include "HostSim.h"

#include <atomic>
#include <cstdio>
#include <map>
#include <thread>

#include <sys/resource.h>

namespace
{
struct Overlay : juce::Component
{
    Overlay() { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        const auto clip = g.getClipBounds();
        area += (double) clip.getWidth() * (double) clip.getHeight();
        ++paints;

        if (auto* parent = getParentComponent())
            hits[describe (smallestContaining (*parent, clip))] += 1;
    }

    // The deepest visible component that holds the whole repainted area: most likely the one that asked for the repaint.
    const juce::Component& smallestContaining (const juce::Component& c, juce::Rectangle<int> area) const
    {
        for (auto* child : c.getChildren())
            if (child != this && child->isVisible() && child->getBounds().contains (area))
                return smallestContaining (*child, area - child->getPosition());

        return c;
    }

    static juce::String describe (const juce::Component& c)
    {
        const auto name = c.getName().isNotEmpty() ? c.getName() : juce::String (typeid (c).name());
        return name + " " + c.getBounds().toString();
    }

    void reset() { area = 0.0; paints = 0; hits.clear(); }

    double area = 0.0;
    int paints = 0;
    std::map<juce::String, int> hits;
};

double cpuSeconds()
{
    rusage usage {};
    getrusage (RUSAGE_SELF, &usage);
    return (double) usage.ru_utime.tv_sec + (double) usage.ru_stime.tv_sec + 1.0e-6 * (double) (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec);
}

void runFor (double seconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil ((int) (seconds * 1000.0));
}

void report (const char* phase, Overlay& overlay, double seconds, double cpu, juce::Rectangle<int> window)
{
    const double full = (double) window.getWidth() * (double) window.getHeight();
    std::printf ("%-8s %5.1f%% CPU  %6.1f paints/s  %6.2f windows/s (bounding box of each paint)\n", phase, 100.0 * cpu / seconds,
                 overlay.paints / seconds, overlay.area / full / seconds);

    for (const auto& [name, count] : overlay.hits)
        std::printf ("           %6.1f/s  %s\n", count / seconds, name.toRawUTF8());
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double seconds = argc > 1 ? std::atof (argv[1]) : 4.0;

    hostsim::HostSimulator<PROBE_PROCESSOR> sim;
    std::atomic<bool> running { true };

    std::unique_ptr<juce::AudioProcessorEditor> editor (sim.processor.createEditor());
    Overlay overlay;
    editor->addAndMakeVisible (overlay);
    overlay.setBounds (editor->getLocalBounds());
    overlay.setAlwaysOnTop (true);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setTopLeftPosition (40, 60);
    editor->setVisible (true);
    editor->toFront (true);
    overlay.toFront (false);

    std::thread audio ([&]
    {
        constexpr int block = 512;
        const auto period = std::chrono::microseconds ((long long) (1.0e6 * block / sim.sampleRate));
        auto next = std::chrono::steady_clock::now();

        while (running.load())
        {
            sim.processBlock (block);
            next += period;
            std::this_thread::sleep_until (next);
        }
    });

    runFor (1.5); // the first full paint and the window settling
    overlay.reset();
    auto cpu = cpuSeconds();
    runFor (seconds);
    report ("stopped", overlay, seconds, cpuSeconds() - cpu, editor->getLocalBounds());

    sim.playHead.playing = true;
    runFor (0.5);
    overlay.reset();
    cpu = cpuSeconds();
    runFor (seconds);
    report ("playing", overlay, seconds, cpuSeconds() - cpu, editor->getLocalBounds());

    running = false;
    audio.join();
    editor->removeFromDesktop();
    return 0;
}
