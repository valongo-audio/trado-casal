#pragma once

// The New song sheet of Casal:
// 1 Key and feel (tonic, scale, the host's tempo, genre, energy), 2 Structure (the common templates and "Start from a factory song…"), 3 Band (a track per
// musician with its style, "Also make the drum song in Trado"). The frame and the widgets are common/NewSongSheet.h; the music is CasalNewSong.h. The sheet only
// collects the choices (`choice()`); the editor builds the song. Message thread only.
#include "CasalNewSong.h"
#include "NewSongSheet.h"

#include <memory>

namespace casal::ui
{
using trado::ui::SongBarColours;
namespace ns = trado::ui::newsong;

/** The five tracks of the band: a check box, the name and the style (a button when the track is on, a dim text when it is not). */
class BandRows : public juce::Component
{
public:
    static constexpr int kRowHeight = 39, kGap = 5;

    std::function<void()> onChange;
    std::function<void (int row, juce::Rectangle<int> screenArea)> onPickStyle;

    BandRows (const SongBarColours& colours, const Library& library) : c (colours), lib (library) {}

    void setBand (std::vector<newsong::Pick> picks)
    {
        band = std::move (picks);
        repaint();
    }
    const std::vector<newsong::Pick>& get() const noexcept { return band; }
    int heightForRows() const noexcept { return (int) band.size() * (kRowHeight + kGap); }
    int firstOn() const noexcept
    {
        for (int i = 0; i < (int) band.size(); ++i)
            if (band[(size_t) i].on)
                return i;
        return 0;
    }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < (int) band.size(); ++i)
        {
            const auto& p = band[(size_t) i];
            const auto r = rowOf (i).toFloat();
            g.setColour (c.cell);
            g.fillRoundedRectangle (r, 5.0f);
            ns::drawCheckBox (g, c, checkOf (i).toFloat(), p.on);
            const auto& spec = roles::specOf (p.role);
            ns::drawText (g, spec.menuLabel, r.withTrimmedLeft (33.0f), 13.0f, p.on ? c.ink : c.dim, true);
            const auto style = styleName (p);
            if (p.on)
                ns::drawButton (g, c, styleOf (i).toFloat(), style + "  \xe2\x96\xbe", false, 10.0f, i == hovered);
            else
                ns::drawText (g, style, r.withTrimmedRight (5.0f), 10.0f, c.dim, false, juce::Justification::centredRight);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        int h = -1;
        for (int i = 0; i < (int) band.size(); ++i)
            if (band[(size_t) i].on && styleOf (i).contains (e.getPosition()))
                h = i;
        if (h != hovered)
        {
            hovered = h;
            repaint();
        }
    }
    void mouseExit (const juce::MouseEvent&) override { hovered = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) band.size(); ++i)
        {
            auto& p = band[(size_t) i];
            if (p.on && styleOf (i).contains (e.getPosition()))
            {
                if (onPickStyle)
                    onPickStyle (i, localAreaToGlobal (styleOf (i)));
                return;
            }
            if (rowOf (i).contains (e.getPosition()))
            {
                const int on = (int) std::count_if (band.begin(), band.end(), [] (const newsong::Pick& q) { return q.on; });
                if (p.on && on <= 1)
                    return; // a song needs a track
                p.on = ! p.on;
                repaint();
                if (onChange)
                    onChange();
                return;
            }
        }
    }

    void setStyle (int row, const std::string& id)
    {
        band[(size_t) row].styleId = id;
        repaint();
        if (onChange)
            onChange();
    }

private:
    juce::String styleName (const newsong::Pick& p) const
    {
        const int si = lib.styles.names.indexOf (p.styleId);
        return si >= 0 ? juce::String::fromUTF8 (lib.styles.names.name[(size_t) si].c_str()) : juce::String ("-");
    }
    juce::Rectangle<int> rowOf (int i) const { return { 0, i * (kRowHeight + kGap), getWidth(), kRowHeight }; }
    juce::Rectangle<int> checkOf (int i) const { const auto r = rowOf (i); return { r.getX() + 9, r.getCentreY() - 7, 14, 14 }; }
    juce::Rectangle<int> styleOf (int i) const { const auto r = rowOf (i); return { r.getRight() - 120, r.getY() + 7, 114, r.getHeight() - 14 }; }

    SongBarColours c;
    const Library& lib;
    std::vector<newsong::Pick> band;
    int hovered = -1;
};

/** A line of text that wraps (the hint under the band). */
class NoteText : public juce::Component
{
public:
    explicit NoteText (const SongBarColours& colours) : c (colours) { setInterceptsMouseClicks (false, false); }
    void setText (const juce::String& s) { text = s; repaint(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (c.dim);
        g.setFont (ns::font (9.5f));
        g.drawFittedText (text, getLocalBounds(), juce::Justification::topLeft, 3);
    }

private:
    SongBarColours c;
    juce::String text;
};

class NewSongSheet : public ns::NewSongSheet
{
public:
    std::function<void()> onFactory;

    NewSongSheet (const SongBarColours& colours, const Library& library, double hostBpm, int startRoot = 0, int startMode = 1)
        : ns::NewSongSheet (colours, 900), lib (library), bpm ((int) std::lround (hostBpm)), root (startRoot), mode (startMode), genreList (newsong::genres (library)),
          tonic (colours, "", false, 11.0f), scale (colours, "", false, 11.0f), pill (colours, bpm > 0 && bpm <= 300 ? bpm : 0),
          keyLabel (colours, "KEY"), genreLabelView (colours, "GENRE"), energyLabel (colours, "ENERGY"),
          genres (colours, 3, 10.5f), energies (colours, 3, 11.0f), structures (colours), factory (colours, juce::String::fromUTF8 ("Start from a factory song\xe2\x80\xa6"), false, 11.0f),
          band (colours, library), note (colours), companion (colours, "Also make the drum song in Trado (same parts)")
    {
        setStep (0, "Key and feel", "The genre picks styles and progressions");
        setStep (1, "Structure", "The parts of the song, in order");
        setStep (2, "Band", "One track per musician; each gets a style");

        std::vector<juce::String> names;
        for (const auto& g : genreList)
            names.push_back (juce::String::fromUTF8 (g.label.c_str()));
        genres.setItems (names);
        energies.setItems ({ "Calm", "Medium", "High" });
        energies.setSelected (1);
        structures.setStructures ({ 0, 1, 2, 3 });
        structures.setSelected (0);
        band.setBand (newsong::defaultBand (library, currentGenre()));

        for (auto* v : std::initializer_list<juce::Component*> { &tonic, &scale, &pill, &keyLabel, &genreLabelView, &energyLabel, &genres, &energies, &structures, &factory,
                                                                  &band, &note, &companion })
            addAndMakeVisible (v);

        tonic.onClick = [this] { chooseRoot(); };
        scale.onClick = [this] { chooseMode(); };
        genres.onChange = [this] (int) { band.setBand (newsong::defaultBand (lib, currentGenre())); refresh(); };
        energies.onChange = [this] (int) { refresh(); };
        structures.onChange = [this] (int) { refresh(); };
        band.onChange = [this] { refresh(); };
        band.onPickStyle = [this] (int row, juce::Rectangle<int> area) { chooseStyle (row, area); };
        factory.onClick = [this] { if (onFactory) onFactory(); };
        companion.onToggle = [this] (bool) {};
        refresh();
    }

    /** What the sheet says, for the editor to build the song (the seed is the editor's: another New song, other progressions). */
    newsong::Choice choice (uint32_t seed) const
    {
        newsong::Choice ch;
        ch.root = root;
        ch.mode = mode;
        ch.genre = currentGenre();
        ch.energy = energies.getSelected() == 0 ? songstructure::Energy::calm : energies.getSelected() == 2 ? songstructure::Energy::high : songstructure::Energy::medium;
        ch.structure = structures.selectedStructure();
        ch.band = band.get();
        ch.bpm = bpm;
        ch.seed = seed;
        return ch;
    }
    bool alsoTrado() const noexcept { return companion.isOn(); }
    std::string genreId() const { return currentGenre(); }

protected:
    void layoutColumn (int column, juce::Rectangle<int> r) override
    {
        if (column == 0)
        {
            keyLabel.setBounds (r.removeFromTop (17));
            auto row = r.removeFromTop (29);
            tonic.setBounds (row.removeFromLeft (60));
            row.removeFromLeft (6);
            scale.setBounds (row.removeFromLeft (130));
            row.removeFromLeft (6);
            pill.setBounds (row);
            r.removeFromTop (11);
            genreLabelView.setBounds (r.removeFromTop (17));
            genres.setBounds (r.removeFromTop (genres.heightForRows()));
            r.removeFromTop (9);
            energyLabel.setBounds (r.removeFromTop (17));
            energies.setBounds (r.removeFromTop (energies.heightForRows()));
        }
        else if (column == 1)
        {
            structures.setBounds (r.removeFromTop (structures.heightForCards()));
            factory.setBounds (r.removeFromTop (30));
        }
        else
        {
            band.setBounds (r.removeFromTop (band.heightForRows()));
            r.removeFromTop (4);
            note.setBounds (r.removeFromTop (38));
            companion.setBounds (r.removeFromTop (27));
        }
    }

private:
    std::string currentGenre() const { return genreList.empty() ? std::string() : genreList[(size_t) std::clamp (genres.getSelected(), 0, (int) genreList.size() - 1)].id; }

    void refresh()
    {
        tonic.setText (juce::String (tonicName (root, mode)) + "  \xe2\x96\xbe");
        scale.setText (juce::String (scaleDef (mode).name) + "  \xe2\x96\xbe");
        const auto first = band.firstOn();
        note.setText (juce::String ("This instance plays ") + roles::specOf (band.get()[(size_t) first].role).menuLabel
                      + ". Open more Casal instances with Link: each takes the next free track.");
        setSummary (juce::String::fromUTF8 (newsong::summary (choice (1)).c_str()));
    }

    void chooseRoot()
    {
        juce::PopupMenu m;
        for (int r = 0; r < 12; ++r)
            m.addItem (r + 1, tonicName (r, mode), true, r == root);
        trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetComponent (&tonic), [safe = juce::Component::SafePointer<NewSongSheet> (this)] (int id)
        {
            if (safe != nullptr && id > 0)
            {
                safe->root = id - 1;
                safe->refresh();
            }
        });
    }
    void chooseMode()
    {
        juce::PopupMenu m;
        for (int i = 0; i < kNumModes; ++i)
            m.addItem (i + 1, scaleDef (i).name, true, i == mode);
        trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetComponent (&scale), [safe = juce::Component::SafePointer<NewSongSheet> (this)] (int id)
        {
            if (safe != nullptr && id > 0)
            {
                safe->mode = id - 1;
                safe->refresh();
            }
        });
    }
    void chooseStyle (int row, juce::Rectangle<int> area)
    {
        const auto& pick = band.get()[(size_t) row];
        const auto choices = newsong::styleChoices (lib, pick.role, currentGenre());
        juce::PopupMenu m;
        m.addSectionHeader (juce::String (roles::specOf (pick.role).menuLabel) + " style");
        bool ownEnded = false;
        for (const int si : choices)
        {
            const bool own = lib.styles.names.category[(size_t) si] == currentGenre();
            if (! own && ! ownEnded)
            {
                m.addSeparator();
                ownEnded = true;
            }
            m.addItem (si + 1, juce::String::fromUTF8 (lib.styles.names.name[(size_t) si].c_str()), true, lib.styles.names.id[(size_t) si] == pick.styleId);
        }
        trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetScreenArea (area), [safe = juce::Component::SafePointer<NewSongSheet> (this), row, this] (int id)
        {
            if (safe != nullptr && id > 0 && id <= lib.styles.size())
                safe->band.setStyle (row, lib.styles.names.id[(size_t) (id - 1)]);
        });
    }

    const Library& lib;
    int bpm, root, mode;
    std::vector<newsong::Genre> genreList;
    ns::SheetButton tonic, scale;
    ns::TempoPill pill;
    ns::SectionLabel keyLabel, genreLabelView, energyLabel;
    ns::ChipGrid genres, energies;
    ns::StructureList structures;
    ns::SheetButton factory;
    BandRows band;
    NoteText note;
    ns::CheckRow companion;
};
} // namespace casal::ui
