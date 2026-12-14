#include "check.h"

#include "CasalExport.h"
#include "CasalPinnedVoice.h"
#include "CasalSong.h"
#include "CasalState.h"

// The Voice lock: one voice for the 32 parts of a track, over each part's own.

namespace
{
const casal::Library& lib() { return *casal::factoryLibrary(); }
std::array<std::string, casal::kPatterns> noSync() { return {}; }

// Two parts with different voices, each with a few notes. Part 1 is shown.
void fill (casal::PatternBank& b)
{
    for (int i = 0; i < 2; ++i)
    {
        auto& p = b.slot (i);
        p.load (casal::Pattern::emptySnapshot());
        for (int k = 0; k < 8; ++k)
        {
            p.setStep (casal::Gate, k, 1);
            p.setStep (casal::PitchA, k, k);
        }
    }
    b.slot (0).setRegister (72, 84);
    b.slot (1).setRegister (36, 48);
    b.slot (1).setPitchMode (casal::PitchA, casal::PitchChord);
}

bool notesInside (const casal::Pattern& p, int low, int high)
{
    const auto file = casal::exportMidi (p, lib().shapes, 1);
    int notes = 0;
    for (int t = 0; t < file.getNumTracks(); ++t)
        for (const auto* e : *file.getTrack (t))
            if (e->message.isNoteOn())
            {
                ++notes;
                if (e->message.getNoteNumber() < low || e->message.getNoteNumber() > high)
                    return false;
            }
    return notes > 0;
}
} // namespace

TEST (casal_voice_lock_is_heard_in_every_part_and_opening_it_gives_each_its_own_back)
{
    casal::PatternBank b;
    fill (b);
    const auto own = b.slot (1).snapshot();
    CHECK (notesInside (b.slot (1), 36, 48));

    b.toggleVoiceLock(); // takes the voice of the shown part
    CHECK (b.voiceLock().on && b.voiceLock().registerLow == 72 && b.voiceLock().registerHigh == 84);
    CHECK (b.slot (1).getRegisterLow() == 72 && b.slot (1).getRegisterHigh() == 84 && b.slot (31).getRegisterLow() == 72);
    CHECK (b.slot (1).getPitchMode (casal::PitchA) == casal::PitchScale);
    CHECK (notesInside (b.slot (1), 72, 84)); // what plays and exports
    CHECK (b.slot (1).snapshot() == own);     // what the part keeps
    CHECK (b.slot (1).playedSnapshot().registerLow == 72);

    b.toggleVoiceLock();
    CHECK (! b.voiceLock().on && b.slot (1).getRegisterLow() == 36 && b.slot (1).getPitchMode (casal::PitchA) == casal::PitchChord);
    CHECK (b.slot (1).snapshot() == own);
}

TEST (casal_voice_lock_takes_the_edits_by_hand_and_leaves_loads_to_the_part)
{
    casal::PatternBank b;
    fill (b);
    b.toggleVoiceLock();

    b.slot (1).editVoice ([] (casal::VoiceLock& v) { v.registerLow = 60; v.registerHigh = 96; v.strum = 3; v.voiceLeading = false; });
    CHECK (b.slot (0).getRegisterLow() == 60 && b.slot (0).getRegisterHigh() == 96 && b.slot (0).getStrum() == 3 && ! b.slot (0).getVoiceLeading());
    CHECK (b.slot (1).snapshot().registerLow == 36 && b.slot (1).snapshot().strum == 0);

    casal::setPlayAs (b.slot (1), casal::PlayArpeggio); // Play as is the voice and the mode of Pitch A
    CHECK (b.slot (0).getPitchMode (casal::PitchA) == casal::PitchChord && b.slot (0).snapshot().pitchMode[0] == casal::PitchScale);
    b.slot (0).editPitchMode (casal::PitchA, casal::PitchScale);
    CHECK (b.slot (1).getPitchMode (casal::PitchA) == casal::PitchScale);
    b.slot (0).editPitchMode (casal::PitchB, casal::PitchChord); // Pitch B is the part's
    CHECK (b.slot (0).getPitchMode (casal::PitchB) == casal::PitchChord && b.slot (1).getPitchMode (casal::PitchB) == casal::PitchScale);

    // A load (a style, a paste, a clear) writes the part's own voice, not the lock's.
    auto s = b.slot (1).snapshot();
    s.registerLow = 40;
    s.registerHigh = 52;
    b.slot (1).load (s);
    CHECK (b.slot (1).getRegisterLow() == 60 && b.slot (1).snapshot().registerLow == 40);

    // Open, an edit goes to the part again.
    b.toggleVoiceLock();
    b.slot (1).editVoice ([] (casal::VoiceLock& v) { v.registerLow = 30; });
    CHECK (b.slot (1).snapshot().registerLow == 30 && b.slot (0).getRegisterLow() == 72);
}

TEST (casal_voice_lock_travels_in_one_atomic_and_in_the_saved_state)
{
    const casal::VoiceLock extreme { true, casal::VoiceChord, casal::kMaxVoicings - 1, 126, 127, false, casal::kMaxStrums, casal::kMaxPassing, casal::PitchChord };
    const auto back = casal::VoiceLock::unpack (extreme.pack());
    CHECK (back == extreme && back.registerLow == 126 && back.registerHigh == 127 && back.passing == casal::kMaxPassing && ! back.voiceLeading);
    CHECK (casal::VoiceLock {}.pack() == 0 && ! casal::VoiceLock::unpack (0).on);

    casal::PatternBank b;
    fill (b);
    const auto openXml = casal::writeState (b.snapshot());
    CHECK (openXml->getChildByName (casal::kVoiceLockTag) == nullptr);
    const auto open = casal::readState (openXml.get());
    CHECK (open.has_value() && ! open->voiceLock.on);

    b.toggleVoiceLock();
    b.slot (0).editVoice ([] (casal::VoiceLock& v) { v.strum = 2; v.passing = 1; v.voicing = 2; });
    const auto xml = casal::writeState (b.snapshot());
    const auto closed = casal::readState (xml.get());
    CHECK (closed.has_value() && closed->voiceLock == b.voiceLock() && closed->patterns[1].registerLow == 36);
    if (closed)
    {
        casal::PatternBank other;
        other.load (*closed);
        CHECK (other.slot (1).getRegisterLow() == 72 && other.slot (1).getStrum() == 2);
        other.load (*open); // a state without the lock opens it
        CHECK (! other.voiceLock().on && other.slot (1).getRegisterLow() == 36);
    }

    const auto rejects = [&] (auto&& mutate)
    {
        auto bad = casal::writeState (b.snapshot());
        mutate (*bad->getChildByName (casal::kVoiceLockTag), *bad);
        CHECK (! casal::readState (bad.get()).has_value());
    };
    rejects ([] (juce::XmlElement& l, juce::XmlElement&) { l.setAttribute ("registerLow", 90); }); // above the high end
    rejects ([] (juce::XmlElement& l, juce::XmlElement&) { l.setAttribute ("voice", 2); });
    rejects ([] (juce::XmlElement& l, juce::XmlElement&) { l.setAttribute ("voicing", "no-such"); });
    rejects ([] (juce::XmlElement& l, juce::XmlElement&) { l.removeAttribute ("voiceLeading"); });
    rejects ([] (juce::XmlElement& l, juce::XmlElement&) { l.setAttribute ("pitchModeA", 2); });
    rejects ([] (juce::XmlElement& l, juce::XmlElement& x) { x.addChildElement (new juce::XmlElement (l)); });
}

TEST (casal_voice_lock_is_saved_with_its_track_in_the_song)
{
    casal::PatternBank b;
    fill (b);
    const auto unlocked = b.snapshot();
    const auto plain = casal::writeSongFile ({}, "Lead", false, unlocked, lib(), noSync(), noSync());
    CHECK (! plain.contains ("voiceLock"));

    b.toggleVoiceLock();
    b.slot (0).editVoice ([] (casal::VoiceLock& v) { v.voiceMode = casal::VoiceChord; v.voicing = 2; v.strum = 2; v.passing = 1; });
    CHECK (! casal::sameWork (unlocked, b.snapshot())); // closing it is a change to save

    juce::String error;
    const auto text = casal::writeSongFile (juce::JSON::parse (plain), "Lead", false, b.snapshot(), lib(), noSync(), noSync());
    const auto song = casal::readSongFile (text, &error);
    CHECK (song.has_value());
    if (! song)
        return;
    const auto loaded = casal::instanceBank (*song, 0);
    CHECK (loaded.voiceLock.on && loaded.voiceLock.registerLow == 72 && loaded.voiceLock.voiceMode == casal::VoiceChord && loaded.voiceLock.strum > 0
           && loaded.voiceLock.passing > 0);
    CHECK (loaded.patterns[1].registerLow == 36); // each part keeps its own underneath

    // Another track saved into the same file leaves the lock of the first one alone, and has none.
    const auto two = casal::readSongFile (casal::writeSongFile (juce::JSON::parse (text), "Bass", false, unlocked, lib(), noSync(), noSync()), &error);
    CHECK (two.has_value() && two->tracks[0].bank.voiceLock.on && ! two->tracks[1].bank.voiceLock.on);

    // The blocks are written inside: a voicing the factory tables do not have comes back with the song.
    auto custom = juce::JSON::parse (text);
    auto voicing = custom["tracks"][0]["voiceLock"]["voice"]["voicing"];
    CHECK (voicing.getDynamicObject() != nullptr);
    if (auto* object = voicing.getDynamicObject())
    {
        object->setProperty ("name", "Only in this song");
        object->setProperty ("indices", juce::Array<juce::var> { 0, 2, 4, 6, 7 });
        const auto own = casal::readSongFile (juce::JSON::toString (custom), &error);
        CHECK (own.has_value());
        if (own)
        {
            const int at = own->tracks[0].bank.voiceLock.voicing;
            CHECK (own->library->music.voicings.name[(size_t) at] == "Only in this song");
            CHECK (casal::writeSongFile (own->root, "Lead", false, casal::instanceBank (*own, 0), *own->library, noSync(), noSync()).contains ("Only in this song"));
        }
    }

    const auto rejects = [&] (auto&& mutate)
    {
        auto bad = juce::JSON::parse (text);
        mutate (*bad["tracks"][0]["voiceLock"].getDynamicObject());
        CHECK (! casal::readSongFile (juce::JSON::toString (bad), &error).has_value());
    };
    rejects ([] (juce::DynamicObject& l) { l.removeProperty ("voice"); });
    rejects ([] (juce::DynamicObject& l) { l.removeProperty ("pitchA"); });
    rejects ([] (juce::DynamicObject& l) { l.setProperty ("pitchB", "chord"); });
    rejects ([] (juce::DynamicObject& l) { l.setProperty ("pitchA", "no-such"); });
}

TEST (casal_pinned_voice_goes_over_the_song_lock_and_takes_the_edits)
{
    using State = casal::PatternBank::LockState;
    casal::PatternBank b;
    fill (b);
    CHECK (b.lockState() == State::Open);
    b.cycleVoiceLock();
    CHECK (b.lockState() == State::InSong && b.voiceLock().registerLow == 72);
    b.cycleVoiceLock();
    CHECK (b.lockState() == State::Pinned && b.pinnedVoice() == b.voiceLock());

    b.slot (1).editVoice ([] (casal::VoiceLock& v) { v.registerLow = 60; v.registerHigh = 96; });
    CHECK (b.pinnedVoice().registerLow == 60 && b.voiceLock().registerLow == 72 && b.slot (1).snapshot().registerLow == 36);
    CHECK (b.slot (0).getRegisterLow() == 60 && notesInside (b.slot (1), 60, 96));

    // Another song's bank, with its own lock: the pin is what is heard.
    auto other = b.snapshot();
    other.voiceLock.registerLow = 40;
    other.voiceLock.registerHigh = 52;
    b.load (other);
    CHECK (b.slot (1).getRegisterLow() == 60);

    b.cycleVoiceLock(); // open: every part its own again
    CHECK (b.lockState() == State::Open && b.slot (0).getRegisterLow() == 72 && b.slot (1).getRegisterLow() == 36);
}

TEST (casal_pinned_voice_is_the_instance_s_it_is_in_the_state_and_in_no_song)
{
    casal::PatternBank b;
    fill (b);
    const auto unpinned = b.snapshot();
    auto pinned = unpinned;
    pinned.pinnedVoice = casal::VoiceLock::of (unpinned.patterns[0]);
    pinned.pinnedVoice.on = true;
    CHECK (casal::sameWork (unpinned, pinned)); // nothing to save
    CHECK (casal::writeSongFile ({}, "Lead", false, pinned, lib(), noSync(), noSync()) == casal::writeSongFile ({}, "Lead", false, unpinned, lib(), noSync(), noSync()));

    const auto xml = casal::writeState (pinned);
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value() && back->pinnedVoice == pinned.pinnedVoice && ! back->voiceLock.on);
    xml->getChildByName (casal::kVoicePinTag)->removeAttribute ("voiceLeading");
    CHECK (! casal::readState (xml.get()).has_value());
}

TEST (casal_pinned_voice_takes_its_blocks_to_the_tables_of_another_song)
{
    // A song with a spread of its own, locked.
    casal::PatternBank b;
    fill (b);
    b.toggleVoiceLock();
    b.slot (0).editVoice ([] (casal::VoiceLock& v) { v.voiceMode = casal::VoiceChord; v.voicing = 2; v.strum = 2; });
    auto file = juce::JSON::parse (casal::writeSongFile ({}, "Lead", false, b.snapshot(), lib(), noSync(), noSync()));
    auto voicing = file["tracks"][0]["voiceLock"]["voice"]["voicing"];
    auto* object = voicing.getDynamicObject();
    CHECK (object != nullptr);
    if (object == nullptr)
        return;
    object->setProperty ("name", "Only in this song");
    object->setProperty ("indices", juce::Array<juce::var> { 0, 2, 4, 6, 7 });
    const auto song = casal::readSongFile (juce::JSON::toString (file));
    CHECK (song.has_value());
    if (! song)
        return;
    const auto pin = song->tracks[0].bank.voiceLock;

    // Into the factory tables, which lack it: it is added to them, and a state saved with them reads back.
    const auto carried = casal::carryPinnedVoice (pin, *song->library, casal::factoryLibrary());
    CHECK (carried.library != casal::factoryLibrary() && carried.library->music.voicings.name[(size_t) carried.pin.voicing] == "Only in this song");
    CHECK (carried.pin.strum == pin.strum && carried.pin.registerLow == pin.registerLow);
    casal::BankSnapshot bank = casal::PatternBank().snapshot();
    bank.pinnedVoice = carried.pin;
    const auto xml = casal::writeState (bank, carried.library->custom, &carried.library->music);
    const auto back = casal::readState (xml.get(), nullptr, &carried.library->music);
    CHECK (back.has_value() && back->pinnedVoice == carried.pin);

    // Into tables that have it, nothing is added; a pin of factory blocks leaves the factory tables as they are.
    const auto again = casal::carryPinnedVoice (carried.pin, *carried.library, song->library);
    CHECK (again.library == song->library && again.pin == pin);
    const auto plain = casal::carryPinnedVoice (b.voiceLock(), lib(), song->library);
    CHECK (plain.library == song->library);
    CHECK (casal::carryPinnedVoice (casal::VoiceLock {}, *song->library, casal::factoryLibrary()).library == casal::factoryLibrary());
}
