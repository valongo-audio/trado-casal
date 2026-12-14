#include "Icons.h"

#include "SharedIcons.h" // the dice, undo, redo, gear and menu are drawn the same in Casal

namespace trado::icons
{
namespace
{
constexpr const char* kDot = R"( fill="#fff" stroke="none")";

/** A tom: a drum seen from the side, `half` = half of its width, `legs` for the floor toms. */
juce::String tom (float half, float top, float height, bool legs)
{
    const float ry = half * 0.35f;
    const float x0 = 12.0f - half;
    const float bottom = top + height;

    auto s = juce::String::formatted ("<ellipse cx=\"12\" cy=\"%.2f\" rx=\"%.2f\" ry=\"%.2f\"/>", top, half, ry)
           + juce::String::formatted ("<path d=\"M%.2f %.2fv%.2fa%.2f %.2f 0 0 0 %.2f 0v-%.2f\"/>", x0, top, height, half, ry, half * 2.0f, height);

    if (legs)
        s += juce::String::formatted ("<path d=\"M%.2f %.2fv%.2fM%.2f %.2fv%.2f\"/>", x0 + 1.5f, bottom + ry * 0.8f, 3.0f,
                                      x0 + half * 2.0f - 1.5f, bottom + ry * 0.8f, 3.0f);
    return s;
}

juce::String body (IconId id)
{
    switch (id)
    {
        case IconId::kick:
            return R"(<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="4"/>)";
        case IconId::snare:
            return R"(<ellipse cx="12" cy="8" rx="8" ry="3"/><path d="M4 8v8c0 1.7 3.6 3 8 3s8-1.3 8-3V8"/>)";
        case IconId::rimshot:
            return R"(<ellipse cx="10" cy="12" rx="7" ry="2.5"/><path d="M3 12v5c0 1.4 3.1 2.5 7 2.5s7-1.1 7-2.5v-5"/><path d="M21 3l-7 6.5"/>)";
        case IconId::clap:
            return R"(<path d="M10 20.5H8a3 3 0 0 1-3-3V12l3-5 2 1.5V20.5z"/><path d="M14 20.5h2a3 3 0 0 0 3-3V12l-3-5-2 1.5v12z"/><path d="M12 2.5v2.5M5 3.5l1.5 2M19 3.5l-1.5 2"/>)";
        case IconId::hatClosed:
            return R"(<ellipse cx="12" cy="8" rx="9" ry="2.5"/><path d="M3 11c0 1.4 4 2.5 9 2.5s9-1.1 9-2.5"/><path d="M12 14v7"/>)";
        case IconId::hatOpen:
            return R"(<ellipse cx="12" cy="5" rx="9" ry="2.5"/><path d="M3 12c0 1.4 4 2.5 9 2.5s9-1.1 9-2.5"/><path d="M12 15v6"/>)";
        case IconId::tomFloorLow:  return tom (9.5f, 6.0f, 8.5f, true);
        case IconId::tomFloorHigh: return tom (8.0f, 6.5f, 7.5f, true);
        case IconId::tomLow:       return tom (7.0f, 6.0f, 10.0f, false);
        case IconId::tomLowMid:    return tom (6.0f, 7.0f, 9.0f, false);
        case IconId::tomHighMid:   return tom (5.0f, 8.0f, 8.0f, false);
        case IconId::tomHigh:      return tom (4.0f, 9.0f, 6.5f, false);
        case IconId::crash:
            return R"(<path d="M3 11c3-3 15-3 18 0-3 2.5-15 2.5-18 0z"/><path d="M12 14v7"/><path d="M12 3v2.5M5.5 5l1.5 2M18.5 5L17 7"/>)";
        case IconId::ride:
            return juce::String (R"(<ellipse cx="12" cy="10" rx="10" ry="3"/><circle cx="12" cy="10" r="1.2")") + kDot
                 + R"(/><path d="M12 13v8"/>)";
        case IconId::dirForward:  return R"(<path d="M4 12h15M13 6l6 6-6 6"/>)";
        case IconId::dirBackward: return R"(<path d="M20 12H5M11 6l-6 6 6 6"/>)";
        case IconId::dirPingPong: return R"(<path d="M3 12h18M7 8l-4 4 4 4M17 8l4 4-4 4"/>)";
        case IconId::dirRandom:
            return R"(<path d="M3 7h3.5c4.5 0 6 10 10.5 10H21M3 17h3.5c1.8 0 3-1.7 4-3.4M13.4 9.7C14.5 8.2 15.6 7 17 7h4M18 4l3 3-3 3M18 14l3 3-3 3"/>)";
        case IconId::rotateLeft:  return R"(<path d="M4 12a8 8 0 1 0 2.34-5.66"/><path d="M4.5 3.5v4.5H9"/>)";
        case IconId::rotateRight: return R"(<path d="M20 12a8 8 0 1 1-2.34-5.66"/><path d="M19.5 3.5v4.5H15"/>)";
        case IconId::hide:
            return R"(<path d="M2 12s3.7-7 10-7 10 7 10 7-3.7 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/><path d="M4 20L20 4"/>)";
        case IconId::expand:
            return R"(<path d="M8 5l9 7-9 7z" fill="#fff" stroke-width="1.5"/>)";
        case IconId::modeStep:
            return juce::String (R"(<rect x="3" y="7" width="18" height="10" rx="5"/><circle cx="16" cy="12" r="2.5")") + kDot + "/>";
        case IconId::modeVelocity: return R"(<path d="M5 20v-5M12 20V10M19 20V4"/>)";
        case IconId::modeRepeat:   return R"(<path d="M4 6v9M9.5 6v9M15 6v9M20 6v9M3 20h18"/>)";
        case IconId::modeChance:
        {
            juce::String s = R"(<rect x="3.5" y="3.5" width="17" height="17" rx="4"/>)";

            for (auto p : { std::pair { 8.5f, 8.5f }, { 15.5f, 8.5f }, { 12.0f, 12.0f }, { 8.5f, 15.5f }, { 15.5f, 15.5f } })
                s += juce::String::formatted ("<circle cx=\"%.1f\" cy=\"%.1f\" r=\"1.3\"", p.first, p.second) + kDot + "/>";

            return s;
        }
        case IconId::modeCondition: // a filled lap and an empty one, joined by a loop: "this lap yes, that lap no"
            return juce::String (R"(<circle cx="6.5" cy="9" r="2.8")") + kDot + R"(/><circle cx="17.5" cy="9" r="2.8"/><path d="M9.8 9h4.4"/><path d="M4 16c0 2.7 3.6 4 8 4s8-1.3 8-4"/>)";
        case IconId::lock:
            return R"(<rect x="5" y="11" width="14" height="10" rx="2.5"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/>)";
        case IconId::dice: return shared_icons::body (shared_icons::Id::dice);
        case IconId::panic: // a stop sign with an exclamation mark
            return juce::String (R"(<path d="M8.5 3h7L21 8.5v7L15.5 21h-7L3 15.5v-7z"/><path d="M12 7.5v5.5"/><circle cx="12" cy="16.3" r="1.1")") + kDot + "/>";
        case IconId::undo: return shared_icons::body (shared_icons::Id::undo);
        case IconId::redo: return shared_icons::body (shared_icons::Id::redo);
        case IconId::gear: return shared_icons::body (shared_icons::Id::gear); // a cog: a ring with a hub and eight teeth
        case IconId::menu: return shared_icons::body (shared_icons::Id::menu); // three lines: the File menu
        case IconId::count: break;
    }

    return {};
}
} // namespace

juce::String svgFor (IconId id)
{
    return R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24"><g fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">)"
         + body (id) + "</g></svg>";
}

void Cache::draw (juce::Graphics& g, IconId id, juce::Rectangle<float> area, juce::Colour colour)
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

} // namespace trado::icons
