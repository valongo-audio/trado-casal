#include "Presets.h"

#include "PatternState.h"

namespace trado::presets
{

namespace
{
    constexpr const char* kKitExtension = ".xml";

    /** The file `name` (sanitised) + `extension` in `dir`, or a non-existent File when the name is unusable. */
    juce::File fileFor (const juce::File& dir, const juce::String& name, const char* extension)
    {
        const auto clean = sanitiseName (name);
        return clean.isEmpty() ? juce::File() : dir.getChildFile (clean + extension);
    }

    /** The kit file of `name`. */
    juce::File fileFor (const juce::File& dir, const juce::String& name) { return fileFor (dir, name, kKitExtension); }

    juce::StringArray namesIn (const juce::File& dir, const char* extension)
    {
        juce::StringArray names;

        for (const auto& entry : juce::RangedDirectoryIterator (dir, false, juce::String ("*") + extension, juce::File::findFiles))
            names.add (entry.getFile().getFileNameWithoutExtension());

        names.sort (true);
        return names;
    }

    bool writeBlock (const juce::File& dir, const juce::String& name, const juce::MemoryBlock& block)
    {
        const auto target = fileFor (dir, name);
        return target != juce::File() && writeFileAtomically (target, block);
    }
}

bool writeFileAtomically (const juce::File& target, const juce::MemoryBlock& block)
{
    if (target == juce::File() || ! target.getParentDirectory().createDirectory().wasOk())
        return false;

    const auto temp = target.getSiblingFile (target.getFileName() + ".tmp");

    if (! temp.replaceWithData (block.getData(), block.getSize()))
        return false;

    if (! temp.moveFileTo (target))
    {
        temp.deleteFile();
        return false;
    }

    return true;
}

juce::File baseDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory) // ~/Library on macOS
        .getChildFile ("Application Support").getChildFile ("Valongo Audio").getChildFile ("Trado");
}

juce::String sanitiseName (const juce::String& typed)
{
    juce::String out;

    for (auto c : typed)
        if (c >= 0x20 && c != 0x7f && juce::String ("/\\:*?\"<>|").indexOfChar (c) < 0)
            out += c;

    out = out.trim();

    while (out.startsWithChar ('.'))
        out = out.substring (1).trim();

    return out.substring (0, kMaxNameLength).trim();
}

// --- Songs ----------------------------------------------------------------------------------------------------------------------

juce::File defaultSongDirectory()
{
    return baseDirectory().getChildFile ("Songs");
}

bool isSongFile (const juce::File& file)
{
    return file.hasFileExtension (kSongExtension);
}

juce::File withSongExtension (const juce::File& file)
{
    return file == juce::File() || file.hasFileExtension (kSongExtension) ? file : file.withFileExtension (kSongExtension);
}

int countRetiredPresets (const juce::File& songDir)
{
    return namesIn (songDir, kKitExtension).size() + namesIn (songDir.getSiblingFile ("Presets"), kKitExtension).size();
}

// --- Kits -----------------------------------------------------------------------------------------------------------------------

juce::StringArray listKits (const juce::File& dir)
{
    return namesIn (dir, kKitExtension);
}

bool removeKit (const juce::File& dir, const juce::String& name)
{
    const auto file = fileFor (dir, name);
    return file != juce::File() && file.existsAsFile() && file.deleteFile();
}

juce::File defaultKitDirectory()
{
    return baseDirectory().getChildFile ("Kits");
}

bool saveKit (const Pattern& pattern, const juce::File& dir, const juce::String& name)
{
    juce::MemoryBlock block;
    state::writeKit (pattern, block);
    return writeBlock (dir, name, block);
}

bool loadKit (Pattern& pattern, const juce::File& dir, const juce::String& name)
{
    const auto file = fileFor (dir, name);

    if (file == juce::File() || ! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return false;

    juce::MemoryBlock block;

    return file.loadFileAsData (block) && state::readKit (pattern, block.getData(), static_cast<int> (block.getSize()));
}

bool parseKitFile (const juce::File& dir, const juce::String& name, state::Kit& out)
{
    const auto file = fileFor (dir, name);

    if (file == juce::File() || ! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return false;

    juce::MemoryBlock block;
    return file.loadFileAsData (block) && state::parseKit (block.getData(), static_cast<int> (block.getSize()), out);
}

std::vector<notemap::Factory> userMaps (const juce::File& dir)
{
    std::vector<notemap::Factory> maps;

    for (const auto& name : listKits (dir))
    {
        const auto file = fileFor (dir, name);
        juce::MemoryBlock block;
        state::Kit kit;

        if (file == juce::File() || file.getSize() > kMaxFileBytes || ! file.loadFileAsData (block)
            || ! state::parseKit (block.getData(), static_cast<int> (block.getSize()), kit))
            continue;

        maps.push_back ({ name.toStdString(), kit.rows });
    }

    return maps;
}

juce::File defaultLastNoteMapFile()
{
    return baseDirectory().getChildFile ("LastNoteMap.xml");
}

bool saveLastNoteMap (const juce::File& file, const LastNoteMap& last)
{
    juce::XmlElement root ("TRADOLASTMAP");
    root.setAttribute ("version", 1);
    root.setAttribute ("kind", last.user ? "user" : "factory");
    root.setAttribute ("name", last.name);
    return file.getParentDirectory().createDirectory() && file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}

juce::File defaultZoomFile()
{
    return baseDirectory().getChildFile ("Zoom.xml");
}

bool saveZoom (const juce::File& file, int percent)
{
    juce::XmlElement root ("TRADOZOOM");
    root.setAttribute ("version", 1);
    root.setAttribute ("percent", percent);
    return file.getParentDirectory().createDirectory() && file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}

int loadZoom (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return 0;

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("TRADOZOOM") || xml->getIntAttribute ("version") != 1)
        return 0;

    const int percent = xml->getIntAttribute ("percent");
    return percent == 100 || percent == 125 || percent == 150 ? percent : 0;
}

juce::File defaultViewFile()
{
    return baseDirectory().getChildFile ("View.xml");
}

bool saveDrummerView (const juce::File& file, bool drummer)
{
    juce::XmlElement root ("TRADOVIEW");
    root.setAttribute ("version", 1);
    root.setAttribute ("mode", drummer ? "drummer" : "sequencer");
    return file.getParentDirectory().createDirectory() && file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}

bool loadDrummerView (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return true;

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("TRADOVIEW") || xml->getIntAttribute ("version") != 1)
        return true;

    return xml->getStringAttribute ("mode") != "sequencer";
}

juce::File defaultWindowSizeFile()
{
    return baseDirectory().getChildFile ("WindowSize.xml");
}

bool saveWindowSize (const juce::File& file, WindowSize size)
{
    juce::XmlElement root ("TRADOWINDOW");
    root.setAttribute ("version", 1);
    root.setAttribute ("width", size.width);
    root.setAttribute ("height", size.height);
    return file.getParentDirectory().createDirectory() && file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}

WindowSize loadWindowSize (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return {};

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("TRADOWINDOW") || xml->getIntAttribute ("version") != 1)
        return {};

    const WindowSize size { xml->getIntAttribute ("width"), xml->getIntAttribute ("height") };
    const bool sensible = size.width > 0 && size.width <= 4000 && size.height > 0 && size.height <= 4000; // the editor clamps to its own limits
    return sensible ? size : WindowSize {};
}

juce::File songListsFile (const juce::File& songDirectory)
{
    return songDirectory.getChildFile ("SongLists.xml");
}

bool saveSongLists (const juce::File& file, const trado::songlists::Lists& lists)
{
    juce::XmlElement root ("TRADOSONGLISTS");
    root.setAttribute ("version", 1);

    for (const auto& key : lists.favorites)
        root.createNewChildElement ("FAVORITE")->setAttribute ("song", juce::String::fromUTF8 (key.c_str()));

    for (const auto& list : lists.lists)
    {
        auto* e = root.createNewChildElement ("LIST");
        e->setAttribute ("name", juce::String::fromUTF8 (list.name.c_str()));

        for (const auto& key : list.songs)
            e->createNewChildElement ("SONG")->setAttribute ("song", juce::String::fromUTF8 (key.c_str()));
    }

    return file.getParentDirectory().createDirectory() && file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}

trado::songlists::Lists loadSongLists (const juce::File& file)
{
    namespace sl = trado::songlists;
    sl::Lists lists;

    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return lists;

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("TRADOSONGLISTS") || xml->getIntAttribute ("version") != 1)
        return lists;

    for (const auto* f : xml->getChildWithTagNameIterator ("FAVORITE"))
        if (const auto key = f->getStringAttribute ("song").substring (0, 120).toStdString(); ! key.empty())
            lists.favorites.insert (key);

    for (const auto* e : xml->getChildWithTagNameIterator ("LIST"))
    {
        if (! sl::create (lists, e->getStringAttribute ("name").toStdString()))
            continue; // an unusable or repeated name, or too many lists

        const auto name = sl::cleanName (e->getStringAttribute ("name").toStdString());

        for (const auto* s : e->getChildWithTagNameIterator ("SONG"))
            if (const auto key = s->getStringAttribute ("song").substring (0, 120).toStdString(); ! key.empty())
                sl::add (lists, name, key);
    }

    return lists;
}

juce::File defaultPresetsViewFile()
{
    return baseDirectory().getChildFile ("PresetsView.xml");
}

bool savePresetsView (const juce::File& file, const trado::presetlist::View& view)
{
    juce::XmlElement root ("TRADOPRESETSVIEW");
    root.setAttribute ("version", 1);
    root.setAttribute ("search", view.filter.search);
    root.setAttribute ("sort", static_cast<int> (view.key));
    root.setAttribute ("ascending", view.ascending ? 1 : 0);

    for (int g = 0; g < trado::presetlist::kNumGroups; ++g)
        for (const auto& tag : view.filter.ticked[static_cast<std::size_t> (g)])
        {
            auto* e = root.createNewChildElement ("TAG");
            e->setAttribute ("group", g);
            e->setAttribute ("name", juce::String::fromUTF8 (tag.c_str()));
        }

    return file.getParentDirectory().createDirectory() && file.replaceWithText (root.toString (juce::XmlElement::TextFormat().singleLine()));
}

trado::presetlist::View loadPresetsView (const juce::File& file)
{
    namespace pl = trado::presetlist;
    pl::View view;

    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return view;

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("TRADOPRESETSVIEW") || xml->getIntAttribute ("version") != 1)
        return view;

    const int sort = xml->getIntAttribute ("sort", -1);

    if (sort < 0 || sort > static_cast<int> (pl::SortKey::source)) // a view from another build: the default one
        return view;

    view.key = static_cast<pl::SortKey> (sort);
    view.ascending = xml->getIntAttribute ("ascending", 1) != 0;
    view.filter.search = xml->getStringAttribute ("search").substring (0, 200);

    for (const auto* e : xml->getChildWithTagNameIterator ("TAG"))
    {
        const int g = e->getIntAttribute ("group", -1);
        const auto name = e->getStringAttribute ("name").substring (0, 64).toStdString();

        if (g >= 0 && g < pl::kNumGroups && ! name.empty())
            view.filter.ticked[static_cast<std::size_t> (g)].insert (name);
    }

    return view;
}

LastNoteMap loadLastNoteMap (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() > kMaxFileBytes)
        return {};

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! xml->hasTagName ("TRADOLASTMAP") || xml->getIntAttribute ("version") != 1)
        return {};

    const auto kind = xml->getStringAttribute ("kind");

    if (kind != "user" && kind != "factory")
        return {};

    return { kind == "user", xml->getStringAttribute ("name") };
}

bool applyLastNoteMap (Pattern& pattern, const LastNoteMap& last, const juce::File& kitDir)
{
    if (last.name.isEmpty())
        return false;

    if (last.user)
        return loadKit (pattern, kitDir, last.name);

    for (const auto& map : notemap::factoryMaps())
        if (map.name == last.name.toStdString())
            return notemap::apply (pattern, map.rows);

    return false;
}

} // namespace trado::presets
