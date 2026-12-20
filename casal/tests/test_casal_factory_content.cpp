#include "check.h"

#include "CasalEngine.h"
#include "CasalExport.h"
#include "CasalGenerator.h"
#include "CasalLibrary.h"
#include "CasalSongTemplates.h"
#include "CasalTies.h"

#include <set>

// Checks on whatever the factory content is (casal/data/{styles,progressions}), independent of specific entry ids.

namespace
{
const casal::StyleSources sources { casal::factoryProgressions(), casal::factoryMusic() };

// When the real engine starts a note over eight bars, in thousandths of a quarter note.
std::set<long long> attacksOf (const casal::Snapshot& s, const casal::ChordShapes& shapes)
{
    casal::Pattern p;
    p.load (s);
    casal::Engine engine;
    std::array<casal::Event, casal::Engine::kMaxEvents> events {};
    constexpr double sampleRate = 48000.0;
    constexpr int block = 480; // 0.02 quarter notes at 120 bpm
    std::set<long long> out;
    for (int b = 0; b < 1600; ++b)
    {
        casal::Transport t;
        t.playing = true;
        t.ppq = b * 0.02;
        const int n = engine.process (p, shapes, t, sampleRate, block, events.data());
        for (int i = 0; i < n; ++i)
            if (events[(size_t) i].on)
                out.insert (std::llround ((t.ppq + events[(size_t) i].sample / 24000.0) * 1000.0));
    }
    return out;
}
} // namespace

// the attacks come from the style's rhythm and X alone. Y (and its dice) never moves or adds one, and a lower X only takes away.
// The passing chord is left out: from its Y on, a style adds a chord of its own, on a step.
TEST (casal_factory_content_notes_come_in_where_the_style_rhythm_says)
{
    const auto& styles = casal::factoryStyles();
    const auto shapes = casal::factoryShapes();
    for (int i = 0; i < styles.size(); ++i)
    {
        const auto& st = styles.items[(size_t) i];
        std::vector<int> tried ((size_t) st.numFigures(), 0);
        for (uint32_t seed = 1; seed < 400; ++seed)
        {
            if (++tried[(size_t) casal::pickStyleFigure (st, seed)] > 3)
                continue;
            const auto at = [&] (int x, int y)
            {
                auto s = casal::generate (casal::Pattern::emptySnapshot(), st, sources, seed, x, y);
                s.passing = 0;
                return attacksOf (s, shapes);
            };
            const auto full = at (100, 0);
            for (int x : { 0, 50, 100 })
            {
                const auto written = at (x, 0);
                bool ok = std::includes (full.begin(), full.end(), written.begin(), written.end());
                for (int y : { 40, 70, 100 })
                    ok = ok && at (x, y) == written;
                if (! ok)
                    std::fprintf (stderr, "style %s seed %u x %d moves or adds attacks\n", styles.names.id[(size_t) i].c_str(), seed, x);
                CHECK (ok);
            }
        }
    }
}

TEST (casal_factory_content_every_style_is_complete_and_always_plays)
{
    const auto& styles = casal::factoryStyles();
    if (styles.size() == 0)
    {
        juce::String why;
        casal::buildLibrary ({}, &why);
        std::fprintf (stderr, "the factory library does not build: %s\n", why.toRawUTF8());
    }
    CHECK (styles.size() >= 1); // an empty table means the embedded files did not parse or a block does not match a factory voicing, strum or passing chord
    CHECK (casal::factoryProgressions().size() >= 1);
    for (int i = 0; i < styles.size(); ++i)
    {
        const auto& st = styles.items[(size_t) i];
        const auto id = styles.names.id[(size_t) i];
        if (st.description.empty() || st.energy < 1 || st.energy > 5 || st.tags.empty())
            std::fprintf (stderr, "style %s: description, energy (1-5) and tags are what the browser shows\n", id.c_str());
        CHECK (! st.description.empty() && st.energy >= 1 && st.energy <= 5 && ! st.tags.empty());
        for (uint32_t seed : { 1u, 7u, 99u, 12345u })
            for (int x : { 0, 50, 100 })
                for (int y : { 0, 50, 100 })
                {
                    const auto s = casal::generate (casal::Pattern::emptySnapshot(), st, sources, seed, x, y);
                    casal::Pattern p;
                    p.load (s);
                    const bool ok = s.valid() && p.hasNotes();
                    if (! ok)
                        std::fprintf (stderr, "style %s seed %u x %d y %d plays nothing\n", id.c_str(), seed, x, y);
                    CHECK (ok);
                }
    }
}

TEST (casal_factory_content_suggested_registers_preserve_the_written_octaves)
{
    const auto& styles = casal::factoryStyles();
    const char* const ids[] = {
        "ambient-bell-melody", "ambient-slow-arp", "cinema-ostinato", "cinema-piano-motif", "cinema-tremolo",
        "country-banjo-roll", "country-steel-line", "folk-whistle-line", "funk-clav-lick", "melody-broken-chord",
        "melody-chord-tone-lead", "melody-long-notes", "melody-octave-line", "melody-scale-run", "melody-sparse-motif",
        "hiphop-bell-melody", "hiphop-piano-loop", "house-lead-riff", "latin-pop-guitar", "lofi-guitar-arp",
        "lofi-keys-melody", "rock-minor-riff"
    };
    for (const auto* id : ids)
    {
        const int index = styles.names.indexOf (id);
        CHECK (index >= 0);
        if (index < 0)
            continue;
        auto s = casal::Pattern::emptySnapshot();
        casal::applySuggested (s, styles.items[(size_t) index]);
        if (s.registerLow != casal::kDefaultRegisterLow || s.registerHigh != casal::kDefaultRegisterHigh)
            std::fprintf (stderr, "style %s folds the line before its written Octave lane\n", id);
        CHECK (s.registerLow == casal::kDefaultRegisterLow && s.registerHigh == casal::kDefaultRegisterHigh);
    }
}

TEST (casal_factory_content_acid_line_plays_its_octave_accents_with_the_suggested_register)
{
    const auto& styles = casal::factoryStyles();
    const int index = styles.names.indexOf ("acid-line");
    CHECK (index >= 0);
    if (index < 0)
        return;
    const auto& style = styles.items[(size_t) index];
    auto base = casal::Pattern::emptySnapshot();
    base.root = 9; // A minor, one sustained triad
    base.mode = 1;
    base.chordLength = 1;
    std::vector<bool> tried ((size_t) style.numFigures(), false);
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto variant = (size_t) casal::pickStyleFigure (style, seed);
        if (tried[variant])
            continue;
        tried[variant] = true;
        auto s = casal::generate (base, style, sources, seed, 100, 0);
        casal::applySuggested (s, style);
        CHECK (s.registerLow == 28 && s.registerHigh == 52);
        casal::Pattern p;
        p.load (s);
        const auto midi = casal::exportMidi (p, casal::factoryShapes(), 2);
        std::set<int> notes;
        for (const auto* e : *midi.getTrack (0))
            if (e->message.isNoteOn())
                notes.insert (e->message.getNoteNumber());
        CHECK (notes.count (33) == 1); // A0: bass root
        CHECK (notes.count (45) == 1); // A1: the octave accent must survive the register
    }
    CHECK (std::all_of (tried.begin(), tried.end(), [] (bool seen) { return seen; }));
}

// a die never changes the note in the middle of a Hold, respects locks, and transposes by octaves only.
TEST (casal_ties_randomize_keeps_a_tie_one_note)
{
    std::mt19937 rng (7);
    for (int run = 0; run < 200; ++run)
    {
        casal::Pattern p;
        for (int l : { (int) casal::Hold, (int) casal::Transpose, (int) casal::Chance })
            p.setLaneOn (l, true);
        p.setLength (casal::PitchA, 8);
        for (int l : { (int) casal::Gate, (int) casal::Hold, (int) casal::Transpose, (int) casal::Chance })
            p.setLength (l, 8);
        for (int i = 0; i < 8; ++i)
        {
            p.setStep (casal::Gate, i, 1);
            p.setStep (casal::Hold, i, i == 2 || i == 3 || i == 7 ? 1 : 0); // the notes: 2-3-4, and 7 round into 0
        }
        for (int l : { (int) casal::PitchA, (int) casal::Transpose, (int) casal::Chance })
        {
            casal::randomizeLane (p, l, rng);
            casal::keepTiesAfterRoll (p, l);
        }
        for (int l : { (int) casal::PitchA, (int) casal::Transpose })
        {
            CHECK (p.step (l, 3) == p.step (l, 2) && p.step (l, 4) == p.step (l, 2));
            CHECK (p.step (l, 0) == p.step (l, 7));
        }
        CHECK (p.step (casal::Chance, 3) == 100 && p.step (casal::Chance, 0) == 100);
        for (int i = 0; i < 8; ++i)
            CHECK ((p.step (casal::Transpose, i) - casal::laneNeutral (casal::Transpose)) % 12 == 0);
    }

    auto s = casal::Pattern::emptySnapshot();
    s.laneOn[casal::Hold] = true;
    s.length[casal::Gate] = s.length[casal::Hold] = s.length[casal::PitchA] = 4;
    s.steps[casal::Gate] = {};
    s.steps[casal::Hold] = {};
    for (int i = 0; i < 4; ++i)
        s.steps[casal::Gate][(size_t) i] = 1;
    s.steps[casal::Hold][1] = 1; // steps 1 and 2 are one note
    s.steps[casal::PitchA][1] = 3;
    s.steps[casal::PitchA][2] = 5;
    s.locks[casal::PitchA] = 1u << 2;
    casal::keepTies (s, casal::PitchA);
    CHECK (s.steps[casal::PitchA][1] == 5 && s.steps[casal::PitchA][2] == 5);
}

// the offbeat bass leaves every beat free: no note starts on one, and none is still sounding when the next one arrives.
TEST (casal_factory_content_the_offbeat_bass_leaves_the_beat_to_the_kick)
{
    const auto& styles = casal::factoryStyles();
    const int index = styles.names.indexOf ("edm-offbeat-bass");
    CHECK (index >= 0);
    if (index < 0)
        return;
    const auto shapes = casal::factoryShapes();
    for (uint32_t seed = 1; seed <= 12; ++seed)
        for (int x : { 0, 50, 100 })
            for (int y : { 0, 40, 100 })
            {
                casal::Pattern p;
                p.load (casal::generate (casal::Pattern::emptySnapshot(), styles.items[(size_t) index], sources, seed, x, y));
                const auto midi = casal::exportMidi (p, shapes, 4);
                juce::MidiMessageSequence track (*midi.getTrack (0));
                track.updateMatchedPairs();
                int notes = 0;
                for (int i = 0; i < track.getNumEvents(); ++i)
                {
                    const auto* on = track.getEventPointer (i);
                    if (! on->message.isNoteOn() || on->noteOffObject == nullptr)
                        continue;
                    ++notes;
                    const int start = (int) on->message.getTimeStamp(), end = (int) on->noteOffObject->message.getTimeStamp();
                    const int beat = start / casal::kExportPpqn;
                    CHECK (start % casal::kExportPpqn != 0 && end <= (beat + 1) * casal::kExportPpqn);
                }
                CHECK (notes > 0);
            }
}

// the notes come from the harmony. A factory style or song moves the Transpose lane by whole octaves only: any other interval is
// a fixed shift that ignores the chord and the key, and sounds like a chord of its own.
TEST (casal_factory_content_transpose_only_moves_octaves)
{
    const auto inOctaves = [] (const auto& lane)
    {
        for (int i = 0; i < casal::kMaxSteps; ++i)
            if ((lane[(size_t) i] - casal::laneNeutral (casal::Transpose)) % 12 != 0)
                return false;
        return true;
    };
    const auto& styles = casal::factoryStyles();
    for (int i = 0; i < styles.size(); ++i)
        for (const auto& figure : styles.items[(size_t) i].variants)
        {
            const bool ok = ! figure.set[casal::Transpose] || inOctaves (figure.steps[casal::Transpose]);
            if (! ok)
                std::fprintf (stderr, "style %s transposes off the harmony\n", styles.names.id[(size_t) i].c_str());
            CHECK (ok);
        }

    for (const auto& entry : casal::factorySongTemplates())
    {
        const auto song = casal::readSongFile (entry.text);
        CHECK (song.has_value());
        if (! song)
            continue;
        for (size_t track = 0; track < song->tracks.size(); ++track)
        {
            const auto bank = casal::instanceBank (*song, (int) track);
            for (int part = 0; part < casal::kPatterns; ++part)
            {
                const auto& s = bank.patterns[(size_t) part];
                const bool ok = ! s.laneOn[casal::Transpose] || inOctaves (s.steps[casal::Transpose]);
                if (! ok)
                    std::fprintf (stderr, "song %s track %d part %d transposes off the harmony\n", entry.id.c_str(), (int) track, part);
                CHECK (ok);
            }
        }
    }
}

// swing delays the odd steps of a track's own grid, so a swung 1/8 moves the offbeat a straight or swung 1/16 leaves in place.
// In a factory song only the finest grid of a part swings.
TEST (casal_factory_content_only_the_finest_grid_of_a_part_swings)
{
    for (const auto& entry : casal::factorySongTemplates())
    {
        const auto song = casal::readSongFile (entry.text);
        CHECK (song.has_value());
        if (! song)
            continue;
        for (int part = 0; part < casal::kPatterns; ++part)
        {
            if (song->partNames[(size_t) part].empty())
                continue;
            std::vector<casal::Snapshot> tracks;
            for (size_t k = 0; k < song->tracks.size(); ++k)
                tracks.push_back (casal::instanceBank (*song, (int) k).patterns[(size_t) part]);
            double finest = 0.0;
            for (const auto& t : tracks)
                finest = std::max (finest, casal::stepsPerBeat (t.rate));
            for (size_t k = 0; k < tracks.size(); ++k)
            {
                const bool ok = tracks[k].swing == 50 || casal::stepsPerBeat (tracks[k].rate) == finest;
                if (! ok)
                    std::fprintf (stderr, "song %s part %d track %s swings a coarser grid than another track\n", entry.id.c_str(), part + 1,
                                  song->tracks[k].name.c_str());
                CHECK (ok);
            }
        }
    }
}

