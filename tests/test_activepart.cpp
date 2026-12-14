#include "check.h"
#include "ActivePartParam.h"
#include "Pattern.h"
#include "PatternState.h"
#include "Scheduler.h"

#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace
{
struct Event
{
    int note = 0;
    bool on = false;
    long long sample = 0;
};

// Runs the scheduler across [0, totalSamples) at 120 BPM, 48 kHz (24000 samples/beat, 96000 samples/bar),
// invoking `beforeBlock(ppq)` before each block to simulate host parameter automation.
std::vector<Event> runAutomated (trado::Pattern& pattern, long long totalSamples, int blockSize,
                                 const std::function<void (double)>& beforeBlock)
{
    trado::Scheduler sched;
    sched.prepare (48000.0);
    trado::EventList list;

    std::vector<Event> out;
    constexpr double kBpm = 120.0;
    constexpr double kRate = 48000.0;
    constexpr double kBeatsPerSample = kBpm / (60.0 * kRate);

    for (long long pos = 0; pos < totalSamples; pos += blockSize)
    {
        const int n = static_cast<int> (std::min<long long> (blockSize, totalSamples - pos));
        const double ppq = static_cast<double> (pos) * kBeatsPerSample;

        if (beforeBlock)
            beforeBlock (ppq);

        trado::Transport t { true, ppq, kBpm };
        t.beatsPerBar = 4.0;
        sched.process (pattern, t, n, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];
            out.push_back ({ e.note, e.isNoteOn, pos + e.offset });
        }
    }

    return out;
}
} // namespace

TEST (activepart_normalised_round_trips_every_slot_from_1_to_32)
{
    float prev = -1.0f;

    for (int slot = 0; slot < activepart::kNumParts; ++slot)
    {
        const float norm = activepart::slotToNormalised (slot);
        CHECK (norm >= 0.0f && norm <= 1.0f);
        CHECK (norm > prev);
        CHECK (activepart::normalisedToSlot (norm) == slot);
        prev = norm;
    }

    CHECK (activepart::slotToNormalised (0) == 0.0f);
    CHECK (activepart::slotToNormalised (activepart::kNumParts - 1) == 1.0f);

    // Clamping and non-finite inputs.
    CHECK (activepart::slotToNormalised (-5) == 0.0f);
    CHECK (activepart::slotToNormalised (99) == 1.0f);
    CHECK (activepart::normalisedToSlot (-0.25f) == 0);
    CHECK (activepart::normalisedToSlot (1.75f) == activepart::kNumParts - 1);
    CHECK (activepart::normalisedToSlot (std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK (activepart::normalisedToSlot (-std::numeric_limits<float>::infinity()) == 0);
    CHECK (activepart::normalisedToSlot (std::numeric_limits<float>::infinity()) == activepart::kNumParts - 1);
}

TEST (activepart_text_round_trips_and_handles_edge_cases)
{
    for (int slot = 0; slot < activepart::kNumParts; ++slot)
    {
        const std::string text = std::to_string (slot + 1);
        CHECK (activepart::parseText (text) == slot);
        CHECK (activepart::normalisedToSlot (activepart::textToNormalised (text)) == slot);
    }

    CHECK (activepart::parseText ("  12 \t") == 11);
    CHECK (activepart::parseText ("Part 5") == 4);
    CHECK (activepart::parseText ("part #32") == 31);
    CHECK (activepart::parseText ("PART: 1") == 0);

    // Out-of-range clamps; invalid text falls back to Part 1 (slot 0).
    CHECK (activepart::parseText ("0") == 0);
    CHECK (activepart::parseText ("-4") == 0);
    CHECK (activepart::parseText ("99") == 31);
    CHECK (activepart::parseText ("") == 0);
    CHECK (activepart::parseText ("   ") == 0);
    CHECK (activepart::parseText ("abc") == 0);
    CHECK (activepart::parseText ("5foo") == 0);
}

TEST (activepart_trado_automation_switches_on_bar_line_and_mid_bar)
{
    trado::Pattern p;
    p.setNumParts (4);
    p.setSwitchMode (trado::patswitch::kBar);

    const int noteA = p.getNote (0); // voice 0 in part 0
    const int noteB = p.getNote (1); // voice 1 in part 1
    p.setSelectedPattern (0);
    p.set (0, 0, true);
    p.set (0, 4, true);
    p.set (0, 8, true);
    p.set (0, 12, true);
    p.setSelectedPattern (1);
    p.set (1, 0, true);
    p.set (1, 4, true);
    p.set (1, 8, true);
    p.set (1, 12, true);

    // 1) Automation step lands right ON bar 2 (ppq == 4.0): switches immediately on bar 2 beat 1.
    p.setSelectedPattern (0);
    bool fired = false;
    auto events = runAutomated (p, 192000, 500, [&] (double ppq)
    {
        if (! fired && ppq >= 4.0 - 1e-9)
        {
            fired = true;
            p.setSelectedPattern (activepart::normalisedToSlot (activepart::slotToNormalised (1)));
        }
    });

    int bar1A = 0, bar2A = 0, bar2B = 0;

    for (const auto& e : events)
    {
        if (! e.on)
            continue;

        if (e.sample < 96000 && e.note == noteA)
            ++bar1A;
        else if (e.sample >= 96000 && e.note == noteA)
            ++bar2A;
        else if (e.sample >= 96000 && e.note == noteB)
            ++bar2B;
    }

    CHECK (bar1A == 4);
    CHECK (bar2A == 0);
    CHECK (bar2B == 4);

    // 2) Automation step lands MID-bar (ppq == 5.0, bar 2 beat 2): bar 2 stays on part 1, switches at bar 3 (ppq == 8.0).
    p.setSelectedPattern (0);
    fired = false;
    events = runAutomated (p, 288000, 512, [&] (double ppq)
    {
        if (! fired && ppq >= 5.0)
        {
            fired = true;
            p.setSelectedPattern (activepart::normalisedToSlot (activepart::slotToNormalised (1)));
        }
    });

    int beforeBar3B = 0, bar3A = 0, bar3B = 0;

    for (const auto& e : events)
    {
        if (! e.on)
            continue;

        if (e.sample < 192000 && e.note == noteB)
            ++beforeBar3B;
        else if (e.sample >= 192000 && e.note == noteA)
            ++bar3A;
        else if (e.sample >= 192000 && e.note == noteB)
            ++bar3B;
    }

    CHECK (beforeBar3B == 0);
    CHECK (bar3A == 0);
    CHECK (bar3B == 4);
}

TEST (activepart_trado_state_preserves_automated_slot_including_beyond_num_parts)
{
    trado::Pattern p;
    p.setNumParts (4);

    // Simulating a host / pluginval sweep writing part 12 (slot 11) even when numParts is 4.
    const float v = activepart::slotToNormalised (11);
    CHECK (p.setSelectedPattern (activepart::normalisedToSlot (v)));
    CHECK (activepart::normalisedToSlot (activepart::slotToNormalised (p.getSelectedPattern())) == 11);

    // Must play cleanly (silent empty slot, no UB) and round-trip through PatternState.
    const auto events = runAutomated (p, 96000, 512, {});
    CHECK (events.empty());

    juce::MemoryBlock blob;
    trado::state::write (p, blob);

    trado::Pattern restored;
    CHECK (trado::state::read (restored, blob.getData(), static_cast<int> (blob.getSize())));
    CHECK (restored.getSelectedPattern() == 11);
    CHECK (restored.getNumParts() >= 12);
}
