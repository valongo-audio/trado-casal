#include "PluginEditor.h"
#include "PartRepeat.h"
#include "Parts.h"
#include "SongFamilies.h"

// The TradoEditor members behind the parts: the song bar (one block per part) and what it shows, selecting, adding (empty, variation, fill,
// break and transitions), duplicating, deleting, moving, copying, clearing and renaming a part, and the menu of the part's actions. The rest of the editor is
// in PluginEditor.cpp and the Editor*.cpp files.

namespace
{
// The hits of a part as the block draws them: one column per step of its first bar, each the share of the busiest column, the later bars folded onto it
// (the part's "average bar"). An empty part has none.
std::vector<float> densityOf (const trado::Pattern& pattern, int slot)
{
    const int steps = pattern.getNumStepsAt (slot);
    const int columns = std::min (steps, trado::partblocks::stepsPerBar (pattern.getPatternRateAt (slot)));
    std::vector<int> count (static_cast<std::size_t> (std::max (columns, 1)), 0);
    int busiest = 0;

    for (int row = 0, rows = pattern.getNumRows(); row < rows; ++row)
        for (int step = 0; step < steps; ++step)
            if (pattern.getCellAt (slot, row, step).on)
                busiest = std::max (busiest, ++count[static_cast<std::size_t> (step % columns)]);

    std::vector<float> density;

    if (busiest == 0)
        return density;

    for (const int c : count)
        density.push_back (static_cast<float> (c) / static_cast<float> (busiest));

    return density;
}
} // namespace

// The blocks: the name, its bars (the part's length at its rate in whole bars, until E61.7 gives the song a field of its own), the hits of its bar and its
// style (the Drummer's, or "Sequencer" when it has steps and no recipe).
void TradoEditor::updateSongBar()
{
    const auto& pattern = processorRef.getPattern();
    const auto& drummerState = processorRef.getDrummerState();
    const auto& library = drummerPanel.getLibrary();
    const int count = pattern.getNumParts();

    std::vector<trado::ui::SongBarPart> parts;
    parts.reserve (static_cast<std::size_t> (count));
    std::string sig;

    for (int slot = 0; slot < count; ++slot)
    {
        trado::ui::SongBarPart part;
        const auto& name = pattern.getPatternName (slot);
        part.name = name.empty() ? "Part " + juce::String (slot + 1) : juce::String::fromUTF8 (name.c_str());
        part.kind = songbar::kindFromName (part.name.toStdString());
        part.bars = trado::partblocks::songBars (pattern, slot);
        part.naturalBars = trado::partblocks::naturalBars (pattern, slot);
        part.density = densityOf (pattern, slot);

        if (drummerState.hasRecipe (slot))
        {
            const auto& id = drummerState.recipe (slot).style;
            const auto* entry = library.find (id);
            part.style = juce::String::fromUTF8 ((entry == nullptr ? id : entry->style.name.empty() ? entry->style.id : entry->style.name).c_str());
        }
        else if (pattern.hasSteps (slot))
            part.style = "Sequencer";

        sig += part.name.toStdString() + "|" + std::to_string (part.bars) + "/" + std::to_string (part.naturalBars) + "|" + std::to_string (static_cast<int> (part.kind)) + "|" + part.style.toStdString() + "|";

        for (const float d : part.density)
            sig += std::to_string (static_cast<int> (d * 20.0f)) + ",";

        sig += "\n";
        parts.push_back (std::move (part));
    }

    if (sig != shownBarSig)
    {
        shownBarSig = sig;
        songBar.setParts (std::move (parts));
    }

    updateSongBarStatus();
    refreshSongView();
}

// What the bar says of the song's state. The part on screen is the chosen one; while the host plays and another part sounds, the chosen one is also the one
// that waits for its turn (dashed, "next": choosing a part asks for it, and the switch mode says when it enters); the sounding one shows how far through it
// the track that follows the part's length and rate has got.
void TradoEditor::updateSongBarStatus()
{
    const auto& pattern = processorRef.getPattern();
    const int selected = pattern.getSelectedPattern();
#if TRADO_UI_SNAPSHOT
    const int playing = playingOverride != -2 ? playingOverride : processorRef.getPlayingPattern();
    const bool running = playing >= 0 && (playingOverride != -2 || ticksSinceBlock < 10); // the audio thread stops reporting when the host stops calling it
#else
    const int playing = processorRef.getPlayingPattern();
    const bool running = playing >= 0 && ticksSinceBlock < 10; // the audio thread stops reporting when the host stops calling it
#endif

    songbar::Status status;
    status.selected = selected;

    if (running)
    {
        status.playing = playing;

        if (playing != selected)
            status.waiting = selected;

        for (int voice = 0, rows = pattern.getNumRows(); voice < rows; ++voice)
            if (pattern.getTrackLength (voice) == trado::tracklen::kFollowPattern && pattern.getTrackRate (voice) == trado::rate::kFollowPattern)
            {
                const int bar = trado::partblocks::stepsPerBar (pattern.getPatternRateAt (playing));
                status.progress = songbar::progressOf (static_cast<double> (std::max (processorRef.getTrackStep (voice), 0)) / bar, trado::partblocks::naturalBars (pattern, playing));
                break;
            }
    }

    songBar.setStatus (status);

    if (songView != nullptr)
        songView->setStatus (status);
}

void TradoEditor::selectPattern (int slot)
{
    auto& pattern = processorRef.getPattern();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || ! trado::isValidPatternSlot (slot) || slot >= pattern.getNumParts() || slot == pattern.getSelectedPattern())
        return;

    grid.clearSelection(); // a range of steps belongs to the pattern it was made in
    processorRef.setSelectedPatternFromEditor (slot);
    lastSelectedPattern = pattern.getSelectedPattern();
    rateBox.syncFromPattern();
    grid.syncFromPattern();
    ccLanesView.syncFromPattern();
    generatePanel.sync();
    syncLengthBox();
    syncPages();
    updateSongBar();
    updateUndoButtons();
    grid.repaint();
    ccLanesView.repaint();
}

bool TradoEditor::stepPart (int direction)
{
    auto& pattern = processorRef.getPattern();
    const int from = pattern.getSelectedPattern();
    const int to = from + (direction < 0 ? -1 : 1);

    if (direction == 0 || to < 0 || to >= pattern.getNumParts())
        return false; // stops at the ends

    selectPattern (to); // refuses while an edit or a Drummer gesture is open
    return pattern.getSelectedPattern() == to;
}

void TradoEditor::copyPatternTo (int target)
{
    auto& pattern = processorRef.getPattern();
    const int source = pattern.getSelectedPattern();

    if (undoDepth > 0 || target == source || ! trado::isValidPatternSlot (target))
        return;

    selectPattern (target); // the copy is an edit of the target: it is undone from there
    beginUndoEdit();
    pattern.copyPattern (source, target);
    endUndoEdit();
    syncLengthBox();
    syncPages();
    grid.syncFromPattern();
    updateSongBar();
}

void TradoEditor::clearPattern()
{
    if (undoDepth > 0)
        return;

    beginUndoEdit();
    processorRef.getPattern().clear();
    endUndoEdit();
    grid.syncFromPattern();
    updateSongBar();
}

juce::PopupMenu TradoEditor::buildPatternMenu()
{
    auto& pattern = processorRef.getPattern();
    const int selected = pattern.getSelectedPattern();
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto letter = [] (int slot) { return juce::String (slot + 1); };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Copy part " + letter (selected) + " to");

    for (int slot = 0; slot < pattern.getNumParts(); ++slot)
        if (slot != selected)
        {
            const auto& name = pattern.getPatternName (slot);
            menu.addItem (letter (slot) + (name.empty() ? juce::String() : "  " + juce::String::fromUTF8 (name.c_str())) + (pattern.hasSteps (slot) ? "  (replaces its steps)" : ""),
                          true, false, [self, slot] { if (self != nullptr) self->copyPatternTo (slot); });
        }

    menu.addSeparator();
    menu.addItem ("Clear part " + letter (selected), true, false, [self] { if (self != nullptr) self->clearPattern(); });

    menu.addItem ("Rename part " + letter (selected) + "...", true, false, [self, selected] { if (self != nullptr) self->renamePattern (selected); });
    menu.addSeparator();
    menu.addSectionHeader ("A change of part takes effect at");

    for (int mode = 0; mode < trado::patswitch::kCount; ++mode)
        menu.addItem (trado::patswitch::kLabels[static_cast<std::size_t> (mode)], true, pattern.getSwitchMode() == mode,
                      [self, mode] { if (self != nullptr) self->processorRef.getPattern().setSwitchMode (mode); });

    return menu;
}

void TradoEditor::renamePattern (int slot)
{
    if (! trado::isValidPatternSlot (slot))
        return;

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto letter = juce::String (slot + 1);
    askText ("Rename part " + letter, "Name of part " + letter + " (empty = no name, saved with the project):",
             juce::String::fromUTF8 (processorRef.getPattern().getPatternName (slot).c_str()), [self, slot] (juce::String name)
    {
        if (self == nullptr)
            return;

        self->processorRef.getPattern().setPatternName (slot, name.trim().toStdString());
        self->updateSongBar();
    });
}

// Repeat: `bars` is a field of the song, outside the part's undo history (like its name and its place): choosing x1 again puts it back.
void TradoEditor::setPartBars (int slot, int bars)
{
    auto& pattern = processorRef.getPattern();

    if (slot < 0 || slot >= pattern.getNumParts() || ! pattern.setPartBarsAt (slot, bars))
        return;

    updateSongBar();
}

void TradoEditor::askPartBars (int slot)
{
    auto& pattern = processorRef.getPattern();

    if (slot < 0 || slot >= pattern.getNumParts())
        return;

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    askText ("Bars of part " + juce::String (slot + 1), "Bars this part lasts in Song mode (1 to " + juce::String (songbar::kMaxPartBars) + "):",
             juce::String (trado::partblocks::songBars (pattern, slot)), [self, slot] (juce::String text)
    {
        const int bars = songbar::parseBars (text.toStdString());

        if (self != nullptr && bars > 0)
            self->setPartBars (slot, bars);
    });
}

// --- The song bar's operations  ---------------------------------------------------------------------------------------

void TradoEditor::afterPartsChanged (int newSelected)
{
    auto& pattern = processorRef.getPattern();
    grid.clearSelection();
    pattern.setSelectedPattern (std::clamp (newSelected, 0, pattern.getNumParts() - 1));
    processorRef.syncLinkObservedPart(); // structural part/song changes do not drag Casal
    lastSelectedPattern = pattern.getSelectedPattern();
    rateBox.syncFromPattern();
    grid.syncFromPattern();
    ccLanesView.syncFromPattern();
    generatePanel.sync();
    syncLengthBox();
    syncPages();
    updateSongBar();
    updateUndoButtons();
    grid.repaint();
    ccLanesView.repaint();
}

void TradoEditor::addPart()
{
    addPart (AddPart::empty);
}

// "+ Part": the new part goes right behind the chosen one  and becomes the chosen one.
bool TradoEditor::addPart (AddPart what)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return false;

    namespace pb = trado::partblocks;
    auto& pattern = processorRef.getPattern();
    auto& state = processorRef.getDrummerState();
    auto& stacks = processorRef.editorMemory.undoStacks;
    const int chosen = pattern.getSelectedPattern();

    const auto* style = [&]() -> const trado::style::Style*
    {
        const auto* entry = state.hasRecipe (chosen) ? drummerPanel.getLibrary().find (state.recipe (chosen).style) : nullptr;
        return entry != nullptr ? &entry->style : nullptr;
    }();

    int at = -1;
    juce::String note;

    switch (what)
    {
        case AddPart::empty: at = trado::parts::insertBlankAfter (pattern, state, stacks, chosen); break;
        case AddPart::variation: at = pb::addVariation (pattern, state, stacks, chosen, style); break;
        case AddPart::breakStop: at = pb::addBlock (pattern, state, stacks, chosen, pb::Block::breakStop); break;
        case AddPart::clapRoll: at = pb::addBlock (pattern, state, stacks, chosen, pb::Block::clapRoll); break;
        case AddPart::tomBreak: at = pb::addBlock (pattern, state, stacks, chosen, pb::Block::tomBreak); break;
        case AddPart::build: at = pb::addBlock (pattern, state, stacks, chosen, pb::Block::build); break;
        case AddPart::rimRoll: at = pb::addBlock (pattern, state, stacks, chosen, pb::Block::rimRoll); break;
        case AddPart::fill:
        {
            const auto made = pb::addFill (pattern, state, stacks, chosen, style);
            at = made.slot;

            if (at >= 0 && ! made.drewFill)
                note = "This style has no fill of a whole bar at this pad point: the new part is the groove, one bar long";

            break;
        }
    }

    if (at < 0)
        return false;

    afterPartsChanged (at);

    if (note.isNotEmpty())
        bottomPanel.showTransient (note);

    return true;
}

void TradoEditor::duplicatePart (int slot)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    auto& pattern = processorRef.getPattern();
    const int copy = trado::parts::duplicate (pattern, processorRef.getDrummerState(), processorRef.editorMemory.undoStacks, slot < 0 ? pattern.getSelectedPattern() : slot);

    if (copy >= 0)
    {
        std::vector<std::string> taken = trado::partblocks::namesOf (pattern);
        taken.erase (taken.begin() + copy); // the copy's own name is the one it is numbered from
        pattern.setPatternName (copy, trado::partblocks::nextCopyName (pattern.getPatternName (copy), taken)); // "Verse" -> "Verse 2"
        afterPartsChanged (copy);
    }
}

bool TradoEditor::movePart (int direction, int slot)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return false;

    auto& pattern = processorRef.getPattern();
    const int to = trado::parts::move (pattern, processorRef.getDrummerState(), processorRef.editorMemory.undoStacks, slot < 0 ? pattern.getSelectedPattern() : slot, direction);

    if (to < 0)
        return false;

    afterPartsChanged (to); // the selection follows the part
    return true;
}

// Dragging a block: the part is swapped along the song to its new place and stays chosen.
void TradoEditor::movePartTo (int from, int to)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    auto& pattern = processorRef.getPattern();
    const int count = pattern.getNumParts();

    if (from == to || from < 0 || to < 0 || from >= count || to >= count)
        return;

    const int step = to > from ? 1 : -1;
    int at = from;

    for (; at != to; at += step)
        if (trado::parts::move (pattern, processorRef.getDrummerState(), processorRef.editorMemory.undoStacks, at, step) < 0)
            break;

    afterPartsChanged (at);
}

void TradoEditor::deletePart (int slot)
{
    auto& pattern = processorRef.getPattern();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || ! trado::parts::canRemove (pattern))
        return;

    if (slot < 0)
        slot = pattern.getSelectedPattern();

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto doDelete = [self, slot]
    {
        if (self == nullptr)
            return;

        auto& p = self->processorRef.getPattern();
        const int selected = p.getSelectedPattern();

        if (trado::parts::remove (p, self->processorRef.getDrummerState(), self->processorRef.editorMemory.undoStacks, slot))
            self->afterPartsChanged (selected > slot ? selected - 1 : std::min (selected, p.getNumParts() - 1)); // the chosen part stays chosen unless it is the one deleted
    };

    if (! pattern.hasSteps (slot) && pattern.getPatternName (slot).empty())
    {
        doDelete();
        return;
    }

    const auto name = pattern.getPatternName (slot);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Delete part " + juce::String (slot + 1),
                                        "Delete part " + juce::String (slot + 1) + (name.empty() ? juce::String() : " (" + juce::String::fromUTF8 (name.c_str()) + ")")
                                            + "? Its steps, name and Drummer settings are lost; it cannot be undone.",
                                        "Delete", "Cancel", this, juce::ModalCallbackFunction::create ([doDelete] (int result) { if (result == 1) doDelete(); }));
}

// "+ Part": each item is a title with a line under it; "Transition" opens a submenu. The items that need a Drummer part or a role the kit
// has are disabled when the chosen part or the kit cannot give it.
void TradoEditor::showAddPartMenu (juce::Rectangle<int> anchor)
{
    namespace pb = trado::partblocks;
    const auto& pattern = processorRef.getPattern();
    const auto& state = processorRef.getDrummerState();
    const int chosen = pattern.getSelectedPattern();
    const bool room = trado::parts::canAdd (pattern);

    const auto label = [&pattern] (int slot)
    {
        const auto& name = pattern.getPatternName (slot);
        return name.empty() ? "part " + juce::String (slot + 1) : juce::String::fromUTF8 (name.c_str());
    };

    const auto* entry = state.hasRecipe (chosen) ? drummerPanel.getLibrary().find (state.recipe (chosen).style) : nullptr;
    const bool derive = room && pb::canDerive (pattern, state, chosen, entry != nullptr ? &entry->style : nullptr);

    namespace theme = trado::theme;
    juce::PopupMenu menu;
    menu.addSectionHeader (room ? "ADD A PART AFTER " + label (chosen).toUpperCase() : juce::String ("THE SONG HAS 32 PARTS, THE MOST THERE CAN BE"));

    const auto add = [&menu] (int id, bool enabled, const juce::String& title, const juce::String& hint)
    {
        juce::PopupMenu::Item it;
        it.itemID = id;
        it.isEnabled = enabled;
        it.customComponent = new trado::ui::PartMenuItem (title, hint, theme::text, theme::textDim, theme::accent);
        menu.addItem (std::move (it));
    };

    add (1, room, "Empty part", "Same rows and kit, no steps");
    add (2, derive, "Variation of " + label (chosen), derive ? "Same style, busier: pad moves right" : "Needs a part with a Drummer style");
    add (3, derive, "Fill from " + label (chosen), derive ? "1 bar: the style's bar fill" : "Needs a part with a Drummer style");
    add (4, room && pb::blockAvailable (pattern, pb::Block::breakStop), "Break / Stop", "Hits on 1, silence, crash back in");

    juce::PopupMenu transitions;
    transitions.addItem (10, "Clap roll", room && pb::blockAvailable (pattern, pb::Block::clapRoll));
    transitions.addItem (11, "Tom break", room && pb::blockAvailable (pattern, pb::Block::tomBreak));
    transitions.addItem (12, "Build", room && pb::blockAvailable (pattern, pb::Block::build));
    transitions.addItem (13, "Rim roll", room && pb::blockAvailable (pattern, pb::Block::rimRoll));

    juce::PopupMenu::Item transition;
    transition.isEnabled = room;
    transition.customComponent = new trado::ui::PartMenuItem ("Transition", juce::String::fromUTF8 ("Clap roll \xc2\xb7 Tom break \xc2\xb7 Build \xc2\xb7 Rim roll"), theme::text, theme::textDim, theme::accent, true);
    transition.subMenu.reset (new juce::PopupMenu (transitions));
    menu.addItem (std::move (transition));

    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (anchor.isEmpty() ? songBar.localAreaToGlobal (songBar.addBounds()) : anchor).withMinimumWidth (330),
                                         [safe = juce::Component::SafePointer<TradoEditor> (this)] (int result)
                                         {
                                             if (safe == nullptr || result == 0)
                                                 return;

                                             static constexpr AddPart kOf[] = { AddPart::empty, AddPart::variation, AddPart::fill, AddPart::breakStop };
                                             static constexpr AddPart kTransitions[] = { AddPart::clapRoll, AddPart::tomBreak, AddPart::build, AddPart::rimRoll };

                                             if (result >= 1 && result <= 4)
                                                 safe->addPart (kOf[result - 1]);
                                             else if (result >= 10 && result <= 13)
                                                 safe->addPart (kTransitions[result - 10]);
                                         });
}

// Right click on a block: the operations of that part, whichever part is chosen. Clear is an edit of the part, so it chooses it first.
void TradoEditor::showPartContextMenu (int slot, juce::Rectangle<int> anchor)
{
    const auto& pattern = processorRef.getPattern();

    if (slot < 0 || slot >= pattern.getNumParts())
        return;

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    juce::PopupMenu menu;
    menu.addItem ("Rename...", [self, slot] { if (self != nullptr) self->renamePattern (slot); });
    menu.addItem ("Duplicate", trado::parts::canAdd (pattern), false, [self, slot] { if (self != nullptr) self->duplicatePart (slot); });
    menu.addSeparator();
    menu.addItem (trado::ui::partrepeat::makeItem (pattern.getPartBarsAt (slot), trado::partblocks::naturalBars (pattern, slot), {},
                                                   [self, slot] (int bars) { if (self != nullptr) self->setPartBars (slot, bars); },
                                                   [self, slot] { if (self != nullptr) self->askPartBars (slot); }));
    menu.addSeparator();
    menu.addItem ("Move earlier", slot > 0, false, [self, slot] { if (self != nullptr) self->movePart (-1, slot); });
    menu.addItem ("Move later", slot + 1 < pattern.getNumParts(), false, [self, slot] { if (self != nullptr) self->movePart (1, slot); });
    menu.addSeparator();
    menu.addItem ("Clear", [self, slot]
    {
        if (self == nullptr)
            return;

        self->selectPattern (slot);
        self->clearPattern();
    });
    menu.addItem ("Delete...", trado::parts::canRemove (pattern), false, [self, slot] { if (self != nullptr) self->deletePart (slot); });
    trado::ui::menus::show (menu, *this, juce::PopupMenu::Options().withTargetScreenArea (anchor.isEmpty() ? songBar.localAreaToGlobal (songBar.blockBounds (slot).toNearestInt()) : anchor));
}

// --- The expanded song bar  ---------------------------------------------------------------------------------------

// What the expanded view shows: the blocks of the bar, a row per family of the kit with the hits of each part, and the Style row (recipe's style and pad point).
trado::ui::SongViewModel TradoEditor::buildSongViewModel() const
{
    namespace sf = trado::songfamilies;
    const auto& pattern = processorRef.getPattern();
    const auto& drummerState = processorRef.getDrummerState();
    const auto& library = drummerPanel.getLibrary();
    const int count = pattern.getNumParts();

    trado::ui::SongViewModel m;
    m.songName = juce::String::fromUTF8 (drummerState.song.name.c_str());
    m.parts = songBar.getParts();
    m.totalBars = sf::totalBars (pattern);
    m.canAddPart = trado::parts::canAdd (pattern);

    // The family colours match the piece strip.
    const auto colourOf = [] (sf::Family f)
    {
        using P = trado::style::Piece;
        switch (f)
        {
            case sf::Family::kick:    return trado::drummerui::PieceStrip::pieceColour (static_cast<int> (P::kick));
            case sf::Family::snare:   return trado::drummerui::PieceStrip::pieceColour (static_cast<int> (P::snare));
            case sf::Family::hats:    return trado::drummerui::PieceStrip::pieceColour (static_cast<int> (P::hihat));
            case sf::Family::toms:    return trado::drummerui::PieceStrip::pieceColour (static_cast<int> (P::toms));
            case sf::Family::cymbals: return trado::drummerui::PieceStrip::pieceColour (static_cast<int> (P::ride));
            case sf::Family::perc:    return trado::drummerui::PieceStrip::pieceColour (static_cast<int> (P::perc));
        }
        return juce::Colours::grey;
    };

    for (const auto& fr : sf::familiesOf (pattern))
    {
        trado::ui::SongViewFamily f;
        f.name = sf::familyName (fr.family);
        f.detail = juce::String::fromUTF8 (fr.detail.c_str());
        f.colour = colourOf (fr.family);

        for (int slot = 0; slot < count; ++slot)
            f.cells.push_back (sf::hitsOf (pattern, slot, fr.rows));

        m.families.push_back (std::move (f));
    }

    for (int slot = 0; slot < count; ++slot)
    {
        trado::ui::SongViewStyle st;

        if (drummerState.hasRecipe (slot))
        {
            const auto& r = drummerState.recipe (slot);
            const auto* entry = library.find (r.style);
            st.hasRecipe = true;
            st.style = juce::String::fromUTF8 ((entry == nullptr ? r.style : entry->style.name.empty() ? entry->style.id : entry->style.name).c_str());
            st.x = static_cast<float> (r.complexity);
            st.y = static_cast<float> (r.intensity);
        }

        m.styles.push_back (std::move (st));
    }

    return m; // linkText stays empty: Trado does not read the Link bus yet
}

void TradoEditor::refreshSongView()
{
    if (songView == nullptr)
        return;

    songView->setBackLabel (drummerView ? "DRUMMER" : "SEQUENCER");
    songView->setModel (buildSongViewModel());
}

void TradoEditor::openSongView()
{
    if (songView != nullptr)
        return;

    songView = std::make_unique<trado::ui::SongView>();
    auto& v = *songView;
    v.setColours (songBar.getColours());
    v.onSelect = [this] (int slot) { selectPattern (slot); };
    v.onRename = [this] (int slot) { renamePattern (slot); };
    v.onContext = [this] (int slot)
    {
        if (songView != nullptr)
            showPartContextMenu (slot, songView->localAreaToGlobal (songView->blockBounds (slot).toNearestInt()));
    };
    v.onMove = [this] (int from, int to) { movePartTo (from, to); };
    v.onAddPart = [this] (juce::Rectangle<int> area) { showAddPartMenu (area); };
    v.onCollapse = [this] { closeSongView(); };
    v.onOpenPart = [this] (int slot)
    {
        selectPattern (slot);
        closeSongView();
    };
    v.onChooseStyle = [this] (int slot, juce::Rectangle<int>)
    {
        selectPattern (slot); // the style window works on the chosen part
        drummerPanel.chooseStyleFromBar();
    };
    v.onReroll = [this] (int slot)
    {
        selectPattern (slot);
        drummerPanel.rerollFromBar();
        updateSongBar();
    };
    addAndMakeVisible (v);
    v.setBounds (getLocalBounds().withTrimmedTop (kSongViewTop));
    refreshSongView();
    updateSongBarStatus();
    v.grabKeyboardFocus();
}

void TradoEditor::closeSongView()
{
    if (songView == nullptr)
        return;

    removeChildComponent (songView.get());
    songView.reset();
    grabKeyboardFocus();
}
