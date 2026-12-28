#include "check.h"
#include "TestPlatform.h"

#include "Activity.h"
#include "Audition.h"
#include "MidiInput.h"
#include "MidiThru.h"

#include <atomic>
#include <cstdlib>
#include <new>
#include <vector>

// Allocation guard (SPEC-v2 §12.6, JUCE-free part): the global operator new/delete of this test binary count calls while
// `g_counting` is set. The audio-thread logic that lives in headers without JUCE (Scheduler, Audition, VoiceChannels, EventList)
// must make zero allocations in steady state, with all kMaxRows  rows active. Of the JUCE glue in PluginProcessor.cpp, only the input's MidiBuffer (MidiThru.h) is covered here.
namespace
{
std::atomic<bool> g_counting { false };
std::atomic<long> g_allocs { 0 };

void* countedAlloc (std::size_t n)
{
    if (g_counting.load (std::memory_order_relaxed))
        g_allocs.fetch_add (1, std::memory_order_relaxed);

    if (void* p = std::malloc (n == 0 ? 1 : n))
        return p;

    throw std::bad_alloc();
}

void* countedAlignedAlloc (std::size_t n, std::size_t align)
{
    if (g_counting.load (std::memory_order_relaxed))
        g_allocs.fetch_add (1, std::memory_order_relaxed);

    if (void* p = testAlignedAlloc (n == 0 ? 1 : n, align < sizeof (void*) ? sizeof (void*) : align))
        return p;

    throw std::bad_alloc();
}

/** Counts allocations made while it is alive. */
struct Guard
{
    Guard()  { g_allocs.store (0); g_counting.store (true); }
    ~Guard() { g_counting.store (false); }
    long count() const { return g_allocs.load(); }
};
} // namespace

void* operator new (std::size_t n)                                { return countedAlloc (n); }
void* operator new[] (std::size_t n)                              { return countedAlloc (n); }
void* operator new (std::size_t n, std::align_val_t a)            { return countedAlignedAlloc (n, static_cast<std::size_t> (a)); }
void* operator new[] (std::size_t n, std::align_val_t a)          { return countedAlignedAlloc (n, static_cast<std::size_t> (a)); }
void operator delete (void* p) noexcept                           { std::free (p); }
void operator delete[] (void* p) noexcept                         { std::free (p); }
void operator delete (void* p, std::size_t) noexcept              { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept            { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept         { testAlignedFree (p); }
void operator delete[] (void* p, std::align_val_t) noexcept       { testAlignedFree (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept   { testAlignedFree (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { testAlignedFree (p); }

using namespace trado;

TEST (noalloc_guard_counts_allocations)
{
    // Sanity: the guard must see a real allocation, or the other tests prove nothing.
    Guard g;
    auto* v = new std::vector<int> (100);
    const long seen = g.count();
    delete v;
    CHECK (seen > 0);
}

TEST (noalloc_scheduler_and_audition_never_allocate_in_steady_state)
{
    constexpr double kSr = 48000.0;

    // All state is created OUTSIDE the guard, like the processor's members.
    Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    Audition audition;
    Audition::Output auditionOut;
    EventList events;
    VoiceChannels channels;
    sched.prepare (kSr);
    audition.prepare (kSr);
    channels.fill (pattern.getMidiChannel());
    pattern.setNumSteps (64);

    for (int v = 0; v < kMaxRows; ++v)
        for (int s = 0; s < 64; ++s)
        {
            pattern.set (v, s, true);
            pattern.setVelocity (v, s, 1 + (v * 7 + s * 3) % 127);
            pattern.setChance (v, s, (s % 3 == 0) ? 100 : 50);
            pattern.setRepeat (v, s, 1 + (v + s) % 4);
        }

    pattern.setMute (3, true);
    pattern.setSolo (5, true);

    Audition::Requests req;
    long long sink = 0; // keeps the event loop observable
    const int sizes[] = { 1, 7, 64, 256, 480, 1024, 4096 };
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = sizes[iter % 7];
        const bool playing = (iter / 250) % 4 != 3; // stops now and then
        double bpm = 60.0 + (iter % 11) * 20.0;

        if (iter % 400 == 399)
            ppq = 1.0; // jump back: flush path

        if (iter % 37 == 0)
            ++req.test[static_cast<std::size_t> (iter % kMaxRows)];

        if (iter % 211 == 0)
            ++req.panic;

        audition.process (req, pattern, sched, n, auditionOut);
        sched.process (pattern, { playing, ppq, bpm }, n, events);

        for (const EventList* list : { &auditionOut.notes, &events })
            for (int i = 0; i < list->count; ++i)
            {
                const auto& e = list->events[static_cast<std::size_t> (i)];
                sink += channels.resolve (e, pattern.getMidiChannel()) + e.note + e.offset + e.velocity;
            }

        for (int i = 0; i < auditionOut.numCc; ++i)
            sink += auditionOut.cc[static_cast<std::size_t> (i)].controller;

        if (playing)
            ppq += n * bpm / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_per_track_rate_direction_and_rotation_never_allocates)
{
    constexpr double kSr = 48000.0;

    Pattern pattern;

    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);
    pattern.setNumSteps (64);

    for (int v = 0; v < kMaxRows; ++v)
    {
        for (int s = 0; s < 64; ++s)
        {
            pattern.set (v, s, (s + v) % 3 != 0);
            pattern.setRepeat (v, s, 1 + (v * 5 + s) % 4);
            pattern.setChance (v, s, s % 2 ? 100 : 60);
        }

        pattern.setTrackRate (v, v % 4 == 0 ? rate::kFollowPattern : v % rate::kCount);
        pattern.setDirection (v, v % direction::kCount);
        pattern.setRotation (v, (v * 11) % 64);
        pattern.setHidden (v, v % 2 == 0);
    }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 37) % 1024;
        const bool playing = (iter / 300) % 5 != 4;

        if (iter % 150 == 0)
            pattern.setPatternRate (iter / 150 % rate::kCount); // changes the cursors of the tracks that follow

        if (iter % 90 == 0)
            pattern.setTrackRate (3, (iter / 90) % rate::kCount); // a live rate change re-seeks that cursor

        if (iter % 500 == 499)
            ppq = 3.0; // jump

        sched.process (pattern, { playing, ppq, 110.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].note;

        if (playing)
            ppq += n * 110.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_swing_humanize_and_accent_never_allocates)
{
    constexpr double kSr = 48000.0;

    Pattern pattern;

    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);
    pattern.setNumSteps (32);

    for (int v = 0; v < kMaxRows; ++v)
        for (int s = 0; s < 32; ++s)
        {
            pattern.set (v, s, (s + v) % 2 == 0);
            pattern.setRepeat (v, s, 1 + (v + s) % 4);
            pattern.setChance (v, s, s % 3 ? 100 : 55);
            pattern.setAccent (v, s, s % 4 == 0);
        }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 53) % 2048;
        const bool playing = (iter / 300) % 5 != 4;

        if (iter % 100 == 0) // the UI changing the groove while playing
        {
            pattern.setSwing (50 + (iter / 100) % 26);
            pattern.setHumanizeTiming ((iter / 100) % 21);
            pattern.setHumanizeVelocity ((iter / 100) % 31);
            pattern.setAccentVelocity (1 + (iter / 100) % 127);
        }

        if (iter % 500 == 499)
            ppq = 2.0; // jump

        sched.process (pattern, { playing, ppq, 90.0 + (iter % 7) * 25.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].velocity;

        if (playing)
            ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_per_track_swing_and_beat_emphasis_never_allocates)
{
    constexpr double kSr = 48000.0;

    Pattern pattern;

    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);

    for (int v = 0; v < kMaxRows; ++v)
    {
        pattern.setTrackRate (v, v % 3 == 0 ? rate::kFollowPattern : v % rate::kCount);

        for (int s = 0; s < 16; ++s)
        {
            pattern.set (v, s, (s + v) % 3 != 0);
            pattern.setRepeat (v, s, 1 + (v + s) % 4);
        }
    }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 61) % 2048;
        const bool playing = (iter / 300) % 5 != 4;

        if (iter % 50 == 0) // the UI changing the swing of some tracks (Auto included) while playing
        {
            const int v = (iter / 50) % kMaxRows;
            pattern.setTrackSwing (v, (iter / 50) % 3 == 0 ? groove::kFollowGlobalSwing : 50 + (iter / 50) % 26);
            pattern.setSwing (50 + (iter / 150) % 26);
            pattern.setBeatEmphasis ((iter / 50) % 21);
        }

        if (iter % 500 == 499)
            ppq = 1.0; // jump

        sched.process (pattern, { playing, ppq, 90.0 + (iter % 7) * 25.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].velocity;

        if (playing)
            ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_a_groove_per_part_and_part_changes_never_allocates)
{
    // every part has its own groove, the selection moves between parts in every switch mode while playing, and the UI changes
    // the groove of the selected part meanwhile. The scheduler only reads fixed arrays: no allocation.
    constexpr double kSr = 48000.0;

    Pattern pattern;
    pattern.setNumRows (kMaxRows);
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        pattern.setSelectedPattern (slot);
        CHECK (pattern.setNumStepsAt (slot, 16 << (slot % 3))); // 16, 32 and 64 steps

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < 64; ++s)
            {
                pattern.set (v, s, (s + v + slot) % 3 != 0);
                pattern.setRepeat (v, s, 1 + (v + s) % 4);
                pattern.setFlam (v, s, (v + s + slot) % 5 == 0);
                pattern.setAccent (v, s, (v * s) % 7 == 0);
            }

        CHECK (pattern.setGrooveAt (slot, { 50 + slot % 26, slot % 31, slot % 21, 1 + slot * 4, slot % 21, 10 + slot * 2, 5 + slot % 46 }));
    }

    pattern.setSelectedPattern (0);
    long long sink = 0;
    double ppq = 0.0;
    unsigned seed = 4242u;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 53) % 2048;
        const bool playing = (iter / 300) % 5 != 4;
        seed = seed * 1664525u + 1013904223u;

        if (iter % 400 == 0)
            pattern.setSwitchMode ((iter / 400) % patswitch::kCount);

        if ((seed >> 24) % 9 == 0)
            pattern.setSelectedPattern (static_cast<int> ((seed >> 12) % kNumPatterns));

        if (iter % 70 == 0) // the Groove panel editing the selected part while another one may be playing
        {
            pattern.setSwing (50 + (iter / 70) % 26);
            pattern.setHumanizeTiming ((iter / 70) % 21);
            pattern.setFlamTime (5 + (iter / 70) % 46);
        }

        if (iter % 500 == 499)
            ppq = 1.0; // jump

        sched.process (pattern, { playing, ppq, 90.0 + (iter % 7) * 25.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].velocity;

        if (playing)
            ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_a_rate_per_part_and_part_changes_never_allocates)
{
    // every part has its own pattern rate, so a block may walk a track on up to three grids; the selection moves between the
    // 32 parts in every switch mode while playing, the UI changes the rate of the selected part and of a track meanwhile, and the host jumps.
    // The segments live in fixed arrays on the stack: no allocation.
    constexpr double kSr = 48000.0;

    Pattern pattern;
    pattern.setNumRows (kMaxRows);
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        pattern.setSelectedPattern (slot);
        pattern.setNumStepsAt (slot, slot % 3 == 0 ? 32 : 16);

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < 32; ++s)
            {
                pattern.set (v, s, (s + v + slot) % 3 != 0);
                pattern.setRepeat (v, s, 1 + (v + s + slot) % 4);
                pattern.setFlam (v, s, (v + s + slot) % 5 == 0);
            }

        CHECK (pattern.setGrooveAt (slot, { 50 + slot % 26, slot % 31, slot % 21, 1 + slot * 4, slot % 21, 10 + slot * 2, 5 + slot % 46, slot % rate::kCount }));
    }

    for (int v = 0; v < kMaxRows; v += 5)
        pattern.setTrackRate (v, (v / 5) % rate::kCount); // a few tracks keep a rate of their own

    pattern.setSelectedPattern (0);
    long long sink = 0;
    double ppq = 0.0;
    unsigned seed = 2026u;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 61) % 2048;
        const bool playing = (iter / 300) % 5 != 4;
        seed = seed * 1664525u + 1013904223u;

        if (iter % 400 == 0)
            pattern.setSwitchMode ((iter / 400) % patswitch::kCount);

        if ((seed >> 24) % 7 == 0)
            pattern.setSelectedPattern (static_cast<int> ((seed >> 12) % kNumPatterns));

        if (iter % 80 == 0) // the Rate box editing the selected part while another one may be playing
            pattern.setPatternRate ((iter / 80) % rate::kCount);

        if (iter % 130 == 0)
            pattern.setTrackRate (7, (iter / 130) % (rate::kCount + 1) - 1); // Part, then each rate

        if (iter % 500 == 499)
            ppq = 1.0; // jump

        sched.process (pattern, { playing, ppq, 90.0 + (iter % 7) * 25.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].velocity;

        if (playing)
            ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_time_offsets_part_changes_and_jumps_never_allocates)
{
    // a time offset on every step of every row and every part (-63..63) and on every track, so the window looks the full
    // 126 ms back and ahead; flam, repeat and swing; the selection moves in every switch mode, the UI edits offsets while playing, the host
    // jumps back (a loop seam) and forward, stops and starts again. The seam state is two fixed arrays: no allocation.
    constexpr double kSr = 48000.0;

    Pattern pattern;
    pattern.setNumRows (kMaxRows);
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        pattern.setSelectedPattern (slot);

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < 16; ++s)
            {
                pattern.set (v, s, (s + v + slot) % 3 != 0);
                pattern.setRepeat (v, s, 1 + (v + s) % 4);
                pattern.setFlam (v, s, (v + s + slot) % 5 == 0);
                CHECK (pattern.setStepOffsetAt (slot, v, s, (v * 17 + s * 29 + slot * 7) % 127 - 63));
            }

        CHECK (pattern.setSwing (50 + slot % 26));
    }

    for (int v = 0; v < kMaxRows; ++v)
        CHECK (pattern.setTrackOffset (v, (v * 37) % 127 - 63));

    pattern.setSelectedPattern (0);
    long long sink = 0;
    double ppq = 0.0;
    unsigned seed = 33u;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 53) % 2048;
        const bool playing = (iter / 300) % 5 != 4;
        seed = seed * 1664525u + 1013904223u;

        if (iter % 400 == 0)
            pattern.setSwitchMode ((iter / 400) % patswitch::kCount);

        if ((seed >> 24) % 7 == 0)
            pattern.setSelectedPattern (static_cast<int> ((seed >> 12) % 4));

        if (iter % 50 == 0) // the UI moving offsets while playing
        {
            pattern.setTrackOffset (static_cast<int> ((seed >> 8) % kMaxRows), static_cast<int> ((seed >> 16) % 127) - 63);
            pattern.setStepOffset (static_cast<int> ((seed >> 4) % kMaxRows), static_cast<int> ((seed >> 20) % 16), static_cast<int> ((seed >> 10) % 127) - 63);
        }

        if (iter % 500 == 499)
            ppq = 1.0; // a jump back: a loop seam

        if (iter % 700 == 350)
            ppq += 8.0; // a jump forward

        sched.process (pattern, { playing, ppq, 80.0 + (iter % 9) * 30.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].velocity;

        if (playing)
            ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_with_step_conditions_and_fill_never_allocates)
{
    constexpr double kSr = 48000.0;

    Pattern pattern;

    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);
    pattern.setNumSteps (16);

    for (int v = 0; v < kMaxRows; ++v)
    {
        for (int s = 0; s < 16; ++s)
        {
            pattern.set (v, s, (s + v) % 2 == 0);
            pattern.setRepeat (v, s, 1 + (v + s) % 4);
            pattern.setCondition (v, s, (v * 3 + s) % condition::kCount);
        }

        pattern.setTrackRate (v, v % rate::kCount);
        pattern.setDirection (v, v % direction::kCount);
    }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 4000; ++iter)
    {
        const int n = 1 + (iter * 53) % 2048;
        const bool playing = (iter / 300) % 5 != 4;

        if (iter % 500 == 499)
            ppq = 2.0;

        sched.process (pattern, { playing, ppq, 120.0 }, n, events);

        for (int i = 0; i < events.count; ++i)
            sink += events.events[static_cast<std::size_t> (i)].offset + events.events[static_cast<std::size_t> (i)].note;

        if (playing)
            ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_choke_groups_never_allocate)
{
    constexpr double kSr = 48000.0;
    Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    Audition audition;
    Audition::Output auditionOut;
    EventList events;
    sched.prepare (kSr);
    audition.prepare (kSr);

    for (int v = 0; v < kMaxRows; ++v)
    {
        pattern.setChoke (v, 1 + v % 3);
        pattern.setTrackRate (v, v % 7);

        for (int s = 0; s < 16; ++s)
        {
            pattern.set (v, s, (s + v) % 3 != 0);
            pattern.setRepeat (v, s, 1 + (s + v) % 4);
        }
    }

    Audition::Requests req;
    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 2000; ++iter)
    {
        const int n = 64 + (iter % 5) * 100;

        if (iter % 29 == 0)
            ++req.test[static_cast<std::size_t> (iter % kMaxRows)];

        audition.process (req, pattern, sched, n, auditionOut);
        sched.process (pattern, { true, ppq, 120.0 }, n, events);
        sink += events.count + auditionOut.notes.count;
        ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_note_length_never_allocates)
{
    constexpr double kSr = 48000.0;
    Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);
    pattern.setNoteLength (100);
    pattern.setSwing (65);

    for (int v = 0; v < kMaxRows; ++v)
    {
        pattern.setTrackNoteLength (v, v % 2 == 0 ? notelen::kFollowGlobal : 10 + 7 * v);
        pattern.setTrackRate (v, v % 7);

        for (int s = 0; s < 16; ++s)
        {
            pattern.set (v, s, (s + v) % 2 == 0);
            pattern.setRepeat (v, s, 1 + (s + v) % 4);
        }
    }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 2000; ++iter)
    {
        const int n = 1 + (iter % 7) * 331;
        sched.process (pattern, { iter % 211 != 0, ppq, 120.0 }, n, events);
        sink += events.count;
        ppq += n * 120.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_flam_and_level_never_allocate)
{
    constexpr double kSr = 48000.0;
    Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    Audition audition;
    Audition::Output auditionOut;
    EventList events;
    sched.prepare (kSr);
    audition.prepare (kSr);
    pattern.setFlamTime (50);
    pattern.setSwing (62);
    pattern.setHumanizeTiming (10);

    for (int v = 0; v < kMaxRows; ++v)
    {
        pattern.setLevel (v, 20 + 10 * v);
        pattern.setTrackRate (v, v % 7);

        for (int s = 0; s < 16; ++s)
        {
            pattern.set (v, s, (s + v) % 2 == 0);
            pattern.setFlam (v, s, s % 3 != 0);
            pattern.setRepeat (v, s, 1 + (s + v) % 4);
        }
    }

    Audition::Requests req;
    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 2000; ++iter)
    {
        const int n = 1 + (iter % 6) * 397;

        if (iter % 31 == 0)
            ++req.test[static_cast<std::size_t> (iter % kMaxRows)];

        audition.process (req, pattern, sched, n, auditionOut);
        sched.process (pattern, { iter % 173 != 0, ppq, 150.0 }, n, events);
        sink += events.count + auditionOut.notes.count;
        ppq += n * 150.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_track_lengths_changing_while_playing_never_allocate)
{
    constexpr double kSr = 48000.0;
    Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);
    pattern.setSwing (60);
    pattern.setNoteLength (100);

    for (int v = 0; v < kMaxRows; ++v)
    {
        pattern.setDirection (v, v % direction::kCount);
        pattern.setRotation (v, v * 3);

        for (int s = 0; s < kMaxSteps; ++s)
        {
            pattern.set (v, s, (s + v) % 3 != 0);
            pattern.setCondition (v, s, (s + v) % condition::kCount);
            pattern.setRepeat (v, s, 1 + (s + v) % 4);
        }
    }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 2000; ++iter)
    {
        if (iter % 5 == 0)
            for (int v = 0; v < kMaxRows; ++v)
                pattern.setTrackLength (v, (iter / 5 + v * 7) % 66 > 64 ? 0 : (iter / 5 + v * 7) % 65); // 0 (follow) and 1..64

        const int n = 1 + (iter % 7) * 331;
        sched.process (pattern, { iter % 197 != 0, ppq, 133.0 }, n, events);
        sink += events.count;
        ppq += n * 133.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_scheduler_never_allocates_while_switching_patterns)
{
    constexpr double kSr = 48000.0;

    Pattern pattern;

    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    EventList events;
    sched.prepare (kSr);
    pattern.setSwing (60);

    for (int slot = 0; slot < kNumPatterns; ++slot)
    {
        pattern.setSelectedPattern (slot);
        pattern.setNumSteps (slot == 1 ? 32 : 16);

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
            {
                pattern.set (v, s, (s + v + slot) % 3 != 0);
                pattern.setRepeat (v, s, 1 + (s + v + slot) % 4);
            }
    }

    long long sink = 0;
    double ppq = 0.0;

    Guard g;

    for (int iter = 0; iter < 3000; ++iter)
    {
        pattern.setSelectedPattern ((iter / 3) % kNumPatterns);
        pattern.setSwitchMode ((iter / 100) % patswitch::kCount);
        const int n = 1 + (iter % 7) * 331;
        sched.process (pattern, { iter % 211 != 0, ppq, 133.0, 3.0 }, n, events);
        sink += events.count + sched.getPlayingSlot();
        ppq += n * 133.0 / 60.0 / kSr;
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_voice_activity_counters_never_allocate)
{
    VoiceHits hits;
    ActivityMeter meter;
    meter.sync (hits);

    long long sink = 0;
    Guard g;

    for (int iter = 0; iter < 5000; ++iter)
    {
        hits.hit (iter % kMaxRows);
        meter.tick (hits);
        sink += static_cast<long long> (meter.getLevel (iter % kMaxRows) * 100.0f);
    }

    CHECK (g.count() == 0);
    CHECK (sink != 0);
}

TEST (noalloc_midi_input_router_pads_and_reset_never_allocate)
{
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 256;
    Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    Scheduler sched;
    Audition audition;
    Audition::Output out;
    EventList list;
    midiin::Router router;
    midiin::PadList pads;
    sched.prepare (kSr);
    audition.prepare (kSr);

    for (int v = 0; v < kMaxRows; ++v)
        for (int s = 0; s < 16; s += 2)
            pattern.set (v, s, true);

    long sink = 0;
    Guard g;

    for (int b = 0; b < 3000; ++b)
    {
        pads.count = 0;

        for (int k = 0; k < 6; ++k)
            router.handle ({ k * 40, 1 + (b % 3), (b * 7 + k * 5) % 60, 1 + (b + k) % 127, ((b + k) % 4) != 0 }, pattern, pads);

        Transport t { true, b * kBlock * 120.0 / 60.0 / kSr, 120.0 };
        t = router.shift (t, kBlock * 120.0 / 60.0 / kSr);
        audition.process ({}, pattern, sched, kBlock, out);

        for (int i = 0; i < pads.count; ++i)
        {
            const auto& h = pads.hits[static_cast<std::size_t> (i)];
            audition.trigger (h.voice, h.velocity, h.offset, midiin::padLengthSamples (pattern, h.voice, 120.0, kSr), pattern, sched, kBlock, out);
        }

        sched.process (pattern, t, kBlock, list);
        sink += out.notes.count + list.count;
    }

    CHECK (g.count() == 0);
    CHECK (sink > 0);
}

TEST (noalloc_midi_input_on_a_reserved_midibuffer_never_allocates)
{
    trado::Pattern pattern;
    pattern.setNumRows (kMaxRows); // every reserved row active: the worst case for the audio thread
    trado::midiin::Router router;
    trado::midiin::PadList pads;
    juce::MidiBuffer midi, scratch;
    midi.ensureSize (8192);
    scratch.ensureSize (8192);
    const juce::uint8 noteOn[] = { 0x90, 36, 100 }, other[] = { 0x90, 60, 80 }, otherOff[] = { 0x80, 60, 0 }, cc[] = { 0xb0, 7, 90 };

    Guard guard;

    for (int b = 0; b < 200; ++b)
        for (const bool passUnused : { false, true })
        {
            for (int i = 0; i < 16; ++i)
            {
                midi.addEvent (noteOn, 3, i * 4);
                midi.addEvent (other, 3, i * 4 + 1);
                midi.addEvent (cc, 3, i * 4 + 2);
                midi.addEvent (otherOff, 3, i * 4 + 3);
            }

            pads.count = 0;
            trado::midiin::readInput (midi, scratch, 8192, true, passUnused, router, pattern, pads);
            midi.clear();
        }

    CHECK (guard.count() == 0);
}
