#pragma once

// Host parameters that live in a part (Swing, Humanize, mutes, lanes...): a style, Pazo, undo or a part change moves them without going
// through the parameter, so this remembers what the host was last told and tells it what moved.

#include "AudioProcessors.h"

#include <array>
#include <atomic>
#include <cstddef>

namespace valongo
{

template <int Capacity>
class HostParamWatch
{
public:
    void add (juce::AudioProcessorParameter* p)
    {
        jassert (count < Capacity);
        auto& entry = entries[(size_t) count++];
        entry.parameter = p;
        entry.markTold();
        p->addListener (&entry);
    }

    /** The host re-reads every value: after loading a state, or before it has read any. */
    void markAllTold()
    {
        for (int i = 0; i < count; ++i)
            entries[(size_t) i].markTold();
    }

    /** Message thread. Pass gesture = false while the host plays (a Song mode part change): the value moved with the part, so touch or
        latch automation must not record it. */
    void tell (bool gesture)
    {
        for (int i = 0; i < count; ++i)
        {
            auto& entry = entries[(size_t) i];
            auto* p = entry.parameter;
            const float now = p->getValue();
            if (juce::exactlyEqual (now, entry.told.load (std::memory_order_relaxed)))
                continue;
            if (gesture)
                p->beginChangeGesture();
            p->sendValueChangedMessageToListeners (now);
            if (gesture)
                p->endChangeGesture();
        }
    }

private:
    struct Entry : juce::AudioProcessorParameter::Listener
    {
        juce::AudioProcessorParameter* parameter = nullptr;
        std::atomic<float> told { 0.0f };
        void markTold() { told.store (parameter->getValue(), std::memory_order_relaxed); }
        void parameterValueChanged (int, float) override { markTold(); } // the host or the editor set it (any thread)
        void parameterGestureChanged (int, bool) override {}
    };

    std::array<Entry, (size_t) Capacity> entries;
    int count = 0;
};

} // namespace valongo
