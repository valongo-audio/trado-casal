#include "check.h"

#include "CasalCapture.h"
#include "CasalLibrary.h"
#include "CasalMidiBind.h"

#include <array>
#include <vector>

namespace
{
void assertAllPaired (const std::vector<casal::Event>& events)
{
    std::array<std::array<int, 128>, 17> open {};
    for (const auto& e : events)
    {
        CHECK (e.channel >= 1 && e.channel <= 16);
        CHECK (e.note >= 0 && e.note < 128);
        if (e.on)
            ++open[(size_t) e.channel][(size_t) e.note];
        else
            --open[(size_t) e.channel][(size_t) e.note];
        CHECK (open[(size_t) e.channel][(size_t) e.note] >= 0);
    }
    for (int ch = 1; ch <= 16; ++ch)
        for (int n = 0; n < 128; ++n)
            CHECK (open[(size_t) ch][(size_t) n] == 0);
}
} // namespace

TEST (casal_midi_bind_white_key_mapping_matches_scaler3_layout)
{
    // C2 = 48, D2 = 50, E2 = 52, F2 = 53, G2 = 55, A2 = 57, B2 = 59, C3 = 60, D3 = 62...
    const int expected[9] = { 48, 50, 52, 53, 55, 57, 59, 60, 62 };
    for (int i = 0; i < 9; ++i)
    {
        CHECK (casal::whiteKeyForPad (i) == expected[i]);
        CHECK (casal::padForWhiteKey (expected[i], 48, 12) == i);
    }

    // Black keys must not map to any pad.
    for (int black : { 49, 51, 54, 56, 58, 61, 63 })
        CHECK (casal::padForWhiteKey (black, 48, 16) == -1);

    // Notes below C2 or beyond numPads do not match.
    CHECK (casal::padForWhiteKey (47, 48, 16) == -1);
    CHECK (casal::padForWhiteKey (60, 48, 7) == -1); // only 7 pads -> C3 is outside

    char label[8] {};
    casal::formatWhiteKeyLabel (0, label);
    CHECK (std::string (label) == "C2");
    casal::formatWhiteKeyLabel (6, label);
    CHECK (std::string (label) == "B2");
    casal::formatWhiteKeyLabel (7, label);
    CHECK (std::string (label) == "C3");
}

TEST (casal_midi_bind_triggers_chords_paired_noteoff_and_captures_borrowed_roots)
{
    const auto lib = casal::factoryLibrary();
    casal::Pattern p;
    p.load (casal::Pattern::newSongSnapshot());
    p.setRoot (0); // C
    p.setMode (0); // Major
    p.setChannel (2);
    p.setStrum (0);
    p.setVoiceLeading (false);

    // Map Pad 0 = I (C), Pad 1 = bVII (Bb major, chromatic C113), Pad 2 = V7 (G7).
    const int majQ = lib->qualities.indexOf ("maj") + 1;
    const int domQ = lib->qualities.indexOf ("7") + 1;
    const casal::BindPad pads[3] = {
        { 0, 0, true },
        { (uint8_t) casal::chromaticDegree (10), (uint8_t) majQ, true },
        { 4, (uint8_t) domQ, true }
    };
    casal::MidiBindTable table;
    table.setPads (pads, 3);

    casal::MidiBindState bind;
    casal::NoteQueue captureQ;
    std::vector<casal::Event> midiLog;
    std::array<casal::Event, casal::MidiBindState::kMaxEvents> buf {};
    uint64_t shown[2] = { 0, 0 };

    // 1) Press C2 (48) -> Pad 0 (C major) while stopped & capturing.
    int n = 0;
    CHECK (bind.handleNoteOn (48, 48, table, p, lib->shapes, 0, true, 48000.0, 0,
                              buf.data(), n, (int) buf.size(), &captureQ, true, shown));
    bind.flushPending (256, buf.data(), n, (int) buf.size());
    CHECK (n == 3 && bind.isSounding() && bind.chordActive());
    for (int i = 0; i < n; ++i)
        midiLog.push_back (buf[(size_t) i]);

    // Release C2 -> paired noteOffs.
    n = 0;
    CHECK (bind.handleNoteOff (48, 48, table, 10, buf.data(), n, (int) buf.size(), &captureQ, true, shown));
    CHECK (n == 3 && ! bind.isSounding() && ! bind.chordActive());
    for (int i = 0; i < n; ++i)
        midiLog.push_back (buf[(size_t) i]);

    // 2) Press D2 (50) -> Pad 1 (borrowed bVII = Bb major) while stopped & capturing.
    n = 0;
    CHECK (bind.handleNoteOn (50, 48, table, p, lib->shapes, 0, true, 48000.0, 0,
                              buf.data(), n, (int) buf.size(), &captureQ, true, shown));
    bind.flushPending (256, buf.data(), n, (int) buf.size());
    CHECK (n == 3);
    for (int i = 0; i < n; ++i)
        midiLog.push_back (buf[(size_t) i]);

    // Release D2.
    n = 0;
    CHECK (bind.handleNoteOff (50, 48, table, 10, buf.data(), n, (int) buf.size(), &captureQ, true, shown));
    CHECK (n == 3);
    for (int i = 0; i < n; ++i)
        midiLog.push_back (buf[(size_t) i]);

    assertAllPaired (midiLog);

    // Drain CaptureSession: must recognize both I (degree 0, quality 0) AND borrowed bVII (chromatic 10, maj)!
    casal::CaptureSession session;
    std::vector<casal::DetectedChord> captured;
    int note = 0;
    bool on = false;
    while (captureQ.pop (note, on))
    {
        const auto res = session.note (note, on, 0, 0, lib->qualities);
        if (res.closed && res.chord)
            captured.push_back (*res.chord);
    }
    CHECK (captured.size() == 2);
    if (captured.size() == 2)
    {
        CHECK (captured[0].degree == 0 && captured[0].quality == 0);
        CHECK (captured[1].degree == casal::chromaticDegree (10) && captured[1].quality == majQ);
    }
}
