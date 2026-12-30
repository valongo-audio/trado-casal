#include "SongLibrary.h"

#include "Presets.h"
#include "StyleParse.h"
#include "SongFileParse.h"
#include "SongFileSave.h"
#include "SongFileWrite.h"

#include "FactorySongs.h"

#include <algorithm>

namespace trado::songfile
{

namespace
{
std::string firstError (const style::Report& r)
{
    for (const auto& i : r.issues)
        if (i.severity == style::Severity::error)
            return i.path.empty() ? i.message : i.path + ": " + i.message;

    return "invalid song";
}

/** The styles a song saved from parts `first`.. `last` - 1 has to carry: the song's own (DrummerState::songStyles) that some saved recipe uses, then
    the user's styles (`Styles/`) that a saved recipe uses and the song does not already have. A user style is read from its file, so the song carries exactly
    what the panel loaded; one that cannot be read or parsed is not embedded (the recipe then keeps its id and loads with a warning). */
std::vector<EmbeddedStyle> ownStylesUsed (const Pattern& pattern, const drummer::DrummerState& state, int first, int last, const UserStyles& user, bool wholeSong)
{
    std::vector<EmbeddedStyle> out;

    for (const auto& text : state.songStyles)
    {
        auto parsed = style::parseStyle (text);
        // The styles the song came with are saved with it, used or not; the copies of the session only when a saved part uses them.
        bool used = wholeSong && parsed.parsed && std::find (state.keptStyles.begin(), state.keptStyles.end(), parsed.style.id) != state.keptStyles.end();

        for (int slot = first; slot < last && ! used; ++slot)
            used = parsed.parsed && state.recipe (slot).style == parsed.style.id;

        if (used)
            out.push_back ({ text, std::move (parsed.style) });
    }

    for (int slot = first; slot < last; ++slot)
    {
        const auto& id = state.recipe (slot).style;
        const auto* entry = id.empty() || user.library == nullptr ? nullptr : user.library->find (id);

        if (id.empty() || std::any_of (out.begin(), out.end(), [&id] (const EmbeddedStyle& e) { return e.style.id == id; }))
            continue; // the song already carries a style with this id: inside the song it wins

        if (entry == nullptr || ! entry->fromUser || entry->fromSong)
        {
            // A factory style: the song carries a copy, so it needs no catalogue.
            const auto text = style::factoryStyleText (id);

            if (text.empty())
                continue;

            auto parsed = style::parseAndValidate (text);

            if (parsed.parsed && parsed.report.numErrors() == 0 && parsed.style.id == id)
                out.push_back ({ text, std::move (parsed.style) });

            continue;
        }

        const auto file = user.dir.getChildFile (juce::String::fromUTF8 (entry->fileName.c_str()));

        if (! file.existsAsFile() || file.getSize() > style::kMaxStyleFileBytes)
            continue;

        juce::var parsedJson;

        if (juce::JSON::parse (file.loadFileAsString(), parsedJson).failed())
            continue;

        EmbeddedStyle e;
        e.json = juce::JSON::toString (parsedJson, true).toStdString();
        auto parsed = style::parseAndValidate (e.json);

        if (! parsed.parsed || parsed.report.numErrors() > 0 || parsed.style.id != id)
            continue;

        e.style = std::move (parsed.style);
        out.push_back (std::move (e));
    }

    return out;
}

/** Parses and validates `text` into `lib` (or its discarded list). */
void add (SongLibrary& lib, const std::string& fileName, const std::string& text, bool fromUser, const juce::File& file)
{
    if (fromUser && ! text.empty() && text.front() == '<') // the XML song of the formats before nothing reads it any more
    {
        lib.discarded.push_back ({ fileName, fromUser, file, "an older song format (XML): not loadable" });
        return;
    }

    auto r = parseAndValidate (text);

    if (! r.parsed || r.report.numErrors() > 0)
    {
        lib.discarded.push_back ({ fileName, fromUser, file, firstError (r.report) });
        return;
    }

    const auto display = fromUser ? file.getFileNameWithoutExtension().toStdString() : r.value.name;
    lib.songs.push_back ({ std::move (r.value), fromUser, fileName, display, file, std::move (r.report.issues) });
}

SongLibrary factoryOnly (const std::vector<style::SourceText>& factory)
{
    SongLibrary lib;

    for (const auto& f : factory)
        add (lib, f.fileName, f.text, false, {});

    return lib;
}

/** The user folder on top of `lib`, then the list sorted by name. */
SongLibrary withUserFolder (SongLibrary lib, const juce::File& userDir)
{
    if (userDir.isDirectory())
    {
        auto files = userDir.findChildFiles (juce::File::findFiles, false, juce::String ("*") + kSongExtension);
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareIgnoreCase (b.getFileName()) < 0; });

        for (const auto& f : files)
        {
            const std::string name = f.getFileName().toStdString();

            if (f.getFileName().startsWithChar ('.'))
                continue;

            if (f.getSize() > kMaxSongFileBytes)
            {
                lib.discarded.push_back ({ name, true, f, "file is larger than " + std::to_string (kMaxSongFileBytes >> 20) + " MiB" });
                continue;
            }

            juce::MemoryBlock bytes;

            if (! f.loadFileAsData (bytes))
            {
                lib.discarded.push_back ({ name, true, f, "could not read the file" });
                continue;
            }

            add (lib, name, std::string (static_cast<const char*> (bytes.getData()), bytes.getSize()), true, f);
        }
    }

    std::stable_sort (lib.songs.begin(), lib.songs.end(), [] (const SongEntry& a, const SongEntry& b)
    {
        const int c = juce::String::fromUTF8 (a.displayName.c_str()).compareIgnoreCase (juce::String::fromUTF8 (b.displayName.c_str()));
        return c != 0 ? c < 0 : (! a.fromUser && b.fromUser);
    });

    return lib;
}
} // namespace

std::vector<style::SourceText> embeddedFactory()
{
    std::vector<style::SourceText> out;

    for (const auto* e = factory::kEmbedded; e->fileName != nullptr; ++e)
        out.push_back ({ e->fileName, e->text });

    return out;
}

SongLibrary loadSongs (const std::vector<style::SourceText>& factory, const juce::File& userDir)
{
    return withUserFolder (factoryOnly (factory), userDir);
}

SongLibrary loadSongs (const juce::File& userDir)
{
    // The embedded songs cannot change while the plugin runs: they are parsed and validated once per process (a song carries its own styles, D119),
    // so opening the Presets panel only reads the user folder.
    static const SongLibrary factory = factoryOnly (embeddedFactory());
    return withUserFolder (factory, userDir);
}

std::string songNameFrom (const juce::String& typed)
{
    const auto clean = presets::sanitiseName (typed);
    std::string utf8 = clean.toStdString();

    if (utf8.size() <= kMaxNameBytes)
        return utf8;

    std::size_t end = kMaxNameBytes;

    while (end > 0 && (static_cast<unsigned char> (utf8[end]) & 0xc0) == 0x80)
        --end; // never in the middle of a character

    return juce::String::fromUTF8 (utf8.c_str(), static_cast<int> (end)).trim().toStdString();
}

juce::File songFile (const juce::File& dir, const juce::String& name)
{
    const auto clean = songNameFrom (name);
    return clean.empty() ? juce::File() : dir.getChildFile (juce::String::fromUTF8 (clean.c_str()) + kSongExtension);
}

bool saveSongFile (const SongFile& t, const juce::File& dir)
{
    const auto file = songFile (dir, juce::String::fromUTF8 (t.name.c_str()));

    if (file == juce::File())
        return false;

    const auto text = writeSong (t);
    return presets::writeFileAtomically (file, juce::MemoryBlock (text.data(), text.size()));
}

bool writeSongFile (const SongFile& t, const juce::File& file)
{
    const auto text = writeSong (t);
    return file != juce::File() && presets::writeFileAtomically (file, juce::MemoryBlock (text.data(), text.size()));
}

namespace
{
/** The song made of parts `first` .. `first + numParts - 1`, called `name`. */
SongFile build (const Pattern& pattern, const drummer::DrummerState& state, const UserStyles& user, const std::string& name, int first, int numParts)
{
    const int last = std::min (pattern.getNumParts(), first + numParts);
    return songFromPattern (pattern, state, name, ownStylesUsed (pattern, state, first, last, user, first == 0 && last == pattern.getNumParts()), first, numParts);
}
} // namespace

bool saveSong (const Pattern& pattern, const drummer::DrummerState& state, const juce::File& dir,
                         const juce::String& typedName, SavedCount* count, const UserStyles& user, const SongMeta* meta)
{
    const auto name = songNameFrom (typedName);

    if (name.empty())
        return false;

    auto t = build (pattern, state, user, name, 0, pattern.getNumParts());

    if (meta != nullptr)
        applyMeta (t, *meta);

    if (! saveSongFile (t, dir))
        return false;

    if (count != nullptr)
        *count = savedCount (t);

    return true;
}

bool savePartAsSong (const Pattern& pattern, const drummer::DrummerState& state, int slot, const juce::File& dir,
                     const juce::String& typedName, SavedCount* count, const UserStyles& user, const SongMeta* meta)
{
    const auto name = songNameFrom (typedName);

    if (name.empty() || slot < 0 || slot >= pattern.getNumParts())
        return false;

    auto t = build (pattern, state, user, name, slot, 1);

    if (meta != nullptr)
        applyMeta (t, *meta);

    if (! saveSongFile (t, dir))
        return false;

    if (count != nullptr)
        *count = savedCount (t);

    return true;
}

bool saveSongToFile (const Pattern& pattern, const drummer::DrummerState& state, const juce::File& file, SavedCount* count,
                     const UserStyles& user, const SongMeta* meta)
{
    const auto name = songNameFrom (file.getFileNameWithoutExtension());

    if (name.empty())
        return false;

    auto t = build (pattern, state, user, name, 0, pattern.getNumParts());

    if (meta != nullptr)
        applyMeta (t, *meta);

    if (! writeSongFile (t, file))
        return false;

    if (count != nullptr)
        *count = savedCount (t);

    return true;
}

std::string songText (const Pattern& pattern, const drummer::DrummerState& state, const std::string& name, const UserStyles& user,
                      const SongMeta* meta)
{
    auto t = build (pattern, state, user, name, 0, pattern.getNumParts());

    if (meta != nullptr)
        applyMeta (t, *meta);

    return writeSong (t);
}

} // namespace trado::songfile
