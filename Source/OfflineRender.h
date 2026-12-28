#pragma once

#include "Scheduler.h"
#include "SongMode.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace trado
{

/** Offline run of the real Scheduler (SPEC-v2 §12.5 and §12.6, F20 and the host-simulator part of F21). No JUCE, message thread only
    (it allocates its result), never called from processBlock.

    It does NOT reimplement any musical logic: it drives `Scheduler::process` block by block with a simulated transport (as a host
    would: playing from ppq 0 at a constant tempo) and collects what comes out. So swing, humanize, chance, conditions, repeat, flam,
    note length, choke, rates, directions, rotation, per-track lengths and level are exactly the ones of the real engine. `render`
    plays the selected pattern; `renderSong` plays the parts in order as Song mode does. What it does not model: test notes and
    panic, and tempo changes. Muted / not soloed tracks stay silent, as in the plugin, unless `Options::includeMuted` asks for them
    (E11.3, D140). */
namespace offline
{

/** One event as the scheduler emitted it, with its absolute position in samples from the start. */
struct Event
{
    std::int64_t sample = 0;
    int voice = 0;
    int note = 0;
    int velocity = 0; // 0 for a noteOff
    bool isNoteOn = false;
};

/** A paired note, in MIDI ticks. `tickOff > tickOn` always (a note shorter than one tick lasts one tick). */
struct Note
{
    std::int64_t tickOn = 0, tickOff = 0;
    int voice = 0;
    int note = 0;
    int velocity = 0;
};

struct Options
{
    double sampleRate = 48000.0;
    double bpm = 120.0;
    int laps = 1;          // how many times the pattern's length is rendered (used when `bars <= 0`)
    int bars = 0;          // > 0: render `bars * beatsPerBar` quarter notes (matches Song Mode); 0 = use `laps`
    int blockSize = 512;   // like a host buffer; the result does not depend on it beyond +-1 sample
    int ticksPerQuarter = 960;
    double beatsPerBar = 4.0;
    bool includeMuted = false; // muted (or not soloed) tracks are rendered too: the scheduler ignores mute / solo, the pattern is untouched
};

struct Result
{
    std::vector<Event> events;   // in emission order (noteOffs before noteOns on the same sample)
    std::vector<Note> notes;     // events paired and converted to ticks, sorted by tickOn then voice
    std::int64_t lengthSamples = 0; // the rendered span (laps x pattern length); notes may end a little after it
    std::int64_t lengthTicks = 0;

    /** `renderSong` only: where each part came in, in ticks, and its slot. */
    struct Part
    {
        std::int64_t tick = 0;
        int slot = 0;
    };
    std::vector<Part> parts;
};

/** Length of one lap in quarter notes: the selected pattern's steps at the pattern's rate. */
inline double lapPpq (const Pattern& pattern) noexcept
{
    return pattern.getNumSteps() * rate::stepPpq (pattern.getPatternRate());
}

inline std::int64_t samplesToTicks (std::int64_t sample, double sampleRate, double bpm, int ticksPerQuarter) noexcept
{
    return static_cast<std::int64_t> (std::llround (static_cast<double> (sample) / sampleRate * bpm / 60.0 * ticksPerQuarter));
}

namespace detail
{
/** Invalid options clamped: laps 1..64, block 1..65536, tempo 20..400. */
inline Options clamped (Options opt) noexcept
{
    opt.laps = std::min (std::max (opt.laps, 1), 64);
    opt.blockSize = std::min (std::max (opt.blockSize, 1), 65536);
    opt.bpm = std::isfinite (opt.bpm) ? std::min (std::max (opt.bpm, 20.0), 400.0) : 120.0;
    opt.sampleRate = std::isfinite (opt.sampleRate) && opt.sampleRate >= 8000.0 ? opt.sampleRate : 48000.0;
    opt.ticksPerQuarter = std::min (std::max (opt.ticksPerQuarter, 24), 9600);
    opt.beatsPerBar = std::isfinite (opt.beatsPerBar) && opt.beatsPerBar >= 1.0 && opt.beatsPerBar <= 32.0 ? opt.beatsPerBar : 4.0;
    return opt;
}

/** The transport from ppq 0 to `endPpq`. With `song` (the same object as `pattern`) Song mode runs around the scheduler, as in the
    plugin's processBlock; `opt` is already clamped. */
inline Result run (const Pattern& pattern, const Options& opt, double endPpq, Pattern* song)
{
    Result result;
    // A Scheduler is 200 KB and an EventList 28 KB: on the heap, a Windows thread has 1 MB of stack.
    const auto schedulerOwner = std::make_unique<Scheduler>();
    Scheduler& scheduler = *schedulerOwner;
    scheduler.prepare (opt.sampleRate);
    scheduler.setIgnoreMuteSolo (opt.includeMuted);

    const double samplesPerPpq = opt.sampleRate * 60.0 / opt.bpm;
    result.lengthSamples = static_cast<std::int64_t> (std::llround (endPpq * samplesPerPpq));
    result.lengthTicks = samplesToTicks (result.lengthSamples, opt.sampleRate, opt.bpm, opt.ticksPerQuarter);

    // The rendered laps are the slots NOMINALLY in [0, end): a note of the lap after them that a negative offset would bring
    // forward into the span does not come in (the first note of the file is clamped to 0 instead, so a loop of the file plays it once).
    scheduler.setNominalEnd (endPpq);

    const auto listOwner = std::make_unique<EventList>();
    EventList& list = *listOwner;
    songmode::SongMode songMode;
    int playing = -1;
    std::array<bool, static_cast<std::size_t> (kMaxRows)> dropped {}; // the last noteOn of this voice was past the end: so is its noteOff
    std::int64_t position = 0;
    int guard = 0;

    // Main span, then extra blocks only to let the noteOffs still pending come out (no noteOn past the end is kept: a note of the last lap
    // that swing, humanize or a positive offset pushes past the end is cut, as the file ends there).
    for (;;)
    {
        const bool inSpan = position < result.lengthSamples;

        if (! inSpan)
        {
            bool anyPending = false;

            for (int v = 0; v < kMaxRows; ++v)
                anyPending = anyPending || scheduler.isPending (v);

            if (! anyPending || ++guard > 4096)
                break;
        }

        Transport transport;
        transport.playing = true;
        transport.ppq = static_cast<double> (position) / samplesPerPpq;
        transport.bpm = opt.bpm;
        transport.beatsPerBar = opt.beatsPerBar;

        int block = opt.blockSize;

        if (song != nullptr)
        {
            // A block starts on every bar line, so a change of part is on time whatever its switch mode.
            const double nextBar = (std::floor (transport.ppq / opt.beatsPerBar + 1.0e-6) + 1.0) * opt.beatsPerBar;
            block = static_cast<int> (std::min<std::int64_t> (block, std::max<std::int64_t> (1,
                        static_cast<std::int64_t> (std::ceil (nextBar * samplesPerPpq - 1.0e-6)) - position)));
            songMode.beforeBlock (*song, scheduler.getPlayingSlot(), true, transport.ppq, block / samplesPerPpq, opt.beatsPerBar);
        }

        scheduler.process (pattern, transport, block, list);

        if (song != nullptr)
        {
            songMode.afterBlock (*song, scheduler.getPlayingSlot(), scheduler.getSwitchPpq(), transport.ppq, opt.beatsPerBar);

            if (const int slot = scheduler.getPlayingSlot(); slot != playing)
            {
                const auto at = playing < 0 ? std::int64_t { 0 }
                                            : std::max<std::int64_t> (position, std::llround (scheduler.getSwitchPpq() * samplesPerPpq));
                playing = slot;

                if (at < result.lengthSamples)
                    result.parts.push_back ({ samplesToTicks (at, opt.sampleRate, opt.bpm, opt.ticksPerQuarter), slot });
            }
        }

        for (int i = 0; i < list.count; ++i)
        {
            const auto& e = list.events[static_cast<std::size_t> (i)];

            if (e.isCc)
                continue;

            const std::int64_t at = position + e.offset;
            const auto vi = static_cast<std::size_t> (e.voice);

            if (e.isNoteOn)
            {
                dropped[vi] = at >= result.lengthSamples;

                if (dropped[vi])
                    continue;
            }
            else if (dropped[vi])
            {
                dropped[vi] = false;
                continue;
            }

            result.events.push_back ({ at, e.voice, e.note, e.isNoteOn ? e.velocity : 0, e.isNoteOn });
        }

        position += block;
    }

    // Pair noteOn / noteOff per voice (the scheduler keeps one sounding note per voice).
    std::array<int, static_cast<std::size_t> (kMaxRows)> open;
    open.fill (-1);
    std::array<std::int64_t, static_cast<std::size_t> (kMaxRows)> lastEnd {};

    for (const auto& e : result.events)
    {
        const auto vi = static_cast<std::size_t> (e.voice);
        const auto tick = samplesToTicks (e.sample, opt.sampleRate, opt.bpm, opt.ticksPerQuarter);

        if (e.isNoteOn)
        {
            if (open[vi] >= 0) // cannot happen with the scheduler (it cuts first); close it anyway so nothing is left open
            {
                auto& prev = result.notes[static_cast<std::size_t> (open[vi])];
                prev.tickOff = std::max (tick, prev.tickOn + 1);
                lastEnd[vi] = prev.tickOff;
            }

            // A note that would start inside the one-tick minimum of the previous one of the track is pushed to its end, so the
            // pairs of a track never overlap in the file (only possible with events less than a tick apart).
            const auto start = std::max (tick, lastEnd[vi]);
            open[vi] = static_cast<int> (result.notes.size());
            result.notes.push_back ({ start, start + 1, e.voice, e.note, e.velocity });
        }
        else if (open[vi] >= 0)
        {
            auto& n = result.notes[static_cast<std::size_t> (open[vi])];
            n.tickOff = std::max (tick, n.tickOn + 1);
            lastEnd[vi] = n.tickOff;
            open[vi] = -1;
        }
    }

    std::stable_sort (result.notes.begin(), result.notes.end(), [] (const Note& a, const Note& b)
                      { return a.tickOn != b.tickOn ? a.tickOn < b.tickOn : a.voice < b.voice; });
    return result;
}
} // namespace detail

/** Runs `laps` laps of the selected pattern from ppq 0 and returns the events and notes. Invalid options are clamped. The pattern is
    only read (atomics), so it can be rendered while the plugin is playing. */
inline Result render (const Pattern& pattern, Options opt)
{
    opt = detail::clamped (opt);
    const double endPpq = opt.bars > 0
        ? static_cast<double> (std::min (std::max (opt.bars, 1), 256)) * opt.beatsPerBar
        : lapPpq (pattern) * opt.laps;
    return detail::run (pattern, opt, endPpq, nullptr);
}

/** One pass of the whole song from bar 1, as Song mode plays it: one scheduler on one time line, so that humanize, chance,
    conditions and the tracks with their own length follow the position in the song. It selects parts and turns Song mode on in
    `song`: pass a copy. `Options::bars` and `laps` are not used: the parts last their bars (`songmode::songBars`). */
inline Result renderSong (Pattern& song, Options opt)
{
    opt = detail::clamped (opt);
    int bars = 0;

    for (int slot = 0; slot < song.getNumParts(); ++slot)
        bars += songmode::songBars (song, slot, opt.beatsPerBar);

    song.setSongMode (true);
    song.setSelectedPattern (0);
    return detail::run (song, opt, bars * opt.beatsPerBar, &song);
}

} // namespace offline
} // namespace trado
