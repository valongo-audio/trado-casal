#pragma once

// What each browser window (progressions, styles, songs) was left with: the search, the origin chips, the ticked tags and the sort, as
// Trado's Presets window does (bug 21). One file next to the favourites, shared by every instance. A file that cannot be read gives the
// default view. Message thread only.
#include "BrowserFilter.h"
#include "CasalFavorites.h"

#include <array>

namespace casal::browserviews
{
// The last six are the lists of the selectors: the key, the length and the type of the chords, the spread, the strum and the passing chord.
enum Kind { progressions = 0, styles, songs, key, length, shape, voicing, strum, passing, kNumKinds };
using Views = std::array<browser::Filter, kNumKinds>;
inline constexpr const char* kKindNames[kNumKinds] = { "progressions", "styles", "songs", "keys", "lengths", "shapes", "voicings", "strums", "passings" };

inline juce::File defaultFile() { return favorites::defaultFile().getSiblingFile ("browsers.json"); }

namespace detail
{
inline juce::var listOf (const std::set<std::string>& set)
{
    juce::Array<juce::var> a;
    for (const auto& s : set)
        a.add (juce::String::fromUTF8 (s.c_str()));
    return a;
}

inline std::set<std::string> setOf (const juce::var& v)
{
    std::set<std::string> out;
    if (const auto* a = v.getArray())
        for (const auto& s : *a)
            if (s.isString() && s.toString().isNotEmpty())
                out.insert (s.toString().toStdString());
    return out;
}
} // namespace detail

inline Views load (const juce::File& file = defaultFile())
{
    Views views;
    if (! file.existsAsFile() || file.getSize() > 1 << 20)
        return views;
    const auto root = juce::JSON::parse (file.loadFileAsString());
    for (int k = 0; k < kNumKinds; ++k)
    {
        const auto v = root[kKindNames[k]];
        if (v.getDynamicObject() == nullptr)
            continue;
        auto& f = views[(size_t) k];
        f.search = v["search"].toString().substring (0, 200).toStdString();
        f.favorites = (bool) v["favorites"];
        f.factory = (bool) v["factory"];
        f.yours = (bool) v["yours"];
        f.song = (bool) v["song"];
        f.fitsKey = (bool) v["fitsKey"];
        f.groups = detail::setOf (v["groups"]);
        f.tags = detail::setOf (v["tags"]);
        if (const auto* facets = v["facets"].getDynamicObject())
            for (const auto& p : facets->getProperties())
                if (auto ticked = detail::setOf (p.value); ! ticked.empty())
                    f.facets[p.name.toString().toStdString()] = std::move (ticked);
        // Role was a second, hidden style filter. Type is the visible replacement (W5.4).
        if (k == styles)
            f.facets.erase ("Role");
        f.sortColumn = std::clamp ((int) v["sortColumn"], 0, 16);
        f.forward = (bool) v.getProperty ("forward", true);
    }
    return views;
}

inline bool save (const Views& views, const juce::File& file = defaultFile())
{
    auto* root = new juce::DynamicObject();
    for (int k = 0; k < kNumKinds; ++k)
    {
        const auto& f = views[(size_t) k];
        auto* o = new juce::DynamicObject();
        o->setProperty ("search", juce::String::fromUTF8 (f.search.c_str()));
        o->setProperty ("favorites", f.favorites);
        o->setProperty ("factory", f.factory);
        o->setProperty ("yours", f.yours);
        o->setProperty ("song", f.song);
        o->setProperty ("fitsKey", f.fitsKey);
        o->setProperty ("groups", detail::listOf (f.groups));
        o->setProperty ("tags", detail::listOf (f.tags));
        auto* facets = new juce::DynamicObject();
        for (const auto& [name, ticked] : f.facets)
            if (! ticked.empty() && ! name.empty())
                facets->setProperty (juce::Identifier (juce::String::fromUTF8 (name.c_str())), detail::listOf (ticked));
        o->setProperty ("facets", juce::var (facets));
        o->setProperty ("sortColumn", f.sortColumn);
        o->setProperty ("forward", f.forward);
        root->setProperty (kKindNames[k], juce::var (o));
    }
    if (! file.getParentDirectory().createDirectory().wasOk())
        return false;
    juce::TemporaryFile temp (file);
    return temp.getFile().replaceWithText (juce::JSON::toString (juce::var (root), false)) && temp.overwriteTargetFileWithTemporary();
}
} // namespace casal::browserviews
