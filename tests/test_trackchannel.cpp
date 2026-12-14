#include "check.h"

#include "KitFixtures.h"

#include "MidiExport.h"
#include "OfflineRender.h"
#include "PatternState.h"
#include "NoteMaps.h"
#include "Rows.h"
#include "Undo.h"

#include <string>

// A MIDI channel per track: 0 follows the instance's output channel, 1..16 is the track's own. For multitimbral instruments
// (Omnisphere parts, one MPC 3 DrumSynth per track, SampleTank, Kontakt) that take one drum per channel.

using namespace trado;
using trado::notemap::Factory;

TEST (trackchannel_a_track_follows_the_output_channel_until_it_has_its_own)
{
    Pattern p;
    p.setMidiChannel (10);
    CHECK (p.getTrackChannel (0) == trkchan::kFollow && p.getVoiceChannel (0) == 10);
    CHECK (p.setTrackChannel (0, 3) && p.getTrackChannel (0) == 3 && p.getVoiceChannel (0) == 3 && p.getVoiceChannel (1) == 10);
    CHECK (! p.setTrackChannel (0, 17) && ! p.setTrackChannel (0, -1) && ! p.setTrackChannel (kMaxRows, 2) && p.getTrackChannel (0) == 3);
    CHECK (p.setTrackChannel (0, 0) && p.getVoiceChannel (0) == 10);
    CHECK (p.getTrackChannel (-1) == trkchan::kFollow && p.getTrackChannel (kMaxRows) == trkchan::kFollow);
}

TEST (trackchannel_round_trips_in_the_project_state_and_a_bad_value_rejects_it)
{
    Pattern a;
    a.setTrackChannel (0, 1);
    a.setTrackChannel (1, 2);
    a.setTrackChannel (4, 16);
    juce::MemoryBlock block;
    state::write (a, block);
    CHECK (block.toString().contains ("ch=\"16\"") && block.toString().contains ("ch=\"2\""));

    Pattern b;
    CHECK (state::read (b, block.getData(), static_cast<int> (block.getSize())));
    CHECK (b.getTrackChannel (0) == 1 && b.getTrackChannel (1) == 2 && b.getTrackChannel (4) == 16 && b.getTrackChannel (2) == 0);

    // A state without "ch" (any state written before) leaves every track following; an invalid one is refused and changes nothing.
    auto text = block.toString();
    Pattern c;
    c.setTrackChannel (3, 5);
    const auto bad = text.replace ("ch=\"16\"", "ch=\"17\"");
    CHECK (! state::read (c, bad.toRawUTF8(), static_cast<int> (bad.getNumBytesAsUTF8())) && c.getTrackChannel (3) == 5);
}

TEST (trackchannel_is_undoable_and_travels_with_the_rows)
{
    Pattern p;
    undo::Snapshot snap;
    undo::capture (p, snap);
    p.setTrackChannel (2, 7);
    const auto edit = undo::diff (snap, p, 0);
    CHECK (edit.size() == 1 && edit[0].kind == undo::Kind::channel);
    undo::apply (p, 0, edit, true);
    CHECK (p.getTrackChannel (2) == 0);
    undo::apply (p, 0, edit, false);
    CHECK (p.getTrackChannel (2) == 7);

    // Insert, delete and apply-a-kit keep the channel of the row; the reset of the track settings (a new song) leaves it.
    const auto layout = rows::capture (p);
    CHECK (layout.rows[2].channel == 7);
    p.setTrackChannel (2, 0);
    rows::restore (p, layout);
    CHECK (p.getTrackChannel (2) == 7);
    rows::resetTrackSettings (p);
    CHECK (p.getTrackChannel (2) == 7);
}

TEST (trackchannel_a_kit_row_may_carry_a_channel_and_applying_it_sets_the_track)
{
    const std::string text = "<TRADOKIT version=\"1\" channel=\"4\"><ROW out=\"60\" name=\"Kick\" role=\"kick\" ch=\"1\"/><ROW out=\"60\" name=\"Snare\" role=\"snare\" ch=\"2\"/>"
                             "<ROW out=\"60\" name=\"Hat\" role=\"hat\"/></TRADOKIT>";
    state::Kit kit;
    CHECK (state::parseKit (text.data(), static_cast<int> (text.size()), kit));
    CHECK (kit.rows.size() == 3 && kit.rows[0].channel == 1 && kit.rows[1].channel == 2 && kit.rows[2].channel == 0);

    Pattern p;
    CHECK (state::readKit (p, text.data(), static_cast<int> (text.size())));
    CHECK (p.getMidiChannel() == 4 && p.getNumRows() == 3);
    CHECK (p.getVoiceChannel (0) == 1 && p.getVoiceChannel (1) == 2 && p.getVoiceChannel (2) == 4); // the hat follows the instance's channel

    // A kit with a channel out of range is refused; one written from the pattern keeps the rows' channels.
    const std::string bad = "<TRADOKIT version=\"1\"><ROW out=\"36\" ch=\"17\"/></TRADOKIT>";
    CHECK (! state::parseKit (bad.data(), static_cast<int> (bad.size()), kit));
    juce::MemoryBlock block;
    state::writeKit (p, block);
    state::Kit again;
    CHECK (state::parseKit (block.getData(), static_cast<int> (block.getSize()), again) && again.rows[0].channel == 1 && again.rows[1].channel == 2 && again.rows[2].channel == 0);
}

TEST (trackchannel_the_midi_file_writes_each_track_on_its_own_channel)
{
    Pattern p;
    p.setMidiChannel (10);
    p.set (0, 0, true);
    p.set (1, 4, true);
    p.setTrackChannel (1, 3);

    offline::Options o;
    o.laps = 1;
    const auto result = offline::render (p, o);
    midiexport::FileOptions fo;
    midiexport::setChannels (fo, p);
    const auto file = midiexport::build (result, fo);
    const auto* track = file.getTrack (0);
    CHECK (track != nullptr);

    int kickChannel = 0, snareChannel = 0;

    for (int i = 0; track != nullptr && i < track->getNumEvents(); ++i)
    {
        const auto& m = track->getEventPointer (i)->message;

        if (m.isNoteOn())
            (m.getNoteNumber() == p.getNote (0) ? kickChannel : snareChannel) = m.getChannel();
    }

    CHECK (kickChannel == 10 && snareChannel == 3);
}

TEST (trackchannel_the_generic_multichannel_kit_puts_kick_on_1_snare_on_2_and_so_on)
{
    const auto multi = kitfixture::load ("multichannel.xml");
    const Factory* found = multi.rows.empty() ? nullptr : &multi;
    CHECK (found != nullptr && found->name == "Multichannel (one drum per channel)");

    if (found == nullptr)
        return;

    CHECK (found->rows.size() == 14);

    for (std::size_t i = 0; i < found->rows.size(); ++i)
        CHECK (found->rows[i].channel == static_cast<int> (i) + 1);

    // Applying it routes every track to its channel; the notes are General MIDI's, so the steps of a new instance stay where they are.
    Pattern p;
    p.setMidiChannel (10);
    p.set (0, 0, true);
    CHECK (notemap::apply (p, found->rows));
    CHECK (p.getNumRows() == 14 && p.get (0, 0));

    for (int v = 0; v < 14; ++v)
        CHECK (p.getTrackChannel (v) == v + 1 && p.getVoiceChannel (v) == v + 1);

    CHECK (p.getMidiChannel() == 10 && p.getNote (0) == 36 && p.getNote (1) == 38);

    // The menu names the map by notes and channels: the same notes on one channel are another map.
    const std::vector<Factory> maps { *found };
    CHECK (notemap::matchingName (notemap::current (p), maps, "") == "Multichannel (one drum per channel)");
    rows::resetTrackSettings (p); // a new song keeps the channels: the map is still the same
    CHECK (notemap::matchingName (notemap::current (p), maps, "") == "Multichannel (one drum per channel)");
}

TEST (trackchannel_the_layer_routing_kit_has_16_channels_and_the_layer_role_ids_200_to_205)
{
    const auto kit = kitfixture::load ("layer-routing.xml");
    CHECK (kit.rows.size() == 16);
    Pattern p;
    CHECK (notemap::apply (p, kit.rows));
    CHECK (p.getNumRows() == 16);

    for (int r = 0; r < 16; ++r)
        CHECK (p.getNote (r) == 60 && p.getTrackChannel (r) == r + 1);

    const int expected[16] = { 36, 200, 38, 201, 39, 202, 203, 42, 46, 204, 50, 47, 43, 49, 51, 205 };

    for (int r = 0; r < 16; ++r)
        CHECK (p.getRowId (r) == expected[r]);

    CHECK (p.getRole (1) == static_cast<int> (style::Role::kickSub) && p.getRole (15) == static_cast<int> (style::Role::perc) && p.getRole (9) == static_cast<int> (style::Role::shaker));
}
