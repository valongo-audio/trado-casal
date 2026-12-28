// pazo-midi: the MIDI of a Trado or Casal song without a DAW, for Pazo. The real processor plays it.
// stdout: one JSON object; stderr: for people. Exit: 0 ok, 1 input rejected, 2 usage, 3 output I/O, 4 render failure.

#include "PazoMidi.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <map>
#include <set>

#ifndef PAZO_MIDI_VERSION
 #define PAZO_MIDI_VERSION "unknown"
#endif

namespace
{
using namespace pazomidi;

const char* const kUsage =
    "usage: pazo-midi render (--state FILE | --song FILE [--kit FILE] [--track NAME|N]) --out FILE.mid\n"
    "                        [--bpm 120] [--time-sig 4/4] [--bars N] [--events-json FILE] [--plugin trado|casal]\n"
    "       pazo-midi info (--state FILE | --song FILE ...) [--time-sig 4/4]\n"
    "       pazo-midi info --style FILE [--plugin trado|casal]   (the plugin's own check of a standalone style; plays nothing)\n"
    "       pazo-midi --version\n";

juce::var object (std::initializer_list<std::pair<const char*, juce::var>> members)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [key, value] : members)
        o->setProperty (key, value);
    return juce::var (o);
}

void print (const juce::var& json)
{
    std::fputs ((juce::JSON::toString (json, true) + "\n").toRawUTF8(), stdout);
}

int fail (const Failure& f)
{
    print (object ({ { "status", "error" }, { "code", f.code }, { "message", f.message } }));
    std::fputs (("pazo-midi: " + f.message + "\n").toRawUTF8(), stderr);
    if (f.exit == exitUsage)
        std::fputs (kUsage, stderr);
    return f.exit;
}

Failure usage (const juce::String& message) { return { exitUsage, "usage", message }; }

juce::File fileFor (const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile (path); }

struct Command
{
    Request request;
    juce::File out, eventsJson;
    bool render = false;
};

Failure parse (const juce::StringArray& args, Command& command)
{
    command.render = args[0] == "render";
    if (! command.render && args[0] != "info")
        return usage ("unknown command " + args[0]);

    auto& r = command.request;
    std::set<juce::String> seen;

    for (int i = 1; i < args.size(); i += 2)
    {
        const auto& name = args[i];
        const bool renderOnly = name == "--out" || name == "--bpm" || name == "--bars" || name == "--events-json";
        const bool known = renderOnly || name == "--state" || name == "--song" || name == "--style" || name == "--kit" || name == "--track"
                        || name == "--time-sig" || name == "--plugin";

        const bool infoOnly = name == "--style";

        if (! known || (renderOnly && ! command.render) || (infoOnly && command.render))
            return usage ("unknown option " + name);
        if (i + 1 >= args.size())
            return usage (name + " needs a value");
        if (! seen.insert (name).second)
            return usage (name + " given twice");

        const auto& value = args[i + 1];

        if (name == "--state")            r.state = fileFor (value);
        else if (name == "--song")        r.song = fileFor (value);
        else if (name == "--style")       r.style = fileFor (value);
        else if (name == "--kit")         r.kit = fileFor (value);
        else if (name == "--track")       r.track = value;
        else if (name == "--out")         command.out = fileFor (value);
        else if (name == "--events-json") command.eventsJson = fileFor (value);
        else if (name == "--plugin")
        {
            if (value != "trado" && value != "casal")
                return usage ("--plugin is trado or casal");
            r.plugin = value;
        }
        else if (name == "--bpm")
        {
            r.bpm = value.containsOnly ("0123456789.") ? value.getDoubleValue() : 0.0;
            if (! (r.bpm >= 20.0 && r.bpm <= 999.0))
                return usage ("--bpm is a number from 20 to 999");
        }
        else if (name == "--bars")
        {
            r.bars = value.containsOnly ("0123456789") && value.length() <= 4 ? value.getIntValue() : 0;
            if (r.bars < 1)
                return usage ("--bars is a number from 1 to 9999");
        }
        else if (name == "--time-sig")
        {
            const auto num = value.upToFirstOccurrenceOf ("/", false, false), den = value.fromFirstOccurrenceOf ("/", false, false);
            r.timeSigNum = num.containsOnly ("0123456789") ? num.getIntValue() : 0;
            r.timeSigDen = den.containsOnly ("0123456789") ? den.getIntValue() : 0;
            const int d = r.timeSigDen;
            if (r.timeSigNum < 1 || r.timeSigNum > 32 || (d != 1 && d != 2 && d != 4 && d != 8 && d != 16))
                return usage ("--time-sig is N/D, for example 4/4 or 7/8");
        }
    }

    const bool state = r.state != juce::File(), song = r.song != juce::File(), style = r.style != juce::File();
    if (style)
    {
        if (state || song || r.kit != juce::File() || r.track.isNotEmpty() || seen.count ("--time-sig") > 0)
            return usage ("--style stands alone: it takes only --plugin");
        return {};
    }
    if (state == song)
        return usage ("give --state, --song or (info) --style");
    if (state && (r.kit != juce::File() || r.track.isNotEmpty()))
        return usage ("--kit and --track go with --song");
    if (command.render && command.out == juce::File())
        return usage ("render needs --out");
    return {};
}

// The plugin, from --plugin, the state's root tag or the song's extension.
Failure resolvePlugin (Request& r)
{
    const auto input = r.state != juce::File() ? r.state : r.song;
    if (! input.existsAsFile())
        return rejected ("no such file: " + input.getFullPathName());

    if (r.plugin.isEmpty() && r.state != juce::File())
    {
        const auto xml = juce::parseXML (input.loadFileAsString());
        if (xml != nullptr)
            r.plugin = xml->getTagName().startsWith ("TRADO") ? "trado" : xml->getTagName().startsWith ("CASAL") ? "casal" : "";
    }
    else if (r.plugin.isEmpty())
        r.plugin = input.hasFileExtension ("tradosong;song") ? "trado" : input.hasFileExtension ("casalsong") ? "casal" : "";

    if (r.plugin.isEmpty())
        return rejected ("cannot tell the plugin of " + input.getFileName() + " (use --plugin)");
    if (r.plugin == "trado" && r.track.isNotEmpty())
        return usage ("--track is Casal's");
    if (r.plugin == "casal" && r.kit != juce::File())
        return usage ("--kit is Trado's");
    return {};
}

// A standalone style: the plugin from --plugin, else from the file (a Trado style has `type`, `schema` or `anchor`; a Casal one has `lanes`).
Failure resolveStylePlugin (Request& r)
{
    if (! r.style.existsAsFile())
        return rejected ("no such file: " + r.style.getFullPathName());
    if (r.plugin.isNotEmpty())
        return {};

    const auto parsed = juce::JSON::parse (r.style);
    if (parsed.hasProperty ("type") || parsed.hasProperty ("schema") || parsed.hasProperty ("anchor"))
        r.plugin = "trado";
    else if (parsed.hasProperty ("lanes"))
        r.plugin = "casal";
    else
        return rejected ("cannot tell the plugin of " + r.style.getFileName() + " (use --plugin)");
    return {};
}

int runStyle (const Command& command)
{
    auto request = command.request;
    if (auto failure = resolveStylePlugin (request))
        return fail (failure);

    StyleInfo info;
    if (auto failure = request.plugin == "trado" ? checkStyleTrado (request.style, info) : checkStyleCasal (request.style, info))
        return fail (failure);

    juce::Array<juce::var> warnings;
    for (const auto& w : info.warnings)
        warnings.add (w);
    print (object ({ { "status", "ok" }, { "plugin", request.plugin }, { "kind", "style" }, { "id", info.id }, { "name", info.name },
                     { "warnings", warnings } }));
    return exitOk;
}

Failure render (const Request& r, Rendered& out)
{
    return r.plugin == "trado" ? renderTrado (r, out) : renderCasal (r, out);
}

// SMF format 0: track name, tempo, time signature, a marker per part and the events as they came, in emission order.
juce::MidiFile toMidiFile (const Rendered& r, const Request& request, int& channelEvents, std::set<int>& channels)
{
    const double samplesPerQuarter = kSampleRate * 60.0 / request.bpm;
    const auto tickOf = [samplesPerQuarter] (std::int64_t sample)
    {
        return static_cast<std::int64_t> (std::llround (static_cast<double> (sample) / samplesPerQuarter * kTicksPerQuarter));
    };
    const auto end = tickOf (r.lengthSamples);

    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, r.trackName), 0.0);
    track.addEvent (juce::MidiMessage::tempoMetaEvent (static_cast<int> (std::lround (60000000.0 / request.bpm))), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (request.timeSigNum, request.timeSigDen), 0.0);

    size_t marker = 0;
    const auto addMarkersUpTo = [&] (std::int64_t tick)
    {
        for (; marker < r.markers.size() && tickOf (r.markers[marker].sample) <= tick; ++marker)
            if (tickOf (r.markers[marker].sample) < end)
                track.addEvent (juce::MidiMessage::textMetaEvent (6, r.markers[marker].name),
                                static_cast<double> (tickOf (r.markers[marker].sample)));
    };

    std::map<int, int> dropped; // channel * 128 + note of the notes left out, whose note-off is left out too
    std::map<int, std::int64_t> startedAt; // tick of the note-on that sounds, by the same key
    channelEvents = 0;

    for (const auto& e : r.events)
    {
        const juce::MidiMessage message (e.bytes.data(), static_cast<int> (e.bytes.size()), 0.0);
        auto tick = std::min (tickOf (e.sample), end);
        const int key = message.getChannel() * 128 + (message.isNoteOnOrOff() ? message.getNoteNumber() : 0);

        // What the playing blocks emit on the very end belongs to the next lap, not to this render.
        if (! e.stopped && tick >= end && ! message.isNoteOff())
        {
            if (message.isNoteOn())
                ++dropped[key];
            continue;
        }
        if (message.isNoteOff() && dropped[key] > 0 && tick >= end)
        {
            --dropped[key];
            continue;
        }

        // A note shorter than a tick keeps one: on the same tick a reader puts the note-off first and the note hangs.
        if (message.isNoteOn())
            startedAt[key] = tick;
        else if (message.isNoteOff())
            if (const auto on = startedAt.find (key); on != startedAt.end())
            {
                tick = std::max (tick, on->second + 1);
                startedAt.erase (on);
            }

        addMarkersUpTo (tick);
        track.addEvent (message, static_cast<double> (tick));
        ++channelEvents;
        if (message.getChannel() > 0)
            channels.insert (message.getChannel());
    }

    addMarkersUpTo (end);
    track.addEvent (juce::MidiMessage::endOfTrack(), static_cast<double> (end));

    juce::MidiFile file;
    file.setTicksPerQuarterNote (kTicksPerQuarter);
    file.addTrack (track);
    return file;
}

juce::var partsJson (const Rendered& r)
{
    juce::Array<juce::var> parts;
    for (const auto& p : r.parts)
        parts.add (object ({ { "index", p.index }, { "name", p.name }, { "bars", p.bars } }));
    return parts;
}

// replaceWithData writes a temporary file next to the target and renames it over.
bool writeAtomically (const juce::File& file, const void* data, size_t size)
{
    return ! file.isDirectory() && file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData (data, size);
}

int run (const Command& command)
{
    auto request = command.request;
    if (auto failure = resolvePlugin (request))
        return fail (failure);

    Rendered rendered;
    if (auto failure = render (request, rendered))
        return fail (failure);

    int events = 0;
    std::set<int> channels;
    const auto midi = toMidiFile (rendered, request, events, channels);

    if (! command.render)
    {
        juce::Array<juce::var> used;
        for (int c : channels)
            used.add (c);
        print (object ({ { "status", "ok" }, { "plugin", request.plugin }, { "parts", partsJson (rendered) },
                         { "total_bars", rendered.bars }, { "channels", used } }));
        return exitOk;
    }

    juce::MemoryOutputStream smf;
    if (! midi.writeTo (smf, 0))
        return fail ({ exitRender, "render", "could not serialise the MIDI file" });
    if (! writeAtomically (command.out, smf.getData(), smf.getDataSize()))
        return fail ({ exitIo, "io", "cannot write " + command.out.getFullPathName() });

    if (command.eventsJson != juce::File())
    {
        juce::Array<juce::var> raw;
        for (const auto& e : rendered.events)
        {
            juce::Array<juce::var> bytes;
            for (auto b : e.bytes)
                bytes.add (static_cast<int> (b));
            raw.add (object ({ { "sample", static_cast<juce::int64> (e.sample) }, { "bytes", bytes } }));
        }
        const auto text = juce::JSON::toString (juce::var (raw), true);
        if (! writeAtomically (command.eventsJson, text.toRawUTF8(), text.getNumBytesAsUTF8()))
            return fail ({ exitIo, "io", "cannot write " + command.eventsJson.getFullPathName() });
    }

    print (object ({ { "status", "ok" }, { "out", command.out.getFullPathName() }, { "bars", rendered.bars },
                     { "duration_s", static_cast<double> (rendered.lengthSamples) / kSampleRate }, { "events", events },
                     { "parts", partsJson (rendered) } }));
    return exitOk;
}
} // namespace

// On Windows a narrow argv is in the ANSI code page: wmain keeps the accented paths.
#if defined(_WIN32)
int wmain (int argc, wchar_t** argv)
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String (argv[i]));
#else
int main (int argc, char** argv)
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
#endif

    if (args.size() == 1 && args[0] == "--version")
    {
        print (object ({ { "name", "pazo-midi" }, { "contract", kContract }, { "version", PAZO_MIDI_VERSION } }));
        return exitOk;
    }
    if (args.isEmpty())
        return fail (usage ("no command"));

    Command command;
    if (auto failure = parse (args, command))
        return fail (failure);

    try
    {
        const juce::ScopedJuceInitialiser_GUI messageManager; // juce_events only: the processors have timers
        return command.request.style != juce::File() ? runStyle (command) : run (command);
    }
    catch (const std::exception& e)
    {
        return fail ({ exitRender, "render", e.what() });
    }
}
