#pragma once

// The favourites of the browsers (progressions, styles and songs): a star on an entry, and a "Favorites" chip that shows only those. Like Trado's songs (bug 22) they are kept
// apart from the data they point at, in one file next to Casal's user folder (`…/Casal/favorites.json`), as keys "<kind>/<id>". Message thread only.
#include <juce_core/juce_core.h>

#include <set>
#include <string>

namespace casal::favorites
{
inline juce::File defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support").getChildFile ("Valongo Audio").getChildFile ("Casal").getChildFile ("favorites.json");
}

inline std::string keyOf (const char* kind, const std::string& id) { return std::string (kind) + "/" + id; }

inline std::set<std::string> load (const juce::File& file = defaultFile())
{
    std::set<std::string> keys;
    if (! file.existsAsFile() || file.getSize() > 1 << 20)
        return keys;
    const auto root = juce::JSON::parse (file.loadFileAsString());
    if (const auto* list = root["favorites"].getArray())
        for (const auto& k : *list)
            if (k.isString() && k.toString().isNotEmpty())
                keys.insert (k.toString().toStdString());
    return keys;
}

inline bool save (const std::set<std::string>& keys, const juce::File& file = defaultFile())
{
    auto* root = new juce::DynamicObject();
    juce::Array<juce::var> list;
    for (const auto& k : keys)
        list.add (juce::String::fromUTF8 (k.c_str()));
    root->setProperty ("favorites", list);
    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;
    juce::TemporaryFile temp (file);
    return temp.getFile().replaceWithText (juce::JSON::toString (juce::var (root), false)) && temp.overwriteTargetFileWithTemporary();
}
} // namespace casal::favorites
