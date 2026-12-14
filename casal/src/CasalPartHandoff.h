#pragma once

// A part that waits for its boundary: the message thread asks for it, the audio thread keeps it in RecallState (the one of the
// recall by MIDI) until it starts, and the editor reads which part waits to blink its name. Atomics only; no allocation.
#include "CasalFreeClock.h"
#include "CasalLink.h"
#include "CasalEngine.h"

#include <atomic>

namespace casal
{
class PartHandoff
{
public:
    // Message thread: change to `part` at `atPpq`, a bar line.
    void ask (int part, double atPpq)
    {
        autoRequest.store (-1, std::memory_order_release);
        requestAt.store (atPpq, std::memory_order_relaxed);
        request.store (part, std::memory_order_release);
    }

    // Any thread (audio or message): host parameter automation asks for `part` at the next bar line
    // (immediate if the step lands on a bar line; C107, E44.2). Independent of Settings' Recall mode.
    void askNextBar (int part)
    {
        if (part < 0 || part >= kPatterns)
            return;
        published.store (part, std::memory_order_relaxed);
        autoRequest.store (part, std::memory_order_release);
    }

    // Message thread (or stopped host setValue): nothing waits any more (another part was just set at once, or the whole bank was replaced).
    void cancel()
    {
        request.store (-1, std::memory_order_release);
        autoRequest.store (-1, std::memory_order_release);
        published.store (-1, std::memory_order_release);
        drop.store (true, std::memory_order_release);
    }

    // Any thread: the part that waits (host automation, Link/selector or MIDI recall), or -1.
    int waiting() const
    {
        if (const int autoAsked = autoRequest.load (std::memory_order_acquire); autoAsked >= 0)
            return autoAsked;
        if (const int asked = request.load (std::memory_order_acquire); asked >= 0)
            return asked;
        return drop.load (std::memory_order_acquire) ? -1 : published.load (std::memory_order_acquire);
    }

    // Any thread: the requested part (waiting if one is pending, else `active`). Single source of truth for ActivePartParameter::getValue.
    int requestedPart (int active) const
    {
        const int w = waiting();
        return w >= 0 ? w : active;
    }

    // Audio thread, at the start of a block: drops what was cancelled and takes what was asked (the latest request wins, this one or a recall
    // by MIDI; one whose bar line went by takes the next). Without a running clock the part changes at once, and so does one that was
    // waiting when the transport stopped. `hostPpq` and `effectivePpq` differ in Free clock mode: `atPpq` is published in host
    // quarter notes and translated into the engine's clock so Host and Free instances switch on the same physical bar line.
    void take (PatternBank& bank, RecallState& r, bool clocked, double ppq, double beatsPerBar)
    {
        take (bank, r, clocked, ppq, ppq, beatsPerBar, false, false, 0.0, 0.0);
    }

    void take (PatternBank& bank, RecallState& r, bool clocked, double hostPpq, double effectivePpq, double beatsPerBar,
               bool looping, bool hasLoop, double loopStart, double loopEnd)
    {
        if (drop.exchange (false, std::memory_order_acq_rel))
        {
            r.pending = -1;
            mine = -1;
        }
        if (mine >= 0 && r.pending != mine)
            mine = -1; // it took effect, or a recall by MIDI came after it
        if (int part = request.load (std::memory_order_acquire); part >= 0)
        {
            published.store (part, std::memory_order_relaxed); // before the request goes, so that waiting() never misses it
            part = request.exchange (-1, std::memory_order_acq_rel);
            if (part >= 0 && part < kPatterns)
            {
                const double at = requestAt.load (std::memory_order_relaxed);
                r.pending = part;
                r.atPpq = translateHostTarget (hostPpq, effectivePpq, at, beatsPerBar, looping, hasLoop, loopStart, loopEnd);
                mine = part;
            }
        }
        if (int part = autoRequest.load (std::memory_order_acquire); part >= 0)
        {
            published.store (part, std::memory_order_relaxed); // before autoRequest clears, so waiting() never misses it
            part = autoRequest.exchange (-1, std::memory_order_acq_rel);
            if (part >= 0 && part < kPatterns)
            {
                if (part == bank.getActive())
                {
                    r.pending = -1;
                    mine = -1;
                }
                else
                {
                    r.pending = part;
                    r.atPpq = recallSwitchPpq (RecallNextBar, effectivePpq, 0.0, beatsPerBar);
                    mine = part;
                }
            }
        }
        if (mine >= 0 && ! clocked)
        {
            bank.setActive (mine);
            r.pending = -1;
            mine = -1;
        }
    }

    // Audio thread, at the end of a block.
    void publish (const RecallState& r) { published.store (r.pending, std::memory_order_release); }

private:
    std::atomic<int> request { -1 }, autoRequest { -1 }, published { -1 };
    std::atomic<double> requestAt { 0.0 };
    std::atomic<bool> drop { false };
    int mine = -1; // audio thread: the part taken from here that is in `pending`, so a stop does not drop it
};
} // namespace casal
