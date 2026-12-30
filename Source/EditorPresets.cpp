#include "PluginEditor.h"
#include "DrummerBatch.h"
#include "NoteMaps.h"
#include "Presets.h"
#include "SongFileSave.h"
#include "SongCompanion.h"
#include "SongFileImport.h"

#include <algorithm>
#include <set>

// The TradoEditor members behind the presets: the Presets popup and the songs (the only preset, of 1 to 32 parts, one.tradosong JSON
// format), and note maps and kits (their menu opens from the settings panel). The rest of the editor is in PluginEditor.cpp and the Editor*.cpp files.

// --- Presets window -----------------------------------------------------------------------------------------------------------

namespace
{
/** The name a style id is shown with: the song's own style, else the factory one, else the id as written. */
juce::String styleNameIn (const trado::songfile::SongFile& song, const std::string& id)
{
    for (const auto& embedded : song.styles)
        if (embedded.style.id == id)
            return juce::String::fromUTF8 ((embedded.style.name.empty() ? id : embedded.style.name).c_str());

    if (const auto* entry = trado::style::factoryLibrary().find (id))
        return juce::String::fromUTF8 ((entry->style.name.empty() ? id : entry->style.name).c_str());

    return juce::String::fromUTF8 (id.c_str());
}

/** The style a recipe names: the song's own, else the factory one, else none. */
const trado::style::Style* styleOf (const trado::songfile::SongFile& song, const std::string& id)
{
    for (const auto& embedded : song.styles)
        if (embedded.style.id == id)
            return &embedded.style;

    if (const auto* entry = trado::style::factoryLibrary().find (id))
        return &entry->style;

    return nullptr;
}

/** What the list filters and shows besides the name: the genre (the song's first tag), the bpm, the names of the styles its parts use and
    their feel tags: the tags of those styles without the genre, the tempo words and "electronic" (which every electronic style carries). */
void describe (trado::presetlist::Entry& e, const trado::songfile::SongFile& song)
{
    const std::string genre = song.tags.empty() ? std::string() : song.tags.front();
    e.genre = juce::String::fromUTF8 (genre.c_str());
    e.bpm = song.bpm;
    e.use = juce::String::fromUTF8 (song.use.c_str());
    e.energy = song.energy;
    std::set<std::string> seenStyles;

    // The song's own tags after the genre (the kit family it was written for: drumsynth, tr-909...) filter with the feel tags.
    for (std::size_t i = 1; i < song.tags.size(); ++i)
        e.feel.push_back (song.tags[i]);

    for (const auto& part : song.parts)
    {
        if (! part.recipe || ! seenStyles.insert (part.recipe->style).second)
            continue;

        e.styles.push_back (styleNameIn (song, part.recipe->style));

        if (const auto* st = styleOf (song, part.recipe->style))
            for (const auto& tag : st->tags)
                if (tag != "slow" && tag != "mid" && tag != "fast" && tag != "electronic" && tag != genre
                    && std::find (e.feel.begin(), e.feel.end(), tag) == e.feel.end())
                    e.feel.push_back (tag);
    }
}

/** What the detail column says about each part of a song: its length and what it holds (a style, the steps, or both). */
std::vector<trado::presetlist::PartLine> partLinesOf (const trado::songfile::SongFile& song)
{
    std::vector<trado::presetlist::PartLine> lines;

    for (const auto& part : song.parts)
    {
        trado::presetlist::PartLine line;
        line.name = juce::String::fromUTF8 (part.name.c_str());
        line.steps = part.length;
        line.what = part.recipe ? styleNameIn (song, part.recipe->style) + (part.rows ? " + steps" : "") : juce::String ("sequencer");
        lines.push_back (line);
    }

    return lines;
}
} // namespace

std::vector<PresetPicker::Entry> TradoEditor::listPresets()
{
    std::vector<PresetPicker::Entry> songs;

    // The songs are read again with every listing (the factory ones were parsed once per process), against the factory styles: a song names factory
    // styles or carries its own.
    songLibrary = trado::songfile::loadSongs (songDirectory);
    songLists = trado::presets::loadSongLists (trado::presets::songListsFile (songDirectory));

    for (std::size_t i = 0; i < songLibrary.songs.size(); ++i)
    {
        const auto& t = songLibrary.songs[i];
        PresetPicker::Entry e;
        const auto key = trado::songlists::keyOf (! t.fromUser, t.displayName);
        e.favorite = trado::songlists::isFavorite (songLists, key);
        e.lists = trado::songlists::tagsOf (songLists, key);
        e.name = juce::String::fromUTF8 (t.displayName.c_str());
        e.parts = static_cast<int> (t.value.parts.size());
        e.factory = ! t.fromUser;
        e.index = static_cast<int> (i);
        e.file = t.file;
        e.description = juce::String::fromUTF8 (t.value.description.c_str());
        e.partLines = partLinesOf (t.value);
        describe (e, t.value);
        songs.push_back (e);
    }

    for (const auto& d : songLibrary.discarded)
        if (d.fromUser) // a factory one that does not load is a bug of the build: not listed (showPresetPicker counts it)
        {
            PresetPicker::Entry e;
            e.name = d.file.getFileNameWithoutExtension();
            e.file = d.file;
            e.reason = juce::String::fromUTF8 (d.reason.c_str());
            songs.push_back (e);
        }

    return trado::presetlist::sorted (std::move (songs));
}

void TradoEditor::showPresetPicker()
{
    if (presetPicker != nullptr)
    {
        closeLayer();
        return;
    }

    auto picker = std::make_unique<PresetPicker> ([this] { return listPresets(); });
    picker->onLoad = [this] (const PresetPicker::Entry& e) { loadPresetEntry (e); };
    picker->onDelete = [this] (const PresetPicker::Entry& e) { deletePresetEntryAsk (e); };
    picker->onSaveSong = [this] { saveSongDialog(); };
    picker->onSavePartAsSong = [this] { savePartAsSongDialog(); };
    picker->onLoadFile = [this] { closePresetPicker(); loadSongFileDialog(); };   // the system's dialog takes the focus: the window goes first
    picker->onSaveFile = [this] { closePresetPicker(); saveSongAsDialog(); };
    picker->onToggleFavorite = [this] (const PresetPicker::Entry& e)
    {
        const auto key = trado::songlists::keyOf (e.factory, e.name.toStdString());
        trado::songlists::setFavorite (songLists, key, ! trado::songlists::isFavorite (songLists, key));
        saveSongLists();
    };
    picker->buildRowMenu = [this] (const PresetPicker::Entry& e) { return songRowMenu (e); };
    picker->onClose = [this] { closeLayer(); };
    if (const auto& song = processorRef.getDrummerState().song; ! song.name.empty()) // the window opens on the loaded song
        picker->select (juce::String::fromUTF8 (song.name.c_str()), song.factory);

    picker->setView (processorRef.editorMemory.presetsView); // the search, tags and order as they were left (bug 21)
    picker->onViewChanged = [this] (const trado::presetlist::View& view)
    {
        processorRef.editorMemory.presetsView = view;
        trado::presets::savePresetsView (trado::presets::defaultPresetsViewFile(), view); // a failure only loses it for the next instance
    };
    presetPicker = picker.get();
    openLayer (std::move (picker));

    // The presets of the formats retired by D87 (.xml) are not listed: say so once per opening, or they would just seem lost.
    if (const int retired = trado::presets::countRetiredPresets (songDirectory); retired > 0)
        bottomPanel.showTransient (juce::String (retired) + (retired == 1 ? " preset" : " presets") + " in the old format (.xml) not listed: "
                                   "Trado now keeps songs (.tradosong) and does not read them");

    // A factory song that does not load is not listed (it cannot be fixed from here): say so instead of hiding it.
    int brokenFactory = 0;
    juce::String firstReason;

    for (const auto& d : songLibrary.discarded)
        if (! d.fromUser && brokenFactory++ == 0)
            firstReason = juce::String (d.fileName) + ": " + juce::String::fromUTF8 (d.reason.c_str());

    if (brokenFactory > 0)
    {
        processorRef.logDiag (diaglog::Level::warn, "song.library",
                              "brokenFactory=" + juce::String (brokenFactory) + " first=" + diaglog::quoteField (firstReason));
        bottomPanel.showTransient (juce::String (brokenFactory) + (brokenFactory == 1 ? " factory song" : " factory songs") + " not loaded (" + firstReason + ")");
    }
}

void TradoEditor::saveSongLists()
{
    if (! trado::presets::saveSongLists (trado::presets::songListsFile (songDirectory), songLists))
        bottomPanel.showTransient ("The favourites and lists could not be saved in " + songDirectory.getFullPathName());

    if (presetPicker != nullptr)
        presetPicker->refresh(); // reads the file again, so the stars and the Lists tags follow
}

juce::PopupMenu TradoEditor::songRowMenu (const PresetPicker::Entry& e)
{
    namespace sl = trado::songlists;
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto song = e.name.toStdString();
    const auto key = sl::keyOf (e.factory, song);
    juce::PopupMenu menu;

    if (e.parts <= 0) // a song that does not load is not filed anywhere
    {
        menu.addItem ("Not loadable", false, false, nullptr);
        return menu;
    }

    menu.addItem (sl::isFavorite (songLists, key) ? "Remove from favorites" : "Add to favorites", true, false, [self, key]
    {
        if (self == nullptr)
            return;

        sl::setFavorite (self->songLists, key, ! sl::isFavorite (self->songLists, key));
        self->saveSongLists();
    });
    menu.addSeparator();

    for (const auto& list : songLists.lists)
    {
        const auto name = list.name;
        menu.addItem ("List: " + juce::String::fromUTF8 (name.c_str()), true, sl::contains (songLists, name, key), [self, name, key]
        {
            if (self == nullptr)
                return;

            if (sl::contains (self->songLists, name, key))
                sl::take (self->songLists, name, key);
            else
                sl::add (self->songLists, name, key);

            self->saveSongLists();
        });
    }

    menu.addItem ("New list with this song...", songLists.lists.size() < sl::kMaxLists, false, [self, key]
    {
        if (self == nullptr)
            return;

        self->askText ("New list", "Name of the list (up to 24 characters; \"Favorites\" is reserved). The song goes into it:", {}, [self, key] (juce::String typed)
        {
            if (self == nullptr)
                return;

            const auto name = sl::cleanName (typed.toStdString());

            if (! sl::create (self->songLists, name))
            {
                self->bottomPanel.showTransient ("That name cannot be used for a list (empty, taken, reserved, or there are too many lists)");
                return;
            }

            sl::add (self->songLists, name, key);
            self->saveSongLists();
        });
    });

    if (! songLists.lists.empty())
    {
        juce::PopupMenu manage;

        for (const auto& list : songLists.lists)
        {
            const auto name = list.name;
            juce::PopupMenu one;
            one.addItem ("Rename...", true, false, [self, name]
            {
                if (self == nullptr)
                    return;

                self->askText ("Rename list", "New name of the list:", juce::String::fromUTF8 (name.c_str()), [self, name] (juce::String typed)
                {
                    if (self == nullptr)
                        return;

                    if (! sl::rename (self->songLists, name, typed.toStdString()))
                        self->bottomPanel.showTransient ("That name cannot be used for a list (empty, taken or reserved)");
                    else
                        self->saveSongLists();
                });
            });
            one.addItem ("Delete list", true, false, [self, name]
            {
                if (self == nullptr)
                    return;

                const auto label = juce::String::fromUTF8 (name.c_str());
                auto* alert = new juce::AlertWindow ("Delete list \"" + label + "\"", "The list goes away; the songs in it do not.", juce::MessageBoxIconType::QuestionIcon, self);
                alert->addButton ("Delete", 1);
                alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                alert->enterModalState (true, juce::ModalCallbackFunction::create ([self, name] (int result)
                {
                    if (result == 1 && self != nullptr && sl::remove (self->songLists, name))
                        self->saveSongLists();
                }), true);
            });
            manage.addSubMenu (juce::String::fromUTF8 (name.c_str()), one);
        }

        menu.addSubMenu ("Manage lists", manage);
    }

    return menu;
}

void TradoEditor::closePresetPicker()
{
    if (presetPicker != nullptr)
        closeLayer();
}

void TradoEditor::deletePresetEntryAsk (const PresetPicker::Entry& e)
{
    if (! trado::presetlist::canDelete (e))
    {
        // The button is disabled on a factory song; the Delete key still gets here.
        bottomPanel.showTransient ("\"" + e.name + "\" is a factory song: it cannot be deleted");
        return;
    }

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto file = e.file;
    auto* alert = new juce::AlertWindow ("Delete song", "Delete the song \"" + e.name + "\"? This cannot be undone.", juce::MessageBoxIconType::WarningIcon, this);
    alert->addButton ("Delete", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([self, file] (int result)
    {
        if (result == 1 && self != nullptr)
        {
            if (file.existsAsFile())
                file.deleteFile();

            if (self->presetPicker != nullptr)
                self->presetPicker->refresh();
        }
    }), true);
}

void TradoEditor::askText (const juce::String& title, const juce::String& message, const juce::String& initial, std::function<void (juce::String)> onOk)
{
    auto* alert = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon, this);
    alert->addTextEditor ("text", initial);
    alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([alert, callback = std::move (onOk)] (int result)
    {
        if (result == 1 && callback)
            callback (alert->getTextEditorContents ("text"));
    }), true);
}

// --- Saving songs  -----------------------------------------------------------------------------------------------------

namespace
{
/** What went into a saved song, for the status line: "3 parts: 2 recipes, 1 recipe with its steps". */
juce::String describeSaved (const trado::songfile::SavedCount& c)
{
    const int n = c.recipeParts + c.editedParts + c.manualParts;
    juce::StringArray what;

    if (c.recipeParts > 0)
        what.add (juce::String (c.recipeParts) + (c.recipeParts == 1 ? " recipe" : " recipes"));

    if (c.editedParts > 0)
        what.add (juce::String (c.editedParts) + (c.editedParts == 1 ? " recipe with its steps" : " recipes with their steps"));

    if (c.manualParts > 0)
        what.add (juce::String (c.manualParts) + (c.manualParts == 1 ? " with steps" : " with steps"));

    return juce::String (n) + (n == 1 ? " part" : " parts") + ": " + what.joinIntoString (", ");
}
} // namespace

std::uint64_t TradoEditor::songFingerprint() const
{
    const auto& pattern = processorRef.getPattern();
    std::uint64_t h = 1469598103934665603ull; // FNV-1a
    const auto mix = [&h] (std::uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    mix (static_cast<std::uint64_t> (pattern.getNumParts()));

    for (int slot = 0; slot < pattern.getNumParts(); ++slot)
    {
        mix (static_cast<std::uint64_t> (pattern.getNumStepsAt (slot)));

        for (const char c : pattern.getPatternName (slot))
            mix (static_cast<std::uint64_t> (static_cast<unsigned char> (c)));

        for (int r = 0; r < pattern.getNumRows(); ++r)
            for (int s = 0; s < trado::kMaxSteps; ++s)
                mix (pattern.getRawAt (slot, r, s));
    }

    // What the song says about itself is saved with it too. Nothing is mixed for a song that says nothing, so older projects keep their mark.
    if (const auto& meta = processorRef.getDrummerState().song.meta; ! meta.empty())
    {
        const auto text = [&mix] (const std::string& value)
        {
            for (const char c : value)
                mix (static_cast<std::uint64_t> (static_cast<unsigned char> (c)));

            mix (0);
        };
        text (meta.description);
        text (meta.use);
        mix (static_cast<std::uint64_t> (meta.energy));
        mix (static_cast<std::uint64_t> (meta.bpm));

        for (const auto& tag : meta.tags)
            text (tag);
    }

    return h;
}

bool TradoEditor::songUnchanged() const
{
    const auto& song = processorRef.getDrummerState().song;
    if (song.name.empty()) // the untouched starter style of a new instance is nobody's work
        return processorRef.editorMemory.starter && songFingerprint() == processorRef.editorMemory.starterFingerprint;

    return ! song.unfiled && songFingerprint() == song.savedFingerprint; // the same rule as the * of the status line
}

void TradoEditor::markSongSaved()
{
    processorRef.getDrummerState().song.savedFingerprint = songFingerprint();
    updateSongStatus();
}

void TradoEditor::updateSongStatus()
{
    const auto& song = processorRef.getDrummerState().song;

    if (song.name.empty())
    {
        bottomPanel.setSong ({});
        presetsButton.setStyleName ("Presets", false);
        return;
    }

    const bool changed = song.unfiled || songFingerprint() != song.savedFingerprint;
    const auto name = juce::String::fromUTF8 (song.name.c_str());
    bottomPanel.setSong ("Song: " + name + (song.factory ? " (factory)" : "") + (changed ? " *" : ""));
    presetsButton.setStyleName (name + (changed ? " *" : ""), true);
}

juce::String TradoEditor::currentSongLabel() const
{
    const auto& song = processorRef.getDrummerState().song;
    return song.name.empty() ? juce::String ("No song loaded") : "Song: " + juce::String::fromUTF8 (song.name.c_str()) + (song.factory ? " (factory)" : "");
}

trado::songfile::SongMeta TradoEditor::currentSongMeta()
{
    const auto* entry = currentSongEntry();
    const auto& held = processorRef.getDrummerState().song.meta;
    return held.empty() && entry != nullptr ? trado::songfile::metaOf (entry->value) : held;
}

const trado::songfile::SongEntry* TradoEditor::currentSongEntry()
{
    const auto& memory = processorRef.getDrummerState().song;

    if (memory.name.empty() || memory.unfiled) // a file with the name of an unfiled song is another song
        return nullptr;

    songLibrary = trado::songfile::loadSongs (songDirectory);

    for (const auto& e : songLibrary.songs)
        if (e.fromUser == ! memory.factory
            && (memory.file.empty() ? e.displayName == memory.name : e.file == currentSongFile())) // a file elsewhere is not the library's namesake
            return &e;

    return nullptr;
}

juce::File TradoEditor::currentSongFile() const
{
    const auto path = juce::String::fromUTF8 (processorRef.getDrummerState().song.file.c_str());
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

void TradoEditor::saveSongDialog (std::function<void()> then)
{
    const auto file = currentSongFile();

    if (processorRef.getDrummerState().song.savesToItsFile() && file.existsAsFile())
    {
        if (saveSongToFile (file) && then)
            then();

        return;
    }

    saveSongAsDialog (std::move (then)); // new, factory, from Pazo, pasted, or its file is gone
}

void TradoEditor::saveSongAsDialog (std::function<void()> then)
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto& memory = processorRef.getDrummerState().song;
    auto suggestion = juce::String::fromUTF8 (memory.name.c_str());

    if (suggestion.isEmpty())
        suggestion = "Trado song";
    else if (memory.factory)
        suggestion << " copy";

    auto start = currentSongFile();

    if (! start.existsAsFile())
    {
        songDirectory.createDirectory();
        start = songDirectory.getChildFile (juce::File::createLegalFileName (suggestion) + trado::presets::kSongExtension);
    }

    exportChooser = std::make_unique<juce::FileChooser> ("Save song as", start, juce::String ("*") + trado::presets::kSongExtension);
    exportChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                [self, then] (const juce::FileChooser& chooser)
    {
        if (self == nullptr)
            return;

        const auto file = trado::presets::withSongExtension (chooser.getResult());

        if (file == juce::File())
            return; // cancelled

        self->songFileDirectory = file.getParentDirectory();

        if (self->saveSongToFile (file) && then)
            then();
    });
}

void TradoEditor::songInfoDialog()
{
    using namespace trado::songfile;
    const auto self = juce::Component::SafePointer<TradoEditor> (this);

    // What the dialog starts with: what the current song says about itself.
    const SongMeta start = currentSongMeta();

    static const char* const uses[] = { "", "background", "live", "dance", "rehearsal", "video", "game", "workout", "ceremony", "party", "study", "commercial" };
    juce::StringArray useItems { "(none)" };

    for (std::size_t i = 1; i < std::size (uses); ++i)
        useItems.add (uses[i]);

    if (start.use.empty() == false && ! useItems.contains (juce::String (start.use)))
        useItems.add (juce::String (start.use)); // a use of its own, kept

    juce::StringArray energyItems { "(none)", "1 calm", "2 easy", "3 medium", "4 driving", "5 intense" };

    auto* alert = new juce::AlertWindow ("Song info", "What the Presets window shows and filters by; every field is optional. Save writes it to the file.",
                                         juce::MessageBoxIconType::NoIcon, this);
    alert->addTextEditor ("description", juce::String::fromUTF8 (start.description.c_str()), "Description");
    alert->addTextEditor ("genre", start.tags.empty() ? juce::String() : juce::String (start.tags.front()), "Genre (one word: rock, house...)");
    alert->addComboBox ("use", useItems, "Use");
    alert->addComboBox ("energy", energyItems, "Energy");
    alert->addTextEditor ("bpm", start.bpm > 0 ? juce::String (start.bpm) : juce::String(), "Tempo it was made for (bpm, 30 to 300)");

    juce::StringArray feel;

    for (std::size_t i = 1; i < start.tags.size(); ++i)
        feel.add (juce::String (start.tags[i]));

    alert->addTextEditor ("feel", feel.joinIntoString (", "), "Feel tags (comma separated: dark, driving...)");
    alert->getComboBoxComponent ("use")->setSelectedItemIndex (juce::jmax (0, useItems.indexOf (juce::String (start.use))), juce::dontSendNotification);
    alert->getComboBoxComponent ("energy")->setSelectedItemIndex (juce::jlimit (0, 5, start.energy), juce::dontSendNotification);
    alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    infoWindow = alert;
    infoSongMark = songMark();
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([self, alert] (int result)
    {
        if (result != 1 || self == nullptr || self->songMark() != self->infoSongMark)
            return;

        SongMeta meta;
        meta.description = alert->getTextEditorContents ("description").trim().toStdString();
        meta.tags = tagsFrom (alert->getTextEditorContents ("genre").toStdString() + "," + alert->getTextEditorContents ("feel").toStdString());

        // The genre is the first tag of a song: without one, the first feel tag takes its place (the format has no other way).

        const auto* useBox = alert->getComboBoxComponent ("use");
        meta.use = useBox->getSelectedItemIndex() > 0 ? useBox->getText().toStdString() : std::string();
        meta.energy = alert->getComboBoxComponent ("energy")->getSelectedItemIndex();
        meta.bpm = alert->getTextEditorContents ("bpm").getIntValue();
        meta = sanitised (meta);
        auto& song = self->processorRef.getDrummerState().song;

        if (meta != self->currentSongMeta())
        {
            song.meta = meta;
            song.savedFingerprint = 0; // unsaved changes
            self->updateSongStatus();
        }
    }), true);
}

void TradoEditor::savePartAsSongDialog()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    const auto suggestion = juce::String::fromUTF8 (pattern.getPatternName (slot).c_str());

    askText ("Save part " + juce::String (slot + 1) + " as a song", "Name of the song of 1 part (one with the same name is replaced). It stores this part "
                                                               "as it is saved in a song: its recipe and/or steps, length, name, groove and rate:",
             suggestion, [self, slot] (juce::String name)
    {
        if (self != nullptr)
            self->saveSongNamed (name, slot);
    });
}

bool TradoEditor::saveSongNamed (const juce::String& name, int slot, const trado::songfile::SongMeta* meta)
{
    const auto& pattern = processorRef.getPattern();
    const auto& ds = processorRef.getDrummerState();
    trado::songfile::SavedCount count;
    const bool saved = slot < 0 ? trado::songfile::saveSong (pattern, ds, songDirectory, name, &count, userStyles(), meta)
                                : trado::songfile::savePartAsSong (pattern, ds, slot, songDirectory, name, &count, userStyles(), meta);

    if (! saved)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save song",
                                                "The song could not be saved. Check that the name has letters or numbers and that the folder is writable:\n"
                                                    + songDirectory.getFullPathName(), {}, this);
        return false;
    }

    if (slot < 0) // a whole song saved: it is the current one now (a part saved as a song is not)
    {
        processorRef.getDrummerState().song = { trado::songfile::songNameFrom (name), false, 0 };
        processorRef.getDrummerState().song.file = trado::songfile::songFile (songDirectory, name).getFullPathName().toStdString();

        if (meta != nullptr)
            processorRef.getDrummerState().song.meta = trado::songfile::sanitised (*meta);

        markSongSaved();
    }

    // The list of an open picker shows it at once, and the status line says what went in and where.
    if (presetPicker != nullptr)
        presetPicker->refresh();

    bottomPanel.showTransient ("Saved song \"" + juce::String::fromUTF8 (trado::songfile::songNameFrom (name).c_str()) + "\" (" + describeSaved (count) + ") in "
                               + songDirectory.getFullPathName());
    return true;
}

// --- Song files anywhere on disk  -----------------------------------------------------------------------------------------

bool TradoEditor::saveSongToFile (const juce::File& file)
{
    trado::songfile::SavedCount count;
    const auto meta = currentSongMeta();

    if (! trado::songfile::saveSongToFile (processorRef.getPattern(), processorRef.getDrummerState(), file, &count, userStyles(), &meta))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save", "The song could not be written:\n" + file.getFullPathName(), {}, this);
        return false;
    }

    auto& song = processorRef.getDrummerState().song;
    song = { trado::songfile::songNameFrom (file.getFileNameWithoutExtension()), false, 0 };
    song.meta = meta;
    song.file = file.getFullPathName().toStdString();
    markSongSaved();

    if (presetPicker != nullptr)
        presetPicker->refresh();

    bottomPanel.showTransient ("Saved the song (" + describeSaved (count) + ") to " + file.getFullPathName());
    return true;
}

void TradoEditor::loadSongFileDialog()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);

    exportChooser = std::make_unique<juce::FileChooser> ("Open song", songFileDirectory, juce::String ("*") + trado::presets::kSongExtension);
    exportChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self] (const juce::FileChooser& chooser)
    {
        if (self == nullptr)
            return;

        const auto file = chooser.getResult();
        self->exportChooser.reset();

        if (file != juce::File())
        {
            self->songFileDirectory = file.getParentDirectory();
            self->loadSongFile (file, file.getFileNameWithoutExtension());
        }
    });
}

// --- Loading songs  ----------------------------------------------------------------------------------------------------

void TradoEditor::loadPresetEntry (const PresetPicker::Entry& e)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    if (e.parts <= 0 || e.index < 0 || e.index >= static_cast<int> (songLibrary.songs.size()))
    {
        songNotLoaded (e.name, e.reason);
        return;
    }

    // A copy: the list is read again if the picker refreshes while a dialog is open.
    askLoadSong (songLibrary.songs[static_cast<std::size_t> (e.index)].value, e.name, {}, e.index);
}

void TradoEditor::stepSong (int direction)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    const auto entries = listPresets();
    const auto& loaded = processorRef.getDrummerState().song;
    const auto from = songCursor ? *songCursor : SongRef { juce::String::fromUTF8 (loaded.name.c_str()), loaded.factory };
    const int next = trado::presetlist::stepFrom (entries, processorRef.editorMemory.presetsView, from.name, from.factory, direction);

    if (next < 0)
    {
        bottomPanel.showTransient ("There is no other song in the list: open Presets to change its search or tags");
        return;
    }

    loadPresetEntry (entries[static_cast<std::size_t> (next)]); // it asks first when it has to: a whole song cannot be undone
}

void TradoEditor::loadSongFile (const juce::File& file, const juce::String& label)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    // A file goes through the same tolerant reader as a song a chat returned: text around the JSON, code fences and curly quotes are fine.
    if (file.getSize() > trado::songfile::kMaxSongFileBytes)
    {
        processorRef.logDiag (diaglog::Level::warn, "song.import",
                              "file exceeds max size bytes=" + juce::String (file.getSize()) + " file=" + diaglog::quoteField (file.getFullPathName()));
        importSongText ({}, label);
    }
    else // only a song file is written back by Save: a chat answer in a text file is not
        importSongText (file.loadFileAsString(), label, trado::presets::isSongFile (file) ? file : juce::File());
}

std::unique_ptr<juce::AlertWindow> TradoEditor::createSongChoiceWindow (const juce::String& label, int partNumber)
{
    auto alert = std::make_unique<juce::AlertWindow> ("Load song \"" + label + "\"",
                                                      "This song has 1 part. Replace part " + juce::String (partNumber) + " with it (its steps, length, groove, "
                                                      "rate and Drummer recipe; Cmd+Z brings the steps and the recipe back), or make it the whole song "
                                                      "(every part is replaced; it cannot be undone).",
                                                      juce::MessageBoxIconType::QuestionIcon, this);
    alert->addButton ("Replace part " + juce::String (partNumber), 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Whole song", 2);
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    return alert;
}

std::unique_ptr<juce::AlertWindow> TradoEditor::createSongConfirmWindow (const juce::String& name, int parts)
{
    auto alert = std::make_unique<juce::AlertWindow> ("Load song \"" + name + "\"",
                                                      "This song has " + juce::String (parts) + (parts == 1 ? " part" : " parts") + ": it replaces every part "
                                                      "of the project (steps, names, lengths, grooves, Drummer recipes); the Drummer writes the parts that are only a recipe. "
                                                      "It cannot be undone.",
                                                      juce::MessageBoxIconType::WarningIcon, this);
    alert->addButton ("Load", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    return alert;
}

void TradoEditor::askLoadSong (const trado::songfile::SongFile& t, const juce::String& name, const juce::String& note, int libraryIndex, const juce::File& file)
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const int parts = static_cast<int> (t.parts.size());

    if (songUnchanged()) // nothing of the current song would be lost: switching songs asks nothing (it is saved, or as loaded)
    {
        applyWholeSong (t, note, libraryIndex, file);
        return;
    }

    if (parts == 1) // one part: it can replace the selected part or become the whole song
    {
        const int slot = processorRef.getPattern().getSelectedPattern(); // the part the button names, even if the selection moves meanwhile
        std::optional<SongRef> listed; // a song of the list, as the arrows know it

        if (libraryIndex >= 0 && libraryIndex < static_cast<int> (songLibrary.songs.size()))
            listed = SongRef { name, ! songLibrary.songs[static_cast<std::size_t> (libraryIndex)].fromUser };

        auto* alert = createSongChoiceWindow (name, slot + 1).release();
        alert->enterModalState (true, juce::ModalCallbackFunction::create ([self, t, name, note, slot, libraryIndex, listed, file] (int result)
        {
            if (self == nullptr)
                return;

            if (result == 1)
            {
                if (self->applyPartSong (t, slot, name, note) && listed)
                    self->songCursor = listed;
            }
            else if (result == 2)
                self->confirmReplaceWholeSong (t, name, note, libraryIndex, file);
        }), true);
        return;
    }

    confirmReplaceWholeSong (t, name, note, libraryIndex, file);
}

void TradoEditor::confirmReplaceWholeSong (const trado::songfile::SongFile& t, const juce::String& name, const juce::String& note, int libraryIndex, const juce::File& file)
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const int parts = static_cast<int> (t.parts.size());

    auto* ask = new juce::AlertWindow ("Load song \"" + name + "\"",
                                       "This session has changes that will be replaced by \"" + name + "\" (" + juce::String (parts)
                                           + " parts). This cannot be undone.",
                                       juce::MessageBoxIconType::WarningIcon, this);
    ask->addButton ("Save, then load", 1, juce::KeyPress (juce::KeyPress::returnKey));
    ask->addButton ("Discard changes", 2);
    ask->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    ask->enterModalState (true, juce::ModalCallbackFunction::create ([self, t, note, libraryIndex, file] (int result)
    {
        if (self == nullptr || result == 0) return;
        const auto load = [self, t, note, libraryIndex, file]
        {
            if (self != nullptr) self->applyWholeSong (t, note, libraryIndex, file);
        };
        if (result == 2) return load();
        if (result == 1) self->saveSongDialog (load);
    }), true);
}

namespace
{
/** The first finding of a plan that did not stop it, for the status line ("" when none). */
juce::String firstWarning (const trado::drummer::batch::BatchResult& result)
{
    juce::String out = result.warnings.empty() ? juce::String() : " - " + juce::String::fromUTF8 (result.warnings.front().c_str());

    if (! result.unmapped.empty()) // instruments the kit has no row for: they do not sound and are kept
    {
        juce::String names;

        for (const auto& u : result.unmapped)
            names << (names.isEmpty() ? "" : ", ") << juce::String::fromUTF8 (u.key.c_str());

        out << " - " << juce::String (static_cast<int> (result.unmapped.size())) << (result.unmapped.size() == 1 ? " instrument has" : " instruments have") << " no row (" << names
            << "): kept, add the row from the row menu";
    }

    return out;
}
} // namespace

void TradoEditor::askNewSong()
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    const auto& pattern = processorRef.getPattern();
    bool anything = false;

    for (int slot = 0; slot < pattern.getNumParts() && ! anything; ++slot)
        anything = pattern.hasSteps (slot);

    if (! anything || songUnchanged())
    {
        newSong();
        return;
    }

    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    auto* alert = new juce::AlertWindow ("New song", "Every part is replaced by one empty part, with the default groove and track settings. It cannot be undone.",
                                         juce::MessageBoxIconType::WarningIcon, this);
    alert->addButton ("New song", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([self] (int result)
    {
        if (result == 1 && self != nullptr)
            self->newSong();
    }), true);
}

void TradoEditor::newSong()
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    auto& pattern = processorRef.getPattern();
    auto& state = processorRef.getDrummerState();

    for (int slot = 0; slot < trado::kNumPatterns; ++slot)
        trado::parts::blankPart (pattern, state, processorRef.editorMemory.undoStacks, slot);

    state.songStyles.clear();
    state.keptStyles.clear();
    state.unmapped.clear();
    state.song = {};
    songCursor.reset();
    pattern.setNumParts (1);
    pattern.setSelectedPattern (0);
    trado::rows::resetTrackSettings (pattern);

    // A new song starts clean: no mute, solo or hidden track either (the kit change keeps those; this does not), the first track selected, the first page.
    for (int r = 0, n = pattern.getNumRows(); r < n; ++r)
    {
        pattern.setMute (r, false);
        pattern.setSolo (r, false);
        pattern.setHidden (r, false);
    }

    grid.setSelectedVoice (0);
    grid.setPage (0);
    afterPartsChanged (0);
    drummerPanel.sync();
    markSongSaved();
    bottomPanel.showTransient ("New song: one empty part");
}

// New song, guided: File > New song opens the sheet over the editor. Start empty is the New song of before (askNewSong); Create song builds the
// song of the three choices (NewSongBuilder.h), sets the note map if another one was chosen and loads the song as any song (applyWholeSong).
void TradoEditor::openNewSongSheet()
{
    if (newSongSheet != nullptr)
        return;

    closeSongView();
    refreshUserNoteMaps();
    const int bpm = processorRef.isBpmKnown() ? static_cast<int> (std::lround (processorRef.getLastBpm())) : 0;
    newSongSheet = std::make_unique<trado::ui::NewSongSheet> (songBar.getColours(), trado::style::factoryLibrary(), bpm, trado::notemap::factoryMaps(), userNoteMaps,
                                                              noteMapName().toStdString());
    auto& sheet = *newSongSheet;
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    sheet.onClose = [self] { if (self != nullptr) self->closeNewSongSheet(); };
    sheet.onStartEmpty = [self]
    {
        if (self == nullptr)
            return;

        self->closeNewSongSheet();
        self->askNewSong();
    };
    sheet.onCreate = [self] { if (self != nullptr) self->createGuidedSong(); };
    sheet.onFactory = [self]
    {
        if (self == nullptr)
            return;

        self->closeNewSongSheet();
        self->showPresetPicker();
    };
    addAndMakeVisible (sheet);
    sheet.setBounds (getLocalBounds());
    sheet.toFront (true);
    sheet.grabKeyboardFocus();
}

void TradoEditor::closeNewSongSheet()
{
    if (newSongSheet == nullptr)
        return;

    removeChildComponent (newSongSheet.get());
    // The sheet may be inside one of its own callbacks: it is deleted at the next turn of the message loop.
    juce::MessageManager::callAsync ([sheet = std::shared_ptr<trado::ui::NewSongSheet> (std::move (newSongSheet))] {});
    grabKeyboardFocus();
}

void TradoEditor::createGuidedSong()
{
    if (newSongSheet == nullptr)
        return;

    const auto choice = newSongSheet->choice (static_cast<std::uint32_t> (juce::Random::getSystemRandom().nextInt (0x7fffffff)) + 1u);
    const auto built = trado::newsong::build (choice, trado::style::factoryLibrary());
    const auto kit = newSongSheet->kit() != nullptr ? std::make_shared<trado::ui::KitChoice> (*newSongSheet->kit()) : std::shared_ptr<trado::ui::KitChoice>();
    const bool alsoCasal = newSongSheet->alsoCasal();
    const int casalRoot = newSongSheet->casalRoot();
    const bool casalMinor = newSongSheet->casalMinor();

    if (! built)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "New song", "The song could not be made with these choices.");
        return;
    }

    closeNewSongSheet();
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto apply = [self, built = std::make_shared<trado::newsong::Built> (*built), kit, alsoCasal, casalRoot, casalMinor]
    {
        if (self != nullptr)
            self->loadGuidedSong (*built, kit.get(), alsoCasal, casalRoot, casalMinor);
    };

    const auto& pattern = processorRef.getPattern();
    bool anything = false;

    for (int slot = 0; slot < pattern.getNumParts() && ! anything; ++slot)
        anything = pattern.hasSteps (slot);

    if (! anything)
    {
        apply();
        return;
    }

    auto* alert = createSongConfirmWindow (juce::String::fromUTF8 (built->name.c_str()), static_cast<int> (built->partNames.size())).release();
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([apply] (int result) { if (result == 1) apply(); }), true);
}

#if TRADO_UI_SNAPSHOT
void TradoEditor::createGuidedSongForSnapshot()
{
    const auto choice = newSongSheet->choice (1);
    const auto built = trado::newsong::build (choice, trado::style::factoryLibrary());
    const auto kit = newSongSheet->kit() != nullptr ? std::make_shared<trado::ui::KitChoice> (*newSongSheet->kit()) : std::shared_ptr<trado::ui::KitChoice>();
    closeNewSongSheet();

    if (built)
        loadGuidedSong (*built, kit.get(), false, 0, true);
}
#endif

void TradoEditor::loadGuidedSong (const trado::newsong::Built& built, const trado::ui::KitChoice* kit, bool alsoCasal, int casalRoot, bool casalMinor)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    const auto result = trado::songfile::importSong (built.text);

    if (! result.parsed || ! result.report.ok())
    {
        songNotLoaded (juce::String::fromUTF8 (built.name.c_str()), "the song of the sheet is not valid");
        return;
    }

    // The map the tracks follow now stays unless the sheet chose another: every part is replaced anyway, so the rows it drops lose nothing.
    if (kit != nullptr && noteMapName().toStdString() != kit->name)
    {
        if (kit->user)
        {
            trado::state::Kit file;

            if (trado::presets::parseKitFile (kitDirectory, juce::String::fromUTF8 (kit->name.c_str()), file))
                applyKitRows (file.rows, file.channel, juce::String::fromUTF8 (kit->name.c_str()), true, false);
            else
                processorRef.logDiag (diaglog::Level::warn, "kit.load",
                                      "failed to parse user note map name=" + diaglog::quoteField (juce::String::fromUTF8 (kit->name.c_str()))
                                          + " dir=" + diaglog::quoteField (kitDirectory.getFullPathName()));
        }
        else
            applyKitRows (kit->rows, 0, juce::String::fromUTF8 (kit->name.c_str()), false, false);
    }

    if (! applyWholeSong (result.value, {}, -1))
        return;

    if (! trado::ui::kWave1TradoOnly && alsoCasal) // the same parts for Casal, in its folder of songs: it finds them in its Presets window
    {
        static const char* const roots[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        songcompanion::Info info;
        info.name = built.name;
        info.genre = result.value.tags.empty() ? std::string() : result.value.tags.front();
        info.bpm = result.value.bpm;
        info.energy = built.energy;
        const auto dir = trado::presets::baseDirectory().getParentDirectory().getChildFile ("Casal").getChildFile ("Songs");
        dir.createDirectory();
        const auto file = songcompanion::freeFile (dir, songcompanion::fileNameOf (built.name), ".casalsong");
        file.replaceWithText (songcompanion::casalSongText (info, built.partNames, roots[std::clamp (casalRoot, 0, 11)], casalMinor ? "Natural minor" : "Major"));
    }
}

bool TradoEditor::applyWholeSong (const trado::songfile::SongFile& t, const juce::String& note, int libraryIndex, const juce::File& file)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return false;

    auto& pattern = processorRef.getPattern();
    const auto name = juce::String::fromUTF8 (t.name.c_str());
    // A song names factory styles or carries its own, never the user's: the user's folder does not decide what a song writes.
    const auto result = trado::drummer::batch::plan (t, trado::drummer::batch::rowsOf (pattern));

    if (! result.ok() || ! trado::drummer::batch::write (result, pattern, processorRef.getDrummerState(), processorRef.editorMemory.undoStacks))
    {
        songNotLoaded (name, result.error.empty() ? juce::String ("the rows changed") : juce::String (result.error));
        return false;
    }

    // Loading a whole song set the track settings of every row (batch::write, D119.5): the ones the song lists, and a new track's for the rest (bug 18).

    songCursor.reset(); // the arrows go on from the current song again

    // The current song (bugs 10 and 20): the library entry it came from when the caller knows it (and it is still the same song), else just its name.
    auto& song = processorRef.getDrummerState().song;
    song = { name.toStdString(), false, 0 };
    song.meta = trado::songfile::metaOf (t);

    if (libraryIndex >= 0 && libraryIndex < static_cast<int> (songLibrary.songs.size()))
    {
        const auto& entry = songLibrary.songs[static_cast<std::size_t> (libraryIndex)];

        if (entry.value.name == t.name)
        {
            song.name = entry.displayName;
            song.factory = ! entry.fromUser;

            if (entry.fromUser)
                song.file = entry.file.getFullPathName().toStdString();
        }
    }

    if (file != juce::File()) // opened from disk: it goes by its file name, and Save writes back to it
    {
        if (const auto stem = trado::songfile::songNameFrom (file.getFileNameWithoutExtension()); ! stem.empty())
            song.name = stem;

        song.file = file.getFullPathName().toStdString();
    }

    afterPartsChanged (0);
    drummerPanel.sync();
    markSongSaved();
    const int parts = static_cast<int> (result.parts.size());
    bottomPanel.showTransient ("Loaded song \"" + name + "\" (" + juce::String (parts) + (parts == 1 ? " part" : " parts") + "): every part replaced" + note + firstWarning (result));
    return true;
}

bool TradoEditor::applyPartSong (const trado::songfile::SongFile& t, int slot, const juce::String& label, const juce::String& note)
{
    auto& pattern = processorRef.getPattern();
    auto& ds = processorRef.getDrummerState();

    if (undoDepth > 0 || drummerPanel.isGestureOpen() || slot < 0 || slot >= pattern.getNumParts())
        return false;

    const auto result = trado::drummer::batch::plan (t, trado::drummer::batch::rowsOf (pattern));

    // One undo step of that part, with its recipe: Cmd+Z gives the part its cells and its recipe back. The length, the groove, the Drummer
    // lock and the Fills wheel are not part of undo, as with any other edit.
    undoGesture.begin (pattern, slot, &ds);

    if (! trado::drummer::batch::writeIntoPart (result, pattern, ds, slot))
    {
        undoGesture.cancel();
        songNotLoaded (label, result.error);
        return false;
    }

    std::uint32_t editedRows = 0;
    undoGesture.end (pattern, processorRef.editorMemory.undoStacks, editedRows, &ds);
    afterPartsChanged (pattern.getSelectedPattern());
    drummerPanel.sync();
    bottomPanel.showTransient ("Loaded song \"" + label + "\" into part " + juce::String (slot + 1) + note + firstWarning (result));
    return true;
}

void TradoEditor::songNotLoaded (const juce::String& label, const juce::String& reason)
{
    const auto why = reason.isNotEmpty() ? reason : juce::String ("it is not a Trado song of this version");
    processorRef.logDiag (diaglog::Level::warn, "song.load",
                          "failed label=" + diaglog::quoteField (label) + " reason=" + diaglog::quoteField (why));
    bottomPanel.showTransient ("\"" + label + "\" was not loaded: " + why);
}

// --- Note maps and kits  -----------------------------------------------------------------------------------------

juce::PopupMenu TradoEditor::buildKitMenu()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto dir = kitDirectory;
    const auto names = trado::presets::listKits (dir);
    refreshUserNoteMaps();
    const auto current = noteMapName(); // ticked in the menu

    juce::PopupMenu menu;
    menu.addSectionHeader ("Note maps: they set the rows (one undo step)");

    for (const auto& map : trado::notemap::factoryMaps())
        menu.addItem (map.name, true, current == juce::String (map.name),
                      [self, name = map.name, rows = map.rows] { if (self != nullptr) self->applyKitRows (rows, 0, juce::String (name), false, true); });

    menu.addSeparator();
    menu.addItem ("Save the current notes and channel as a note map...", true, false, [self] { if (self != nullptr) self->saveKitDialog(); });

    if (names.isEmpty())
        return menu;

    menu.addSeparator();
    menu.addSectionHeader ("Your note maps");

    for (const auto& name : names)
        menu.addItem (name, true, current == name, [self, dir, name] { if (self != nullptr) self->loadKit (dir, name); });

    juce::PopupMenu remove;

    for (const auto& name : names)
        remove.addItem (name, true, false, [dir, name] { trado::presets::removeKit (dir, name); });

    menu.addSeparator();
    menu.addSubMenu ("Delete a note map", remove);
    return menu;
}

void TradoEditor::applyKitRows (const std::vector<trado::KitRow>& rows, int channel, const juce::String& name, bool user, bool ask)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen() || ! trado::notemap::isValid (rows))
        return;

    auto& pattern = processorRef.getPattern();
    const auto plan = trado::rows::planKit (pattern, rows, &processorRef.getDrummerState());

    const auto apply = [self = juce::Component::SafePointer<TradoEditor> (this), rows, channel, name, user]
    {
        if (self == nullptr)
            return;

        auto& p = self->processorRef.getPattern();
        auto& ds = self->processorRef.getDrummerState();
        self->commitRows (trado::rows::planKit (p, rows, &ds).layout);

        if (channel != 0)
            p.setMidiChannel (channel);

        self->rememberNoteMap (user, name);
    };

    if (! ask || plan.dropped.empty())
    {
        apply();
        return;
    }

    juce::String lost;

    for (std::size_t i = 0; i < plan.dropped.size() && i < 6; ++i)
        lost << (i > 0 ? ", " : "") << juce::String::fromUTF8 (pattern.getRowLabel (plan.dropped[i]).c_str());

    if (plan.dropped.size() > 6)
        lost << " +" << juce::String (static_cast<int> (plan.dropped.size()) - 6);

    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Apply note map \"" + name + "\"",
                                        juce::String (static_cast<int> (plan.dropped.size())) + (plan.dropped.size() == 1 ? " row has" : " rows have")
                                            + " steps this map has no place for: " + lost + ". They are removed. Undo brings them back.",
                                        "Apply", "Cancel", this, juce::ModalCallbackFunction::create ([apply] (int result) { if (result == 1) apply(); }));
}

void TradoEditor::afterRowsChanged()
{
    for (auto& bits : processorRef.editorMemory.subRows) // the sub-rows are kept by row place: they belong to rows that may not be there
        bits.store (0);

    grid.rowsChanged();
    selectVoice (selectedVoice);
    generatePanel.sync();
    drummerPanel.sync();
    updateUndoButtons();
    grid.repaint();
}

void TradoEditor::rememberNoteMap (bool user, const juce::String& name)
{
    processorRef.clearLiveNoteMapPreference();
    lastNoteMap = { user, name };
    trado::presets::saveLastNoteMap (lastNoteMapFile, lastNoteMap); // a failure only loses the default of the next instance
}

void TradoEditor::refreshUserNoteMaps()
{
    userNoteMaps = trado::presets::userMaps (kitDirectory);
}

juce::String TradoEditor::noteMapName() const
{
    // The last map chosen wins a tie (Drumazon 2 / TR-909 has General MIDI's notes); a kit of yours named like a factory map reads the same.
    auto maps = trado::notemap::factoryMaps();
    maps.insert (maps.end(), userNoteMaps.begin(), userNoteMaps.end());
    const auto livePref = processorRef.getLiveNoteMapPreference();
    const auto preferred = livePref.empty() ? lastNoteMap.name.toStdString() : livePref;
    const auto name = trado::notemap::matchingName (trado::notemap::current (processorRef.getPattern()), maps, preferred);
    return name.empty() ? juce::String ("Custom") : juce::String (name);
}

void TradoEditor::loadKit (const juce::File& dir, const juce::String& name)
{
    if (undoDepth > 0)
        return;

    trado::state::Kit kit;

    if (trado::presets::parseKitFile (dir, name, kit))
    {
        applyKitRows (kit.rows, kit.channel, name, true, true);
    }
    else
    {
        processorRef.logDiag (diaglog::Level::warn, "kit.load",
                              "failed to load note map name=" + diaglog::quoteField (name) + " dir=" + diaglog::quoteField (dir.getFullPathName()));
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Load note map",
                                                "\"" + name + "\" could not be loaded: the file is missing or is not a Trado note map.", {}, this);
    }
}

void TradoEditor::saveKitDialog()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);

    askText ("Save note map", "Name of the note map (one with the same name is replaced). It stores the note of each track and the output channel, not the steps:", "",
             [self] (juce::String name)
    {
        if (self == nullptr)
            return;

        if (trado::presets::saveKit (self->processorRef.getPattern(), self->kitDirectory, name))
            self->rememberNoteMap (true, trado::presets::sanitiseName (name)); // what you just saved is what the tracks follow
        else
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save note map",
                                                    "The note map could not be saved. Check that the name has letters or numbers and that the folder is writable:\n"
                                                        + self->kitDirectory.getFullPathName(), {}, self.getComponent());
    });
}
