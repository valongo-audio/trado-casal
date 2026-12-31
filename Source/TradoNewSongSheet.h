#pragma once

// The New song sheet of Trado:
// 1 Genre and tempo (the genre, the host's tempo, the feel), 2 Structure (the common templates, the intensity of each part, the fills, "Start from a factory song…"),
// 3 Kit (the note map, "Also make the Casal song (same parts) in a key"). The frame and the widgets are common/NewSongSheet.h; the song is NewSongBuilder.h. The
// sheet only collects the choices; the editor builds the song, sets the kit and loads it. Message thread only.
#include "NewSongBuilder.h"
#include "NoteMaps.h"
#include "NewSongSheet.h" // common/

#include <array>
#include <memory>

namespace trado::ui
{
namespace ns = trado::ui::newsong;

/** Wave 1 ships Trado standalone without Casal or Reza; flip to false in Wave 2 to re-enable Casal companion creation. */
inline constexpr bool kWave1TradoOnly = true;

/** The note map the sheet will set: its rows come from the factory or from the user's folder (the editor reads the channel of a user map again when it applies it). */
struct KitChoice
{
    std::string name;
    bool user = false;
    std::vector<KitRow> rows;
};

/** The two links under the kits: "All note maps…" and "Your note maps…". */
class KitLinks : public juce::Component
{
public:
    std::function<void()> onAll, onYours;

    explicit KitLinks (const SongBarColours& colours) : c (colours) {}

    void paint (juce::Graphics& g) override
    {
        const auto a = allArea(), y = yoursArea();
        ns::drawText (g, juce::String::fromUTF8 ("All note maps\xe2\x80\xa6"), a.toFloat(), 10.5f, c.accent);
        ns::drawText (g, juce::String::fromUTF8 ("\xc2\xb7"), juce::Rectangle<float> ((float) a.getRight(), 0.0f, 18.0f, (float) getHeight()), 10.5f, c.dim, false, juce::Justification::centred);
        ns::drawText (g, juce::String::fromUTF8 ("Your note maps\xe2\x80\xa6"), y.toFloat(), 10.5f, c.accent);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (allArea().contains (e.getPosition()) && onAll)
            onAll();
        else if (yoursArea().contains (e.getPosition()) && onYours)
            onYours();
    }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::PointingHandCursor; }

private:
    juce::Rectangle<int> allArea() const { return { 0, 0, 92, getHeight() }; }
    juce::Rectangle<int> yoursArea() const { return { 110, 0, 100, getHeight() }; }
    SongBarColours c;
};

class NewSongSheet : public ns::NewSongSheet
{
public:
    std::function<void()> onFactory;

    NewSongSheet (const SongBarColours& colours, const style::Library& library, int hostBpm, std::vector<notemap::Factory> factoryMaps, std::vector<notemap::Factory> userMaps,
                  const std::string& currentMap)
        : ns::NewSongSheet (colours, 1080), lib (library), bpm (hostBpm > 0 && hostBpm <= 400 ? hostBpm : 0), factory (std::move (factoryMaps)), yours (std::move (userMaps)),
          genreList (trado::newsong::genres (library)),
          genreLabel (colours, "GENRE"), feelLabel (colours, "TEMPO AND FEEL"), intensityLabel (colours, "INTENSITY PER PART"),
          genres (colours, 4, 10.5f), feel (colours, 3, 11.0f), pill (colours, bpm), structures (colours), bars (colours),
          fills (colours, "Fill at the end of each part, a transition before each Chorus"), factoryButton (colours, juce::String::fromUTF8 ("Start from a factory song\xe2\x80\xa6"), false, 11.0f),
          kits (colours), links (colours), companion (colours, "Also make the Casal song (same parts) in"), keyButton (colours, "", false, 10.0f)
    {
        setStep (0, "Genre and tempo", "The genre picks the Drummer styles");
        setStep (1, "Structure", kWave1TradoOnly ? "Parts and bar lengths for Song Mode" : "Same parts as Casal, so Link lines them up");
        setStep (2, "Kit", "Where the notes go: the instrument Trado plays");

        std::vector<juce::String> names;
        for (const auto& g : genreList)
            names.push_back (juce::String::fromUTF8 (g.label.c_str()));
        genres.setItems (names);
        feel.setItems ({ "Straight", "Swing", "Shuffle" });
        structures.setStructures ({ 0, 1, 2 }); // One part is Start empty's
        bars.setParts (songstructure::at (0));
        fills.setOn (true);

        static constexpr std::array<const char*, 6> kPreferredWave1 { "General MIDI", "Tekno", "Logic Drum Kit Designer", "MY DRUM CORE", "Groove Agent", "BFD (BFD Player)" };
        static constexpr std::array<const char*, 6> kPreferredAll { "Reza", "General MIDI", "Tekno", "Logic Drum Kit Designer", "MY DRUM CORE", "Groove Agent" };
        const auto& preferred = kWave1TradoOnly ? kPreferredWave1 : kPreferredAll;
        for (const auto* name : preferred)
            for (const auto& m : factory)
                if (m.name == name)
                    shown.push_back ({ m.name, false, m.rows });
        int at = -1;
        for (int i = 0; i < (int) shown.size(); ++i)
            if (shown[(size_t) i].name == currentMap)
                at = i;
        if (at < 0 && ! currentMap.empty()) // the map the tracks follow now comes first, so New song does not change it unless asked
        {
            for (const auto& m : factory)
                if (m.name == currentMap)
                    shown.insert (shown.begin(), { m.name, false, m.rows }), at = 0;
            for (const auto& m : yours)
                if (at < 0 && m.name == currentMap)
                    shown.insert (shown.begin(), { m.name, true, m.rows }), at = 0;
        }
        if (shown.size() > 6)
            shown.resize (6);
        selectedKit = std::max (0, at);
        refreshKits();

        for (auto* v : std::initializer_list<juce::Component*> { &genreLabel, &feelLabel, &intensityLabel, &genres, &feel, &pill, &structures, &bars, &fills, &factoryButton, &kits,
                                                                  &links })
            addAndMakeVisible (v);
        if constexpr (kWave1TradoOnly)
        {
            companion.setOn (false);
            addChildComponent (companion);
            addChildComponent (keyButton);
        }
        else
        {
            addAndMakeVisible (companion);
            addAndMakeVisible (keyButton);
        }

        genres.onChange = [this] (int) { refresh(); };
        feel.onChange = [this] (int) { refresh(); };
        structures.onChange = [this] (int) { bars.setParts (songstructure::at (structures.selectedStructure())); refresh(); };
        bars.onChange = [this] { refresh(); };
        fills.onToggle = [this] (bool) { refresh(); };
        factoryButton.onClick = [this] { if (onFactory) onFactory(); };
        kits.onChange = [this] (int i) { selectedKit = i; refresh(); };
        links.onAll = [this] { chooseMap (factory, false); };
        links.onYours = [this] { chooseMap (yours, true); };
        keyButton.onClick = [this] { chooseKey(); };
        refresh();
    }

    trado::newsong::Choice choice (std::uint32_t seed) const
    {
        trado::newsong::Choice ch;
        ch.genre = genreList.empty() ? std::string() : genreList[(size_t) std::clamp (genres.getSelected(), 0, (int) genreList.size() - 1)].id;
        ch.feel = feel.getSelected() == 1 ? trado::newsong::Feel::swing : feel.getSelected() == 2 ? trado::newsong::Feel::shuffle : trado::newsong::Feel::straight;
        ch.bpm = bpm;
        ch.structure = structures.selectedStructure();
        ch.intensity = bars.get();
        ch.fills = fills.isOn();
        ch.seed = seed;
        return ch;
    }
    const KitChoice* kit() const { return selectedKit >= 0 && selectedKit < (int) shown.size() ? &shown[(size_t) selectedKit] : nullptr; }
    bool alsoCasal() const noexcept { return ! kWave1TradoOnly && companion.isOn(); }
    int casalRoot() const noexcept { return keyRoot; }
    bool casalMinor() const noexcept { return keyMinor; }

protected:
    void layoutColumn (int column, juce::Rectangle<int> r) override
    {
        if (column == 0)
        {
            genreLabel.setBounds (r.removeFromTop (17));
            genres.setBounds (r.removeFromTop (genres.heightForRows()));
            r.removeFromTop (10);
            feelLabel.setBounds (r.removeFromTop (17));
            auto row = r.removeFromTop (30);
            pill.setBounds (row.removeFromLeft (100).reduced (0, 2));
            row.removeFromLeft (6);
            feel.setBounds (row);
        }
        else if (column == 1)
        {
            structures.setBounds (r.removeFromTop (structures.heightForCards()));
            r.removeFromTop (2);
            intensityLabel.setBounds (r.removeFromTop (17));
            bars.setBounds (r.removeFromTop (65));
            r.removeFromTop (7);
            fills.setBounds (r.removeFromTop (23));
            r.removeFromTop (4);
            factoryButton.setBounds (r.removeFromTop (28));
        }
        else
        {
            kits.setBounds (r.removeFromTop (kits.heightForCards()));
            links.setBounds (r.removeFromTop (22));
            if constexpr (! kWave1TradoOnly)
            {
                r.removeFromTop (4);
                auto row = r.removeFromTop (27);
                keyButton.setBounds (row.removeFromRight (68).reduced (0, 3));
                companion.setBounds (row);
            }
            else
            {
                keyButton.setBounds ({});
                companion.setBounds ({});
            }
        }
    }

private:
    void refreshKits()
    {
        std::vector<std::pair<juce::String, juce::String>> items;
        for (const auto& k : shown)
            items.emplace_back (juce::String::fromUTF8 (k.name.c_str()), juce::String ((int) k.rows.size()) + " slots");
        kits.setItems (std::move (items));
        kits.setSelected (selectedKit);
    }

    void refresh()
    {
        if constexpr (! kWave1TradoOnly)
        {
            const juce::String names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            keyButton.setText (names[keyRoot] + (keyMinor ? " minor" : " major") + juce::String::fromUTF8 ("  \xe2\x96\xbe"));
            companion.reserveRight (72);
        }
        const auto* k = kit();
        setSummary (juce::String::fromUTF8 (trado::newsong::summary (choice (1), k != nullptr ? k->name : std::string()).c_str()));
    }

    // A map chosen from the full lists goes first in the cards (the cards show six).
    void chooseMap (const std::vector<notemap::Factory>& maps, bool user)
    {
        juce::PopupMenu m;
        if (maps.empty())
            m.addItem (1, "No note maps of yours yet", false);
        for (int i = 0; i < (int) maps.size(); ++i)
            m.addItem (i + 1, juce::String::fromUTF8 (maps[(size_t) i].name.c_str()));
        trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetComponent (&links), [safe = juce::Component::SafePointer<NewSongSheet> (this), &maps, user] (int id)
        {
            if (safe == nullptr || id < 1 || id > (int) maps.size())
                return;
            const auto& map = maps[(size_t) (id - 1)];
            auto& s = *safe;
            for (int i = 0; i < (int) s.shown.size(); ++i)
                if (s.shown[(size_t) i].name == map.name && s.shown[(size_t) i].user == user)
                {
                    s.selectedKit = i;
                    s.refreshKits();
                    s.refresh();
                    return;
                }
            s.shown.insert (s.shown.begin(), { map.name, user, map.rows });
            if (s.shown.size() > 6)
                s.shown.pop_back();
            s.selectedKit = 0;
            s.refreshKits();
            s.refresh();
        });
    }

    void chooseKey()
    {
        const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        juce::PopupMenu m;
        for (int minor = 1; minor >= 0; --minor)
            for (int r = 0; r < 12; ++r)
                m.addItem (minor * 100 + r + 1, juce::String (names[r]) + (minor != 0 ? " minor" : " major"), true, r == keyRoot && (minor != 0) == keyMinor);
        trado::ui::menus::show (m, *this, juce::PopupMenu::Options().withTargetComponent (&keyButton), [safe = juce::Component::SafePointer<NewSongSheet> (this)] (int id)
        {
            if (safe == nullptr || id <= 0)
                return;
            safe->keyMinor = id >= 100;
            safe->keyRoot = (id % 100) - 1;
            safe->refresh();
        });
    }

    const style::Library& lib;
    int bpm;
    std::vector<notemap::Factory> factory, yours;
    std::vector<trado::newsong::Genre> genreList;
    std::vector<KitChoice> shown;
    int selectedKit = 0, keyRoot = 0;
    bool keyMinor = true;
    ns::SectionLabel genreLabel, feelLabel, intensityLabel;
    ns::ChipGrid genres, feel;
    ns::TempoPill pill;
    ns::StructureList structures;
    ns::IntensityBars bars;
    ns::CheckRow fills;
    ns::SheetButton factoryButton;
    ns::RadioCards kits;
    KitLinks links;
    ns::CheckRow companion;
    ns::SheetButton keyButton;
};
} // namespace trado::ui
