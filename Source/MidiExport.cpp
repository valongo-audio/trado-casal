#include "MidiExport.h"

#include "PatternState.h"
#include "SongMode.h"

#include <algorithm>
#include <cmath>

namespace trado::midiexport
{

juce::MidiFile build (const trado::offline::Result& result, const FileOptions& options)
{
    const int channel = std::min (std::max (options.channel, 1), 16);
    const double bpm = std::isfinite (options.bpm) ? std::min (std::max (options.bpm, 20.0), 400.0) : 120.0;
    const int ticks = std::min (std::max (options.ticksPerQuarter, 24), 9600);

    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, options.trackName), 0.0);
    track.addEvent (juce::MidiMessage::tempoMetaEvent (static_cast<int> (std::lround (60000000.0 / bpm))), 0.0);

    const bool wholeBeats = options.beatsPerBar >= 1.0 && options.beatsPerBar <= 32.0 && std::abs (options.beatsPerBar - std::round (options.beatsPerBar)) < 1.0e-9;
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (wholeBeats ? static_cast<int> (std::lround (options.beatsPerBar)) : 4, 4), 0.0);

    double last = static_cast<double> (result.lengthTicks);

    for (const auto& n : result.notes)
    {
        const auto note = static_cast<juce::uint8> (std::min (std::max (n.note, 0), 127));
        const auto velocity = static_cast<juce::uint8> (std::min (std::max (n.velocity, 1), 127));
        const int own = n.voice >= 0 && n.voice < kMaxRows ? options.voiceChannels[static_cast<std::size_t> (n.voice)] : 0;
        const int ch = own >= 1 && own <= 16 ? own : channel;
        track.addEvent (juce::MidiMessage::noteOn (ch, note, velocity), static_cast<double> (n.tickOn));
        track.addEvent (juce::MidiMessage::noteOff (ch, note, juce::uint8 (0)), static_cast<double> (n.tickOff));
        last = std::max (last, static_cast<double> (n.tickOff));
    }

    track.addEvent (juce::MidiMessage::endOfTrack(), last);
    track.sort(); // stable by time; a noteOff goes before a noteOn on the same tick
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticks);
    file.addTrack (track);
    return file;
}

bool write (const trado::offline::Result& result, const FileOptions& options, const juce::File& file)
{
    if (file == juce::File() || file.isDirectory())
        return false;

    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;

    const auto midi = build (result, options);
    juce::TemporaryFile temporary (file);
    bool ok = false;

    {
        juce::FileOutputStream stream (temporary.getFile());

        if (stream.openedOk())
        {
            stream.setPosition (0);
            stream.truncate();
            ok = midi.writeTo (stream, 0);
            stream.flush();
        }
    }

    return ok && temporary.overwriteTargetFileWithTemporary();
}


namespace
{
double clampBeatsPerBar (double beatsPerBar) noexcept
{
    return std::isfinite (beatsPerBar) && beatsPerBar >= 1.0 && beatsPerBar <= 32.0 ? beatsPerBar : 4.0;
}

int resolvedPartBars (const trado::Pattern& pattern, int slot, int barsPerPart, double beatsPerBar) noexcept
{
    return barsPerPart > 0 ? std::min (std::max (barsPerPart, 1), 64) : trado::songmode::songBars (pattern, slot, beatsPerBar);
}

juce::String songPrefix (const juce::String& songName)
{
    const auto trimmed = songName.trim();
    return trimmed.isEmpty() ? juce::String ("Trado") : trimmed;
}
} // namespace

juce::String partFileStem (const juce::String& songName, int slot, const std::string& name, int bars)
{
    const auto label = juce::String::fromUTF8 (name.c_str()).trim();
    const auto number = juce::String (slot + 1).paddedLeft ('0', 2);
    const int safeBars = std::max (bars, 1);
    const juce::String stem = songPrefix (songName) + " - " + number + (label.isEmpty() ? juce::String() : " " + label)
                            + " (" + juce::String (safeBars) + "b)";
    return juce::File::createLegalFileName (stem);
}

juce::String songFileStem (const juce::String& songName, int totalBars)
{
    const int safeBars = std::max (totalBars, 1);
    return juce::File::createLegalFileName (songPrefix (songName) + " - Drums (" + juce::String (safeBars) + "b)");
}

int totalSongBars (const trado::Pattern& pattern, int barsPerPart, double beatsPerBar)
{
    const double safeBeats = clampBeatsPerBar (beatsPerBar);
    const int numParts = std::min (std::max (pattern.getNumParts(), 1), kNumPatterns);
    int total = 0;

    for (int slot = 0; slot < numParts; ++slot)
        total += resolvedPartBars (pattern, slot, barsPerPart, safeBeats);

    return total;
}

int writeAllParts (const trado::Pattern& pattern, int barsPerPart, double bpm, const juce::File& dir, bool includeMuted,
                   double beatsPerBar, const juce::String& songName)
{
    if (! dir.createDirectory())
        return 0;

    const double safeBeats = clampBeatsPerBar (beatsPerBar);

    // The pattern is rendered through its real scheduler, which follows the selected part: that is changed on a copy, never on the live pattern.
    juce::MemoryBlock block;
    trado::state::write (pattern, block);
    auto copy = std::make_unique<trado::Pattern>();

    if (! trado::state::read (*copy, block.getData(), static_cast<int> (block.getSize())))
        return 0;

    int written = 0;

    for (int slot = 0; slot < pattern.getNumParts(); ++slot)
    {
        copy->setSelectedPattern (slot);
        const int partBars = resolvedPartBars (pattern, slot, barsPerPart, safeBeats);

        trado::offline::Options options;
        options.bars = partBars;
        options.bpm = bpm;
        options.beatsPerBar = safeBeats;
        options.includeMuted = includeMuted;

        FileOptions fileOptions;
        setChannels (fileOptions, pattern);
        fileOptions.bpm = options.bpm;
        fileOptions.ticksPerQuarter = options.ticksPerQuarter;
        fileOptions.beatsPerBar = safeBeats;

        const auto& name = pattern.getPatternName (slot);
        fileOptions.trackName = name.empty() ? "Trado " + juce::String (slot + 1) : juce::String::fromUTF8 (name.c_str());

        if (write (trado::offline::render (*copy, options), fileOptions,
                   dir.getChildFile (partFileStem (songName, slot, name, partBars) + ".mid")))
            ++written;
    }

    return written;
}

juce::MidiFile buildSong (const trado::Pattern& pattern, int barsPerPart, double bpm, bool includeMuted,
                          double beatsPerBar, const juce::String& songName)
{
    const double safeBpm = std::isfinite (bpm) ? std::min (std::max (bpm, 20.0), 400.0) : 120.0;
    const double safeBeats = clampBeatsPerBar (beatsPerBar);

    trado::offline::Options baseOptions;
    baseOptions.bpm = safeBpm;
    baseOptions.beatsPerBar = safeBeats;
    baseOptions.includeMuted = includeMuted;

    FileOptions fileOptions;
    setChannels (fileOptions, pattern);
    fileOptions.bpm = safeBpm;
    fileOptions.ticksPerQuarter = baseOptions.ticksPerQuarter;
    fileOptions.beatsPerBar = safeBeats;

    const int defaultChannel = std::min (std::max (fileOptions.channel, 1), 16);
    const int ticksPerQuarter = std::min (std::max (fileOptions.ticksPerQuarter, 24), 9600);

    juce::MidiMessageSequence track;
    const auto trimmedSong = songName.trim();
    track.addEvent (juce::MidiMessage::textMetaEvent (3, trimmedSong.isEmpty() ? juce::String ("Trado Drums") : trimmedSong + " - Drums"), 0.0);
    track.addEvent (juce::MidiMessage::tempoMetaEvent (static_cast<int> (std::lround (60000000.0 / safeBpm))), 0.0);
    const bool wholeBeats = std::abs (safeBeats - std::round (safeBeats)) < 1.0e-9;
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (wholeBeats ? static_cast<int> (std::lround (safeBeats)) : 4, 4), 0.0);

    // Render every part from an isolated copy so live playback is never disturbed.
    juce::MemoryBlock block;
    trado::state::write (pattern, block);
    auto copy = std::make_unique<trado::Pattern>();
    const bool copied = trado::state::read (*copy, block.getData(), static_cast<int> (block.getSize()));

    std::int64_t cursorTicks = 0;
    double lastTick = 0.0;

    if (copied)
    {
        const int numParts = std::min (std::max (pattern.getNumParts(), 1), kNumPatterns);

        for (int slot = 0; slot < numParts; ++slot)
        {
            copy->setSelectedPattern (slot);
            baseOptions.bars = resolvedPartBars (pattern, slot, barsPerPart, safeBeats);

            const auto& rawName = pattern.getPatternName (slot);
            const auto marker = rawName.empty() ? ("Part " + juce::String (slot + 1))
                                                : juce::String::fromUTF8 (rawName.c_str());
            track.addEvent (juce::MidiMessage::textMetaEvent (6, marker), static_cast<double> (cursorTicks));

            const auto rendered = trado::offline::render (*copy, baseOptions);
            const std::int64_t partEnd = cursorTicks + rendered.lengthTicks;

            for (const auto& n : rendered.notes)
            {
                const auto note = static_cast<juce::uint8> (std::min (std::max (n.note, 0), 127));
                const auto velocity = static_cast<juce::uint8> (std::min (std::max (n.velocity, 1), 127));
                const int own = n.voice >= 0 && n.voice < kMaxRows ? fileOptions.voiceChannels[static_cast<std::size_t> (n.voice)] : 0;
                const int ch = own >= 1 && own <= 16 ? own : defaultChannel;
                const std::int64_t onTick = cursorTicks + n.tickOn;
                const std::int64_t offTick = std::max (onTick + 1, std::min (cursorTicks + n.tickOff, partEnd));
                track.addEvent (juce::MidiMessage::noteOn (ch, note, velocity), static_cast<double> (onTick));
                track.addEvent (juce::MidiMessage::noteOff (ch, note, juce::uint8 (0)), static_cast<double> (offTick));
                lastTick = std::max (lastTick, static_cast<double> (offTick));
            }

            cursorTicks = partEnd;
            lastTick = std::max (lastTick, static_cast<double> (cursorTicks));
        }
    }

    track.addEvent (juce::MidiMessage::endOfTrack(), lastTick);
    track.sort();
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerQuarter);
    file.addTrack (track);
    return file;
}

bool writeSong (const trado::Pattern& pattern, int barsPerPart, double bpm, const juce::File& file, bool includeMuted,
                double beatsPerBar, const juce::String& songName)
{
    if (file == juce::File() || file.isDirectory())
        return false;

    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;

    const auto midi = buildSong (pattern, barsPerPart, bpm, includeMuted, beatsPerBar, songName);
    juce::TemporaryFile temporary (file);
    bool ok = false;

    {
        juce::FileOutputStream stream (temporary.getFile());

        if (stream.openedOk())
        {
            stream.setPosition (0);
            stream.truncate();
            ok = midi.writeTo (stream, 0);
            stream.flush();
        }
    }

    return ok && temporary.overwriteTargetFileWithTemporary();
}

} // namespace trado::midiexport
