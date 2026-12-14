#pragma once

// Casal saved state (version 1, C115 clean v1 baseline: includes the 32 patterns, host sync/mute/transpose, chromatic chords, Voice lock/pin, Link, clockMode, wantedTrack, and custom library): XML with a version number; the root holds the 32 patterns (PATTERN elements) and instance settings.
// States from `kMinStateVersion`..`kStateVersion` migrate forward step-by-step; versions below `kMinStateVersion`, above `kStateVersion`, or with any invalid value are rejected whole and leave the live bank untouched. Message thread only (allocates).
#include "CasalMusicData.h"
#include "CasalPattern.h"

#include <juce_core/juce_core.h>
#include <optional>

namespace casal
{
inline constexpr int kMinStateVersion = 1; // clean v1 baseline; future schema bumps migrate forward from v1 -> v2 ->...
inline constexpr int kStateVersion = 5;    // v2 adds `bindOn` (MIDI Bind 1-finger mode); v3 adds `songMode` and `bars` per part; v4 adds `followTrado`; v5 adds `synthProfile`
inline constexpr const char* kStateTag = "CASAL";
inline constexpr const char* kPatternTag = "PATTERN";
inline constexpr const char* kVoiceLockTag = "VOICELOCK"; // the closed Voice lock; absent = open
inline constexpr const char* kVoicePinTag = "VOICEPIN";   // the pinned voice of the instance; absent = not pinned
inline constexpr const char* kLibraryTag = "LIBRARY"; // the custom data of the library as JSON text; absent = the factory tables

// One forward-migration step that transforms a valid <CASAL> XML element from `fromVersion` to `fromVersion + 1`.
// Returning false aborts migration and rejects the state.
using StateMigrationStep = bool (*) (juce::XmlElement& xml, int fromVersion);

// Built-in forward-migration table.
inline bool applyStateMigrationStep (juce::XmlElement& xml, int fromVersion)
{
    if (fromVersion == 1)
    {
        // v1 -> v2: add `bindOn` defaulting to 0 (off) so all v1 DAW sessions open intact.
        if (! xml.hasAttribute ("bindOn"))
            xml.setAttribute ("bindOn", 0);
        return true;
    }
    if (fromVersion == 2)
    {
        // v2 -> v3: Song mode off (Loop, as before) and every part at its natural length (`bars` 0).
        if (! xml.hasAttribute ("songMode"))
            xml.setAttribute ("songMode", 0);
        for (auto* child : xml.getChildWithTagNameIterator (kPatternTag))
            if (! child->hasAttribute ("bars"))
                child->setAttribute ("bars", 0);
        return true;
    }
    if (fromVersion == 3)
    {
        // v3 -> v4: follow Trado on, as every instance did before the switch existed.
        if (! xml.hasAttribute ("followTrado"))
            xml.setAttribute ("followTrado", 1);
        return true;
    }
    if (fromVersion == 4)
    {
        // v4 -> v5: no synth profile (Generic), as every instance behaved before.
        if (! xml.hasAttribute ("synthProfile"))
            xml.setAttribute ("synthProfile", "");
        return true;
    }
    return false;
}

// Migrates a <CASAL> XML document forward step-by-step from its current `version` up to `targetVersion`.
// Rejects documents with a wrong root tag, missing/non-numeric version, or version outside [kMinStateVersion, targetVersion].
inline bool migrateStateXml (juce::XmlElement& xml, int targetVersion = kStateVersion, StateMigrationStep step = nullptr)
{
    if (! xml.hasTagName (kStateTag) || targetVersion < kMinStateVersion || ! xml.hasAttribute ("version"))
        return false;
    const auto verText = xml.getStringAttribute ("version");
    if (verText.isEmpty() || verText.length() > 4 || ! verText.containsOnly ("0123456789"))
        return false;
    int version = verText.getIntValue();
    if (version < kMinStateVersion || version > targetVersion)
        return false;
    const auto fn = step != nullptr ? step : &applyStateMigrationStep;
    while (version < targetVersion)
    {
        if (! fn (xml, version))
            return false;
        ++version;
        xml.setAttribute ("version", version);
    }
    return true;
}

inline std::unique_ptr<juce::XmlElement> writePattern (const Snapshot& s)
{
    auto xml = std::make_unique<juce::XmlElement> (kPatternTag);
    xml->setAttribute ("root", s.root);
    xml->setAttribute ("mode", s.mode);
    xml->setAttribute ("rate", s.rate);
    xml->setAttribute ("swing", s.swing);
    xml->setAttribute ("humanizeTime", s.humanizeTime);
    xml->setAttribute ("humanizeVelocity", s.humanizeVelocity);
    xml->setAttribute ("velocity", s.velocity);
    xml->setAttribute ("channel", s.channel);
    xml->setAttribute ("seed", juce::String ((juce::int64) s.seed));
    xml->setAttribute ("harmonize", s.harmonize);
    xml->setAttribute ("shape", s.shape);
    xml->setAttribute ("voice", s.voiceMode);
    xml->setAttribute ("voicing", s.voicing);
    xml->setAttribute ("registerLow", s.registerLow);
    xml->setAttribute ("registerHigh", s.registerHigh);
    xml->setAttribute ("voiceLeading", s.voiceLeading ? 1 : 0);
    xml->setAttribute ("strum", s.strum);
    xml->setAttribute ("passing", s.passing);
    xml->setAttribute ("pitchModeA", s.pitchMode[0]);
    xml->setAttribute ("pitchModeB", s.pitchMode[1]);
    xml->setAttribute ("ccNumbers", juce::String (s.ccNumber[0]) + "," + juce::String (s.ccNumber[1]) + "," + juce::String (s.ccNumber[2]));

    for (int l = 0; l < kLanes; ++l)
    {
        auto* lane = xml->createNewChildElement ("LANE");
        lane->setAttribute ("id", l);
        lane->setAttribute ("length", s.length[(size_t) l]);
        lane->setAttribute ("on", s.laneOn[(size_t) l] ? 1 : 0);
        lane->setAttribute ("locks", juce::String ((juce::int64) s.locks[(size_t) l]));
        lane->setAttribute ("direction", s.direction[(size_t) l]);
        lane->setAttribute ("rotation", s.rotation[(size_t) l]);
        lane->setAttribute ("rateShift", s.rateShift[(size_t) l]);
        juce::StringArray values;
        for (int i = 0; i < kMaxSteps; ++i)
            values.add (juce::String ((int) s.steps[(size_t) l][(size_t) i]));
        lane->setAttribute ("steps", values.joinIntoString (","));
    }

    auto* chord = xml->createNewChildElement ("CHORD");
    chord->setAttribute ("length", s.chordLength);
    chord->setAttribute ("stepsPerChord", s.stepsPerChord);
    juce::StringArray degrees, qualities, steps;
    for (int i = 0; i < kMaxChords; ++i)
    {
        degrees.add (juce::String ((int) s.chordDegree[(size_t) i]));
        qualities.add (juce::String ((int) s.chordQuality[(size_t) i]));
        steps.add (juce::String ((int) s.chordSteps[(size_t) i]));
    }
    chord->setAttribute ("degrees", degrees.joinIntoString (","));
    chord->setAttribute ("qualities", qualities.joinIntoString (","));
    chord->setAttribute ("steps", steps.joinIntoString (","));
    return xml;
}

// Parses and validates one pattern without applying anything. nullopt = reject.
inline std::optional<Snapshot> readPattern (const juce::XmlElement* xml)
{
    if (xml == nullptr || ! xml->hasTagName (kPatternTag))
        return std::nullopt;

    Snapshot s;
    s.root = xml->getIntAttribute ("root", -1);
    s.mode = xml->getIntAttribute ("mode", -1);
    s.rate = xml->getIntAttribute ("rate", -1);
    s.swing = xml->getIntAttribute ("swing", -1);
    s.humanizeTime = xml->getIntAttribute ("humanizeTime", -1);
    s.humanizeVelocity = xml->getIntAttribute ("humanizeVelocity", -1);
    s.velocity = xml->getIntAttribute ("velocity", -1);
    s.channel = xml->getIntAttribute ("channel", -1);
    const auto seed = xml->getStringAttribute ("seed").getLargeIntValue();
    if (seed < 0 || seed > 0xFFFFFFFFll)
        return std::nullopt;
    s.seed = (uint32_t) seed;

    s.harmonize = xml->getIntAttribute ("harmonize", -1);
    s.shape = xml->getIntAttribute ("shape", -1);
    s.voiceMode = xml->getIntAttribute ("voice", -1);
    s.voicing = xml->getIntAttribute ("voicing", -1);
    s.registerLow = xml->getIntAttribute ("registerLow", -1);
    s.registerHigh = xml->getIntAttribute ("registerHigh", -1);
    const int leading = xml->getIntAttribute ("voiceLeading", -1);
    if (leading != 0 && leading != 1)
        return std::nullopt;
    s.voiceLeading = leading == 1;
    s.strum = xml->getIntAttribute ("strum", -1);
    s.passing = xml->getIntAttribute ("passing", -1);
    s.pitchMode = { xml->getIntAttribute ("pitchModeA", -1), xml->getIntAttribute ("pitchModeB", -1) };

    const auto ccs = juce::StringArray::fromTokens (xml->getStringAttribute ("ccNumbers"), ",", "");
    if (ccs.size() != kCcLanes)
        return std::nullopt;
    for (int c = 0; c < kCcLanes; ++c)
        s.ccNumber[(size_t) c] = ccs[c].containsOnly ("0123456789") && ccs[c].isNotEmpty() && ccs[c].length() <= 3 ? ccs[c].getIntValue() : -1; // range by valid()

    const auto* chord = xml->getChildByName ("CHORD");
    if (chord == nullptr || xml->getNumChildElements() != kLanes + 1)
        return std::nullopt;
    s.chordLength = chord->getIntAttribute ("length", 0);
    s.stepsPerChord = chord->getIntAttribute ("stepsPerChord", 0);
    const auto degrees = juce::StringArray::fromTokens (chord->getStringAttribute ("degrees"), ",", "");
    const auto qualities = juce::StringArray::fromTokens (chord->getStringAttribute ("qualities"), ",", "");
    const auto chordSteps = juce::StringArray::fromTokens (chord->getStringAttribute ("steps"), ",", "");
    if (degrees.size() != kMaxChords || qualities.size() != kMaxChords || chordSteps.size() != kMaxChords)
        return std::nullopt;
    for (int i = 0; i < kMaxChords; ++i)
    {
        const int d = degrees[i].getIntValue(), q = qualities[i].getIntValue(), n = chordSteps[i].getIntValue();
        if (d < 0 || d > 255 || q < 0 || q > 255 || n < 0 || n > 255) // the range proper is checked by Snapshot::valid()
            return std::nullopt;
        s.chordDegree[(size_t) i] = (uint8_t) d;
        s.chordQuality[(size_t) i] = (uint8_t) q;
        s.chordSteps[(size_t) i] = (uint8_t) n;
    }

    int seen = 0;
    for (auto* lane : xml->getChildWithTagNameIterator ("LANE"))
    {
        const int id = lane->getIntAttribute ("id", -1);
        if (id < 0 || id >= kLanes || (seen & (1 << id)))
            return std::nullopt;
        seen |= 1 << id;
        s.length[(size_t) id] = lane->getIntAttribute ("length", 0);
        const int on = lane->getIntAttribute ("on", -1);
        if (on != 0 && on != 1)
            return std::nullopt;
        s.laneOn[(size_t) id] = on == 1;
        const auto locks = lane->getStringAttribute ("locks");
        if (! locks.containsOnly ("0123456789") || locks.isEmpty() || locks.length() > 10 || locks.getLargeIntValue() > 0xFFFFFFFFll)
            return std::nullopt;
        s.locks[(size_t) id] = (uint32_t) locks.getLargeIntValue();
        s.direction[(size_t) id] = lane->getIntAttribute ("direction", -1);  // out of range when missing: valid() rejects it
        s.rotation[(size_t) id] = lane->getIntAttribute ("rotation", 1000);
        s.rateShift[(size_t) id] = lane->getIntAttribute ("rateShift", 1000);
        const auto values = juce::StringArray::fromTokens (lane->getStringAttribute ("steps"), ",", "");
        if (values.size() != kMaxSteps)
            return std::nullopt;
        for (int i = 0; i < kMaxSteps; ++i)
        {
            const int v = values[i].getIntValue();
            if (v < 0 || v > 255)
                return std::nullopt;
            s.steps[(size_t) id][(size_t) i] = (uint8_t) v;
        }
    }
    if (seen != (1 << kLanes) - 1 || ! s.valid())
        return std::nullopt;
    return s;
}

// The key of a table entry as the state writes it: its id, or "none" for no strum or passing chord (0).
inline juce::String stateKey (const DataNames& names, int index, bool optional)
{
    if (optional)
        return index <= 0 || index > names.size ? juce::String ("none") : juce::String (names.id[(size_t) (index - 1)]);
    return index >= 0 && index < names.size ? juce::String (names.id[(size_t) index]) : juce::String();
}

// The other way round: -1 for a key the table does not have.
inline int stateIndex (const DataNames& names, const juce::String& key, bool optional)
{
    if (optional && key == "none")
        return 0;
    const int at = names.indexOf (key.toStdString());
    return at < 0 ? -1 : (optional ? at + 1 : at);
}

// The text of the LIBRARY element (the custom data of the library, as JSON), "" if the state has none. The library is built from it before the patterns are read: their keys
// are looked up in it.
inline juce::String stateLibraryText (const juce::XmlElement* xml)
{
    if (xml != nullptr)
        if (const auto* child = xml->getChildByName (kLibraryTag))
            return child->getAllSubText();
    return {};
}

// `music` names the tables the patterns' keys refer to (the factory ones by default).
inline std::unique_ptr<juce::XmlElement> writeState (const BankSnapshot& b, const juce::String& library = {}, const MusicData* music = nullptr)
{
    const auto& tables = music != nullptr ? *music : factoryMusic();
    auto xml = std::make_unique<juce::XmlElement> (kStateTag);
    xml->setAttribute ("version", kStateVersion);
    xml->setAttribute ("active", b.active);
    xml->setAttribute ("sync", b.sync ? 1 : 0);
    xml->setAttribute ("muted", b.muted ? 1 : 0);
    xml->setAttribute ("hostTranspose", b.hostTranspose);
    xml->setAttribute ("recallMode", b.recallMode);
    xml->setAttribute ("recallNote", b.recallNote);
    xml->setAttribute ("transposeOn", b.transposeOn ? 1 : 0);
    xml->setAttribute ("followOn", b.followOn ? 1 : 0);
    xml->setAttribute ("bindOn", b.bindOn ? 1 : 0);
    xml->setAttribute ("transposeLow", b.transposeLow);
    xml->setAttribute ("transposeHigh", b.transposeHigh);
    xml->setAttribute ("advMode", b.advMode);
    xml->setAttribute ("clockMode", b.clockMode);
    xml->setAttribute ("trackOffset", b.trackOffset);
    xml->setAttribute ("bendRange", b.bendRange);
    xml->setAttribute ("slideMode", b.slideMode);
    xml->setAttribute ("portaTime", b.portaTime);
    xml->setAttribute ("link", b.linkOn ? 1 : 0);
    xml->setAttribute ("songMode", b.songMode ? 1 : 0);
    xml->setAttribute ("followTrado", b.followTrado ? 1 : 0);
    xml->setAttribute ("synthProfile", juce::String::fromUTF8 (b.synthProfile.c_str())); // "" = Generic
    xml->setAttribute ("songPath", juce::String::fromUTF8 (b.link.path.c_str()));   // the song file and track of this instance
    xml->setAttribute ("songTrack", juce::String::fromUTF8 (b.link.track.c_str()));
    xml->setAttribute ("ownHarmony", b.link.ownHarmony ? 1 : 0);
    xml->setAttribute ("wantedTrack", juce::String::fromUTF8 (b.wantedTrack.c_str()));
    xml->setAttribute ("songName", juce::String::fromUTF8 (b.link.name.c_str()));
    xml->setAttribute ("songFactory", juce::String::fromUTF8 (b.link.factory.c_str()));
    for (int i = 0; i < kPatterns; ++i)
    {
        auto child = writePattern (b.patterns[(size_t) i]);
        child->setAttribute ("voicing", stateKey (tables.voicings, b.patterns[(size_t) i].voicing, false)); // by key, not by position
        child->setAttribute ("strum", stateKey (tables.strums, b.patterns[(size_t) i].strum, true));
        child->setAttribute ("passing", stateKey (tables.passing, b.patterns[(size_t) i].passing, true));
        child->setAttribute ("index", i);
        child->setAttribute ("name", juce::String::fromUTF8 (b.names[(size_t) i].c_str())); // the name of the part
        child->setAttribute ("recipeStyle", juce::String::fromUTF8 (b.recipes[(size_t) i].style.c_str())); // the recipe of the part
        child->setAttribute ("recipeSeed", juce::String ((juce::int64) b.recipes[(size_t) i].seed));
        child->setAttribute ("recipeX", b.recipes[(size_t) i].x);
        child->setAttribute ("recipeY", b.recipes[(size_t) i].y);
        child->setAttribute ("bars", b.bars[(size_t) i]); // the part's bars in the song, 0 = natural
        xml->addChildElement (child.release());
    }
    const auto writeLock = [&] (const char* tag, const VoiceLock& v)
    {
        if (! v.on)
            return;
        auto* lock = xml->createNewChildElement (tag);
        lock->setAttribute ("voice", v.voiceMode);
        lock->setAttribute ("voicing", stateKey (tables.voicings, v.voicing, false));
        lock->setAttribute ("registerLow", v.registerLow);
        lock->setAttribute ("registerHigh", v.registerHigh);
        lock->setAttribute ("voiceLeading", v.voiceLeading ? 1 : 0);
        lock->setAttribute ("strum", stateKey (tables.strums, v.strum, true));
        lock->setAttribute ("passing", stateKey (tables.passing, v.passing, true));
        lock->setAttribute ("pitchModeA", v.pitchA);
    };
    writeLock (kVoiceLockTag, b.voiceLock);
    writeLock (kVoicePinTag, b.pinnedVoice);
    if (library.isNotEmpty())
        xml->createNewChildElement (kLibraryTag)->addTextElement (library);
    return xml;
}

// Parses and validates the whole bank without applying anything. nullopt = reject.
// `library`, when given, receives the custom data text ("" if the state has none); the caller builds and validates the library.
inline std::optional<BankSnapshot> readState (const juce::XmlElement* xml, juce::String* library = nullptr, const MusicData* music = nullptr)
{
    const auto& tables = music != nullptr ? *music : factoryMusic();
    if (xml == nullptr || ! xml->hasTagName (kStateTag))
        return std::nullopt;
    std::unique_ptr<juce::XmlElement> migrated;
    const juce::XmlElement* src = xml;
    if (xml->getIntAttribute ("version", -1) != kStateVersion)
    {
        migrated = std::make_unique<juce::XmlElement> (*xml);
        if (! migrateStateXml (*migrated))
            return std::nullopt;
        src = migrated.get();
    }
    else
    {
        const auto verText = xml->getStringAttribute ("version");
        if (verText.isEmpty() || verText.length() > 4 || ! verText.containsOnly ("0123456789"))
            return std::nullopt;
    }
    xml = src;
    int libraries = 0;
    for (auto* child : xml->getChildWithTagNameIterator (kLibraryTag))
    {
        ++libraries;
        if (library != nullptr)
            *library = child->getAllSubText();
    }
    const auto countOf = [xml] (const char* tag)
    {
        int n = 0;
        for ([[maybe_unused]] auto* child : xml->getChildWithTagNameIterator (tag))
            ++n;
        return n;
    };
    const int locks = countOf (kVoiceLockTag), pins = countOf (kVoicePinTag);
    if (libraries > 1 || locks > 1 || pins > 1 || xml->getNumChildElements() != kPatterns + libraries + locks + pins)
        return std::nullopt;
    if (libraries == 0 && library != nullptr)
        library->clear();

    BankSnapshot b;
    b.active = xml->getIntAttribute ("active", -1);
    b.sync = xml->getIntAttribute ("sync", 1) != 0;
    if (xml->hasAttribute ("muted"))
    {
        const int mutedInt = xml->getIntAttribute ("muted", -1);
        if (mutedInt != 0 && mutedInt != 1)
            return std::nullopt;
        b.muted = mutedInt == 1;
    }
    b.hostTranspose = xml->hasAttribute ("hostTranspose") ? xml->getIntAttribute ("hostTranspose", 1000) : 0;
    b.recallMode = xml->getIntAttribute ("recallMode", -1);
    b.recallNote = xml->getIntAttribute ("recallNote", -1);
    const int on = xml->getIntAttribute ("transposeOn", -1);
    if (on != 0 && on != 1)
        return std::nullopt;
    b.transposeOn = on == 1;
    const int follow = xml->getIntAttribute ("followOn", -1);
    if (follow != 0 && follow != 1)
        return std::nullopt;
    b.followOn = follow == 1;
    const int bind = xml->getIntAttribute ("bindOn", -1);
    if (bind != 0 && bind != 1)
        return std::nullopt;
    b.bindOn = bind == 1;
    b.transposeLow = xml->getIntAttribute ("transposeLow", -1);
    b.transposeHigh = xml->getIntAttribute ("transposeHigh", -1);
    b.advMode = xml->getIntAttribute ("advMode", -1);
    b.clockMode = xml->getIntAttribute ("clockMode", -1);
    b.trackOffset = xml->getIntAttribute ("trackOffset", 1000); // out of range when missing: valid() rejects it
    b.bendRange = xml->getIntAttribute ("bendRange", 0);
    b.slideMode = xml->getIntAttribute ("slideMode", -1);
    b.portaTime = xml->getIntAttribute ("portaTime", -1);
    const int linkOn = xml->getIntAttribute ("link", -1);
    if (linkOn != 0 && linkOn != 1)
        return std::nullopt;
    b.linkOn = linkOn == 1;
    const int songMode = xml->getIntAttribute ("songMode", -1);
    if (songMode != 0 && songMode != 1)
        return std::nullopt;
    b.songMode = songMode == 1;
    const int followTrado = xml->getIntAttribute ("followTrado", -1);
    if (followTrado != 0 && followTrado != 1)
        return std::nullopt;
    b.followTrado = followTrado == 1;
    if (! xml->hasAttribute ("synthProfile")) // mandatory in v5; a bad value is rejected by b.valid(). A well-formed id that no longer exists is kept (Generic with "(missing)")
        return std::nullopt;
    b.synthProfile = xml->getStringAttribute ("synthProfile").toStdString();
    b.link.path = xml->getStringAttribute ("songPath").toStdString();
    b.link.track = xml->getStringAttribute ("songTrack").toStdString();
    b.link.name = xml->getStringAttribute ("songName").toStdString();
    b.link.factory = xml->getStringAttribute ("songFactory").toStdString();
    b.wantedTrack = xml->getStringAttribute ("wantedTrack").toStdString(); // validated by b.valid()
    const int own = xml->getIntAttribute ("ownHarmony", -1);
    if (own != 0 && own != 1)
        return std::nullopt;
    b.link.ownHarmony = own == 1;

    const auto readLock = [&] (const char* tag, VoiceLock& v) -> bool
    {
        const auto* lock = xml->getChildByName (tag);
        if (lock == nullptr)
            return true;
        v.on = true;
        v.voiceMode = lock->getIntAttribute ("voice", -1);
        v.voicing = stateIndex (tables.voicings, lock->getStringAttribute ("voicing"), false);
        v.registerLow = lock->getIntAttribute ("registerLow", -1);
        v.registerHigh = lock->getIntAttribute ("registerHigh", -1);
        const int leading = lock->getIntAttribute ("voiceLeading", -1);
        v.voiceLeading = leading == 1;
        v.strum = stateIndex (tables.strums, lock->getStringAttribute ("strum"), true);
        v.passing = stateIndex (tables.passing, lock->getStringAttribute ("passing"), true);
        v.pitchA = lock->getIntAttribute ("pitchModeA", -1); // ranges by b.valid()
        return leading == 0 || leading == 1;
    };
    if (! readLock (kVoiceLockTag, b.voiceLock) || ! readLock (kVoicePinTag, b.pinnedVoice))
        return std::nullopt;

    uint64_t seen = 0; // one bit per part (32 parts: 64 bits keep the shifts defined)
    for (auto* child : xml->getChildWithTagNameIterator (kPatternTag))
    {
        const int index = child->getIntAttribute ("index", -1);
        if (index < 0 || index >= kPatterns || (seen & (uint64_t { 1 } << index)))
            return std::nullopt;
        seen |= uint64_t { 1 } << index;
        // The keys become table positions in a copy of the element (the pattern reader works on numbers); a key the tables do not have rejects the state.
        juce::XmlElement numbered (*child);
        const int voicing = stateIndex (tables.voicings, child->getStringAttribute ("voicing"), false);
        const int strum = stateIndex (tables.strums, child->getStringAttribute ("strum"), true);
        const int passing = stateIndex (tables.passing, child->getStringAttribute ("passing"), true);
        if (voicing < 0 || strum < 0 || passing < 0)
            return std::nullopt;
        numbered.setAttribute ("voicing", voicing);
        numbered.setAttribute ("strum", strum);
        numbered.setAttribute ("passing", passing);
        const auto pattern = readPattern (&numbered);
        if (! pattern)
            return std::nullopt;
        b.patterns[(size_t) index] = *pattern;
        b.names[(size_t) index] = child->getStringAttribute ("name").toStdString(); // validated by b.valid()
        const auto seedText = child->getStringAttribute ("recipeSeed");
        if (seedText.isEmpty() || ! seedText.containsOnly ("0123456789") || seedText.length() > 10 || ! child->hasAttribute ("recipeX") || ! child->hasAttribute ("recipeY"))
            return std::nullopt;
        auto& recipe = b.recipes[(size_t) index];
        recipe.style = child->getStringAttribute ("recipeStyle").toStdString();
        recipe.seed = (uint32_t) std::min<juce::int64> (seedText.getLargeIntValue(), 0xFFFFFFFFll);
        recipe.x = child->getIntAttribute ("recipeX", -1);
        recipe.y = child->getIntAttribute ("recipeY", -1); // validated by b.valid()
        const auto barsText = child->getStringAttribute ("bars");
        if (barsText.isEmpty() || barsText.length() > 2 || ! barsText.containsOnly ("0123456789"))
            return std::nullopt;
        b.bars[(size_t) index] = barsText.getIntValue(); // 0 or 1..64, by b.valid()
    }
    if (seen != (uint64_t { 1 } << kPatterns) - 1 || ! b.valid())
        return std::nullopt;
    return b;
}
} // namespace casal
