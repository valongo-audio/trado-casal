#pragma once

// Pazo's live Pull/Push, the part both plugins share (C136, D144; moved here from casal/src/CasalLiveEdit.h when Trado needed it, E78.5).
// `pazo-link pull` bumps the bus's pullGeneration and every instance with a presence writes what it has in memory (unsaved edits included)
// to live/<id>.json; `pazo-link push` bumps pushGeneration and the instance reads live/<id>.patch.json, applies it if its editRev still
// matches and answers in live/<id>.ack.json. The contract is the one tools/pazo_link.h and Pazo's link.py read: snapshots and
// acknowledgements carry "gen" (the generation that asked for them) as a top-level number; "active_part" in JSON counts from 1.
// Here: the three files as JSON, the informative notice and the names of the files. Message thread only (it allocates).
#include <juce_core/juce_core.h>

#include <cmath>
#include <optional>
#include <string>

namespace liveedit
{
// The informative notice: which parts changed and where they stand, until the user's next gesture. No buttons, no dialog.
struct Notice
{
    enum State : int
    {
        none = 0,
        waiting,   // at the part change
        applied,
        cancelled  // you edited it
    };
    juce::String parts;
    int state = none;
    unsigned serial = 0;
};

inline juce::String noticeWhen (int state)
{
    switch (state)
    {
        case Notice::waiting: return "at the part change";
        case Notice::applied: return "applied";
        case Notice::cancelled: return "cancelled: you edited it";
        default: return {};
    }
}

// The first line of the notice: "Pazo · Chorus, Drop".
inline juce::String noticeHead (const Notice& n)
{
    return "Pazo" + juce::String::fromUTF8 (" \xc2\xb7 ") + n.parts;
}

// A part's name as the notice and last_patch_cancelled say it: its own, else "Part n".
inline juce::String partLabel (const std::string& name, int slot)
{
    return name.empty() ? "Part " + juce::String (slot + 1) : juce::String::fromUTF8 (name.c_str());
}

// --- The files -----------------------------------------------------------------------------------------------------------------

inline juce::File snapshotFile (const juce::File& dir, const std::string& id) { return dir.getChildFile (juce::String (id) + ".json"); }
inline juce::File patchFile (const juce::File& dir, const std::string& id) { return dir.getChildFile (juce::String (id) + ".patch.json"); }
inline juce::File ackFile (const juce::File& dir, const std::string& id) { return dir.getChildFile (juce::String (id) + ".ack.json"); }

// Temporary file + rename, so pazo-link never reads half a file. The temporary name ends in .tmp: neither pazo-link nor Pazo take it.
inline bool writeAtomically (const juce::File& target, const juce::String& text)
{
    if (! target.getParentDirectory().createDirectory())
        return false;
    const auto tmp = target.getSiblingFile (target.getFileName() + ".tmp");
    if (! tmp.replaceWithText (text, false, false, "\n"))
        return false;
    if (tmp.moveFileTo (target))
        return true;
    tmp.deleteFile();
    return false;
}

struct SnapshotInfo
{
    std::string id;
    std::string kind; // "casal" or "trado"
    juce::int64 gen = 0;
    juce::int64 editRev = 0;
    std::string track, songName;
    int activePart = 0; // 0-based here; written from 1
    bool songMode = false, playing = false;
    std::optional<std::string> noteMap;      // Trado: active note map name (or "Custom")
    std::optional<std::string> synthProfile; // Casal: active synth profile id ("" = Generic)
};

// live/<id>.json: the envelope Pazo reads (`payload` is the plugin's own song file), with last_patch_cancelled when there is one.
inline juce::String snapshotJson (const SnapshotInfo& i, const juce::var& payload, const juce::var& lastPatchCancelled)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("gen", i.gen);
    o->setProperty ("id", juce::String (i.id));
    o->setProperty ("kind", juce::String (i.kind));
    o->setProperty ("edit_rev", i.editRev);
    o->setProperty ("track", juce::String::fromUTF8 (i.track.c_str()));
    o->setProperty ("song_name", juce::String::fromUTF8 (i.songName.c_str()));
    o->setProperty ("active_part", i.activePart + 1);
    o->setProperty ("song_mode", i.songMode);
    o->setProperty ("playing", i.playing);
    if (i.noteMap)
        o->setProperty ("note_map", juce::String::fromUTF8 (i.noteMap->c_str()));
    if (i.synthProfile)
        o->setProperty ("synth_profile", juce::String::fromUTF8 (i.synthProfile->c_str()));
    if (! lastPatchCancelled.isVoid())
        o->setProperty ("last_patch_cancelled", lastPatchCancelled);
    o->setProperty ("payload", payload);
    return juce::JSON::toString (juce::var (o), true);
}

// last_patch_cancelled: {"gen", "parts", "reason": "user_edit"}, said once in the next snapshot.
inline juce::var cancelledJson (juce::int64 gen, const juce::String& part)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("gen", gen);
    o->setProperty ("parts", juce::Array<juce::var> { juce::var (part) });
    o->setProperty ("reason", "user_edit");
    return juce::var (o);
}

// live/<id>.ack.json. `applied` / `queued` carry new_edit_rev, `conflict` current_edit_rev, `error` a message.
inline juce::String ackJson (const std::string& id, const juce::String& status, juce::int64 gen, std::optional<juce::int64> newEditRev,
                             std::optional<juce::int64> currentEditRev = std::nullopt, const juce::String& message = {})
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("gen", gen);
    o->setProperty ("id", juce::String (id));
    o->setProperty ("status", status);
    if (newEditRev)
        o->setProperty ("new_edit_rev", *newEditRev);
    if (currentEditRev)
        o->setProperty ("current_edit_rev", *currentEditRev);
    if (message.isNotEmpty())
        o->setProperty ("message", message);
    return juce::JSON::toString (juce::var (o), true);
}

struct Patch
{
    juce::int64 editRev = 0;
    juce::var payload; // the plugin's own song file
    std::optional<bool> songMode;
    std::optional<std::string> noteMap;
    std::optional<std::string> synthProfile;
};

// live/<id>.patch.json as Pazo writes it: {"id", "kind", "edit_rev", "payload"} plus optional instance settings
// ("song_mode", "note_map", "synth_profile"). A patch for another id or kind, or without edit_rev or payload, is refused with `error`.
inline std::optional<Patch> readPatch (const juce::String& text, const std::string& id, const juce::String& kind, juce::String& error)
{
    const auto v = juce::JSON::parse (text);
    if (! v.isObject())
        return error = "the patch is not a JSON object", std::nullopt;
    if (v.hasProperty ("id") && v["id"].toString().toStdString() != id)
        return error = "the patch is for another instance", std::nullopt;
    if (v.hasProperty ("kind") && v["kind"].toString() != kind)
        return error = "the patch is not for " + kind, std::nullopt;
    const auto& rev = v["edit_rev"];
    if (! (rev.isInt() || rev.isInt64() || (rev.isDouble() && std::floor ((double) rev) == (double) rev)))
        return error = "the patch has no edit_rev", std::nullopt;
    if (! v["payload"].isObject())
        return error = "the patch has no payload", std::nullopt;
    Patch p;
    p.editRev = (juce::int64) rev;
    p.payload = v["payload"];
    if (v.hasProperty ("song_mode"))
    {
        if (! v["song_mode"].isBool())
            return error = "song_mode must be a boolean", std::nullopt;
        p.songMode = (bool) v["song_mode"];
    }
    if (v.hasProperty ("note_map"))
    {
        if (! v["note_map"].isString())
            return error = "note_map must be a string", std::nullopt;
        p.noteMap = v["note_map"].toString().toStdString();
    }
    if (v.hasProperty ("synth_profile"))
    {
        if (! v["synth_profile"].isString())
            return error = "synth_profile must be a string", std::nullopt;
        p.synthProfile = v["synth_profile"].toString().toStdString();
    }
    return p;
}
} // namespace liveedit
