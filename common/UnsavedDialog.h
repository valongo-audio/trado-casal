#pragma once

// The question before a song with unsaved changes is replaced, the same in Trado and Casal: Save, then load / Discard changes / Cancel.
// The editor keeps the window in a SafePointer and deletes it in its destructor, so it never outlives the editor.
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace unsaved
{
// Result codes: 1 save then load, 2 discard, 0 cancel. `what` names what replaces the session.
inline std::unique_ptr<juce::AlertWindow> createWindow (const juce::String& title, const juce::String& what, juce::Component* owner)
{
    auto window = std::make_unique<juce::AlertWindow> (title, "This session has changes that will be replaced by " + what + ". This cannot be undone.",
                                                       juce::MessageBoxIconType::WarningIcon, owner);
    window->addButton ("Save, then load", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Discard changes", 2);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    return window;
}

// Shows it, unless the editor is already asking. The callbacks must check that the editor is still alive.
inline void ask (juce::Component::SafePointer<juce::AlertWindow>& slot, const juce::String& title, const juce::String& what,
                 juce::Component* owner, std::function<void()> saveThenLoad, std::function<void()> discard)
{
    if (slot != nullptr)
        return;

    auto* window = createWindow (title, what, owner).release();
    slot = window;
    window->enterModalState (true, juce::ModalCallbackFunction::create (
                                       [save = std::move (saveThenLoad), drop = std::move (discard)] (int result)
                                       {
                                           if (result == 1)
                                               save();
                                           else if (result == 2)
                                               drop();
                                       }),
                             true);
}
} // namespace unsaved
