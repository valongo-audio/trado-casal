// Development tool, NOT part of the plugin: draws the editor (and an icon sheet) to PNG files so the
// design can be reviewed without a host. Usage: trado_ui_snapshot <output-dir>

#include <cstdlib>
#include "PluginEditor.h"
#include "PartMenuItem.h"
#include "SongBarView.h"
#include "SongView.h"
#include "Presets.h"
#include "SongFileParse.h"
#include "OfflineRender.h"

namespace
{
void writePng (const juce::Image& image, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream out (file);

    if (out.openedOk())
        juce::PNGImageFormat().writeImageToStream (image, out);
}

// A popup menu to PNG, drawn with the editor's LookAndFeel from the real items (a menu cannot be opened without a screen). Sizes follow what JUCE asks the
// LookAndFeel for each item; the width adds the room of the shortcut text ("main") like the menu window does.
juce::Image drawMenu (const juce::PopupMenu& menu, juce::LookAndFeel& laf)
{
    const juce::PopupMenu::Options options;
    struct Line { juce::PopupMenu::Item item; int w = 0, h = 0; };
    std::vector<Line> lines;
    int width = 0, height = 0;

    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
    {
        Line line { it.getItem() };

        if (line.item.isSectionHeader)
            laf.getIdealPopupMenuSectionHeaderSizeWithOptions (line.item.text, -1, line.w, line.h, options);
        else
            laf.getIdealPopupMenuItemSizeWithOptions (line.item.text, line.item.isSeparator, -1, line.w, line.h, options);

        if (line.item.shortcutKeyDescription.isNotEmpty())
            line.w += 24 + juce::GlyphArrangement::getStringWidthInt (laf.getPopupMenuFont(), line.item.shortcutKeyDescription);

        width = juce::jmax (width, line.w);
        height += line.h;
        lines.push_back (std::move (line));
    }

    const int border = laf.getPopupMenuBorderSizeWithOptions (options);
    juce::Image image (juce::Image::ARGB, width + 2 * border, height + 2 * border, true);
    juce::Graphics g (image);
    laf.drawPopupMenuBackgroundWithOptions (g, image.getWidth(), image.getHeight(), options);
    int y = border;

    for (const auto& line : lines)
    {
        const juce::Rectangle<int> area (border, y, width, line.h);

        if (line.item.isSectionHeader)
            laf.drawPopupMenuSectionHeaderWithOptions (g, area, line.item.text, options);
        else
            laf.drawPopupMenuItemWithOptions (g, area, false, line.item, options);

        y += line.h;
    }

    return image;
}

void drawIconSheet (const juce::File& file)
{
    using trado::IconId;
    constexpr int cell = 96, cols = 9;
    const int rowsCount = (static_cast<int> (IconId::count) + cols - 1) / cols;

    juce::Image image (juce::Image::ARGB, cols * cell, rowsCount * cell, true);
    juce::Graphics g (image);
    g.fillAll (trado::theme::background);

    trado::icons::Cache cache;

    for (int i = 0; i < static_cast<int> (IconId::count); ++i)
    {
        const auto area = juce::Rectangle<int> ((i % cols) * cell, (i / cols) * cell, cell, cell).reduced (8).toFloat();
        const auto colour = i < trado::kDefaultRows ? juce::Colour (trado::kVoices[(size_t) i].colour) : trado::theme::text;

        g.setColour (trado::theme::panel);
        g.fillRoundedRectangle (area, 6.0f);
        cache.draw (g, static_cast<IconId> (i), area.reduced (14.0f), colour);

        // The same icon at the size used in the track strip.
        cache.draw (g, static_cast<IconId> (i), juce::Rectangle<float> (area.getX() + 4, area.getBottom() - 24, 20, 20), colour);
    }

    writePng (image, file);
}

// The cover of the user manual (`make manual-epub`): the title, a row of drum pads in the colours and icons of their tracks and a large
// capture of the Drummer view (`cover_editor.png`, drawn by main() at 2x just before).
void drawCover (const juce::File& file, const juce::File& editorShot)
{
    using trado::IconId;
    constexpr int w = 1600, h = 2400;
    juce::Image image (juce::Image::ARGB, w, h, true);
    juce::Graphics g (image);
    g.fillAll (trado::theme::background);

    // A warm glow behind the capture.
    g.setGradientFill (juce::ColourGradient (trado::theme::accent.withAlpha (0.20f), (float) w * 0.5f, 1500.0f,
                                             trado::theme::background.withAlpha (0.0f), (float) w * 0.5f, 2250.0f, true));
    g.fillRect (0, 900, w, h - 900);

    g.setColour (trado::theme::accent);
    g.fillRect (110.0f, 170.0f, 160.0f, 10.0f);
    g.setColour (trado::theme::text);
    g.setFont (juce::FontOptions (250.0f, juce::Font::bold));
    g.drawText ("Trado", juce::Rectangle<int> (110, 200, w - 220, 300), juce::Justification::centredLeft);
    g.setColour (trado::theme::accent);
    g.setFont (juce::FontOptions (84.0f, juce::Font::bold));
    g.drawText ("Manual de usuario", juce::Rectangle<int> (114, 520, w - 220, 120), juce::Justification::centredLeft);
    g.setColour (trado::theme::textDim);
    g.setFont (juce::FontOptions (54.0f));
    g.drawFittedText ("Secuenciador de pasos y Drummer MIDI\npara macOS", juce::Rectangle<int> (114, 655, w - 220, 170),
                      juce::Justification::topLeft, 2);

    // Seven drum pads: crash, hat, snare, kick, two toms and ride.
    trado::icons::Cache cache;
    const int pads[] = { 12, 4, 1, 0, 8, 6, 13 };
    const float padSize = 170.0f, padGap = (1380.0f - 7.0f * padSize) / 6.0f;

    for (int i = 0; i < 7; ++i)
    {
        const auto colour = juce::Colour (trado::kVoices[(size_t) pads[i]].colour);
        const juce::Rectangle<float> pad (110.0f + (padSize + padGap) * (float) i, 880.0f, padSize, padSize);
        g.setColour (trado::theme::background.interpolatedWith (colour, 0.16f));
        g.fillRoundedRectangle (pad, 26.0f);
        g.setColour (colour.withAlpha (0.55f));
        g.drawRoundedRectangle (pad.reduced (1.5f), 26.0f, 3.0f);
        cache.draw (g, static_cast<IconId> (pads[i]), pad.reduced (30.0f), colour);
    }

    // The capture, framed, with a shadow.
    const auto shot = juce::ImageFileFormat::loadFrom (editorShot);

    if (shot.isValid())
    {
        const float sw = 1380.0f, sh = sw * (float) shot.getHeight() / (float) shot.getWidth();
        const juce::Rectangle<float> frame (110.0f, 1140.0f, sw, sh);
        juce::Path path;
        path.addRoundedRectangle (frame, 22.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.65f), 60, { 0, 28 }).drawForPath (g, path);
        g.saveState();
        g.reduceClipRegion (path);
        g.drawImage (shot, frame, juce::RectanglePlacement::stretchToFit, false);
        g.restoreState();
        g.setColour (trado::theme::panelRaised);
        g.strokePath (path, juce::PathStrokeType (3.0f));
    }

    g.setColour (trado::theme::textDim);
    g.setFont (juce::FontOptions (46.0f));
    g.drawText (juce::String::fromUTF8 ("VST3  \xc2\xb7  AU MIDI FX"), juce::Rectangle<int> (110, 2200, w - 220, 70), juce::Justification::centredLeft);
    g.drawText ("Emite MIDI, no genera audio", juce::Rectangle<int> (110, 2270, w - 220, 70), juce::Justification::centredLeft);

    writePng (image, file);
}

// Synthesises a mouse event on `c` (component coordinates) so the snapshot tool can drive the real gesture code.
juce::MouseEvent makeEvent (juce::Component& c, juce::Point<int> pos, juce::ModifierKeys mods, juce::Point<int> downPos, bool dragged)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    return { source, pos.toFloat(), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, downPos.toFloat(), now, 1, dragged };
}

// The song bar  with Trado's palette over its background: the song of mock-up A (Chorus chosen and playing, Fill waiting, two
// Casal instances follow over Link) and a long one that does not fit at the floor and scrolls to the chosen part.
void drawSongBars (const juce::File& dir)
{
    using trado::ui::SongBarPart;

    struct Backdrop : juce::Component
    {
        void paint (juce::Graphics& g) override { g.fillAll (trado::theme::background); }
    };

    trado::ui::SongBarColours colours;
    colours.background = trado::theme::background;
    colours.panel = trado::theme::panel;
    colours.cell = trado::theme::panelRaised;
    colours.ink = trado::theme::text;
    colours.dim = trado::theme::textDim;
    colours.accent = trado::theme::accent;
    colours.second = trado::theme::soloOn;
    colours.kind = { juce::Colour (0xff6b7385), trado::theme::accent, trado::theme::muteOn, juce::Colour (0xffb794f6) }; // grey: neutral parts

    int seed = 0;
    auto part = [&seed] (const char* name, int bars, const char* style)
    {
        juce::Random rnd (1234 + 17 * seed++);
        std::vector<float> density;
        for (int s = 0; s < 16; ++s)
            density.push_back (s % 4 == 0 ? 0.9f : 0.25f + rnd.nextFloat() * 0.55f);
        const int natural = std::string_view (name) == "Intro" ? 1 : bars == 8 ? 2 : bars; // Intro: a 1-bar loop x4; the verses and choruses 2 bars x4; the rest x1
        return SongBarPart { name, bars, songbar::kindFromName (name), {}, juce::String::fromUTF8 (style), density, natural };
    };
    const std::vector<SongBarPart> song { part ("Count-In", 1, "Sticks"), part ("Intro", 4, "Rock \xc2\xb7 toms"), part ("Verse", 8, "Rock \xc2\xb7 hat 8ths"),
                                          part ("Chorus", 8, "Rock \xc2\xb7 ride"), part ("Fill", 1, "Tom break"), part ("Verse 2", 8, "Rock \xc2\xb7 hat 8ths"),
                                          part ("Chorus 2", 8, "Rock \xc2\xb7 crash"), part ("Outro", 4, "Stop") };

    auto draw = [&] (const std::vector<SongBarPart>& parts, const songbar::Status& status, const juce::String& badge, const char* file)
    {
        Backdrop backdrop;
        backdrop.setBounds (0, 0, 1180, 112);
        trado::ui::SongBarView bar;
        bar.setColours (colours);
        bar.setMinBlockWidth (75.0f);
        bar.setBadge (badge);
        backdrop.addAndMakeVisible (bar);
        bar.setBounds (10, 8, 1160, trado::ui::SongBarView::kHeightTall);
        bar.setParts (parts);
        bar.setStatus (status);
        writePng (backdrop.createComponentSnapshot (backdrop.getLocalBounds(), true, 2.0f), dir.getChildFile (file));
    };

    draw (song, { 3, 3, 4, 0.62f }, juce::String::fromUTF8 ("Link \xc2\xb7 2"), "trado_songbar.png");

    std::vector<SongBarPart> longSong = song;
    longSong.insert (longSong.end(), song.begin(), song.end());
    longSong.insert (longSong.end(), song.begin(), song.end());
    draw (longSong, { 19, 19, 20, 0.3f }, {}, "trado_songbar_scroll.png");

    // The expanded song bar: the same song, a row per family, the Style row and the Link row; the mouse is over Snare in the Chorus.
    {
        trado::ui::SongView view;
        view.setColours (colours);
        trado::ui::SongViewModel m;
        m.songName = "Night drive";
        m.parts = song;
        m.totalBars = 42;
        m.linkText = juce::String::fromUTF8 ("2 Casal instances (Chords, Bass) follow these parts by number: adding, moving or deleting a part here does not move theirs");
        struct Fam { const char* name; const char* detail; juce::uint32 colour; };
        const Fam fams[] = { { "Kick", "BD", 0xffe5484d }, { "Snare", "SD \xc2\xb7 RS", 0xfff0c93a }, { "Hats", "CH \xc2\xb7 OH", 0xff2fbfa8 },
                             { "Toms", "4 rows", 0xfff0932b }, { "Cymbals", "Crash \xc2\xb7 Ride", 0xff7c8cf5 } };
        int f = 0;
        for (const auto& fam : fams)
        {
            trado::ui::SongViewFamily row;
            row.name = fam.name;
            row.detail = juce::String::fromUTF8 (fam.detail);
            row.colour = juce::Colour (fam.colour);
            for (size_t p = 0; p < song.size(); ++p)
            {
                juce::Random rnd (99 + 31 * f + (int) p);
                std::vector<float> hits;
                for (int st = 0; st < 16; ++st)
                    hits.push_back (rnd.nextFloat() < 0.4f + 0.04f * (float) f ? 0.5f + rnd.nextFloat() * 0.5f : 0.0f);
                row.cells.push_back (hits);
            }
            m.families.push_back (row);
            ++f;
        }
        const float px[] = { 0.4f, 0.6f, 0.3f, 0.5f, 0.2f, 0.7f, 0.8f, 0.5f }, py[] = { 0.1f, 0.2f, 0.9f, 0.8f, 0.3f, 0.7f, 0.6f, 0.4f };
        for (size_t p = 0; p < song.size(); ++p)
            m.styles.push_back ({ juce::String::fromUTF8 (p == 2 || p == 5 ? "Rock \xc2\xb7 hat 8ths" : p == 3 ? "Rock \xc2\xb7 ride" : p == 6 ? "Rock \xc2\xb7 crash" : ""),
                                  p == 2 || p == 3 || p == 5 || p == 6, px[p], py[p] });
        view.setModel (m);
        view.setStatus ({ 3, 3, 4, 0.62f });
        view.setBounds (0, 0, 1180, 795);
        view.setHover (3, 1);
        writePng (view.createComponentSnapshot (view.getLocalBounds(), true, 2.0f), dir.getChildFile ("trado_songview.png"));
    }

    // The "+ Part" menu: a popup cannot be opened without a screen, so its items are drawn the way the menu lays them out.
    {
        struct Menu : juce::Component
        {
            Menu()
            {
                namespace theme = trado::theme;
                const std::pair<const char*, const char*> rows[] = {
                    { "Empty part", "Same rows and kit, no steps" },
                    { "Variation of Chorus 2", "Same style, busier: pad moves right" },
                    { "Fill from Chorus 2", "1 bar: the style's bar fill" },
                    { "Break / Stop", "Hits on 1, silence, crash back in" },
                    { "Transition", "Clap roll \xc2\xb7 Tom break \xc2\xb7 Build \xc2\xb7 Rim roll" } };
                for (const auto& [title, hint] : rows)
                {
                    items.push_back (std::make_unique<trado::ui::PartMenuItem> (title, juce::String::fromUTF8 (hint), theme::text, theme::textDim, theme::accent,
                                                                              juce::String (title) == "Transition"));
                    addAndMakeVisible (*items.back());
                }
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (trado::theme::background);
                g.setColour (trado::theme::panelRaised);
                g.fillRoundedRectangle (getLocalBounds().reduced (4).toFloat(), 6.0f);
                g.setColour (trado::theme::textDim);
                g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                g.drawText ("ADD A PART AFTER CHORUS 2", 22, 14, 300, 20, juce::Justification::centredLeft);
            }

            void resized() override
            {
                int y = 36;
                for (auto& item : items)
                {
                    int w = 0, h = 0;
                    item->getIdealSize (w, h);
                    item->setBounds (8, y, getWidth() - 16, h);
                    y += h;
                }
            }

            std::vector<std::unique_ptr<trado::ui::PartMenuItem>> items;
        } menu;
        menu.setBounds (0, 0, 346, 36 + 5 * 44 + 12);
        writePng (menu.createComponentSnapshot (menu.getLocalBounds(), true, 2.0f), dir.getChildFile ("trado_songbar_menu.png"));
    }
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc < 2)
    {
        std::fprintf (stderr, "usage: %s <output-dir>\n", argv[0]);
        return 1;
    }

    const juce::File dir (juce::String::fromUTF8 (argv[1]));
    dir.createDirectory();

    drawIconSheet (dir.getChildFile ("icons.png"));

    TradoProcessor processor;
    processor.editorMemory.zoomPercent.store (100); // the snapshots show the layout itself, not the zoom
    auto& pattern = processor.getPattern();

    // A recognisable demo pattern: four on the floor, backbeat, offbeat hats, some extras, one muted and one soloed-out track.
    for (int s = 0; s < 16; s += 4) pattern.set (0, s, true);
    for (int s = 4; s < 16; s += 8) { pattern.set (1, s, true); pattern.set (3, s, true); }
    for (int s = 2; s < 16; s += 4) pattern.set (4, s, true);
    pattern.set (5, 14, true);
    for (int s : { 3, 7, 11 }) pattern.set (8, s, true);
    pattern.set (12, 0, true);
    for (int s : { 0, 8 }) pattern.setAccent (0, s, true); // accent marks show in every snapshot
    pattern.setAccent (1, 12, true);
    pattern.setAccent (4, 10, true);
    for (int s = 0; s < 16; s += 2) pattern.set (13, s, true);
    pattern.setMute (13, true);

    // Varied velocities so the Velocity/Value mode has something to show.
    for (int v = 0; v < trado::kDefaultRows; ++v)
        for (int st = 0; st < 16; ++st)
            pattern.setVelocity (v, st, 20 + (v * 37 + st * 53) % 108);

    // Track settings for the demo: the selected track has its own rate, direction and rotation, two tracks are hidden
    // (they keep sounding), and the pattern rate is the default.
    pattern.setTrackRate (4, 4);              // CH: 1/8T
    pattern.setDirection (4, trado::direction::kPingPong);
    pattern.rotate (4, 3);
    pattern.setTrackSwing (4, 62);            // CH: its own swing, raised on the Tracks page
    pattern.setHidden (3, true);              // CP
    pattern.setHidden (11, true);             // Tom H
    pattern.setFlam (0, 4, true);             // BD, 5th step (on): a flam
    pattern.setFlam (4, 2, true);             // CH, 3rd data column (on)

    struct Shot { int w, h; bool panelOpen; const char* name; };

    for (const Shot shot : { Shot { TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight, true, "editor.png" },
                             Shot { TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight, true, "editor_min.png" },
                             Shot { TradoEditor::kDefaultWidth, TradoEditor::kFoldedHeight, false, "editor_folded.png" },
                             Shot { TradoEditor::kMinWidth, TradoEditor::kMinFoldedHeight, false, "editor_min_folded.png" } })
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (editor.get());
        e->setPanelOpenForSnapshot (shot.panelOpen);
        editor->setSize (shot.w, shot.h);
        e->selectVoiceForSnapshot (4);
        e->setPlayingStepForSnapshot (5);
        e->setActivityForSnapshot (shot.w != TradoEditor::kMinWidth, true, std::getenv ("TRADO_SNAPSHOT_NO_DOTS") == nullptr); // MIDI LED lit only in the default-width shots

        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile (shot.name));
    }

    // The Tracks page (E10.6, layout C): the settings of every track in columns, the hidden ones (CP, Tom H) dimmed, at the default and
    // the minimum width.
    for (const Shot shot : { Shot { TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight, true, "editor_tracks.png" },
                             Shot { TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight, true, "editor_tracks_min.png" } })
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (editor.get());
        e->setPanelOpenForSnapshot (shot.panelOpen);
        editor->setSize (shot.w, shot.h);
        e->selectVoiceForSnapshot (4);
        e->setTracksPageForSnapshot (true);
        e->setActivityForSnapshot (false, true, false);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile (shot.name));
        e->setTracksPageForSnapshot (false); // the page is remembered in EditorMemory: the editors below start on the cells
    }

    // Switching between Sequencer (Tracks page) and dedicated Drummer view keeps Sequencer grid hidden in Drummer and restores it on return.
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (editor.get());
        e->setPanelOpenForSnapshot (true);
        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        e->selectVoiceForSnapshot (4);
        e->setTracksPageForSnapshot (true);
        e->setDrummerViewForSnapshot (true);
        const bool hiddenInDrummer = ! e->getGridForSnapshot().isVisible() && e->getDrummerPanelForSnapshot().isVisible();
        e->setDrummerViewForSnapshot (false);
        const bool restoredInSeq = e->getGridForSnapshot().isVisible() && ! e->getDrummerPanelForSnapshot().isVisible();
        std::printf ("view switch: grid hidden in Drummer %d, restored in Sequencer %d (expect 1 1)\n", hiddenInDrummer, restoredInSeq);
        e->setTracksPageForSnapshot (false);
    }

    // Row 2 at its narrowest: 900 px, Tracks on, Follow and 64 steps. Nothing overlaps, and the page tabs keep their long labels
    // while they have room for them.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (editor.get());
        e->setPanelOpenForSnapshot (true);
        editor->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
        e->setLengthAndPageForSnapshot (64, 1);
        e->selectVoiceForSnapshot (4);
        e->setTracksPageForSnapshot (true);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracks_64_min.png"));
        const auto row = e->rowTwoForSnapshot();
        bool apart = true;

        for (size_t i = 0; i + 1 < row.size(); ++i)
            apart = apart && row[i].getRight() <= row[i + 1].getX();

        std::printf ("row 2 at 900 px with 64 steps: nothing overlaps %d, gap before Follow %d px, tab %.0f px, long labels %d (expect 1 >0 x 1)\n", apart,
                     row.back().getX() - row[row.size() - 2].getRight(), e->getPageTabWidthForSnapshot(), e->getPageTabWidthForSnapshot() >= PageStrip::kShortLabelWidth);
        e->setTracksPageForSnapshot (false);
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    }

    // The Tracks page's gestures through the real mouse handlers (synthesised events), one per kind of column, on a copy of the state.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (editor.get());
        e->setPanelOpenForSnapshot (true);
        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        e->setTracksPageForSnapshot (true);
        auto& grid = e->getGridForSnapshot();
        using Col = StepGrid::TrackColumn;
        const juce::ModifierKeys none, shift (juce::ModifierKeys::shiftModifier);
        auto at = [&] (int v, Col c) { return grid.trackValueRectForSnapshot (v, c).getCentre(); };
        auto click = [&] (juce::Point<int> p)
        {
            grid.mouseDown (makeEvent (grid, p, none, p, false));
            grid.mouseUp (makeEvent (grid, p, none, p, false));
        };
        auto dragUp = [&] (juce::Point<int> p, int pixels, juce::ModifierKeys m)
        {
            grid.mouseDown (makeEvent (grid, p, m, p, false));
            const int sign = pixels < 0 ? -1 : 1;
            for (int d = 4; d <= std::abs (pixels); d += 4) // a real drag reports many small moves
                grid.mouseDrag (makeEvent (grid, p.translated (0, -sign * d), m, p, true));
            grid.mouseUp (makeEvent (grid, p.translated (0, -pixels), m, p, true));
        };

        // Drag: Level of BD 100 -> 80 (20 px down), one undo; Shift is finer; double-click goes back to 100.
        dragUp (at (0, Col::level), -20, none);
        const bool levelDragged = pattern.getLevel (0) == 80;
        const bool selected = grid.getSelectedVoice() == 0;
        e->undo();
        const bool levelUndone = pattern.getLevel (0) == 100;
        dragUp (at (0, Col::level), 40, shift);
        const bool fine = pattern.getLevel (0) == 106;
        grid.mouseDoubleClick (makeEvent (grid, at (0, Col::level), none, at (0, Col::level), false));
        const bool levelDefault = pattern.getLevel (0) == 100;

        // Swing  of Tom LF, in Auto with the global swing at 62: the drag starts from 62 (20 px up = +5), one undo goes back to Auto,
        // Shift is finer (40 px = +1) and double-click returns to Auto. The global swing never moves.
        const int globalSwing = pattern.getSwing();
        pattern.setSwing (62);
        dragUp (at (6, Col::swing), 20, none);
        const bool swingDragged = pattern.getTrackSwing (6) == 67;
        e->undo();
        const bool swingUndone = pattern.getTrackSwing (6) == trado::groove::kFollowGlobalSwing;
        dragUp (at (6, Col::swing), 40, shift);
        const bool swingFine = pattern.getTrackSwing (6) == 63;
        grid.mouseDoubleClick (makeEvent (grid, at (6, Col::swing), none, at (6, Col::swing), false));
        const bool swingAuto = pattern.getTrackSwing (6) == trado::groove::kFollowGlobalSwing && pattern.getSwing() == 62;
        dragUp (at (6, Col::swing), 400, none);
        const bool swingTop = pattern.getTrackSwing (6) == trado::groove::kMaxSwing;
        grid.mouseDoubleClick (makeEvent (grid, at (6, Col::swing), none, at (6, Col::swing), false));
        pattern.setSwing (globalSwing);

        // Track steps of SD starts at the part's 16; Rotate of SD +2; double-click on each goes back.
        dragUp (at (1, Col::trackSteps), 16, none);
        const bool steps = pattern.getTrackLength (1) == 20;
        dragUp (at (1, Col::rotate), 12, none);
        const bool rotated = pattern.getRotation (1) == 2;
        grid.mouseDoubleClick (makeEvent (grid, at (1, Col::trackSteps), none, at (1, Col::trackSteps), false));
        grid.mouseDoubleClick (makeEvent (grid, at (1, Col::rotate), none, at (1, Col::rotate), false));
        const bool stepsBack = pattern.getTrackLength (1) == trado::tracklen::kFollowPattern && pattern.getRotation (1) == 0;

        // Click on a number opens its menu (the menu's own action here, as with Choke); one undo each.
        const int stepsItems = grid.buildTrackValueMenu (1, Col::trackSteps).getNumItems();
        grid.applyTrackMenuChoice (1, Col::trackSteps, 100 + 12);
        const bool stepsMenu = pattern.getTrackLength (1) == 12;
        e->undo();
        const bool stepsMenuUndone = pattern.getTrackLength (1) == trado::tracklen::kFollowPattern;
        grid.applyTrackMenuChoice (1, Col::level, 100 + 50);
        grid.applyTrackMenuChoice (2, Col::swing, 100 + 66);
        grid.applyTrackMenuChoice (3, Col::rotate, 200 - 2);
        const bool menusSet = pattern.getLevel (1) == 50 && pattern.getTrackSwing (2) == 66 && pattern.getRotation (3) % 16 == 14;
        grid.applyTrackMenuChoice (1, Col::level, 1);
        grid.applyTrackMenuChoice (2, Col::swing, 1);
        grid.applyTrackMenuChoice (3, Col::rotate, 1);
        const bool menusDefault = pattern.getLevel (1) == 100 && pattern.getTrackSwing (2) == trado::groove::kFollowGlobalSwing && pattern.getRotation (3) == 0;
        // A press that stays under 3 px changes nothing (it is a click).
        const int levelBefore = pattern.getLevel (0);
        const auto pressAt = at (0, Col::level);
        grid.mouseDown (makeEvent (grid, pressAt, none, pressAt, false));
        grid.mouseDrag (makeEvent (grid, pressAt.translated (0, -2), none, pressAt, true));
        grid.mouseUp (makeEvent (grid, pressAt.translated (0, -2), none, pressAt, true));
        const bool clickKeepsValue = pattern.getLevel (0) == levelBefore;
        grid.mouseDoubleClick (makeEvent (grid, pressAt, none, pressAt, false)); // also cancels the menu the click scheduled

        // Cycle: Direction of SD forward -> backward, one undo. List: Choke of SD to group 3 (the menu's own action), one undo.
        click (at (1, Col::direction));
        const bool cycled = pattern.getDirection (1) == trado::direction::kBackward;
        e->undo();
        const bool cycleUndone = pattern.getDirection (1) == trado::direction::kForward;
        const int chokeItems = grid.buildTrackValueMenu (1, Col::choke).getNumItems();
        grid.applyTrackMenuChoice (1, Col::choke, 4);
        const bool choked = pattern.getChoke (1) == 3;
        e->undo();
        const bool chokeUndone = pattern.getChoke (1) == 0;

        // Click: Lock and Hide of RS (not undoable); the last visible track cannot be hidden.
        click (at (2, Col::lock));
        click (at (2, Col::hide));
        const bool switched = pattern.getLocked (2) && pattern.getHidden (2);
        e->undo();
        const bool notUndone = pattern.getLocked (2) && pattern.getHidden (2);

        for (int v = 0; v < trado::kDefaultRows; ++v)
            pattern.setHidden (v, v != 5);

        click (at (5, Col::hide));
        const bool lastKept = ! pattern.getHidden (5) && e->getBottomPanelForSnapshot().getStatusText().contains ("last visible");

        // Offset  of BD: 20 px up = +10 ms, one undo back to 0; Shift is finer (40 px = +3); double-click 0; it stops at +63 and -63;
        // the menu sets -20 (one undo). The step offsets never move.
        for (int v = 0; v < trado::kDefaultRows; ++v)
            pattern.setHidden (v, false);

        dragUp (at (0, Col::offset), 20, none);
        const bool offsetDragged = pattern.getTrackOffset (0) == 10;
        e->undo();
        const bool offsetUndone = pattern.getTrackOffset (0) == 0;
        dragUp (at (0, Col::offset), 40, shift);
        const bool offsetFine = pattern.getTrackOffset (0) == 3;
        grid.mouseDoubleClick (makeEvent (grid, at (0, Col::offset), none, at (0, Col::offset), false));
        const bool offsetZero = pattern.getTrackOffset (0) == 0;
        dragUp (at (0, Col::offset), 400, none);
        const bool offsetTop = pattern.getTrackOffset (0) == trado::nudge::kMaxMs;
        dragUp (at (0, Col::offset), -400, none);
        const bool offsetBottom = pattern.getTrackOffset (0) == trado::nudge::kMinMs;
        grid.mouseDoubleClick (makeEvent (grid, at (0, Col::offset), none, at (0, Col::offset), false));
        const int offsetItems = grid.buildTrackValueMenu (0, Col::offset).getNumItems();
        grid.applyTrackMenuChoice (0, Col::offset, 1000 - 20);
        const bool offsetMenu = pattern.getTrackOffset (0) == -20;
        e->undo();
        bool stepsUntouched = pattern.getTrackOffset (0) == 0;

        for (int st = 0; st < 16; ++st)
            stepsUntouched = stepsUntouched && pattern.getStepOffset (0, st) == 0;

        std::printf ("tracks page: level drag 80 %d (selects the track %d), undo %d, Shift fine %d, double-click 100 %d; steps 20 %d, rotate +2 %d, "
                     "double-clicks back %d (expect 1 1 1 1 1 1 1 1)\n", levelDragged, selected, levelUndone, fine, levelDefault, steps, rotated, stepsBack);
        std::printf ("tracks page: swing drag from the global 62 to 67 %d, undo to Auto %d, Shift fine 63 %d, double-click Auto %d, stops at 75 %d "
                     "(expect 1 1 1 1 1)\n", swingDragged, swingUndone, swingFine, swingAuto, swingTop);
        std::printf ("tracks page: number menus: steps %d items (expect 21), 12 %d, undo %d; level 50, swing 66, rotate -2 %d; defaults %d; a click under 3 px keeps the value %d "
                     "(expect 1 1 1 1 1)\n", stepsItems, stepsMenu, stepsMenuUndone, menusSet, menusDefault, clickKeepsValue);
        std::printf ("tracks page: direction cycles %d, undo %d; choke menu %d items (expect 9), group 3 %d, undo %d; lock and hide %d, not undoable %d, "
                     "last visible kept %d (expect 1 1 1 1 1 1 1)\n", cycled, cycleUndone, chokeItems, choked, chokeUndone, switched, notUndone, lastKept);
        std::printf ("tracks page: offset drag +10 ms %d, undo 0 %d, Shift fine +3 %d, double-click 0 %d, stops at +63 %d and -63 %d; menu %d items (expect 11), "
                     "-20 %d, undo with the steps untouched %d (expect 1 1 1 1 1 1 1 1)\n", offsetDragged, offsetUndone, offsetFine, offsetZero, offsetTop, offsetBottom,
                     offsetItems, offsetMenu, stepsUntouched);

        e->setTracksPageForSnapshot (false);
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    }

    // Drummer view  on its own processor: entering the view writes nothing; choosing a style and moving the pad do.
    {
        TradoProcessor drummerProcessor;
        std::unique_ptr<juce::AudioProcessorEditor> editor (drummerProcessor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (editor.get());
        e->setPanelOpenForSnapshot (true);
        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        e->setDrummerViewForSnapshot (true);
        auto& panel = e->getDrummerPanelForSnapshot();
        panel.setEntropyForSnapshot (1); // the dice repeat from run to run, and so does every PNG drawn after one

        if (! panel.chooseStyleById ("rock") && ! panel.getLibrary().styles.empty())
            panel.chooseStyleById (panel.getLibrary().styles.front().style.id);

        // The snare locked for the Drummer in section A (as a hand edit in this view would leave it): kept as a guide by the pad move.
        drummerProcessor.getDrummerState().setLocked (0, 1, true);
        // A track setting the Drummer does not correct: the panel warns about it.
        drummerProcessor.getPattern().setRotation (0, 3);
        panel.setPadForSnapshot (0.4, 0.6);
        e->setPlayingStepForSnapshot (5);
        panel.sync();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer.png"));

        // The same view without the rotation warning, at 2x, for the cover of the manual.
        drummerProcessor.getPattern().setRotation (0, 0);
        panel.sync();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), dir.getChildFile ("cover_editor.png"));
        drummerProcessor.getPattern().setRotation (0, 3);
        panel.sync();

        // The mouse over Crash (on in rock, silent at this point of the pad): the pad shades where it sounds. Timed: the zone is
        // sampled through the pure generator on the message thread.
        {
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            panel.hoverPieceForSnapshot (static_cast<int> (trado::style::Piece::crash));
            std::printf ("pad zone of Crash: %.1f ms\n", juce::Time::getMillisecondCounterHiRes() - t0);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_zone.png"));
            panel.hoverPieceForSnapshot (-1);
        }

        // Dedicated Drummer workspace at 1260 x 760 (D163 target), stopped transport state, minimum open (1100 x 817), and minimum folded height (1100 x 687).
        editor->setSize (1260, 760);
        panel.sync();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_1260.png"));
        e->setPlayingStepForSnapshot (-1);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_stopped.png"));
        e->setPlayingStepForSnapshot (5);
        editor->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
        panel.sync();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_min.png"));
        editor->setSize (TradoEditor::kMinWidth, TradoEditor::kMinFoldedHeight);
        panel.sync();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_min_folded.png"));
        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);

        // Exercise both preview layouts using actual pattern rows, then restore the fixture for the remaining checks.
        {
            using Preview = trado::drummerui::LiveGroovePreview;
            std::vector<Preview::Row> testRows (14);
            for (int i = 0; i < 14; ++i)
            {
                testRows[static_cast<std::size_t> (i)].label = trado::kVoices[static_cast<std::size_t> (i)].label;
                testRows[static_cast<std::size_t> (i)].group = i == 4 || i == 5 ? 1 : (i >= 6 && i <= 11 ? 2 : 0);
                testRows[static_cast<std::size_t> (i)].velocities[0] = static_cast<std::uint8_t> (60 + i);
            }
            testRows[5].accents[0] = true;
            const bool grouped = Preview::compactRows (testRows);
            const bool valid = grouped && testRows.size() == 8 && testRows[0].label == "BD"
                            && testRows[4].label == "Hat" && testRows[4].velocities[0] == 65 && testRows[4].accents[0]
                            && testRows[5].label == "Toms" && testRows[5].velocities[0] == 71
                            && testRows[5].colour == juce::Colour (trado::iconColour (trado::IconId::tomLow))
                            && testRows[6].label == "Crash" && testRows[7].label == "Ride";
            std::vector<Preview::Row> lightRows (5);
            lightRows[3].group = lightRows[4].group = 1;
            if (! valid || Preview::compactRows (lightRows) || lightRows.size() != 5)
            {
                std::fprintf (stderr, "live preview grouping failed\n");
                return 1;
            }

            auto& dp = drummerProcessor.getPattern();
            std::array<std::uint32_t, trado::kDefaultRows * 16> saved {};
            for (int row = 0; row < trado::kDefaultRows; ++row)
                for (int step = 0; step < 16; ++step)
                    saved[static_cast<std::size_t> (row * 16 + step)] = dp.getRawAt (0, row, step);
            auto fixture = [&] (int active)
            {
                for (int row = 0; row < trado::kDefaultRows; ++row)
                    for (int step = 0; step < 16; ++step)
                        dp.setRawAt (0, row, step, row < active && (step + row) % 4 == 0
                                      ? trado::cell::pack (true, 70 + row * 3, 100, 1) : 0);
                panel.sync();
            };
            editor->setSize (1260, 760);
            fixture (5);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_preview_light.png"));
            fixture (14);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_preview_dense.png"));
            editor->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
            panel.sync();
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_preview_dense_min.png"));
            for (int row = 0; row < trado::kDefaultRows; ++row)
                for (int step = 0; step < 16; ++step)
                    dp.setRawAt (0, row, step, saved[static_cast<std::size_t> (row * 16 + step)]);
            editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
            panel.sync();
        }

        // The die of one piece (Advanced face, E10.2): only the hat's rows may change, and one undo puts them back.
        {
            auto& dp = drummerProcessor.getPattern();
            const auto hatRows = trado::drummer::preview::rowsOfPiece (dp, trado::style::Piece::hihat);
            std::array<std::uint32_t, trado::kDefaultRows * trado::kMaxSteps> before {};
            auto same = [&] (bool hatToo)
            {
                bool ok = true;
                for (int v = 0; v < trado::kDefaultRows; ++v)
                    if (hatToo || ((hatRows >> v) & 1u) == 0)
                        for (int st = 0; st < trado::kMaxSteps; ++st)
                            ok = ok && dp.getRaw (v, st) == before[static_cast<std::size_t> (v * trado::kMaxSteps + st)];
                return ok;
            };

            for (int v = 0; v < trado::kDefaultRows; ++v)
                for (int st = 0; st < trado::kMaxSteps; ++st)
                    before[static_cast<std::size_t> (v * trado::kMaxSteps + st)] = dp.getRaw (v, st);

            panel.rerollPieceForSnapshot (static_cast<int> (trado::style::Piece::hihat));
            const bool othersKept = same (false), changed = ! same (true);

            if (changed)
                e->undo();

            std::printf ("piece die: other rows kept %d, hat changed %d, undo restores %d (expect 1 x 1)\n", othersKept, changed, same (true));
        }

        // Clap switched on in rock, which has no clap of its own: it stays silent and the panel says so.
        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        panel.setAdvanced (false);
        drummerProcessor.getDrummerState().setLocked (0, 1, false);
        panel.togglePieceForSnapshot (static_cast<int> (trado::style::Piece::clap), true);
        panel.togglePieceForSnapshot (static_cast<int> (trado::style::Piece::rim), true);
        panel.setPadForSnapshot (0.5, 0.6);
        panel.sync();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_clap.png"));

        // The style browser: a click in the list only shows; Use style writes the part, and one undo restores its cells.
        {
            auto& dp = drummerProcessor.getPattern();
            auto cells = [&]
            {
                std::string t;
                for (int v = 0; v < trado::kDefaultRows; ++v)
                    for (int st = 0; st < dp.getNumSteps(); ++st)
                        t += std::to_string (dp.getRaw (v, st)) + ",";
                return t;
            };

            const auto before = cells();
            const auto styleBefore = drummerProcessor.getDrummerState().recipe (0).style;

            if (auto* picker = panel.openStylePickerForSnapshot())
            {
                const auto& lib = panel.getLibrary();
                std::string other;
                for (const auto& entry : lib.styles)
                    if (entry.style.id != styleBefore && (other.empty() || entry.fromUser))
                        other = entry.style.id; // a user style when there is one: its long name shows how the button wraps

                // Choosing a style in the browser writes it at once; Cancel gives everything back.
                picker->showStyle (other);
                const bool applied = cells() != before && drummerProcessor.getDrummerState().recipe (0).style == other && picker->getShownId() == other;
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_style_browser.png"));
                const auto openExplore = [] (auto&& self, juce::Component& parent) -> bool
                {
                    for (auto* child : parent.getChildren())
                    {
                        if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Explore filters")
                        { button->onClick(); return true; }
                        if (self (self, *child)) return true;
                    }
                    return false;
                };
                if (openExplore (openExplore, *picker))
                    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_style_explore.png"));
                picker->toggleTag ("rock"); // a factory tag: the list keeps the rock styles
                picker->toggleTag ("funk");  // another genre is an alternative: rock or funk
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_style_tags.png"));
                picker->toggleTag ("rock");
                picker->toggleTag ("funk");
                panel.closeStylePickerForSnapshot (false);
                const bool cancelled = cells() == before && drummerProcessor.getDrummerState().recipe (0).style == styleBefore;

                // Done keeps the last style looked at, and the whole visit is one undo step.
                picker = panel.openStylePickerForSnapshot();
                std::string third;
                for (const auto& entry : lib.styles)
                    if (entry.style.id != styleBefore && entry.style.id != other)
                        third = entry.style.id;
                picker->showStyle (third);
                picker->showStyle (other);
                panel.closeStylePickerForSnapshot (true);
                const bool kept = drummerProcessor.getDrummerState().recipe (0).style == other && cells() != before;
                panel.sync();
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_style.png"));
                e->undo();
                const bool undone = cells() == before;
                std::printf ("style browser: a click writes at once %d, Cancel gives it back %d, Done keeps it %d, one undo restores the cells %d (expect 1 1 1 1)\n",
                             applied, cancelled, kept, undone);
                panel.chooseStyleById (styleBefore);

                // A song that brings a style of its own: a Song chip appears, the style is marked Song and it wins over a factory id.
                {
                    auto& ds = drummerProcessor.getDrummerState();
                    ds.songStyles = { R"({"schema":1,"type":"style","id":"song-sketch","name":"Song sketch","description":"A style that travels inside the song: kick on one and three, snare on two and four.","tags":["rock","mid"],"anchor":[{"id":"a","x":[0,1],"pattern":{"kick":"|O--- ---- O--- ----|","snare":"|---- O--- ---- O---|"}}]})" };
                    panel.sync(); // the panel builds its library again with the song's own style on top
                    drummerProcessor.editorMemory.styleFilter = {};
                    drummerProcessor.editorMemory.styleFilter.sources.song = true;
                    auto* songPicker = panel.openStylePickerForSnapshot();
                    songPicker->showStyle ("song-sketch");
                    const auto* mine = panel.getLibrary().find ("song-sketch");
                    const bool listed = mine != nullptr && mine->fromSong && trado::style::filtered (panel.getLibrary(), drummerProcessor.editorMemory.styleFilter).size() == 1;
                    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_style_song.png"));
                    panel.closeStylePickerForSnapshot (false);
                    ds.songStyles.clear();
                    drummerProcessor.editorMemory.styleFilter = {};
                    panel.sync();
                    std::printf ("song style: listed under the Song chip %d, gone with the song %d (expect 1 1)\n", listed, panel.getLibrary().find ("song-sketch") == nullptr);
                    panel.chooseStyleById (styleBefore);
                }

                // < > walk the window's filtered list (kept in the processor) and write each style.
                auto& filter = drummerProcessor.editorMemory.styleFilter;
                filter = {};
                filter.tags = { "rock" };
                const auto expected = trado::style::neighbour (lib, filter, styleBefore, 1);
                const auto cellsBefore = cells();
                const bool stepped = panel.stepStyle (1) && drummerProcessor.getDrummerState().recipe (0).style == expected && cells() != cellsBefore;
                panel.sync();
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_style_step.png"));
                const bool back = panel.stepStyle (-1) && drummerProcessor.getDrummerState().recipe (0).style == trado::style::neighbour (lib, filter, expected, -1);
                std::printf ("style < >: next writes the next style with the tag %d, previous goes back %d (expect 1 1)\n", stepped, back);
                filter = {};
                panel.chooseStyleById (styleBefore);
            }
            else
                std::printf ("style browser: did not open\n");
        }

        // "Nothing happened" (E10.6 step 7): each gesture that changes nothing, or less than it seems, says so in the status line.
        {
            using P = trado::style::Piece;
            panel.chooseFillsForSnapshot (2);
            std::printf ("nothing happened: Fills on 16 steps -> \"%s\"\n", panel.getStatusText().toRawUTF8());
            panel.chooseFillsForSnapshot (0);
            panel.togglePieceForSnapshot (static_cast<int> (P::clap), false);
            panel.togglePieceForSnapshot (static_cast<int> (P::clap), true);
            std::printf ("nothing happened: Clap on in rock -> \"%s\"\n", panel.getStatusText().toRawUTF8());
            panel.togglePieceForSnapshot (static_cast<int> (P::clap), false);
            panel.togglePieceForSnapshot (static_cast<int> (P::crash), false);
            panel.togglePieceForSnapshot (static_cast<int> (P::crash), true);
            std::printf ("nothing happened: Crash on at the pad's point -> \"%s\"\n", panel.getStatusText().toRawUTF8());
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_status_silent.png"));
            panel.showTransient ({});
            panel.rerollForSnapshot();
            std::printf ("nothing happened: dice -> %s\n", panel.getStatusText().startsWith ("Reroll") ? panel.getStatusText().toRawUTF8()
                                                                                                         : "no message (it changed a figure)");
            panel.showTransient ({});
            panel.moveMannerForSnapshot (static_cast<int> (P::ride), 0.2);
            std::printf ("nothing happened: Ride way -> \"%s\"\n", panel.getStatusText().toRawUTF8());
            panel.moveMannerForSnapshot (static_cast<int> (P::ride), 0.0);
            panel.showTransient ({});
        }

        // Dedicated Drummer workspace widgets through their real mouse handlers (synthesised events).
        {
            using P = trado::style::Piece;
            auto& bottom = e->getBottomPanelForSnapshot();
            auto& ds = drummerProcessor.getDrummerState();
            auto& cards = panel.getCardsForSnapshot();
            auto& fillButtons = panel.getFillsForSnapshot();
            const juce::ModifierKeys none;
            auto press = [&] (juce::Component& c, juce::Point<int> p)
            {
                c.mouseDown (makeEvent (c, p, none, p, false));
                c.mouseUp (makeEvent (c, p, none, p, false));
            };

            // Clicking ON/OFF toggle on Crash card toggles it and records one undo step.
            const bool crashBefore = ds.recipe (0).isPieceOn (P::crash);
            press (cards, cards.toggleBoundsForSnapshot (static_cast<int> (P::crash)).getCentre());
            const bool toggled = ds.recipe (0).isPieceOn (P::crash) != crashBefore;
            press (cards, cards.toggleBoundsForSnapshot (static_cast<int> (P::crash)).getCentre());

            // Clicking Lock toggle on Kick card locks Kick and updates keepText().
            const int kickRow = trado::style::roleRow (trado::style::Role::kick);
            const bool lockBefore = ds.isLocked (0, kickRow);
            press (cards, cards.lockBoundsForSnapshot (static_cast<int> (P::kick)).getCentre());
            const bool locked = ds.isLocked (0, kickRow) != lockBefore && panel.keepText().contains ("BD");
            press (cards, cards.lockBoundsForSnapshot (static_cast<int> (P::kick)).getCentre());

            // Fills: Half button on 16-step part updates fills and notifies in status line.
            const int fw = (fillButtons.getWidth() - 4) / 2;
            const int fh = std::max (24, (fillButtons.getHeight() - 20) / 2);
            press (fillButtons, { fw / 2, 16 + fh + 4 + fh / 2 });
            const bool half = ds.fills[0] > trado::drummer::kFillsBeatMax && ds.fills[0] <= trado::drummer::kFillsHalfMax;
            const bool fillsSaid = panel.getStatusText().startsWith ("Fills need");
            press (fillButtons, { fw / 2, 16 + fh / 2 });

            // Dragging HiHat Manner slider 30 px right moves manner in one gesture.
            const auto sb = cards.mannerBoundsForSnapshot (static_cast<int> (P::hihat));
            const auto from = sb.getCentre(), to = from + juce::Point<int> (30, 0);
            cards.mouseDown (makeEvent (cards, from, none, from, false));
            cards.mouseDrag (makeEvent (cards, to, none, from, true));
            cards.mouseUp (makeEvent (cards, to, none, from, true));
            const bool moved = ds.recipe (0).getManner (P::hihat) > 0.0;
            ds.recipe (0).setManner (P::hihat, 0.0);
            panel.sync();

            // Clicking "Edit 14 tracks in Sequencer ->" switches to Sequencer and back.
            auto& editSeqBtn = panel.getEditSequencerButtonForSnapshot();
            if (editSeqBtn.onClick)
                editSeqBtn.onClick();
            const bool switchedToSeq = e->getGridForSnapshot().isVisible() && ! panel.isVisible();
            e->setDrummerViewForSnapshot (true);
            const bool backToDrummer = ! e->getGridForSnapshot().isVisible() && panel.isVisible();

            std::printf ("mouse: piece card toggle %d, lock toggle %d, Fills Half %d (and says why %d), manner drag %d, switch to Seq %d / back %d (expect 7x 1)\n",
                         toggled, locked, half, fillsSaid, moved, switchedToSeq, backToDrummer);

            // Help line in Sequencer view over a grid cell, and fold chevron in Sequencer view.
            e->setDrummerViewForSnapshot (false);
            bottom.showTransient ({});
            juce::Component* gridComponent = &e->getGridForSnapshot();
            const auto cellCentre = e->getGridForSnapshot().cellRectForSnapshot (4, 3).getCentre();
            const_cast<StatusHelp&> (e->getStatusHelpForSnapshot()).mouseMove (makeEvent (*gridComponent, cellCentre, none, cellCentre, false));
            const auto overGrid = bottom.getStatusText();
            std::printf ("help line over a cell: \"%s\"\n", overGrid.toRawUTF8());
            bottom.setHelp ({});

            if (auto* fold = [&]() -> juce::Button* { for (auto* c : bottom.getChildren()) if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getName() == "Fold") return b; return nullptr; }())
            {
                const int h = editor->getHeight();
                fold->onClick();
                const bool folded = ! bottom.isOpen() && editor->getHeight() == h - TradoEditor::kFoldDelta && bottom.getHeight() == BottomPanel::kHeaderHeight;
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_sequencer_folded.png"));
                fold->onClick();
                std::printf ("fold: chevron folds to the header %d, unfolds back to %d px %d (now %d) (expect 1 1)\n", folded, h, bottom.isOpen() && editor->getHeight() == h, editor->getHeight());
            }
            e->setDrummerViewForSnapshot (true);
        }

        // The status line in Drummer view: transient message wins over help, help over fixed notice.
        {
            panel.showTransient ({});
            const auto notice = panel.getStatusText();
            panel.setHelp ("help text");
            const bool helpWins = panel.getStatusText() == "help text";
            panel.showTransient ("transient text");
            const bool transientWins = panel.getStatusText() == "transient text";
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_status_transient.png"));
            panel.setHelp ({});
            panel.showTransient ({});
            auto& g0 = e->getGridForSnapshot();
            const auto gridHelp = e->getStatusHelpForSnapshot().helpFor (&g0, e->getLocalPoint (&g0, g0.cellRectForSnapshot (0, 2).getCentre()), false);
            std::printf ("status line: notice \"%s\", help wins %d, transient wins %d (expect 1 1); grid help over a cell \"%s\"\n",
                         notice.toRawUTF8(), helpWins, transientWins, gridHelp.toRawUTF8());

            // Swing per track: CH, written by the Drummer, with its own swing gets a fixed notice; back in Auto it goes away.
            auto& dp = drummerProcessor.getPattern();
            dp.setTrackSwing (trado::style::roleRow (trado::style::Role::hat), 62);
            bool warning = false;
            const auto withSwing = panel.noticeList (warning);
            dp.setTrackSwing (trado::style::roleRow (trado::style::Role::hat), trado::groove::kFollowGlobalSwing);
            const auto withoutSwing = panel.noticeList (warning);
            const bool swingNotice = withSwing.joinIntoString ("|").contains ("CH swing 62 %") && ! withoutSwing.joinIntoString ("|").contains ("swing");
            std::printf ("drummer notice: CH with its own swing %d \"%s\" (expect 1)\n", swingNotice, withSwing[withSwing.size() - 1].toRawUTF8());
        }

        // Every part keeps its own recipe: changing part writes nothing; a Sequencer part shows the pad off with a hint; a drag on it
        // writes as on any part and starts its recipe from the last one used; Cmd+Z gives back its cells and makes it manual again.
        {
            auto& dp = drummerProcessor.getPattern();
            auto& ds = drummerProcessor.getDrummerState();
            auto cellsOf = [&] (int slot)
            {
                std::string t;
                for (int v = 0; v < dp.getNumRows(); ++v)
                    for (int st = 0; st < trado::kMaxSteps; ++st)
                        t += std::to_string (dp.getRawAt (slot, v, st)) + ",";
                return t;
            };

            e->selectPattern (0);
            const auto part1 = cellsOf (0);
            const auto recipe1 = ds.recipe (0);
            dp.setRawAt (1, 0, 0, trado::cell::pack (true, 100, 100, 1)); // a hand-made kick in part 2, which has no recipe
            const auto part2 = cellsOf (1);
            e->selectPattern (1);
            panel.sync();
            bool warning = false;
            const bool noWrite = cellsOf (0) == part1 && cellsOf (1) == part2;
            const bool manualShown = panel.isPadManualForSnapshot() && panel.isPadEnabledForSnapshot() && ! ds.hasRecipe (1);
            const auto notices = panel.noticeList (warning);
            const bool manualNotice = notices.size() == 1 && notices[0].startsWith ("Sequencer part") && ! warning;
            panel.showTransient ({});
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_manual.png"));

            panel.showTransient ({});
            panel.setPadForSnapshot (0.7, 0.75);
            const bool started = ds.hasRecipe (1) && ds.recipe (1).style == recipe1.style && juce::exactlyEqual (ds.recipe (1).complexity, 0.7) && cellsOf (1) != part2
                                 && cellsOf (0) == part1 && ds.recipe (0) == recipe1 && ! panel.isPadManualForSnapshot();
            const bool said = panel.getStatusText().startsWith ("Part 2 now has a recipe");
            panel.sync();
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_drummer_part_recipe.png"));

            e->undo();
            const bool undone = ! ds.hasRecipe (1) && cellsOf (1) == part2 && panel.isPadManualForSnapshot();
            e->redo();
            const bool redone = ds.hasRecipe (1) && juce::exactlyEqual (ds.recipe (1).complexity, 0.7) && cellsOf (1) != part2;

            // Choosing a style acts on the part shown only, and one undo gives back that part's style.
            std::string other;
            for (const auto& entry : panel.getLibrary().styles)
                if (entry.style.id != recipe1.style)
                    other = entry.style.id;
            const auto before = ds.recipe (1);
            panel.chooseStyleById (other);
            const bool chosen = ds.recipe (1).style == other && ds.recipe (0) == recipe1 && cellsOf (0) == part1;
            e->undo();
            const bool styleUndone = ds.recipe (1) == before;

            e->selectPattern (0);
            panel.sync();
            const bool backToPart1 = ds.recipe (0) == recipe1 && cellsOf (0) == part1 && ! panel.isPadManualForSnapshot();
            std::printf ("recipe per part: changing part writes nothing %d, manual part shown with the pad off %d and its notice %d, a drag starts its recipe "
                         "from the last one used %d (and says so %d), undo makes it manual again %d, redo %d, a style acts on its part only %d and undoes %d, "
                         "part 1 untouched %d (expect 1 1 1 1 1 1 1 1 1 1)\n",
                         noWrite, manualShown, manualNotice, started, said, undone, redone, chosen, styleUndone, backToPart1);
        }
    }

    // Velocity/Value mode at the default size (reduced chances are set after, for editor_chance.png).
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    auto* tradoEditor = dynamic_cast<TradoEditor*> (editor.get());
    tradoEditor->getGeneratePanelForSnapshot().setSeedsForSnapshot (1); // Generate's results repeat from run to run
    // The gear button names the current note map from the user's kits and last choice: neither may change the pictures.
    tradoEditor->setKitDirectoryForSnapshot (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_snapshot_no_kits"));
    tradoEditor->setLastNoteMapFileForSnapshot (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_snapshot_no_lastmap.xml"));
    tradoEditor->setPanelOpenForSnapshot (true);
    editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
    tradoEditor->selectVoiceForSnapshot (4);
    tradoEditor->setEditMode (1);
    tradoEditor->setPlayingStepForSnapshot (5);
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_velocity.png"));

    // Chance mode: a few steps with reduced chance (the corner mark shows in every mode).
    for (int st = 0; st < 16; ++st)
        for (int v : { 0, 1, 4, 8, 13 })
            pattern.setChance (v, st, (st * 7 + v * 13) % 101);

    tradoEditor->setEditMode (2 + 1);
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_chance.png"));

    // Note Repeat mode: a mix of divisions on the lit steps (the corner mark shows in every mode).
    for (int v = 0; v < trado::kDefaultRows; ++v)
        for (int st = 0; st < 16; ++st)
            pattern.setRepeat (v, st, 1 + (v * 3 + st * 5) % 4);

    tradoEditor->setEditMode (2);
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_repeat.png"));

    // Row 2: Step is home. A click on the mode that is already on, or on Tracks when it is on, goes back to Step; a click on another one
    // switches to it. The click goes through JUCE's own path (mouse down and up on the button): the radio group turns the other buttons
    // off with a click notification of their own, which is what lit two buttons at once in Studio Pro.
    {
        auto click = [&] (int index)
        {
            juce::Component& b = tradoEditor->getRowTwoButtonForSnapshot (index); // Button's mouse handlers are protected; Component's are not
            const auto centre = b.getLocalBounds().getCentre();
            b.mouseDown (makeEvent (b, centre, {}, centre, false));
            b.mouseUp (makeEvent (b, centre, {}, centre, false));
        };
        auto lit = [&]
        {
            int n = 0, which = -1;
            for (int i = 0; i < 7; ++i)
                if (tradoEditor->getRowTwoButtonForSnapshot (i).getToggleState())
                {
                    ++n;
                    which = i;
                }
            return n == 1 ? which : -1; // -1 when none or more than one is lit
        };

        tradoEditor->setEditMode (0);
        click (2);
        const bool toRepeat = tradoEditor->getEditModeForSnapshot() == 2 && lit() == 2;
        click (2);
        const bool repeatBack = tradoEditor->getEditModeForSnapshot() == 0 && lit() == 0;
        click (3);
        click (1);
        const bool switched = tradoEditor->getEditModeForSnapshot() == 1 && lit() == 1;
        click (5);
        const bool tracksOn = tradoEditor->getGridForSnapshot().isTracksPage() && ! tradoEditor->isCcPageForSnapshot() && lit() == 5;
        click (5);
        const bool tracksBack = ! tradoEditor->getGridForSnapshot().isTracksPage() && tradoEditor->getEditModeForSnapshot() == 0 && lit() == 0;
        click (6);
        const bool ccOn = tradoEditor->isCcPageForSnapshot() && ! tradoEditor->getGridForSnapshot().isTracksPage() && lit() == 6;
        click (6);
        const bool ccBack = ! tradoEditor->isCcPageForSnapshot() && tradoEditor->getEditModeForSnapshot() == 0 && lit() == 0;
        click (6);
        click (5);
        const bool ccToTracks = tradoEditor->getGridForSnapshot().isTracksPage() && ! tradoEditor->isCcPageForSnapshot() && lit() == 5;
        click (6);
        click (3);
        const bool modeLeavesCc = ! tradoEditor->isCcPageForSnapshot() && tradoEditor->getEditModeForSnapshot() == 3 && lit() == 3;
        click (0);
        const bool stepStays = tradoEditor->getEditModeForSnapshot() == 0 && lit() == 0;
        click (5);
        click (3);
        const bool modeLeavesTracks = ! tradoEditor->getGridForSnapshot().isTracksPage() && tradoEditor->getEditModeForSnapshot() == 3 && lit() == 3;
        click (0);
        std::printf ("row 2 modes: Repeat on %d, Repeat again = Step %d, another mode switches %d, Tracks on %d, Tracks again = Step %d, "
                     "CC on %d, CC again = Step %d, CC->Tracks %d, mode leaves CC %d, Step stays %d, a mode leaves Tracks %d (expect 11x 1)\n",
                     toRepeat, repeatBack, switched, tracksOn, tracksBack, ccOn, ccBack, ccToTracks, modeLeavesCc, stepStays, modeLeavesTracks);
    }

    // E17 (D130, Option A): CC lanes page snapshots (default and minimum width) + real mouse gesture checks.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        auto& pat = processor.getPattern();
        pat.setCcLaneConfig (0, { true, 74, 0, trado::cc::Mode::slide, 0 });
        pat.setCcLaneConfig (1, { true, 11, 2, trado::cc::Mode::latch, 12 });
        pat.setCcLaneConfig (2, { true, 1, 0, trado::cc::Mode::slide, 0 });
        pat.setCcLaneConfig (3, { false, 71, 0, trado::cc::Mode::latch, 0 });
        const int lane0[16] = { 24, 34, 46, 60, 74, 92, 108, 120, 112, 98, 86, 72, 60, 48, 38, 28 };
        const int lane1[16] = { 100, 100, 72, 72, 118, 118, 60, 60, 96, 96, 80, 112, 0, 0, 0, 0 };
        const int lane2[16] = { 12, 22, 34, 48, 64, 80, 94, 106, 96, 82, 66, 52, 38, 28, 20, 14 };
        for (int s = 0; s < 16; ++s)
        {
            pat.setCcValueAt (0, 0, s, lane0[s]);
            pat.setCcValueAt (0, 1, s, lane1[s]);
            pat.setCcValueAt (0, 2, s, lane2[s]);
        }

        for (const Shot shot : { Shot { TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight, true, "editor_cc.png" },
                                 Shot { TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight, true, "editor_cc_min.png" } })
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (processor.createEditor());
            auto* e = dynamic_cast<TradoEditor*> (ed.get());
            e->setPanelOpenForSnapshot (shot.panelOpen);
            ed->setSize (shot.w, shot.h);
            e->setCcPageForSnapshot (true);
            e->setPlayingStepForSnapshot (5);
            e->setActivityForSnapshot (true, true, false);
            writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), dir.getChildFile (shot.name));
            e->setCcPageForSnapshot (false);
        }

        // Real mouse gestures on CcLanesView: paint drag, Shift+drag ramp, Alt+click reset, header enable & mode toggles, undo/redo.
        std::unique_ptr<juce::AudioProcessorEditor> ed (processor.createEditor());
        auto* e = dynamic_cast<TradoEditor*> (ed.get());
        e->setPanelOpenForSnapshot (true);
        ed->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        e->setCcPageForSnapshot (true);
        auto& ccView = e->getCcLanesForSnapshot();
        const juce::ModifierKeys none, shift (juce::ModifierKeys::shiftModifier), alt (juce::ModifierKeys::altModifier);

        // Toggle lane 3 enable via header click.
        const auto enPt = ccView.enableRectForSnapshot (3).getCentre();
        ccView.mouseDown (makeEvent (ccView, enPt, none, enPt, false));
        ccView.mouseUp (makeEvent (ccView, enPt, none, enPt, false));
        const bool toggledEnable = pat.getCcEnabled (3);

        // Toggle lane 3 mode to Slide via header click.
        const auto slidePt = ccView.modeSegmentRectForSnapshot (3, true).getCentre();
        ccView.mouseDown (makeEvent (ccView, slidePt, none, slidePt, false));
        ccView.mouseUp (makeEvent (ccView, slidePt, none, slidePt, false));
        const bool toggledSlide = pat.getCcMode (3) == trado::cc::Mode::slide;

        // Shift+drag linear ramp across lane 3 steps 0..4 from bottom (0) to top (127).
        const auto r0 = ccView.stepRectForSnapshot (3, 0);
        const auto r4 = ccView.stepRectForSnapshot (3, 4);
        const juce::Point<int> pStart (r0.getCentreX(), r0.getBottom());
        const juce::Point<int> pEnd (r4.getCentreX(), r4.getY());
        ccView.mouseDown (makeEvent (ccView, pStart, shift, pStart, false));
        ccView.mouseDrag (makeEvent (ccView, pEnd, shift, pStart, true));
        ccView.mouseUp (makeEvent (ccView, pEnd, shift, pStart, true));
        const bool rampOk = pat.getCcValueAt (0, 3, 0) <= 4
                         && pat.getCcValueAt (0, 3, 2) >= 55 && pat.getCcValueAt (0, 3, 2) <= 72
                         && pat.getCcValueAt (0, 3, 4) >= 123;

        // Alt+click resets step 4 back to 0.
        const auto mid4 = r4.getCentre();
        ccView.mouseDown (makeEvent (ccView, mid4, alt, mid4, false));
        ccView.mouseUp (makeEvent (ccView, mid4, alt, mid4, false));
        const bool altResetOk = pat.getCcValueAt (0, 3, 4) == 0;

        // Undo restores step 4 to ~127, redo sets it back to 0.
        e->undo();
        const bool undoOk = pat.getCcValueAt (0, 3, 4) >= 123;
        e->redo();
        const bool redoOk = pat.getCcValueAt (0, 3, 4) == 0;

        std::printf ("cc page gestures: enable %d, slide %d, shift-ramp %d, alt-reset %d, undo %d, redo %d (expect 1 1 1 1 1 1)\n",
                     toggledEnable, toggledSlide, rampOk, altResetOk, undoOk, redoOk);

        e->setCcPageForSnapshot (false);
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    }

    // Sub-rows: Velocity + Note Repeat under CH, Velocity under BD, all three under the last track (which scrolls into view).
    using SubRowSpec = StepGrid::SubRowSpec;
    using trado::draw::Param;
    tradoEditor->setEditMode (0);
    tradoEditor->setSubRowsForSnapshot (0, { SubRowSpec { Param::velocity, false } });
    tradoEditor->setSubRowsForSnapshot (4, { SubRowSpec { Param::velocity, false }, SubRowSpec { Param::repeat, false } });
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_subrows.png"));

    tradoEditor->setSubRowsForSnapshot (13, { SubRowSpec { Param::velocity, false }, SubRowSpec { Param::chance, false },
                                              SubRowSpec { Param::repeat, false } });
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_subrows_scrolled.png"));

    {
        // Trackpad scrolling (two fingers = small "smooth" deltas) must move the grid from ANY zone: cells, track header, sub-row, header widgets.
        auto& grid = tradoEditor->getGridForSnapshot();
        std::printf ("grid content %d px in a view of %d px\n", grid.getContentHeightForSnapshot(), grid.getHeight());

        auto wheelAt = [&] (juce::Point<int> p, float dy)
        {
            juce::Component* target = grid.getComponentAt (p);
            target = target != nullptr ? target : &grid;
            const juce::MouseWheelDetails d { 0.0f, dy, false, true, false };
            target->mouseWheelMove (makeEvent (*target, target->getLocalPoint (&grid, p), juce::ModifierKeys(), p, false), d);
        };

        const auto cell = grid.cellRectForSnapshot (13, 5).getCentre();
        const auto sub = grid.subCellRectForSnapshot (13, 1, 5).getCentre();
        const juce::Point<int> header (6, grid.cellRectForSnapshot (13, 0).getCentreY()), note (110, grid.cellRectForSnapshot (13, 0).getCentreY());
        const char* names[] = { "cell", "sub-row", "track header", "note field" };
        const juce::Point<int> spots[] = { cell, sub, header, note };

        for (int i = 0; i < 4; ++i)
        {
            grid.setScrollYForSnapshot (100);
            const int before = grid.getScrollYForSnapshot();

            for (int k = 0; k < 40; ++k)
                wheelAt (spots[i], 0.002f); // 40 events of 0.002: each one alone is under one pixel
            std::printf ("wheel over %-12s: scroll %d -> %d\n", names[i], before, grid.getScrollYForSnapshot());
        }

        grid.setScrollYForSnapshot (0);
        tradoEditor->selectVoiceForSnapshot (13);
        std::printf ("selecting Ride reveals it: scroll %d of max %d\n", grid.getScrollYForSnapshot(), grid.getContentHeightForSnapshot() - grid.getHeight());
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_reveal_ride.png"));
        tradoEditor->selectVoiceForSnapshot (0);
    }

    {
        // The same at the minimum size, to check that the header still fits.
        std::unique_ptr<juce::AudioProcessorEditor> small (processor.createEditor());
        auto* se = dynamic_cast<TradoEditor*> (small.get());
        se->setPanelOpenForSnapshot (false);
        small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinFoldedHeight);
        se->selectVoiceForSnapshot (4);
        writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_subrows_min.png"));
    }

    tradoEditor->setSubRowsForSnapshot (13, {});
    tradoEditor->setSubRowsForSnapshot (0, {});
    tradoEditor->setSubRowsForSnapshot (4, {});

    // Draw lane  and ramp (§13.2), driven by synthesised mouse events through the real gesture code.
    {
        auto& grid = tradoEditor->getGridForSnapshot();
        const juce::ModifierKeys none, shift (juce::ModifierKeys::shiftModifier), alt (juce::ModifierKeys::altModifier);
        tradoEditor->setSubRowsForSnapshot (0, { SubRowSpec { Param::velocity, true } });
        tradoEditor->setSubRowsForSnapshot (4, { SubRowSpec { Param::chance, true }, SubRowSpec { Param::repeat, false } });

        auto at = [&] (int v, int sub, int column, float fy) // fy: 0 = top of the lane, 1 = bottom
        {
            const auto r = grid.subCellRectForSnapshot (v, sub, column);
            return juce::Point<int> (r.getCentreX(), r.getY() + juce::roundToInt (fy * (float) r.getHeight()));
        };

        auto press = [&] (juce::Point<int> p, juce::ModifierKeys m) { grid.mouseDown (makeEvent (grid, p, m, p, false)); };
        auto drag = [&] (juce::Point<int> from, juce::Point<int> p, juce::ModifierKeys m) { grid.mouseDrag (makeEvent (grid, p, m, from, true)); };
        auto release = [&] (juce::Point<int> from, juce::Point<int> p, juce::ModifierKeys m) { grid.mouseUp (makeEvent (grid, p, m, from, from != p)); };

        // Velocity lane of BD: press at step 1, jump to step 9 (the 7 steps in between are interpolated), then on to step 14 going down.
        const auto a = at (0, 0, 1, 0.8f), b = at (0, 0, 9, 0.1f), c = at (0, 0, 14, 0.7f);
        press (a, none);
        drag (a, b, none);
        drag (a, c, none);
        release (a, c, none);

        // Chance lane of CH: click step 2 low, Shift+click step 13 high -> straight ramp (steps in between get chance too, off or on).
        press (at (4, 0, 2, 0.9f), none);
        release (at (4, 0, 2, 0.9f), at (4, 0, 2, 0.9f), none);
        tradoEditor->setPlayingStepForSnapshot (5);
        pattern.setChance (4, 13, 100);
        press (at (4, 0, 13, 0.0f), shift);
        release (at (4, 0, 13, 0.0f), at (4, 0, 13, 0.0f), shift);

        std::printf ("BD velocity steps 0..15:");
        for (int st = 0; st < 16; ++st) std::printf (" %d", pattern.getVelocity (0, st));
        std::printf ("\nCH chance steps 0..15:");
        for (int st = 0; st < 16; ++st) std::printf (" %d", pattern.getChance (4, st));
        std::printf ("\n");

        // Alt+click in the lane restores the default velocity of step 9.
        press (at (0, 0, 9, 0.5f), alt);
        release (at (0, 0, 9, 0.5f), at (0, 0, 9, 0.5f), alt);
        std::printf ("BD velocity step 9 after Alt+click: %d (default %d)\n", pattern.getVelocity (0, 9), trado::cell::kDefaultVelocity);

        // Ramp in a compact sub-row: click step 2, Shift+click step 7 (no drag). The two steps keep their on/off state.
        tradoEditor->setSubRowsForSnapshot (1, { SubRowSpec { Param::velocity, false } });
        pattern.setVelocity (1, 2, 10);
        pattern.setVelocity (1, 7, 110);
        const bool on2 = pattern.get (1, 2), on7 = pattern.get (1, 7);
        press (at (1, 0, 2, 0.5f), none);
        release (at (1, 0, 2, 0.5f), at (1, 0, 2, 0.5f), none);
        press (at (1, 0, 7, 0.5f), shift);
        release (at (1, 0, 7, 0.5f), at (1, 0, 7, 0.5f), shift);
        std::printf ("SD velocity 2..7 after Shift+click ramp:");
        for (int st = 2; st <= 7; ++st) std::printf (" %d", pattern.getVelocity (1, st));
        std::printf ("  (steps 2/7 on before: %d/%d, after: %d/%d; step 4 on: %d)\n", on2, on7, pattern.get (1, 2), pattern.get (1, 7), pattern.get (1, 4));
        tradoEditor->setSubRowsForSnapshot (1, {});

        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_lane.png"));

        tradoEditor->setSubRowsForSnapshot (0, {});
        tradoEditor->setSubRowsForSnapshot (4, {});
    }

    // Time offset: the Offset sub-row under BD and the Offset column of
    // the Tracks page (BD -8 ms, CH +5 ms), then its gestures through the real mouse handlers. On a copy of the state, restored afterwards.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        auto& grid = tradoEditor->getGridForSnapshot();
        const juce::ModifierKeys none, shift (juce::ModifierKeys::shiftModifier), alt (juce::ModifierKeys::altModifier);
        tradoEditor->setLengthAndPageForSnapshot (16, 0);
        tradoEditor->setEditMode (0);
        tradoEditor->setPlayingStepForSnapshot (5);

        for (int st = 0; st < 16; ++st)
            pattern.setVelocity (0, st, 20 + (st * 53) % 108);

        pattern.setStepOffset (0, 4, 12);
        pattern.setStepOffset (0, 8, -35);
        pattern.setStepOffset (0, 12, -6);
        pattern.setTrackOffset (0, -8);
        pattern.setTrackOffset (4, 5);
        tradoEditor->setSubRowsForSnapshot (0, { SubRowSpec { Param::velocity, false }, SubRowSpec { Param::offset, false } });
        tradoEditor->setSubRowsForSnapshot (4, { SubRowSpec { Param::velocity, false }, SubRowSpec { Param::repeat, false } });
        tradoEditor->selectVoiceForSnapshot (0);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_offset.png"));

        // The same as a tall draw lane.
        tradoEditor->setSubRowsForSnapshot (0, { SubRowSpec { Param::offset, true } });
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_offset_lane.png"));

        // The Tracks page with the Offset column, at the default and the minimum width (the longest text, -63 ms, on Tom LF).
        tradoEditor->selectVoiceForSnapshot (4);
        tradoEditor->setTracksPageForSnapshot (true);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracks_offset.png"));
        tradoEditor->setTracksPageForSnapshot (false);
        {
            pattern.setTrackOffset (6, -63);
            std::unique_ptr<juce::AudioProcessorEditor> small (processor.createEditor());
            auto* se = dynamic_cast<TradoEditor*> (small.get());
            se->setPanelOpenForSnapshot (true);
            small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
            se->selectVoiceForSnapshot (4);
            se->setTracksPageForSnapshot (true);
            se->setActivityForSnapshot (false, true, false);
            writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracks_offset_min.png"));
            se->setTracksPageForSnapshot (false);
            pattern.setTrackOffset (6, 0);
        }

        // Gestures in the compact Offset sub-row of BD (sub-row 1): a vertical drag on step 5 (on, +12) 12 px up = +24, one undo = +12;
        // Alt+click = 0; Shift is finer (40 px = +6). Nothing but the offset changes.
        tradoEditor->setSubRowsForSnapshot (0, { SubRowSpec { Param::velocity, false }, SubRowSpec { Param::offset, false } });
        auto at = [&] (int v, int sub, int column, float fy)
        {
            const auto r = grid.subCellRectForSnapshot (v, sub, column);
            return juce::Point<int> (r.getCentreX(), r.getY() + juce::roundToInt (fy * (float) r.getHeight()));
        };
        auto press = [&] (juce::Point<int> p, juce::ModifierKeys m) { grid.mouseDown (makeEvent (grid, p, m, p, false)); };
        auto drag = [&] (juce::Point<int> from, juce::Point<int> p, juce::ModifierKeys m) { grid.mouseDrag (makeEvent (grid, p, m, from, true)); };
        auto release = [&] (juce::Point<int> from, juce::Point<int> p, juce::ModifierKeys m) { grid.mouseUp (makeEvent (grid, p, m, from, from != p)); };
        auto dragUp = [&] (juce::Point<int> p, int pixels, juce::ModifierKeys m)
        {
            press (p, m);
            for (int d = 4; d <= pixels; d += 4)
                drag (p, p.translated (0, -d), m);
            release (p, p.translated (0, -pixels), m);
        };

        const auto rawBefore = pattern.getRaw (0, 4);
        dragUp (at (0, 1, 4, 0.5f), 12, none); // 1 px = 1 ms, counted from the press
        const int dragged = pattern.getStepOffset (0, 4);
        const bool onlyOffset = (pattern.getRaw (0, 4) & ~trado::cell::kOffsetMask) == (rawBefore & ~trado::cell::kOffsetMask) && pattern.get (0, 4);
        tradoEditor->undo();
        const bool dragUndone = pattern.getStepOffset (0, 4) == 12;
        press (at (0, 1, 4, 0.5f), alt);
        release (at (0, 1, 4, 0.5f), at (0, 1, 4, 0.5f), alt);
        const bool altZero = pattern.getStepOffset (0, 4) == 0;
        dragUp (at (0, 1, 4, 0.5f), 44, shift);
        const int fine = pattern.getStepOffset (0, 4);

        // Shift+click ramp: step 9 (on, -35) clicked (a click on an on step switches it off, as in Velocity), then Shift+click on step 13 (-6).
        press (at (0, 1, 8, 0.5f), none);
        release (at (0, 1, 8, 0.5f), at (0, 1, 8, 0.5f), none);
        press (at (0, 1, 12, 0.5f), shift);
        release (at (0, 1, 12, 0.5f), at (0, 1, 12, 0.5f), shift);
        std::printf ("offset sub-row: BD 9..13 after Shift+click ramp:");
        for (int st = 8; st <= 12; ++st) std::printf (" %d", pattern.getStepOffset (0, st));
        std::printf ("  (expect -35 -28 -21 -13 -6)\n");

        // Tall lane: a press at the top of step 2 = +63, a stroke to the bottom of step 4 = -63 (step 3 in between: 0); the middle = 0.
        tradoEditor->setSubRowsForSnapshot (0, { SubRowSpec { Param::offset, true } });
        const auto top = at (0, 0, 1, 0.0f), bottom = at (0, 0, 3, 1.0f);
        press (top, none);
        drag (top, bottom, none);
        release (top, bottom, none);
        const bool lane = pattern.getStepOffset (0, 1) == 63 && pattern.getStepOffset (0, 2) == 0 && pattern.getStepOffset (0, 3) == -63;
        press (at (0, 0, 6, 0.5f), none);
        release (at (0, 0, 6, 0.5f), at (0, 0, 6, 0.5f), none);
        const bool middle = pattern.getStepOffset (0, 6) == 0;

        // Range operations on the selection, on the Offset value: ramp up over steps 1..7 = -63..+63; invert; +6 ms; each one undo.
        tradoEditor->selectVoiceForSnapshot (0);
        grid.selectRange (0, 6);
        grid.applyRangeOp (StepGrid::RangeOp::rampUp, Param::offset);
        const bool ramp = pattern.getStepOffset (0, 0) == -63 && pattern.getStepOffset (0, 3) == 0 && pattern.getStepOffset (0, 6) == 63;
        grid.applyRangeOp (StepGrid::RangeOp::invert, Param::offset);
        const bool inverted = pattern.getStepOffset (0, 0) == 63 && pattern.getStepOffset (0, 6) == -63;
        grid.applyRangeOp (StepGrid::RangeOp::plus, Param::offset);
        const bool plus = pattern.getStepOffset (0, 0) == 63 && pattern.getStepOffset (0, 6) == -57;
        tradoEditor->undo();
        tradoEditor->undo();
        const bool opsUndone = pattern.getStepOffset (0, 0) == -63 && pattern.getStepOffset (0, 6) == 63;
        grid.clearSelection();

        std::printf ("offset sub-row: drag 12 px up from +12 = %d (expect 24), only the offset changed %d, undo %d, "
                     "Alt+click 0 %d, Shift 44 px = %d (expect 6); lane top +63 / middle 0 / bottom -63 %d, click in the middle 0 %d; "
                     "range ramp %d, invert %d, +6 ms %d, two undos %d (expect 1 1 1 1 1 1 1 1 1 1)\n",
                     dragged, onlyOffset, dragUndone, altZero, fine, lane, middle, ramp, inverted, plus, opsUndone);

        tradoEditor->setSubRowsForSnapshot (0, {});
        tradoEditor->setSubRowsForSnapshot (4, {});
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        tradoEditor->selectVoiceForSnapshot (4);
    }

    // Selection, clipboard, range operations and keyboard shortcuts, driven through the real mouse / key handlers.
    {
        auto& grid = tradoEditor->getGridForSnapshot();
        auto& ruler = tradoEditor->getRulerForSnapshot();
        const juce::ModifierKeys none, shift (juce::ModifierKeys::shiftModifier);
        const auto savedClipboard = juce::SystemClipboard::getTextFromClipboard(); // the tool must not leave its text on the user's clipboard

        // The ruler's columns are the grid's columns: x of column c is the middle of the grid cell, minus the strip width.
        auto rulerAt = [&] (int column) { return juce::Point<int> (grid.cellRectForSnapshot (0, column).getCentreX() - StepGrid::kHeaderWidth, ruler.getHeight() / 2); };
        auto key = [&] (int code, juce::ModifierKeys m) { return tradoEditor->keyPressed (juce::KeyPress (code, m, 0)); };
        const juce::ModifierKeys cmd (juce::ModifierKeys::commandModifier);
        const juce::ModifierKeys cmdShift (juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier);
        auto velocities = [&] (int v, int from, int to) { for (int st = from; st <= to; ++st) std::printf (" %d", pattern.getVelocity (v, st)); };

        tradoEditor->selectVoiceForSnapshot (4);
        tradoEditor->setLengthAndPageForSnapshot (16, 0);
        tradoEditor->setEditMode (1);
        tradoEditor->setSubRowsForSnapshot (4, { SubRowSpec { Param::velocity, false } });
        for (int st = 0; st < 16; ++st) pattern.setVelocity (4, st, 20 + st * 6);

        // Drag over the ruler from step 5 to step 12 (columns 4..11); Shift+click then extends to step 14.
        const auto from = rulerAt (4);
        ruler.mouseDown (makeEvent (ruler, from, none, from, false));
        ruler.mouseDrag (makeEvent (ruler, rulerAt (8), none, from, true));
        ruler.mouseDrag (makeEvent (ruler, rulerAt (11), none, from, true));
        ruler.mouseUp (makeEvent (ruler, rulerAt (11), none, from, true));
        std::printf ("selection after drag: %d..%d\n", grid.getSelection().first, grid.getSelection().last);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_selection.png"));

        const auto sel = grid.getSelection();
        grid.applyRangeOp (StepGrid::RangeOp::rampUp, Param::velocity);
        std::printf ("ramp up   CH velocity 4..11:"); velocities (4, 4, 11); std::printf ("\n");
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_rangeop_ramp.png"));
        grid.applyRangeOp (StepGrid::RangeOp::rampDown, Param::velocity);
        std::printf ("ramp down CH velocity 4..11:"); velocities (4, 4, 11); std::printf ("\n");
        grid.applyRangeOp (StepGrid::RangeOp::flat, Param::velocity);
        std::printf ("flat      CH velocity 4..11:"); velocities (4, 4, 11); std::printf ("\n");
        grid.applyRangeOp (StepGrid::RangeOp::random, Param::velocity);
        std::printf ("random    CH velocity 4..11:"); velocities (4, 4, 11); std::printf ("  (outside: %d %d)\n", pattern.getVelocity (4, 3), pattern.getVelocity (4, 12));
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_rangeop_random.png"));
        grid.applyRangeOp (StepGrid::RangeOp::plus, Param::velocity);
        std::printf ("+10 %%     CH velocity 4..11:"); velocities (4, 4, 11); std::printf ("\n");
        grid.applyRangeOp (StepGrid::RangeOp::invert, Param::velocity);
        std::printf ("invert    CH velocity 4..11:"); velocities (4, 4, 11); std::printf ("\n");
        for (int i = 0; i < 6; ++i) tradoEditor->undo(); // the six operations were six edits
        std::printf ("after 6 undos (all ops reverted):"); velocities (4, 4, 11); std::printf ("  <- 44 50 56 62 68 74 80 86 expected\n");
        (void) sel;

        // Clipboard and shortcuts: copy steps 5..8, paste at step 13, undo, redo, duplicate, cut, clear.
        const auto onBefore = pattern.get (4, 12);
        grid.selectRange (4, 7);
        key ('c', cmd);
        grid.selectRange (12, 12);
        key ('v', cmd);
        std::printf ("Cmd+C then Cmd+V at step 13: selection %d..%d, velocity 13..16:", grid.getSelection().first, grid.getSelection().last);
        velocities (4, 12, 15);
        std::printf ("  (source 5..8:"); velocities (4, 4, 7); std::printf (")\n");
        key ('z', cmd);
        std::printf ("Cmd+Z: step 13 on %d (was %d), velocity 13:%d\n", pattern.get (4, 12), onBefore, pattern.getVelocity (4, 12));
        key ('z', cmdShift);
        std::printf ("Shift+Cmd+Z: velocity 13:%d\n", pattern.getVelocity (4, 12));
        grid.selectRange (0, 3);
        key ('d', cmd);
        std::printf ("Cmd+D of 1..4: selection %d..%d\n", grid.getSelection().first, grid.getSelection().last);
        key ('x', cmd);
        std::printf ("Cmd+X: steps %d..%d on:", grid.getSelection().first, grid.getSelection().last);
        for (int st = 4; st <= 7; ++st) std::printf (" %d", pattern.get (4, st));
        std::printf ("  clipboard starts with \"%s\"\n", juce::SystemClipboard::getTextFromClipboard().substring (0, 22).toRawUTF8());
        key (juce::KeyPress::escapeKey, none);
        std::printf ("Esc: has selection %d\n", grid.hasSelection());
        key (juce::KeyPress::deleteKey, none); // no selection: the whole track
        int stillOn = 0; for (int st = 0; st < 16; ++st) stillOn += pattern.get (4, st);
        std::printf ("Delete with no selection: steps still on in CH %d\n", stillOn);
        key ('z', cmd);
        stillOn = 0; for (int st = 0; st < 16; ++st) stillOn += pattern.get (4, st);
        std::printf ("Cmd+Z: steps on in CH %d\n", stillOn);

        tradoEditor->setSubRowsForSnapshot (4, {});
        grid.clearSelection();
        juce::SystemClipboard::copyTextToClipboard (savedClipboard);
    }

    // Undo / redo: every gesture is one edit. Driven by synthesised mouse events and the editor's own undo().
    {
        auto& grid = tradoEditor->getGridForSnapshot();
        const juce::ModifierKeys none;
        tradoEditor->setEditMode (0);
        const auto rect = [&] (int voice, int column) { return grid.cellRectForSnapshot (voice, column); };
        const auto before = pattern.getRaw (6, 2), before2 = pattern.getRaw (6, 3), before3 = pattern.getRaw (6, 4);

        const auto a = rect (6, 2).getCentre(), b = rect (6, 4).getCentre();
        grid.mouseDown (makeEvent (grid, a, none, a, false)); // one paint stroke over three cells = one edit
        grid.mouseDrag (makeEvent (grid, rect (6, 3).getCentre(), none, a, true)); // a real drag reports every column it crosses
        grid.mouseDrag (makeEvent (grid, b, none, a, true));
        grid.mouseUp (makeEvent (grid, b, none, a, true));
        const bool painted = pattern.get (6, 2) && pattern.get (6, 3) && pattern.get (6, 4);

        tradoEditor->undo();
        const bool undone = pattern.getRaw (6, 2) == before && pattern.getRaw (6, 3) == before2 && pattern.getRaw (6, 4) == before3;
        tradoEditor->redo();
        const bool redone = pattern.get (6, 2) && pattern.get (6, 3) && pattern.get (6, 4);
        std::printf ("undo: painted %d, one undo reverts the stroke %d, redo restores it %d\n", painted, undone, redone);
        tradoEditor->undo();
    }

    // Accent: Cmd+click toggles it on a step that is on; the other bits of the cell are not touched.
    {
        auto& grid = tradoEditor->getGridForSnapshot();
        const juce::ModifierKeys cmd (juce::ModifierKeys::commandModifier);
        tradoEditor->setEditMode (0);
        pattern.set (7, 4, true);
        pattern.set (7, 5, false);
        pattern.setVelocity (7, 4, 66);
        const auto bits = pattern.getRaw (7, 4);
        const auto p4 = grid.cellRectForSnapshot (7, 4).getCentre(), p5 = grid.cellRectForSnapshot (7, 5).getCentre();

        grid.mouseDown (makeEvent (grid, p4, cmd, p4, false));
        grid.mouseUp (makeEvent (grid, p4, cmd, p4, false));
        // A hand edit also sets the cell lock (bit 24, D55), which never changes how the cell sounds: mask it.
        const bool accented = pattern.getAccent (7, 4) && (pattern.getRaw (7, 4) & ~(trado::cell::kAccentMask | trado::cell::kLockMask)) == (bits & ~trado::cell::kLockMask);
        grid.mouseDown (makeEvent (grid, p5, cmd, p5, false)); // an off step: nothing happens, and the click does not switch it on
        grid.mouseUp (makeEvent (grid, p5, cmd, p5, false));
        const bool offStepUntouched = ! pattern.get (7, 5) && ! pattern.getAccent (7, 5);
        tradoEditor->undo();
        const bool undone = ! pattern.getAccent (7, 4) && pattern.getRaw (7, 4) == bits;
        tradoEditor->redo();
        grid.mouseDown (makeEvent (grid, p4, cmd, p4, false));
        grid.mouseUp (makeEvent (grid, p4, cmd, p4, false));
        const bool toggledOff = ! pattern.getAccent (7, 4);
        std::printf ("accent: Cmd+click sets only bit 18 %d, off step untouched %d, undo %d, second Cmd+click clears %d\n", accented,
                     offStepUntouched, undone, toggledOff);

    }

    // Flam: Cmd+Shift+click toggles it on a step that is on (the accent is Cmd alone); only bit 23 moves.
    {
        auto& grid = tradoEditor->getGridForSnapshot();
        const juce::ModifierKeys cmdShift (juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier);
        tradoEditor->setEditMode (0);
        pattern.set (6, 8, true);
        pattern.set (6, 9, false);
        const auto bits = pattern.getRaw (6, 8);
        const auto p8 = grid.cellRectForSnapshot (6, 8).getCentre(), p9 = grid.cellRectForSnapshot (6, 9).getCentre();

        grid.mouseDown (makeEvent (grid, p8, cmdShift, p8, false));
        grid.mouseUp (makeEvent (grid, p8, cmdShift, p8, false));
        const bool flammed = pattern.getFlam (6, 8) && ! pattern.getAccent (6, 8)
                             && (pattern.getRaw (6, 8) & ~(trado::cell::kFlamMask | trado::cell::kLockMask)) == (bits & ~trado::cell::kLockMask); // lock bit: see the accent
        grid.mouseDown (makeEvent (grid, p9, cmdShift, p9, false)); // an off step: nothing happens
        grid.mouseUp (makeEvent (grid, p9, cmdShift, p9, false));
        const bool offUntouched = ! pattern.get (6, 9) && ! pattern.getFlam (6, 9);
        tradoEditor->undo();
        const bool undone = ! pattern.getFlam (6, 8) && pattern.getRaw (6, 8) == bits;
        tradoEditor->redo();
        grid.mouseDown (makeEvent (grid, p8, cmdShift, p8, false));
        grid.mouseUp (makeEvent (grid, p8, cmdShift, p8, false));
        const bool toggledOff = ! pattern.getFlam (6, 8);
        std::printf ("flam: Cmd+Shift+click sets only bit 23 %d, off step untouched %d, undo %d, second click clears %d (expect 1 1 1 1)\n",
                     flammed, offUntouched, undone, toggledOff);
        pattern.set (6, 8, false);
    }

    // Groove panel: the sliders show the pattern's values, and moving one writes to the pattern.
    {
        pattern.setSwing (62);
        pattern.setHumanizeVelocity (8);
        pattern.setHumanizeTiming (6);
        pattern.setAccentVelocity (120);
        pattern.setBeatEmphasis (8);
        pattern.setNoteLength (80);
        pattern.setFlamTime (30);
        tradoEditor->setEditMode (0);
        tradoEditor->setPanelOpenForSnapshot (true);
        tradoEditor->openGroovePanelForSnapshot();
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_groove.png"));

        // Drive the panel's own sliders.
        std::function<void (juce::Component*)> visit = [&] (juce::Component* c)
        {
            if (auto* panel = dynamic_cast<GroovePanel*> (c))
            {
                std::vector<juce::Slider*> sliders;
                for (auto* child : panel->getChildren())
                    if (auto* sl = dynamic_cast<juce::Slider*> (child))
                        sliders.push_back (sl);

                if (sliders.size() == 7)
                {
                    // Layout C: Timing (swing, humanize timing), Velocity (humanize velocity, beat emphasis, accent), Notes.
                    sliders[0]->setValue (70.0, juce::sendNotificationSync);
                    sliders[1]->setValue (12.0, juce::sendNotificationSync);
                    sliders[2]->setValue (20.0, juce::sendNotificationSync);
                    sliders[3]->setValue (9.0, juce::sendNotificationSync);
                    sliders[4]->setValue (90.0, juce::sendNotificationSync);
                    sliders[5]->setValue (35.0, juce::sendNotificationSync);
                    sliders[6]->setValue (44.0, juce::sendNotificationSync);
                    const bool written = pattern.getSwing() == 70 && pattern.getHumanizeVelocity() == 20 && pattern.getHumanizeTiming() == 12
                                         && pattern.getBeatEmphasis() == 9 && pattern.getAccentVelocity() == 90 && pattern.getNoteLength() == 35
                                         && pattern.getFlamTime() == 44;
                    const bool plusText = sliders[3]->getTextFromValue (9.0) == "+9" && sliders[3]->getTextFromValue (0.0) == "0";
                    sliders[0]->mouseDoubleClick (makeEvent (*sliders[0], { 50, 10 }, juce::ModifierKeys(), { 50, 10 }, false));

                    // Beat emphasis alone lights the Groove button; double-click puts it back to 0.
                    trado::Pattern alone;
                    alone.setBeatEmphasis (5);
                    const bool lights = GroovePanel::isActive (alone) && ! GroovePanel::isActive (trado::Pattern {});
                    sliders[3]->mouseDoubleClick (makeEvent (*sliders[3], { 50, 10 }, juce::ModifierKeys(), { 50, 10 }, false));
                    std::printf ("groove panel: sliders write the pattern %d, double-click resets swing to %d (default 50); beat emphasis \"+9\" %d, "
                                 "lights the button %d, double-click 0 %d (expect 1 1 1 1)\n", written, pattern.getSwing(), plusText, lights,
                                 pattern.getBeatEmphasis() == 0);
                }
                else
                    std::printf ("groove panel: found %d sliders (expected 7)\n", (int) sliders.size());

                return;
            }

            for (auto* child : c->getChildren())
                visit (child);
        };
        visit (editor.get());

        tradoEditor->closeLayerForSnapshot(); // so later snapshots do not show it

        pattern.setSwing (50);
        pattern.setHumanizeVelocity (0);
        pattern.setHumanizeTiming (0);
        pattern.setAccentVelocity (127);
        pattern.setNoteLength (trado::notelen::kDefault);
        pattern.setFlamTime (trado::flam::kDefaultMs);
    }

    // Groove per part: the panel edits the SELECTED part (part 2 here, while part 1 keeps its own), names it, and Apply to all parts copies it.
    {
        for (int slot = 0; slot < trado::kNumPatterns; ++slot)
            pattern.setGrooveAt (slot, trado::groove::Settings {});

        pattern.setPatternName (1, "Verse");
        tradoEditor->selectPattern (1);
        tradoEditor->setPanelOpenForSnapshot (true);
        tradoEditor->openGroovePanelForSnapshot();
        bool editsSelected = false, buttonLitBefore = false, applied = false, buttonOffAfter = false;

        // The window of the check above is gone (closeLayerForSnapshot): drive the one just opened.
        std::vector<GroovePanel*> panels;
        std::function<void (juce::Component*)> find = [&] (juce::Component* c)
        {
            if (auto* gp = dynamic_cast<GroovePanel*> (c))
                panels.push_back (gp);

            for (auto* child : c->getChildren())
                find (child);
        };
        find (editor.get());

        std::function<void (juce::Component*)> visit = [&] (juce::Component* c)
        {
            if (auto* panel = dynamic_cast<GroovePanel*> (c); panel != nullptr && panel == panels.back())
            {
                juce::Slider* swing = nullptr;
                juce::Button* applyAll = nullptr;

                for (auto* child : panel->getChildren())
                {
                    if (auto* sl = dynamic_cast<juce::Slider*> (child); sl != nullptr && swing == nullptr)
                        swing = sl;

                    if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == "Apply to all parts")
                        applyAll = b;
                }

                if (swing == nullptr || applyAll == nullptr)
                {
                    std::printf ("groove per part: panel controls not found\n");
                    return;
                }

                swing->setValue (68.0, juce::sendNotificationSync);
                pattern.setHumanizeTimingAt (1, 9);
                editsSelected = pattern.getSwingAt (1) == 68 && pattern.getSwingAt (0) == trado::groove::kDefaultSwing;
                panel->sync();
                buttonLitBefore = applyAll->isEnabled();
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_groove_part.png"));
                applyAll->onClick();
                applied = true;

                for (int slot = 0; slot < pattern.getNumParts(); ++slot)
                    applied = applied && pattern.getGrooveAt (slot) == pattern.getGrooveAt (1);

                applied = applied && pattern.getGrooveAt (pattern.getNumParts()) == trado::groove::Settings {}; // only the parts that exist
                buttonOffAfter = ! applyAll->isEnabled();
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_groove_applied.png")); // the button off
                return;
            }

            for (auto* child : c->getChildren())
                visit (child);
        };
        if (! panels.empty())
            visit (editor.get());

        std::printf ("groove per part: the panel edits the selected part %d, Apply to all lit %d, copies to every part %d, then off %d (expect 1 1 1 1)\n",
                     editsSelected, buttonLitBefore, applied, buttonOffAfter);

        tradoEditor->closeLayerForSnapshot();

        for (int slot = 0; slot < trado::kNumPatterns; ++slot)
            pattern.setGrooveAt (slot, trado::groove::Settings {});

        pattern.setPatternName (1, {});
        tradoEditor->selectPattern (0);
    }

    // the settings panel with Song mode on and Send to Casal off, and the help of the second switch in the detail column.
    {
        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        tradoEditor->setPanelOpenForSnapshot (true);
        const bool songWas = pattern.getSongMode(), sendWas = pattern.getSendToCasal();
        pattern.setSongMode (true);
        pattern.setSendToCasal (false);
        tradoEditor->openGearPanelForSnapshot();
        std::function<void (juce::Component*)> find = [&] (juce::Component* c)
        {
            if (auto* gear = dynamic_cast<GearPanel*> (c))
            {
                gear->sync();
                gear->showHelpForSnapshot (2);
                return;
            }

            for (auto* child : c->getChildren())
                find (child);
        };
        find (editor.get());
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_gear_song.png"));
        pattern.setSongMode (songWas);
        pattern.setSendToCasal (sendWas);
    }

    // the settings panel behind the gear button (MIDI output channel and MIDI input), at the three window sizes.
    {
        struct Shot { int w, h; bool panelOpen; const char* file; };

        for (const auto& shot : { Shot { TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight, true, "editor_gear.png" },
                                  Shot { TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight, true, "editor_gear_min.png" },
                                  Shot { TradoEditor::kMinWidth, TradoEditor::kMinFoldedHeight, false, "editor_gear_min_folded.png" } })
        {
            editor->setSize (shot.w, shot.h);
            tradoEditor->setPanelOpenForSnapshot (shot.panelOpen);
            tradoEditor->openGearPanelForSnapshot();
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile (shot.file));

            if (shot.file == std::string ("editor_gear.png"))
            {
                // Drive the panel's own controls: they write the pattern's atomics.
                std::vector<juce::ComboBox*> combos;
                juce::ToggleButton* toggle = nullptr;
                std::function<void (juce::Component*)> visit = [&] (juce::Component* c)
                {
                    if (dynamic_cast<GearPanel*> (c) != nullptr)
                    {
                        for (auto* child : c->getChildren())
                        {
                            if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                                combos.push_back (box);
                            else if (auto* t = dynamic_cast<juce::ToggleButton*> (child))
                                toggle = t;
                        }

                        return;
                    }

                    for (auto* child : c->getChildren())
                        visit (child);
                };
                visit (editor.get());

                if (combos.size() == 3 && toggle != nullptr)
                {
                    const auto saved = pattern.getMidiChannel();
                    combos[0]->setSelectedId (10, juce::sendNotificationSync);
                    combos[1]->setSelectedId (6, juce::sendNotificationSync);   // channel 5
                    combos[2]->setSelectedId (61, juce::sendNotificationSync);  // note 60
                    toggle->setToggleState (false, juce::sendNotificationSync);
                    std::printf ("gear panel: out channel 10 %d, in channel 5 %d, base 60 %d, disabled %d (expect 1 1 1 1)\n", pattern.getMidiChannel() == 10,
                                 pattern.getInputChannel() == 5, pattern.getInputBase() == 60, ! pattern.getInputEnabled());
                    pattern.setMidiChannel (saved);
                    pattern.setInputChannel (trado::midiin::kOmni);
                    pattern.setInputBase (0);
                    pattern.setInputEnabled (true);
                }
                else
                    std::printf ("gear panel: found %d combos, toggle %d (expected 3, 1)\n", (int) combos.size(), toggle != nullptr);
            }

            tradoEditor->closeLayerForSnapshot();
        }

        editor->setSize (TradoEditor::kDefaultWidth, TradoEditor::kDefaultHeight);
        tradoEditor->setPanelOpenForSnapshot (true);
    }

    // step conditions, the Generate tab, the lock. Everything runs on a copy of the pattern: the state is
    // restored at the end so the snapshots below do not change.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);

        auto& grid = tradoEditor->getGridForSnapshot();
        tradoEditor->setEditMode (0);
        tradoEditor->setLengthAndPageForSnapshot (16, 0);

        // Condition mode: the labels show in the cells; the other modes show the wedge.
        pattern.setCondition (0, 4, trado::condition::k1of2);
        pattern.setCondition (0, 12, trado::condition::k1of3);
        pattern.setCondition (1, 12, trado::condition::k2of4);
        pattern.setCondition (4, 2, trado::condition::kFirst);
        pattern.setCondition (4, 6, trado::condition::k3of3);
        pattern.setCondition (4, 10, trado::condition::kNotFirst);
        pattern.setCondition (4, 1, trado::condition::k2of3); // an off step: the label is dim
        tradoEditor->setEditMode (4);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_condition.png"));
        tradoEditor->setEditMode (0);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_condition_wedge.png"));

        {
            // The manual's table of cell marks: one RS step per mark (on, accent, chance, repeat, condition, flam, cell lock), cropped
            // from the strip to the first seven cells at 2x. The crop is in editor coordinates of the default size (the playing frame
            // sits on step 6 in the other shots; here none is set).
            for (int s = 0; s < 7; ++s) // earlier shots leave marks on this row: start from plain steps
            {
                pattern.set (2, s, true);
                pattern.setAccent (2, s, false);
                pattern.setChance (2, s, trado::cell::kMaxChance);
                pattern.setRepeat (2, s, 1);
                pattern.setCondition (2, s, trado::condition::kAlways);
                pattern.setFlam (2, s, false);
                pattern.setCellLocked (2, s, false);
            }

            pattern.setAccent (2, 1, true);
            pattern.setChance (2, 2, 50);
            pattern.setRepeat (2, 3, 2);
            pattern.setCondition (2, 4, trado::condition::k1of2);
            pattern.setFlam (2, 5, true);
            pattern.setCellLocked (2, 6, true);
            tradoEditor->setPlayingStepForSnapshot (-1);
            const auto full = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
            writePng (full.getClippedImage ({ 2 * 258, 2 * 192, 2 * 352, 2 * 41 }), dir.getChildFile ("marks.png"));
            tradoEditor->setPlayingStepForSnapshot (5);
        }

        // Setting a condition through the grid is one undo step; Alt+click in Condition mode resets it.
        tradoEditor->setEditMode (4);
        const auto before = pattern.getRaw (8, 3);
        grid.setConditionOfRange (8, { 3, 5 }, trado::condition::k4of4);
        const bool set = pattern.getCondition (8, 3) == trado::condition::k4of4 && pattern.getCondition (8, 5) == trado::condition::k4of4
                         && pattern.getCondition (8, 6) == trado::condition::kAlways
                         && (pattern.getRaw (8, 3) & ~(trado::cell::kConditionMask | trado::cell::kLockMask)) == (before & ~(trado::cell::kConditionMask | trado::cell::kLockMask)); // lock bit: see the accent
        tradoEditor->undo();
        const bool undone = pattern.getRaw (8, 3) == before && pattern.getCondition (8, 5) == trado::condition::kAlways;
        tradoEditor->redo();
        const juce::ModifierKeys alt (juce::ModifierKeys::altModifier);
        const auto pc = grid.cellRectForSnapshot (8, 3).getCentre();
        grid.mouseDown (makeEvent (grid, pc, alt, pc, false));
        grid.mouseUp (makeEvent (grid, pc, alt, pc, false));
        const bool reset = pattern.getCondition (8, 3) == trado::condition::kAlways && pattern.getCondition (8, 4) == trado::condition::k4of4;
        std::printf ("condition: range set %d (only bits 19-22 moved), one undo %d, Alt+click resets one step %d\n", set, undone, reset);
        tradoEditor->undo();
        tradoEditor->undo();
        tradoEditor->setEditMode (0);

        // The Advanced face of the Sequencer panel (Generate's Euclid steps and what Random touches); Generate's sliders below are on Basic.
        tradoEditor->setSequencerFaceForSnapshot (true);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_advanced.png"));
        tradoEditor->setSequencerFaceForSnapshot (false);

        // Button::triggerClick is asynchronous; call the handler directly, flipping toggle buttons the way a click would.
        auto click = [] (juce::Button* b)
        {
            if (b == nullptr)
            {
                std::printf ("button not found\n");
                return;
            }

            if (b->getClickingTogglesState())
                b->setToggleState (! b->getToggleState(), juce::dontSendNotification);

            if (b->onClick)
                b->onClick();
        };

        std::vector<juce::Slider*> sliders;
        std::function<juce::Button*(const juce::String&)> findButton = [&] (const juce::String& text) -> juce::Button*
        {
            std::function<juce::Button*(juce::Component*)> visit = [&] (juce::Component* c) -> juce::Button*
            {
                if (auto* b = dynamic_cast<juce::Button*> (c))
                    if (b->getButtonText() == text && b->isVisible())
                        return b;

                for (auto* child : c->getChildren())
                    if (auto* found = visit (child))
                        return found;

                return nullptr;
            };

            return visit (&tradoEditor->getGeneratePanelForSnapshot());
        };

        for (auto* child : tradoEditor->getGeneratePanelForSnapshot().getChildren())
            if (auto* sl = dynamic_cast<juce::Slider*> (child))
                sliders.push_back (sl);

        if (sliders.size() == 5)
        {
            const size_t g = 0; // hits, steps, rotation, density, vary
            // The hand edits above locked some cells of this track, and Generate keeps a locked cell as it is: unlock them so the
            // checks measure the generator alone (restored at the end).
            std::array<bool, 16> lockedBefore {};
            for (int st = 0; st < 16; ++st)
            {
                lockedBefore[(size_t) st] = pattern.getCellLocked (4, st);
                pattern.setCellLocked (4, st, false);
            }

            // Euclid: E(5,16) on CH, values of the steps stay, one undo step.
            const auto rawBefore = pattern.getRaw (4, 2);
            const auto track = [&] { std::string t; for (int st = 0; st < 16; ++st) t += pattern.get (4, st) ? 'x' : '.'; return t; };
            const auto trackBefore = track();
            sliders[g + 1]->setValue (16.0, juce::sendNotificationSync);
            sliders[g + 0]->setValue (5.0, juce::sendNotificationSync);
            sliders[g + 2]->setValue (0.0, juce::sendNotificationSync);
            const bool euclid = track() == "x..x..x..x..x..." && pattern.getVelocity (4, 2) == (rawBefore >> 1 & 0x7f) && pattern.getCondition (4, 2) == trado::condition::kFirst;
            for (int i = 0; i < 4 && track() != trackBefore; ++i)
                tradoEditor->undo(); // every slider change is a live gesture of its own
            std::printf ("generate: euclid E(5,16) written %d (%s), keeps velocity and condition %d, one undo restores %d\n", euclid, track().c_str(),
                         pattern.getVelocity (4, 2) == (rawBefore >> 1 & 0x7f), track() == trackBefore);

            // Randomise 50 % of 16 = 8 steps, then Vary (the cells are still unlocked).
            sliders[g + 3]->setValue (30.0, juce::sendNotificationSync);
            sliders[g + 3]->setValue (50.0, juce::sendNotificationSync); // live: the track is regenerated by the move
            int on = 0;
            for (int st = 0; st < 16; ++st) on += pattern.get (4, st) ? 1 : 0;
            const auto randomised = track();
            sliders[g + 4]->setValue (0.0, juce::sendNotificationSync);
            sliders[g + 4]->setValue (25.0, juce::sendNotificationSync);
            int changed = 0;
            for (int st = 0; st < 16; ++st) changed += (pattern.get (4, st) != (randomised[(size_t) st] == 'x')) ? 1 : 0;
            std::printf ("generate: randomise 50 %% -> %d steps on (expect 8), vary 25 %% -> %d steps changed (expect 4)\n", on, changed);
            tradoEditor->undo();
            const bool varyUndone = track() == randomised;
            for (int i = 0; i < 4 && track() != trackBefore; ++i)
                tradoEditor->undo();
            std::printf ("generate: undo vary %d, undo randomise %d\n", varyUndone, track() == trackBefore);
            for (int st = 0; st < 16; ++st)
                pattern.setCellLocked (4, st, lockedBefore[(size_t) st]); // the rest of the tool sees the track as before

            // Lock: the track is skipped by the tab's buttons; the hand edit still works.
            click (findButton ("Lock track"));
            const bool locked = pattern.getLocked (4);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_generate_locked.png"));
            const auto lockedTrack = track();
            sliders[g + 3]->setValue (90.0, juce::sendNotificationSync); // live Generate on a locked track
            const bool skipped = track() == lockedTrack;
            pattern.set (4, 0, ! pattern.get (4, 0)); // a hand edit is not blocked
            const bool handEdit = track() != lockedTrack;
            pattern.set (4, 0, ! pattern.get (4, 0));
            std::printf ("lock: locked %d, the generator skips the track %d, hand edit still works %d\n", locked, skipped, handEdit);
            click (findButton ("Lock track"));
            std::printf ("lock: unlocked again %d\n", ! pattern.getLocked (4));
        }
        else
            std::printf ("generate: found %d sliders (expected 5)\n", (int) sliders.size());

        // The minimum size open (900 x 690) with the Advanced face.
        {
            std::unique_ptr<juce::AudioProcessorEditor> small (processor.createEditor());
            auto* se = dynamic_cast<TradoEditor*> (small.get());
            se->setPanelOpenForSnapshot (true);
            small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
            se->selectVoiceForSnapshot (4);
            se->setSequencerFaceForSnapshot (true);
            se->setEditMode (4);
            writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_advanced_min.png"));
            se->setSequencerFaceForSnapshot (false);
        }

        tradoEditor->setSequencerFaceForSnapshot (false);
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        tradoEditor->setEditMode (0);
    }

    // Note length: the Tracks page's list sets the override of CH (voice 4); one undo step restores "follow".
    {
        auto& grid = tradoEditor->getGridForSnapshot();
        grid.applyTrackMenuChoice (4, StepGrid::TrackColumn::noteLength, 100 + 75);
        const bool set = pattern.getTrackNoteLength (4) == 75;
        tradoEditor->undo();
        const bool undone = pattern.getTrackNoteLength (4) == trado::notelen::kFollowGlobal;
        tradoEditor->redo();
        const bool redone = pattern.getTrackNoteLength (4) == 75;
        tradoEditor->undo();
        std::printf ("notelen: list sets 75 %% %d, undo follows again %d, redo %d (expect 1 1 1)\n", set, undone, redone);
    }

    // Track length: per-track loops fade the steps beyond them; the header slider changes the length of the selected track (CH, voice 4)
    // as one undo step; a track longer than the pattern adds pages. Runs on a copy of the pattern: the state is restored afterwards.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        tradoEditor->setLengthAndPageForSnapshot (16, 0);
        tradoEditor->setSequencerFaceForSnapshot (false);
        tradoEditor->setEditMode (0);
        pattern.setTrackLength (1, 12);
        pattern.setTrackLength (2, 5);
        pattern.setTrackLength (4, 7);
        pattern.setTrackLength (6, 3);
        tradoEditor->getGeneratePanelForSnapshot().sync(); // the controls read the pattern on the editor's timer, which does not run here
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracklen.png"));

        {
            // The minimum sizes of SPEC-v2 §11.5, open and folded.
            std::unique_ptr<juce::AudioProcessorEditor> small (processor.createEditor());
            auto* se = dynamic_cast<TradoEditor*> (small.get());
            se->setPanelOpenForSnapshot (true);
            small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
            se->selectVoiceForSnapshot (4);
            writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracklen_min.png"));
            se->setPanelOpenForSnapshot (false);
            small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinFoldedHeight);
            writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracklen_min_folded.png"));
        }

        // A track longer than the pattern (BD: 40 steps over a 16-step pattern) makes the grid 48 steps wide: three pages, the last one partly faded.
        pattern.setTrackLength (0, 40);

        for (int st = 16; st < 40; st += 3)
            pattern.set (0, st, true);

        tradoEditor->setLengthAndPageForSnapshot (16, 2);
        tradoEditor->getGeneratePanelForSnapshot().sync();
        std::printf ("tracklen: grid steps %d (expect 48), pattern steps %d\n", pattern.getGridSteps(), pattern.getNumSteps());
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracklen_long.png"));

        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        tradoEditor->setLengthAndPageForSnapshot (16, 0);
    }

    // Patterns A-D and presets: selecting shows that pattern, copy / clear are undo steps of the pattern they change, every pattern has its own
    // history, presets round-trip through a temporary folder. The pending change is drawn as the audio thread would report it.
    {
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        tradoEditor->setLengthAndPageForSnapshot (16, 0);
        tradoEditor->setEditMode (0);
        const auto dirOfPresets = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado-snapshot-" + juce::Uuid().toString());
        tradoEditor->setSongDirectoryForSnapshot (dirOfPresets);

        auto sameCells = [&] (int a, int b)
        {
            for (int v = 0; v < trado::kDefaultRows; ++v)
                for (int st = 0; st < trado::kMaxSteps; ++st)
                    if (pattern.getRawAt (a, v, st) != pattern.getRawAt (b, v, st))
                        return false;

            return true;
        };

        const int stepsInA = [&] { int n = 0; for (int v = 0; v < trado::kDefaultRows; ++v) for (int st = 0; st < 16; ++st) n += pattern.getCellAt (0, v, st).on ? 1 : 0; return n; }();
        tradoEditor->selectPattern (1);
        const bool shownEmpty = pattern.getSelectedPattern() == 1 && ! pattern.get (0, 0) && ! pattern.get (4, 2);
        tradoEditor->selectPattern (0);
        tradoEditor->copyPatternTo (2); // C gets A and is shown
        const bool copied = pattern.getSelectedPattern() == 2 && sameCells (0, 2) && stepsInA > 0;
        tradoEditor->undo();
        const bool copyUndone = pattern.getSelectedPattern() == 2 && ! pattern.hasSteps (2);
        tradoEditor->redo();
        const bool copyRedone = sameCells (0, 2);
        tradoEditor->renamePatternForSnapshot (2, "Break");
        std::printf ("patterns: B shown empty %d, copy A to C shows C and copies %d (%d steps), undo %d, redo %d (expect 1 1 1 1)\n", shownEmpty, copied, stepsInA, copyUndone, copyRedone);

        // Every pattern has its own history: clear C, look at B, undo there (nothing), come back and undo.
        tradoEditor->clearPattern();
        const bool cleared = ! pattern.hasSteps (2);
        tradoEditor->selectPattern (1);
        tradoEditor->undo();
        const bool otherHistory = ! pattern.hasSteps (1) && ! pattern.hasSteps (2);
        tradoEditor->selectPattern (2);
        tradoEditor->undo();
        std::printf ("patterns: clear %d, undo in another pattern leaves it alone %d, undo in its own restores %d (expect 1 1 1)\n", cleared, otherHistory, sameCells (0, 2));

        // Songs: save the selected part (C) as a song of 1 part, clear it, load it back into that part ("Replace part N"); the file is a
        // .tradosong in the chosen folder and the load is one undo step of the part. Then the whole song, and the list tags both.
        const bool partSaved = tradoEditor->savePartAsSongForSnapshot ("Funk 1");
        tradoEditor->clearPattern();
        const int partsBefore = pattern.getNumParts();
        const bool intoPart = tradoEditor->loadSongForSnapshot ("Funk 1", true);
        const bool loaded = partSaved && intoPart && sameCells (0, 2) && pattern.getNumParts() == partsBefore && dirOfPresets.getChildFile ("Funk 1.tradosong").existsAsFile();
        tradoEditor->undo(); // the load is one undo step too
        const bool loadUndone = ! pattern.hasSteps (2);
        tradoEditor->redo();
        const bool songSaved = tradoEditor->saveSongForSnapshot ("Whole");

        // Saving asks nothing: the status line says what each part went in as.
        const auto songStatus = tradoEditor->getBottomPanelForSnapshot().getStatusText();
        std::printf ("songs: whole song saved, the status line counts the parts %d (expect 1): %s\n", songSaved && songStatus.contains ("Saved song"), songStatus.toRawUTF8());

        const auto presetList = tradoEditor->listPresetsForSnapshot();
        int userSongs = 0, factorySongs = 0;
        bool tagsOk = true;

        for (const auto& e : presetList)
        {
            if (e.factory)
            {
                ++factorySongs;
                tagsOk = tagsOk && e.parts > 0 && PresetPicker::tagOf (e).startsWith ("factory");
            }
            else
            {
                ++userSongs;
                tagsOk = tagsOk && e.parts == (e.name == "Funk 1" ? 1 : pattern.getNumParts()) && PresetPicker::tagOf (e).contains ("part");
            }
        }

        tagsOk = tagsOk && userSongs == 2 && factorySongs == static_cast<int> (trado::songfile::embeddedFactory().size());

        // Save file...: the whole song to a file of your choice, outside the library.
        const auto songOnDisk = dirOfPresets.getSiblingFile (dirOfPresets.getFileName() + "-file").getChildFile ("Anywhere.tradosong");
        const auto fileText = tradoEditor->saveSongToFileForSnapshot (songOnDisk) ? songOnDisk.loadFileAsString().toStdString() : std::string();
        const auto fileSong = trado::songfile::parseAndValidate (fileText);
        const bool fileSaved = fileSong.parsed && fileSong.report.numErrors() == 0 && static_cast<int> (fileSong.value.parts.size()) == pattern.getNumParts();
        songOnDisk.getParentDirectory().deleteRecursively();
        std::printf ("songs: Save file writes the whole song to a .tradosong anywhere %d (expect 1)\n", fileSaved);

        const auto patternMenu = tradoEditor->buildPatternMenuForSnapshot();
        std::printf ("songs: part saved as a song of 1 part and loaded into it %d, load undone %d, whole song saved %d, list tags (1 part, %d parts) %d (expect 1 1 1 1), pattern menu items %d (expect >= 9)\n",
                     loaded, loadUndone, songSaved, pattern.getNumParts(), tagsOk, patternMenu.getNumItems());

        // File menu: a song is saved from here (D96, bug 10) and comes in from a file as well as from the clipboard.
        {
            bool fromFile = false, fromClipboard = false, saveSong = false, saveSongAs = false, savePart = false;

            const auto fileMenu = tradoEditor->buildFileMenuForSnapshot(); // the iterator keeps a reference: not a temporary

            for (juce::PopupMenu::MenuItemIterator it (fileMenu); it.next();)
            {
                fromFile = fromFile || it.getItem().text == "Import song from file...";
                fromClipboard = fromClipboard || it.getItem().text == "Import song from clipboard";
                saveSong = saveSong || it.getItem().text == "Save song";
                saveSongAs = saveSongAs || it.getItem().text == "Save song as...";
                savePart = savePart || it.getItem().text == "Save part as song...";
            }

            std::printf ("file menu: import a song from a file %d and from the clipboard %d, save the song %d (as %d) and the part %d (expect 1 1 1 1 1)\n", fromFile,
                         fromClipboard, saveSong, saveSongAs, savePart);
        }

        // The Presets window  with the songs: a layer over the editor, drawn with it. A click on a row shows its detail and does not load.
        if (auto* picker = tradoEditor->openPresetPickerForSnapshot())
        {
            const int listed = picker->getNumShownForSnapshot();
            picker->selectRowForSnapshot (1);
            const bool stays = tradoEditor->isLayerOpenForSnapshot();
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_presets.png"));
            std::printf ("presets window: lists the songs %d, a click only points at one and the window stays open %d (expect 1 1)\n", listed >= 2, stays);
            tradoEditor->closeLayerForSnapshot();
        }

        {
            auto choice = tradoEditor->createSongChoiceWindowForSnapshot ("Funk 1", pattern.getSelectedPattern() + 1);
            choice->setLookAndFeel (&editor->getLookAndFeel());
            choice->setSize (choice->getWidth(), choice->getHeight());
            writePng (choice->createComponentSnapshot (choice->getLocalBounds(), true, 1.0f), dir.getChildFile ("dialog_song_one_part.png"));
            choice->setLookAndFeel (nullptr);
        }

        // Factory songs: the confirmation, then loading the factory song replaces every part with its parts (names, lengths, the
        // recipes written by the Drummer) and empties every history. The state before is put back afterwards.
        {
            std::unique_ptr<juce::AlertWindow> confirm (tradoEditor->createSongConfirmWindowForSnapshot (juce::String::fromUTF8 ("Rock · Live Band (120)"), 9));
            confirm->setLookAndFeel (&editor->getLookAndFeel());
            writePng (confirm->createComponentSnapshot (confirm->getLocalBounds(), true, 1.0f), dir.getChildFile ("dialog_song_load.png"));
            confirm->setLookAndFeel (nullptr);

            juce::MemoryBlock beforeTemplate;
            processor.getStateInformation (beforeTemplate);
            const bool applied = tradoEditor->applySongForSnapshot (juce::String::fromUTF8 ("Rock · Live Band (120)"));
            bool historiesEmpty = true;

            for (const auto& stack : processor.editorMemory.undoStacks)
                historiesEmpty = historiesEmpty && ! stack.canUndo();

            // The factory Rock: Intro 32 (manual), Verse 64, Pre-chorus 32, Stop Roll 16 (manual), Chorus 64, Bridge 32, Tom Break 32 (manual),
            // Last Chorus 64, Outro 32 (manual).
            const bool shaped = pattern.getNumParts() == 9 && pattern.getSelectedPattern() == 0 && pattern.getPatternName (1) == "Verse"
                                && pattern.getNumStepsAt (1) == 64 && pattern.getNumStepsAt (3) == 16 && pattern.hasSteps (0) && pattern.hasSteps (3)
                                && processor.getDrummerState().recipe (1).style == "rock-live" && ! processor.getDrummerState().hasRecipe (3);
            std::printf ("songs: factory song loaded %d, 9 parts with their names, lengths and recipes %d, histories empty %d (expect 1 1 1)\n",
                         applied, shaped, historiesEmpty);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_song_loaded.png"));

            // The song bar in the editor: the chosen part is the one that waits while another one sounds.
            tradoEditor->selectPattern (4);
            tradoEditor->setPlayingPatternForSnapshot (4);
            tradoEditor->selectPattern (5);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("trado_songbar_editor.png"));
            // Pazo's live patch (E78.5, D144; E78.0 variant B): the one-line notice at the foot of the song bar.
            tradoEditor->showLiveNoticeForSnapshot ("Chorus, Last Chorus", liveedit::Notice::waiting);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("trado_songbar_live_notice.png"));
            tradoEditor->showLiveNoticeForSnapshot ({}, liveedit::Notice::none);
            // The expanded song bar in the editor: the real song of the editor; a click on a cell goes back to the editor on that part,
            // the Style row's reroll draws a new seed on the part it is in.
            {
                tradoEditor->openSongViewForSnapshot (false);
                auto* view = tradoEditor->getSongViewForSnapshot();
                const bool open = view != nullptr && view->numParts() == pattern.getNumParts() && view->numFamilies() >= 5;
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("trado_songview_editor.png"));
                const auto seedBefore = processor.getDrummerState().recipe (1).seed;

                if (open)
                    view->onReroll (1);

                const bool rerolled = processor.getDrummerState().recipe (1).seed != seedBefore && pattern.getSelectedPattern() == 1;

                if (open)
                    view->onOpenPart (2);

                const bool back = tradoEditor->getSongViewForSnapshot() == nullptr && pattern.getSelectedPattern() == 2;
                tradoEditor->openSongViewForSnapshot (true);
                const bool drummerLabel = tradoEditor->getSongViewForSnapshot() != nullptr;
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("trado_songview_drummer.png"));
                tradoEditor->closeSongViewForSnapshot();
                tradoEditor->setDrummerViewForSnapshot (false);
                std::printf ("song view: opens with a row per family %d, reroll on the Style row draws a new seed on that part %d, a click on a cell closes it on that part %d, opens from the Drummer view %d (expect 1 1 1 1)\n",
                             open, rerolled, back, drummerLabel);
            }

            tradoEditor->setPlayingPatternForSnapshot (-2);
            processor.setStateInformation (beforeTemplate.getData(), static_cast<int> (beforeTemplate.getSize()));
            tradoEditor->selectPattern (pattern.getSelectedPattern());
        }

        // New song, guided: the sheet over a fresh editor, then the song it makes. Nothing is written to disk ("Also make the Casal song" stays off).
        {
            TradoProcessor freshProcessor;
            std::unique_ptr<juce::AudioProcessorEditor> freshEditor (freshProcessor.createEditor());
            auto* fresh = static_cast<TradoEditor*> (freshEditor.get());
            fresh->setKitDirectoryForSnapshot (dirOfPresets.getChildFile ("no note maps"));
            fresh->openNewSongSheetForSnapshot();
            writePng (freshEditor->createComponentSnapshot (freshEditor->getLocalBounds(), true, 2.0f), dir.getChildFile ("trado_newsong.png"));
            fresh->createGuidedSongForSnapshot();
            const auto& made = freshProcessor.getPattern();
            const bool shaped = made.getNumParts() == 7 && made.getPatternName (0) == "Intro" && made.getPatternName (2) == "Chorus" && made.hasSteps (2)
                                && freshProcessor.getDrummerState().recipe (2).style == freshProcessor.getDrummerState().recipe (0).style;
            std::printf ("new song: Verse / Chorus makes 7 named parts with a recipe each %d (expect 1)\n", shaped);
            writePng (freshEditor->createComponentSnapshot (freshEditor->getLocalBounds(), true, 1.0f), dir.getChildFile ("trado_newsong_created.png"));
        }

        // The song arrows: on an empty project each one loads without asking; ▶ goes to the first song of the list and ◀ to the last.
        for (const int direction : { 1, -1 })
        {
            TradoProcessor emptyProcessor;
            std::unique_ptr<juce::AudioProcessorEditor> emptyEditor (emptyProcessor.createEditor());
            auto* other = static_cast<TradoEditor*> (emptyEditor.get());
            other->setSongDirectoryForSnapshot (dirOfPresets.getChildFile ("no songs of yours"));

            juce::String expected;

            for (const auto& entry : other->listPresetsForSnapshot()) // by name, as the window lists them with no search or tags
                if (entry.parts > 1 && (direction < 0 || expected.isEmpty()))
                    expected = entry.name;

            other->stepSongForSnapshot (direction);
            const auto loaded = juce::String::fromUTF8 (emptyProcessor.getDrummerState().song.name.c_str());
            std::printf ("songs: arrow %+d on an empty project loads \"%s\" %d (expect 1)\n", direction, loaded.toRawUTF8(), loaded == expected);
        }

        dirOfPresets.deleteRecursively();
        tradoEditor->setSongDirectoryForSnapshot (trado::presets::defaultSongDirectory());

        // MIDI export: the selected pattern (C) written as a file (2 bars) and read back; the file holds what the real scheduler plays.
        {
            const auto midiFile = dir.getChildFile ("export_test.mid");
            const auto rendered = trado::offline::render (pattern, [&processor] { trado::offline::Options o; o.bars = 2; o.bpm = processor.getLastBpm(); o.beatsPerBar = processor.getLastBeatsPerBar(); return o; }());
            const bool written = tradoEditor->exportMidi (midiFile, 2);
            juce::FileInputStream in (midiFile);
            juce::MidiFile mf;
            const bool readOk = in.openedOk() && mf.readFrom (in);
            int noteOns = 0;

            if (readOk && mf.getNumTracks() == 1)
                for (auto* ev : *mf.getTrack (0))
                    noteOns += ev->message.isNoteOn() ? 1 : 0;

            std::printf ("export: written %d, read back %d, note-ons in the file %d (render %d, expect > 0), export menu items %d (expect >= 5)\n", written, readOk, noteOns,
                         static_cast<int> (rendered.notes.size()), tradoEditor->buildExportMenuForSnapshot().getNumItems());
            midiFile.deleteFile();
        }

        // Picture: B selected and waiting while A plays; C holds steps and has a name.
        tradoEditor->selectPattern (1);
        tradoEditor->setPlayingPatternForSnapshot (0);
        writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_patterns.png"));
        {
            std::unique_ptr<juce::AudioProcessorEditor> small (processor.createEditor());
            auto* se = dynamic_cast<TradoEditor*> (small.get());
            se->setPlayingPatternForSnapshot (0);
            se->setPanelOpenForSnapshot (true);
            small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinOpenHeight);
            writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_patterns_min.png"));
            se->setPanelOpenForSnapshot (false);
            small->setSize (TradoEditor::kMinWidth, TradoEditor::kMinFoldedHeight);
            writePng (small->createComponentSnapshot (small->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_patterns_min_folded.png"));
        }

        // Note maps: Reza's map rearranges the rows (16 voices, one note each), one undo step brings the table back. The last map
        // chosen  goes to a temporary file, never the user's; the gear button names the map the tracks follow.
        {
            const auto lastFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_snapshot_lastmap.xml");
            lastFile.deleteFile();
            tradoEditor->setLastNoteMapFileForSnapshot (lastFile);
            const auto before = trado::notemap::current (pattern);
            tradoEditor->applyNoteMapForSnapshot ("Reza");
            const bool moved = pattern.getNumRows() == 16 && pattern.getNote (0) == 36 && pattern.getNote (1) == 35 && pattern.getNote (8) == 70;
            const auto shown = tradoEditor->noteMapNameForSnapshot();
            const auto remembered = trado::presets::loadLastNoteMap (lastFile);
            tradoEditor->undo();
            std::printf ("notemap: Reza map applied %d, undo restores the notes %d (expect 1 1)\n", moved, trado::notemap::current (pattern) == before);
            std::printf ("notemap: shown '%s', remembered '%s', after undo '%s' (expect Reza twice, then General MIDI)\n", shown.toRawUTF8(),
                         remembered.name.toRawUTF8(), tradoEditor->noteMapNameForSnapshot().toRawUTF8());
            lastFile.deleteFile();
            tradoEditor->setLastNoteMapFileForSnapshot (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_snapshot_no_lastmap.xml"));
        }

        // A map with more rows than the 14 of a new instance: Tekno's 18 voices. The steps of the rows with a role follow them, the window shows
        // the 18 rows (scrolling for the last ones), and one undo brings back the 14 rows and their steps.
        {
            const auto layoutBefore = trado::rows::capture (pattern);
            const int kickRow = pattern.getRowOfRole (trado::style::Role::kick);
            const bool kickHadSteps = kickRow >= 0 && pattern.get (kickRow, 0);
            tradoEditor->applyNoteMapForSnapshot ("Tekno");
            const int newKick = pattern.getRowOfRole (trado::style::Role::kick);
            const int rowsAfter = pattern.getNumRows();
            const bool grew = rowsAfter == 18 && newKick == 0 && (! kickHadSteps || pattern.get (newKick, 0));
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tekno.png"));
            tradoEditor->setTracksPageForSnapshot (true);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_tracks_tekno.png"));
            tradoEditor->setTracksPageForSnapshot (false);
            tradoEditor->undo();
            std::printf ("notemap rows: Tekno gives %d rows %d, the kick's steps follow its role %d, one undo brings back the 14 rows %d (expect 18 1 1 1)\n", rowsAfter,
                         grew, ! kickHadSteps || newKick == 0, pattern.getNumRows() == 14 && trado::rows::capture (pattern) == layoutBefore);
        }

        // The row controls (D70, variant A): insert a row, name it, give it a piece and an icon, take the piece from the row that had it, delete it, and
        // undo each step. 32 rows scroll, and the "Add row" strip goes away when the list is full.
        {
            const auto layoutBefore = trado::rows::capture (pattern);
            const int hatRow = pattern.getRowOfRole (trado::style::Role::hat);
            tradoEditor->insertRowForSnapshot (3);
            const bool inserted = pattern.getNumRows() == 15 && pattern.getRowId (3) >= trado::kFirstFreeRowId && pattern.getRole (3) == trado::Pattern::kNoRole
                                  && pattern.getRowId (0) == 36 && pattern.getRowId (4) == 39;
            tradoEditor->renameRowForSnapshot (3, "Shaker");
            tradoEditor->setRowIconForSnapshot (3, trado::IconId::hatClosed);
            tradoEditor->setRowRoleForSnapshot (3, static_cast<int> (trado::style::Role::hat)); // the closed hat moves here from CH
            const bool named = pattern.getRowName (3) == "Shaker" && pattern.getRowIcon (3) == trado::IconId::hatClosed && pattern.getRowOfRole (trado::style::Role::hat) == 3
                               && pattern.getRole (hatRow + 1) == trado::Pattern::kNoRole;
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_rows.png"));

            for (int i = 0; i < 3; ++i)
                tradoEditor->undo(); // the piece, the icon, the name
            const bool undone = pattern.getRowOfRole (trado::style::Role::hat) == hatRow + 1 && pattern.getRowName (3).empty() && pattern.getRowIcon (3) == trado::IconId::tomLow;
            tradoEditor->undo(); // the insert
            std::printf ("rows: insert %d, name + icon + piece %d, undo back to the 14 rows %d (expect 1 1 1)\n", inserted, named,
                         undone && pattern.getNumRows() == 14 && trado::rows::capture (pattern) == layoutBefore);

            int added = 0;

            for (int i = 0; i < 20; ++i) // 18 fit; the last two are refused
            {
                const int before = pattern.getNumRows();
                tradoEditor->insertRowForSnapshot (before);
                added += pattern.getNumRows() > before ? 1 : 0;
            }

            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_rows_32.png"));
            const int full = pattern.getNumRows();
            tradoEditor->deleteRowForSnapshot (full - 1); // empty: no question
            std::printf ("rows: filled to %d (%d added), a delete takes it to %d (expect 32 18 31)\n", full, added, pattern.getNumRows());

            for (int i = 0; i < added + 1; ++i)
                tradoEditor->undo();

            std::printf ("rows: undone back to %d rows (expect 14)\n", pattern.getNumRows());
        }

        // Several pieces on one row: the Piece submenu ticks all of them, names the main one and warns first; the strip lists them. A row of one piece
        // has the plain list. Choosing a piece leaves the row with that one only, and one undo gives the list back.
        {
            namespace style = trado::style;
            const int tom = pattern.getRowOfRole (static_cast<int> (style::Role::tom6));
            std::vector<style::RoleList> kept;

            for (int r = 0; r < pattern.getNumRows(); ++r)
                kept.push_back (pattern.getRoles (r));

            const auto summary = [] (const juce::PopupMenu& menu)
            {
                struct Summary { juce::String header; int ticks = 0; juce::String main; bool noPieceTicked = false; } out;

                for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    const auto& item = it.getItem();

                    if (item.isSectionHeader)
                        out.header = item.text;
                    else if (item.text.startsWith ("No piece"))
                        out.noPieceTicked = item.isTicked;
                    else if (! item.isSeparator)
                    {
                        out.ticks += item.isTicked ? 1 : 0;

                        if (item.shortcutKeyDescription.isNotEmpty())
                            out.main = item.text + " = " + item.shortcutKeyDescription;
                    }
                }

                return out;
            };

            const auto one = summary (tradoEditor->buildPieceMenuForSnapshot (tom));
            pattern.setRoles (tom, [] { style::RoleList l; l.add (static_cast<int> (style::Role::tom6)); l.add (static_cast<int> (style::Role::tom5)); return l; }());
            const auto menu = tradoEditor->buildPieceMenuForSnapshot (tom);
            const auto two = summary (menu);
            std::printf ("piece menu: one piece: header '%s', ticks %d, main '%s'; two pieces: header '%s', ticks %d, main '%s' (expect '' 1 '' / 'Plays 2 pieces: choosing one leaves only it' 2 'Tom 6 (lowest) = main')\n",
                         one.header.toRawUTF8(), one.ticks, one.main.toRawUTF8(), two.header.toRawUTF8(), two.ticks, two.main.toRawUTF8());

            tradoEditor->selectVoiceForSnapshot (tom);
            auto& gridRef = tradoEditor->getGridForSnapshot();
            const auto strip = editor->getLocalArea (&gridRef, gridRef.getLocalBounds()).withWidth (330).withHeight (juce::jmin (gridRef.getHeight(), 330));
            const auto stripImage = editor->createComponentSnapshot (strip, true, 1.5f);
            const auto menuImage = drawMenu (menu, editor->getLookAndFeel());
            juce::Image both (juce::Image::ARGB, stripImage.getWidth() + menuImage.getWidth() + 60, juce::jmax (stripImage.getHeight(), menuImage.getHeight()) + 40, true);
            {
                juce::Graphics g (both);
                g.fillAll (trado::theme::background);
                g.drawImageAt (stripImage, 20, 20);
                g.drawImageAt (menuImage, stripImage.getWidth() + 40, 20);
            }
            writePng (both, dir.getChildFile ("row_roles_real.png"));

            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().text.startsWith ("Tom 5"))
                    it.getItem().action();

            const bool only = pattern.getRoles (tom).size() == 1 && pattern.getRole (tom) == static_cast<int> (style::Role::tom5);
            tradoEditor->undo();
            const bool back = pattern.getRoles (tom).size() == 2 && pattern.getRole (tom) == static_cast<int> (style::Role::tom6);
            std::printf ("piece menu: choosing Tom 5 leaves only it %d, undo gives both back %d (expect 1 1)\n", only, back);

            for (int r = 0; r < pattern.getNumRows(); ++r)
                pattern.setRoles (r, kept[static_cast<std::size_t> (r)]);
        }

        // Note map menu: General MIDI, the factory kits by name, then yours in their own section; one of yours named like a factory
        // kit does not replace it. The menu cannot be opened without a screen, so its items are printed in order.
        {
            const auto kitDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_snapshot_kits");
            kitDir.deleteRecursively();
            trado::presets::saveKit (pattern, kitDir, "Addictive Drums 2");
            tradoEditor->setKitDirectoryForSnapshot (kitDir);

            const auto menu = tradoEditor->buildKitMenuForSnapshot(); // the iterator keeps a reference: the menu must outlive it
            juce::StringArray items;

            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            {
                const auto& item = it.getItem();
                items.add (item.isSeparator ? juce::String ("---") : item.isSectionHeader ? "[" + item.text + "]" : item.subMenu != nullptr ? item.text + " >" : item.text);
            }

            std::printf ("notemap menu: %s\n", items.joinIntoString (" | ").toRawUTF8());
            kitDir.deleteRecursively();
            tradoEditor->setKitDirectoryForSnapshot (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado_snapshot_no_kits"));
        }

        // Parts: add, duplicate and delete keep each part's content; the popup is drawn on its own.
        {
            pattern.setNumParts (4);
            pattern.setPatternName (0, "Intro");
            pattern.setPatternName (1, "Verse");
            pattern.setPatternName (3, "Chorus");
            tradoEditor->selectPattern (1);
            const bool hasStepsBefore = pattern.hasSteps (3);
            tradoEditor->addPart();
            const bool added = pattern.getNumParts() == 5 && pattern.getSelectedPattern() == 2 && ! pattern.hasSteps (2) && pattern.getPatternName (4) == "Chorus";
            tradoEditor->duplicatePart();
            const bool duplicated = pattern.getNumParts() == 6 && pattern.getSelectedPattern() == 3 && pattern.getPatternName (5) == "Chorus";
            tradoEditor->deletePart(); // empty and unnamed: no confirmation
            const bool deleted = pattern.getNumParts() == 5 && pattern.getSelectedPattern() == 3 && pattern.getPatternName (4) == "Chorus";
            std::printf ("parts: add %d, duplicate %d, delete %d (expect 1 1 1; chorus had steps %d)\n", added, duplicated, deleted, hasStepsBefore);

            // Move earlier / later: the part swaps with its neighbour and stays selected; the last one cannot go later.
            tradoEditor->selectPattern (4);
            const auto neighbour = pattern.getPatternName (3);
            const bool earlier = tradoEditor->movePart (-1) && pattern.getSelectedPattern() == 3 && pattern.getPatternName (3) == "Chorus" && pattern.getPatternName (4) == neighbour;
            const bool later = tradoEditor->movePart (1) && pattern.getSelectedPattern() == 4 && pattern.getPatternName (4) == "Chorus";
            const bool stops = ! tradoEditor->movePart (1) && pattern.getSelectedPattern() == 4;
            std::printf ("parts: move earlier %d, later %d, stops at the last %d (expect 1 1 1; selected %d, names '%s' '%s')\n", earlier, later, stops,
                         pattern.getSelectedPattern(), pattern.getPatternName (3).c_str(), pattern.getPatternName (4).c_str());

            // Previous / next: Cmd+Up / Cmd+Down select the neighbour and stop at the ends.
            {
                tradoEditor->selectPattern (0);
                const bool firstStops = ! tradoEditor->stepPart (-1) && pattern.getSelectedPattern() == 0;
                const bool key = tradoEditor->keyPressed (juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0))
                                 && pattern.getSelectedPattern() == 1;
                const bool keyUp = tradoEditor->keyPressed (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0))
                                   && pattern.getSelectedPattern() == 0;
                tradoEditor->selectPattern (pattern.getNumParts() - 1);
                const bool lastStops = ! tradoEditor->stepPart (1) && pattern.getSelectedPattern() == pattern.getNumParts() - 1;
                std::printf ("parts: previous / next stop at the first %d, Cmd+Down %d, Cmd+Up %d, stop at the last %d (expect 1 1 1 1)\n", firstStops, key, keyUp, lastStops);
            }

            pattern.setPatternName (2, "Bridge");
            tradoEditor->selectPattern (1);
            writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_parts.png"));

            // The song bar: a block per part; a click on one chooses it, a drag moves it, "+ Part" adds a part right behind the chosen one.
            {
                auto& bar = tradoEditor->getSongBarForSnapshot();
                const bool blocks = bar.numParts() == pattern.getNumParts();
                bar.onSelect (3);
                const bool goes = pattern.getSelectedPattern() == 3;
                const auto third = pattern.getPatternName (3);
                bar.onMove (3, 0);
                const bool moved = pattern.getSelectedPattern() == 0 && pattern.getPatternName (0) == third;
                bar.onMove (0, 3);
                const bool back = pattern.getSelectedPattern() == 3 && pattern.getPatternName (3) == third;
                std::printf ("song bar: a block per part %d, a click chooses it %d, a drag moves it and the selection follows %d %d (expect 1 1 1 1)\n", blocks, goes, moved, back);

                using AddPart = TradoEditor::AddPart;
                tradoEditor->selectPattern (1);
                const int before = pattern.getNumParts();
                struct Added { AddPart what; const char* name; };
                bool all = true;

                for (const auto& a : { Added { AddPart::breakStop, "Break" }, Added { AddPart::clapRoll, "Clap Roll" }, Added { AddPart::tomBreak, "Tom Break" },
                                       Added { AddPart::build, "Build" }, Added { AddPart::rimRoll, "Rim Roll" } })
                {
                    const int chosen = pattern.getSelectedPattern();
                    const bool ok = tradoEditor->addPart (a.what) && pattern.getSelectedPattern() == chosen + 1 && pattern.getPatternName (chosen + 1).rfind (a.name, 0) == 0 && pattern.hasSteps (chosen + 1); // "Break 2" when the song has a Break
                    std::printf ("  + Part %s: %d (rows %d, with a clap row %d)\n", a.name, ok, pattern.getNumRows(), pattern.getRowOfRole (trado::style::Role::clap));
                    all = all && ok;
                }

                const bool noRecipe = ! tradoEditor->addPart (AddPart::variation) && ! tradoEditor->addPart (AddPart::fill); // a manual part has neither
                std::printf ("song bar: + Part adds break, clap roll, tom break, build and rim roll behind the chosen part, each with steps %d, no variation or fill of a manual part %d, %d -> %d parts (expect 1 1)\n",
                             all, noRecipe, before, pattern.getNumParts());
                writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("trado_songbar_parts.png"));
                tradoEditor->selectPattern (1);
            }
        }

        tradoEditor->setPlayingPatternForSnapshot (-2);
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));

        for (auto& stack : processor.editorMemory.undoStacks)
            stack.clear();

        tradoEditor->setLengthAndPageForSnapshot (16, 0);
    }

    // 32 steps, second page selected, with distinct data on page 2 to prove the absolute-index mapping.
    for (int st = 16; st < 32; ++st)
        for (int v : { 0, 1, 4, 13 })
        {
            pattern.set (v, st, (st + v) % 3 == 0);
            pattern.setVelocity (v, st, 30 + st * 3);
            pattern.setChance (v, st, st % 2 ? 60 : 100);
            pattern.setRepeat (v, st, 1 + st % 3);
        }

    tradoEditor->setEditMode (1);
    tradoEditor->setLengthAndPageForSnapshot (32, 1);
    tradoEditor->setPlayingStepForSnapshot (5); // playing page 1 while page 2 is shown
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f), dir.getChildFile ("editor_32.png"));

    drawSongBars (dir);
    drawCover (dir.getChildFile ("cover.png"), dir.getChildFile ("cover_editor.png"));
    return 0;
}
