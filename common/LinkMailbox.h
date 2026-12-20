#pragma once

// Shared Link mailbox for Trado and Casal (Casal C95/C111, Trado D128, E44.3):
// One small JSON file, ~/Library/Application Support/Valongo Audio/link.json, written atomically (temporary file + rename)
// and read/written only on the message thread. Holds only the last message:
//   - Casal message (source "casal"): { id, from, source, song { path, factory, name }, part, atPpq };
//     an empty path and factory carries only a part selection, not a song load.
//   - Trado message (source "trado"): { id, from, source, part, atPpq } (no song: Trado drives part switches only)
// Pure bar-line helpers (`barLineAtOrAfter`, `barLineAhead`) have zero allocation and are safe anywhere.
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

namespace linkbox
{
inline constexpr int kPollMs = 50;                      // how often an instance checks the mailbox (its date and size)
inline constexpr double kLeadSeconds = 0.25;            // a part change in Play waits for the first bar line at least this far ahead
inline constexpr int kMaxParts = 32;                    // Trado and Casal both have 32 part slots (0..31)
inline constexpr int kMaxIdLength = 64;
inline constexpr int kMaxSongPath = 512;
inline constexpr juce::int64 kMaxFileBytes = 16 * 1024; // a bigger mailbox is not a message of ours

enum class Source
{
    casal,
    trado
};

// The song a Casal message names: a file (path) or a factory song (its id), never both; the name is only shown.
struct SongRef
{
    std::string path, factory, name;
};

struct Message
{
    std::string id, from;        // id = "<from>:<n>": n counts the messages of that instance
    Source source = Source::casal;
    SongRef song;                // Casal: file, factory, or neither for a part-only message; empty for Trado
    int part = 0;                // 0..kMaxParts-1
    std::optional<double> atPpq; // host quarter notes where every instance switches part; nullopt = immediate
};

// ---- Pure bar-line math (no allocation, audio-thread safe).

// Next bar line at or after `ppq` (`ppq` itself when it lands on a bar line).
inline double barLineAtOrAfter (double ppq, double beatsPerBar) noexcept
{
    constexpr double kEps = 1e-9;
    const double bar = (std::isfinite (beatsPerBar) && beatsPerBar > 0.0) ? beatsPerBar : 4.0;
    return std::ceil (ppq / bar - kEps) * bar;
}

// First bar line at least `leadSeconds` ahead of `ppq`, so other instances polling every kPollMs read the mailbox in time.
inline double barLineAhead (double ppq, double bpm, double beatsPerBar, double leadSeconds = kLeadSeconds) noexcept
{
    return barLineAtOrAfter (ppq + std::max (0.0, leadSeconds) * std::max (0.0, bpm) / 60.0, beatsPerBar);
}

// ---- Message serialization and validation (message thread: allocates).

inline juce::String writeMessage (const Message& m)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("id", juce::String::fromUTF8 (m.id.c_str()));
    root->setProperty ("from", juce::String::fromUTF8 (m.from.c_str()));
    root->setProperty ("source", m.source == Source::trado ? "trado" : "casal");
    if (m.source == Source::casal)
    {
        auto* song = new juce::DynamicObject();
        song->setProperty ("path", juce::String::fromUTF8 (m.song.path.c_str()));
        song->setProperty ("factory", juce::String::fromUTF8 (m.song.factory.c_str()));
        song->setProperty ("name", juce::String::fromUTF8 (m.song.name.c_str()));
        root->setProperty ("song", juce::var (song));
    }
    root->setProperty ("part", m.part);
    root->setProperty ("atPpq", m.atPpq ? juce::var (*m.atPpq) : juce::var());
    return juce::JSON::toString (juce::var (root), true);
}

// Validates id and from (`id == "<from>:<non-empty>"`).
inline bool readIdentity (const juce::var& v, std::string& id, std::string& from)
{
    const auto str = [] (const juce::var& x, std::string& out, size_t max)
    {
        if (! x.isString())
            return false;
        out = x.toString().toStdString();
        return out.size() <= max;
    };
    if (! str (v["id"], id, kMaxIdLength) || ! str (v["from"], from, kMaxIdLength))
        return false;
    return ! from.empty() && id.rfind (from + ":", 0) == 0 && id.size() > from.size() + 1;
}

// Who sent a Casal message and which song it is about (shared with CasalHarmonyLink); false if any field is missing or wrong.
inline bool readSender (const juce::var& v, std::string& id, std::string& from, SongRef& ref, bool allowPartOnly = false)
{
    if (! readIdentity (v, id, from))
        return false;
    const auto str = [] (const juce::var& x, std::string& out, size_t max)
    {
        if (! x.isString())
            return false;
        out = x.toString().toStdString();
        return out.size() <= max;
    };
    const auto& song = v["song"];
    if (! song.isObject()
        || ! str (song["path"], ref.path, (size_t) kMaxSongPath)
        || ! str (song["factory"], ref.factory, (size_t) kMaxSongPath)
        || ! str (song["name"], ref.name, (size_t) kMaxSongPath))
        return false;
    return allowPartOnly ? (ref.path.empty() || ref.factory.empty()) : (ref.path.empty() != ref.factory.empty());
}

// nullopt: not a valid message (bad JSON, missing or invalid field): the instance ignores it.
inline std::optional<Message> readMessage (const juce::String& text)
{
    const auto v = juce::JSON::parse (text);
    auto* obj = v.getDynamicObject();
    if (obj == nullptr)
        return std::nullopt;

    Message m;
    if (obj->hasProperty ("source"))
    {
        const auto& src = v["source"];
        if (! src.isString())
            return std::nullopt;
        const auto s = src.toString();
        if (s == "casal")
            m.source = Source::casal;
        else if (s == "trado")
            m.source = Source::trado;
        else
            return std::nullopt;
    }
    else
    {
        m.source = Source::casal;
    }

    if (m.source == Source::casal)
    {
        if (! readSender (v, m.id, m.from, m.song, obj->hasProperty ("source")))
            return std::nullopt;
    }
    else
    {
        if (! readIdentity (v, m.id, m.from))
            return std::nullopt;
        if (obj->hasProperty ("song") && ! v["song"].isVoid())
            return std::nullopt; // Trado messages never carry a Casal song
    }

    const auto& part = v["part"];
    if (! (part.isInt() || part.isInt64()) || (juce::int64) part < 0 || (juce::int64) part >= kMaxParts)
        return std::nullopt;
    m.part = (int) part;

    if (! obj->hasProperty ("atPpq"))
        return std::nullopt;
    const auto& at = v["atPpq"];
    if (at.isDouble() || at.isInt() || at.isInt64())
    {
        const double ppq = at;
        if (! std::isfinite (ppq) || ppq < 0.0)
            return std::nullopt;
        m.atPpq = ppq;
    }
    else if (! at.isVoid())
        return std::nullopt;
    return m;
}

// ---- Mailbox file I/O (message thread).

inline juce::File defaultMailbox()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support").getChildFile ("Valongo Audio").getChildFile ("link.json");
}

// Atomic write: text goes to a temporary file next to the mailbox, then replaces it via rename.
inline bool writeMailbox (const juce::File& file, const Message& m)
{
    if (! file.getParentDirectory().createDirectory())
        return false;
    juce::TemporaryFile temp (file);
    return temp.getFile().replaceWithText (writeMessage (m)) && temp.overwriteTargetFileWithTemporary();
}

inline std::optional<Message> readMailbox (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return std::nullopt;
    return readMessage (file.loadFileAsString());
}

// File modification time and size: the mailbox is only parsed when either changes.
struct Stamp
{
    juce::Time time;
    juce::int64 size = -1;
    bool operator== (const Stamp& o) const { return time == o.time && size == o.size; }
};

inline Stamp stampOf (const juce::File& file)
{
    return file.existsAsFile() ? Stamp { file.getLastModificationTime(), file.getSize() } : Stamp {};
}
} // namespace linkbox
