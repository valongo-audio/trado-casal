#pragma once

// A song in a test: a recipe resolves only against the styles the song carries, so a test that writes a song by hand names a factory style and
// lets this helper copy it into `styles`, as choosing it in the plugin does.
#include "Library.h"

#include <juce_core/juce_core.h>

#include <string>

namespace trado::testsong
{

/** `json` (a song) with, in `styles`, a copy of every factory style a recipe names that the song does not carry yet. Text that is not a song object is returned as it is. */
inline std::string withFactoryStyles (const std::string& json)
{
    juce::var root;

    if (juce::JSON::parse (juce::String::fromUTF8 (json.c_str(), static_cast<int> (json.size())), root).failed() || root.getDynamicObject() == nullptr)
        return json;

    juce::Array<juce::var> styles;
    bool added = false;

    if (const auto* have = root.getProperty ("styles", {}).getArray())
        styles = *have;

    const auto carries = [&styles] (const juce::String& id)
    {
        for (const auto& s : styles)
            if (s.getProperty ("id", {}).toString() == id)
                return true;

        return false;
    };

    if (const auto* parts = root.getProperty ("parts", {}).getArray())
        for (const auto& part : *parts)
        {
            const auto id = part.getProperty ("recipe", {}).getProperty ("style", {}).toString();

            if (id.isEmpty() || carries (id))
                continue;

            const auto text = style::factoryStyleText (id.toStdString());

            if (text.empty())
                continue;

            juce::var parsed;

            if (juce::JSON::parse (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())), parsed).wasOk())
            {
                styles.add (parsed);
                added = true;
            }
        }

    if (! added) // nothing to copy: the text stays exactly as it was (re-writing it would round the numbers of the recipes)
        return json;

    if (! styles.isEmpty())
        root.getDynamicObject()->setProperty ("styles", styles);

    return juce::JSON::toString (root, true).toStdString();
}

} // namespace trado::testsong
