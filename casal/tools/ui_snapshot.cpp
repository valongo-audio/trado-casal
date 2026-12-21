// Development tool, NOT part of the plugin: draws Casal's editor to PNG files so the design can be reviewed without a host.
// Usage: casal_ui_snapshot <output-dir>   (cmake -DTRADO_BUILD_UI_SNAPSHOT=ON; see casal/CMakeLists.txt)
#include "CasalEditor.h"
#include "SongBarView.h"
#include "CasalWindowSize.h"

namespace
{
void writePng (const juce::Image& image, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream out (file);
    if (out.openedOk())
        juce::PNGImageFormat().writeImageToStream (image, out);
}

// The cover of the user guide (the EPUB that valongoaudio.com builds from docs/USER-GUIDE-CASAL.md), in the same layout as the Trado and
// Pazo covers: brand line, title, "User Guide", one line of what it is, an illustration card and the site. The card draws Casal's idea:
// a chord lane over three lanes of different length (16, 12 and 9 steps) that only realign every so often.
// 1000 x 1500 at 2x. If CASAL_COVER_FONT_DIR names a folder with Inter-Regular.ttf and Inter-SemiBold.ttf (the font of the site and of the
// other covers) it is used; otherwise the default sans-serif.
void drawCover (const juce::File& file, const juce::File& editorShot)
{
    using namespace casal::ui;
    juce::ignoreUnused (editorShot);
    constexpr int w = 1000, h = 1500;
    juce::Image image (juce::Image::ARGB, w * 2, h * 2, true);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (2.0f));

    const juce::File fontDir (juce::SystemStats::getEnvironmentVariable ("CASAL_COVER_FONT_DIR", {}));
    const auto loadFace = [&] (const char* name) -> juce::Typeface::Ptr
    {
        juce::MemoryBlock data;
        return fontDir.getChildFile (name).loadFileAsData (data) ? juce::Typeface::createSystemTypefaceFor (data.getData(), data.getSize()) : nullptr;
    };
    const auto regular = loadFace ("Inter-Regular.ttf"), semibold = loadFace ("Inter-SemiBold.ttf");
    const auto font = [&] (float size, bool bold)
    {
        const auto& face = bold ? semibold : regular;
        return face != nullptr ? juce::FontOptions (face).withHeight (size) : juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
    };

    g.fillAll (bg);

    // Brand line: three rising bars, the name and a rule.
    const float barW = 12.0f;
    g.setColour (melodyA);
    g.fillRoundedRectangle (89.0f, 100.0f, barW, 18.0f, 3.0f);
    g.fillRoundedRectangle (105.0f, 88.0f, barW, 30.0f, 3.0f);
    g.fillRoundedRectangle (121.0f, 76.0f, barW, 42.0f, 3.0f);
    g.setColour (ink);
    g.setFont (font (28.0f, true));
    g.drawText ("VALONGO AUDIO", juce::Rectangle<int> (154, 80, 600, 40), juce::Justification::centredLeft);
    g.setColour (line);
    g.fillRect (88.0f, 153.0f, 824.0f, 2.0f);

    g.setColour (ink);
    g.setFont (font (220.0f, true));
    g.drawText ("Casal", juce::Rectangle<int> (80, 236, 840, 210), juce::Justification::centredLeft);
    g.setFont (font (72.0f, true));
    g.drawText ("User Guide", juce::Rectangle<int> (88, 455, 824, 90), juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (font (34.0f, false));
    g.drawText (juce::String::fromUTF8 ("Chord & bass sequencer  \xc2\xb7  AU MIDI FX  \xc2\xb7  VST3"), juce::Rectangle<int> (90, 548, 824, 50), juce::Justification::centredLeft);

    // The illustration card.
    const juce::Rectangle<float> card (88.0f, 706.0f, 824.0f, 549.0f);
    g.setColour (panel);
    g.fillRoundedRectangle (card, 28.0f);
    g.setColour (line);
    g.drawRoundedRectangle (card.reduced (1.0f), 28.0f, 2.0f);

    const float x0 = 128.0f, cw = 744.0f;
    g.setColour (melodyA);
    g.fillRoundedRectangle (x0, 748.0f, 157.0f, 34.0f, 6.0f);
    g.setColour (melodyB.withAlpha (0.5f));
    g.fillRoundedRectangle (x0 + 173.0f, 748.0f, 121.0f, 34.0f, 6.0f);
    g.setColour (rhythm.withAlpha (0.3f));
    g.fillRoundedRectangle (x0 + 310.0f, 748.0f, 171.0f, 34.0f, 6.0f);
    g.setColour (line);
    g.fillRect (x0, 814.0f, cw, 2.0f);

    // Chord lane: four chords of different length.
    const char* chords[] = { "Dm7", "G7", "Cmaj7", "Am7" };
    const float units[] = { 3.0f, 3.0f, 4.0f, 2.0f };
    const float gap = 8.0f;
    float x = x0;

    for (int i = 0; i < 4; ++i)
    {
        const float bw = (cw - gap * 3.0f) * units[i] / 12.0f;
        const juce::Rectangle<float> blk (x, 842.0f, bw, 78.0f);
        g.setColour (cell);
        g.fillRoundedRectangle (blk, 10.0f);
        g.setColour (i % 2 == 0 ? melodyA : melodyB);
        g.fillRoundedRectangle (blk.withWidth (7.0f), 3.0f);
        g.setFont (font (28.0f, true));
        g.drawText (chords[i], blk.reduced (24.0f, 0.0f), juce::Justification::centredLeft);
        x += bw + gap;
    }

    // Three lanes with their own length: the step width follows it, so the cells never line up.
    const unsigned gate = 0b1011010110110101u, pitch = 0b101101011011u, prob = 0b100100110u;
    const float heights[] = { 0.45f, 0.8f, 0.55f, 1.0f, 0.35f, 0.7f, 0.9f, 0.5f, 0.75f, 0.4f, 0.95f, 0.6f };

    const auto laneCells = [&] (int steps, float y, float hh, unsigned mask, juce::Colour on, bool bars)
    {
        const float sg = 6.0f, sw = (cw - sg * (float) (steps - 1)) / (float) steps;

        for (int i = 0; i < steps; ++i)
        {
            const juce::Rectangle<float> r (x0 + (sw + sg) * (float) i, y, sw, hh);
            const bool lit = ((mask >> i) & 1u) != 0;
            g.setColour (cell);
            g.fillRoundedRectangle (r, 5.0f);

            if (lit && bars)
            {
                const float bh = hh * heights[i % 12];
                g.setColour (on);
                g.fillRoundedRectangle (r.withTop (r.getBottom() - bh), 5.0f);
            }
            else if (lit)
            {
                g.setColour (on);
                g.fillRoundedRectangle (r, 5.0f);
            }
        }
    };

    laneCells (16, 948.0f, 56.0f, gate, rhythm, false);
    laneCells (12, 1030.0f, 84.0f, pitch, melodyA, true);
    laneCells (9, 1140.0f, 56.0f, prob, melodyB, false);

    g.setColour (line);
    g.fillRect (88.0f, 1342.0f, 824.0f, 2.0f);
    g.setColour (dim);
    g.setFont (font (26.0f, false));
    g.drawText ("valongoaudio.com", juce::Rectangle<int> (90, 1375, 600, 40), juce::Justification::centredLeft);
    writePng (image, file);
}

// The song bar  with Casal's palette, over the editor's background: the song of mock-up A (Chorus chosen and playing, Verse 2
// waiting, this instance plays Chords), and the same song three times, which does not fit at the floor and scrolls to the chosen part.
void drawSongBars (const juce::File& dir)
{
    using namespace casal::ui;
    using trado::ui::SongBarPart;
    using songbar::Kind;

    struct Backdrop : juce::Component
    {
        void paint (juce::Graphics& g) override { g.fillAll (bg); }
    };

    trado::ui::SongBarColours colours;
    colours.background = bg;
    colours.panel = panel;
    colours.cell = cell;
    colours.ink = ink;
    colours.dim = dim;
    colours.accent = accent;
    colours.second = melodyA;
    colours.kind = { juce::Colour (0xff6b7385), rhythm, melodyA, melodyB }; // grey: neutral parts

    // The natural bars give the "x2" / "x4" labels: Intro is a 1-bar cycle (x4), the 8-bar parts a 4-bar cycle (x2), the others play once.
    auto part = [] (const char* name, int bars, const char* chords)
    {
        const int natural = std::string_view (name) == "Intro" ? 1 : bars == 8 ? 4 : bars;
        return SongBarPart { name, bars, songbar::kindFromName (name), chords, {}, {}, natural };
    };
    const std::vector<SongBarPart> song { part ("Intro", 4, "Cm  Ab"), part ("Verse", 8, "Cm  Ab  Eb  Bb"), part ("Chorus", 8, "Ab  Bb  Cm  Cm"),
                                          part ("Verse 2", 8, "Cm  Ab  Eb  Bb"), part ("Bridge", 4, "Fm  Gm"), part ("Chorus 2", 8, "Ab  Bb  Cm  Cm"),
                                          part ("Outro", 4, "Ab  Cm") };

    auto draw = [&] (const std::vector<SongBarPart>& parts, const songbar::Status& status, const char* file)
    {
        Backdrop backdrop;
        backdrop.setBounds (0, 0, 1260, 90);
        trado::ui::SongBarView bar;
        bar.setColours (colours);
        bar.setMinBlockWidth (60.0f);
        bar.setTrack ("Chords", "this instance", rhythm);
        backdrop.addAndMakeVisible (bar);
        bar.setBounds (20, 8, 1220, trado::ui::SongBarView::kHeightCompact);
        bar.setParts (parts);
        bar.setStatus (status);
        writePng (backdrop.createComponentSnapshot (backdrop.getLocalBounds(), true, 2.0f), dir.getChildFile (file));
    };

    draw (song, { 2, 2, 3, 0.62f }, "casal-songbar.png");

    std::vector<SongBarPart> longSong = song;
    longSong.insert (longSong.end(), song.begin(), song.end());
    longSong.insert (longSong.end(), song.begin(), song.end());
    longSong.push_back (part ("Stop", 1, "Cm"));
    draw (longSong, { 16, 15, 17, 0.3f }, "casal-songbar-scroll.png");
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])
                                    : juce::File::getCurrentWorkingDirectory();
    dir.createDirectory();

    casal::windowsize::screenWidthOverride.store (2560); // a big screen: the editor opens at its default width  on any Mac
    CasalProcessor processor;
    processor.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
    auto& bank = processor.getBank();
    bank.slot (3).load (casal::Pattern::defaultSnapshot()); // patterns with notes show a brighter number
    bank.slot (6).load (casal::Pattern::defaultSnapshot());
    auto& p = bank.current();

    {
        CasalEditor editor (processor);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-default.png"));
    }

    // Harmony in use: a 6-chord progression with explicit qualities, fixed shape off, Pitch A in chord mode, steps per chord 8.
    const auto& q = casal::factoryQualities();
    p.setChordLength (6);
    p.setStepsPerChord (8);
    p.setChord (0, 1, 1 + q.indexOf ("m7"));
    p.setChord (1, 4, 1 + q.indexOf ("7"));
    p.setChord (2, 0, 1 + q.indexOf ("maj7"));
    p.setChord (3, 5, 0);
    p.setChord (4, 3, 1 + q.indexOf ("add9"));
    p.setChord (5, 6, 0);
    p.setPitchMode (casal::PitchA, casal::PitchChord);
    p.setVoiceMode (casal::VoiceChord);
    p.setVoicing (casal::factoryMusic().voicings.indexOf ("drop2"));
    p.setStrum (1 + casal::factoryMusic().strums.indexOf ("slow-down"));
    p.setPassing (1 + casal::factoryMusic().passing.indexOf ("secondary-dominant"));
    {
        CasalEditor editor (processor);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-harmony.png"));
    }

    // Collapsible Chord Palette open.
    processor.editorPaletteOpen.store (true);
    {
        CasalEditor editor (processor);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-palette.png"));
    }
    processor.editorPaletteOpen.store (false);

    // Fresh open Compose "Studio Split" view with starter style (Palette collapsed by default).
    {
        CasalProcessor composeProc;
        composeProc.applyStarterStyle();
        composeProc.editorViewMode.store (0);
        composeProc.editorPaletteOpen.store (false);
        CasalEditor editor (composeProc);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-compose.png"));

        editor.setSize (1260, editor.getHeight());
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-compose-1260.png"));

        CasalEditor editorGroove (composeProc);
        editorGroove.selectComposeTabForSnapshot (casal::ui::ComposeTab::Groove);
        writePng (editorGroove.createComponentSnapshot (editorGroove.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-compose-groove.png"));

        composeProc.getBank().setSynthProfile ("vital");
        composeProc.getBank().current().setLaneOn (casal::Cc1, true);
        composeProc.getBank().current().setCcNumber (casal::Cc1, 1);
        for (int s = 0; s < 16; ++s)
            composeProc.getBank().current().setStep (casal::Cc1, s, 24 + s * 6);
        CasalEditor editorSynth (composeProc);
        editorSynth.selectComposeTabForSnapshot (casal::ui::ComposeTab::Synth);
        writePng (editorSynth.createComponentSnapshot (editorSynth.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-compose-synth.png"));

        composeProc.editorPaletteOpen.store (true);
        CasalEditor editorPal (composeProc);
        writePng (editorPal.createComponentSnapshot (editorPal.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-compose-palette.png"));
    }

    // The Voice lock closed.
    bank.toggleVoiceLock();
    {
        CasalEditor editor (processor);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-voice-lock.png"));
    }
    bank.cycleVoiceLock(); // pinned
    {
        CasalEditor editor (processor);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-voice-pin.png"));
    }
    bank.cycleVoiceLock(); // open

    // Fixed shape, one-step chords, and a cycle longer than 32 steps.
    p.setHarmonize (casal::FixedShape);
    p.setShape (q.indexOf ("m7"));
    p.setChordLength (4);
    p.setStepsPerChord (16);
    {
        CasalEditor editor (processor);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-fixed.png"));
    }

    // Phase 5: the optional lanes turned on, with data in them.
    for (int l = casal::Hold; l < casal::kLanes; ++l)
        p.setLaneOn (l, l != casal::Chance && l != casal::Cc3);
    p.setCcNumber (casal::Cc2, 74);
    for (int i = 0; i < 16; ++i)
    {
        p.setStep (casal::Hold, i, i % 5 == 0);
        p.setStep (casal::Length, i, 30 + (i * 37) % 71);
        p.setStep (casal::Ratchet, i, 1 + (i % 4 == 3 ? 3 : 0));
        p.setStep (casal::Octave, i, 2 + (i % 8 == 4 ? 1 : i % 8 == 6 ? -1 : 0) + (i == 12 ? -1 : 0));
        p.setStep (casal::Transpose, i, 24 + (i % 4 == 2 ? 7 : i % 4 == 3 ? -5 : 0));
        p.setStep (casal::Velocity, i, 70 + (i * 29) % 58);
        p.setStep (casal::Cc1, i, (i * 8) % 128);
        p.setStep (casal::Cc2, i, i % 4 < 2 ? 100 : 30);
    }
    for (int i : { 1, 5, 9 }) p.setLocked (casal::PitchA, i, true);
    for (int i : { 0, 4 }) p.setLocked (casal::Ratchet, i, true);
    {
        CasalEditor editor (processor);
        editor.setSize (editor.getWidth(), 1300); // tall: the manual shows every lane (the real window scrolls them)
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-lanes.png"));
    }
    for (const int width : { 1260, 2000 }) // the narrowest and the widest window the user can drag it to
    {
        CasalEditor editor (processor);
        editor.setSize (width, editor.getHeight());
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-width-" + juce::String (width) + ".png"));
    }
    { // manual: an acid bass line with Slide (a fresh processor: every lane starts from the defaults)
        CasalProcessor acid;
        acid.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        auto& a = acid.getBank().current();
        a.setPitchMode (casal::PitchA, casal::PitchChord);
        const int gate[16]  = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 1, 0 };
        const int pitch[16] = { 0, 0, 3, 0, 0, 2, 0, 0, 3, 0, 0, 2, 0, 3, 0, 0 };
        const int slide[16] = { 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0 };
        const int vel[16]   = { 115, 70, 105, 80, 70, 110, 70, 80, 112, 70, 75, 105, 70, 118, 70, 75 };
        for (int i = 0; i < 16; ++i)
        {
            a.setStep (casal::Gate, i, gate[i]);
            a.setStep (casal::PitchA, i, pitch[i]);
            a.setStep (casal::Slide, i, slide[i]);
            a.setStep (casal::Velocity, i, vel[i]);
            a.setStep (casal::Length, i, 45);
            a.setStep (casal::Octave, i, i == 2 || i == 8 || i == 13 ? 3 : 2); // +1 octave on the accents
            a.setStep (casal::ProbAB, i, 0);
        }
        for (int l : { casal::Slide, casal::Length, casal::Velocity, casal::Octave })
            a.setLaneOn (l, true);
        acid.getBank().setPartName (0, "Acid bass");
        CasalEditor editor (acid);
        editor.setSize (editor.getWidth(), 900);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-acid.png"));
    }
    { // manual: expression lanes on a lead: Hold, Ratchet, Chance, Offset, Pitch bend and a CC on the cutoff, the Pitch A lane running at half speed
        CasalProcessor lead;
        lead.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        auto& a = lead.getBank().current();
        for (int l : { casal::Hold, casal::Ratchet, casal::Chance, casal::Offset, casal::Bend, casal::Cc1 })
            a.setLaneOn (l, true);
        a.setCcNumber (casal::Cc1, 74);
        a.setRateShift (casal::PitchA, -1);
        a.setDirection (casal::Cc1, casal::DirPingPong);
        for (int i = 0; i < 16; ++i)
        {
            a.setStep (casal::ProbAB, i, 0);
            a.setStep (casal::Hold, i, i == 2 || i == 9 || i == 10);
            a.setStep (casal::Ratchet, i, i == 7 ? 4 : i == 15 ? 3 : 1);
            a.setStep (casal::Chance, i, i % 4 == 3 ? 50 : 100);
            a.setStep (casal::Offset, i, 63 + (i % 2 == 1 ? 12 : -4));
            a.setStep (casal::Bend, i, i == 5 ? 100 : i == 6 ? 63 : i == 12 ? 20 : 63);
            a.setStep (casal::Cc1, i, 20 + i * 6);
        }
        lead.getBank().setPartName (0, "Lead");
        CasalEditor editor (lead);
        editor.setSize (editor.getWidth(), 1180);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-expresion.png"));
    }
    { // a song with two tracks and named parts: the part name, the track selector and the strip
        const auto file = dir.getChildFile ("snapshot-song.casalsong");
        bank.setPartName (0, "Verse");
        bank.setPartName (3, "Chorus");
        const auto& lib = *casal::factoryLibrary();
        const auto first = casal::writeSongFile ({}, "Chords", false, bank.snapshot(), lib, {}, {});
        file.replaceWithText (casal::writeSongFile (juce::JSON::parse (first), "Bass", false, bank.snapshot(), lib, {}, {}));
        bank.setSongLink ({ file.getFullPathName().toStdString(), "Chords", false });
        CasalEditor editor (processor);
        editor.setSize (editor.getWidth(), 1300);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-song.png"));
        file.deleteFile();
    }
    { // the browser window of the progressions: the Progression button opened by its own click
        bank.setSongLink ({});
        CasalEditor editor (processor);
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getTooltip().startsWith ("The progression in the chord lane"))
                b->onClick();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-browser.png"));
    }
    // The lists of the selectors of the Key strip and the Voice row, opened by their own click.
    for (const auto& [prefix, file] : std::vector<std::pair<juce::String, juce::String>> {
             { "The key of this part", "casal-browser-key.png" }, { "Length of each chord", "casal-browser-length.png" },
             { "How the chord is spread", "casal-browser-spread.png" }, { "Spreads the notes of the chord", "casal-browser-strum.png" },
             { "In the last steps of each chord", "casal-browser-passing.png" } })
    {
        CasalEditor editor (processor);
        for (auto* c : editor.getChildren())
            if (auto* sel = dynamic_cast<casal::ui::FieldSelector*> (c); sel != nullptr && sel->getNumChildComponents() > 1)
                if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (sel->getChildComponent (1)); tip != nullptr && tip->getTooltip().startsWith (prefix))
                    sel->onOpen();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile (file));
    }
    { // the live preview of the browsers: a chord part, a row further down the list and 80 ms of the message loop, as a user who stops there
        const auto before = bank.current().snapshot();
        auto chordPart = before;
        chordPart.voiceMode = casal::VoiceChord;
        chordPart.pitchMode[casal::PitchA] = casal::PitchChord;
        bank.current().load (chordPart);
        const auto shot = [&] (const juce::String& prefix, int downs, const juce::String& file)
        {
            CasalEditor editor (processor);
            for (auto* c : editor.getChildren())
                if (auto* sel = dynamic_cast<casal::ui::FieldSelector*> (c); sel != nullptr && sel->getNumChildComponents() > 1)
                    if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (sel->getChildComponent (1)); tip != nullptr && tip->getTooltip().startsWith (prefix))
                        sel->onOpen();
            for (auto* c : editor.getChildren())
                if (dynamic_cast<casal::ui::Browser*> (c) != nullptr)
                    for (int i = 0; i < downs; ++i)
                        c->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
            for (int w = 0; w < 4; ++w) // the debounce of the browser waits 80 ms
            {
                juce::Thread::sleep (100);
                juce::Timer::callPendingTimersSynchronously();
            }
            writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile (file));
        };
        shot ("Spreads the notes of the chord", 3, "casal-preview-strum.png");
        shot ("In the last steps of each chord", 1, "casal-preview-passing.png");
        shot ("How the chord is spread", 2, "casal-preview-spread.png");
        shot ("Length of each chord", 3, "casal-preview-length.png");
        bank.current().load (before);
    }
    { // the browser of the styles, with the card of the pattern of the chosen style
        CasalEditor editor (processor);
        editor.setSize (1260, 760);
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getTooltip().startsWith ("The style of this part"))
                b->onClick();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-browser-styles.png"));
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
        if (openExplore (openExplore, editor))
            writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-browser-explore.png"));
    }
    { // the browser of the template songs
        CasalEditor editor (processor);
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getTooltip().startsWith ("The song loaded in this instance"))
                b->onClick();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-songs.png"));
    }
    { // the Settings window behind the gear
        CasalEditor editor (processor);
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<casal::ui::GearButton*> (c))
                b->onClick();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-settings.png"));
    }
    { // the Settings window of an instance in front of Vital: the Synth profile row before Slide mode
        CasalProcessor vital;
        vital.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        vital.getBank().setSynthProfile ("vital");
        CasalEditor editor (vital);
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<casal::ui::GearButton*> (c))
                b->onClick();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-settings-synth.png"));
    }
    { // the three CC lanes with the names of the Vital profile: Brightness, Space, and a usual one the profile does not name
        CasalProcessor vital;
        vital.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        vital.getBank().setSynthProfile ("vital");
        auto& a = vital.getBank().current();
        for (int l : { casal::Cc1, casal::Cc2, casal::Cc3 })
            a.setLaneOn (l, true);
        a.setCcNumber (casal::Cc1, 1);
        a.setCcNumber (casal::Cc2, 74);
        a.setCcNumber (casal::Cc3, 11);
        for (int i = 0; i < 16; ++i)
        {
            a.setStep (casal::Cc1, i, 10 + i * 7);
            a.setStep (casal::Cc2, i, 30 + (i % 4) * 20);
            a.setStep (casal::Cc3, i, 100);
        }
        CasalEditor editor (vital);
        editor.setSize (editor.getWidth(), 1180);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-cc-vital.png"));
    }
    { // the same window with Song mode on and Follow Trado off
        CasalProcessor song;
        song.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        song.getBank().setSongMode (true);
        song.getBank().setFollowTrado (false);
        CasalEditor editor (song);
        for (auto* c : editor.getChildren())
            if (auto* b = dynamic_cast<casal::ui::GearButton*> (c))
                b->onClick();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-settings-song.png"));
    }
    { // the song bar in the editor: seven parts of "Night drive" in C minor, 8 bars of four chords each for the verses and choruses
        CasalProcessor song;
        song.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        auto& songBank = song.getBank();
        struct Def { const char* name; std::vector<int> degrees; int bars; };
        const std::vector<Def> defs { { "Intro", { 0, 5 }, 4 }, { "Verse", { 0, 5, 2, 6 }, 8 }, { "Chorus", { 5, 6, 0, 0 }, 8 },
                                      { "Verse 2", { 0, 5, 2, 6 }, 8 }, { "Bridge", { 3, 4 }, 4 }, { "Chorus 2", { 5, 6, 0, 0 }, 8 },
                                      { "Outro", { 5, 0 }, 4 } };
        for (int i = 0; i < (int) defs.size(); ++i)
        {
            auto& part = songBank.slot (i);
            part.load (casal::Pattern::defaultSnapshot());
            part.setChordLength ((int) defs[(size_t) i].degrees.size());
            part.setStepsPerChord (defs[(size_t) i].bars * 16 / (int) defs[(size_t) i].degrees.size());
            for (int c = 0; c < (int) defs[(size_t) i].degrees.size(); ++c)
                part.setChord (c, defs[(size_t) i].degrees[(size_t) c], 0);
            songBank.setPartName (i, defs[(size_t) i].name);
        }
        songBank.setActive (2);
        songBank.setSongLink ({ "", "Chords", false, "Night drive", "" }); // a song with a name and a track, no file
        CasalEditor editor (song);
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-songbar-editor.png"));
    }
    { // the expanded song: "Night drive" with three tracks, a cell of the Bass under the mouse and the actions over it
        const auto& lib = *casal::factoryLibrary();
        CasalProcessor chords, bass;
        struct Def { const char* name; std::vector<int> degrees; int bars; };
        const std::vector<Def> defs { { "Intro", { 0, 5 }, 4 }, { "Verse", { 0, 5, 2, 6 }, 8 }, { "Chorus", { 5, 6, 0, 0 }, 8 },
                                      { "Verse 2", { 0, 5, 2, 6 }, 8 }, { "Bridge", { 3, 4 }, 4 }, { "Chorus 2", { 5, 6, 0, 0 }, 8 },
                                      { "Outro", { 5, 0 }, 4 } };
        // The k-th factory style of a role, so each part of a track has its own.
        const auto styleOf = [&] (casal::roles::TrackRole role, int k)
        {
            std::vector<int> fits;
            const int kind = casal::roles::figureKindIndex (casal::roles::specOf (role).figureKind);
            for (int i = 0; i < lib.styles.size(); ++i)
                if (lib.styles.items[(size_t) i].kind == kind)
                    fits.push_back (i);
            return fits.empty() ? -1 : fits[(size_t) (k % (int) fits.size())];
        };
        const auto makeBank = [&] (casal::roles::TrackRole role, const std::vector<int>& playing, int voiceMode)
        {
            auto b = casal::PatternBank().snapshot();
            for (int i = 0; i < (int) defs.size(); ++i)
            {
                auto p = casal::Pattern::defaultSnapshot();
                p.chordLength = (int) defs[(size_t) i].degrees.size();
                p.stepsPerChord = defs[(size_t) i].bars * 16 / p.chordLength;
                p.chordSteps.fill (0);
                for (int c = 0; c < p.chordLength; ++c)
                    p.chordDegree[(size_t) c] = (uint8_t) defs[(size_t) i].degrees[(size_t) c], p.chordQuality[(size_t) c] = 0;
                p.voiceMode = voiceMode;
                if (std::find (playing.begin(), playing.end(), i) != playing.end())
                    if (const int si = styleOf (role, i % 3); si >= 0)
                    {
                        p = casal::generate (p, lib.styles.items[(size_t) si], lib.sources(), (uint32_t) (1 + i), 50, 50);
                        p.rate = casal::Rate16; // a style may bring its own rate: the bars of the song stay as the mock-up has them
                        b.recipes[(size_t) i] = casal::makeRecipe (lib.styles.names.id[(size_t) si], (uint32_t) (1 + i), 50, 50);
                    }
                    else
                        p = casal::Pattern::emptySnapshot();
                else
                    p = [&] { auto e = casal::Pattern::emptySnapshot(); e.chordLength = p.chordLength; e.stepsPerChord = p.stepsPerChord;
                              e.chordDegree = p.chordDegree; e.chordQuality = p.chordQuality; return e; }();
                b.patterns[(size_t) i] = p;
                b.names[(size_t) i] = defs[(size_t) i].name;
            }
            b.bars[0] = 8;  // the Intro plays its 4-bar cycle twice (x2) and the choruses theirs twice (x2): the song bar says so
            b.bars[2] = 16;
            b.bars[5] = 16;
            return b;
        };
        std::array<std::string, casal::kPatterns> sc, sk;
        const auto bankChords = makeBank (casal::roles::TrackRole::Chords, { 0, 1, 2, 3, 4, 5, 6 }, casal::VoiceChord);
        const auto bankBass = makeBank (casal::roles::TrackRole::Bass, { 1, 2, 3, 4, 5, 6 }, casal::VoiceMono);
        const auto bankLead = makeBank (casal::roles::TrackRole::Lead, { 2, 5 }, casal::VoiceMono);
        auto text = casal::writeSongFile ({}, "Chords", false, bankChords, lib, sc, sk);
        text = casal::writeSongFile (juce::JSON::parse (text), "Bass", false, bankBass, lib, sc, sk);
        text = casal::writeSongFile (juce::JSON::parse (text), "Lead", false, bankLead, lib, sc, sk);
        const juce::File file ("/tmp/nd.casalsong"); // short: the bus only publishes a song whose path fits its slot
        file.replaceWithText (text);

        // Another instance plays the Bass (the bus tells the editor), nobody plays the Lead.
        const casal::SongLink link { file.getFullPathName().toStdString(), "Chords", false, "Night drive", "" };
        auto& chordsBank = chords.getBank();
        chordsBank.load (bankChords);
        chordsBank.setSongLink (link);
        chordsBank.setActive (2);
        chordsBank.setLinkOn (true);
        auto& bassBank = bass.getBank();
        bassBank.load (bankBass);
        bassBank.setSongLink ({ link.path, "Bass", false, "Night drive", "" });
        bassBank.setLinkOn (true);
        // Presence goes through the bus, which only a started Link publishes to: a mailbox of its own, away from the user's.
        const juce::File mailbox ("/tmp/nd-link/link.json");
        bass.startLink (mailbox);
        chords.startLink (mailbox);
        bass.refreshPeerHeartbeat();
        chords.refreshPeerHeartbeat();

        CasalEditor editor (chords);
        editor.setSize (editor.getWidth(), 720);
        for (auto* c : editor.getChildren())
            if (auto* bar = dynamic_cast<trado::ui::SongBarView*> (c))
                if (bar->onExpand)
                    bar->onExpand();
        for (auto* c : editor.getChildren())
            if (auto* v = dynamic_cast<casal::ui::SongView*> (c))
            {
                writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-songview.png"));
                v->setHover (3, 1); // the Bass of the second verse: Style, Reroll, Copy from and Clear
                writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-songview-hover.png"));
            }
        file.deleteFile();
    }
    { // New song: the sheet over a fresh editor, then the song it makes (nothing is written to disk: "Also make the drum song" stays off)
        CasalProcessor proc;
        proc.editorViewMode.store (1); // Lanes, unless a shot asks for Compose
        CasalEditor editor (proc);
        editor.setSize (editor.getWidth(), 702);
        editor.openNewSongSheetForSnapshot();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-newsong.png"));
        editor.createGuidedSongForSnapshot();
        writePng (editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f), dir.getChildFile ("casal-newsong-created.png"));
    }
    drawSongBars (dir);
    drawCover (dir.getChildFile ("casal-cover.png"), dir.getChildFile ("casal-harmony.png"));
    return 0;
}
