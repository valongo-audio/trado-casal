// can the audio thread read a part half rewritten? Trado's live rewrite of a part is the Drummer's: automating Pad X/Y
// makes DrummerService::applyPadAutomation regenerate the sounding part and write it cell by cell with writePlan (one relaxed atomic per
// cell; the length is not touched). One thread alternates two pad points (A and B) through that path, as fast as it can or once a
// millisecond, while another processes blocks with the Scheduler. Two reference schedulers play A and B, untouched, on the same
// transport. Every noteOn the live scheduler emits must be one that A or B emits in that block (same offset, note, row and velocity); one
// that neither emits is a torn read. Its own binary (trado_part_tear): it takes seconds and two threads, so it stays out of trado_tests.
#include "check.h"

#include "DrummerService.h"
#include "Scheduler.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

using namespace trado;

namespace
{
constexpr long long kBlocks = 1000000;
constexpr int kBlock = 256;
constexpr double kSampleRate = 48000.0;
constexpr int kSteps = 16;
// A real tempo: the emission window reaches a fixed 126 ms either way, so a faster tempo only makes every block scan more steps.
// At 120 bpm a 1/16 step is 6000 samples, about 23 blocks of 256.
constexpr double kBpm = 120.0;
constexpr double kXA = 0.1, kYA = 0.2, kXB = 0.9, kYB = 0.9;

std::vector<std::uint32_t> cellsOf (const Pattern& p)
{
    std::vector<std::uint32_t> cells;
    for (int v = 0; v < p.getNumRows(); ++v)
        for (int s = 0; s < kSteps; ++s)
            cells.push_back (p.getRawAt (0, v, s));
    return cells;
}

void copyCells (const std::vector<std::uint32_t>& cells, Pattern& p)
{
    std::size_t i = 0;
    for (int v = 0; v < p.getNumRows(); ++v)
        for (int s = 0; s < kSteps; ++s)
            p.setRawAt (0, v, s, cells[i++]);
}

bool contains (const EventList& list, const NoteEvent& e)
{
    for (int i = 0; i < list.count; ++i)
    {
        const auto& r = list.events[static_cast<std::size_t> (i)];
        if (! r.isCc && r.isNoteOn && r.offset == e.offset && r.note == e.note && r.voice == e.voice && r.velocity == e.velocity)
            return true;
    }
    return false;
}

struct Counts
{
    long long noteOns = 0, foreign = 0, onlyA = 0, onlyB = 0, both = 0, mixedBlocks = 0, writes = 0;
};

enum class Writer { none, continuous, paced };

Counts runStress (Writer mode)
{
    auto live = std::make_unique<Pattern>();
    auto refA = std::make_unique<Pattern>();
    auto refB = std::make_unique<Pattern>();
    for (auto* p : { live.get(), refA.get(), refB.get() })
        p->setNumStepsAt (0, kSteps);

    drummer::DrummerState ds;
    drummer::DrummerService svc;
    const auto* rock = svc.getLibrary (ds.songStyles).find ("rock");
    CHECK (rock != nullptr);
    if (rock == nullptr)
        return {};
    drummer::live::chooseStyle (ds.recipe (0), rock->style);
    ds.recipe (0).seed = 42;

    // The two snapshots, written by the real path; the third pass proves it is deterministic (A again = A).
    double now = 1.0;
    CHECK (svc.applyPadAutomation (*live, ds, 0, kXA, kYA, now));
    const auto a = cellsOf (*live);
    CHECK (svc.applyPadAutomation (*live, ds, 0, kXB, kYB, now += 1.0));
    const auto b = cellsOf (*live);
    CHECK (svc.applyPadAutomation (*live, ds, 0, kXA, kYA, now += 1.0));
    CHECK (cellsOf (*live) == a);
    CHECK (a != b);
    copyCells (a, *refA);
    copyCells (b, *refB);

    std::atomic<bool> done { false };
    std::atomic<long long> writes { 0 };
    Counts c;

    std::thread writer ([&]
    {
        long long n = 0;
        while (mode != Writer::none && ! done.load (std::memory_order_acquire))
        {
            const bool toB = (n & 1) == 0;
            // The clock moves a whole second each time, so the 30 Hz limiter never holds a write back: every call writes.
            svc.applyPadAutomation (*live, ds, 0, toB ? kXB : kXA, toB ? kYB : kYA, now += 1.0);
            ++n;
            writes.store (n, std::memory_order_release);
            if (mode == Writer::paced)
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        c.writes = n;
    });

    std::thread reader ([&]
    {
        auto scheds = std::make_unique<std::array<Scheduler, 3>>();
        auto lists = std::make_unique<std::array<EventList, 3>>();
        for (auto& s : *scheds)
            s.prepare (kSampleRate);
        const double ppqPerBlock = kBlock * kBpm / 60.0 / kSampleRate;
        auto& ls = *lists;
        for (long long blk = 0; blk < kBlocks || (mode == Writer::paced && writes.load (std::memory_order_acquire) <= 100 && blk < kBlocks * 10); ++blk)
        {
            const Transport t { true, (double) blk * ppqPerBlock, kBpm };
            (*scheds)[0].process (*live, t, kBlock, ls[0]);
            (*scheds)[1].process (*refA, t, kBlock, ls[1]);
            (*scheds)[2].process (*refB, t, kBlock, ls[2]);
            bool sawA = false, sawB = false;
            for (int i = 0; i < ls[0].count; ++i)
            {
                const auto& e = ls[0].events[static_cast<std::size_t> (i)];
                if (e.isCc || ! e.isNoteOn)
                    continue;
                ++c.noteOns;
                const bool inA = contains (ls[1], e), inB = contains (ls[2], e);
                if (! inA && ! inB)
                {
                    if (c.foreign < 3)
                        std::printf ("    torn: block %lld offset %d row %d note %d velocity %d\n", blk, e.offset, e.voice, e.note, e.velocity);
                    ++c.foreign;
                }
                else if (inA && inB)
                    ++c.both;
                else if (inA)
                    ++c.onlyA, sawA = true;
                else
                    ++c.onlyB, sawB = true;
            }
            if (sawA && sawB)
                ++c.mixedBlocks; // hits of A and of B in one block: rows of the new plan next to rows of the old one (each hit still whole)
        }
        done.store (true, std::memory_order_release);
    });

    reader.join();
    writer.join();

    std::printf ("    trado %s: %lld blocks, %lld writes, %lld noteOns (A only %lld, B only %lld, both %lld), %lld from neither, %lld mixed blocks\n",
                 mode == Writer::none ? "control" : mode == Writer::continuous ? "continuous" : "paced 1 ms", kBlocks, c.writes, c.noteOns,
                 c.onlyA, c.onlyB, c.both, c.foreign, c.mixedBlocks);
    return c;
}
} // namespace

TEST (trado_drummer_rewrite_never_emits_a_note_from_neither_snapshot)
{
    // The control proves the comparison: with nobody writing, the live scheduler plays A hit for hit.
    const auto control = runStress (Writer::none);
    CHECK (control.foreign == 0 && control.onlyB == 0 && control.noteOns > 0);

    for (const auto mode : { Writer::continuous, Writer::paced })
    {
        const auto c = runStress (mode);
        // The test means something only if the live part really alternated while it played.
        CHECK (c.writes > 100);
        CHECK (c.onlyA > 0 && c.onlyB > 0);
        CHECK (c.foreign == 0);
    }
}
