#include "Library.h"

#include "StyleParse.h"

#include "FactoryStyles.h"

#include <algorithm>
#include <cctype>

namespace trado::style
{

namespace
{
std::string lower (std::string s)
{
    for (auto& c : s)
        c = (char) std::tolower ((unsigned char) c);
    return s;
}

std::string firstError (const Report& r)
{
    for (const auto& i : r.issues)
        if (i.severity == Severity::error)
            return i.path.empty() ? i.message : i.path + ": " + i.message;
    return "invalid style";
}

// Parses `src` and adds it to `lib` (or to the discarded list). A valid style replaces an earlier one with the same id.
void add (Library& lib, const SourceText& src, bool fromUser, bool fromSong = false)
{
    auto r = parseAndValidate (src.text);
    if (! r.parsed || r.report.numErrors() > 0)
    {
        lib.discarded.push_back ({ src.fileName, fromUser, firstError (r.report), r.report.issues });
        return;
    }

    LibraryEntry e;
    e.style = std::move (r.style);
    e.fromUser = fromUser;
    e.fromSong = fromSong;
    e.fileName = src.fileName;
    e.text = src.text;
    e.warnings = std::move (r.report.issues);

    for (auto& old : lib.styles)
        if (old.style.id == e.style.id)
        {
            lib.notices.push_back (src.fileName + ": replaces the style \"" + e.style.id + "\" from " + old.fileName);
            old = std::move (e);
            return;
        }
    lib.styles.push_back (std::move (e));
}
} // namespace

const LibraryEntry* Library::find (const std::string& id) const
{
    for (const auto& e : styles)
        if (e.style.id == id)
            return &e;
    return nullptr;
}

juce::File defaultUserDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory) // ~/Library on macOS
        .getChildFile ("Application Support").getChildFile ("Valongo Audio").getChildFile ("Trado").getChildFile ("Styles");
}

std::vector<SourceText> embeddedFactory()
{
    std::vector<SourceText> out;
    for (const auto* e = factory::kEmbedded; e->fileName != nullptr; ++e)
        out.push_back ({ e->fileName, e->text });
    return out;
}

namespace
{
void sortByName (Library& lib)
{
    std::stable_sort (lib.styles.begin(), lib.styles.end(), [] (const LibraryEntry& a, const LibraryEntry& b)
                      {
                          const auto na = lower (a.style.name), nb = lower (b.style.name);
                          return na != nb ? na < nb : a.style.id < b.style.id;
                      });
}

// The user folder on top of `lib` (its factory styles), then the list sorted by name.
Library withUserFolder (Library lib, const juce::File& userDir)
{
    if (userDir.isDirectory())
    {
        // Sub-folders only organise the files (one per genre, as in the factory styles): a style is named by its path inside the folder.
        const auto relative = [&userDir] (const juce::File& f) { return f.getRelativePathFrom (userDir).replaceCharacter ('\\', '/'); };
        auto files = userDir.findChildFiles (juce::File::findFiles, true, "*");
        std::sort (files.begin(), files.end(), [&relative] (const juce::File& a, const juce::File& b)
                   { return relative (a).compareIgnoreCase (relative (b)) < 0; });

        for (const auto& f : files)
        {
            // A user style is `<id>.style` (what Pazo and the AI context write) or `<id>.json` (the factory form and older user files).
            const auto path = relative (f);

            if (! f.hasFileExtension ("json;style") || path.startsWithChar ('.') || path.contains ("/."))
                continue;

            const std::string name = path.toStdString();
            if (f.getSize() > kMaxStyleFileBytes)
            {
                lib.discarded.push_back ({ name, true, "file is larger than " + std::to_string (kMaxStyleFileBytes / 1024) + " KiB", {} });
                continue;
            }

            juce::MemoryBlock bytes;
            if (! f.loadFileAsData (bytes))
            {
                lib.discarded.push_back ({ name, true, "could not read the file", {} });
                continue;
            }
            add (lib, { name, std::string (static_cast<const char*> (bytes.getData()), bytes.getSize()) }, true);
        }
    }

    sortByName (lib);
    return lib;
}

Library factoryOnly (const std::vector<SourceText>& factory)
{
    Library lib;
    for (const auto& f : factory)
        add (lib, f, false);
    return lib;
}
} // namespace

Library loadLibrary (const std::vector<SourceText>& factory, const juce::File& userDir)
{
    return withUserFolder (factoryOnly (factory), userDir);
}

void addSongStyles (Library& lib, const std::vector<std::string>& texts)
{
    for (std::size_t i = 0; i < texts.size(); ++i)
        add (lib, { "song style " + std::to_string (i + 1), texts[i] }, false, true);

    sortByName (lib);
}

const Library& factoryLibrary()
{
    // The embedded styles cannot change while the plugin runs (there are hundreds of them): they are parsed and validated once per
    // process, so opening the editor or Reload only reads the user folder.
    static const Library factory = factoryOnly (embeddedFactory());
    return factory;
}

std::string compactStyleText (const std::string& text)
{
    juce::var parsed;

    if (juce::JSON::parse (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())), parsed).failed())
        return text;

    return juce::JSON::toString (parsed, true).toStdString();
}

std::string factoryStyleText (const std::string& id)
{
    const auto* entry = factoryLibrary().find (id);
    return entry != nullptr ? compactStyleText (entry->text) : std::string();
}

Library loadLibrary()
{
    return withUserFolder (factoryLibrary(), defaultUserDirectory());
}

} // namespace trado::style
