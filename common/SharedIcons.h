#pragma once

// The icons that Trado and Casal draw the same: the dice, undo and redo, the gear and the menu. One definition (single-stroke line art on a
// 24x24 grid, as Trado's icon set draws them), so that both products show the same shapes. Trado's own icon set (Source/Icons.cpp) takes these
// bodies from here; Casal draws them with `SharedIcons::draw`. A component that draws icons holds a `juce::SharedResourcePointer<IconStore>`: the
// parsed drawables live as long as one of them does, so they die before JUCE shuts down. Message thread only.
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

namespace shared_icons
{
enum class Id { dice, undo, redo, gear, menu, count };

// The inside of the svg: strokes, and dots filled in white (recoloured when drawn).
inline juce::String body (Id id)
{
    constexpr const char* kDot = R"( fill="#fff" stroke="none")";
    switch (id)
    {
        case Id::dice:
        {
            juce::String s = R"(<rect x="3.5" y="3.5" width="17" height="17" rx="4"/>)";
            for (auto p : { std::pair { 8.0f, 8.0f }, { 12.0f, 12.0f }, { 16.0f, 16.0f } })
                s += juce::String::formatted ("<circle cx=\"%.1f\" cy=\"%.1f\" r=\"1.4\"", p.first, p.second) + kDot + "/>";
            return s;
        }
        case Id::undo: return R"(<path d="M9 14L4 9l5-5"/><path d="M4 9h10.5a5.5 5.5 0 0 1 0 11H11"/>)";
        case Id::redo: return R"(<path d="M15 14l5-5-5-5"/><path d="M20 9H9.5a5.5 5.5 0 0 0 0 11H13"/>)";
        case Id::gear: // a ring with a hub and eight teeth
            return R"(<circle cx="12" cy="12" r="3"/><circle cx="12" cy="12" r="6.3"/><path d="M12 2.8v3M12 18.2v3M2.8 12h3M18.2 12h3M5.5 5.5l2.1 2.1M16.4 16.4l2.1 2.1M18.5 5.5l-2.1 2.1M7.6 16.4l-2.1 2.1"/>)";
        case Id::menu: return R"(<path d="M4 7h16M4 12h16M4 17h16"/>)";
        case Id::count: break;
    }
    return {};
}

inline juce::String svgFor (Id id)
{
    return R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24"><g fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">)"
         + body (id) + "</g></svg>";
}

/** The parsed icons; held through a juce::SharedResourcePointer by whatever draws them. */
class IconStore
{
public:
    void draw (juce::Graphics& g, Id id, juce::Rectangle<float> area, juce::Colour colour)
    {
        auto& slot = drawables[static_cast<std::size_t> (id)];
        if (slot == nullptr)
            if (auto xml = juce::XmlDocument::parse (svgFor (id)))
                slot = juce::Drawable::createFromSVG (*xml);
        if (slot == nullptr)
            return;
        auto copy = slot->createCopy();
        copy->replaceColour (juce::Colours::white, colour);
        copy->drawWithin (g, area, juce::RectanglePlacement::centred, 1.0f);
    }

private:
    std::array<std::unique_ptr<juce::Drawable>, static_cast<std::size_t> (Id::count)> drawables;
};
} // namespace shared_icons
