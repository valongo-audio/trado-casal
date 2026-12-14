#include "check.h"
#include "CcLanes.h"
#include "Parts.h"
#include "Pattern.h"
#include "PatternState.h"
#include "Scheduler.h"
#include "Undo.h"

#include <algorithm>
#include <tuple>
#include <vector>

TEST (cclanes_defaults_validation_and_accessors)
{
    trado::Pattern p;

    for (int l = 0; l < trado::cc::kNumLanes; ++l)
    {
        CHECK (! p.getCcEnabled (l));
        CHECK (p.getCcNumber (l) == trado::cc::kDefaultNumbers[static_cast<std::size_t> (l)]);
        CHECK (p.getCcChannel (l) == trado::cc::kFollowGlobalChannel);
        CHECK (p.getEffectiveCcChannel (l) == p.getMidiChannel());
        CHECK (p.getCcMode (l) == trado::cc::Mode::latch);
        CHECK (p.getCcLength (l) == trado::cc::kFollowPartLength);
        CHECK (p.getEffectiveCcLengthAt (0, l) == trado::kDefaultSteps);
        CHECK (! p.hasCcDataAt (0, l));
    }

    // Valid mutations and range rejections.
    p.setCcEnabled (0, true);
    CHECK (p.getCcEnabled (0));
    CHECK (p.setCcNumber (0, 74) && p.getCcNumber (0) == 74);
    CHECK (! p.setCcNumber (0, -1) && ! p.setCcNumber (0, 128) && p.getCcNumber (0) == 74);
    CHECK (p.setCcChannel (0, 5) && p.getEffectiveCcChannel (0) == 5);
    CHECK (! p.setCcChannel (0, -1) && ! p.setCcChannel (0, 17) && p.getCcChannel (0) == 5);
    CHECK (p.setCcMode (0, trado::cc::Mode::slide) && p.getCcMode (0) == trado::cc::Mode::slide);
    CHECK (p.setCcLength (0, 12) && p.getEffectiveCcLengthAt (0, 0) == 12);
    CHECK (! p.setCcLength (0, -1) && ! p.setCcLength (0, 65) && p.getCcLength (0) == 12);

    // Per-part step values.
    CHECK (p.setCcValueAt (0, 0, 3, 127) && p.getCcValueAt (0, 0, 3) == 127);
    CHECK (p.setCcValueAt (1, 0, 3, 42) && p.getCcValueAt (1, 0, 3) == 42);
    CHECK (p.getCcValueAt (0, 0, 3) == 127); // independent per part
    CHECK (! p.setCcValueAt (0, 0, 3, -1) && ! p.setCcValueAt (0, 0, 3, 128));
    CHECK (p.hasCcDataAt (0, 0) && p.hasCcDataAt (1, 0) && ! p.hasCcDataAt (2, 0));

    // Out-of-range lane/step safely ignored.
    CHECK (! p.setCcNumber (4, 10));
    CHECK (! p.setCcValueAt (0, 4, 0, 10));
    CHECK (! p.setCcValueAt (0, 0, 64, 10));
    CHECK (p.getCcValueAt (0, 4, 0) == 0);
}

TEST (cclanes_move_with_parts_copy_duplicate_swap_and_blank)
{
    trado::Pattern p;
    trado::drummer::DrummerState ds;
    trado::undo::SectionStacks stacks;
    p.setNumParts (3);
    p.setCcValueAt (0, 1, 0, 100);
    p.setCcValueAt (1, 1, 0, 50);

    // Duplicate part 0 -> becomes part 1 (old part 1 shifts to 2).
    const int dup = trado::parts::duplicate (p, ds, stacks, 0);
    CHECK (dup == 1);
    CHECK (p.getCcValueAt (0, 1, 0) == 100);
    CHECK (p.getCcValueAt (1, 1, 0) == 100);
    CHECK (p.getCcValueAt (2, 1, 0) == 50);

    // Swap part 0 and part 2.
    CHECK (trado::parts::swap (p, ds, stacks, 0, 2));
    CHECK (p.getCcValueAt (0, 1, 0) == 50);
    CHECK (p.getCcValueAt (2, 1, 0) == 100);

    // Remove part 1 -> part 2 shifts down to 1, freed slot 2 is blanked.
    CHECK (trado::parts::remove (p, ds, stacks, 1));
    CHECK (p.getCcValueAt (1, 1, 0) == 100);
    CHECK (p.getCcValueAt (2, 1, 0) == 0);
}

TEST (cclanes_state_xml_v15_round_trip_and_strict_validation)
{
    trado::Pattern a;
    a.setNumParts (4);
    a.setCcLaneConfig (0, { true, 74, 0, trado::cc::Mode::slide, 12 });
    a.setCcLaneConfig (2, { true, 10, 7, trado::cc::Mode::latch, 0 });
    a.setCcValueAt (0, 0, 0, 10);
    a.setCcValueAt (0, 0, 11, 120);
    a.setCcValueAt (2, 2, 5, 64); // part 2 has ONLY CC data (no drum steps) -> must still serialize!

    juce::MemoryBlock blob;
    trado::state::write (a, blob);

    trado::Pattern b;
    // Dirty b first so we verify clean overwrite on load.
    b.setCcEnabled (3, true);
    b.setCcValueAt (0, 3, 1, 99);

    CHECK (trado::state::read (b, blob.getData(), static_cast<int> (blob.getSize())));
    CHECK (b.getCcLaneConfig (0) == a.getCcLaneConfig (0));
    CHECK (b.getCcLaneConfig (1) == trado::cc::defaultConfig (1));
    CHECK (b.getCcLaneConfig (2) == a.getCcLaneConfig (2));
    CHECK (b.getCcLaneConfig (3) == trado::cc::defaultConfig (3));
    CHECK (b.getCcValueAt (0, 0, 0) == 10);
    CHECK (b.getCcValueAt (0, 0, 11) == 120);
    CHECK (b.getCcValueAt (2, 2, 5) == 64);
    CHECK (b.getCcValueAt (0, 3, 1) == 0); // wiped cleanly

    // Strict rejection leaves current pattern untouched.
    const char* badStates[] = {
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CC lane=\"4\" enabled=\"1\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CC lane=\"0\" enabled=\"1\"/><CC lane=\"0\" enabled=\"0\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CC lane=\"0\" cc=\"128\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CC lane=\"0\" ch=\"17\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CC lane=\"0\" mode=\"ramp\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CC lane=\"0\" length=\"65\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CCDATA lane=\"0\" values=\"10 128\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CCDATA lane=\"0\" values=\"abc\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><CCDATA lane=\"0\" values=\"1\"/><CCDATA lane=\"0\" values=\"2\"/></TRADO>",
        "<TRADO version=\"1\"><ROW id=\"36\" note=\"36\"/><PATTERN slot=\"1\" numSteps=\"16\"><CCDATA lane=\"0\" values=\"200\"/></PATTERN></TRADO>",
    };

    for (const char* bad : badStates)
    {
        const juce::String s (bad);
        CHECK (! trado::state::read (b, s.toRawUTF8(), static_cast<int> (s.getNumBytesAsUTF8())));
        CHECK (b.getCcValueAt (0, 0, 11) == 120); // untouched
        CHECK (b.getCcLaneConfig (0).mode == trado::cc::Mode::slide);
    }
}

namespace
{
struct RecordedCc
{
    long long sample = 0;
    int channel = 0;
    int cc = 0;
    int value = 0;

    bool operator== (const RecordedCc& o) const noexcept
    {
        return sample == o.sample && channel == o.channel && cc == o.cc && value == o.value;
    }
};

std::vector<RecordedCc> runCcScheduler (const trado::Pattern& p, long long totalSamples, int blockSize,
                                        double sampleRate = 48000.0, double bpm = 120.0)
{
    trado::Scheduler sched;
    sched.prepare (sampleRate);
    trado::EventList list;
    std::vector<RecordedCc> out;
    const double beatsPerSample = bpm / (60.0 * sampleRate);

    for (long long pos = 0; pos < totalSamples; pos += blockSize)
    {
        const int n = static_cast<int> (std::min<long long> (blockSize, totalSamples - pos));
        trado::Transport t { true, static_cast<double> (pos) * beatsPerSample, bpm };
        t.beatsPerBar = 4.0;
        sched.process (p, t, n, list);

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];

            if (e.isCc)
                out.push_back ({ pos + e.offset, e.channel, e.note, e.velocity });
        }
    }

    return out;
}
} // namespace

TEST (cclanes_latch_emits_on_change_start_and_jump_and_ignores_track_mute)
{
    trado::Pattern p;
    p.setMidiChannel (2);
    // Mute every drum row: CC lanes must still fire.
    for (int v = 0; v < p.getNumRows(); ++v)
        p.setMute (v, true);

    // Disabled lane emits nothing.
    p.setCcValueAt (0, 0, 0, 64);
    CHECK (runCcScheduler (p, 24000, 256).empty());

    // Enable lane 0: Latch, CC 74, global channel (2), own length 4: [10, 10, 80, 80].
    p.setCcLaneConfig (0, { true, 74, 0, trado::cc::Mode::latch, 4 });
    p.setCcValueAt (0, 0, 0, 10);
    p.setCcValueAt (0, 0, 1, 10);
    p.setCcValueAt (0, 0, 2, 80);
    p.setCcValueAt (0, 0, 3, 80);

    // At 120 BPM, 48 kHz, 1/16 step = 6000 samples. 1 beat (4 steps) = 24000 samples.
    const auto ev = runCcScheduler (p, 24000, 256);
    CHECK (ev.size() == 2);
    CHECK (ev[0] == (RecordedCc { 0, 2, 74, 10 }));
    CHECK (ev[1] == (RecordedCc { 12000, 2, 74, 80 }));

    // After a jump back to ppq 0 (even if value matches last sent), Latch re-emits on the landing step.
    trado::Scheduler sched;
    sched.prepare (48000.0);
    trado::EventList list;
    trado::Pattern flat;
    flat.setCcLaneConfig (0, { true, 1, 5, trado::cc::Mode::latch, 4 });
    for (int s = 0; s < 4; ++s)
        flat.setCcValueAt (0, 0, s, 55);

    sched.process (flat, { true, 0.0, 120.0, 4.0 }, 256, list);
    CHECK (list.count == 1 && list.events[0].isCc && list.events[0].channel == 5 && list.events[0].note == 1 && list.events[0].velocity == 55);

    // Next step (same value 55): deduplicated -> no CC.
    sched.process (flat, { true, 0.25, 120.0, 4.0 }, 256, list);
    // Note: jumping from 256 samples (~0.0106 ppq) to 0.25 ppq IS a jump (> 0.01), so it re-emits!
    CHECK (list.count == 1 && list.events[0].isCc && list.events[0].velocity == 55);
}

TEST (cclanes_slide_interpolates_capped_at_8_per_step_and_is_block_size_invariant)
{
    trado::Pattern p;
    p.setSwing (62); // verify Slide + Latch work cleanly with swing
    p.setCcLaneConfig (0, { true, 74, 3, trado::cc::Mode::slide, 4 });
    p.setCcValueAt (0, 0, 0, 0);
    p.setCcValueAt (0, 0, 1, 127); // full sweep: should emit <= 8 messages in step 0
    p.setCcValueAt (0, 0, 2, 127); // flat: 0 extra messages in step 1 -> step 2
    p.setCcValueAt (0, 0, 3, 125); // tiny delta (-2): only distinct integers

    p.setCcLaneConfig (1, { true, 11, 0, trado::cc::Mode::latch, 3 }); // independent polymetric length 3
    p.setCcValueAt (0, 1, 0, 20);
    p.setCcValueAt (0, 1, 1, 90);
    p.setCcValueAt (0, 1, 2, 40);

    // 1 bar = 96000 samples at 120 BPM, 48 kHz.
    const auto ref = runCcScheduler (p, 96000, 256);
    CHECK (! ref.empty());

    // Count CC 74 messages in step 0 [0, step1_start): strictly <= 8 (kMaxSlideMessagesPerStep).
    // At swing 62 %, step 1 is delayed by (62-50)/50 * 6000 = 1440 samples -> starts at 7440.
    int step0Count = 0;
    for (const auto& e : ref)
        if (e.cc == 74 && e.sample < 7440)
            ++step0Count;

    CHECK (step0Count >= 2 && step0Count <= trado::cc::kMaxSlideMessagesPerStep);

    // Exact block-size invariance across tiny, odd, medium, and huge block sizes.
    for (int bs : { 1, 13, 64, 512, 1024, 8192 })
        CHECK (runCcScheduler (p, 96000, bs) == ref);
}

TEST (cclanes_cc_precedes_noteon_on_same_sample_and_never_drops_noteoffs)
{
    trado::Pattern p;
    p.set (0, 0, true);
    p.setCcLaneConfig (0, { true, 74, 1, trado::cc::Mode::latch, 16 });
    p.setCcValueAt (0, 0, 0, 99);

    trado::Scheduler sched;
    sched.prepare (48000.0);
    trado::EventList list;
    sched.process (p, { true, 0.0, 120.0, 4.0 }, 256, list);
    CHECK (list.count == 2);
    CHECK (list.events[0].isCc && list.events[0].offset == 0 && list.events[0].note == 74 && list.events[0].velocity == 99);
    CHECK (! list.events[1].isCc && list.events[1].isNoteOn && list.events[1].offset == 0);

    // Event-budget stress: all 4 Slide lanes sweeping + 14 active rows at 1/32 repeat-4 in a huge block -> every noteOn still gets a noteOff!
    trado::Pattern dense;
    dense.setPatternRate (3); // 1/32
    for (int v = 0; v < dense.getNumRows(); ++v)
        for (int s = 0; s < 16; ++s)
        {
            dense.set (v, s, true);
            dense.setRepeat (v, s, 4);
        }
    for (int l = 0; l < trado::cc::kNumLanes; ++l)
    {
        dense.setCcLaneConfig (l, { true, 10 + l, 1, trado::cc::Mode::slide, 4 });
        dense.setCcValueAt (0, l, 0, 0);
        dense.setCcValueAt (0, l, 1, 127);
        dense.setCcValueAt (0, l, 2, 0);
        dense.setCcValueAt (0, l, 3, 127);
    }

    trado::Scheduler stress;
    stress.prepare (48000.0);
    int balance = 0;
    for (int b = 0; b < 4; ++b)
    {
        stress.process (dense, { true, b * 2.0, 120.0, 4.0 }, 48000, list);
        for (int i = 0; i < list.count; ++i)
            if (! list.events[static_cast<std::size_t> (i)].isCc)
                balance += list.events[static_cast<std::size_t> (i)].isNoteOn ? 1 : -1;
    }
    stress.process (dense, { false, 8.0, 120.0, 4.0 }, 256, list);
    for (int i = 0; i < list.count; ++i)
        if (! list.events[static_cast<std::size_t> (i)].isCc)
            balance += list.events[static_cast<std::size_t> (i)].isNoteOn ? 1 : -1;

    CHECK (balance == 0); // zero hanging notes even under EventList saturation
}

TEST (cclanes_undo_redo_and_cc_grid_steps)
{
    trado::Pattern p;
    CHECK (p.getCcGridSteps() == 16);

    trado::undo::SectionStacks stacks;
    trado::undo::SectionGesture gesture;
    std::uint32_t editedRows = 0;

    gesture.begin (p);
    p.setCcEnabled (0, true);
    p.setCcNumber (0, 74);
    p.setCcChannel (0, 4);
    p.setCcMode (0, trado::cc::Mode::slide);
    p.setCcLength (0, 24);
    p.setCcValueAt (0, 0, 5, 111);
    p.setCcValueAt (0, 0, 23, 42);
    gesture.end (p, stacks, editedRows);

    CHECK (editedRows == 0u); // CC edits never mark drum rows for Drummer auto-lock
    CHECK (p.getCcGridSteps() == 32);
    CHECK (p.getGridSteps() == 16); // drum grid length is unaffected by CC lane length
    CHECK (stacks[0].canUndo());

    CHECK (trado::undo::undoSection (p, stacks, 0));
    CHECK (! p.getCcEnabled (0));
    CHECK (p.getCcNumber (0) == 1);
    CHECK (p.getCcChannel (0) == trado::cc::kFollowGlobalChannel);
    CHECK (p.getCcMode (0) == trado::cc::Mode::latch);
    CHECK (p.getCcLength (0) == trado::cc::kFollowPartLength);
    CHECK (p.getCcValueAt (0, 0, 5) == 0);
    CHECK (p.getCcValueAt (0, 0, 23) == 0);
    CHECK (p.getCcGridSteps() == 16);

    CHECK (trado::undo::redoSection (p, stacks, 0));
    CHECK (p.getCcEnabled (0));
    CHECK (p.getCcNumber (0) == 74);
    CHECK (p.getCcChannel (0) == 4);
    CHECK (p.getCcMode (0) == trado::cc::Mode::slide);
    CHECK (p.getCcLength (0) == 24);
    CHECK (p.getCcValueAt (0, 0, 5) == 111);
    CHECK (p.getCcValueAt (0, 0, 23) == 42);
    CHECK (p.getCcGridSteps() == 32);
}
