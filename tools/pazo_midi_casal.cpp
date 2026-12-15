// pazo-midi's Casal half: loads a state or one track of a song into a real CasalProcessor, without editor and
// without Link. Casal's processor lives in this translation unit: it and Trado's both define JUCE's createPluginFilter.

#define createPluginFilter createCasalPluginFilter
#include "AudioProcessors.h"
#include "CasalProcessor.cpp"
#include "CasalUserData.h"

#include "PazoMidiPlay.h"

namespace pazomidi
{
namespace
{
struct CasalAdapter
{
    using Processor = CasalProcessor;

    static Failure loadState (Processor& processor, const juce::File& file)
    {
        const auto xml = juce::parseXML (file.loadFileAsString());
        if (xml == nullptr)
            return rejected ("the state is not XML: " + file.getFullPathName());

        // setStateInformation ignores an invalid state without saying so: check it first, as loadState does.
        const auto custom = casal::stateLibraryText (xml.get());
        const auto library = custom.isEmpty() ? casal::factoryLibrary() : casal::buildLibrary (custom);
        if (library == nullptr || ! casal::readState (xml.get(), nullptr, &library->music))
            return rejected ("not a valid Casal state: " + file.getFullPathName());

        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block); // Casal's state travels in JUCE's binary envelope
        processor.setStateInformation (block.getData(), static_cast<int> (block.getSize()));
        return {};
    }

    // As dropping the song on an instance that takes `--track`, with Song mode on (as Pazo's state has it).
    static Failure loadSong (Processor& processor, const Request& request)
    {
        if (request.song.getSize() > 4 * 1024 * 1024)
            return rejected ("the song file is too big");

        juce::String why;
        const auto song = casal::readSongFile (request.song.loadFileAsString(), &why);
        if (! song || song->tracks.empty())
            return rejected (why.isEmpty() ? juce::String ("not a valid Casal song") : why);

        int track = 0;
        if (request.track.isNotEmpty())
        {
            track = song->trackIndex (request.track.toStdString());
            if (track < 0 && request.track.containsOnly ("0123456789"))
                track = request.track.getIntValue() - 1;
            if (track < 0 || track >= static_cast<int> (song->tracks.size()))
                return rejected ("the song has no track " + request.track);
        }

        processor.applySong (*song, track, request.song);
        processor.getBank().setSongMode (true);
        return {};
    }

    static Failure load (Processor& processor, const Request& request)
    {
        return request.state != juce::File() ? loadState (processor, request.state) : loadSong (processor, request);
    }

    static bool songMode (Processor& p) { return p.getBank().getSongMode(); }
    static int numParts (Processor& p) { return casal::link::partCount (p.getBank()); }
    static int activePart (Processor& p) { return p.getBank().getActive(); }
    static void selectPart (Processor& p, int slot) { p.getBank().setActive (slot); }
    static juce::String partName (Processor& p, int slot) { return juce::String::fromUTF8 (p.getBank().partName (slot).c_str()); }
    static int songBars (Processor& p, int slot, double beatsPerBar) { return casal::songBars (p.getBank(), slot, beatsPerBar); }
    static int naturalBars (Processor& p, int slot, double beatsPerBar)
    {
        return songadvance::partBars (0, casal::naturalBeats (p.getBank().slot (slot)), beatsPerBar);
    }
    static void beforePlay (Processor& p) { p.followSongMode(); } // the timer's part count, which Song mode reads
    static int playingPart (Processor& p) { return p.getBank().getActive(); }
    static double switchPpq (Processor& p) { return p.getSwitchPpq(); }
    static juce::String trackName (Processor& p)
    {
        const auto name = juce::String::fromUTF8 (p.getBank().getSongLink().track.c_str());
        return name.isEmpty() ? juce::String ("Casal") : name;
    }
};
} // namespace

Failure renderCasal (const Request& request, Rendered& out) { return play<CasalAdapter> (request, out); }

// What the user-data loader does with a file of the `styles` table (CasalUserData.h load), against the factory tables: one entry per file.
// A style that names a voicing, strum or passing chord by an id only the user's own folder has is rejected here; one written for sharing carries them inside.
Failure checkStyleCasal (const juce::File& file, StyleInfo& out)
{
    if (file.getSize() > casal::userdata::kMaxFileBytes)
        return rejected ("the style file is bigger than " + juce::String (casal::userdata::kMaxFileBytes / 1024) + " KB");

    auto entry = juce::JSON::parse (file);
    auto* object = entry.getDynamicObject();
    if (object == nullptr)
        return rejected ("not a JSON object (one style per file)");

    const auto id = entry.getProperty ("id", {}).toString();
    if (id.isEmpty())
        return rejected ("the entry has no id");
    object->setProperty ("category", "custom");

    if (const auto why = casal::userdata::checkEntry (5, entry, *casal::factoryLibrary()); why.isNotEmpty())
        return rejected (why);

    out.id = id;
    out.name = entry.getProperty ("name", {}).toString();
    return {}; // Casal's parsers report errors only
}
} // namespace pazomidi
