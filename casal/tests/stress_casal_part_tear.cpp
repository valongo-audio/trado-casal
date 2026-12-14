// can the audio thread read a part half rewritten? One thread rewrites the live part with Pattern::load, alternating two
// snapshots (A and B, different in lengths, steps, root, swing and velocity), while another processes blocks with the engine. Two
// reference engines play A and B, untouched, on the same transport. Every noteOn the live engine emits must be one that A or B emits in
// that block (same sample, note, velocity and channel); one that neither emits is a torn read (a block mixing B's lengths with A's steps,
// A's pitches with B's root...). Its own binary (casal_part_tear): it takes seconds and two threads, so it stays out of casal_tests.
#include "check.h"

#include "CasalEngine.h"
#include "CasalMusicData.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

namespace
{
constexpr long long kBlocks = 1000000;
constexpr int kBlock = 256;
constexpr double kSampleRate = 48000.0;
// One 1/16 step per block: 0.25 ppq = 256 samples at 48 kHz.
constexpr double kBpm = 0.25 * 60.0 * kSampleRate / kBlock;

casal::Snapshot snapshotA()
{
    auto s = casal::Pattern::emptySnapshot();
    s.length.fill (16);
    for (int i = 0; i < 16; ++i)
    {
        s.steps[casal::Gate][(size_t) i] = (uint8_t) (i % 4 == 3 ? 0 : 1);
        s.steps[casal::PitchA][(size_t) i] = (uint8_t) i;
    }
    s.root = 0;
    s.swing = 50;
    s.velocity = 100;
    return s;
}

casal::Snapshot snapshotB()
{
    auto s = casal::Pattern::emptySnapshot();
    s.length.fill (12);
    for (int i = 0; i < 12; ++i)
    {
        s.steps[casal::Gate][(size_t) i] = (uint8_t) (i % 3 == 1 ? 0 : 1);
        s.steps[casal::PitchA][(size_t) i] = (uint8_t) (12 - i);
    }
    s.root = 5;
    s.swing = 66;
    s.velocity = 60;
    return s;
}

bool sameNoteOn (const casal::Event& a, const casal::Event& b)
{
    return a.sample == b.sample && a.note == b.note && a.velocity == b.velocity && a.channel == b.channel;
}

bool contains (const casal::Event* list, int n, const casal::Event& e)
{
    for (int i = 0; i < n; ++i)
        if (list[i].on && ! list[i].cc && ! list[i].bend && sameNoteOn (list[i], e))
            return true;
    return false;
}

struct Counts
{
    long long noteOns = 0, foreign = 0, onlyA = 0, onlyB = 0, both = 0, mixedBlocks = 0, writes = 0;
};


// How the writer thread rewrites the live part: never (the control: every note must be A's), as fast as it can (the worst case, a load
// always under way), or once a millisecond (a load every ~4 blocks of real time; the X/Y pad automated writes at most 30 times a second).
enum class Writer { none, continuous, paced };

Counts runStress (Writer mode)
{
    const auto a = snapshotA(), b = snapshotB();
    auto live = std::make_unique<casal::Pattern>();
    auto refA = std::make_unique<casal::Pattern>();
    auto refB = std::make_unique<casal::Pattern>();
    live->load (a);
    refA->load (a);
    refB->load (b);
    const auto& shapes = casal::factoryShapes();

    std::atomic<bool> done { false };
    std::atomic<long long> writes { 0 };
    Counts c;

    std::thread writer ([&]
    {
        long long n = 0;
        while (mode != Writer::none && ! done.load (std::memory_order_acquire))
        {
            live->load ((n & 1) == 0 ? b : a);
            ++n;
            writes.store (n, std::memory_order_release);
            if (mode == Writer::paced)
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        c.writes = n;
    });

    std::thread reader ([&]
    {
        auto engines = std::make_unique<std::array<casal::Engine, 3>>();
        auto events = std::make_unique<std::array<std::array<casal::Event, casal::Engine::kMaxEvents>, 3>>();
        const double ppqPerBlock = kBlock * kBpm / 60.0 / kSampleRate;
        for (long long blk = 0; blk < kBlocks || (mode == Writer::paced && writes.load (std::memory_order_acquire) <= 100 && blk < kBlocks * 10); ++blk)
        {
            const casal::Transport t { true, (double) blk * ppqPerBlock, kBpm };
            auto& ev = *events;
            const int nLive = (*engines)[0].process (*live, shapes, t, kSampleRate, kBlock, ev[0].data());
            const int nA = (*engines)[1].process (*refA, shapes, t, kSampleRate, kBlock, ev[1].data());
            const int nB = (*engines)[2].process (*refB, shapes, t, kSampleRate, kBlock, ev[2].data());
            bool sawA = false, sawB = false;
            for (int i = 0; i < nLive; ++i)
            {
                const auto& e = ev[0][(size_t) i];
                if (! e.on || e.cc || e.bend)
                    continue;
                ++c.noteOns;
                const bool inA = contains (ev[1].data(), nA, e), inB = contains (ev[2].data(), nB, e);
                if (! inA && ! inB)
                {
                    if (c.foreign < 3)
                        std::printf ("    torn: block %lld sample %d note %d velocity %d\n", blk, e.sample, e.note, e.velocity);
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
                ++c.mixedBlocks; // events of A and of B in one block: the rewrite happened inside it (each one still whole)
        }
        done.store (true, std::memory_order_release);
    });

    reader.join();
    writer.join();

    std::printf ("    casal %s: %lld blocks, %lld loads, %lld noteOns (A only %lld, B only %lld, both %lld), %lld from neither, %lld mixed blocks\n",
                 mode == Writer::none ? "control" : mode == Writer::continuous ? "continuous" : "paced 1 ms", kBlocks, c.writes, c.noteOns,
                 c.onlyA, c.onlyB, c.both, c.foreign, c.mixedBlocks);
    return c;
}
} // namespace

TEST (casal_part_rewrite_never_emits_a_note_from_neither_snapshot)
{
    // The control proves the comparison: with nobody writing, the live engine plays A note for note.
    const auto control = runStress (Writer::none);
    CHECK (control.foreign == 0 && control.onlyB == 0 && control.onlyA == control.noteOns && control.noteOns > 0);

    for (const auto mode : { Writer::continuous, Writer::paced })
    {
        const auto c = runStress (mode);
        // The test means something only if the live part really alternated while it played.
        CHECK (c.writes > 100);
        CHECK (c.onlyA > 0 && c.onlyB > 0);
        CHECK (c.foreign == 0);
    }
}
