#pragma once

#include "DrumMap.h"
#include "Pattern.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace trado
{

/** One MIDI event (noteOn, noteOff, or Control Change), positioned in samples from the start of the current block. */
struct NoteEvent
{
    int offset;
    int note;          // MIDI note (0..127), or CC number (0..127) when isCc is true
    bool isNoteOn;     // false for noteOff and CC
    int voice;         // row index, or CC lane index (0..3) when isCc is true
    int velocity = 0;  // noteOn velocity 1..127, 0 for noteOff, or CC value 0..127 when isCc is true
    bool isCc = false; // MIDI Control Change event
    int channel = 0;   // for CC events: 1..16 (0 = unused, notes resolve channel via VoiceChannels)
};

/** Fixed-capacity event list filled by Scheduler::process. Never allocates. */
struct EventList
{
    static constexpr int kCapacity = 1024; // 512 was sized for 14 rows; kMaxRows (32) rows need about twice as much

    std::array<NoteEvent, kCapacity> events {};
    int count = 0;

    static constexpr int kindRank (const NoteEvent& e) noexcept { return e.isCc ? 1 : (e.isNoteOn ? 2 : 0); }

    /** Removes the noteOn of `voice` at `offset` (used when a choke withdraws a note that starts on the same sample). */
    void removeNoteOn (int voice, int offset) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& e = events[static_cast<std::size_t> (i)];

            if (! e.isCc && e.isNoteOn && e.voice == voice && e.offset == offset)
            {
                for (int j = i; j + 1 < count; ++j)
                    events[static_cast<std::size_t> (j)] = events[static_cast<std::size_t> (j + 1)];

                --count;
                return;
            }
        }
    }

    /** Removes the noteOff of `voice` at `offset` (used when a later noteOn cuts the voice before that noteOff was due). */
    void removeNoteOff (int voice, int offset) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& e = events[static_cast<std::size_t> (i)];

            if (! e.isCc && ! e.isNoteOn && e.voice == voice && e.offset == offset)
            {
                for (int j = i; j + 1 < count; ++j)
                    events[static_cast<std::size_t> (j)] = events[static_cast<std::size_t> (j + 1)];

                --count;
                return;
            }
        }
    }

    /** Inserts keeping the list ordered by offset; at equal offsets noteOffs come first, then CCs, then noteOns. Drops when full. */
    void insert (NoteEvent e) noexcept
    {
        if (count >= kCapacity)
            return;

        int i = count++;

        while (i > 0)
        {
            const auto& prev = events[static_cast<std::size_t> (i - 1)];

            if (prev.offset < e.offset || (prev.offset == e.offset && kindRank (prev) <= kindRank (e)))
                break;

            events[static_cast<std::size_t> (i)] = prev;
            --i;
        }

        events[static_cast<std::size_t> (i)] = e;
    }
};

/** Host transport as seen at the start of one block. */
struct Transport
{
    bool playing = false;
    double ppq = 0.0; // quarter notes, may be negative during pre-roll
    double bpm = 120.0;
    double beatsPerBar = 4.0; // quarter notes in a bar (the host's time signature; 4/4 when it gives none)
};

/** Turns (transport, pattern) into note events. No JUCE, no allocation, no locks: safe to call
    from the audio thread and testable anywhere.

    - Every track has its own cursor and its own step length (SPEC-v2 §2): the track's rate, or the pattern's when it follows
      (1/4, 1/8, 1/16 = 0.25 ppq by default, 1/32 and the triplets 1/8T, 1/16T, 1/32T). A step k is read from ppq alone, as
      k = floor(ppq / step), so stops, locates and loops need no special handling. Steps before ppq 0 are never played, so
      pre-roll is silent and step 0 fires exactly when the ppq reaches 0.
    - Which column step k plays: the data is first rotated (the track's rotation shifts the columns to the right, wrapping) and
      then the direction picks the position: forward k mod n, backward n-1-(k mod n), ping-pong over a cycle of 2n-2 steps
      without repeating the ends, random = a stateless hash of (track, k mod n). n is the track's length: its own (F10, 1..64) or the pattern's when it follows. See trackColumn().
    - Note Repeat (1..4) splits a step of the track into n equal parts; each part has its own noteOn (same velocity) and
      its noteOff half a part later. Internally each track walks its own time in slots of 1/12 of its step (12 is divisible by
      1, 2, 3 and 4), so every part of every repeat count lands on an exact slot and each cursor stays an integer. The parts
      therefore scale with the track's rate: a 1/8T step with repeat 3 gives three notes of 1/24 of a beat each.
    - Chance decides per part whether a note sounds, with a stateless hash of (voice, column, part index 0..n-1, lap-aware
      step counter k' of the track before `mod length`): every lap decides again, while the same position of the arrangement
      gives the same answer on every relaunch. 100 always sounds, 0 never.
    - k' is the track's step counter k plus the steps the host has looped back since playback started (D20, host loops): each
      backward jump while playing adds its length, so the passes of a host loop count on like a linear timeline instead of
      replaying the same k (which gave every pass the same chance, condition and humanize answers). A stop resets it, so a
      relaunch from the same place still repeats itself. Chance, conditions and humanize read k'; the column, the swing parity
      and everything else read k.
      With repeat 1 there is a single part (index 0), exactly as before Note Repeat existed. The column is the data column
      (after rotation and direction).
    - Step conditions (SPEC-v2 §10.3) keep no state of their own: the lap is floor(k' / n) with k' the lap-aware step counter and n the
      track's length (its own, or the pattern's), so `1:2` plays on laps 0, 2, 4... and "first" only on lap 0 counted from ppq 0 (a mid-project start does not
      restart the count). With k' (above), the passes of a host loop count as further laps. The condition applies to the whole step
      (its parts share it) and is checked before chance, which decides per part.
    - The noteOn velocity is the cell's velocity (1..127, default 100), or the pattern's accent velocity when the cell has the
      accent bit; humanize velocity then adds a stateless random offset (+/- n) and the result is clamped to 1..127. NoteOffs carry 0.
    - Groove (SPEC-v2 §10.1) only DELAYS: swing delays the odd steps of a track (k odd, counted from ppq 0) by
      (swing - 50) / 50 of a step, together with their repeat parts. The swing is the track's own when it has one (E22.4), else the
      part's; either way at most 75 %, so the longest delay stays half a step plus the humanize; humanize timing adds 0..X ms by a stateless hash of
      (track, k', part). The length of the note does not change. Because a note can be emitted after the block of its step, the
      scheduler works with an EMISSION WINDOW: block by block it emits every slot whose emitted time (nominal + delay) falls in
      [end of previous block, end of this block). The windows tile the timeline, so nothing is lost or doubled; the per-track
      candidates are sorted by emitted time before they go through the retrigger/cut logic. After a start or a jump the window
      starts at the new position and slots nominally before it are never played; a stop drops delayed notes not yet emitted
      (their noteOn never went out, so nothing hangs).
    - Time offset (E33, D90, D92): every note of a step moves by the step's offset (its cell, so its part's) plus the track's (common to
      every part), -126..+126 ms, converted with the block's tempo like flam and humanize. It moves the whole step: every Note Repeat part,
      the hit and, because the grace note is placed from the hit's emitted time, the flam grace note. emitted = nominal + swing + humanize
      + offset; the note length, the beat emphasis, chance, conditions, Note Repeat and the lap count do not change (they read the NOMINAL
      slot). Because a note can now also come EARLY, the emission window looks back by the largest delay (swing + humanize + 126 ms) and
      the slot loop looks ahead past the block end by the largest advance (126 ms + flam time): fixed worst cases, no scan of the cells.
      A note never sounds before max(restart point, ppq 0) (the "floor"): the first note of a track at or after the restart point whose
      emitted time would fall before the floor is CLAMPED to it (so the first beat after a start or a jump is not lost); a later one of the
      same track that would also fall before it is dropped (no pile-up on one sample), and so is the clamped one when the track already
      sent, before the jump, a hit of a slot at or after where the old time line stopped (an advanced note across a host loop seam: one
      note there, not two). Part changes are decided by nominal time as always: an advanced first note of the new part goes out before the boundary
      with the new part's cells, a laid-back last note of the old part after it with the old part's. What was sent ahead stays sent: in
      the immediate mode (or with a selection made less than the advance before a bar / pattern end), a note of the old part already sent
      ahead is the one that sounds, and the new part's notes due before the moment it was known are not played.
    - Groove per part (D81, E31.8): swing, humanize (velocity and timing), beat emphasis, accent velocity, note length and flam time are
      the part's, and every slot uses the groove of the part it belongs to (the one `slotFor` gives its NOMINAL time, below), whichever
      block emits it, so its emitted time is the same in every block that looks at it. A block reads at most three parts (the one before
      the last switch, the playing one and the target), and the window looks back by the LARGEST delay of the three (and ahead by the
      largest flam time), so a part change between grooves neither loses nor doubles a note. With the same groove in every part the result
      is exactly the one of a single groove.
    - Note length (SPEC-v2 §12.3): the noteOff comes `len` % of a part after the noteOn (10..100, default 50 = half a part, as before
      the setting existed). The value is the track's own, or the part's when the track follows; with Note Repeat the part is the
      step divided by n, so the length scales with it. The length is measured from the noteOn and does not include the swing /
      humanize delay. At 100 % the noteOff lands where the next part of the same track starts, and the usual rule (the cut noteOff
      goes first at the same offset) keeps it ahead. At least one sample.
    - Level (SPEC-v2 §12.4): the velocity of a note is (cell velocity, or the accent velocity) x the track level (0..150 %, rounded,
      100 = unchanged), then the beat emphasis (E22.5) adds N on a quarter note and N / 2 on the off-beat 8th (by the NOMINAL time of
      each Note Repeat part, before swing and humanize), then humanize velocity adds its offset, then the result is clamped to 1..127
      (level 0 gives 1, never 0, unless the emphasis lifts it).
    - Flam (SPEC-v2 §12.4): a cell with the flam bit adds a grace note on the same note, `flamTime` ms (5..50, of the part) BEFORE
      the hit's emitted time (so after swing and humanize delays), with 60 % of the hit's final velocity (at least 1) and a length of
      min(note length, flam time), i.e. it ends where the hit starts (the usual cut also guarantees the noteOff first). Only the first
      Note Repeat part gets one. Chance, condition, mute / solo decide for the pair together (they are decided for the part); the choke
      treats the grace note as any noteOn, so it cuts the group from its own instant. The grace note is a candidate with its own emitted
      time, so the window logic is the same, but the slot loop looks `flamTime` past the block end: the hit of such a slot is due in a
      later block, its grace note may be due in this one. A grace note that would fall before max(restart point, ppq 0) is OMITTED (not
      moved): the first step after a start or a jump, and anything in the pre-roll, plays without it, in every block size alike.
    - noteOn lands on the exact sample of the part inside the block; its noteOff `len` % of a part later (default half).
      The noteOff may fall in a later block, so there is one pending noteOff per voice.
    - Parts (SPEC-v2 §10.3, D55): the scheduler plays one slot (`playingSlot`) and follows `pattern.getSelectedPattern()` at the boundary the
      pattern's switch mode names: the next bar line (multiples of `beatsPerBar` from ppq 0), the next multiple of the playing pattern's
      length at the pattern rate, or the start of the block (immediate, which first releases the notes still ringing). The slot is chosen
      per slot of the time grid by its NOMINAL time: >= the boundary reads the new pattern, earlier ones the old one (also when a swing
      or humanize delay emits them after the boundary), so the change is exact to the sample and never splits a step. It is committed at
      the end of the block that contains the boundary. A stop, a start or a jump takes the selected slot at once (nothing is pending
      then). The decision is stateless apart from the three members below, and no note is ever left hanging: pending noteOffs follow
      their notes whatever pattern comes next.
    - Pending noteOffs are flushed (at offset 0) when the transport stops and when the ppq jumps
      (locate or loop), so no note is left hanging. After a jump every cursor is re-seeked from the new ppq; a cursor is also
      re-seeked when its track's rate changes while playing.
    - A noteOff releases the note its noteOn used, even if the voice was reassigned meanwhile.
    - Only the active rows (Pattern::getNumRows, D70) schedule notes; a note still sounding on a row that stops being active ends as usual.
    - Muted voices (or all but the soloed ones) schedule no new notes; notes already sounding still end.
    - Hidden tracks (a view setting) play exactly like visible ones.
    - Choke groups (SPEC-v2 §12.2): when a track of a group fires a noteOn, every other track of the same group that still has a
      pending noteOff is released at that offset, before the noteOn (its pending noteOff is cleared, so there are no orphan or double
      noteOffs). Candidates of all tracks are therefore merged in emitted-time order before they go out; the choke acts on the
      emitted time, so swing / humanize delays are respected, and works across blocks because the pending state persists. A muted
      (or not soloed) track fires nothing, so it does not choke. If the victim's own noteOn falls on the same sample, the later one
      wins: the earlier noteOn is withdrawn. Hidden tracks choke like visible ones.
    - Retriggering a voice that still has a pending noteOff cuts it first (noteOff, then noteOn at
      the same offset); this also cuts the previous part of a ratchet if it is still sounding. Known limit (D92): two noteOns of one
      track on the very same sample (humanize, or step offsets that cross) leave the cut noteOff ahead of both noteOns; it predates E33
      and is kept as is, since the regression hashes pin it.
    - Event budget: each noteOn takes at most 2 events (cut noteOff + noteOn) and the final pass may still add
      one noteOff per voice, so kMaxRows slots are kept in reserve. When the list is full, further
      noteOns are dropped but pending noteOffs are never lost: no note can hang. Tracks are processed one after the
      other, so with a list that is too small the later tracks lose their notes first. */
class Scheduler
{
public:
    Scheduler() noexcept
    {
        pendingOff.fill (kNone);
        lastSentSlot.fill (-kNever);
    }

    static constexpr double kStepPpq = 0.25;

    /** Time grid used to place the parts of a step. */
    static constexpr int kSlotsPerStep = 12;
    static constexpr double kSlotPpq = kStepPpq / kSlotsPerStep;
    static_assert (kSlotsPerStep % 1 == 0 && kSlotsPerStep % 2 == 0 && kSlotsPerStep % 3 == 0 && kSlotsPerStep % 4 == 0,
                   "every repeat count must divide the slot grid");
    static_assert (cell::kMaxRepeat == 4, "revisit kSlotsPerStep if the repeat range changes");

    /** Largest ppq mismatch between the expected and the reported block start that still counts
        as continuous playback (absorbs host rounding and small tempo changes). */
    static constexpr double kJumpTolerancePpq = 0.01;

    /** The largest time offset of a note either way: step + track, 63 + 63 ms. The emission window always reaches this far
        back and ahead, whatever the cells hold (a fixed worst case: nothing is scanned per block). */
    static constexpr int kMaxOffsetMs = 2 * nudge::kMaxMs;
    static_assert (-2 * nudge::kMinMs == kMaxOffsetMs, "the offset range must be symmetric for one window bound to cover both ways");

    /** Slots nominally at or after `ppq` are never played (the offline render ends its last lap there, so an advanced note of the lap after
        it does not come in). By default there is no end. Not for the audio thread's use: the plugin never sets it. */
    void setNominalEnd (double ppq) noexcept { nominalEnd = ppq; }

    /** Every track counts as audible, whatever its mute and solo say: the offline render uses it to write the muted tracks into a
        .mid. A mask over the pattern's mute / solo: the pattern itself is not copied or changed. Off by default; the plugin never sets it. */
    void setIgnoreMuteSolo (bool ignore) noexcept { ignoreMuteSolo = ignore; }

    /** Semitones added to every note this scheduler starts from now on (clamped to 0..127; E11.3, D140). The noteOff carries the note its noteOn
        had, so changing it while a note sounds leaves nothing hanging. The processor sets it every block from the pattern; the offline render
        never does, so an exported .mid is not transposed. */
    void setTranspose (int semitones) noexcept { transpose = semitones; }

    /** Stateless "does this part sound?" for a chance of 0..100 %. Pure function of its arguments (a
        splitmix64-style mix), so there is nothing to reset or share between threads. `repeat` is the index
        of the part inside its step (0..n-1). `step` is the track's absolute step counter k (before `mod length`),
        so every lap of the pattern decides again while the same position of the arrangement always gives the
        same answer. */
    static bool chancePasses (int voice, int column, int repeat, int chance, std::int64_t step = 0) noexcept
    {
        if (chance >= 100)
            return true;

        if (chance <= 0)
            return false;

        std::uint64_t x = (static_cast<std::uint64_t> (static_cast<std::uint32_t> (voice)) << 40)
                        ^ (static_cast<std::uint64_t> (static_cast<std::uint32_t> (column)) << 8)
                        ^ static_cast<std::uint64_t> (static_cast<std::uint32_t> (repeat));
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        x ^= x >> 31;

        // Second round folds in the step counter (kept apart from the first so it cannot cancel the other fields).
        x ^= static_cast<std::uint64_t> (step) * 0xff51afd7ed558ccdull;
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        x ^= x >> 31;

        return static_cast<int> (x % 100u) < chance;
    }

    /** Stateless hash of (voice, position) used by the random direction: the same inputs always give the same value. */
    static std::uint64_t positionHash (int voice, int position) noexcept
    {
        std::uint64_t x = (static_cast<std::uint64_t> (static_cast<std::uint32_t> (voice)) << 32)
                        ^ static_cast<std::uint64_t> (static_cast<std::uint32_t> (position));
        x += 0xd1b54a32d192ed03ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    /** Stateless hash of (voice, step counter, part) for humanize: same position, same jitter, on every relaunch. */
    static std::uint64_t humanizeHash (int voice, std::int64_t step, int part) noexcept
    {
        std::uint64_t x = (static_cast<std::uint64_t> (static_cast<std::uint32_t> (voice)) << 56)
                        ^ (static_cast<std::uint64_t> (step) << 2) ^ static_cast<std::uint64_t> (static_cast<std::uint32_t> (part) & 3u);
        x += 0xa0761d6478bd642full;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    /** The data column that step `k` (counted from ppq 0, k >= 0) plays on a track of `n` steps, the track's own length or the pattern's.
        The rotation (steps to the right) is applied to the data, then the direction chooses the position.
        Pure function: no state, so it also serves the UI's playhead. */
    static int trackColumn (int voice, std::int64_t k, int n, int dir, int rotation) noexcept
    {
        if (n <= 1)
            return 0; // a one-step track has a single column (and a ping-pong cycle of 2n-2 = 0 steps would divide by zero)

        int position = 0; // index into the (rotated) data

        switch (dir)
        {
            case direction::kBackward:
                position = n - 1 - static_cast<int> (k % n);
                break;

            case direction::kPingPong:
            {
                const int period = 2 * n - 2; // up and down without repeating the ends
                const int m = static_cast<int> (k % period);
                position = m < n ? m : period - m;
                break;
            }

            case direction::kRandom:
                position = static_cast<int> (positionHash (voice, static_cast<int> (k % n)) % static_cast<std::uint64_t> (n));
                break;

            default:
                position = static_cast<int> (k % n);
                break;
        }

        // rotated[position] = data[(position - rotation) mod n]
        return ((position - rotation) % n + n) % n;
    }

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        reset();
    }

    /** Forgets the position and drops pending noteOffs WITHOUT emitting them. */
    void reset() noexcept
    {
        pendingOff.fill (kNone);
        hasPosition = false;
        loopTicks = 0;
        lastSentSlot.fill (-kNever);
        seamSent.fill (false);
        resetCcMemory();
    }

    /** Panic: emits (at offset 0) a noteOff for every pending note and forgets them, so no noteOff is left
        orphaned. Playback position is kept: if the transport keeps running, new notes continue as usual. */
    void panic (EventList& out) noexcept { flushPending (out); }

    /** Cuts one voice: if it has a pending noteOff, emits it at `offset` (0 by default; never later than the offset it already had)
        and clears it. Call it BEFORE process() (pending offsets are relative to the start of the block about to be processed).
        Returns true if it cut. */
    bool cut (int voice, EventList& out, int offset = 0) noexcept
    {
        auto& pending = pendingOff[static_cast<std::size_t> (voice)];

        if (pending == kNone)
            return false;

        out.insert ({ std::min (offset, pending), pendingNote[static_cast<std::size_t> (voice)], false, voice });
        pending = kNone;
        return true;
    }

    /** The part (0..kNumPatterns-1) the last block played. */
    int getPlayingSlot() const noexcept { return playingSlot; }

    /** Where (nominal ppq) the playing part took over from the one before; a huge negative number when it has played "forever" (since a
        start, a jump or a stop). Song mode (E61.7) counts the part's bars from it. */
    double getSwitchPpq() const noexcept { return switchPpq; }

    /** True if the voice has a noteOff still to come (a note is sounding). */
    bool isPending (int voice) const noexcept { return pendingOff[static_cast<std::size_t> (voice)] != kNone; }

    void process (const Pattern& pattern, const Transport& transport, int numSamples, EventList& out,
                  double linkBoundary = -1.0, int linkTarget = -1) noexcept
    {
        out.count = 0;

        const bool valid = transport.playing && sampleRate > 0.0 && numSamples > 0
                        && std::isfinite (transport.ppq) && std::isfinite (transport.bpm) && transport.bpm > 0.0;

        if (! valid)
        {
            flushPending (out);
            hasPosition = false;
            loopTicks = 0; // a relaunch from the same place gives the same answers
            lastSentSlot.fill (-kNever); // a start is not a seam: its first notes are clamped, never suppressed
            seamSent.fill (false);
            resetCcMemory(); // resend initial CC value on next start
            followSelection (pattern);
            return;
        }

        const double ppqPerSample = transport.bpm / 60.0 / sampleRate;
        const double blockEnd = transport.ppq + numSamples * ppqPerSample;

        if (hasPosition && std::abs (transport.ppq - expectedPpq) > kJumpTolerancePpq)
        {
            // A jump back while playing (a host loop) counts on: the laps of the loop are new laps for chance, conditions and humanize.
            if (transport.ppq < expectedPpq)
                loopTicks += std::llround ((expectedPpq - transport.ppq) * kTicksPerBeat);

            flushPending (out);
            hasPosition = false;
            // a track that already sent a hit of a slot at or after where the old time line stopped (an advanced note from past the
            // seam) gets no clamped first note after the jump: one note at the seam, not two.
            for (std::size_t v = 0; v < seamSent.size(); ++v)
                seamSent[v] = lastSentSlot[v] >= expectedPpq - kEps;

            lastSentSlot.fill (-kNever); // the new time line starts counting again
            resetCcMemory();             // after a jump/loop, emit the landing step's CC value
        }
        else if (! hasPosition)
        {
            seamSent.fill (false); // the first block after prepare / reset
        }

        if (! hasPosition)
        {
            followSelection (pattern);
            anchorPpq = transport.ppq; // nothing before the (re)start point is played, however late it would have been emitted
            windowStart = transport.ppq;
            hasPosition = true;
        }

        expectedPpq = blockEnd;

        // Pattern change: where, if anywhere, the selected pattern takes over inside or after this block.
        const int target = pattern.getSelectedPattern();
        double boundary = kNever;

        if (target != playingSlot)
        {
            const int mode = pattern.getSwitchMode();
            double period = 0.0; // 0 = at once

            if (mode == patswitch::kBar)
                period = (std::isfinite (transport.beatsPerBar) && transport.beatsPerBar > 0.0) ? transport.beatsPerBar : 4.0;
            else if (mode == patswitch::kPatternEnd)
                period = pattern.getNumStepsAt (playingSlot) * rate::stepPpq (pattern.getPatternRateAt (playingSlot)); // its length at ITS rate

            if (target == linkTarget && linkBoundary >= 0.0)
                boundary = std::max (transport.ppq, linkBoundary);
            else if (period > 0.0)
                boundary = std::ceil ((transport.ppq - kEps) / period) * period;
            else
            {
                boundary = transport.ppq;
                flushPending (out); // immediate: release the notes of the old pattern first
            }
        }

        // The time line of this block in (at most) three SEGMENTS by nominal time: before the last switch (prevSlot), from it (playingSlot) and
        // from the pending boundary (target). A slot of the time grid belongs to the segment of its nominal time and reads that part.
        const auto segmentOf = [&] (double nominalPpq) noexcept
        {
            return nominalPpq >= boundary - kEps ? std::size_t { 2 } : (nominalPpq >= switchPpq - kEps ? std::size_t { 1 } : std::size_t { 0 });
        };

        const bool anySolo = pattern.anySolo();
        const double bpmPerSecond = transport.bpm / 60.0; // ppq per second
        const double floorPpq = std::max (anchorPpq, 0.0); // nothing sounds before this: a grace note is omitted, an advanced hit clamped
        const double offsetReachPpq = kMaxOffsetMs * 0.001 * bpmPerSecond; // how far an offset may move a note, either way, at this tempo

        // Groove and rate per part: every slot plays with the groove of the part of its segment, one of these three (the
        // part before the last switch, the playing one and the target; some may be the same part). Read once per block, like the rest.
        const std::array<int, kActiveParts> activeParts { prevSlot, playingSlot, target };
        const std::array<double, kActiveParts> segmentFrom { -kNever, switchPpq, boundary }; // where each segment starts (nominal time)
        std::array<PartTiming, kActiveParts> timing {};
        double flamLookaheadPpq = 0.0; // the largest flam time of the three: how far past the block end a grace note may come from

        for (std::size_t i = 0; i < kActiveParts; ++i)
        {
            auto& t = timing[i];
            t.groove = pattern.getGrooveAt (activeParts[i]);
            t.timingMaxPpq = t.groove.humanizeTiming * 0.001 * bpmPerSecond;
            t.flamPpq = t.groove.flamTime * 0.001 * bpmPerSecond; // how early the grace note comes
            t.flamSamples = std::max (1, static_cast<int> (std::lround (t.flamPpq / ppqPerSample)));
            flamLookaheadPpq = std::max (flamLookaheadPpq, t.flamPpq);
        }

        const int numRows = pattern.getNumRows();

        for (int v = numRows; v < kMaxRows; ++v)
            candidateCount[static_cast<std::size_t> (v)] = 0; // a row that is not active fires nothing

        for (int v = 0; v < numRows; ++v)
        {
            const auto vi = static_cast<std::size_t> (v);

            // The step grid of this track in each segment: its own rate in all three, or the rate of each segment's part when it
            // follows ("Part"). Steps are counted from ppq 0 on every grid (absolute time, no phase origin), so a part that enters at another
            // rate simply reads its own grid from the boundary on.
            std::array<SegmentGrid, kActiveParts> grid {};
            double maxDelayPpq = 0.0; // the largest delay of the three parts: the window looks back that far, so no part's late note is lost

            for (std::size_t i = 0; i < kActiveParts; ++i)
            {
                auto& g = grid[i];
                g.stepsPerBeat = rate::stepsPerBeat (pattern.getEffectiveRateAt (activeParts[i], v));
                g.slotsPerBeat = g.stepsPerBeat * kSlotsPerStep; // exact integer: the slot grid of this track in that part
                g.stepPpq = 1.0 / g.stepsPerBeat;
                g.swingPpq = (pattern.getEffectiveSwingAt (activeParts[i], v) - groove::kMinSwing) / 50.0 * g.stepPpq; // delay of the odd steps (the track's own, or the part's)
                g.lengthFraction = pattern.getEffectiveNoteLengthAt (activeParts[i], v) / 100.0; // of a part; 50 % = half a part, exactly (0.5)
                g.loopSteps = (loopTicks * g.stepsPerBeat + kTicksPerBeat / 2) / kTicksPerBeat; // the host's loops, in steps of this grid
                maxDelayPpq = std::max (maxDelayPpq, g.swingPpq + timing[i].timingMaxPpq);
            }

            maxDelayPpq += offsetReachPpq; // a laid-back offset delays too, by up to 126 ms in any part

            const int trackLevel = pattern.getLevel (v);
            const int trackOffsetMs = pattern.getTrackOffset (v); // common to every part

            const int dir = pattern.getDirection (v);
            const int rotation = pattern.getRotation (v);
            const bool audible = ignoreMuteSolo || pattern.isAudible (v, anySolo);
            candidateCount[vi] = 0;

            if (! audible)
                continue; // a muted track neither plays nor chokes

            // Emission window: a slot is emitted in the block that contains its EMITTED time (nominal time + delay + offset), which can
            // be later or  earlier than the block of its step. Every slot has exactly one emitted time, and the windows of consecutive
            // blocks tile the timeline, so a slot is neither lost nor played twice. Only slots whose nominal time lies in
            // [windowStart - maxDelay, blockEnd + advance) can be due: maxDelay is the largest swing + humanize of the three parts plus the
            // largest positive offset, the advance the largest negative offset plus the largest flam time (a grace note comes before its
            // hit, so a slot whose hit is due in a later block may have its grace note in this one).
            const double from = std::max (windowStart - maxDelayPpq, anchorPpq);
            const double until = std::min (blockEnd + flamLookaheadPpq + offsetReachPpq, nominalEnd);
            auto& trackCandidates = candidates[vi];

            // Insert keeping the candidates ordered by emitted time (humanize and offsets can reorder neighbours, and a grace note comes
            // before its hit).
            const auto addCandidate = [&] (double ppq, int vel, int length, double nominalPpq) noexcept
            {
                if (candidateCount[vi] >= kMaxCandidates)
                    return; // bounded: never grows

                int i = candidateCount[vi]++;

                while (i > 0 && trackCandidates[static_cast<std::size_t> (i - 1)].ppq > ppq)
                {
                    trackCandidates[static_cast<std::size_t> (i)] = trackCandidates[static_cast<std::size_t> (i - 1)];
                    --i;
                }

                trackCandidates[static_cast<std::size_t> (i)] = { ppq, vel, length, nominalPpq };
            };

            // has a slot of this track at or after the floor already sounded in this block's walk? Only the first one may be clamped
            // to the floor. All the slots that can be clamped are walked in the block that contains the floor, from the floor on and in
            // nominal order, so the answer is the same whatever the block size.
            bool soundedFromFloor = false;

            // The segments one after the other, each on its own grid: a slot is looked at in the segment of its nominal time only, so
            // with the same rate in every part every slot is visited once, in the same order as with a single grid.
            for (std::size_t seg = 0; seg < kActiveParts; ++seg)
            {
                const auto& g = grid[seg];
                const int patternSlot = activeParts[seg];
                const auto& partTiming = timing[seg];
                const auto& groove = partTiming.groove;
                const int trackSteps = pattern.getEffectiveLengthAt (patternSlot, v); // the track's own length, or that pattern's when it follows
                if (segmentFrom[seg] >= until - kEps)
                    break; // this segment (and the next) starts after everything the block looks at

                // The first slot of the window, or one slot before the segment starts (the slots before it are skipped by segmentOf below,
                // so float rounding can never skip one). With a single grid this is exactly the old first slot and the old order.
                const std::int64_t windowFirst = std::max<std::int64_t> (0, static_cast<std::int64_t> (std::ceil ((from - kEps) * g.slotsPerBeat)));
                const std::int64_t firstSlot = segmentFrom[seg] > from
                    ? std::max (windowFirst, static_cast<std::int64_t> (std::ceil ((segmentFrom[seg] - kEps) * g.slotsPerBeat)) - 1)
                    : windowFirst;

                // The column and the cell of the step being walked, read once per step (the window now spans more slots, E33).
                std::int64_t cachedStep = -1;
                int column = 0;
                CellValue cellValue {};

                for (std::int64_t slot = firstSlot;; ++slot)
                {
                    // One division of integers-as-doubles: exact for whole steps at 1/4, 1/8, 1/16 and 1/32.
                    const double slotPpq = static_cast<double> (slot) / g.slotsPerBeat;

                    if (slotPpq >= until - kEps)
                        break;

                    if (const auto at = segmentOf (slotPpq); at != seg)
                    {
                        if (at > seg)
                            break; // the next segment reads it, on its own grid

                        continue; // still before this segment
                    }

                    const int slotInStep = static_cast<int> (slot % kSlotsPerStep);

                    if (slotInStep % 3 != 0 && slotInStep % 4 != 0)
                        continue; // no part of any repeat count (1..4: every 12, 6, 4 or 3 slots) starts here

                    const std::int64_t step = slot / kSlotsPerStep;
                    const std::int64_t lapStep = step + g.loopSteps; // k': counts on through host loops (chance, condition, humanize)

                    if (step != cachedStep)
                    {
                        cachedStep = step;
                        column = trackColumn (v, step, trackSteps, dir, rotation);
                        cellValue = pattern.getCellAt (patternSlot, v, column); // one load: on flag, velocity, chance, repeat and accent agree
                    }

                    if (! cellValue.on)
                    {
                        slot = (step + 1) * kSlotsPerStep - 1; // the rest of this step is off too
                        continue;
                    }

                    // Step condition (stateless): lap = floor(k / the track's length) from the track's absolute step counter; applies to the
                    // whole step, so all its Note Repeat parts share the answer. Combined with chance (both must pass).
                    if (cellValue.condition != condition::kAlways && ! condition::passes (cellValue.condition, lapStep / trackSteps))
                        continue;

                    // A part of a step with n parts starts every 12/n slots.
                    const int slotsPerPart = kSlotsPerStep / cellValue.repeat;

                    if (slotInStep % slotsPerPart != 0)
                        continue;

                    const int part = slotInStep / slotsPerPart;

                    if (! chancePasses (v, column, part, cellValue.chance, lapStep))
                        continue;

                    // Timing groove: swing delays the second step of every pair (and its parts with it); humanize adds a
                    // small random delay. Both only delay.
                    double delayPpq = (step % 2 != 0) ? g.swingPpq : 0.0;
                    int velocity = level::scale (cellValue.accent ? groove.accentVelocity : cellValue.velocity, trackLevel) // level 100 = unchanged
                                 + groove::beatEmphasis (slot, g.slotsPerBeat, groove.beatEmphasis); // by the nominal time of the part

                    if (groove.humanizeTiming > 0 || groove.humanizeVelocity > 0)
                    {
                        const auto h = humanizeHash (v, lapStep, part);

                        if (groove.humanizeTiming > 0)
                            delayPpq += static_cast<double> (h & 0xffffu) / 65535.0 * partTiming.timingMaxPpq;

                        if (groove.humanizeVelocity > 0)
                            velocity += static_cast<int> ((h >> 32) % static_cast<std::uint64_t> (2 * groove.humanizeVelocity + 1)) - groove.humanizeVelocity;
                    }

                    // Time offset: the step's (its part's cell) plus the track's, in ms at this block's tempo; the whole step
                    // moves, every part of it. With both at 0 this adds exactly 0.0, so the emitted time is the one it always was.
                    double emitPpq = slotPpq + delayPpq + (trackOffsetMs + cellValue.offsetMs) * 0.001 * bpmPerSecond;

                    const bool firstFromFloor = ! soundedFromFloor;
                    soundedFromFloor = true;

                    if (emitPpq < floorPpq - kEps)
                    {
                        // Advanced before the restart point (or ppq 0): only the track's first note from the floor on plays, at the floor,
                        // and not even that one when the track already sent a note from beyond the seam just before the jump.
                        if (! firstFromFloor || seamSent[vi])
                            continue;

                        emitPpq = floorPpq;
                    }

                    const int clampedVelocity = std::min (cell::kMaxVelocity, std::max (cell::kMinVelocity, velocity));

                    // The note lasts `lengthFraction` of a part of ITS grid (default half; at least one sample); the delay does not change it.
                    // A note that starts before a part change and rings past it keeps that length (its pending noteOff), unless the next
                    // noteOn of the track or a choke cuts it, as always.
                    const int noteLength = std::max (1, static_cast<int> (std::lround (g.stepPpq / cellValue.repeat * g.lengthFraction / ppqPerSample)));

                    // Flam: the grace note belongs to the first part of the step and anticipates the hit by the flam time. It
                    // is decided on its own emitted time, so it falls in the same window that tiles the timeline as everything else. When
                    // there is no room to anticipate (the hit is the first thing after a start or a jump, or in pre-roll) it is omitted.
                    if (cellValue.flam && part == 0)
                    {
                        const double gracePpq = emitPpq - partTiming.flamPpq;

                        if (gracePpq >= floorPpq - kEps && gracePpq >= windowStart - kEps && gracePpq < blockEnd - kEps)
                            addCandidate (gracePpq, std::min (cell::kMaxVelocity, std::max (cell::kMinVelocity, level::scale (clampedVelocity, flam::kGracePercent))),
                                          std::min (noteLength, partTiming.flamSamples), -kNever); // a grace note is never a seam note
                    }

                    if (emitPpq < windowStart - kEps || emitPpq >= blockEnd - kEps)
                        continue; // due in an earlier or a later block

                    addCandidate (emitPpq, clampedVelocity, noteLength, slotPpq);
                }
            }
        }

        // Second pass: walk the candidates of every track in emitted-time order (ties: lower track first), so a choke sees the notes
        // of the other tracks exactly as they stand at that moment.
        std::array<int, static_cast<std::size_t> (kMaxRows)> next {}, chokeGroup {}, noteOnAt {}; // chokeGroup stays 0 past the active rows
        noteOnAt.fill (kNone);

        for (int v = 0; v < numRows; ++v)
            chokeGroup[static_cast<std::size_t> (v)] = pattern.getChoke (v);

        for (;;)
        {
            int v = -1;

            for (int u = 0; u < numRows; ++u)
            {
                const auto ui = static_cast<std::size_t> (u);

                if (next[ui] < candidateCount[ui] && (v < 0 || candidates[ui][static_cast<std::size_t> (next[ui])].ppq
                                                                    < candidates[static_cast<std::size_t> (v)][static_cast<std::size_t> (next[static_cast<std::size_t> (v)])].ppq))
                    v = u;
            }

            if (v < 0)
                break;

            const auto vi = static_cast<std::size_t> (v);
            const auto& cand = candidates[vi][static_cast<std::size_t> (next[vi]++)];

            // Keep room for this pair plus the noteOffs the final pass may still have to add. (A choke cut only releases a
            // noteOff the reserve already covers.)
            if (out.count + 2 > EventList::kCapacity - kMaxRows)
                break;

            const int offset = clampOffset (static_cast<int> (std::lround ((cand.ppq - transport.ppq) / ppqPerSample)), numSamples);
            const int note = std::min (127, std::max (0, pattern.getNote (v) + transpose));
            auto& pending = pendingOff[vi];

            if (pending != kNone)
            {
                // Normal case: the old note ends where scheduled; if that is later than this
                // step, cut it here so noteOff always precedes the new noteOn.
                add (out, { std::min (pending, offset), pendingNote[vi], false, v });
            }

            // Choke: the other tracks of the group that still have a note pending are released here, before this
            // noteOn (noteOffs sort first at equal offsets). A note that ends earlier keeps its own noteOff time. If the victim
            // started at this very sample, its noteOn is withdrawn instead (the later one wins), so no noteOff can precede its noteOn.
            if (chokeGroup[vi] != 0)
            {
                for (int u = 0; u < numRows; ++u)
                {
                    const auto ui = static_cast<std::size_t> (u);

                    if (u == v || chokeGroup[ui] != chokeGroup[vi] || pendingOff[ui] == kNone)
                        continue;

                    if (noteOnAt[ui] == offset)
                        out.removeNoteOn (u, offset);
                    else
                        add (out, { std::min (pendingOff[ui], offset), pendingNote[ui], false, u });

                    pendingOff[ui] = kNone;
                    noteOnAt[ui] = kNone;
                }
            }

            add (out, { offset, note, true, v, cand.velocity });
            pending = offset + cand.noteLength;
            pendingNote[vi] = note;
            noteOnAt[vi] = offset;

            lastSentSlot[vi] = std::max (lastSentSlot[vi], cand.slotPpq); // how far ahead this track has sent its hits (the seam rule)
        }

        // CC automation lanes (up to 4). Independent of track mute/solo, runs on each segment's part rate and swing,
        // respects the noteOff reserve (kMaxRows) so a pending noteOff is never dropped.
        processCcLanes (pattern, transport, numSamples, ppqPerSample, blockEnd, floorPpq, activeParts, segmentFrom, timing, segmentOf, out);

        windowStart = blockEnd;

        if (boundary < blockEnd - kEps)
        {
            prevSlot = playingSlot;
            playingSlot = target;
            switchPpq = boundary;
        }

        // Emit the noteOffs that fall inside this block; move the rest into the next one (also of a row that is no longer active).
        for (int v = 0; v < kMaxRows; ++v)
        {
            auto& pending = pendingOff[static_cast<std::size_t> (v)];

            if (pending == kNone)
                continue;

            if (pending < numSamples)
            {
                add (out, { pending, pendingNote[static_cast<std::size_t> (v)], false, v });
                pending = kNone;
            }
            else
            {
                pending -= numSamples;
            }
        }
    }

private:
    static constexpr int kNone = -1;
    static constexpr double kEps = 1.0e-9; // ppq: float slack when comparing step positions
    static constexpr double kNever = 1.0e300;
    static constexpr std::int64_t kTicksPerBeat = 24; // a whole number of steps at every rate (1, 2, 4, 8, 3, 6, 12 per beat)
    static constexpr std::size_t kActiveParts = 3;    // parts a block may read: before the last switch, playing, target

    /** The step grid of one track in one segment: from the track's own rate, or from the rate of the segment's part. */
    struct SegmentGrid
    {
        int stepsPerBeat = 4;
        int slotsPerBeat = 4 * kSlotsPerStep;
        double stepPpq = 0.25;
        double swingPpq = 0.0;       // delay of the odd steps
        double lengthFraction = 0.5; // note length, of a part
        std::int64_t loopSteps = 0;  // the host's loops, in steps of this grid
    };

    /** The groove of one active part, with what the block derives from it at its tempo. */
    struct PartTiming
    {
        groove::Settings groove;
        double timingMaxPpq = 0.0; // humanize timing, at most
        double flamPpq = 0.0;      // how early a grace note comes
        int flamSamples = 1;
    };

    /** Nothing is pending: the playing slot is the selected one, and has been "forever". */
    void followSelection (const Pattern& pattern) noexcept
    {
        playingSlot = prevSlot = pattern.getSelectedPattern();
        switchPpq = -kNever;
    }

    static int clampOffset (int offset, int numSamples) noexcept
    {
        return std::min (std::max (offset, 0), numSamples - 1);
    }

    static void add (EventList& out, NoteEvent e) noexcept { out.insert (e); }

    void flushPending (EventList& out) noexcept
    {
        for (int v = 0; v < kMaxRows; ++v)
        {
            auto& pending = pendingOff[static_cast<std::size_t> (v)];

            if (pending != kNone)
            {
                add (out, { 0, pendingNote[static_cast<std::size_t> (v)], false, v });
                pending = kNone;
            }
        }
    }

    void resetCcMemory() noexcept { lastCcValid.fill (false); }

    template <typename SegmentOfFn>
    void processCcLanes (const Pattern& pattern, const Transport& transport, int numSamples, double ppqPerSample,
                         double blockEnd, double floorPpq,
                         const std::array<int, kActiveParts>& activeParts,
                         const std::array<double, kActiveParts>& segmentFrom,
                         const std::array<PartTiming, kActiveParts>& timing,
                         SegmentOfFn&& segmentOf, EventList& out) noexcept
    {
        for (int lane = 0; lane < cc::kNumLanes; ++lane)
        {
            const auto li = static_cast<std::size_t> (lane);

            if (! pattern.getCcEnabled (lane))
            {
                lastCcValid[li] = false; // re-enabling sends its initial value right away
                continue;
            }

            const int ccNum = pattern.getCcNumber (lane);
            const int ccChan = pattern.getEffectiveCcChannel (lane);
            const cc::Mode mode = pattern.getCcMode (lane);
            const int subCount = (mode == cc::Mode::slide) ? cc::kMaxSlideMessagesPerStep : 1;

            for (std::size_t seg = 0; seg < kActiveParts; ++seg)
            {
                if (segmentFrom[seg] >= blockEnd - kEps || segmentFrom[seg] >= nominalEnd - kEps)
                    break;

                const int patternSlot = activeParts[seg];
                const auto& g = timing[seg].groove;
                const int stepsPerBeat = rate::stepsPerBeat (g.patternRate);
                const double stepPpq = 1.0 / static_cast<double> (stepsPerBeat);
                const double swingPpq = (g.swing - groove::kMinSwing) / 50.0 * stepPpq;
                const int laneLen = pattern.getEffectiveCcLengthAt (patternSlot, lane);

                // Look back far enough to cover swing (up to 0.5 step) and an in-progress Slide (up to 1.5 steps).
                const double lookback = (mode == cc::Mode::slide) ? (1.5 * stepPpq) : (0.5 * stepPpq);
                const double fromPpq = std::max (windowStart - lookback, anchorPpq);
                const std::int64_t windowFirst = std::max<std::int64_t> (0, static_cast<std::int64_t> (std::floor ((fromPpq - kEps) * stepsPerBeat)));
                const std::int64_t firstStep = segmentFrom[seg] > fromPpq
                    ? std::max<std::int64_t> (windowFirst, std::max<std::int64_t> (0, static_cast<std::int64_t> (std::floor ((segmentFrom[seg] - kEps) * stepsPerBeat)) - 1))
                    : windowFirst;

                for (std::int64_t step = firstStep;; ++step)
                {
                    const double stepNominalPpq = static_cast<double> (step) * stepPpq;

                    if (stepNominalPpq >= blockEnd + kEps || stepNominalPpq >= nominalEnd - kEps)
                        break;

                    if (const auto at = segmentOf (stepNominalPpq); at != seg)
                    {
                        if (at > seg)
                            break;

                        continue;
                    }

                    if (stepNominalPpq < anchorPpq - kEps)
                        continue;

                    const double stepEmitPpq = stepNominalPpq + ((step % 2 != 0) ? swingPpq : 0.0);
                    const int col0 = static_cast<int> (step % laneLen);
                    const int v0 = pattern.getCcValueAt (patternSlot, lane, col0);

                    double nextEmitPpq = stepEmitPpq + stepPpq;
                    int v1 = v0;

                    if (mode == cc::Mode::slide)
                    {
                        const double nextNominalPpq = static_cast<double> (step + 1) * stepPpq;
                        const auto nextSeg = segmentOf (nextNominalPpq);
                        const int nextPart = activeParts[nextSeg];
                        const int nextLen = pattern.getEffectiveCcLengthAt (nextPart, lane);
                        const int col1 = static_cast<int> ((step + 1) % nextLen);
                        v1 = pattern.getCcValueAt (nextPart, lane, col1);

                        const double nextSwingPpq = (timing[nextSeg].groove.swing - groove::kMinSwing) / 50.0 * stepPpq;
                        nextEmitPpq = nextNominalPpq + (((step + 1) % 2 != 0) ? nextSwingPpq : 0.0);

                        if (nextEmitPpq <= stepEmitPpq)
                            nextEmitPpq = stepEmitPpq + stepPpq;
                    }

                    for (int m = 0; m < subCount; ++m)
                    {
                        const double frac = (subCount > 1) ? (static_cast<double> (m) / static_cast<double> (subCount)) : 0.0;
                        const double emitPpq = (m == 0) ? stepEmitPpq : (stepEmitPpq + (nextEmitPpq - stepEmitPpq) * frac);

                        if (emitPpq < floorPpq - kEps || emitPpq < windowStart - kEps)
                            continue;

                        if (emitPpq >= blockEnd - kEps)
                            break;

                        const int val = (m == 0 || v1 == v0)
                                            ? v0
                                            : std::clamp (v0 + static_cast<int> (std::lround (static_cast<double> (v1 - v0) * frac)),
                                                          cc::kMinValue, cc::kMaxValue);

                        if (lastCcValid[li] && lastCcNum[li] == ccNum && lastCcChan[li] == ccChan && lastCcVal[li] == val)
                            continue;

                        // Respect event budget: keep kMaxRows reserved for pending noteOffs so no note ever hangs.
                        if (out.count + 1 > EventList::kCapacity - kMaxRows)
                            return;

                        const int offset = clampOffset (static_cast<int> (std::lround ((emitPpq - transport.ppq) / ppqPerSample)), numSamples);
                        add (out, { offset, ccNum, false, lane, val, true, ccChan });
                        lastCcValid[li] = true;
                        lastCcNum[li] = ccNum;
                        lastCcChan[li] = ccChan;
                        lastCcVal[li] = val;
                    }
                }
            }
        }
    }

    std::array<bool, static_cast<std::size_t> (cc::kNumLanes)> lastCcValid {};
    std::array<int, static_cast<std::size_t> (cc::kNumLanes)> lastCcNum {};
    std::array<int, static_cast<std::size_t> (cc::kNumLanes)> lastCcChan {};
    std::array<int, static_cast<std::size_t> (cc::kNumLanes)> lastCcVal {};

    int playingSlot = 0;           // pattern read by the steps from switchPpq on
    int prevSlot = 0;              // pattern read by the steps before switchPpq (delayed notes of the old pattern)
    double switchPpq = -kNever;    // where playingSlot took over
    double sampleRate = 0.0;
    bool hasPosition = false;
    double expectedPpq = 0.0;      // where the next contiguous block should start
    double windowStart = 0.0;      // emission window of the next block starts here (the end of the previous one)
    double anchorPpq = 0.0;        // where playback (re)started: slots nominally before it are never played
    double nominalEnd = kNever;    // slots nominally at or after it are never played (offline render only)
    bool ignoreMuteSolo = false;   // every track audible (offline render only, E11.3)
    int transpose = 0;             // semitones added to the notes that start
    std::int64_t loopTicks = 0;    // how far the host has jumped back since playback started, in 1/kTicksPerBeat ppq
    std::array<double, static_cast<std::size_t> (kMaxRows)> lastSentSlot {}; // the latest nominal slot of a hit sent on this track since the start
    std::array<bool, static_cast<std::size_t> (kMaxRows)> seamSent {};       // at the last jump it was past the seam: no clamped first note
    struct Candidate
    {
        double ppq;       // emitted time
        int velocity;     // final noteOn velocity
        int noteLength;   // samples
        double slotPpq;   // nominal time of a hit; -kNever for a grace note (the seam rule)
    };
    static constexpr int kMaxCandidates = 256; // per track and block; surplus notes are dropped
    std::array<std::array<Candidate, static_cast<std::size_t> (kMaxCandidates)>, static_cast<std::size_t> (kMaxRows)> candidates {}; // per track, ordered by ppq
    std::array<int, static_cast<std::size_t> (kMaxRows)> candidateCount {};
    std::array<int, static_cast<std::size_t> (kMaxRows)> pendingOff {};  // samples from block start, or kNone
    std::array<int, static_cast<std::size_t> (kMaxRows)> pendingNote {}; // the note each pending noteOff must release
};

} // namespace trado
