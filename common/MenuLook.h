#pragma once

// The popup menus of Trado and Casal (W5.4 step 6): one drawing for every PopupMenu and ComboBox list, with each product's colours, and the only
// ways to open one. JUCE does not hand a menu built in code the style of the component it opens from: without `menus::show` it comes out in
// JUCE's own. Dialogs are windows of their own, so the ones the plug-in builds are `menus::Dialog`. `cmake/CheckMenus.cmake` holds both rules.
#include <juce_gui_basics/juce_gui_basics.h>

#include <utility>

namespace trado::ui::menus
{
/** The colours of a product's menus: the box, its outline, the separator lines, the ticked row, the two inks and the highlighted row. */
struct Palette
{
    juce::Colour panel, border, line, chosen, text, dim, accent, onAccent;
};

inline constexpr int kRowHeight = 26, kSeparatorHeight = 9, kHeaderHeight = 24, kBorder = 6;

/** JUCE's default look with the menus of the suite. A product's look derives from it. */
class Look : public juce::LookAndFeel_V4
{
public:
    explicit Look (const Palette& colours) : menu (colours)
    {
        // Not quite opaque, so that the menu window lets the rounded corners show what is behind them.
        setColour (juce::PopupMenu::backgroundColourId, menu.panel.withAlpha (0.995f));
        setColour (juce::PopupMenu::textColourId, menu.text);
        setColour (juce::PopupMenu::headerTextColourId, menu.dim);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, menu.accent);
        setColour (juce::PopupMenu::highlightedTextColourId, menu.onAccent);
    }

    /** The snapshot tool opens menus inside the editor to draw them; a plug-in leaves it null and they open as windows. */
    juce::Component* menuHost = nullptr;

    juce::Component* getParentComponentForMenuOptions (const juce::PopupMenu::Options& options) override
    {
        return menuHost != nullptr ? menuHost : options.getParentComponent();
    }

    juce::Font getPopupMenuFont() override { return juce::Font (juce::FontOptions (13.0f)); }
    int getPopupMenuBorderSize() override { return kBorder; }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        const auto box = juce::Rectangle<int> (width, height).toFloat();
        g.setColour (findColour (juce::PopupMenu::backgroundColourId));
        g.fillRoundedRectangle (box, 8.0f);
        g.setColour (menu.border);
        g.drawRoundedRectangle (box.reduced (0.5f), 8.0f, 1.0f);
    }

    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardHeight, int& width, int& height) override
    {
        if (isSeparator)
        {
            width = 40;
            height = kSeparatorHeight;
            return;
        }
        // 10 each side and 28 for the tick or the submenu arrow.
        width = juce::GlyphArrangement::getStringWidthInt (getPopupMenuFont(), text) + 48;
        height = standardHeight > 0 ? juce::jlimit (22, kRowHeight + 6, standardHeight) : kRowHeight;
    }

    void getIdealPopupMenuSectionHeaderSizeWithOptions (const juce::String& text, int, int& width, int& height,
                                                        const juce::PopupMenu::Options&) override
    {
        width = juce::GlyphArrangement::getStringWidthInt (headerFont(), text) + 24;
        height = kHeaderHeight;
    }

    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name) override
    {
        g.setColour (menu.dim);
        g.setFont (headerFont());
        g.drawText (name, area.reduced (10, 0), juce::Justification::centredLeft, true);
    }

    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                            const juce::Drawable* icon, const juce::Colour* textColour) override
    {
        if (isSeparator)
        {
            g.setColour (menu.line);
            g.fillRect (area.getX() + 6, area.getCentreY(), area.getWidth() - 12, 1);
            return;
        }

        const auto row = area.reduced (0, 1);
        const bool lit = isHighlighted && isActive;
        if (lit || isTicked)
        {
            g.setColour (lit ? menu.accent : menu.chosen);
            g.fillRoundedRectangle (row.toFloat(), 4.0f);
        }

        const float alpha = isActive ? 1.0f : 0.38f;
        const auto ink = (lit ? menu.onAccent : textColour != nullptr ? *textColour : menu.text).withMultipliedAlpha (alpha);
        auto r = row.reduced (10, 0);

        if (hasSubMenu)
        {
            const auto a = r.removeFromRight (8).toFloat();
            juce::Path arrow;
            arrow.addTriangle (a.getX() + 1.0f, a.getCentreY() - 4.0f, a.getX() + 1.0f, a.getCentreY() + 4.0f, a.getRight() - 1.0f, a.getCentreY());
            g.setColour (ink);
            g.fillPath (arrow);
        }
        if (isTicked)
        {
            const auto t = r.removeFromRight (18).toFloat();
            juce::Path tick;
            tick.startNewSubPath (t.getX() + 3.0f, t.getCentreY());
            tick.lineTo (t.getX() + 7.0f, t.getCentreY() + 4.0f);
            tick.lineTo (t.getX() + 14.0f, t.getCentreY() - 4.0f);
            g.setColour ((lit ? menu.onAccent : menu.accent).withMultipliedAlpha (alpha));
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (shortcut.isNotEmpty())
        {
            const juce::Font small (juce::FontOptions (11.0f));
            g.setColour ((lit ? menu.onAccent : menu.dim).withMultipliedAlpha (alpha));
            g.setFont (small);
            g.drawText (shortcut, r.removeFromRight (juce::GlyphArrangement::getStringWidthInt (small, shortcut) + 6),
                        juce::Justification::centredRight, false);
            r.removeFromRight (8);
        }
        if (icon != nullptr)
        {
            icon->drawWithin (g, r.removeFromLeft (18).toFloat().reduced (1.0f), juce::RectanglePlacement::centred, alpha);
            r.removeFromLeft (6);
        }

        g.setColour (ink);
        g.setFont (getPopupMenuFont());
        g.drawText (text, r, juce::Justification::centredLeft, true);
    }

private:
    static juce::Font headerFont() { return juce::Font (juce::FontOptions (10.5f, juce::Font::bold)); }

    Palette menu;
};

/** A menu gets its keys through the plug-in's view: when no component of the plug-in holds the focus, the view takes it. */
inline void takeKeys (juce::Component& owner)
{
    if (juce::Component::getCurrentlyFocusedComponent() == nullptr)
        if (auto* peer = owner.getPeer())
            peer->grabFocus();
}

/** Opens `menu` in the style of the editor `owner` is in (submenus take it from their menu). The only way a menu is opened. */
template <typename... Callback>
void show (juce::PopupMenu menu, juce::Component& owner, const juce::PopupMenu::Options& options, Callback&&... callback)
{
    menu.setLookAndFeel (&owner.getLookAndFeel());
    takeKeys (owner);
    menu.showMenuAsync (options, std::forward<Callback> (callback)...);
}

namespace detail
{
// A base of Dialog, so the look is built before the window and outlives it.
struct OwnLook
{
    explicit OwnLook (const Palette& colours) : menuLook (colours) {}
    Look menuLook;
};
} // namespace detail

/** An AlertWindow whose lists and right-click menus are the suite's. The rest of it looks as any AlertWindow: it owns a default look plus the
    menus, so it can also outlive the editor. */
class Dialog final : private detail::OwnLook,
                     public juce::AlertWindow
{
public:
    Dialog (const Palette& colours, const juce::String& title, const juce::String& message, juce::MessageBoxIconType icon,
            juce::Component* associated = nullptr)
        : detail::OwnLook (colours), juce::AlertWindow (title, message, icon, associated)
    {
        setLookAndFeel (&menuLook);
    }

    ~Dialog() override { setLookAndFeel (nullptr); }
};
} // namespace trado::ui::menus
