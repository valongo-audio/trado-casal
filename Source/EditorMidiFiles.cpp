#include "PluginEditor.h"
#include "ValongoJucePaths.h"
#include "MidiExport.h"
#include "MidiImportFile.h"
#include "SongFileImport.h"

// The TradoEditor members behind the File menu and the.mid files: export, import, a.mid or a.tradosong  dropped
// on the window and the .mid grip dragged to the host. The rest of the editor is in PluginEditor.cpp and the Editor*.cpp files.

// --- File menu ---------------------------------------------------------------------------------------------------------------------

juce::PopupMenu TradoEditor::buildFileMenu()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);

    juce::PopupMenu menu;
    menu.addItem (currentSongLabel(), false, false, nullptr); // which song is loaded (bug 20)
    menu.addSeparator();
    menu.addItem ("New song", true, false, [self] { if (self != nullptr) self->openNewSongSheet(); });
    menu.addItem ("Open...", true, false, [self] { if (self != nullptr) self->loadSongFileDialog(); });
    menu.addSeparator();
    menu.addItem ("Save", true, false, [self] { if (self != nullptr) self->saveSongDialog(); });
    menu.addItem ("Save as...", true, false, [self] { if (self != nullptr) self->saveSongAsDialog(); });
    menu.addItem ("Save part as song...", true, false, [self] { if (self != nullptr) self->savePartAsSongDialog(); });
    menu.addSeparator();
    menu.addItem ("Song info...", true, false, [self] { if (self != nullptr) self->songInfoDialog(); });
    menu.addItem ("Import song from clipboard", true, false, [self] { if (self != nullptr) self->importSongFromClipboard(); });

    juce::PopupMenu folders;
    folders.addItem ("Songs", true, false, [self] { if (self != nullptr) self->openDataFolder (self->songDirectory, "Songs"); });
    folders.addItem ("Styles", true, false, [self] { if (self != nullptr) self->openDataFolder (trado::style::defaultUserDirectory(), "Styles"); });
    folders.addItem ("Note maps", true, false, [self] { if (self != nullptr) self->openDataFolder (self->kitDirectory, "Note maps"); });
    folders.addItem ("Logs", true, false, [self] { if (self != nullptr) self->openDataFolder (trado::presets::baseDirectory().getChildFile ("Logs"), "Logs"); });
    menu.addSubMenu ("Open folder", folders);
    menu.addSeparator();
    menu.addItem ("Import a .mid into this part...", true, false, [self] { if (self != nullptr) self->importMidiDialog(); });
    menu.addSubMenu ("Export .mid", buildExportMenu());
    menu.addSeparator();
    menu.addSubMenu ("This part", buildPatternMenu());
    menu.addSeparator();
    menu.addItem ("Browse presets...", true, false, [self] { if (self != nullptr) self->showPresetPicker(); });
    menu.addItem ("Settings...", true, false, [self] { if (self != nullptr) self->openGearPanel(); });
    menu.addSeparator();
    menu.addItem ("User manual...", [] { juce::URL ("https://valongoaudio.com/docs/trado").launchInDefaultBrowser(); });
    return menu;
}

// --- Export to MIDI  -------------------------------------------------------------------------------------

namespace
{
juce::File makeDragTempDir()
{
    // A temporary file in its own subfolder of one shared parent: every Trado instance drags into the same parent, so a
    // subfolder per drag (named with a UUID) keeps one instance's drag from deleting the file another just offered to the
    // host (finding 6). Subfolders older than a day are swept away first instead of wiping the whole parent on every drag.
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Trado-export");
    base.createDirectory();

    for (const auto& old : juce::RangedDirectoryIterator (base, false, "*", juce::File::findDirectories))
        if (juce::Time::getCurrentTime() - old.getFile().getLastModificationTime() > juce::RelativeTime::days (1.0))
            old.getFile().deleteRecursively();

    const auto dir = base.getChildFile (juce::Uuid().toString());
    dir.createDirectory();
    return dir;
}
} // namespace

juce::String TradoEditor::currentExportSongName() const
{
    return juce::String::fromUTF8 (processorRef.getDrummerState().song.name.c_str()).trim();
}

juce::String TradoEditor::exportFileName (int bars) const
{
    const auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    const double beatsPerBar = processorRef.getLastBeatsPerBar();
    const int resolvedBars = bars > 0 ? juce::jlimit (1, 256, bars) : trado::songmode::songBars (pattern, slot, beatsPerBar);
    return trado::midiexport::partFileStem (currentExportSongName(), slot, pattern.getPatternName (slot), resolvedBars);
}

juce::String TradoEditor::exportSongFileName (int barsPerPart) const
{
    const auto& pattern = processorRef.getPattern();
    const int totalBars = trado::midiexport::totalSongBars (pattern, barsPerPart, processorRef.getLastBeatsPerBar());
    return trado::midiexport::songFileStem (currentExportSongName(), totalBars);
}

bool TradoEditor::exportMidi (const juce::File& file, int bars, double bpm)
{
    const auto& pattern = processorRef.getPattern();
    const int slot = pattern.getSelectedPattern();
    const double beatsPerBar = processorRef.getLastBeatsPerBar();
    const int resolvedBars = bars > 0 ? juce::jlimit (1, 256, bars) : trado::songmode::songBars (pattern, slot, beatsPerBar);
    const double resolvedBpm = bpm > 0.0 ? bpm : processorRef.getLastBpm();

    trado::offline::Options options;
    options.bars = resolvedBars;
    options.bpm = resolvedBpm;
    options.beatsPerBar = beatsPerBar;
    options.includeMuted = exportIncludeMuted;

    trado::midiexport::FileOptions fileOptions;
    trado::midiexport::setChannels (fileOptions, pattern);
    fileOptions.bpm = options.bpm;
    fileOptions.ticksPerQuarter = options.ticksPerQuarter;
    fileOptions.beatsPerBar = beatsPerBar;
    const auto& partName = pattern.getPatternName (slot);
    fileOptions.trackName = partName.empty() ? "Trado " + juce::String (slot + 1) : juce::String::fromUTF8 (partName.c_str());

    return trado::midiexport::write (trado::offline::render (pattern, options), fileOptions, file);
}

bool TradoEditor::exportSongMidi (const juce::File& file, int barsPerPart, double bpm)
{
    const double resolvedBpm = bpm > 0.0 ? bpm : processorRef.getLastBpm();
    return trado::midiexport::writeSong (processorRef.getPattern(), barsPerPart, resolvedBpm, file, exportIncludeMuted,
                                         processorRef.getLastBeatsPerBar(), currentExportSongName());
}

juce::PopupMenu TradoEditor::buildExportMenu()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto& pattern = processorRef.getPattern();
    const double beatsPerBar = processorRef.getLastBeatsPerBar();
    const int partBars = trado::songmode::songBars (pattern, pattern.getSelectedPattern(), beatsPerBar);
    const int songBars = trado::midiexport::totalSongBars (pattern, 0, beatsPerBar);

    juce::PopupMenu menu;
    menu.addItem ("Active part (" + juce::String (partBars) + "b)...", true, false, [self] { if (self != nullptr) self->saveMidiDialog(); });
    menu.addItem ("Whole song (" + juce::String (songBars) + "b)...", true, false, [self] { if (self != nullptr) self->saveSongMidiDialog(); });
    menu.addItem ("All parts to folder...", true, false, [self] { if (self != nullptr) self->saveAllPartsDialog(); });
    menu.addSeparator();
    menu.addItem ("Include muted tracks", true, exportIncludeMuted, [self] { if (self != nullptr) self->exportIncludeMuted = ! self->exportIncludeMuted; });
    menu.addSeparator();
    menu.addItem ("Custom...", true, false, [self] { if (self != nullptr) self->customExportDialog(); });
    return menu;
}

void TradoEditor::saveMidiDialog (int bars, double bpm)
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto suggestion = exportDirectory.getChildFile (exportFileName (bars) + ".mid");

    exportChooser = std::make_unique<juce::FileChooser> ("Save the part as a MIDI file", suggestion, "*.mid");
    exportChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                [self, bars, bpm] (const juce::FileChooser& chooser)
    {
        if (self == nullptr)
            return;

        auto file = chooser.getResult();
        self->exportChooser.reset();

        if (file == juce::File())
            return; // cancelled

        if (! file.hasFileExtension ("mid"))
            file = file.withFileExtension ("mid");

        self->exportDirectory = file.getParentDirectory();

        if (! self->exportMidi (file, bars, bpm))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export MIDI",
                                                    "The file could not be written:\n" + file.getFullPathName(), {}, self.getComponent());
    });
}

void TradoEditor::saveAllPartsDialog (int barsPerPart, double bpm)
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);

    exportChooser = std::make_unique<juce::FileChooser> ("Folder for the .mid files of every part", exportDirectory);
    exportChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [self, barsPerPart, bpm] (const juce::FileChooser& chooser)
    {
        if (self == nullptr)
            return;

        const auto dir = chooser.getResult();
        self->exportChooser.reset();

        if (dir == juce::File())
            return; // cancelled

        self->exportDirectory = dir;
        const int parts = self->processorRef.getPattern().getNumParts();
        const double resolvedBpm = bpm > 0.0 ? bpm : self->processorRef.getLastBpm();
        const int written = trado::midiexport::writeAllParts (self->processorRef.getPattern(), barsPerPart, resolvedBpm, dir,
                                                              self->exportIncludeMuted, self->processorRef.getLastBeatsPerBar(),
                                                              self->currentExportSongName());

        if (written < parts)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export MIDI",
                                                    juce::String (written) + " of " + juce::String (parts) + " parts were written to:\n" + dir.getFullPathName(), {}, self.getComponent());
    });
}

void TradoEditor::saveSongMidiDialog (int barsPerPart, double bpm)
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);
    const auto suggestion = exportDirectory.getChildFile (exportSongFileName (barsPerPart) + ".mid");

    exportChooser = std::make_unique<juce::FileChooser> ("Save whole song as a MIDI file", suggestion, "*.mid");
    exportChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                [self, barsPerPart, bpm] (const juce::FileChooser& chooser)
    {
        if (self == nullptr)
            return;

        auto file = chooser.getResult();
        self->exportChooser.reset();

        if (file == juce::File())
            return;

        if (! file.hasFileExtension ("mid"))
            file = file.withFileExtension ("mid");

        self->exportDirectory = file.getParentDirectory();

        if (! self->exportSongMidi (file, barsPerPart, bpm))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export MIDI",
                                                    "The song MIDI file could not be written:\n" + file.getFullPathName(), {}, self.getComponent());
    });
}

void TradoEditor::customExportDialog()
{
    auto* window = new trado::ui::menus::Dialog (trado::theme::menuColours, "Custom MIDI export",
                                                                            "Override bar length and tempo. Bars = 0 uses each part's real Song Mode bars.",
                                                                            juce::MessageBoxIconType::NoIcon);
    window->addTextEditor ("bars", "0", "Bars per part (0 = auto, 1-64)");
    window->addTextEditor ("tempo", juce::String (processorRef.getLastBpm(), 1), "Tempo in BPM (20-400)");
    window->addButton ("Active part...", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Whole song...", 2);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([window, self = juce::Component::SafePointer<TradoEditor> (this)] (int result)
    {
        if (self == nullptr || (result != 1 && result != 2))
            return;

        const int bars = juce::jlimit (0, 64, window->getTextEditorContents ("bars").getIntValue());
        const double bpm = juce::jlimit (20.0, 400.0, window->getTextEditorContents ("tempo").getDoubleValue());

        if (result == 1)
            self->saveMidiDialog (bars, bpm);
        else
            self->saveSongMidiDialog (bars, bpm);
    }), true);
}

void TradoEditor::dragMidiToHost()
{
    const auto file = makeDragTempDir().getChildFile (exportFileName() + ".mid");

    if (exportMidi (file))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ valongo::externalDragFileEntry (file) }, false, &exportHandle);
}

void TradoEditor::dragSongMidiToHost()
{
    const auto file = makeDragTempDir().getChildFile (exportSongFileName() + ".mid");

    if (exportSongMidi (file))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ valongo::externalDragFileEntry (file) }, false, &exportHandle);
}

// --- Import a.mid  ----------------------------------------------------------------------------------------------------

namespace
{
bool isMidiFile (const juce::File& f) { return f.hasFileExtension ("mid;midi"); }
}

bool TradoEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isMidiFile (juce::File (f)) || trado::presets::isSongFile (juce::File (f)))
            return true;

    return false;
}

void TradoEditor::filesDropped (const juce::StringArray& files, int, int)
{
    // The first file that Trado knows: a.mid goes into the selected part; a.tradosong loads as "Load file..." does.
    for (const auto& f : files)
    {
        const juce::File file (f);

        if (isMidiFile (file))
        {
            importMidiFile (file);
            return;
        }

        if (trado::presets::isSongFile (file))
        {
            loadSongFile (file, file.getFileNameWithoutExtension());
            return;
        }
    }
}

void TradoEditor::importMidiDialog()
{
    const auto self = juce::Component::SafePointer<TradoEditor> (this);

    exportChooser = std::make_unique<juce::FileChooser> ("Import a MIDI file into the selected part", exportDirectory, "*.mid;*.midi");
    exportChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self] (const juce::FileChooser& chooser)
    {
        if (self == nullptr)
            return;

        const auto file = chooser.getResult();
        self->exportChooser.reset();

        if (file != juce::File())
        {
            self->exportDirectory = file.getParentDirectory();
            self->importMidiFile (file);
        }
    });
}

void TradoEditor::importMidiFile (const juce::File& file)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    auto& pattern = processorRef.getPattern();
    beginUndoEdit();
    const auto outcome = trado::midiimport::importInto (pattern, pattern.getSelectedPattern(), file);
    endUndoEdit();

    if (outcome.written > 0)
    {
        grid.clearSelection();
        grid.syncFromPattern();
        syncLengthBox();
        syncPages();
        updateSongBar();
        updateUndoButtons();
        grid.repaint();
    }

    const auto& g = outcome.grid;
    juce::String notes;

    if (g.unmapped > 0)
        notes << "\n" << g.unmapped << " note(s) do not match any track (a track plays its own note, then the General MIDI one).";

    if (g.truncated > 0)
        notes << "\n" << g.truncated << " note(s) were cut after the 4th bar.";

    if (g.merged > 0)
        notes << "\n" << g.merged << " note(s) fell on a step that was already taken: the louder one stays.";

    if (! outcome.read)
    {
        processorRef.logDiag (diaglog::Level::warn, "midi.import", "failed file=" + diaglog::quoteField (file.getFullPathName()));
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import MIDI",
                                                "\"" + file.getFileName() + "\" could not be read: it is missing, too big, not a MIDI file or has no notes.", {}, this);
    }
    else if (outcome.written == 0)
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import MIDI",
                                                "Nothing was imported from \"" + file.getFileName() + "\"." + notes, {}, this);
    else if (notes.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Import MIDI",
                                                "Imported " + juce::String (outcome.written) + " hits into part " + juce::String (pattern.getSelectedPattern() + 1) + "." + notes, {}, this);
}

// --- Data folders and clipboard song import ----------------------------------------------------------------------------------

void TradoEditor::openDataFolder (const juce::File& dir, const juce::String& what)
{
    if (! dir.createDirectory().wasOk())
    {
        bottomPanel.showTransient (what + " folder could not be created: " + dir.getFullPathName());
        return;
    }

    if (! dir.startAsProcess()) // opens the folder itself; revealToUser only selects it inside its parent
        dir.revealToUser();

    bottomPanel.showTransient (what + " folder: " + dir.getFullPathName());
}

void TradoEditor::importSongFromClipboard()
{
    const auto text = juce::SystemClipboard::getTextFromClipboard();

    if (text.trim().isEmpty())
    {
        bottomPanel.showTransient ("The clipboard has no text: copy the answer of the chat (the JSON block) first");
        return;
    }

    importSongText (text, "the clipboard");
}

void TradoEditor::importSongText (const juce::String& text, const juce::String& label, const juce::File& file)
{
    if (undoDepth > 0 || drummerPanel.isGestureOpen())
        return;

    // Whatever is not a factory style must come with the song itself: the user's styles are not looked at.
    const auto result = trado::songfile::importSong (text.toStdString());

    // One line per finding (the first ones), the errors in one list and the notes in another.
    const auto describe = [&result] (trado::style::Severity severity)
    {
        juce::String list;
        int shown = 0, total = 0;

        for (const auto& i : result.report.issues)
        {
            if (i.severity != severity)
                continue;

            if (++total <= 8)
            {
                list += "- " + (i.path.empty() ? juce::String() : juce::String::fromUTF8 (i.path.c_str()) + ": ") + juce::String::fromUTF8 (i.message.c_str()) + "\n";
                ++shown;
            }
        }

        return std::make_pair (total, total > shown ? list + "- ... and " + juce::String (total - shown) + " more\n" : list);
    };

    const auto [errors, errorList] = describe (trado::style::Severity::error);
    const auto [warnings, warningList] = describe (trado::style::Severity::warning);

    if (! result.parsed || errors > 0)
    {
        juce::String firstIssue = "invalid Trado song";
        for (const auto& i : result.report.issues)
            if (i.severity == trado::style::Severity::error)
            {
                firstIssue = (i.path.empty() ? juce::String() : juce::String::fromUTF8 (i.path.c_str()) + ": ")
                           + juce::String::fromUTF8 (i.message.c_str());
                break;
            }
        processorRef.logDiag (diaglog::Level::warn, "song.import",
                              "validation failed label=" + diaglog::quoteField (label)
                                  + " errors=" + juce::String (errors)
                                  + " reason=" + diaglog::quoteField (firstIssue));
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import song",
            "Nothing was imported from " + label + ": it is not a valid Trado song (" + juce::String (errors) + (errors == 1 ? " problem" : " problems") + ").\n\n"
            + errorList + "\nTell the chat what the list says and ask for the whole file again.");
        return;
    }

    const auto& t = result.value;
    const auto name = juce::String::fromUTF8 (t.name.c_str());
    const auto notes = juce::String (warnings) + (warnings == 1 ? " note" : " notes");

    if (warnings > 0) // things Trado ignored or that will not sound: said before applying, the song is still imported
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Import song",
            "\"" + name + "\" was read with " + notes + " (ignored fields or parts that will not sound):\n\n" + warningList);

    askLoadSong (t, name, warnings > 0 ? " - " + notes : juce::String(), -1, file);
}
