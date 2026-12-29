#pragma once

// Link peer presence: message thread only, no I/O of any kind.
// Each Casal instance with Link enabled publishes a heartbeat in its slot of the shared-memory bus (common/LinkBus.h);
// the others read the slots from memory (TTL 3.5 s). The bus code is in CasalProcessor::pollPeers; this file keeps the pure part:
// the conversion between a Peer and a bus slot, which tracks of a song currently have live instances (● vs ○), and the
// auto-assignment of a new blank instance joining via Link to the first free track.
#include "CasalLink.h"
#include "CasalPattern.h"
#include "LinkBus.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace casal::peers
{

inline constexpr int64_t kHeartbeatMs = linkbus::kHeartbeatMs;
inline constexpr int64_t kTtlMs = linkbus::kTtlMs;

struct Peer
{
    std::string id;
    link::SongRef song;
    std::string track;
    int playAs = 0; // 0 = Chords, 1 = Arpeggio, 2 = Notes (PlayAs)
    int64_t updatedMs = 0; // the slot's heartbeat, in linkbus::nowMs() time
    int activePart = 0;
};

struct Summary
{
    std::set<std::string> liveTracks; // tracks of the current song currently hosted by live Link instances (including self)
    int linkedInstances = 0;          // total live instances sharing this song (or total live Link peers if no song)
};

inline bool isLive (const Peer& p, int64_t nowMs, int64_t ttlMs = kTtlMs) noexcept
{
    return p.updatedMs > 0 && nowMs >= p.updatedMs - 2000 && (nowMs - p.updatedMs) <= ttlMs;
}

inline bool sameSongLink (const link::SongRef& a, const SongLink& b)
{
    return (! a.path.empty() && a.path == b.path)
        || (! a.factory.empty() && a.factory == b.factory);
}

// The tracks of `song` that live peers play. `self` (when given) is left out: an instance reloading the song it plays does not see its
// own track as taken.
inline std::set<std::string> liveTracksFor (const SongLink& song, const std::vector<Peer>& peers,
                                            int64_t nowMs, int64_t ttlMs = kTtlMs, const std::string& self = {})
{
    std::set<std::string> out;
    const bool hasSong = ! song.path.empty() || ! song.factory.empty();
    for (const auto& p : peers)
    {
        if (! isLive (p, nowMs, ttlMs) || p.track.empty() || (! self.empty() && p.id == self))
            continue;
        if (! hasSong)
            continue;
        if (sameSongLink (p.song, song))
            out.insert (p.track);
    }
    return out;
}

inline Summary summarizeFor (const SongLink& song, const std::vector<Peer>& peers,
                             int64_t nowMs, int64_t ttlMs = kTtlMs)
{
    Summary s;
    const bool hasSong = ! song.path.empty() || ! song.factory.empty();
    for (const auto& p : peers)
    {
        if (! isLive (p, nowMs, ttlMs))
            continue;
        if (! hasSong)
        {
            ++s.linkedInstances;
        }
        else if (sameSongLink (p.song, song))
        {
            ++s.linkedInstances;
            if (! p.track.empty())
                s.liveTracks.insert (p.track);
        }
    }
    return s;
}

// Auto-assignment when a blank instance joins a song via Link:
// - If the instance has no preferred track and no prior track position (`blankJoin`), pick the first song track
//   not currently hosted by any live peer (`○`).
// - If all tracks are already taken (or the instance already has a preferred track), fall back to `link::pickTrack`.
inline int pickFreeTrack (const std::vector<std::string>& songTracks,
                          const std::set<std::string>& liveTracks,
                          const std::string& preferred,
                          int fallbackPos,
                          bool blankJoin)
{
    if (songTracks.empty())
        return -1;
    if (blankJoin && preferred.empty() && fallbackPos < 0)
    {
        for (size_t i = 0; i < songTracks.size(); ++i)
            if (liveTracks.find (songTracks[i]) == liveTracks.end())
                return (int) i;
    }
    return link::pickTrack (songTracks, preferred, fallbackPos);
}

// The track a song the user loads takes: the chosen one if no other live instance plays it, else the first one none plays,
// else (every track taken) the chosen one, or the first. -1 for a song without tracks.
inline int trackToTake (const std::vector<std::string>& songTracks, const std::set<std::string>& takenByOthers,
                        const std::string& preferred)
{
    if (songTracks.empty())
        return -1;
    const int chosen = link::pickTrack (songTracks, preferred, -1);
    if (takenByOthers.count (songTracks[(size_t) chosen]) == 0)
        return chosen;
    for (size_t i = 0; i < songTracks.size(); ++i)
        if (takenByOthers.count (songTracks[i]) == 0)
            return (int) i;
    return chosen;
}

// The song a blank new instance joins: the one most live peers other than `self` play, with a file or a factory id; on a
// tie, the one met first (`peers` come in slot order, so the lowest slot). nullopt when no live peer plays such a song.
inline std::optional<link::SongRef> songToJoin (const std::vector<Peer>& peers, const std::string& self,
                                                int64_t nowMs, int64_t ttlMs = kTtlMs)
{
    std::vector<std::pair<link::SongRef, int>> counts; // in order of first appearance
    for (const auto& p : peers)
    {
        if (p.id == self || ! isLive (p, nowMs, ttlMs) || (p.song.path.empty() && p.song.factory.empty()))
            continue;
        const auto same = [&p] (const auto& c)
        {
            return p.song.path.empty() ? c.first.path.empty() && c.first.factory == p.song.factory : c.first.path == p.song.path;
        };
        if (auto it = std::find_if (counts.begin(), counts.end(), same); it != counts.end())
            ++it->second;
        else
            counts.emplace_back (p.song, 1);
    }
    if (counts.empty())
        return std::nullopt;
    auto best = counts.begin();
    for (auto it = counts.begin(); it != counts.end(); ++it)
        if (it->second > best->second)
            best = it;
    return best->first;
}

// Majority part among live peers of the selected song; ties follow slot order.
inline std::optional<int> partToJoin (const std::vector<Peer>& peers, const link::SongRef& song,
                                      const std::string& self, int64_t nowMs, int partCount)
{
    std::vector<std::pair<int, int>> counts;
    for (const auto& p : peers)
    {
        const bool same = ! song.path.empty() ? p.song.path == song.path
                                               : ! song.factory.empty() && p.song.path.empty() && p.song.factory == song.factory;
        if (p.id == self || ! isLive (p, nowMs) || ! same || p.activePart < 0 || p.activePart >= partCount)
            continue;
        auto it = std::find_if (counts.begin(), counts.end(), [&p] (const auto& c) { return c.first == p.activePart; });
        if (it == counts.end()) counts.emplace_back (p.activePart, 1);
        else ++it->second;
    }
    if (counts.empty()) return std::nullopt;
    return std::max_element (counts.begin(), counts.end(), [] (const auto& a, const auto& b) { return a.second < b.second; })->first;
}

// The bus slot a Casal instance publishes. False if its id cannot be published (empty or too long).
inline bool presenceOf (linkbus::Presence& out, const Peer& p)
{
    return linkbus::makePresence (out, p.id, linkbus::Kind::casal, p.playAs, p.track, p.song.path, p.song.factory, p.song.name);
}

// What a reader makes of a slot: nothing unless it holds a Casal instance with an id; the heartbeat becomes `updatedMs`.
inline std::optional<Peer> peerFromPresence (const linkbus::Presence& s, uint64_t heartbeat)
{
    if (s.kind != linkbus::Kind::casal || s.idView().empty())
        return std::nullopt;
    Peer p;
    p.id = std::string (s.idView());
    p.song = { std::string (s.songPathView()), std::string (s.songFactoryView()), std::string (s.songNameView()) };
    p.track = std::string (s.trackView());
    p.playAs = std::clamp ((int) s.playAs, 0, 2);
    p.updatedMs = (int64_t) heartbeat;
    p.activePart = s.activePart;
    return p;
}

} // namespace casal::peers
