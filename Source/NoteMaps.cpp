#include "NoteMaps.h"

#include "FactoryKits.h"
#include "PatternState.h"

#include <algorithm>
#include <cstring>

namespace trado::notemap
{

bool parseFactory (const char* text, Factory& out)
{
    if (text == nullptr)
        return false;

    state::Kit kit;

    if (! state::parseKit (text, static_cast<int> (std::strlen (text)), kit) || kit.name.isEmpty() || kit.channel != 0)
        return false;


    out.name = kit.name.toStdString();
    out.rows = kit.rows;
    return true;
}

const std::vector<Factory>& factoryMaps()
{
    static const std::vector<Factory> maps = []
    {
        std::vector<Factory> kits;

        for (const auto* e = factory::kEmbedded; e->text != nullptr; ++e)
        {
            Factory map;

            if (parseFactory (e->text, map))
                kits.push_back (std::move (map));
        }

        std::sort (kits.begin(), kits.end(), [] (const Factory& a, const Factory& b)
        {
            return juce::String (a.name).compareIgnoreCase (juce::String (b.name)) < 0;
        });

        kits.insert (kits.begin(), Factory { "General MIDI", generalMidi() });
        return kits;
    }();

    return maps;
}

} // namespace trado::notemap
