#pragma once

// Link: instances with Link on follow each other's song and part — and Trado's part switches  —
// through the shared mailbox in `common/LinkMailbox.h` (~/Library/Application Support/Valongo Audio/link.json).
// This header keeps only Casal's own decision, track-picking and bank helpers; the mailbox format, bar-line math and atomic file I/O live
// in `common/LinkMailbox.h` so Trado and Casal share one implementation. Message thread only (allocates).
#include "CasalPattern.h"
#include "LinkMailbox.h"

#include <algorithm>
#include <string>
#include <vector>

namespace casal::link
{
using linkbox::kPollMs;
using linkbox::kLeadSeconds;
using linkbox::kMaxIdLength;
using linkbox::kMaxFileBytes;
using linkbox::Source;
using linkbox::SongRef;
using linkbox::Message;
using linkbox::writeMessage;
using linkbox::readSender;
using linkbox::readMessage;
using linkbox::barLineAhead;
using linkbox::barLineAtOrAfter;
using linkbox::defaultMailbox;
using linkbox::writeMailbox;
using linkbox::readMailbox;
using linkbox::Stamp;
using linkbox::stampOf;

inline constexpr int kHarmonyQuietMs = 150; // an edit of the shared harmony is sent once it has been still this long, so two messages never overwrite

// ---- What a Casal instance does with a message.

// What the receiving instance is, as the decision needs it.
struct Instance
{
    bool linkOn = true;
    bool followTrado = true; // the part changes of a Trado count (a Casal message does not depend on it)
    std::string self;     // its own `from`
    std::string lastSeen; // the id of the last message it read (or wrote)
    SongLink link;        // the song it has (path or factory id) and its track; no track = no song loaded
    bool blank = false;   // no song and nothing of its own (isBlank)
    int parts = 1;        // the parts its song has (partCount)
};

enum class Verdict
{
    ignore,
    song, // load the song (then go to the part, if it has it)
    part  // go to the part (same Casal song, or a part-only message from Trado)
};

inline bool sameSong (const SongRef& s, const SongLink& l)
{
    return (! s.path.empty() && s.path == l.path) || (! s.factory.empty() && s.factory == l.factory);
}

inline Verdict decide (const Message& m, const Instance& me)
{
    if (! me.linkOn || m.id == me.lastSeen || m.from == me.self)
        return Verdict::ignore;
    if (m.source == Source::trado)
        return me.followTrado && m.part < me.parts ? Verdict::part : Verdict::ignore;
    if (m.song.path.empty() && m.song.factory.empty())
        return m.part < me.parts ? Verdict::part : Verdict::ignore;
    if (sameSong (m.song, me.link))
        return m.part < me.parts ? Verdict::part : Verdict::ignore;
    // A song of another instance replaces whatever this one had, saved or not. Only work that belongs to no song stays: there is
    // no file to get it back from.
    if (me.link.track.empty() && ! me.blank)
        return Verdict::ignore;
    return Verdict::song;
}

// Nothing of its own: no part with a name or notes, or the bank as a new instance has it (the demo melody). The MIDI channel does not
// count: it is where the instance plays, not work.
inline bool isBlank (const BankSnapshot& bank)
{
    bool used = false;
    for (int i = 0; i < kPatterns && ! used; ++i)
    {
        used = ! bank.names[(size_t) i].empty();
        for (int k = 0; k < bank.patterns[(size_t) i].length[Gate]; ++k)
            used = used || bank.patterns[(size_t) i].steps[Gate][(size_t) k] != 0;
    }
    if (! used)
        return true;
    const auto freshOwner = newBankSnapshot();
    auto& fresh = *freshOwner;
    for (int i = 0; i < kPatterns; ++i)
        fresh.patterns[(size_t) i].channel = bank.patterns[(size_t) i].channel;
    return bank.patterns == fresh.patterns && bank.names == fresh.names;
}

// The parts a bank has: up to the last one with a name or notes, and at least up to the active one (what the part selector shows).
inline int partCount (const PatternBank& bank)
{
    int count = bank.getActive() + 1;
    for (int i = 0; i < kPatterns; ++i)
        if (! bank.partName (i).empty() || bank.slot (i).hasNotes())
            count = std::max (count, i + 1);
    return count;
}

// The track of the new song an instance takes: the one with its name, else the one at its position, else the first (-1: no tracks).
inline int pickTrack (const std::vector<std::string>& tracks, const std::string& name, int position)
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i] == name)
            return (int) i;
    if (position >= 0 && position < (int) tracks.size())
        return position;
    return tracks.empty() ? -1 : 0;
}
} // namespace casal::link
