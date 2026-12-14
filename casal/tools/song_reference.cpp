// casal_song_reference: the MIDI every factory song of Casal plays, in a canonical text format, as a regression test.
//
//   casal_song_reference [--update-reference] <casal/tests/reference dir>
//
// For each factory song (the embedded casal/data/songs/**), each named part and each track: the file the plugin would export (exportMidi, the real engine
// with the track's slide settings; a whole number of bars, at least 8 and enough for the cycle of the part) read back as one line per event in
// <reference dir>/<category>/<id>.txt:
//
//   P<part, 2 digits> <track> N <note> <tick> <velocity> <duration in ticks>     a note (480 ticks per quarter, 120 bpm, from step 0)
//   P<part, 2 digits> <track> CC <controller> <tick> <value>                     a controller change
//   P<part, 2 digits> <track> PB <value> <tick>                                  a pitch bend
//
// The channel is not written: it is the destination (PLAN §1). Lines are sorted by part, track, tick and text. Without --update-reference it compares and prints,
// for the first differences, the song, part and track. Exit code: 0 identical, 1 different, 2 usage or I/O problem. Development only.
#include "CasalCycle.h"
#include "CasalExport.h"
#include "CasalSongTemplates.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>

namespace
{
struct Line
{
    int part = 0;
    std::string track;
    long long tick = 0;
    std::string rest;

    bool operator< (const Line& o) const { return std::tie (part, track, tick, rest) < std::tie (o.part, o.track, o.tick, o.rest); }

    std::string text() const
    {
        char buf[16];
        std::snprintf (buf, sizeof buf, "P%02d ", part + 1);
        return std::string (buf) + track + " " + rest;
    }
};

std::string safeName (std::string s)
{
    std::replace (s.begin(), s.end(), ' ', '_');
    return s;
}

bool renderSong (const casal::SongTemplate& t, std::vector<Line>& out, std::string& error)
{
    juce::String why;
    const auto song = casal::readSongFile (t.text, &why);
    if (! song)
    {
        error = "does not read: " + why.toStdString();
        return false;
    }
    for (size_t k = 0; k < song->tracks.size(); ++k)
    {
        const auto bank = casal::instanceBank (*song, (int) k);
        for (int i = 0; i < casal::kPatterns; ++i)
        {
            if (song->partNames[(size_t) i].empty())
                continue;
            casal::Pattern p;
            p.load (bank.patterns[(size_t) i]);
            const int bars = std::clamp ((int) std::ceil (casal::cycleBars (p.snapshot())), 8, 64);
            const auto midi = casal::exportMidi (p, song->library->shapes, bars, 4, 120.0, bank.bendRange, bank.slideMode, bank.portaTime);
            juce::MidiMessageSequence seq (*midi.getTrack (0)); // format 0: one track with the meta events and the notes
            seq.updateMatchedPairs();
            const auto name = safeName (song->tracks[k].name);
            for (int e = 0; e < seq.getNumEvents(); ++e)
            {
                const auto* ev = seq.getEventPointer (e);
                const auto& m = ev->message;
                const long long tick = std::llround (m.getTimeStamp());
                if (m.isNoteOn())
                {
                    const long long off = ev->noteOffObject != nullptr ? std::llround (ev->noteOffObject->message.getTimeStamp()) : tick;
                    out.push_back ({ i, name, tick, "N " + std::to_string (m.getNoteNumber()) + " " + std::to_string (tick) + " " + std::to_string (m.getVelocity()) + " " + std::to_string (off - tick) });
                }
                else if (m.isController())
                    out.push_back ({ i, name, tick, "CC " + std::to_string (m.getControllerNumber()) + " " + std::to_string (tick) + " " + std::to_string (m.getControllerValue()) });
                else if (m.isPitchWheel())
                    out.push_back ({ i, name, tick, "PB " + std::to_string (m.getPitchWheelValue()) + " " + std::to_string (tick) });
            }
        }
    }
    std::sort (out.begin(), out.end());
    return true;
}

std::vector<std::string> splitLines (const juce::String& text)
{
    std::vector<std::string> lines;
    for (const auto& l : juce::StringArray::fromLines (text))
        if (l.isNotEmpty())
            lines.push_back (l.toStdString());
    return lines;
}
} // namespace

int main (int argc, char** argv)
{
    bool update = false;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i)
    {
        if (std::string (argv[i]) == "--update-reference")
            update = true;
        else
            positional.push_back (argv[i]);
    }
    if (positional.size() != 1)
    {
        std::fprintf (stderr, "usage: %s [--update-reference] <casal/tests/reference dir>\n", argv[0]);
        return 2;
    }
    const juce::File referenceDir (positional[0]);
    int different = 0, done = 0;
    std::map<std::string, bool> expected;

    for (const auto& t : casal::factorySongTemplates())
    {
        const auto referenceFile = referenceDir.getChildFile (juce::String (t.category)).getChildFile (juce::String (t.id) + ".txt");
        expected[referenceFile.getFullPathName().toStdString()] = true;
        std::vector<Line> lines;
        std::string error;
        if (! renderSong (t, lines, error))
        {
            std::printf ("%s/%s: %s\n", t.category.c_str(), t.id.c_str(), error.c_str());
            ++different;
            continue;
        }
        std::string text;
        for (const auto& l : lines)
            text += l.text() + "\n";
        if (update)
        {
            if (! referenceFile.getParentDirectory().createDirectory().wasOk() || ! referenceFile.replaceWithText (text, false, false, "\n"))
            {
                std::fprintf (stderr, "cannot write %s\n", referenceFile.getFullPathName().toRawUTF8());
                return 2;
            }
            ++done;
            continue;
        }
        ++done;
        if (! referenceFile.existsAsFile())
        {
            std::printf ("%s/%s: no reference file\n", t.category.c_str(), t.id.c_str());
            ++different;
            continue;
        }
        const auto before = splitLines (referenceFile.loadFileAsString());
        std::vector<std::string> after;
        for (const auto& l : lines)
            after.push_back (l.text());
        if (before == after)
            continue;
        ++different;
        std::printf ("%s/%s: DIFFERENT (%zu events in the reference, %zu now)\n", t.category.c_str(), t.id.c_str(), before.size(), after.size());
        auto sb = before, sa = after;
        std::sort (sb.begin(), sb.end());
        std::sort (sa.begin(), sa.end());
        std::vector<std::string> onlyBefore, onlyAfter;
        std::set_difference (sb.begin(), sb.end(), sa.begin(), sa.end(), std::back_inserter (onlyBefore));
        std::set_difference (sa.begin(), sa.end(), sb.begin(), sb.end(), std::back_inserter (onlyAfter));
        for (size_t i = 0; i < std::min<size_t> (onlyBefore.size(), 6); ++i)
            std::printf ("    reference: %s\n", onlyBefore[i].c_str());
        for (size_t i = 0; i < std::min<size_t> (onlyAfter.size(), 6); ++i)
            std::printf ("    now:       %s\n", onlyAfter[i].c_str());
    }
    if (update)
    {
        std::printf ("reference written for %d songs in %s\n", done, referenceDir.getFullPathName().toRawUTF8());
        return different > 0 ? 1 : 0;
    }
    for (const auto& f : referenceDir.findChildFiles (juce::File::findFiles, true, "*.txt"))
        if (expected.find (f.getFullPathName().toStdString()) == expected.end())
        {
            std::printf ("%s: reference file without a song\n", f.getRelativePathFrom (referenceDir).toRawUTF8());
            ++different;
        }
    std::printf ("%d songs checked, %d different\n", done, different);
    return different > 0 ? 1 : 0;
}
