// pazo-midi's Trado half: loads a state or a song into a real TradoProcessor, without editor and without Link.

#include "PluginProcessor.h"

#include "Library.h"
#include "PatternState.h"
#include "SongFileImport.h"
#include "SongLibrary.h"
#include "SongMode.h"
#include "StyleParse.h"

#include "PazoMidiPlay.h"

namespace pazomidi
{
namespace
{
struct TradoAdapter
{
    using Processor = TradoProcessor;

    static Failure loadState (Processor& processor, const juce::File& file)
    {
        // Trado's state is the XML text itself, without JUCE's binary envelope: what a project holds.
        juce::MemoryBlock block;
        if (! file.loadFileAsData (block))
            return rejected ("cannot read " + file.getFullPathName());

        // setStateInformation ignores an invalid state without saying so: read it first into a spare pattern.
        auto spare = std::make_unique<trado::Pattern>();
        trado::drummer::DrummerState spareState;
        if (! trado::state::read (*spare, spareState, block.getData(), static_cast<int> (block.getSize())))
            return rejected ("not a valid Trado state: " + file.getFullPathName());

        processor.setStateInformation (block.getData(), static_cast<int> (block.getSize()));
        return {};
    }

    // As dropping the song on an instance, with Song mode on: what Pazo's state has, and without it only part 1 would play.
    static Failure loadSong (Processor& processor, const Request& request)
    {
        auto& pattern = processor.getPattern();

        if (request.kit != juce::File())
        {
            juce::MemoryBlock kit;
            if (! request.kit.loadFileAsData (kit) || ! trado::state::readKit (pattern, kit.getData(), static_cast<int> (kit.getSize())))
                return rejected ("not a valid kit: " + request.kit.getFullPathName());
        }

        if (request.song.getSize() > trado::songfile::kMaxSongFileBytes)
            return rejected ("the song file is too big");

        const auto parsed = trado::songfile::importSong (request.song.loadFileAsString().toStdString());
        if (! parsed.parsed || ! parsed.report.ok())
        {
            for (const auto& issue : parsed.report.issues)
                if (issue.severity == trado::style::Severity::error)
                    return rejected (juce::String::fromUTF8 ((issue.path + ": " + issue.message).c_str()));
            return rejected ("not a valid Trado song");
        }

        const auto plan = trado::drummer::batch::plan (parsed.value, trado::drummer::batch::rowsOf (pattern));
        trado::undo::SectionStacks stacks;
        if (! plan.ok() || ! trado::drummer::batch::write (plan, pattern, processor.getDrummerState(), stacks))
            return rejected (juce::String::fromUTF8 (plan.error.c_str()));

        pattern.setSongMode (true);
        return {};
    }

    static Failure load (Processor& processor, const Request& request)
    {
        return request.state != juce::File() ? loadState (processor, request.state) : loadSong (processor, request);
    }

    static bool songMode (Processor& p) { return p.getPattern().getSongMode(); }
    static int numParts (Processor& p) { return p.getPattern().getNumParts(); }
    static int activePart (Processor& p) { return p.getPattern().getSelectedPattern(); }
    static void selectPart (Processor& p, int slot) { p.getPattern().setSelectedPattern (slot); }
    static juce::String partName (Processor& p, int slot) { return juce::String::fromUTF8 (p.getPattern().getPatternName (slot).c_str()); }
    static int songBars (Processor& p, int slot, double beatsPerBar) { return trado::songmode::songBars (p.getPattern(), slot, beatsPerBar); }
    static int naturalBars (Processor& p, int slot, double beatsPerBar)
    {
        return songadvance::partBars (0, trado::songmode::naturalBeats (p.getPattern(), slot), beatsPerBar);
    }
    static void beforePlay (Processor&) {}
    static int playingPart (Processor& p) { return p.getPlayingPattern(); }
    static double switchPpq (Processor& p) { return p.getSwitchPpq(); }
    static juce::String trackName (Processor&) { return "Trado"; }
};
} // namespace

Failure renderTrado (const Request& request, Rendered& out) { return play<TradoAdapter> (request, out); }

// The check the Drummer's user folder gives a file (Library.cpp): the size limit, then the parser and validator of the plugin.
Failure checkStyleTrado (const juce::File& file, StyleInfo& out)
{
    if (file.getSize() > trado::style::kMaxStyleFileBytes)
        return rejected ("the style file is larger than " + juce::String (trado::style::kMaxStyleFileBytes / 1024) + " KiB");

    juce::MemoryBlock bytes;
    if (! file.loadFileAsData (bytes))
        return rejected ("cannot read " + file.getFullPathName());

    const auto parsed = trado::style::parseAndValidate (std::string (static_cast<const char*> (bytes.getData()), bytes.getSize()));
    const auto describe = [] (const trado::style::Issue& i)
    {
        return juce::String::fromUTF8 ((i.path.empty() ? i.message : i.path + ": " + i.message).c_str());
    };

    for (const auto& issue : parsed.report.issues)
        if (issue.severity == trado::style::Severity::error)
            return rejected (describe (issue));
    if (! parsed.parsed)
        return rejected ("not a Trado style");

    out.id = juce::String::fromUTF8 (parsed.style.id.c_str());
    out.name = juce::String::fromUTF8 (parsed.style.name.c_str());
    for (const auto& issue : parsed.report.issues)
        out.warnings.push_back (describe (issue));
    return {};
}
} // namespace pazomidi
