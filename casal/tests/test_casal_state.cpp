#include "CasalBrowserViews.h"
#include "check.h"

#include "CasalState.h"

TEST (casal_state_round_trips_and_rejects_bad_documents)
{
    casal::Pattern p;
    p.setStep (casal::PitchA, 5, 9);
    p.setLength (casal::PitchB, 7);
    p.setSeed (4000000000u);

    const auto xml = casal::writePattern (p.snapshot());
    const auto back = casal::readPattern (xml.get());
    CHECK (back.has_value());
    CHECK (back->steps[casal::PitchA][5] == 9 && back->length[casal::PitchB] == 7 && back->seed == 4000000000u);

    CHECK (! casal::readPattern (nullptr).has_value());

    auto bad = casal::writePattern (p.snapshot());
    bad->setAttribute ("swing", 99); // an invalid value rejects everything
    CHECK (! casal::readPattern (bad.get()).has_value());

    // Humanize  round-trips, and a value outside its range rejects the pattern.
    p.setHumanizeTime (13);
    p.setHumanizeVelocity (7);
    const auto human = casal::readPattern (casal::writePattern (p.snapshot()).get());
    CHECK (human.has_value() && human->humanizeTime == 13 && human->humanizeVelocity == 7);
    auto tooLate = casal::writePattern (p.snapshot());
    tooLate->setAttribute ("humanizeTime", casal::kMaxHumanizeTime + 1);
    CHECK (! casal::readPattern (tooLate.get()).has_value());
    auto tooLoud = casal::writePattern (p.snapshot());
    tooLoud->setAttribute ("humanizeVelocity", casal::kMaxHumanizeVelocity + 1);
    CHECK (! casal::readPattern (tooLoud.get()).has_value());
}

TEST (casal_state_round_trips_the_harmony)
{
    casal::Pattern p;
    p.setChordLength (3);
    p.setStepsPerChord (64);
    p.setChord (0, 5, 0);
    p.setChord (2, 11, casal::kMaxQualities);
    p.setChordSteps (1, 12);
    p.setChordSteps (2, 64);
    p.setHarmonize (casal::FixedShape);
    p.setShape (7);
    p.setPitchMode (casal::PitchA, casal::PitchChord);

    const auto xml = casal::writePattern (p.snapshot());
    const auto back = casal::readPattern (xml.get());
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->chordLength == 3 && back->stepsPerChord == 64);
    CHECK (back->chordDegree[0] == 5 && back->chordQuality[0] == 0);
    CHECK (back->chordDegree[2] == 11 && back->chordQuality[2] == casal::kMaxQualities);
    CHECK (back->harmonize == casal::FixedShape && back->shape == 7);
    CHECK (back->pitchMode[0] == casal::PitchChord && back->pitchMode[1] == casal::PitchScale);

    casal::Pattern q;
    q.load (*back);
    CHECK (q.chordLength() == 3 && q.stepsPerChord() == 64 && q.chordDegree (2) == 11 && q.getShape() == 7);
    CHECK (q.chordSteps (0) == 0 && q.chordSteps (1) == 12 && q.chordSteps (2) == 64 && q.snapshot().chordSteps == back->chordSteps);
    CHECK (q.getPitchMode (casal::PitchA) == casal::PitchChord && q.getHarmonize() == casal::FixedShape);
}

TEST (casal_state_rejects_invalid_harmony_values)
{
    const casal::Pattern p;
    const auto reject = [&] (const char* what, auto&& mutate)
    {
        auto xml = casal::writePattern (p.snapshot());
        mutate (*xml);
        (void) what;
        CHECK (! casal::readPattern (xml.get()).has_value());
    };
    reject ("chord length 0",       [] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("length", 0); });
    reject ("chord length 65",      [] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("length", 65); });
    const auto list64 = [] (const char* first) { juce::StringArray a; a.add (first); for (int i = 1; i < casal::kMaxChords; ++i) a.add ("0"); return a.joinIntoString (","); };
    reject ("chord steps 65",       [list64] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("steps", list64 ("65")); });
    reject ("chord steps missing",  [] (juce::XmlElement& x) { x.getChildByName ("CHORD")->removeAttribute ("steps"); });
    reject ("steps per chord 0",    [] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("stepsPerChord", 0); });
    reject ("steps per chord 65",   [] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("stepsPerChord", 65); });
    reject ("degree 24",            [list64] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("degrees", list64 ("24")); });
    reject ("quality 65",           [list64] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("qualities", list64 ("65")); });
    reject ("short chord list",     [] (juce::XmlElement& x) { x.getChildByName ("CHORD")->setAttribute ("degrees", "0,4,5,3"); });
    reject ("no CHORD element",     [] (juce::XmlElement& x) { x.removeChildElement (x.getChildByName ("CHORD"), true); });
    reject ("harmonize 2",          [] (juce::XmlElement& x) { x.setAttribute ("harmonize", 2); });
    reject ("shape 64",             [] (juce::XmlElement& x) { x.setAttribute ("shape", 64); });
    reject ("pitch mode A 2",       [] (juce::XmlElement& x) { x.setAttribute ("pitchModeA", 2); });
    reject ("pitch mode B missing", [] (juce::XmlElement& x) { x.removeAttribute ("pitchModeB"); });

    // A rejected document leaves the live pattern untouched: readState never writes it.
    casal::Pattern live;
    live.setChordLength (5);
    auto bad = casal::writePattern (live.snapshot());
    bad->setAttribute ("harmonize", 9);
    CHECK (! casal::readPattern (bad.get()).has_value() && live.chordLength() == 5);
}

TEST (casal_state_v4_round_trips_the_phase5_lanes_and_rejects_bad_ones)
{
    casal::Pattern p;
    CHECK (casal::kStateVersion == 5);
    for (int l = casal::Hold; l < casal::kLanes; ++l)
        CHECK (! p.laneOn (l) && p.step (l, 3) == casal::laneNeutral (l)); // new lanes start hidden and neutral
    CHECK (p.laneOn (casal::Gate) && p.laneOn (casal::PitchB));

    p.setLaneOn (casal::Ratchet, true);
    p.setLaneOn (casal::Gate, false); // fixed lanes ignore this
    p.setStep (casal::Ratchet, 6, 8);
    p.setStep (casal::Length, 2, 1); // clamped to the lane minimum, 5 %
    p.setStep (casal::Octave, 0, 99); // clamped to 4 (+2 octaves)
    p.setLength (casal::Velocity, 9);
    CHECK (p.laneOn (casal::Gate) && p.step (casal::Length, 2) == 5 && p.step (casal::Octave, 0) == 4);

    const auto back = casal::readPattern (casal::writePattern (p.snapshot()).get());
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->laneOn[casal::Ratchet] && ! back->laneOn[casal::Hold] && back->steps[casal::Ratchet][6] == 8);
    CHECK (back->length[casal::Velocity] == 9);

    const casal::Pattern fresh;
    const auto reject = [&] (auto&& mutate)
    {
        auto xml = casal::writePattern (fresh.snapshot());
        mutate (*xml);
        CHECK (! casal::readPattern (xml.get()).has_value());
    };
    const auto lane = [] (juce::XmlElement& x, int id) { for (auto* l : x.getChildWithTagNameIterator ("LANE")) if (l->getIntAttribute ("id") == id) return l; return (juce::XmlElement*) nullptr; };
    const auto zeros = [] { juce::StringArray a; for (int i = 0; i < casal::kMaxSteps; ++i) a.add ("0"); return a.joinIntoString (","); };
    reject ([&] (juce::XmlElement& x) { lane (x, casal::Length)->setAttribute ("steps", zeros()); });   // below the 5 % minimum
    reject ([&] (juce::XmlElement& x) { lane (x, casal::Ratchet)->setAttribute ("steps", zeros()); });  // below the 1 minimum
    reject ([&] (juce::XmlElement& x) { lane (x, casal::Octave)->setAttribute ("steps", juce::StringArray::fromTokens ("5 " + zeros().substring (2).replaceCharacters (",", " "), " ", "").joinIntoString (",")); });
    reject ([&] (juce::XmlElement& x) { lane (x, casal::Gate)->setAttribute ("on", 0); });              // a fixed lane cannot be off
    reject ([&] (juce::XmlElement& x) { lane (x, casal::Hold)->setAttribute ("on", 2); });
    reject ([&] (juce::XmlElement& x) { lane (x, casal::Hold)->removeAttribute ("on"); });
    reject ([&] (juce::XmlElement& x) { x.removeChildElement (lane (x, casal::Velocity), true); });
}

TEST (casal_state_v5_round_trips_cell_locks_and_rejects_bad_ones)
{
    casal::Pattern p;
    p.setLocked (casal::PitchA, 0, true);
    p.setLocked (casal::PitchA, 31, true);
    p.setLocked (casal::Velocity, 7, true);
    p.setLocked (casal::PitchA, 0, true); // setting twice changes nothing
    p.setLocked (casal::Velocity, 7, false);
    CHECK (p.locked (casal::PitchA, 0) && p.locked (casal::PitchA, 31) && ! p.locked (casal::PitchA, 1));
    CHECK (p.lockedCount (casal::PitchA) == 2 && p.lockedCount (casal::Velocity) == 0);

    const auto back = casal::readPattern (casal::writePattern (p.snapshot()).get());
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->locks[casal::PitchA] == (1u | (1u << 31)) && back->locks[casal::Gate] == 0);
    casal::Pattern q;
    q.load (*back);
    CHECK (q.locked (casal::PitchA, 31) && ! q.locked (casal::PitchA, 30));

    const auto reject = [&] (const char* value)
    {
        auto xml = casal::writePattern (p.snapshot());
        xml->getChildWithTagNameIterator ("LANE").begin().operator* ()->setAttribute ("locks", value);
        CHECK (! casal::readPattern (xml.get()).has_value());
    };
    reject ("4294967296"); reject ("-1"); reject ("abc"); reject ("");
}

TEST (casal_state_v6_round_trips_the_twelve_patterns_active_slot_and_sync)
{
    casal::PatternBank bank;
    bank.slot (0).setStep (casal::PitchA, 2, 11);
    bank.slot (7).setStep (casal::PitchA, 2, 5);
    bank.slot (7).setLaneOn (casal::Chance, true);
    bank.slot (11).setLocked (casal::Gate, 3, true);
    bank.setActive (7);
    bank.setSync (false);
    bank.setRecallMode (casal::RecallImmediate);
    bank.setRecallNote (36);
    bank.setTransposeOn (false);
    bank.setFollowOn (true);
    bank.setTransposeRange (24, 72);

    const auto xml = casal::writeState (bank.snapshot());
    CHECK (xml->getNumChildElements() == casal::kPatterns);
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->active == 7 && ! back->sync && back->recallMode == casal::RecallImmediate && back->recallNote == 36
          && ! back->transposeOn && back->followOn && back->transposeLow == 24 && back->transposeHigh == 72);
    CHECK (back->patterns[0].steps[casal::PitchA][2] == 11 && back->patterns[7].steps[casal::PitchA][2] == 5);
    CHECK (back->patterns[7].laneOn[casal::Chance] && ! back->patterns[0].laneOn[casal::Chance]);
    CHECK (back->patterns[11].locks[casal::Gate] == 8u);

    casal::PatternBank other;
    other.load (*back);
    CHECK (other.getActive() == 7 && ! other.getSync() && other.current().step (casal::PitchA, 2) == 5);
    CHECK (other.slot (0).step (casal::PitchA, 2) == 11);
}

TEST (casal_state_v6_rejects_a_bad_bank_whole)
{
    const casal::PatternBank fresh;
    const auto reject = [&] (auto&& mutate)
    {
        auto xml = casal::writeState (fresh.snapshot());
        mutate (*xml);
        CHECK (! casal::readState (xml.get()).has_value());
    };
    const auto pattern = [] (juce::XmlElement& x, int i) { for (auto* c : x.getChildWithTagNameIterator ("PATTERN")) if (c->getIntAttribute ("index") == i) return c; return (juce::XmlElement*) nullptr; };

    reject ([] (juce::XmlElement& x) { x.setAttribute ("version", casal::kStateVersion + 1); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("version", 9); });                // the old format: no migration
    reject ([] (juce::XmlElement& x) { x.setAttribute ("followOn", 2); });
    reject ([] (juce::XmlElement& x) { x.removeAttribute ("followOn"); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("transposeOn", 2); });
    reject ([] (juce::XmlElement& x) { x.removeAttribute ("transposeOn"); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("transposeLow", 70); });          // low above high
    reject ([] (juce::XmlElement& x) { x.setAttribute ("transposeHigh", 128); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("recallMode", 4); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("recallNote", 97);  });
    reject ([] (juce::XmlElement& x) { x.removeAttribute ("recallNote"); });
    reject ([] (juce::XmlElement& x) { x.setAttribute ("active", 32); });
    reject ([] (juce::XmlElement& x) { x.removeAttribute ("active"); });
    reject ([&] (juce::XmlElement& x) { x.removeChildElement (pattern (x, 4), true); });  // a missing pattern
    reject ([&] (juce::XmlElement& x) { pattern (x, 4)->setAttribute ("index", 3); });    // a repeated index
    reject ([&] (juce::XmlElement& x) { pattern (x, 9)->setAttribute ("index", 32); });
    reject ([&] (juce::XmlElement& x) { pattern (x, 31)->setAttribute ("swing", 99); });  // one bad value in the last pattern
    reject ([&] (juce::XmlElement& x) { x.addChildElement (new juce::XmlElement ("PATTERN")); });

    // Direction and rotation of a lane  round-trip, and a value out of range rejects the document.
    {
        casal::Pattern walk;
        walk.setDirection (casal::PitchA, casal::DirPingPong);
        walk.setRotation (casal::PitchA, -3);
        walk.setDirection (casal::Gate, casal::DirRandom);
        walk.setRateShift (casal::Velocity, -2);
        const auto back = casal::readPattern (casal::writePattern (walk.snapshot()).get());
        CHECK (back.has_value() && back->direction[casal::PitchA] == casal::DirPingPong && back->rotation[casal::PitchA] == -3 && back->direction[casal::Gate] == casal::DirRandom && back->rateShift[casal::Velocity] == -2);
        auto bad1 = casal::writePattern (walk.snapshot());
        bad1->getChildByName ("LANE")->setAttribute ("direction", 9);
        CHECK (! casal::readPattern (bad1.get()).has_value());
        auto bad2 = casal::writePattern (walk.snapshot());
        bad2->getChildByName ("LANE")->setAttribute ("rotation", 32);
        CHECK (! casal::readPattern (bad2.get()).has_value());
    }

    // The track offset  round-trips and a value outside -63..+63 rejects the document.
    {
        casal::PatternBank offsetBank;
        offsetBank.setTrackOffset (-40);
        const auto back = casal::readState (casal::writeState (offsetBank.snapshot()).get());
        CHECK (back.has_value() && back->trackOffset == -40);
        reject ([] (juce::XmlElement& x) { x.setAttribute ("trackOffset", 64); });
        reject ([] (juce::XmlElement& x) { x.removeAttribute ("trackOffset"); });
    }

    // Clock mode (C106, state v32) round-trips, defaults to Host, and rejects missing/invalid values or v31.
    {
        casal::PatternBank clockBank;
        CHECK (clockBank.getClockMode() == casal::ClockHost);
        clockBank.setClockMode (casal::ClockFree);
        const auto back = casal::readState (casal::writeState (clockBank.snapshot()).get());
        CHECK (back.has_value() && back->clockMode == casal::ClockFree);
        casal::PatternBank loaded;
        loaded.load (*back);
        CHECK (loaded.getClockMode() == casal::ClockFree);
        reject ([] (juce::XmlElement& x) { x.setAttribute ("version", 31); });
        reject ([] (juce::XmlElement& x) { x.setAttribute ("clockMode", -1); });
        reject ([] (juce::XmlElement& x) { x.setAttribute ("clockMode", casal::kNumClockModes); });
        reject ([] (juce::XmlElement& x) { x.removeAttribute ("clockMode"); });
    }

    // A rejected document leaves the live bank untouched: readState never writes it.
    casal::PatternBank live;
    live.setActive (3);
    auto bad = casal::writeState (live.snapshot());
    bad->setAttribute ("active", 99);
    CHECK (! casal::readState (bad.get()).has_value() && live.getActive() == 3);
}

TEST (casal_state_v9_round_trips_the_cc_lanes_and_their_controller_numbers)
{
    casal::Pattern p;
    for (int c = 0; c < casal::kCcLanes; ++c)
        CHECK (! p.laneOn (casal::Cc1 + c) && p.ccNumber (casal::Cc1 + c) == casal::kDefaultCc[c]);
    p.setLaneOn (casal::Cc2, true);
    p.setCcNumber (casal::Cc2, 74);
    p.setCcNumber (casal::Cc3, 999); // clamped to 128: Off
    p.setStep (casal::Cc2, 5, 127);
    p.setLength (casal::Cc2, 3);
    CHECK (p.ccNumber (casal::Cc3) == casal::kCcOff);

    const auto back = casal::readPattern (casal::writePattern (p.snapshot()).get());
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->ccNumber[1] == 74 && back->ccNumber[2] == casal::kCcOff && back->ccNumber[0] == casal::kCcOff); // a new lane sends nothing until a number is chosen
    CHECK (back->laneOn[casal::Cc2] && back->steps[casal::Cc2][5] == 127 && back->length[casal::Cc2] == 3);

    const auto reject = [&] (const char* value)
    {
        auto xml = casal::writePattern (p.snapshot());
        if (value == nullptr) xml->removeAttribute ("ccNumbers"); else xml->setAttribute ("ccNumbers", value);
        CHECK (! casal::readPattern (xml.get()).has_value());
    };
    reject (nullptr); reject ("1,2"); reject ("1,2,3,4"); reject ("1,2,129"); reject ("1,-2,3"); reject ("1,,3"); reject ("a,b,c");
}

TEST (casal_state_v10_round_trips_the_chord_voice_and_rejects_bad_values)
{
    casal::Pattern p;
    CHECK (p.getVoiceMode() == casal::VoiceMono && p.getVoiceLeading() && p.getStrum() == 0 && p.getPassing() == 0);
    CHECK (p.getRegisterLow() == 48 && p.getRegisterHigh() == 72 && p.getVoicing() == 0);
    p.setVoiceMode (casal::VoiceChord);
    p.setVoicing (3);
    p.setRegister (40, 80);
    p.setVoiceLeading (false);
    p.setStrum (4);
    p.setPassing (2);

    const auto back = casal::readPattern (casal::writePattern (p.snapshot()).get());
    CHECK (back.has_value());
    if (! back)
        return;
    CHECK (back->voiceMode == casal::VoiceChord && back->voicing == 3 && back->registerLow == 40 && back->registerHigh == 80);
    CHECK (! back->voiceLeading && back->strum == 4 && back->passing == 2);
    casal::Pattern q;
    q.load (*back);
    CHECK (q.getVoiceMode() == casal::VoiceChord && q.getRegisterHigh() == 80 && ! q.getVoiceLeading() && q.getStrum() == 4);

    // The register always spans at least a note: low is clamped, high follows.
    q.setRegister (100, 50);
    CHECK (q.getRegisterLow() == 100 && q.getRegisterHigh() == 101);
    q.setRegister (500, 600);
    CHECK (q.getRegisterLow() == 126 && q.getRegisterHigh() == 127);

    const auto reject = [&] (const char* key, int value)
    {
        auto xml = casal::writePattern (p.snapshot());
        xml->setAttribute (key, value);
        CHECK (! casal::readPattern (xml.get()).has_value());
    };
    reject ("voice", 2); reject ("voice", -1); reject ("voicing", 64); reject ("strum", 65); reject ("passing", 65);
    reject ("registerLow", 90);  // low above high (80)
    reject ("registerHigh", 128); reject ("voiceLeading", 2); reject ("voiceLeading", -1);
    auto missing = casal::writePattern (p.snapshot());
    missing->removeAttribute ("registerLow");
    CHECK (! casal::readPattern (missing.get()).has_value());
}

TEST (casal_state_carries_the_custom_library_text)
{
    casal::PatternBank bank;
    const juce::String custom = R"({"voicings":[{"id":"wide","name":"Wide \"one\"","indices":[-2,1,3]}]})"; // quotes and all
    const auto xml = casal::writeState (bank.snapshot(), custom);
    CHECK (xml->getNumChildElements() == casal::kPatterns + 1);

    juce::String back;
    CHECK (casal::readState (xml.get(), &back).has_value() && back == custom);

    // No library element = no custom data; the old call still works.
    const auto plain = casal::writeState (bank.snapshot());
    back = "stale";
    CHECK (plain->getNumChildElements() == casal::kPatterns && casal::readState (plain.get(), &back).has_value() && back.isEmpty());
    CHECK (casal::readState (plain.get()).has_value());

    // Two library elements, or one that is not alone in extra children, reject the whole state.
    auto twice = casal::writeState (bank.snapshot(), custom);
    twice->createNewChildElement (casal::kLibraryTag)->addTextElement (custom);
    CHECK (! casal::readState (twice.get()).has_value());
    auto extra = casal::writeState (bank.snapshot(), custom);
    extra->createNewChildElement ("JUNK");
    CHECK (! casal::readState (extra.get()).has_value());

    // The text survives the XML a host stores.
    const auto text = xml->toString();
    const auto parsed = juce::parseXML (text);
    CHECK (parsed != nullptr && casal::readState (parsed.get(), &back).has_value() && back == custom);
}

TEST (casal_state_v15_keeps_the_part_names_and_the_song_link)
{
    casal::PatternBank bank;
    bank.setPartName (0, "Intro");
    bank.setPartName (7, "Solo \xc3\xa9");
    bank.setSongLink ({ "/Users/x/Songs/a.casalsong", "Bass", true });
    const auto xml = casal::writeState (bank.snapshot());
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value() && back->names[0] == "Intro" && back->names[7] == "Solo \xc3\xa9" && back->names[1].empty());
    CHECK (back && back->link.path == "/Users/x/Songs/a.casalsong" && back->link.track == "Bass" && back->link.ownHarmony);

    // A link with a path needs a track name; a long name or a control character rejects the whole state.
    const auto reject = [&] (const std::function<void (juce::XmlElement&)>& f)
    {
        auto x = casal::writeState (bank.snapshot());
        f (*x);
        return ! casal::readState (x.get()).has_value();
    };
    CHECK (reject ([] (juce::XmlElement& x) { x.setAttribute ("songTrack", ""); }));
    CHECK (reject ([] (juce::XmlElement& x) { x.setAttribute ("ownHarmony", 2); }));
    CHECK (reject ([] (juce::XmlElement& x) { x.getChildByName ("PATTERN")->setAttribute ("name", juce::String::repeatedString ("x", 33)); }));
    CHECK (reject ([] (juce::XmlElement& x) { x.getChildByName ("PATTERN")->setAttribute ("name", "a\nb"); }));
    CHECK (casal::readState (casal::writeState (casal::PatternBank().snapshot()).get()).has_value()); // no song, no names: valid
}

TEST (casal_state_v31_keeps_the_chosen_track)
{
    casal::PatternBank bank;
    CHECK (bank.preferredTrack().empty());
    bank.setSongLink ({ "", "Chords", false, "Slow light", "slow-light" });
    CHECK (bank.preferredTrack() == "Chords"); // nothing chosen yet: the one that plays
    bank.setWantedTrack ("Bass");
    CHECK (bank.preferredTrack() == "Bass");
    CHECK (casal::sameWork (bank.snapshot(), casal::PatternBank().snapshot())); // not part of the song's work
    const auto xml = casal::writeState (bank.snapshot());
    const auto back = casal::readState (xml.get());
    CHECK (back && back->wantedTrack == "Bass" && back->link.track == "Chords");
    casal::PatternBank reopened;
    reopened.load (*back);
    CHECK (reopened.getWantedTrack() == "Bass");

    xml->setAttribute ("wantedTrack", juce::String::repeatedString ("x", 33));
    CHECK (! casal::readState (xml.get()).has_value());
}

TEST (casal_state_v27_keeps_the_name_of_the_song_and_its_factory_id)
{
    casal::PatternBank bank;
    bank.setSongLink ({ "", "Bass", false, "Slow light", "slow-light" });
    const auto xml = casal::writeState (bank.snapshot());
    const auto back = casal::readState (xml.get());
    CHECK (back && back->link.name == "Slow light" && back->link.factory == "slow-light");

    auto both = casal::writeState (bank.snapshot()); // a song with a file is not a factory one
    both->setAttribute ("songPath", "/Users/x/a.casalsong");
    CHECK (! casal::readState (both.get()).has_value());
    auto noTrack = casal::writeState (bank.snapshot()); // no song, no name
    noTrack->setAttribute ("songTrack", "");
    CHECK (! casal::readState (noTrack.get()).has_value());
}

TEST (casal_browser_views_survive_a_new_instance)
{
    const auto file = juce::File::createTempFile (".json");
    casal::browserviews::Views views;
    views[casal::browserviews::songs].search = "calle";
    views[casal::browserviews::songs].groups = { "latin" };
    views[casal::browserviews::songs].facets["Tempo"] = { "Mid" };
    views[casal::browserviews::songs].sortColumn = 4;
    views[casal::browserviews::songs].forward = false;
    views[casal::browserviews::styles].favorites = true;
    CHECK (casal::browserviews::save (views, file));
    const auto back = casal::browserviews::load (file);
    const auto& f = back[casal::browserviews::songs];
    CHECK (f.search == "calle" && f.groups.count ("latin") == 1 && f.facets.at ("Tempo").count ("Mid") == 1 && f.sortColumn == 4 && ! f.forward);
    CHECK (back[casal::browserviews::styles].favorites && ! back[casal::browserviews::progressions].favorites);
    file.replaceWithText ("not json");
    CHECK (casal::browserviews::load (file)[casal::browserviews::songs].search.empty());
    file.deleteFile();
}

TEST (casal_state_v16_keeps_the_recipe_of_each_part)
{
    casal::PatternBank bank;
    bank.setRecipe (0, { "epic-trance", 123456, 30, 70 });
    bank.setRecipe (5, { "dub-chords", 2147483647u, 0, 100 });
    const auto xml = casal::writeState (bank.snapshot());
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value() && back->recipes[0] == casal::makeRecipe ("epic-trance", 123456, 30, 70) && back->recipes[5].seed == 2147483647u && ! back->recipes[1].has());

    const auto reject = [&] (const std::function<void (juce::XmlElement&)>& f)
    {
        auto x = casal::writeState (bank.snapshot());
        f (*x);
        return ! casal::readState (x.get()).has_value();
    };
    CHECK (reject ([] (juce::XmlElement& x) { x.getChildByName ("PATTERN")->setAttribute ("recipeX", 101); }));
    CHECK (reject ([] (juce::XmlElement& x) { x.getChildByName ("PATTERN")->setAttribute ("recipeSeed", "-3"); }));
    CHECK (reject ([] (juce::XmlElement& x) { x.getChildByName ("PATTERN")->setAttribute ("recipeStyle", "two words"); }));
    CHECK (reject ([] (juce::XmlElement& x) { x.getChildByName ("PATTERN")->removeAttribute ("recipeY"); }));
}

TEST (casal_state_the_bank_has_32_parts_and_the_last_one_survives_xml_and_json)
{
    CHECK (casal::kPatterns == 32 && casal::kRecallNotes == 32);
    casal::PatternBank bank;
    bank.slot (31).setStep (casal::PitchA, 2, 9);
    bank.slot (31).setSeed (77);
    bank.setPartName (31, "Coda");
    bank.setActive (31);
    bank.setRecallNote (96); // the last first note that leaves room for 32 notes
    CHECK (bank.getRecallNote() == 96);

    const auto xml = casal::writeState (bank.snapshot());
    CHECK (xml->getNumChildElements() == 32);
    const auto back = casal::readState (xml.get());
    CHECK (back.has_value());
    if (back)
        CHECK (back->active == 31 && back->patterns[31].steps[casal::PitchA][2] == 9 && back->patterns[31].seed == 77 && back->recallNote == 96);
    CHECK (casal::recallPatternForNote (127, 96) == 31 && casal::recallPatternForNote (128, 96) == -1);
}

TEST (casal_new_song_snapshot_defaults_to_chords_and_minor_progression)
{
    const auto s = casal::Pattern::newSongSnapshot();
    CHECK (s.valid());
    CHECK (s.root == 0 && s.mode == 1); // C Natural minor
    CHECK (s.voiceMode == casal::VoiceChord);
    CHECK (casal::playAsOf (s.voiceMode, s.pitchMode[0]) == casal::PlayChords);
    CHECK (s.harmonize == casal::Diatonic && s.chordLength == 4 && s.stepsPerChord == 16);
    CHECK (s.chordDegree[0] == 0 && s.chordDegree[1] == 5 && s.chordDegree[2] == 2 && s.chordDegree[3] == 6);
    for (int i = 0; i < 4; ++i)
        CHECK (s.chordQuality[(size_t) i] == 0 && s.chordSteps[(size_t) i] == 0);
    CHECK (s.voicing == 0 && s.strum == 0 && s.passing == 0 && s.voiceLeading);
    CHECK (s.registerLow == casal::kDefaultRegisterLow && s.registerHigh == casal::kDefaultRegisterHigh);
}

TEST (casal_state_v1_clean_baseline_and_forward_migration_contract)
{
    CHECK (casal::kMinStateVersion == 1 && casal::kStateVersion == 5);

    // 1. Clean v5 round-trip preserves host mute/transpose, chromatic chords, MIDI Bind mode, Song mode and the bars of the parts, Follow Trado.
    casal::PatternBank bank;
    bank.setMuted (true);
    bank.setHostTranspose (-5);
    bank.setBindOn (true);
    bank.setSongMode (true);
    bank.setFollowTrado (false);
    bank.setPartBars (0, 8);
    bank.setPartBars (2, 64);
    bank.slot (0).setChord (0, casal::chromaticDegree (10), 1); // bVII
    const auto xml = casal::writeState (bank.snapshot());
    CHECK (xml != nullptr && xml->getIntAttribute ("version") == 5 && xml->getIntAttribute ("followTrado", -1) == 0);

    const auto loaded = casal::readState (xml.get());
    CHECK (loaded.has_value());
    if (loaded)
    {
        CHECK (loaded->muted && loaded->hostTranspose == -5 && loaded->bindOn);
        CHECK (loaded->patterns[0].chordDegree[0] == casal::chromaticDegree (10));
        CHECK (loaded->songMode && ! loaded->followTrado && loaded->bars[0] == 8 && loaded->bars[1] == 0 && loaded->bars[2] == 64);
    }

    const auto stripSongMode = [] (juce::XmlElement& doc)
    {
        doc.removeAttribute ("songMode");
        doc.removeAttribute ("followTrado");
        for (auto* child : doc.getChildWithTagNameIterator (casal::kPatternTag))
            child->removeAttribute ("bars");
    };

    // 2. Genuine v1 session XML (without `bindOn`, `songMode` or `bars`) migrates forward cleanly to v4 with bindOn = false, Loop and Follow Trado on.
    {
        juce::XmlElement v1Doc (*xml);
        v1Doc.setAttribute ("version", 1);
        v1Doc.removeAttribute ("bindOn");
        stripSongMode (v1Doc);
        const auto migrated = casal::readState (&v1Doc);
        CHECK (migrated.has_value());
        if (migrated)
        {
            CHECK (! migrated->bindOn && ! migrated->songMode && migrated->followTrado && migrated->bars[0] == 0);
            CHECK (migrated->muted && migrated->hostTranspose == -5);
            CHECK (migrated->patterns[0].chordDegree[0] == casal::chromaticDegree (10));
        }
    }

    // 2b. A v2 session (E61.7 step v2 -> v3): Song mode off and every part at its natural length; the rest stays.
    {
        juce::XmlElement v2Doc (*xml);
        v2Doc.setAttribute ("version", 2);
        stripSongMode (v2Doc);
        const auto migrated = casal::readState (&v2Doc);
        CHECK (migrated.has_value());
        if (migrated)
        {
            CHECK (migrated->bindOn && ! migrated->songMode);
            for (const int n : migrated->bars)
                CHECK (n == 0);
        }
    }

    // 2b'. A v3 session (E61.11 step v3 -> v4): Follow Trado on, as every instance did; Song mode and the bars stay.
    {
        juce::XmlElement v3Doc (*xml);
        v3Doc.setAttribute ("version", 3);
        v3Doc.removeAttribute ("followTrado");
        const auto migrated = casal::readState (&v3Doc);
        CHECK (migrated.has_value());
        if (migrated)
            CHECK (migrated->followTrado && migrated->songMode && migrated->bars[0] == 8 && migrated->bars[2] == 64);
    }

    // 2c. In v4, `followTrado`, `songMode` and `bars` must be there and valid.
    for (const char* bad : { "2", "-1", "" })
    {
        juce::XmlElement copy (*xml);
        if (*bad == 0)
            copy.removeAttribute ("followTrado");
        else
            copy.setAttribute ("followTrado", bad);
        CHECK (! casal::readState (&copy).has_value());
    }
    for (const char* bad : { "2", "-1", "" })
    {
        juce::XmlElement copy (*xml);
        if (*bad == 0)
            copy.removeAttribute ("songMode");
        else
            copy.setAttribute ("songMode", bad);
        CHECK (! casal::readState (&copy).has_value());
    }
    for (const char* bad : { "65", "-1", "x", "" })
    {
        juce::XmlElement copy (*xml);
        auto* first = copy.getChildByName (casal::kPatternTag);
        if (*bad == 0)
            first->removeAttribute ("bars");
        else
            first->setAttribute ("bars", bad);
        CHECK (! casal::readState (&copy).has_value());
    }

    // 3. Rejects v0, negative, missing, future v6, retired v32, and invalid bindOn values cleanly.
    for (int badVer : { 0, -1, 6, 32 })
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("version", badVer);
        CHECK (! casal::readState (&copy).has_value());
    }
    {
        juce::XmlElement copy (*xml);
        copy.removeAttribute ("version");
        CHECK (! casal::readState (&copy).has_value());
    }
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("bindOn", 2);
        CHECK (! casal::readState (&copy).has_value());
    }

    // 4. Forward-migration pipeline contract: v1 -> v2 -> v3 ascending, aborts on failure, rejects future.
    auto stepFn = [] (juce::XmlElement& doc, int fromVersion) -> bool
    {
        if (fromVersion == 1) { doc.setAttribute ("migrated1to2", 1); return true; }
        if (fromVersion == 2) { doc.setAttribute ("migrated2to3", 1); return true; }
        return false;
    };
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("version", 1);
        CHECK (casal::migrateStateXml (copy, 3, stepFn));
        CHECK (copy.getIntAttribute ("version") == 3);
        CHECK (copy.getIntAttribute ("migrated1to2") == 1 && copy.getIntAttribute ("migrated2to3") == 1);
        CHECK (! casal::migrateStateXml (copy, 2, stepFn)); // newer than target rejected
    }
    auto failAt2 = [] (juce::XmlElement&, int fromVersion) -> bool { return fromVersion == 1; };
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("version", 1);
        CHECK (! casal::migrateStateXml (copy, 3, failAt2));
    }
}
