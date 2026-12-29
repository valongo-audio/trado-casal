// E62.1 (Casal C121, Trado D134): the shared-memory Link bus, common/LinkBus.h.
// Every test uses its own segment name, unique per run ("/pwlbt.<pid>.<n>"), and removes it with shm_unlink when it ends.
#include "check.h"
#include "LinkBus.h"

#include <atomic>
#include <cstring>
#include <thread>

#include <string>

#if ! defined(_WIN32)
#include <signal.h>
#include <sys/wait.h>
#endif
#include "TestPlatform.h"

namespace
{
using namespace linkbus;

// A segment name of this run, removed (shm_unlink) when the test ends; also removed first, in case a crashed run left it.
struct TestSegment
{
    char name[kMaxSegmentName + 1] {};

    TestSegment()
    {
        static int counter = 0;
        char prefix[24];
        std::snprintf (prefix, sizeof (prefix), "/pwlbt.%d.", static_cast<int> (testProcessId()));
        segmentName (name, prefix, static_cast<uint32_t> (++counter));
        unlinkSegment (name);
#if defined(_WIN32)
        // A Windows mapping goes with its last handle: hold one, so the segment outlives its buses as it does in POSIX.
        keeper = CreateFileMappingA (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD> (kSegmentBytes), name);
#endif
    }
#if defined(_WIN32)
    ~TestSegment()
    {
        if (keeper != nullptr)
            CloseHandle (keeper);
    }
    HANDLE keeper = nullptr;
#else
    ~TestSegment() { unlinkSegment (name); }
#endif
};

// Fills every byte of a Presence from n (stored in its first 4 bytes), so any torn copy fails `isPattern`.
inline unsigned char patternByte (uint32_t n, size_t i)
{
    return static_cast<unsigned char> (((n * 2654435761u) >> (i % 24)) ^ static_cast<uint32_t> (i * 31u));
}

inline void fillPattern (Presence& p, uint32_t n)
{
    auto* b = reinterpret_cast<unsigned char*> (&p);
    std::memcpy (b, &n, sizeof (n));
    for (size_t i = sizeof (n); i < sizeof (Presence); ++i)
        b[i] = patternByte (n, i);
}

inline bool isPattern (const Presence& p, uint32_t& n)
{
    const auto* b = reinterpret_cast<const unsigned char*> (&p);
    std::memcpy (&n, b, sizeof (n));
    for (size_t i = sizeof (n); i < sizeof (Presence); ++i)
        if (b[i] != patternByte (n, i))
            return false;
    return true;
}

inline Presence presenceOf (std::string_view id, std::string_view track, std::string_view path = {})
{
    Presence p;
    makePresence (p, id, Kind::casal, 1, track, path, {}, "Song");
    return p;
}
} // namespace

TEST (link_bus_segment_name_fits_and_layout_is_fixed)
{
    char name[kMaxSegmentName + 1];
    CHECK (defaultSegmentName (name));
#if defined(_WIN32)
    CHECK (std::strcmp (name, "Local\\valink1") == 0);
#else
    CHECK (std::strncmp (name, "/valink1.", 9) == 0);
#endif
    CHECK (std::strlen (name) <= kMaxSegmentName);

    CHECK (segmentName (name, kSegmentPrefix, 0xffffffffu));
    CHECK (std::strcmp (name, "/valink1.4294967295") == 0);
    CHECK (std::strlen (name) == 19);
    CHECK (segmentName (name, kSegmentPrefix, 0));
    CHECK (std::strcmp (name, "/valink1.0") == 0);
    CHECK (! segmentName (name, "/a-prefix-far-too-long-for-shm-", 12345));

    CHECK (kSegmentBytes == 69632);
    CHECK (sizeof (Segment) == kSegmentBytes);
}

TEST (link_bus_make_presence_follows_the_size_rules)
{
    Presence p;
    CHECK (makePresence (p, "casal-1", Kind::casal, 2, "Bass", "/songs/a.casalsong", "", "A song"));
    CHECK (p.idView() == "casal-1");
    CHECK (p.kind == Kind::casal);
    CHECK (p.playAs == 2);
    CHECK (p.trackView() == "Bass");
    CHECK (p.songPathView() == "/songs/a.casalsong");
    CHECK (p.songFactoryView().empty());
    CHECK (p.songNameView() == "A song");

    // An id that is empty or does not fit is not published.
    CHECK (! makePresence (p, "", Kind::casal, 0, "", "", "", ""));
    CHECK (! makePresence (p, std::string (kIdBytes + 1, 'i'), Kind::casal, 0, "", "", "", ""));
    CHECK (makePresence (p, std::string (kIdBytes, 'i'), Kind::casal, 0, "", "", "", ""));
    CHECK (p.idView().size() == kIdBytes);

    // playAs is clamped to 0..2.
    CHECK (makePresence (p, "x", Kind::casal, 9, "", "", "", ""));
    CHECK (p.playAs == 2);

    // A path that fills the field exactly fits (no terminating NUL); one byte more leaves the instance without a song.
    const std::string fullPath (kSongPathBytes, 'p');
    CHECK (makePresence (p, "x", Kind::casal, 0, "Keys", fullPath, "", "Name"));
    CHECK (p.songPathView() == fullPath);
    CHECK (p.songNameView() == "Name");
    CHECK (makePresence (p, "x", Kind::casal, 0, "Keys", fullPath + "p", "", "Name"));
    CHECK (p.songPathView().empty() && p.songFactoryView().empty() && p.songNameView().empty());
    CHECK (p.trackView() == "Keys");
    CHECK (makePresence (p, "x", Kind::casal, 0, "Keys", "", std::string (kSongFactoryBytes + 1, 'f'), "Name"));
    CHECK (p.songNameView().empty());

    // A track that does not fit is published empty.
    CHECK (makePresence (p, "x", Kind::casal, 0, std::string (kTrackBytes + 1, 't'), "", "factory-1", "Name"));
    CHECK (p.trackView().empty());
    CHECK (p.songFactoryView() == "factory-1");

    // The name is cut at a UTF-8 boundary: 127 ASCII bytes and a 2-byte "é" would need 129 bytes, so the "é" goes.
    const std::string name = std::string (kSongNameBytes - 1, 'n') + "\xc3\xa9" + "tail";
    CHECK (makePresence (p, "x", Kind::casal, 0, "", "", "factory-1", name));
    CHECK (p.songNameView() == std::string (kSongNameBytes - 1, 'n'));
    const std::string exact = std::string (kSongNameBytes - 2, 'n') + "\xc3\xa9";
    CHECK (makePresence (p, "x", Kind::casal, 0, "", "", "factory-1", exact + "z"));
    CHECK (p.songNameView() == exact);
}

TEST (link_bus_open_creates_an_empty_ready_bus)
{
    TestSegment seg;
    Bus bus;
    CHECK (bus.state() == OpenState::closed);
    CHECK (bus.open (seg.name, nowMs()) == OpenState::ready);
    CHECK (bus.ready());

    const Header& h = bus.segmentForTesting()->header;
    CHECK (h.magic.load() == kMagic);
    CHECK (h.version.load() == kLayoutVersion);
    CHECK (h.slotCount.load() == static_cast<uint32_t> (kSlots));
    CHECK (h.slotBytes.load() == static_cast<uint32_t> (kSlotBytes));
    CHECK (h.initState.load() == 2);
    CHECK (bus.generation (Generation::mailbox) == 0);
    CHECK (bus.generation (Generation::harmony) == 0);
    CHECK (bus.generation (Generation::pull) == 0);
    CHECK (bus.generation (Generation::push) == 0);
    CHECK (h.music.root.load() == 0 && h.music.scale.load() == 0 && h.music.energy.load() == 0);
    for (int i = 0; i < kSlots; ++i)
        CHECK (bus.ownerOf (i) == 0);

#if ! defined(_WIN32)
    struct stat st {};
    const int fd = shm_open (seg.name, O_RDWR, 0600);
    CHECK (fd >= 0);
    if (fd >= 0)
    {
        CHECK (fstat (fd, &st) == 0);
        CHECK (st.st_size >= static_cast<off_t> (kSegmentBytes));
        CHECK ((st.st_mode & 0777) == 0600);
        close (fd);
    }
#endif

    bus.close();
    CHECK (bus.state() == OpenState::closed);
    CHECK (! bus.ready());
    CHECK (bus.generation (Generation::mailbox) == 0);
    CHECK (! bus.bump (Generation::mailbox));
    Presence p = presenceOf ("a", "t");
    CHECK (bus.claim (makeToken(), nowMs(), p) == -1);
}

TEST (link_bus_two_mappings_share_slots_and_generations)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus a, b;
    CHECK (a.open (seg.name, t0) == OpenState::ready);
    CHECK (b.open (seg.name, t0) == OpenState::ready);
    CHECK (a.segmentForTesting() != b.segmentForTesting()); // two mappings of one segment

    // Generations: bumped through one mapping, seen through the other.
    CHECK (a.bump (Generation::mailbox));
    CHECK (b.generation (Generation::mailbox) == 1);
    CHECK (b.generation (Generation::harmony) == 0);
    CHECK (b.bump (Generation::harmony) && b.bump (Generation::harmony));
    CHECK (a.generation (Generation::harmony) == 2);

    // A claims a slot and publishes; B reads it.
    const uint32_t token = makeToken();
    const int slot = a.claim (token, t0, presenceOf ("casal-a", "Bass", "/s/one.casalsong"));
    CHECK (slot == 0);
    CHECK (b.ownerOf (slot) == token);
    CHECK (isLiveHeartbeat (b.heartbeatOf (slot), t0));

    uint32_t seen = kNeverSeen;
    Presence got;
    CHECK (b.read (slot, seen, got) == ReadResult::changed);
    CHECK (got.idView() == "casal-a" && got.trackView() == "Bass" && got.songPathView() == "/s/one.casalsong");
    CHECK (got.kind == Kind::casal && got.playAs == 1);
    CHECK ((seen & 1u) == 0);

    // Nothing changed: no copy.
    std::memset (&got, 0, sizeof (got));
    CHECK (b.read (slot, seen, got) == ReadResult::unchanged);
    CHECK (got.idView().empty());

    // A heartbeat does not change the sequence (it lives outside the seqlock).
    CHECK (a.beat (slot, token, t0 + kHeartbeatMs));
    CHECK (b.heartbeatOf (slot) == static_cast<uint64_t> (t0 + kHeartbeatMs));
    CHECK (b.read (slot, seen, got) == ReadResult::unchanged);

    // A new publish is seen.
    CHECK (a.publish (slot, token, presenceOf ("casal-a", "Keys")) == WriteResult::ok);
    CHECK (b.read (slot, seen, got) == ReadResult::changed);
    CHECK (got.trackView() == "Keys" && got.songPathView().empty());

    // B claims the next free slot; a wrong token cannot write, beat or vacate.
    const uint32_t tokenB = token + 1 == 0 ? 1 : token + 1;
    const int slotB = b.claim (tokenB, t0, presenceOf ("casal-b", "Drums"));
    CHECK (slotB == 1);
    CHECK (a.publish (slotB, token, presenceOf ("intruder", "x")) == WriteResult::lost);
    CHECK (! a.beat (slotB, token, t0));
    CHECK (! a.vacate (slotB, token));
    uint32_t seenB = kNeverSeen;
    CHECK (a.read (slotB, seenB, got) == ReadResult::changed);
    CHECK (got.idView() == "casal-b");

    // Vacate: empty and free, seen through the other mapping.
    CHECK (a.vacate (slot, token));
    CHECK (b.ownerOf (slot) == 0);
    CHECK (b.read (slot, seen, got) == ReadResult::changed);
    CHECK (got.idView().empty() && got.trackView().empty());
    CHECK (a.publish (slot, token, presenceOf ("casal-a", "Bass")) == WriteResult::lost);

    // Bad indices and token 0.
    CHECK (a.publish (-1, token, got) == WriteResult::unavailable);
    CHECK (a.read (kSlots, seen, got) == ReadResult::unavailable);
    CHECK (a.claim (0, t0, got) == -1);
}

TEST (link_bus_claims_every_slot_then_waits_for_a_free_one)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus bus;
    CHECK (bus.open (seg.name, t0) == OpenState::ready);
    const Presence p = presenceOf ("casal", "t");
    for (int i = 0; i < kSlots; ++i)
        CHECK (bus.claim (static_cast<uint32_t> (100 + i), t0, p) == i);
    CHECK (bus.claim (999, t0, p) == -1);
    CHECK (bus.vacate (17, 117));
    CHECK (bus.claim (999, t0, p) == 17);
    CHECK (bus.ownerOf (17) == 999);
}

TEST (link_bus_seqlock_writer_is_exclusive_and_reader_gives_up)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus bus;
    CHECK (bus.open (seg.name, t0) == OpenState::ready);
    const uint32_t token = 42;
    const int slot = bus.claim (token, t0, presenceOf ("casal", "t"));
    CHECK (slot == 0);

    // Another writer holds the seqlock (odd sequence): a write is refused without waiting, a read gives up after the attempts.
    Slot& raw = bus.segmentForTesting()->slots[slot];
    const uint32_t even = raw.sequence.load();
    CHECK ((even & 1u) == 0);
    raw.sequence.store (even + 1);
    CHECK (bus.publish (slot, token, presenceOf ("casal", "u")) == WriteResult::busy);
    uint32_t seen = kNeverSeen;
    Presence got;
    CHECK (bus.read (slot, seen, got) == ReadResult::busy);
    CHECK (seen == kNeverSeen);

    raw.sequence.store (even + 2);
    CHECK (bus.publish (slot, token, presenceOf ("casal", "u")) == WriteResult::ok);
    CHECK (raw.sequence.load() == even + 4);
    CHECK (bus.read (slot, seen, got) == ReadResult::changed);
    CHECK (got.trackView() == "u");
}

// A slot that shows an owner holds that owner's presence: claim() writes it before anybody can see the owner.
TEST (link_bus_owner_is_never_seen_with_another_presence)
{
    TestSegment seg;
    Bus writer, reader;
    CHECK (writer.open (seg.name, nowMs()) == OpenState::ready);
    CHECK (reader.open (seg.name, nowMs()) == OpenState::ready);

    constexpr uint32_t kClaims = 200000;
    std::atomic<bool> done { false };
    std::thread claimer ([&]
    {
        Presence p;
        for (uint32_t token = 1; token <= kClaims; ++token)
        {
            fillPattern (p, token);
            if (writer.claim (token, nowMs(), p) != 0)
                break;
            // Freed as a reaper does it: the content of the dead owner stays in the slot.
            writer.segmentForTesting()->slots[0].owner.store (0, std::memory_order_release);
        }
        done = true;
    });

    int foreign = 0;
    Presence got;
    while (! done)
    {
        const uint32_t owner = reader.ownerOf (0);
        uint32_t seen = kNeverSeen, n = 0;
        if (owner == 0 || reader.read (0, seen, got) != ReadResult::changed)
            continue;
        if (reader.ownerOf (0) == owner && (! isPattern (got, n) || n != owner))
            ++foreign;
    }
    claimer.join();
    CHECK (foreign == 0);
}

TEST (link_bus_claim_leaves_a_slot_that_is_being_written)
{
    TestSegment seg;
    const int64_t t0 = 1000000;
    Bus bus;
    CHECK (bus.open (seg.name, t0) == OpenState::ready);

    // A free slot with an odd sequence: somebody is writing it, or died before taking it.
    Slot& raw = bus.segmentForTesting()->slots[0];
    raw.sequence.store (1);
    CHECK (bus.claim (1, t0, presenceOf ("casal", "a")) == 1);
    CHECK (bus.ownerOf (0) == 0);

    // Two passes in a row with nothing moving free it; one is not enough, and it does not count as a freed owner.
    ReapMemory memory;
    CHECK (bus.reap (t0, memory) == 0);
    CHECK (raw.sequence.load() == 1);
    CHECK (bus.reap (t0 + 10, memory) == 0);
    CHECK (raw.sequence.load() == 2);
    CHECK (bus.claim (2, t0 + 20, presenceOf ("casal-2", "b")) == 0);

    // A fresh heartbeat keeps the lock: a claimer that is only stalled is left alone until kDeadMs.
    Slot& fresh = bus.segmentForTesting()->slots[2];
    fresh.sequence.store (1);
    fresh.heartbeat.store (static_cast<uint64_t> (t0));
    CHECK (bus.reap (t0 + 30, memory) == 0);
    CHECK (bus.reap (t0 + 40, memory) == 0);
    CHECK (fresh.sequence.load() == 1);
    CHECK (bus.reap (t0 + kDeadMs + 30, memory) == 2); // the two owners above
    CHECK (fresh.sequence.load() == 2);
}

TEST (link_bus_reap_frees_dead_slots_only)
{
    TestSegment seg;
    const int64_t t0 = 1000000;
    Bus owner, reaper;
    CHECK (owner.open (seg.name, t0) == OpenState::ready);
    CHECK (reaper.open (seg.name, t0) == OpenState::ready);

    const int live = owner.claim (1, t0, presenceOf ("live", "a"));
    const int old = owner.claim (2, t0, presenceOf ("old", "b"));
    const int stuck = owner.claim (3, t0, presenceOf ("stuck", "c"));
    const int paused = owner.claim (4, t0, presenceOf ("paused", "d"));
    CHECK (live == 0 && old == 1 && stuck == 2 && paused == 3);

    ReapMemory memory;
    const int64_t t1 = t0 + kDeadMs + 1;
    CHECK (owner.beat (live, 1, t1));
    CHECK (owner.beat (stuck, 3, t1 - 5000));
    CHECK (owner.beat (paused, 4, t1 - kDeadMs + 100)); // reaches kDeadMs at t1 + 100

    // Stuck mid-write: odd sequence with the heartbeat stopped. One pass is not enough; two in a row are.
    Slot& rawStuck = reaper.segmentForTesting()->slots[stuck];
    const uint32_t oddSeq = rawStuck.sequence.load() + 1;
    rawStuck.sequence.store (oddSeq);

    CHECK (reaper.reap (t1, memory) == 1); // only the stale one
    CHECK (reaper.ownerOf (old) == 0);
    CHECK (reaper.ownerOf (live) == 1 && reaper.ownerOf (stuck) == 3 && reaper.ownerOf (paused) == 4);

    CHECK (reaper.reap (t1 + 10, memory) == 1); // the stuck one, second pass
    CHECK (reaper.ownerOf (stuck) == 0);
    CHECK (rawStuck.sequence.load() == oddSeq + 1); // back to even, so the next owner can write
    CHECK (reaper.ownerOf (live) == 1 && reaper.ownerOf (paused) == 4);

    // An odd sequence whose heartbeat moves is a live writer, not a dead one.
    Slot& rawLive = reaper.segmentForTesting()->slots[live];
    const uint32_t liveEven = rawLive.sequence.load();
    rawLive.sequence.store (liveEven + 1);
    CHECK (reaper.reap (t1 + 20, memory) == 0);
    CHECK (owner.beat (live, 1, t1 + 30));
    CHECK (reaper.reap (t1 + 40, memory) == 0);
    rawLive.sequence.store (liveEven + 2);

    // Exactly kDeadMs old is still kept; one millisecond more and it is freed. The paused owner notices on its next write and
    // claims another slot.
    CHECK (reaper.reap (t1 + 100, memory) == 0);
    CHECK (reaper.reap (t1 + 101, memory) == 1);
    CHECK (reaper.ownerOf (paused) == 0);
    CHECK (owner.publish (paused, 4, presenceOf ("paused", "d")) == WriteResult::lost);
    CHECK (! owner.beat (paused, 4, t1 + 2));
    const int again = owner.claim (4, t1 + 2, presenceOf ("paused", "d"));
    CHECK (again == old); // the first free slot
    CHECK (owner.publish (again, 4, presenceOf ("paused", "e")) == WriteResult::ok);

    // A freed stuck slot can be claimed and written again.
    const int reuse = owner.claim (5, t1 + 3, presenceOf ("new", "f"));
    CHECK (reuse == stuck);
    uint32_t seen = kNeverSeen;
    Presence got;
    CHECK (reaper.read (reuse, seen, got) == ReadResult::changed);
    CHECK (got.idView() == "new");

    // Two reapers: each dead slot (live, again and reuse) is freed once.
    ReapMemory m2;
    CHECK (reaper.reap (t1 + 2 * kDeadMs + 200, memory) + owner.reap (t1 + 2 * kDeadMs + 200, m2) == 3);
    for (int i = 0; i < kSlots; ++i)
        CHECK (reaper.ownerOf (i) == 0);
}

TEST (link_bus_open_waits_for_another_opener_without_spinning)
{
    TestSegment seg;
    const int64_t t0 = 5000;

    // A first opener that died while writing the header (init state 1): the others wait, then give up after kOpenWaitMs.
    {
        Bus first;
        CHECK (first.open (seg.name, t0) == OpenState::ready);
        first.segmentForTesting()->header.initState.store (1);
    }
    Bus late;
    CHECK (late.open (seg.name, t0) == OpenState::waiting);
    CHECK (! late.ready());
    CHECK (! late.bump (Generation::mailbox));
    CHECK (late.poll (t0 + kOpenWaitMs - 1) == OpenState::waiting);
    CHECK (late.poll (t0 + kOpenWaitMs) == OpenState::unavailable);
    CHECK (late.segmentForTesting() == nullptr);

    // An opener that finishes during the wait: the waiting instance becomes ready on a later tick.
    Bus waiter;
    CHECK (waiter.open (seg.name, t0) == OpenState::waiting);
    {
        Bus fixer;
        fixer.open (seg.name, t0); // waiting too; repair the header by hand as the real first opener would
        fixer.segmentForTesting()->header.initState.store (2, std::memory_order_release);
    }
    CHECK (waiter.poll (t0 + 10) == OpenState::ready);

    // A header of another layout makes the bus unavailable.
    waiter.segmentForTesting()->header.version.store (kLayoutVersion + 1);
    Bus other;
    CHECK (other.open (seg.name, t0) == OpenState::unavailable);
    waiter.segmentForTesting()->header.version.store (kLayoutVersion);
    CHECK (other.open (seg.name, t0) == OpenState::ready);

    // A name shm_open refuses: unavailable, never a crash.
    Bus bad;
    CHECK (bad.open ("/this-segment-name-is-far-too-long-for-macos-shm", t0) == OpenState::unavailable);
}

// Two threads on two mappings: the reader never accepts a torn copy.
TEST (link_bus_concurrent_writer_and_reader_never_tear)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus writerBus, readerBus;
    CHECK (writerBus.open (seg.name, t0) == OpenState::ready);
    CHECK (readerBus.open (seg.name, t0) == OpenState::ready);

    Presence first;
    fillPattern (first, 0);
    const uint32_t token = 7;
    const int slot = writerBus.claim (token, t0, first);
    CHECK (slot == 0);

    constexpr uint32_t kWrites = 200000;
    std::atomic<bool> done { false };
    int writeFailures = 0;
    std::thread writer ([&] {
        Presence p;
        for (uint32_t n = 1; n <= kWrites; ++n)
        {
            fillPattern (p, n);
            if (writerBus.publish (slot, token, p) != WriteResult::ok)
                ++writeFailures;
        }
        done.store (true, std::memory_order_release);
    });

    int torn = 0, changed = 0, backwards = 0;
    uint32_t seen = kNeverSeen, last = 0;
    Presence got;
    auto readOnce = [&] {
        if (readerBus.read (slot, seen, got) == ReadResult::changed)
        {
            ++changed;
            uint32_t n = 0;
            if (! isPattern (got, n))
                ++torn;
            else if (n < last)
                ++backwards;
            else
                last = n;
        }
    };
    while (! done.load (std::memory_order_acquire))
        readOnce();
    writer.join();
    readOnce();

    CHECK (writeFailures == 0);
    CHECK (torn == 0);
    CHECK (backwards == 0);
    CHECK (changed > 1);
    CHECK (last == kWrites);
}

#if ! defined(_WIN32)
// fork(): the child opens the segment by name in another process, claims a slot and publishes while the parent reads.
TEST (link_bus_fork_shares_the_bus_between_processes)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus parent;
    CHECK (parent.open (seg.name, t0) == OpenState::ready);

    constexpr uint32_t kWrites = 50000;
    constexpr uint32_t kChildToken = 0xC41D;
    std::atomic_thread_fence (std::memory_order_seq_cst);
    std::fflush (stdout);

    const pid_t pid = fork();
    CHECK (pid >= 0);
    if (pid < 0)
        return;

    if (pid == 0)
    {
        // Child: no allocation and no stdio; report through the exit code.
        Bus child;
        if (child.open (seg.name, nowMs()) != OpenState::ready)
            _exit (10);
        Presence p;
        fillPattern (p, 0);
        const int slot = child.claim (kChildToken, nowMs(), p);
        if (slot != 0)
            _exit (11);
        for (uint32_t n = 1; n <= kWrites; ++n)
        {
            fillPattern (p, n);
            if (child.publish (slot, kChildToken, p) != WriteResult::ok)
                _exit (12);
        }
        child.bump (Generation::mailbox);
        child.bump (Generation::harmony);
        child.bump (Generation::harmony);
        // Exit without vacating: a dead process's slot stays until a reaper frees it.
        _exit (0);
    }

    // Parent: read while the child writes, until it exits.
    int torn = 0, changed = 0, backwards = 0;
    uint32_t seen = kNeverSeen, last = 0;
    Presence got;
    int status = 0;
    pid_t waited = 0;
    auto readOnce = [&] {
        if (parent.ownerOf (0) != kChildToken)
            return;
        if (parent.read (0, seen, got) == ReadResult::changed)
        {
            ++changed;
            uint32_t n = 0;
            if (! isPattern (got, n))
                ++torn;
            else if (n < last)
                ++backwards;
            else
                last = n;
        }
    };
    const int64_t deadline = nowMs() + 30000;
    while ((waited = waitpid (pid, &status, WNOHANG)) == 0 && nowMs() < deadline)
        readOnce();
    if (waited == 0)
    {
        kill (pid, SIGKILL);
        waited = waitpid (pid, &status, 0);
    }
    readOnce();

    CHECK (waited == pid);
    CHECK (WIFEXITED (status));
    CHECK (WEXITSTATUS (status) == 0);
    CHECK (torn == 0);
    CHECK (backwards == 0);
    CHECK (changed >= 1);
    CHECK (last == kWrites);
    CHECK (parent.generation (Generation::mailbox) == 1);
    CHECK (parent.generation (Generation::harmony) == 2);

    // The child is gone but its slot is still owned; it is live until its heartbeat ages, then a reaper frees it.
    CHECK (parent.ownerOf (0) == kChildToken);
    ReapMemory memory;
    CHECK (parent.reap (nowMs(), memory) == 0);
    CHECK (parent.reap (nowMs() + kDeadMs + 1000, memory) == 1);
    CHECK (parent.ownerOf (0) == 0);
}

#else
// No fork() on Windows: the other process is this same test binary, told by the environment to play the child.
TEST (link_bus_child_process)
{
    const char* segment = std::getenv ("PWL_CHILD_SEGMENT");
    if (segment == nullptr || segment[0] == '\0')
        return; // only runs as the child of the test below

    Bus child;
    if (child.open (segment, nowMs()) != OpenState::ready)
        std::_Exit (10);
    Presence p;
    fillPattern (p, 0);
    const int slot = child.claim (0xC41D, nowMs(), p);
    if (slot != 0)
        std::_Exit (11);
    for (uint32_t n = 1; n <= 50000; ++n)
    {
        fillPattern (p, n);
        if (child.publish (slot, 0xC41D, p) != WriteResult::ok)
            std::_Exit (12);
    }
    child.bump (Generation::mailbox);
    child.bump (Generation::harmony);
    child.bump (Generation::harmony);
    std::_Exit (0); // without vacating, as a process that died
}

TEST (link_bus_two_processes_share_the_bus)
{
    TestSegment seg;
    Bus parent;
    CHECK (parent.open (seg.name, nowMs()) == OpenState::ready);

    wchar_t exe[MAX_PATH] {};
    CHECK (GetModuleFileNameW (nullptr, exe, MAX_PATH) > 0);
    std::wstring command = L"\"" + std::wstring (exe) + L"\" link_bus_child_process";
    SetEnvironmentVariableA ("PWL_CHILD_SEGMENT", seg.name);
    STARTUPINFOW startup {};
    startup.cb = sizeof (startup);
    PROCESS_INFORMATION process {};
    const BOOL started = CreateProcessW (exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process);
    SetEnvironmentVariableA ("PWL_CHILD_SEGMENT", nullptr);
    CHECK (started);
    if (! started)
        return;

    int torn = 0, changed = 0;
    uint32_t seen = kNeverSeen, last = 0;
    Presence got;
    auto readOnce = [&] {
        if (parent.ownerOf (0) != 0xC41D)
            return;
        if (parent.read (0, seen, got) == ReadResult::changed)
        {
            ++changed;
            uint32_t n = 0;
            if (! isPattern (got, n))
                ++torn;
            else
                last = n;
        }
    };
    const int64_t deadline = nowMs() + 30000;
    while (WaitForSingleObject (process.hProcess, 0) == WAIT_TIMEOUT && nowMs() < deadline)
        readOnce();
    DWORD exitCode = 1;
    if (WaitForSingleObject (process.hProcess, 0) == WAIT_TIMEOUT)
        TerminateProcess (process.hProcess, 2);
    WaitForSingleObject (process.hProcess, 5000);
    GetExitCodeProcess (process.hProcess, &exitCode);
    CloseHandle (process.hThread);
    CloseHandle (process.hProcess);
    readOnce();

    CHECK (exitCode == 0);
    CHECK (torn == 0);
    CHECK (changed >= 1);
    CHECK (last == 50000);
    CHECK (parent.generation (Generation::mailbox) == 1);
    CHECK (parent.generation (Generation::harmony) == 2);
}
#endif

// The test segments are removed when each test ends (shm_unlink): opening the name again without O_CREAT fails.
TEST (link_bus_test_segments_are_removed)
{
    char name[kMaxSegmentName + 1] {};
    {
        TestSegment seg;
        std::memcpy (name, seg.name, sizeof (name));
        Bus bus;
        CHECK (bus.open (seg.name, nowMs()) == OpenState::ready);
    }
#if defined(_WIN32)
    const HANDLE mapping = OpenFileMappingA (FILE_MAP_READ, FALSE, name);
    CHECK (mapping == nullptr);
    if (mapping != nullptr)
        CloseHandle (mapping);
#else
    errno = 0;
    const int fd = shm_open (name, O_RDWR, 0600);
    CHECK (fd < 0 && errno == ENOENT);
    if (fd >= 0)
        close (fd);
#endif
}

TEST (link_bus_generation_watch_reads_only_when_the_counter_changes)
{
    TestSegment seg;
    Bus writer, reader, closed;
    const int64_t t0 = nowMs();
    CHECK (writer.open (seg.name, t0) == OpenState::ready);
    CHECK (reader.open (seg.name, t0) == OpenState::ready);

    // Without a bus the watch always sends the caller to its fallback, and never claims a change.
    GenerationWatch none;
    CHECK (none.poll (closed, Generation::mailbox) == GenerationWatch::Poll::noBus);
    CHECK (! none.known());

    // The first look at a ready bus only records the counter (the caller still runs its fallback once).
    GenerationWatch mail, harm;
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::noBus && mail.known());
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::unchanged);
    CHECK (harm.poll (reader, Generation::harmony) == GenerationWatch::Poll::noBus);

    // A bump shows once, and only in its own counter; two bumps before a look still show as one change.
    CHECK (writer.announce (Generation::mailbox, nowMs()));
    CHECK (harm.poll (reader, Generation::harmony) == GenerationWatch::Poll::unchanged);
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::changed);
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::unchanged);
    CHECK (writer.bump (Generation::mailbox) && writer.bump (Generation::mailbox));
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::changed);
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::unchanged);
    CHECK (writer.bump (Generation::harmony));
    CHECK (harm.poll (reader, Generation::harmony) == GenerationWatch::Poll::changed);

    // rebase(): what is there counts as seen; a bump after it still shows.
    CHECK (writer.bump (Generation::mailbox));
    mail.rebase (reader, Generation::mailbox);
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::unchanged);
    CHECK (writer.bump (Generation::mailbox));
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::changed);

    // Rebasing without a bus forgets: the next ready look is a first look again, so nothing from the gap is lost.
    mail.rebase (closed, Generation::mailbox);
    CHECK (! mail.known());
    CHECK (mail.poll (reader, Generation::mailbox) == GenerationWatch::Poll::noBus);

    // announce() without a bus says so, and does not touch memory.
    CHECK (! closed.announce (Generation::mailbox, nowMs()));
    writer.close();
    reader.close();
}

// --- Layout 2 (E78.1, Casal C136, Trado D144) --------------------------------------------------------------------------------

TEST (link_bus_trado_and_reza_kinds_cross_two_mappings)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus a, b;
    CHECK (a.open (seg.name, t0) == OpenState::ready);
    CHECK (b.open (seg.name, t0) == OpenState::ready);

    // The values are the layout: pazo-link and every plugin of the suite read the same numbers.
    CHECK (static_cast<int> (Kind::casal) == 1 && static_cast<int> (Kind::trado) == 2 && static_cast<int> (Kind::reza) == 3);

    const Kind kinds[] = { Kind::trado, Kind::reza };
    for (int i = 0; i < 2; ++i)
    {
        Presence p;
        CHECK (makePresence (p, i == 0 ? "trado-1" : "reza-1", kinds[i], 0, "", "", "", "Groove"));
        const int slot = a.claim (static_cast<uint32_t> (10 + i), t0, p);
        CHECK (slot == i);
        uint32_t seen = kNeverSeen;
        Presence got;
        CHECK (b.read (slot, seen, got) == ReadResult::changed);
        CHECK (got.kind == kinds[i]);
        CHECK (got.songNameView() == "Groove");
    }
}

TEST (link_bus_live_state_and_edit_rev_cross_two_mappings)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus a, b;
    CHECK (a.open (seg.name, t0) == OpenState::ready);
    CHECK (b.open (seg.name, t0) == OpenState::ready);

    // makePresence leaves the live state at zero, over whatever the struct held.
    Presence p;
    std::memset (&p, 0xff, sizeof (p));
    CHECK (makePresence (p, "casal-1", Kind::casal, 0, "Bass", "", "", ""));
    CHECK (p.activePart == 0 && p.songMode == 0 && p.playing == 0 && p.editRev == 0);

    setLiveState (p, 31, true, true, 0xfedcba98u);
    const int slot = a.claim (5, t0, p);
    CHECK (slot == 0);
    uint32_t seen = kNeverSeen;
    Presence got;
    CHECK (b.read (slot, seen, got) == ReadResult::changed);
    CHECK (got.activePart == 31 && got.songMode == 1 && got.playing == 1 && got.editRev == 0xfedcba98u);
    CHECK (got.idView() == "casal-1" && got.trackView() == "Bass");

    // An edit alone is a change of content: the reader copies it again.
    setLiveState (p, 2, false, false, 0xfedcba99u);
    CHECK (a.publish (slot, 5, p) == WriteResult::ok);
    CHECK (b.read (slot, seen, got) == ReadResult::changed);
    CHECK (got.activePart == 2 && got.songMode == 0 && got.playing == 0 && got.editRev == 0xfedcba99u);

    // A part index outside a byte is clamped.
    setLiveState (p, -1, false, false, 0);
    CHECK (p.activePart == 0);
    setLiveState (p, 1000, false, false, 0);
    CHECK (p.activePart == 255);
}

TEST (link_bus_pull_and_push_generations_cross_two_mappings)
{
    TestSegment seg;
    const int64_t t0 = nowMs();
    Bus pazo, plugin, closed;
    CHECK (pazo.open (seg.name, t0) == OpenState::ready);
    CHECK (plugin.open (seg.name, t0) == OpenState::ready);

    GenerationWatch pull, push;
    pull.rebase (plugin, Generation::pull);
    push.rebase (plugin, Generation::push);
    CHECK (pull.poll (plugin, Generation::pull) == GenerationWatch::Poll::unchanged);
    CHECK (push.poll (plugin, Generation::push) == GenerationWatch::Poll::unchanged);

    // Each counter moves alone: neither the other nor the mailbox and harmony ones.
    CHECK (pazo.announce (Generation::pull, nowMs()));
    CHECK (plugin.generation (Generation::pull) == 1 && plugin.generation (Generation::push) == 0);
    CHECK (pull.poll (plugin, Generation::pull) == GenerationWatch::Poll::changed);
    CHECK (pull.poll (plugin, Generation::pull) == GenerationWatch::Poll::unchanged);
    CHECK (push.poll (plugin, Generation::push) == GenerationWatch::Poll::unchanged);

    CHECK (pazo.announce (Generation::push, nowMs()));
    CHECK (push.poll (plugin, Generation::push) == GenerationWatch::Poll::changed);
    CHECK (push.poll (plugin, Generation::push) == GenerationWatch::Poll::unchanged);
    CHECK (pull.poll (plugin, Generation::pull) == GenerationWatch::Poll::unchanged);
    CHECK (plugin.generation (Generation::mailbox) == 0 && plugin.generation (Generation::harmony) == 0);

    CHECK (! closed.announce (Generation::pull, nowMs()));
    CHECK (! closed.announce (Generation::push, nowMs()));
}
