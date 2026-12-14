#include "check.h"

#include "CasalChordAnalysis.h"
#include "CasalChords.h"
#include "CasalEngine.h"
#include "CasalHarmony.h"
#include "CasalHarmonyLink.h"
#include "CasalMusicData.h"
#include "CasalPreset.h"
#include "CasalProgressions.h"
#include "CasalSong.h"
#include "CasalState.h"

#include <algorithm>

using namespace casal;

namespace
{
const QualityTable& qualities() { return factoryQualities(); }
const ChordShapes& shapes()
{
    static const ChordShapes s = factoryShapes();
    return s;
}
} // namespace

TEST (casal_borrowed_chords_resolve_harmony_and_preserve_diatonic_behavior)
{
    const auto& q = qualities();
    const auto& sh = shapes();
    const int majQ = q.indexOf ("maj") + 1;
    const int minQ = q.indexOf ("min") + 1;
    const int domQ = q.indexOf ("7") + 1;
    CHECK (majQ > 0 && minQ > 0 && domQ > 0);

    // Diatonic chords in C major (root=0, mode=0) stay 100% identical.
    const auto cMaj = resolveChord (sh, 0, 0, 0, 0, Diatonic, 0);
    CHECK (cMaj.root == kBaseNote + 0 && cMaj.count == 3 && cMaj.offset[1] == 4 && cMaj.offset[2] == 7);
    const auto dMin = resolveChord (sh, 0, 0, 1, 0, Diatonic, 0);
    CHECK (dMin.root == kBaseNote + 2 && dMin.count == 3 && dMin.offset[1] == 3 && dMin.offset[2] == 7);

    // Modal interchange in C major: bVII (Bb), bVI (Ab), bIII (Eb), bII (Db), iv (Fm).
    const auto bVII = resolveChord (sh, 0, 0, chromaticDegree (10), 0, Diatonic, 0); // Auto chromatic defaults to major triad
    CHECK (bVII.root == kBaseNote + 10 && bVII.count == 3 && bVII.offset[0] == 0 && bVII.offset[1] == 4 && bVII.offset[2] == 7);

    const auto bVI = resolveChord (sh, 0, 0, chromaticDegree (8), majQ, Diatonic, 0);
    CHECK (bVI.root == kBaseNote + 8 && bVI.count == 3 && bVI.offset[1] == 4 && bVI.offset[2] == 7);

    const auto bIII = resolveChord (sh, 0, 0, chromaticDegree (3), majQ, Diatonic, 0);
    CHECK (bIII.root == kBaseNote + 3 && bIII.count == 3 && bIII.offset[1] == 4 && bIII.offset[2] == 7);

    const auto bII = resolveChord (sh, 0, 0, chromaticDegree (1), majQ, Diatonic, 0);
    CHECK (bII.root == kBaseNote + 1 && bII.count == 3 && bII.offset[1] == 4 && bII.offset[2] == 7);

    const auto iv = resolveChord (sh, 0, 0, 3, minQ, Diatonic, 0);
    CHECK (iv.root == kBaseNote + 5 && iv.count == 3 && iv.offset[1] == 3 && iv.offset[2] == 7);

    // Secondary dominant V7/V  and tritone substitution subV7/I (Db7).
    const auto vOfV = resolveChord (sh, 0, 0, 1, domQ, Diatonic, 0);
    CHECK (vOfV.root == kBaseNote + 2 && vOfV.count == 4 && vOfV.offset[1] == 4 && vOfV.offset[2] == 7 && vOfV.offset[3] == 10);

    const auto subV = resolveChord (sh, 0, 0, chromaticDegree (1), domQ, Diatonic, 0);
    CHECK (subV.root == kBaseNote + 1 && subV.count == 4 && subV.offset[1] == 4 && subV.offset[2] == 7 && subV.offset[3] == 10);

    // Labels and flat-side spelling even in C major (Bb, Ab, Eb, Db7 instead of A#, G#, D#, C#7).
    CHECK (chordLabel (q, 0, 0, chromaticDegree (10), majQ, Diatonic, 0).roman == "bVII");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (10), majQ, Diatonic, 0).name == "Bb");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (8),  majQ, Diatonic, 0).roman == "bVI");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (8),  majQ, Diatonic, 0).name == "Ab");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (3),  majQ, Diatonic, 0).roman == "bIII");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (3),  majQ, Diatonic, 0).name == "Eb");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (1),  domQ, Diatonic, 0).roman == "bII7");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (1),  domQ, Diatonic, 0).name == "Db7");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (3),  minQ, Diatonic, 0).roman == "biii");
    CHECK (chordLabel (q, 0, 0, chromaticDegree (3),  minQ, Diatonic, 0).name == "Ebm");
}

TEST (casal_borrowed_chords_transpose_cleanly_with_key_root)
{
    const auto& q = qualities();
    const auto& sh = shapes();
    const int majQ = q.indexOf ("maj") + 1;
    const int domQ = q.indexOf ("7") + 1;

    // bVII in C major = Bb (pc 10); transpose key to D major (root=2) -> C (pc 0); Eb major (root=3) -> Db (pc 1).
    const auto bVII_C  = resolveChord (sh, 0, 0, chromaticDegree (10), majQ, Diatonic, 0);
    const auto bVII_D  = resolveChord (sh, 2, 0, chromaticDegree (10), majQ, Diatonic, 0);
    const auto bVII_Eb = resolveChord (sh, 3, 0, chromaticDegree (10), majQ, Diatonic, 0);
    CHECK ((bVII_C.root % 12) == 10);
    CHECK ((bVII_D.root % 12) == 0);
    CHECK ((bVII_Eb.root % 12) == 1);
    CHECK (chordLabel (q, 2, 0, chromaticDegree (10), majQ, Diatonic, 0).name == "C");
    CHECK (chordLabel (q, 3, 0, chromaticDegree (10), majQ, Diatonic, 0, true).name == "Db");

    // subV7/I in G major (root=7) = Ab7 (pc 8).
    const auto subV_G = resolveChord (sh, 7, 0, chromaticDegree (1), domQ, Diatonic, 0);
    CHECK ((subV_G.root % 12) == 8);
    CHECK (chordLabel (q, 7, 0, chromaticDegree (1), domQ, Diatonic, 0).name == "Ab7");
}

TEST (casal_borrowed_chords_voice_leading_and_passing_chords_work_without_glitches)
{
    const auto& q = qualities();
    const auto& sh = shapes();
    const int majQ = q.indexOf ("maj") + 1;
    const int domQ = q.indexOf ("7") + 1;

    // Progression in C major: I - bVII - bVI - subV7/I (C - Bb - Ab - Db7).
    Pattern p;
    auto s = Pattern::emptySnapshot();
    s.root = 0;
    s.mode = 0;
    s.voiceMode = VoiceChord;
    s.voiceLeading = true;
    s.registerLow = 48;
    s.registerHigh = 72;
    s.chordLength = 4;
    s.stepsPerChord = 8;
    s.chordDegree[0] = 0;                    s.chordQuality[0] = 0;
    s.chordDegree[1] = chromaticDegree (10); s.chordQuality[1] = (uint8_t) majQ;
    s.chordDegree[2] = chromaticDegree (8);  s.chordQuality[2] = (uint8_t) majQ;
    s.chordDegree[3] = chromaticDegree (1);  s.chordQuality[3] = (uint8_t) domQ;
    s.passing = 1; // also exercise passingChordAt into chromatic next chord
    p.load (s);

    for (long long m = 0; m < 4; ++m)
    {
        const auto v = leadChain (p, sh, m);
        CHECK (v.count >= 3);
        CHECK (v.note[0] >= 36 && v.note[(size_t) (v.count - 1)] <= 84);
        // Every voiced note pitch class must belong to the resolved chord's pitch classes.
        const auto c = baseChordAt (p, sh, m);
        const unsigned expectedPcs = chordPitchClasses (c);
        unsigned voicedPcs = 0;
        for (int i = 0; i < v.count; ++i)
            voicedPcs |= 1u << (v.note[(size_t) i] % 12);
        CHECK ((voicedPcs & expectedPcs) == voicedPcs && voicedPcs != 0);
        if (c.count == 3)
            CHECK (voicedPcs == expectedPcs);
    }

    // Passing chord lookup across every step of the progression never produces invalid roots or zero notes.
    for (long long step = 0; step < 32; ++step)
    {
        const auto ch = chordAtStep (p, sh, step);
        CHECK (ch.count >= 3 && ch.root >= 0 && ch.root <= 127);
    }
}

TEST (casal_borrowed_chords_serialize_through_xml_json_progressions_and_harmony_link)
{
    const auto& q = qualities();
    const auto lib = factoryLibrary();
    const int majQ = q.indexOf ("maj") + 1;
    const int domQ = q.indexOf ("7") + 1;

    PatternBank bank;
    auto s = Pattern::emptySnapshot();
    s.root = 0;
    s.mode = 0;
    s.chordLength = 4;
    s.chordDegree[0] = 0;                    s.chordQuality[0] = 0;
    s.chordDegree[1] = chromaticDegree (10); s.chordQuality[1] = (uint8_t) majQ; s.chordSteps[1] = 8;
    s.chordDegree[2] = chromaticDegree (8);  s.chordQuality[2] = (uint8_t) majQ;
    s.chordDegree[3] = chromaticDegree (1);  s.chordQuality[3] = (uint8_t) domQ;
    bank.slot (0).load (s);

    // 1) XML state round-trip.
    const auto xml = writeState (bank.snapshot(), {}, &lib->music);
    const auto xmlBack = readState (xml.get(), nullptr, &lib->music);
    CHECK (xmlBack.has_value());
    CHECK (xmlBack->patterns[0].chordDegree[0] == 0);
    CHECK (xmlBack->patterns[0].chordDegree[1] == chromaticDegree (10));
    CHECK (xmlBack->patterns[0].chordDegree[2] == chromaticDegree (8));
    CHECK (xmlBack->patterns[0].chordDegree[3] == chromaticDegree (1));
    CHECK (xmlBack->patterns[0].chordQuality[3] == domQ);

    // 2) JSON song / preset round-trip ("chromatic" property for borrowed cells, "degree" for diatonic).
    const auto jsonText = writePresetFile (bank.snapshot(), *lib);
    CHECK (jsonText.contains ("\"chromatic\": 10"));
    CHECK (jsonText.contains ("\"chromatic\": 1"));
    CHECK (jsonText.contains ("\"degree\": 0"));

    juce::String err;
    const auto songBack = readSongFile (jsonText, &err);
    CHECK (songBack.has_value());
    if (songBack)
    {
        const auto inst = instanceBank (*songBack, 0);
        CHECK (inst.patterns[0].chordDegree[0] == 0);
        CHECK (inst.patterns[0].chordDegree[1] == chromaticDegree (10) && inst.patterns[0].chordSteps[1] == 8);
        CHECK (inst.patterns[0].chordDegree[2] == chromaticDegree (8));
        CHECK (inst.patterns[0].chordDegree[3] == chromaticDegree (1) && inst.patterns[0].chordQuality[3] == domQ);
    }

    // Rejects a chord cell having BOTH "degree" and "chromatic", or out-of-range "chromatic": 12.
    {
        const juce::String bothKeys = R"({"format":"casal-song","version":1,"patterns":[{"chord":{"cells":[{"degree":0,"chromatic":10,"quality":"maj"}]}}]})";
        CHECK (! readSongFile (bothKeys).has_value());
        const juce::String badChrom = R"({"format":"casal-song","version":1,"patterns":[{"chord":{"cells":[{"chromatic":12,"quality":"maj"}]}}]})";
        CHECK (! readSongFile (badChrom).has_value());
    }

    // 3) Progressions JSON parser accepts "chromatic" cells.
    {
        const juce::String progJson = R"({"schema":1,"progressions":[{"id":"modal-test","name":"Modal Test","chords":[
            {"degree":0,"quality":"auto"},
            {"chromatic":10,"quality":"maj","borrowed":true},
            {"chromatic":8,"quality":"maj","borrowed":true},
            {"chromatic":1,"quality":"7","borrowed":true}
        ]}]})";
        juce::String progErr;
        const auto table = parseProgressions (progJson, q, &progErr);
        CHECK (table.has_value() && table->size() == 1);
        if (table)
        {
            CHECK (table->items[0].degree[0] == 0);
            CHECK (table->items[0].degree[1] == chromaticDegree (10));
            CHECK (table->items[0].degree[2] == chromaticDegree (8));
            CHECK (table->items[0].degree[3] == chromaticDegree (1));
        }
    }

    // 4) Live Harmony Link preserves borrowed chords across instances.
    {
        PatternBank target;
        link::FieldMask mask;
        mask.part[0] = link::ChordField;
        const auto msg = link::harmonyMessage (mask, bank, *lib);
        const auto incoming = link::readIncoming (msg, lib, false);
        CHECK (incoming.has_value());
        if (incoming)
        {
            link::applyIncoming (target, *incoming);
            CHECK (target.slot (0).chordDegree (1) == chromaticDegree (10));
            CHECK (target.slot (0).chordDegree (3) == chromaticDegree (1));
        }
    }
}

TEST (casal_borrowed_menu_and_suggest_offer_modal_interchange_and_secondary_dominants)
{
    const auto& q = qualities();

    // C major: I - IV - V7 - vi
    auto s = Pattern::emptySnapshot();
    s.root = 0;
    s.mode = 0;
    s.chordLength = 4;
    s.chordDegree[0] = 0; // C
    s.chordDegree[1] = 3; // F
    s.chordDegree[2] = 4; s.chordQuality[2] = (uint8_t) (q.indexOf ("7") + 1); // G7
    s.chordDegree[3] = 5; // Am

    const auto opts = analysis::borrowedMenuOptions (s, 1, q);
    const auto hasOpt = [&] (const std::string& roman, const std::string& name, bool secondary)
    {
        for (const auto& o : opts)
            if (o.roman == roman && o.name == name && o.secondary == secondary)
                return true;
        return false;
    };

    // Modal interchange options in C major.
    CHECK (hasOpt ("bVII", "Bb", false));
    CHECK (hasOpt ("bVI",  "Ab", false));
    CHECK (hasOpt ("bIII", "Eb", false));
    CHECK (hasOpt ("bII",  "Db", false));
    CHECK (hasOpt ("iv",   "Fm", false));

    // Secondary dominants & tritone sub in C major.
    CHECK (hasOpt ("V7/V",    "D7",  true));
    CHECK (hasOpt ("V7/vi",   "E7",  true));
    CHECK (hasOpt ("subV7/I", "Db7", true));

    // Suggest on IV (F) offers borrowed iv (Fm) and bVI (Ab) tagged as borrowed = true, while diatonic Same function stays borrowed = false.
    const auto sugIV = analysis::substitutions (s, 1, q);
    CHECK (std::any_of (sugIV.begin(), sugIV.end(), [] (const auto& x) { return ! x.borrowed && x.label.find ("Same function: Dm") != std::string::npos; }));
    CHECK (std::any_of (sugIV.begin(), sugIV.end(), [] (const auto& x) { return x.borrowed && x.label.find ("Borrowed (iv): Fm") != std::string::npos; }));
    CHECK (std::any_of (sugIV.begin(), sugIV.end(), [] (const auto& x) { return x.borrowed && x.label.find ("Borrowed (bVI): Ab") != std::string::npos; }));

    // Suggest on G7 offers tritone sub Db7 (chromatic root 12+1) tagged as borrowed = true.
    const auto sugV7 = analysis::substitutions (s, 2, q);
    CHECK (std::any_of (sugV7.begin(), sugV7.end(), [] (const auto& x)
    {
        return x.borrowed && x.degree == chromaticDegree (1) && x.label.find ("Db7") != std::string::npos;
    }));

    // C Natural minor: Borrowed / Secondary offers bII (Db), IV (F Dorian), V (G), I (C Picardy), and subV7/I (Db7).
    auto m = Pattern::emptySnapshot();
    m.root = 0;
    m.mode = 1; // Natural minor
    m.chordLength = 4;
    m.chordDegree[0] = 0; // Cm
    m.chordDegree[1] = 3; // Fm
    m.chordDegree[2] = 4; // Gm
    m.chordDegree[3] = 5; // Ab
    const auto minorOpts = analysis::borrowedMenuOptions (m, 0, q);
    CHECK (std::any_of (minorOpts.begin(), minorOpts.end(), [] (const auto& o) { return ! o.secondary && o.roman == "bII" && o.name == "Db"; }));
    CHECK (std::any_of (minorOpts.begin(), minorOpts.end(), [] (const auto& o) { return ! o.secondary && o.roman == "IV"  && o.name == "F"; }));
    CHECK (std::any_of (minorOpts.begin(), minorOpts.end(), [] (const auto& o) { return ! o.secondary && o.roman == "V"   && o.name == "G"; }));
    CHECK (std::any_of (minorOpts.begin(), minorOpts.end(), [] (const auto& o) { return ! o.secondary && o.roman == "I"   && o.name == "C"; }));
    CHECK (std::any_of (minorOpts.begin(), minorOpts.end(), [] (const auto& o) { return o.secondary   && o.roman == "subV7/I" && o.name == "Db7"; }));
}
