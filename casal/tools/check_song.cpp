// Development tool (never part of a plugin): reads the song a chat returned the way Casal's "Import song from clipboard" does (importSong) and
// prints what it would play, so a person can judge whether the music matches the request: for each part, its key and chords; for each track and
// part, the rate, the lane lengths, the voice and the notes the engine really emits over the first bars.
//   cmake --build build --target casal_check_song && build/casal/casal_check_song reply.json [more.json ...]
// A file may be the raw JSON or the whole reply (text around it, a ```json block): the importer finds the song.
#include "CasalExport.h"
#include "CasalImport.h"
#include "CasalMusicData.h"
#include "CasalCycle.h"
#include "CasalSpelling.h"

#include <algorithm>
#include <set>

namespace
{
std::string noteName (int n) { return std::string (casal::noteNameBase (n)) + std::to_string (casal::noteOctave (n)); }

const char* laneName (int l)
{
    static const char* const names[casal::kLanes] = { "gate", "pitchA", "probAB", "pitchB", "hold", "slide", "length", "ratchet", "chance", "octave",
                                                      "transpose", "velocity", "offset", "bend", "cc1", "cc2", "cc3" };
    return l >= 0 && l < casal::kLanes ? names[l] : "?";
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: casal_check_song reply.json [more.json ...]\n");
        return 2;
    }
    int failed = 0;
    for (int a = 1; a < argc; ++a)
    {
        const juce::File file (argv[a]);
        std::printf ("\n==================== %s\n", file.getFileName().toRawUTF8());
        juce::String error;
        const auto song = casal::importSong (file.loadFileAsString(), &error);
        if (! song)
        {
            std::printf ("NOT IMPORTED: %s\n", error.toRawUTF8());
            ++failed;
            continue;
        }
        const auto info = casal::songInfoOf (song->root);
        std::printf ("IMPORTED: \"%s\" (%s)  use=%s  energy=%d  bpm=%d\n  %s\n", info.name.c_str(), info.tags.empty() ? "no tags" : info.tags[0].c_str(),
                     info.use.c_str(), info.energy, info.bpm, info.description.c_str());
        std::printf ("tracks:");
        for (const auto& t : song->tracks)
            std::printf (" %s%s", t.name.c_str(), t.ownHarmony ? "(own harmony)" : "");
        std::printf ("\n");

        const auto& table = song->library->qualities;
        std::vector<std::string> lint;
        if (info.name.empty())
            lint.push_back ("the song has no `name`");
        if (info.description.empty() || info.tags.empty() || info.bpm == 0)
            lint.push_back ("`description`, `tags` or `bpm` missing");
        std::vector<size_t> partSignature;
        std::vector<double> chordMedianBeats; // the median note length of every Chords part, in beats // a hash of what every track plays in a part, to find parts that are the same
        std::vector<int> partIndex;
        for (int i = 0; i < casal::kPatterns; ++i)
        {
            if (song->partNames[(size_t) i].empty())
                continue;
            std::printf ("\n--- part %d \"%s\"\n", i + 1, song->partNames[(size_t) i].c_str());
            struct Played { std::string name; bool chords; std::vector<int> notes; double onsetShare = 0; double medianBeats = 0; };
            std::vector<Played> played;
            size_t signature = 1469598103934665603ull;
            for (size_t t = 0; t < song->tracks.size(); ++t)
            {
                const auto bank = casal::instanceBank (*song, (int) t);
                casal::Pattern p;
                auto heard = bank.patterns[(size_t) i];
                bank.voiceLock.applyTo (heard);
                p.load (heard);
                std::printf ("  [%s] key %s %s | rate %s | %s", song->tracks[t].name.c_str(), casal::tonicName (p.getRoot(), p.getMode()), casal::scaleDef (p.getMode()).name,
                             casal::preset::kRates[p.getRate()], p.getVoiceMode() == casal::VoiceChord ? "chords" : "single notes");
                if (t == 0 || song->tracks[t].ownHarmony)
                {
                    std::printf ("\n     chords:");
                    for (int c = 0; c < p.chordLength(); ++c)
                        std::printf (" %s%s", casal::chordLabel (table, p.getRoot(), p.getMode(), p.chordDegree (c), p.chordQuality (c), p.getHarmonize(), p.getShape(),
                                                                  casal::prefersFlats (p.getRoot(), p.getMode())).name.c_str(),
                                     p.chordSteps (c) > 0 ? ("(" + std::to_string (p.chordSteps (c)) + ")").c_str() : "");
                    std::printf ("  stepsPerChord=%d", p.stepsPerChord());
                }
                std::printf ("\n     lanes:");
                for (int l = 0; l < casal::kLanes; ++l)
                    if (p.laneOn (l))
                        std::printf (" %s=%d", laneName (l), p.length (l));
                if (p.getVoiceMode() == casal::VoiceChord)
                    std::printf ("  voicing#%d strum#%d reg %s-%s leading=%d", p.getVoicing(), p.getStrum(), noteName (p.getRegisterLow()).c_str(),
                                 noteName (p.getRegisterHigh()).c_str(), p.getVoiceLeading() ? 1 : 0);

                // what the engine really plays: 8 bars from step 0 at 120 bpm
                const auto midi = casal::exportMidi (p, song->library->shapes, 8, 4, 120.0);
                const auto* seq = midi.getTrack (0);
                int on = 0, lo = 127, hi = 0;
                std::vector<int> allNotes;
                std::vector<std::pair<double, int>> onsets; // (time in beats, note) of every note on
                std::vector<double> lengths;                // each note's length in beats
                std::vector<std::pair<double, double>> noteLength; // (onset, length) in beats, to measure legato
                std::vector<int> velocities;
                std::vector<std::pair<double, int>> first;
                std::set<int> pitchClasses;
                for (int k = 0; k < seq->getNumEvents(); ++k)
                {
                    const auto& m = seq->getEventPointer (k)->message;
                    if (! m.isNoteOn())
                        continue;
                    ++on;
                    allNotes.push_back (m.getNoteNumber());
                    velocities.push_back ((int) m.getVelocity());
                    onsets.push_back ({ m.getTimeStamp() / casal::kExportPpqn, m.getNoteNumber() });
                    for (int j = k + 1; j < seq->getNumEvents(); ++j) // the matching note off
                    {
                        const auto& off = seq->getEventPointer (j)->message;
                        if (off.isNoteOff() && off.getNoteNumber() == m.getNoteNumber())
                        {
                            lengths.push_back ((off.getTimeStamp() - m.getTimeStamp()) / casal::kExportPpqn);
                            noteLength.push_back ({ m.getTimeStamp() / casal::kExportPpqn, lengths.back() });
                            break;
                        }
                    }
                    signature = (signature ^ (size_t) (m.getNoteNumber() * 1000 + (int) (m.getTimeStamp() / 60))) * 1099511628211ull;
                    lo = std::min (lo, m.getNoteNumber());
                    hi = std::max (hi, m.getNoteNumber());
                    pitchClasses.insert (m.getNoteNumber() % 12);
                    if (first.size() < 24)
                        first.push_back ({ m.getTimeStamp() / casal::kExportPpqn, m.getNoteNumber() });
                }
                std::printf ("\n     plays: %d notes in 8 bars", on);
                if (on > 0)
                {
                    std::printf (", range %s-%s, pitch classes:", noteName (lo).c_str(), noteName (hi).c_str());
                    for (int pc : pitchClasses)
                        std::printf (" %s", casal::pitchClassName (pc, casal::prefersFlats (p.getRoot(), p.getMode())));
                    {
                        // velocity spread, and legato: the length of a note over the gap to the next moment that plays (a real bass line is 0.8 to 1.0)
                        double mean = 0, var = 0;
                        for (int v : velocities)
                            mean += v;
                        mean /= (double) velocities.size();
                        for (int v : velocities)
                            var += (v - mean) * (v - mean);
                        std::vector<double> ratios;
                        for (const auto& nl : noteLength)
                        {
                            double next = -1;
                            for (const auto& o : onsets)
                                if (o.first > nl.first + 0.02 && (next < 0 || o.first < next))
                                    next = o.first;
                            if (next > 0)
                                ratios.push_back (nl.second / (next - nl.first));
                        }
                        std::sort (ratios.begin(), ratios.end());
                        std::printf ("\n     velocity %d-%d mean %.0f std %.1f | legato %.2f", *std::min_element (velocities.begin(), velocities.end()),
                                     *std::max_element (velocities.begin(), velocities.end()), mean, std::sqrt (var / (double) velocities.size()),
                                     ratios.empty() ? 0.0 : ratios[ratios.size() / 2]);
                    }
                    std::printf ("\n     first notes (beat:note):");
                    for (const auto& n : first)
                        std::printf (" %.2f:%s", n.first, noteName (n.second).c_str());
                }
                else
                    std::printf (" -- SILENT");
                std::printf ("\n     cycle: %.1f bars\n", casal::cycleBars (p.snapshot()));
                // how much of the line is whole chords: the share of the moments it plays (notes within a strum count as one) with three or more notes
                int moments = 0, fat = 0;
                for (size_t a = 0; a < onsets.size();)
                {
                    size_t b = a;
                    while (b < onsets.size() && onsets[b].first - onsets[a].first < 0.2)
                        ++b;
                    ++moments;
                    fat += (b - a) >= 3;
                    a = b;
                }
                std::sort (lengths.begin(), lengths.end());
                played.push_back ({ song->tracks[t].name, p.getVoiceMode() == casal::VoiceChord, allNotes, moments > 0 ? (double) fat / moments : 0.0,
                                    lengths.empty() ? 0.0 : lengths[lengths.size() / 2] });
            }

            // What a listener would find wrong in this part (a rule of thumb, not a verdict).
            const std::string where = "part " + std::to_string (i + 1) + " \"" + song->partNames[(size_t) i] + "\": ";
            const auto median = [] (std::vector<int> v) { std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
            const Played* chordTrack = nullptr;
            for (const auto& pl : played)
                if (pl.chords && ! pl.notes.empty())
                    chordTrack = &pl;
            for (const auto& pl : played)
            {
                if (pl.notes.empty())
                {
                    lint.push_back (where + "track \"" + pl.name + "\" is silent");
                    continue;
                }
                const auto lower = [] (std::string n) { for (auto& c : n) c = (char) std::tolower ((unsigned char) c); return n; };
                // A "Chords" track plays whole chords (a riff or an arpeggio of single notes goes in a track of its own).
                if (lower (pl.name) == "chords" && pl.onsetShare < 0.6)
                    lint.push_back (where + "\"" + pl.name + "\" plays whole chords (3 or more notes) on only " + std::to_string ((int) std::lround (pl.onsetShare * 100))
                                    + "% of its moments: a Chords track plays chords; put a riff or an arpeggio in a track named for it");
                // A bass stays low: up to MIDI 67 (G3 in Casal's names; C3 = 60): a synth bass sits higher than a bass guitar (28 to 48), and a bass that goes up there is still a bass.
                if (lower (pl.name).find ("bass") != std::string::npos)
                {
                    const int bassHi = *std::max_element (pl.notes.begin(), pl.notes.end()), bassLo = *std::min_element (pl.notes.begin(), pl.notes.end());
                    if (bassHi > 67)
                        lint.push_back (where + "\"" + pl.name + "\" reaches " + noteName (bassHi) + ": too high for a bass (keep it at or below " + noteName (67) + ")");
                    if (bassLo < 24)
                        lint.push_back (where + "\"" + pl.name + "\" goes down to " + noteName (bassLo) + ": below what a bass plays (" + noteName (24) + ")");
                }
                if (chordTrack == nullptr || pl.chords)
                    continue;
                const int lo = *std::min_element (pl.notes.begin(), pl.notes.end()), hi = *std::max_element (pl.notes.begin(), pl.notes.end());
                const int chordLo = *std::min_element (chordTrack->notes.begin(), chordTrack->notes.end());
                const int chordHi = *std::max_element (chordTrack->notes.begin(), chordTrack->notes.end());
                if (median (pl.notes) < median (chordTrack->notes) && hi > chordLo + 12) // an overlap of less than an octave with the bottom of the chords is ordinary
                    lint.push_back (where + "\"" + pl.name + "\" is a low line but reaches " + noteName (hi) + ", inside the chords (they start at " + noteName (chordLo) + ")");
                if (median (pl.notes) >= median (chordTrack->notes) && lo < chordHi - 12)
                    lint.push_back (where + "\"" + pl.name + "\" is a high line but dips to " + noteName (lo) + ", inside the chords (they reach " + noteName (chordHi) + ")");
            }
            partSignature.push_back (signature);
            partIndex.push_back (i);
        }

        for (size_t x = 0; x < partSignature.size(); ++x)
            for (size_t y = x + 1; y < partSignature.size(); ++y)
                if (partSignature[x] == partSignature[y])
                    lint.push_back ("parts " + std::to_string (partIndex[x] + 1) + " and " + std::to_string (partIndex[y] + 1) + " play exactly the same notes");
        std::printf ("\nLINT: %s\n", lint.empty() ? "clean" : (std::to_string (lint.size()) + " warning(s)").c_str());
        for (const auto& w : lint)
            std::printf ("  - %s\n", w.c_str());
    }
    return failed == 0 ? 0 : 1;
}
