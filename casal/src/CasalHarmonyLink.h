#pragma once

// Live harmony of the Link: the instances with Link on and the same song share what the song file keeps common to
// its tracks, part by part: the name, the key and the chords. The sender compares what its bank has with a reference and sends only the
// fields that changed, in a second file next to the mailbox:
//   { "id", "from", "song": {path, factory, name}, "parts": [ { "part": 0-31, "name"?, "key"?: {root, scale}, "chord"?: {as in a pattern} } ],
//     "qualities"?: [ the custom chord qualities those chords use ] }
// Everything here is pure or plain file reading. Message thread only (allocates).
#include "CasalLink.h"
#include "CasalSong.h"

#include <memory>

namespace casal::link
{
inline constexpr juce::int64 kMaxHarmonyBytes = 256 * 1024;

enum HarmonyField
{
    NameField = 1,
    KeyField = 2,
    ChordField = 4
};

// The chord lane of a part as a song file keeps it: only the cells up to `length` count (the ones past it are hidden, and each instance
// keeps its own).
struct ChordLane
{
    int harmonize = 0, shape = 0, stepsPerChord = 1, length = 1;
    std::array<uint8_t, kMaxChords> degree {}, quality {}, steps {};
    bool operator== (const ChordLane& o) const
    {
        const int n = std::clamp (length, 0, kMaxChords);
        return harmonize == o.harmonize && shape == o.shape && stepsPerChord == o.stepsPerChord && length == o.length
               && std::equal (degree.begin(), degree.begin() + n, o.degree.begin())
               && std::equal (quality.begin(), quality.begin() + n, o.quality.begin())
               && std::equal (steps.begin(), steps.begin() + n, o.steps.begin());
    }
    bool operator!= (const ChordLane& o) const { return ! (*this == o); }
};

inline ChordLane chordOf (const Snapshot& s)
{
    return { s.harmonize, s.shape, s.stepsPerChord, s.chordLength, s.chordDegree, s.chordQuality, s.chordSteps };
}

inline void copyLane (Snapshot& to, const ChordLane& from)
{
    to.harmonize = from.harmonize;
    to.shape = from.shape;
    to.stepsPerChord = from.stepsPerChord;
    to.chordLength = from.length;
    for (size_t k = 0; k < (size_t) std::clamp (from.length, 0, kMaxChords); ++k)
    {
        to.chordDegree[k] = from.degree[k];
        to.chordQuality[k] = from.quality[k];
        to.chordSteps[k] = from.steps[k];
    }
}

// What a part shares. `used` (a name or notes) is not shared: like Save song, only a part in use sends its key and chords.
struct PartCommon
{
    std::string name;
    SongKey key;
    ChordLane chord;
    bool used = false;
    bool operator== (const PartCommon& o) const { return name == o.name && key == o.key && chord == o.chord && used == o.used; }
};

using Common = std::array<PartCommon, kPatterns>;

inline Common commonOf (const PatternBank& bank)
{
    Common out;
    for (int i = 0; i < kPatterns; ++i)
    {
        const auto s = bank.slot (i).snapshot();
        auto& p = out[(size_t) i];
        p.name = bank.partName (i);
        p.key = { s.root, s.mode };
        p.chord = chordOf (s);
        p.used = ! p.name.empty() || bank.slot (i).hasNotes();
    }
    return out;
}

// ---- What changed.

struct FieldMask
{
    std::array<uint8_t, kPatterns> part {}; // HarmonyField bits
    bool any() const
    {
        for (const auto m : part)
            if (m != 0)
                return true;
        return false;
    }
};

// What `now` has to send against `reference`. A part not in use keeps its key and chords waiting; with `ownHarmony` chords never travel.
inline FieldMask changedFields (const Common& reference, const Common& now, bool ownHarmony)
{
    FieldMask out;
    for (size_t i = 0; i < (size_t) kPatterns; ++i)
    {
        const auto& a = reference[i];
        const auto& b = now[i];
        int mask = a.name != b.name ? NameField : 0;
        if (b.used)
        {
            if (! (a.key == b.key))
                mask |= KeyField;
            if (! ownHarmony && a.chord != b.chord)
                mask |= ChordField;
        }
        out.part[i] = (uint8_t) mask;
    }
    return out;
}

// The reference takes the fields of `mask` from `now` (what was sent, or received).
inline void takeFields (Common& reference, const Common& now, const FieldMask& mask)
{
    for (size_t i = 0; i < (size_t) kPatterns; ++i)
    {
        if ((mask.part[i] & NameField) != 0)
            reference[i].name = now[i].name;
        if ((mask.part[i] & KeyField) != 0)
            reference[i].key = now[i].key;
        if ((mask.part[i] & ChordField) != 0)
            reference[i].chord = now[i].chord;
    }
}

// ---- The message.

struct PartChange
{
    int part = 0;
    std::optional<std::string> name;
    std::optional<SongKey> key;
    juce::var chord; // as a pattern writes it; void = not sent
};

struct HarmonyMessage
{
    std::string id, from;
    SongRef song;
    std::vector<PartChange> parts;
    juce::Array<juce::var> qualities;
};

// The fields of `mask` as `bank` has them, with the definition of every custom chord quality they use (`lib` is the sender's).
inline HarmonyMessage harmonyMessage (const FieldMask& mask, const PatternBank& bank, const Library& lib)
{
    HarmonyMessage m;
    std::set<juce::String> custom;
    for (int i = 0; i < kPatterns; ++i)
    {
        const int fields = mask.part[(size_t) i];
        if (fields == 0)
            continue;
        const auto s = bank.slot (i).snapshot();
        PartChange c;
        c.part = i;
        if ((fields & NameField) != 0)
            c.name = bank.partName (i);
        if ((fields & KeyField) != 0)
            c.key = SongKey { s.root, s.mode };
        if ((fields & ChordField) != 0)
        {
            c.chord = preset::patternToVar (s, lib.qualities, lib.music)["chord"];
            const auto use = [&] (int index)
            {
                if (index >= 0 && index < lib.qualities.size)
                    custom.insert (juce::String (lib.qualities.items[(size_t) index].id));
            };
            use (s.shape);
            for (int k = 0; k < s.chordLength; ++k)
                use ((int) s.chordQuality[(size_t) k] - 1);
        }
        m.parts.push_back (std::move (c));
    }
    for (const auto& id : custom)
        if (const auto entry = blocks::customEntry (lib, "qualities", id); ! entry.isVoid())
            m.qualities.add (entry);
    return m;
}

inline juce::String writeHarmony (const HarmonyMessage& m)
{
    auto* song = new juce::DynamicObject();
    song->setProperty ("path", juce::String::fromUTF8 (m.song.path.c_str()));
    song->setProperty ("factory", juce::String::fromUTF8 (m.song.factory.c_str()));
    song->setProperty ("name", juce::String::fromUTF8 (m.song.name.c_str()));
    juce::Array<juce::var> parts;
    for (const auto& c : m.parts)
    {
        auto* p = new juce::DynamicObject();
        p->setProperty ("part", c.part);
        if (c.name)
            p->setProperty ("name", juce::String::fromUTF8 (c.name->c_str()));
        if (c.key)
        {
            auto* key = new juce::DynamicObject();
            key->setProperty ("root", preset::kRoots[c.key->root]);
            key->setProperty ("scale", scaleDef (c.key->mode).name);
            p->setProperty ("key", juce::var (key));
        }
        if (! c.chord.isVoid())
            p->setProperty ("chord", c.chord);
        parts.add (juce::var (p));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("id", juce::String::fromUTF8 (m.id.c_str()));
    root->setProperty ("from", juce::String::fromUTF8 (m.from.c_str()));
    root->setProperty ("song", juce::var (song));
    root->setProperty ("parts", parts);
    if (! m.qualities.isEmpty())
        root->setProperty ("qualities", m.qualities);
    return juce::JSON::toString (juce::var (root), true);
}

// nullopt: not a message. The chords are checked when they are applied, against the receiver's library.
inline std::optional<HarmonyMessage> readHarmony (const juce::String& text)
{
    const auto v = juce::JSON::parse (text);
    HarmonyMessage m;
    if (! v.isObject() || ! readSender (v, m.id, m.from, m.song))
        return std::nullopt;
    const auto* parts = v["parts"].getArray();
    if (parts == nullptr || parts->isEmpty() || parts->size() > kPatterns)
        return std::nullopt;
    for (const auto& p : *parts)
    {
        PartChange c;
        if (! p.isObject() || ! (p["part"].isInt() || p["part"].isInt64()) || (juce::int64) p["part"] < 0 || (juce::int64) p["part"] >= kPatterns)
            return std::nullopt;
        c.part = (int) p["part"];
        const auto* object = p.getDynamicObject();
        if (object->hasProperty ("name"))
        {
            const auto name = p["name"].toString().toStdString();
            if (! p["name"].isString() || ! validPartName (name))
                return std::nullopt;
            c.name = name;
        }
        if (object->hasProperty ("key"))
        {
            const auto key = p["key"];
            SongKey k { -1, -1 };
            for (int r = 0; r < 12; ++r)
                if (key["root"].toString() == preset::kRoots[r])
                    k.root = r;
            for (int s = 0; s < kNumModes; ++s)
                if (key["scale"].toString() == scaleDef (s).name)
                    k.mode = s;
            if (k.root < 0 || k.mode < 0)
                return std::nullopt;
            c.key = k;
        }
        if (object->hasProperty ("chord"))
        {
            c.chord = p["chord"];
            for (const char* needed : { "harmonize", "shape", "stepsPerChord", "cells" }) // a whole lane, never a piece of one
                if (! c.chord.isObject() || ! c.chord.getDynamicObject()->hasProperty (needed))
                    return std::nullopt;
        }
        m.parts.push_back (std::move (c));
    }
    if (v.getDynamicObject()->hasProperty ("qualities"))
    {
        const auto* list = v["qualities"].getArray();
        if (list == nullptr || list->size() > kMaxQualities)
            return std::nullopt;
        m.qualities = *list;
    }
    return m;
}

// ---- Applying it.

// `lib` plus the qualities of `list` it does not have (appended, so no index moves); `lib` itself if it has them all, null if one is
// not valid.
inline std::shared_ptr<const Library> withQualities (std::shared_ptr<const Library> lib, const juce::Array<juce::var>& list)
{
    juce::var data = lib->custom.isEmpty() ? juce::var (new juce::DynamicObject()) : juce::JSON::parse (lib->custom);
    juce::Array<juce::var> qualities;
    if (const auto* had = data["qualities"].getArray())
        qualities = *had;
    bool grew = false;
    for (const auto& entry : list)
    {
        const auto id = entry["id"].toString().toStdString();
        if (id.empty() || ! entry.isObject())
            return nullptr;
        if (lib->qualities.indexOf (id) >= 0)
            continue; // the receiver's own definition stays
        auto copy = juce::JSON::parse (juce::JSON::toString (entry, true));
        copy.getDynamicObject()->setProperty ("category", "song");
        qualities.add (copy);
        grew = true;
    }
    if (! grew)
        return lib;
    data.getDynamicObject()->setProperty ("qualities", qualities);
    return buildLibrary (juce::JSON::toString (data, true));
}

struct Incoming
{
    std::shared_ptr<const Library> library; // the receiver's, or a bigger one if the message brought a quality
    FieldMask mask;                         // what the message has for this instance
    Common values;                          // those fields, ready to write (only the ones in `mask` count)
};

// The message in the receiver's terms, or nullopt if anything in it is not valid (then nothing is applied). With `ownHarmony` the
// chords are not for this instance.
inline std::optional<Incoming> readIncoming (const HarmonyMessage& m, std::shared_ptr<const Library> lib, bool ownHarmony)
{
    Incoming out;
    out.library = withQualities (std::move (lib), m.qualities);
    if (out.library == nullptr)
        return std::nullopt;
    for (const auto& c : m.parts)
    {
        auto& value = out.values[(size_t) c.part];
        int mask = 0;
        if (c.name)
        {
            value.name = *c.name;
            mask |= NameField;
        }
        if (c.key)
        {
            value.key = *c.key;
            mask |= KeyField;
        }
        if (! c.chord.isVoid() && ! ownHarmony)
        {
            auto* pattern = new juce::DynamicObject();
            pattern->setProperty ("chord", c.chord);
            preset::Reader reader { out.library->qualities, out.library->music, {} };
            auto s = Pattern::emptySnapshot();
            if (! reader.pattern (juce::var (pattern), s, "Part") || ! s.valid())
                return std::nullopt;
            value.chord = chordOf (s);
            mask |= ChordField;
        }
        out.mask.part[(size_t) c.part] = (uint8_t) mask;
    }
    return out;
}

// Writes the fields of `mask` into the part `s` (the key and the chords; the name is the bank's).
inline void writeFields (Snapshot& s, const PartCommon& value, int mask)
{
    if ((mask & KeyField) != 0)
    {
        s.root = value.key.root;
        s.mode = value.key.mode;
    }
    if ((mask & ChordField) != 0)
        copyLane (s, value.chord);
}

// Writes what came into the bank, as an edit would (only the shared atomics of each part), and returns the fields that changed.
inline FieldMask applyIncoming (PatternBank& bank, const Incoming& in)
{
    FieldMask changed;
    for (int i = 0; i < kPatterns; ++i)
    {
        const int mask = in.mask.part[(size_t) i];
        if (mask == 0)
            continue;
        const auto& value = in.values[(size_t) i];
        auto& slot = bank.slot (i);
        const auto before = slot.snapshot();
        int different = 0;
        if ((mask & NameField) != 0 && bank.partName (i) != value.name)
        {
            bank.setPartName (i, value.name);
            different |= NameField;
        }
        if ((mask & KeyField) != 0 && ! (SongKey { before.root, before.mode } == value.key))
        {
            slot.setRoot (value.key.root);
            slot.setMode (value.key.mode);
            different |= KeyField;
        }
        if ((mask & ChordField) != 0 && chordOf (before) != value.chord)
        {
            const auto& lane = value.chord;
            slot.setHarmonize (lane.harmonize);
            slot.setShape (lane.shape);
            slot.setStepsPerChord (lane.stepsPerChord);
            for (int k = 0; k < lane.length; ++k)
            {
                slot.setChord (k, lane.degree[(size_t) k], lane.quality[(size_t) k]);
                slot.setChordSteps (k, lane.steps[(size_t) k]);
            }
            slot.setChordLength (lane.length);
            different |= ChordField;
        }
        changed.part[(size_t) i] = (uint8_t) different;
    }
    return changed;
}

// ---- The file.

inline juce::File harmonyFileFor (const juce::File& mailbox)
{
    return mailbox.getSiblingFile (mailbox.getFileNameWithoutExtension() + "-harmony.json");
}

inline bool writeHarmonyFile (const juce::File& file, const HarmonyMessage& m)
{
    const auto text = writeHarmony (m);
    if (text.getNumBytesAsUTF8() > (size_t) kMaxHarmonyBytes || ! file.getParentDirectory().createDirectory())
        return false;
    juce::TemporaryFile temp (file);
    return temp.getFile().replaceWithText (text) && temp.overwriteTargetFileWithTemporary();
}

inline std::optional<HarmonyMessage> readHarmonyFile (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > kMaxHarmonyBytes)
        return std::nullopt;
    return readHarmony (file.loadFileAsString());
}
} // namespace casal::link
