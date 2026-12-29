#include "check.h"

#include "CasalPeers.h"

#include <algorithm>
#include "TestPlatform.h"

TEST (casal_peers_live_expired_and_pick_free_track)
{
    casal::SongLink song;
    song.factory = "pop/pop-ballad";
    song.name = "Pop ballad";

    const int64_t now = 100000;
    std::vector<casal::peers::Peer> list;

    // Live peer on Chords.
    list.push_back ({ "inst-a", { "", "pop/pop-ballad", "Pop ballad" }, "Chords", 0, now - 500 });
    // Expired peer on Bass (older than kTtlMs = 3500 ms).
    list.push_back ({ "inst-b", { "", "pop/pop-ballad", "Pop ballad" }, "Bass", 1, now - 5000 });
    // Live peer on a different song.
    list.push_back ({ "inst-c", { "", "rock/alt-rock", "Alt rock" }, "Lead", 2, now - 200 });

    const auto live = casal::peers::liveTracksFor (song, list, now);
    CHECK (live.size() == 1);
    CHECK (live.count ("Chords") == 1);
    CHECK (live.count ("Bass") == 0);

    const auto sum = casal::peers::summarizeFor (song, list, now);
    CHECK (sum.linkedInstances == 1);
    CHECK (sum.liveTracks.size() == 1);

    // Blank instance joining via Link gets first free track ("Bass") instead of colliding with "Chords".
    const std::vector<std::string> tracks { "Chords", "Bass", "Lead" };
    CHECK (casal::peers::pickFreeTrack (tracks, live, "", -1, true) == 1);

    // If both Chords and Bass are taken, blank instance gets Lead (2).
    std::set<std::string> twoTaken { "Chords", "Bass" };
    CHECK (casal::peers::pickFreeTrack (tracks, twoTaken, "", -1, true) == 2);

    // If all tracks are taken, falls back cleanly to track 0.
    std::set<std::string> allTaken { "Chords", "Bass", "Lead" };
    CHECK (casal::peers::pickFreeTrack (tracks, allTaken, "", -1, true) == 0);

    // Non-blank instance with a preferred track keeps its preferred track ("Chords") even if another peer is on it.
    CHECK (casal::peers::pickFreeTrack (tracks, live, "Chords", 0, false) == 0);
}

TEST (casal_peers_a_loaded_song_takes_a_free_track)
{
    using casal::peers::trackToTake;
    const std::vector<std::string> tracks { "Chords", "Bass", "Pluck" };

    // Nobody else on the song: the chosen track, else the first.
    CHECK (trackToTake (tracks, {}, "Bass") == 1);
    CHECK (trackToTake (tracks, {}, "") == 0);
    CHECK (trackToTake (tracks, {}, "Lead") == 0);
    // The chosen track is free: kept. Taken: the first free one.
    CHECK (trackToTake (tracks, { "Chords" }, "Pluck") == 2);
    CHECK (trackToTake (tracks, { "Chords" }, "Chords") == 1);
    CHECK (trackToTake (tracks, { "Chords", "Bass" }, "") == 2);
    // Every track taken: the chosen one, or the first.
    CHECK (trackToTake (tracks, { "Chords", "Bass", "Pluck" }, "Bass") == 1);
    CHECK (trackToTake (tracks, { "Chords", "Bass", "Pluck" }, "") == 0);
    CHECK (trackToTake ({}, {}, "Bass") == -1);

    // The instance itself does not take its own track away (reloading the song it plays).
    casal::SongLink song;
    song.factory = "night-drive";
    const int64_t now = 100000;
    const std::vector<casal::peers::Peer> list {
        { "me", { "", "night-drive", "Night drive" }, "Chords", 0, now - 100 },
        { "b", { "", "night-drive", "Night drive" }, "Bass", 0, now - 100 },
    };
    const auto others = casal::peers::liveTracksFor (song, list, now, casal::peers::kTtlMs, "me");
    CHECK (others.size() == 1 && others.count ("Bass") == 1);
    CHECK (trackToTake (tracks, others, "Chords") == 0);
    CHECK (casal::peers::liveTracksFor (song, list, now).size() == 2); // without self: every live track
}

TEST (casal_peers_song_to_join_is_the_most_played_live_song)
{
    using casal::peers::Peer;
    const int64_t now = 100000;
    const std::string self = "me";

    // Nobody, only songless peers, only dead peers, or only this instance: nothing to join.
    CHECK (! casal::peers::songToJoin ({}, self, now));
    CHECK (! casal::peers::songToJoin ({ { "a", { "", "", "" }, "", 0, now - 100 } }, self, now));
    CHECK (! casal::peers::songToJoin ({ { "a", { "/s/x.casalsong", "", "X" }, "Chords", 0, now - 9000 } }, self, now));
    CHECK (! casal::peers::songToJoin ({ { "me", { "/s/x.casalsong", "", "X" }, "Chords", 0, now - 100 } }, self, now));

    // The song more live peers play wins over the one met first; a file and a factory id are different songs.
    const std::vector<Peer> list {
        { "a", { "", "pop/pop-ballad", "Pop ballad" }, "Chords", 0, now - 100 },
        { "b", { "/s/new.casalsong", "", "New" }, "Chords", 0, now - 100 },
        { "c", { "/s/new.casalsong", "", "New" }, "Bass", 1, now - 300 },
        { "d", { "", "pop/pop-ballad", "Pop ballad" }, "Bass", 1, now - 9000 }, // dead: does not count
    };
    const auto joined = casal::peers::songToJoin (list, self, now);
    CHECK (joined && joined->path == "/s/new.casalsong" && joined->factory.empty() && joined->name == "New");

    // A tie goes to the song of the lowest slot (the first in the list).
    const std::vector<Peer> tie {
        { "a", { "", "pop/pop-ballad", "Pop ballad" }, "Chords", 0, now - 100 },
        { "b", { "/s/new.casalsong", "", "New" }, "Chords", 0, now - 100 },
    };
    const auto first = casal::peers::songToJoin (tie, self, now);
    CHECK (first && first->factory == "pop/pop-ballad");
}

TEST (casal_peers_presence_round_trips_through_the_bus_and_expires)
{
    // Two mappings of one test segment stand for two Casal instances: no file is involved.
    char name[linkbus::kMaxSegmentName + 1] {};
    CHECK (linkbus::segmentName (name, "/pwlct.", (uint32_t) testProcessId()));
    linkbus::unlinkSegment (name);

    linkbus::Bus busA, busB;
    const int64_t t0 = linkbus::nowMs();
    CHECK (busA.open (name, t0) == linkbus::OpenState::ready);
    CHECK (busB.open (name, t0) == linkbus::OpenState::ready);

    casal::peers::Peer a { "peer-1", { "/tmp/my.casalsong", "", "My Song" }, "Chords", 0, 0 };
    casal::peers::Peer b { "peer-2", { "", "pop/pop-ballad", "Pop ballad" }, "Bass", 1, 0 };
    linkbus::Presence pa, pb;
    CHECK (casal::peers::presenceOf (pa, a));
    CHECK (casal::peers::presenceOf (pb, b));
    const int slotA = busA.claim (1111, t0, pa);
    const int slotB = busB.claim (2222, t0, pb);
    CHECK (slotA >= 0 && slotB >= 0 && slotA != slotB);

    // Read every slot from the other mapping, as pollPeers does.
    auto readAll = [&] (const linkbus::Bus& bus)
    {
        std::vector<casal::peers::Peer> out;
        for (int i = 0; i < linkbus::kSlots; ++i)
        {
            uint32_t seen = linkbus::kNeverSeen;
            linkbus::Presence copy;
            if (bus.ownerOf (i) != 0 && bus.read (i, seen, copy) == linkbus::ReadResult::changed)
                if (auto p = casal::peers::peerFromPresence (copy, bus.heartbeatOf (i)))
                    out.push_back (std::move (*p));
        }
        return out;
    };

    auto found = readAll (busB);
    CHECK (found.size() == 2);
    const auto itA = std::find_if (found.begin(), found.end(), [] (const auto& p) { return p.id == "peer-1"; });
    CHECK (itA != found.end());
    if (itA != found.end())
    {
        CHECK (itA->song.path == "/tmp/my.casalsong" && itA->song.name == "My Song" && itA->track == "Chords" && itA->playAs == 0);
        CHECK (casal::peers::isLive (*itA, linkbus::nowMs()));
    }

    casal::SongLink mine;
    mine.path = "/tmp/my.casalsong";
    const auto sum = casal::peers::summarizeFor (mine, found, linkbus::nowMs());
    CHECK (sum.linkedInstances == 1 && sum.liveTracks.count ("Chords") == 1);

    // A heartbeat older than the TTL is not live; a vacated slot is gone.
    const int64_t later = linkbus::nowMs() + casal::peers::kTtlMs + 1000;
    CHECK (casal::peers::summarizeFor (mine, found, later).linkedInstances == 0);
    CHECK (busA.vacate (slotA, 1111));
    found = readAll (busB);
    CHECK (found.size() == 1 && found[0].id == "peer-2" && found[0].track == "Bass" && found[0].playAs == 1);

    // A slot of another kind, or without an id, is not a Casal peer.
    linkbus::Presence blank {};
    CHECK (! casal::peers::peerFromPresence (blank, 1).has_value());
    CHECK (! casal::peers::presenceOf (pa, casal::peers::Peer {}));

    busA.close();
    busB.close();
    linkbus::unlinkSegment (name);
}

TEST (casal_join_part_uses_live_presence_for_the_selected_song)
{
    using namespace casal::peers;
    const int64_t now = 100000;
    const casal::link::SongRef song { "", "factory", "Song" };
    std::vector<Peer> peers {
        { "a", song, "A", 0, now, 3 },
        { "b", song, "B", 0, now, 2 },
        { "c", song, "C", 0, now, 2 },
        { "old", song, "D", 0, now - 9000, 3 },
        { "me", song, "E", 0, now, 3 },
        { "other", { "", "other", "" }, "F", 0, now, 3 },
        { "invalid", song, "G", 0, now, 99 },
    };
    CHECK (partToJoin (peers, song, "me", now, 4) == 2);
    CHECK (partToJoin ({ peers[0], peers[1] }, song, "me", now, 4) == 3); // tie: first slot
    CHECK (partToJoin (peers, song, "me", now, 2) == std::nullopt);
    linkbus::Presence presence {};
    CHECK (presenceOf (presence, peers[0]));
    linkbus::setLiveState (presence, 3, false, false, 0);
    const auto decoded = peerFromPresence (presence, now);
    CHECK (decoded && decoded->activePart == 3);
}
