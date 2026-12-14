#include "check.h"

#include "CasalFreeClock.h"
#include "CasalSong.h"
#include "CasalSongMode.h"

#include <array>
#include <cmath>
#include <utility>
#include <vector>

// Song mode: block tests with the real recall path (processBlockWithRecall), in Host and Free clock.
namespace
{
constexpr double kSampleRate = 48000.0, kBpm = 120.0;
constexpr int kBlock = 512;
constexpr double kBlockPpq = kBlock * kBpm / 60.0 / kSampleRate;

bool near (double a, double b) { return std::abs (a - b) < 1.0e-6; }

struct Sim
{
    casal::PatternBank bank;
    casal::RecallState recall;
    casal::SongMode song;
    casal::Engine engine;
    casal::FreeClock clock;
    std::array<casal::Event, casal::Engine::kMaxEvents> scratch {};
    std::vector<std::pair<double, int>> changes; // where (engine clock) each new part came in, and which
    int parts = 3;
    bool enabled = true;
    int clockMode = casal::ClockHost;
    double beatsPerBar = 4.0;

    explicit Sim (std::initializer_list<int> bars)
    {
        int i = 0;
        for (int b : bars)
            bank.setPartBars (i++, b);
        parts = (int) bars.size();
    }

    // One block at host position `hostPpq` (optionally inside a host loop); returns the engine's clock at its start.
    double block (double hostPpq, bool playing = true, bool looping = false, double loopStart = 0.0, double loopEnd = 0.0)
    {
        casal::HostBlock host;
        host.playing = playing;
        host.ppq = hostPpq;
        host.blockPpq = playing ? kBlockPpq : 0.0;
        host.looping = looping;
        host.hasLoop = looping;
        host.loopStart = loopStart;
        host.loopEnd = loopEnd;
        const auto step = clock.advance (clockMode, host);
        const int before = bank.getActive();
        song.beforeBlock (bank, recall, playing, step.ppq, host.blockPpq, beatsPerBar, parts, enabled);
        casal::processBlockWithRecall (engine, bank, recall, casal::factoryShapes(), { playing, step.ppq, kBpm }, kSampleRate, kBlock,
                                       scratch.data(), [] (const casal::Event&, int) {});
        song.afterBlock (bank, recall, beatsPerBar);
        if (bank.getActive() != before)
            changes.emplace_back (recall.lastSwitchPpq, bank.getActive());
        return step.ppq;
    }

    // Plays straight from `from` for `beats` quarter notes (host time); `next` is where the following block would start.
    double next = 0.0;
    void play (double from, double beats)
    {
        double ppq = from;
        for (; ppq < from + beats - 1.0e-9; ppq += kBlockPpq)
            block (ppq);
        next = ppq;
    }
};
} // namespace

TEST (casal_song_mode_bars_natural_length_and_next_part)
{
    casal::PatternBank bank; // a new pattern: 4 chords of 16 steps at 1/16 = 16 quarter notes
    CHECK (casal::songBars (bank, 0) == 4);
    CHECK (casal::songBars (bank, 0, 3.0) == 6); // 3/4: 16 beats are 5.33 bars, rounded up
    bank.setPartBars (0, 9);
    CHECK (casal::songBars (bank, 0) == 9 && casal::songBars (bank, 0, 3.0) == 9);
    bank.setPartBars (0, 65); // out of range: natural again
    CHECK (bank.partBars (0) == 0 && casal::songBars (bank, 0) == 4);
    CHECK (songadvance::nextPart (0, 3) == 1 && songadvance::nextPart (2, 3) == 0 && songadvance::nextPart (5, 3) == 0);
    CHECK (songadvance::barAtOrBefore (6.0, 4.0) == 4.0 && songadvance::barAtOrBefore (7.99, 4.0) == 4.0);
}

TEST (casal_song_mode_host_advances_on_the_bar_lines_and_the_last_part_goes_back_to_the_first)
{
    Sim sim ({ 2, 1, 2 });
    sim.play (0.0, 32.0);
    CHECK (sim.changes.size() == 4);
    if (sim.changes.size() == 4)
    {
        CHECK (near (sim.changes[0].first, 8.0) && sim.changes[0].second == 1);
        CHECK (near (sim.changes[1].first, 12.0) && sim.changes[1].second == 2);
        CHECK (near (sim.changes[2].first, 20.0) && sim.changes[2].second == 0); // after the last part, the first
        CHECK (near (sim.changes[3].first, 28.0) && sim.changes[3].second == 1);
    }

    Sim loop ({ 2, 1, 2 });
    loop.enabled = false; // Loop: the part repeats, as before
    loop.play (0.0, 32.0);
    CHECK (loop.changes.empty() && loop.bank.getActive() == 0);
}

TEST (casal_song_mode_asks_when_the_last_bar_begins_and_the_part_waits_for_its_end)
{
    Sim sim ({ 2, 1 });
    double ppq = 0.0;
    for (; ppq + kBlockPpq <= 4.0; ppq += kBlockPpq)
    {
        sim.block (ppq);
        CHECK (sim.recall.pending == -1); // the first bar: nothing asked yet
    }
    sim.block (ppq); // the block where the last bar begins
    CHECK (sim.recall.pending == 1 && near (sim.recall.atPpq, 8.0));
    CHECK (sim.song.lastAskedPart() == 1 && near (sim.song.lastAskedAt(), 8.0));
    CHECK (sim.bank.getActive() == 0);
}

TEST (casal_song_mode_other_requests_win_and_are_not_asked_over)
{
    // A ▼ (or Link, recall, Active Part) before the last bar: that part comes in and its count starts there.
    Sim user ({ 2, 1, 2 });
    user.block (0.0);
    user.recall.pending = 2;
    user.recall.atPpq = 4.0;
    user.play (kBlockPpq, 16.0 - kBlockPpq);
    CHECK (user.changes.size() >= 2);
    if (user.changes.size() >= 2)
    {
        CHECK (near (user.changes[0].first, 4.0) && user.changes[0].second == 2);
        CHECK (near (user.changes[1].first, 12.0) && user.changes[1].second == 0); // part 3 lasts 2 bars from bar 2
    }

    // A request that already waits when the last bar begins stays: Song mode does not replace it.
    Sim waiting ({ 2, 1, 2 });
    waiting.block (0.0);
    waiting.recall.pending = 2;
    waiting.recall.atPpq = 8.0;
    waiting.play (kBlockPpq, 9.0);
    CHECK (! waiting.changes.empty() && waiting.changes[0].second == 2 && near (waiting.changes[0].first, 8.0));

    // A part set at once from the message thread while playing starts its count at the bar line at or before.
    Sim atOnce ({ 4, 1, 1 });
    atOnce.play (0.0, 6.0);
    atOnce.bank.setActive (1); // as switchNow would
    atOnce.play (atOnce.next, 4.0);
    CHECK (! atOnce.changes.empty() && atOnce.changes.back().second == 2 && near (atOnce.changes.back().first, 8.0));
}

TEST (casal_song_mode_host_loop_shorter_than_the_part_never_advances_and_free_clock_does)
{
    // Host: every wrap of a 2-bar loop starts the count again, so a 4-bar part never reaches its last bar.
    Sim host ({ 4, 1 });
    double ppq = 0.0;
    for (int i = 0; i < 3000; ++i) // 3000 blocks = 64 quarter notes
    {
        host.block (ppq, true, true, 0.0, 8.0);
        ppq += kBlockPpq;
        if (ppq >= 8.0 - 1.0e-9)
            ppq -= 8.0;
    }
    CHECK (host.changes.empty() && host.bank.getActive() == 0);

    // A block that runs past the loop end sees the last bar begin and asks; the wrap takes the request back (it does not come in at once).
    Sim edge ({ 2, 1 });
    ppq = 0.0;
    for (int i = 0; i < 3000; ++i)
    {
        edge.block (ppq, true, true, 0.0, 4.0);
        ppq += kBlockPpq;
        if (ppq >= 4.0 - 1.0e-9)
            ppq -= 4.0;
    }
    CHECK (edge.changes.empty() && edge.bank.getActive() == 0);

    // Free: the clock runs on across the wraps, so the song advances on its own bar lines.
    Sim free ({ 4, 1 });
    free.clockMode = casal::ClockFree;
    ppq = 0.0;
    for (int i = 0; i < 3000; ++i) // 64 quarter notes of the engine's clock
    {
        free.block (ppq, true, true, 0.0, 8.0);
        ppq += kBlockPpq;
        if (ppq >= 8.0 - 1.0e-9)
            ppq -= 8.0;
    }
    CHECK (free.changes.size() >= 3);
    if (free.changes.size() >= 3)
    {
        CHECK (near (free.changes[0].first, 16.0) && free.changes[0].second == 1);
        CHECK (near (free.changes[1].first, 20.0) && free.changes[1].second == 0);
        CHECK (near (free.changes[2].first, 36.0) && free.changes[2].second == 1);
    }
}

TEST (casal_song_mode_a_jump_starts_the_count_again_and_a_stop_keeps_the_chosen_part)
{
    // A jump of the transport: the count starts at the bar line of the jump.
    Sim jump ({ 2, 2 });
    jump.play (0.0, 3.0);  // the first bar of part 1: nothing asked
    jump.play (40.0, 9.0); // locate to bar 11: the part counts 2 bars from there
    CHECK (jump.changes.size() == 1 && near (jump.changes[0].first, 48.0) && jump.changes[0].second == 1);

    // Stopped, nothing advances and the pending request goes; the start plays the chosen part (not the first).
    Sim stop ({ 1, 1, 1 });
    stop.play (0.0, 5.0); // part 2 came in at bar 2
    CHECK (stop.bank.getActive() == 1);
    for (int i = 0; i < 8; ++i)
        stop.block (0.0, false);
    CHECK (stop.bank.getActive() == 1 && stop.recall.pending == -1);
    stop.changes.clear();
    stop.play (0.0, 4.5);
    CHECK (! stop.changes.empty() && stop.changes[0].second == 2 && near (stop.changes[0].first, 4.0));
}

TEST (casal_song_mode_one_part_and_time_signature)
{
    Sim one ({ 1 });
    one.play (0.0, 16.0);
    CHECK (one.changes.empty() && one.recall.pending == -1); // a song of one part loops by itself

    Sim waltz ({ 2, 2 });
    waltz.beatsPerBar = 3.0; // 3/4: two bars are 6 quarter notes
    waltz.play (0.0, 13.0);
    CHECK (waltz.changes.size() == 2 && near (waltz.changes[0].first, 6.0) && near (waltz.changes[1].first, 12.0));
}

TEST (casal_song_mode_bars_travel_with_the_parts_and_in_the_song_file)
{
    casal::PatternBank bank;
    bank.setPartName (0, "Verse");
    bank.setPartName (1, "Chorus");
    bank.setPartBars (0, 8);
    bank.setPartBars (1, 4);
    auto b = bank.snapshot();
    CHECK (casal::duplicatePart (b, 0) && b.bars[0] == 8 && b.bars[1] == 8 && b.bars[2] == 4);
    CHECK (casal::movePart (b, 2, -1) && b.bars[1] == 4 && b.bars[2] == 8);
    CHECK (casal::deletePart (b, 0) && b.bars[0] == 4 && b.bars[1] == 8 && b.bars[2] == 0);
    CHECK (casal::addPart (b, 0) && b.bars[1] == 0 && b.bars[2] == 8);

    juce::String error;
    const auto text = casal::writeSongFile ({}, "Chords", false, bank.snapshot(), *casal::factoryLibrary(), {}, {});
    const auto read = casal::readSongFile (text, &error);
    CHECK (read.has_value());
    if (read)
    {
        CHECK (read->partBars[0] == 8 && read->partBars[1] == 4 && read->partBars[2] == 0);
        const auto inst = casal::instanceBank (*read, 0);
        CHECK (inst.bars[0] == 8 && inst.bars[1] == 4);
    }
    CHECK (text.contains ("\"bars\": 8") || text.contains ("\"bars\":8"));

    const auto song = [] (const juce::String& parts) { return R"({"format":"casal-song","version":1,"parts":)" + parts + R"(,"tracks":[{"name":"A","patterns":[{}]}]})"; };
    CHECK (casal::readSongFile (song (R"([{"name":"Verse"}])"), &error).has_value()); // without bars: natural length
    for (const char* bad : { R"([{"bars":0}])", R"([{"bars":65}])", R"([{"bars":2.5}])", R"([{"bars":"8"}])" })
        CHECK (! casal::readSongFile (song (bad), &error).has_value() && error.contains ("bars"));
}
