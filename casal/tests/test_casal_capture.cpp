#include "check.h"

#include "CasalCapture.h"

#include <thread>

namespace
{
const casal::QualityTable& table() { return casal::factoryQualities(); }
int cell (const char* id) { return 1 + table().indexOf (id); }

std::optional<casal::DetectedChord> detect (std::initializer_list<int> notes, int root = 0, int mode = 0)
{
    std::vector<int> v (notes);
    return casal::detectChord (v.data(), (int) v.size(), root, mode, table());
}

bool is (const std::optional<casal::DetectedChord>& got, int degree, int quality)
{
    return got.has_value() && got->degree == degree && got->quality == quality;
}
} // namespace

TEST (casal_capture_names_the_chord_as_a_degree_and_a_quality)
{
    // C major: the diatonic triads are Auto; a seventh is its quality.
    CHECK (is (detect ({ 48, 52, 55 }), 0, 0));      // C E G = I
    CHECK (is (detect ({ 55, 59, 62 }), 4, 0));      // G B D = V
    CHECK (is (detect ({ 57, 60, 64 }), 5, 0));      // A C E = vi
    CHECK (is (detect ({ 55, 59, 62, 65 }), 4, cell ("7")));  // G7
    CHECK (is (detect ({ 62, 65, 69, 72 }), 1, cell ("m7"))); // Dm7
    CHECK (is (detect ({ 60, 64, 67, 71 }), 0, cell ("maj7")));

    // A non-diatonic quality on a diatonic root: a minor chord on the V of C major (the andalusian-like v) is explicit.
    CHECK (is (detect ({ 55, 58, 62 }), 4, cell ("min")));

    // Octaves, order and repeats do not matter; the lowest note is the root when a quality fits from it.
    CHECK (is (detect ({ 67, 40, 52, 60, 64, 43 }), 0, 0));
    CHECK (is (detect ({ 48, 55 }), 0, cell ("power")));
}

TEST (casal_capture_follows_the_scale_and_the_root)
{
    // A minor (root A = 9, natural minor): A C E is i, Auto; the same notes in C major are vi.
    CHECK (is (detect ({ 57, 60, 64 }, 9, 1), 0, 0));
    CHECK (is (detect ({ 57, 60, 64 }, 0, 0), 5, 0));

    // The major V in a minor scale is not the diatonic one: forced (the andalusian cadence).
    CHECK (is (detect ({ 52, 56, 59 }, 9, 1), 4, cell ("maj")));

    // An inversion keeps the chord: C E G with E in the bass is still C major (E G C is not a known quality from E).
    CHECK (is (detect ({ 52, 55, 60 }), 0, 0));
}

TEST (casal_capture_rejects_what_it_cannot_name)
{
    CHECK (! detect ({ 60 }).has_value());                  // one note
    CHECK (! detect ({ 60, 72 }).has_value());              // one pitch class
    CHECK (! detect ({ 60, 61, 62, 63 }).has_value());      // a cluster: no quality matches
    // non-diatonic roots are now captured cleanly as chromatic/borrowed chords (e.g. Db = bII, Bb = bVII in C major).
    CHECK (is (detect ({ 61, 65, 68 }, 0, 0), casal::chromaticDegree (1), cell ("maj")));
    CHECK (is (detect ({ 58, 62, 65 }, 0, 0), casal::chromaticDegree (10), cell ("maj")));
    CHECK (detect ({ 61, 65, 68 }, 0, 13).has_value());     // the Chromatic scale has every root
}

TEST (casal_capture_writes_the_chord_lane)
{
    auto s = casal::Pattern::defaultSnapshot();
    s.mode = 3;
    const casal::DetectedChord chords[3] = { { 0, 0 }, { 3, cell ("m7") }, { 4, cell ("7") } };
    CHECK (casal::applyCapturedProgression (s, chords, 3, 8) == 3);
    CHECK (s.chordLength == 3 && s.stepsPerChord == 8 && s.chordDegree[1] == 3 && s.chordQuality[2] == cell ("7") && s.chordDegree[3] == 0);
    CHECK (s.mode == 3 && s.valid()); // nothing else changes

    CHECK (casal::applyCapturedProgression (s, chords, 0, 8) == 0 && s.chordLength == 3); // nothing captured: the lane stays
    std::vector<casal::DetectedChord> many (casal::kMaxChords + 10, casal::DetectedChord { 2, 0 });
    CHECK (casal::applyCapturedProgression (s, many.data(), casal::kMaxChords + 10, 1000) == casal::kMaxChords && s.stepsPerChord == casal::kMaxStepsPerChord && s.valid());
}

#include "CasalCaptureQueue.h"

namespace
{
using Session = casal::CaptureSession;
// Plays a list of (note, on) into a session in C major and collects the chords that close.
std::vector<casal::DetectedChord> play (std::initializer_list<std::pair<int, bool>> events, int* unnamed = nullptr)
{
    Session s;
    std::vector<casal::DetectedChord> out;
    for (auto [n, on] : events)
    {
        const auto r = s.note (n, on, 0, 0, table());
        if (r.closed && r.chord)
            out.push_back (*r.chord);
        else if (r.closed && unnamed != nullptr)
            ++*unnamed;
    }
    return out;
}
} // namespace

TEST (casal_capture_session_closes_a_chord_when_every_note_is_released)
{
    // C E G held together, then G D B (V): two chords, in order.
    const auto two = play ({ { 48, true }, { 52, true }, { 55, true }, { 48, false }, { 52, false }, { 55, false },
                             { 43, true }, { 47, true }, { 50, true }, { 50, false }, { 47, false }, { 43, false } });
    CHECK (two.size() == 2 && two[0].degree == 0 && two[0].quality == 0 && two[1].degree == 4 && two[1].quality == 0);

    // Staggered attacks, a note let go early and an octave doubling still make one chord.
    const auto one = play ({ { 48, true }, { 52, true }, { 52, false }, { 55, true }, { 60, true }, { 48, false }, { 55, false }, { 60, false } });
    CHECK (one.size() == 1 && one[0].degree == 0 && one[0].quality == 0);

    // A single note and a cluster close but have no name; a stray note-off does nothing.
    int unnamed = 0;
    const auto none = play ({ { 60, true }, { 60, false }, { 60, true }, { 61, true }, { 62, true }, { 63, true }, { 60, false }, { 61, false },
                              { 62, false }, { 63, false }, { 70, false } }, &unnamed);
    CHECK (none.empty() && unnamed == 2);

    // A chord still held has not closed.
    Session s;
    CHECK (! s.note (48, true, 0, 0, table()).closed && ! s.note (52, true, 0, 0, table()).closed && s.anyHeld());
    s.reset();
    CHECK (! s.anyHeld());
}

TEST (casal_note_queue_hands_notes_from_one_thread_to_another_in_order)
{
    casal::NoteQueue q;
    int note = 0;
    bool on = false;
    CHECK (! q.pop (note, on));
    CHECK (q.push (60, true) && q.push (60, false) && q.push (127, true));
    CHECK (q.pop (note, on) && note == 60 && on);
    CHECK (q.pop (note, on) && note == 60 && ! on);
    CHECK (q.pop (note, on) && note == 127 && on);
    CHECK (! q.pop (note, on));

    // Full: the producer drops the note instead of overwriting or blocking; after a pop there is room again.
    for (uint32_t i = 0; i < casal::NoteQueue::kSize; ++i)
        CHECK (q.push ((int) (i % 128), true));
    CHECK (! q.push (1, true));
    CHECK (q.pop (note, on) && note == 0);
    CHECK (q.push (1, false));

    q.clear();
    CHECK (! q.pop (note, on));

    // Two threads: everything arrives, in order.
    casal::NoteQueue shared;
    constexpr int total = 20000;
    std::thread producer ([&]
    {
        for (int i = 0; i < total; ++i)
            while (! shared.push (i % 128, i % 2 == 0))
                std::this_thread::yield();
    });
    int received = 0;
    bool inOrder = true;
    while (received < total)
        if (shared.pop (note, on))
        {
            inOrder = inOrder && note == received % 128 && on == (received % 2 == 0);
            ++received;
        }
    producer.join();
    CHECK (received == total && inOrder);
}
