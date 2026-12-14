#pragma once

// A fixed-size single-producer single-consumer queue of input notes: the audio thread pushes the note-ons and note-offs it sees
// while a capture is on, the message thread pops them. No allocation, no locks: two atomic counters and a ring of atomic ints.
// When it is full the producer drops the note (a capture that cannot keep up loses notes; it never blocks the audio thread).
#include <array>
#include <atomic>
#include <cstdint>

namespace casal
{
class NoteQueue
{
public:
    static constexpr uint32_t kSize = 256; // a power of two

    // Producer (audio thread). False if the queue was full and the note was dropped.
    bool push (int note, bool on)
    {
        const auto h = head.load (std::memory_order_relaxed);
        if (h - tail.load (std::memory_order_acquire) >= kSize)
            return false;
        slot[h % kSize].store ((note & 127) | (on ? 128 : 0), std::memory_order_relaxed);
        head.store (h + 1, std::memory_order_release);
        return true;
    }

    // Consumer (message thread). False if there is nothing to read.
    bool pop (int& note, bool& on)
    {
        const auto t = tail.load (std::memory_order_relaxed);
        if (t == head.load (std::memory_order_acquire))
            return false;
        const int v = slot[t % kSize].load (std::memory_order_relaxed);
        note = v & 127;
        on = (v & 128) != 0;
        tail.store (t + 1, std::memory_order_release);
        return true;
    }

    // Consumer side: forget everything that is waiting (a capture is starting).
    void clear() { tail.store (head.load (std::memory_order_acquire), std::memory_order_release); }

private:
    std::array<std::atomic<int>, kSize> slot {};
    std::atomic<uint32_t> head { 0 }, tail { 0 };
};
} // namespace casal
