#pragma once

// Trado publishes its changes and follows part selections received from Casal through the shared mailbox.
// It also holds Trado's presence in the bus: a Kind::trado slot while Send to Casal is on, so that Pazo sees the instance.
// Message thread only for LinkPublisher (allocates / file I/O); `switchBoundaryPpq` is pure and allocation-free.
#include "LinkBus.h"
#include "LinkMailbox.h"
#include "Pattern.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>

namespace trado::link
{
// Computes the host-PPQ switch boundary that matches Scheduler::process (Source/Scheduler.h) for a given switch mode.
// Returns std::nullopt for Immediate (Casal switches immediately too).
inline std::optional<double> switchBoundaryPpq (int switchMode, double hostPpq, double beatsPerBar,
                                                int playingNumSteps, int playingRate) noexcept
{
    constexpr double kEps = 1e-9;
    const double ppq = std::max (0.0, hostPpq);

    if (switchMode == patswitch::kBar)
        return linkbox::barLineAtOrAfter (ppq, beatsPerBar);

    if (switchMode == patswitch::kPatternEnd)
    {
        const double period = static_cast<double> (std::max (1, playingNumSteps)) * rate::stepPpq (playingRate);
        if (std::isfinite (period) && period > 0.0)
            return std::ceil ((ppq - kEps) / period) * period;
        return ppq;
    }

    return std::nullopt; // patswitch::kImmediate
}

// Message-thread publisher watching Trado's selected part (UI, MIDI F14, or host Active Part automation D126).
// State loads and structural song/part edits call syncObserved() so they never broadcast a spurious part jump.
class LinkPublisher
{
public:
    LinkPublisher() = default;
    ~LinkPublisher() { leave(); }
    LinkPublisher (const LinkPublisher&) = delete;
    LinkPublisher& operator= (const LinkPublisher&) = delete;

    // `segment` (tests only) names the bus segment; by default it is the user's production one. Trado maps the bus only to
    // bump the mailbox generation after a write  and to publish its presence. Without a bus the write still happens and
    // Casal's fallback (date and size of the file) finds it; there is no presence.
    void start (const juce::File& file, int currentPart, std::string instanceId = {}, const char* segment = nullptr)
    {
        mailbox = file;
        leave();
        bus.close();
        char name[linkbus::kMaxSegmentName + 1] {};
        if (mailbox != juce::File()
            && (segment == nullptr ? linkbus::defaultSegmentName (name)
                                   : std::strlen (segment) <= linkbus::kMaxSegmentName && std::snprintf (name, sizeof (name), "%s", segment) > 0))
            bus.open (name, linkbus::nowMs());
        self = instanceId.empty() ? juce::Uuid().toString().substring (0, 16).toStdString() : std::move (instanceId);
        watch.rebase (bus, linkbus::Generation::mailbox);
        stamp = linkbox::stampOf (mailbox);
        if (const auto m = linkbox::readMailbox (mailbox))
            seen = m->id;
        lastObservedPart = std::clamp (currentPart, 0, linkbox::kMaxParts - 1);
        active = (mailbox != juce::File());
    }

    void syncObserved (int currentPart) noexcept
    {
        lastObservedPart = std::clamp (currentPart, 0, linkbox::kMaxParts - 1);
    }

    // Send to Casal: off, publishIfChanged writes nothing but still follows the part, so turning it on again sends no stale jump.
    void setSending (bool on) noexcept { sending = on; }
    bool isSending() const noexcept { return sending; }

    // The slot Pazo reads. Call it on every timer tick: while sending is on it claims a slot, rewrites it when something
    // changed and keeps its heartbeat; off, the slot is released. `track` is the host's track name ("Drums" when it gives none).
    void publishPresence (std::string_view track, std::string_view songName, int activePart, bool songMode, bool playing, uint32_t editRev, int64_t now) noexcept
    {
        if (! active || ! sending)
        {
            leave();
            return;
        }
        bus.poll (now);
        if (! bus.ready())
            return;
        if (now - reapedAt >= linkbus::kHeartbeatMs)
        {
            reapedAt = now;
            bus.reap (now, reapMemory);
        }

        linkbus::Presence mine;
        if (! linkbus::makePresence (mine, self, linkbus::Kind::trado, 0, track, {}, {}, songName))
            return;
        linkbus::setLiveState (mine, activePart, songMode, playing, editRev);

        if (slot < 0)
        {
            if (token == 0)
                token = linkbus::makeToken();
            slot = bus.claim (token, now, mine);
            if (slot >= 0)
                published = mine;
            return;
        }
        if (std::memcmp (&published, &mine, sizeof (mine)) != 0)
        {
            const auto r = bus.publish (slot, token, mine);
            if (r == linkbus::WriteResult::ok)
                published = mine;
            else if (r == linkbus::WriteResult::lost)
                slot = -1; // freed as dead (a long stall): claim again on the next tick
        }
        if (slot >= 0 && ! bus.beat (slot, token, now))
            slot = -1;
    }

    bool hasPresence() const noexcept { return slot >= 0; }

    /** The bus (Pazo's pull and push generations, E78.5); not ready without one. */
    const linkbus::Bus& getBus() const noexcept { return bus; }

    // Releases the presence slot, if any.
    void leave() noexcept
    {
        if (slot >= 0)
            bus.vacate (slot, token);
        slot = -1;
    }

    bool isActive() const noexcept { return active; }
    bool lastWriteFailed() const noexcept { return writeFailed; }
    int lastPart() const noexcept { return lastObservedPart; }
    const std::string& selfId() const noexcept { return self; }

    // Ignore old messages, our own writes and Trado messages. The caller applies a Casal message without republishing it.
    std::optional<linkbox::Message> receiveCasal()
    {
        if (! active)
            return std::nullopt;
        const auto poll = watch.poll (bus, linkbus::Generation::mailbox);
        if (poll == linkbus::GenerationWatch::Poll::unchanged)
            return std::nullopt;
        if (poll == linkbus::GenerationWatch::Poll::noBus)
        {
            const auto now = linkbox::stampOf (mailbox);
            if (now == stamp)
                return std::nullopt;
            stamp = now;
        }
        auto m = linkbox::readMailbox (mailbox);
        if (! m || m->id == seen)
            return std::nullopt;
        seen = m->id;
        if (m->source != linkbox::Source::casal || m->from == self || ! m->song.path.empty() || ! m->song.factory.empty())
            return std::nullopt;
        return m;
    }

    // Publishes a Trado part message iff active and `currentPart` differs from `lastObservedPart`.
    bool publishIfChanged (int currentPart, bool hostPlaying, int switchMode, double hostPpq, double beatsPerBar,
                           int playingNumSteps, int playingRate)
    {
        writeFailed = false;
        if (! active)
            return false;

        const int clamped = std::clamp (currentPart, 0, linkbox::kMaxParts - 1);
        if (clamped == lastObservedPart)
            return false;

        lastObservedPart = clamped;

        if (! sending)
            return false;

        linkbox::Message m;
        m.from = self;
        m.id = self + ":" + std::to_string (++count);
        m.source = linkbox::Source::trado;
        m.part = clamped;
        if (hostPlaying)
            m.atPpq = switchBoundaryPpq (switchMode, hostPpq, beatsPerBar, playingNumSteps, playingRate);

        if (! linkbox::writeMailbox (mailbox, m))
        {
            writeFailed = true;
            return false;
        }
        bus.announce (linkbus::Generation::mailbox, linkbus::nowMs()); // after the rename: Casal reads the file now
        return true;
    }

private:
    linkbus::Bus bus;
    linkbus::GenerationWatch watch;
    linkbox::Stamp stamp;
    std::string seen;
    juce::File mailbox;
    std::string self;
    int count = 0;
    int lastObservedPart = 0;
    bool active = false;
    bool sending = true;
    bool writeFailed = false;
    int slot = -1; // presence
    uint32_t token = 0;
    int64_t reapedAt = 0;
    linkbus::Presence published {};
    linkbus::ReapMemory reapMemory {};
};
} // namespace trado::link
