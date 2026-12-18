#include "check.h"

#include "Parts.h"
#include "PatternState.h"
#include "Scheduler.h"
#include "SongIo.h"
#include "SongMode.h"

#include <cmath>
#include <memory>
#include <utility>
#include <vector>

// Song mode: block tests with the real Scheduler and its switch modes. 120 bpm @ 48 kHz, blocks of 512 samples.

using namespace trado;

namespace
{
constexpr double kSr = 48000.0, kBpm = 120.0;
constexpr int kBlock = 512;
constexpr double kBlockPpq = kBlock * kBpm / 60.0 / kSr;

bool near (double a, double b, double tolerance = 1.0e-6) { return std::abs (a - b) < tolerance; }

struct Rig
{
    Scheduler sched;
    Pattern pattern;
    EventList list;
    songmode::SongMode song;
    std::vector<std::pair<double, int>> changes; // where each part took over (nominal ppq) and which
    double beatsPerBar = 4.0;
    double next = 0.0;

    explicit Rig (std::initializer_list<int> bars)
    {
        sched.prepare (kSr);
        int slot = 0;
        for (int b : bars)
            pattern.setPartBarsAt (slot++, b);
        pattern.setNumParts (slot);
        pattern.setSongMode (true);
    }

    void block (double ppq, bool playing = true)
    {
        Transport t { playing, ppq, kBpm };
        t.beatsPerBar = beatsPerBar;
        const int before = sched.getPlayingSlot();
        song.beforeBlock (pattern, before, playing, ppq, playing ? kBlockPpq : 0.0, beatsPerBar);
        sched.process (pattern, t, kBlock, list);
        song.afterBlock (pattern, sched.getPlayingSlot(), sched.getSwitchPpq(), ppq, beatsPerBar);
        if (playing && sched.getPlayingSlot() != before)
            changes.emplace_back (sched.getSwitchPpq(), sched.getPlayingSlot());
    }

    void play (double from, double beats)
    {
        double ppq = from;
        for (; ppq < from + beats - 1.0e-9; ppq += kBlockPpq)
            block (ppq);
        next = ppq;
    }

    void loop (double loopEnd, int blocks)
    {
        double ppq = 0.0;
        for (int i = 0; i < blocks; ++i)
        {
            block (ppq);
            ppq += kBlockPpq;
            if (ppq >= loopEnd - 1.0e-9)
                ppq -= loopEnd;
        }
    }
};

std::unique_ptr<Rig> rig (std::initializer_list<int> bars) { return std::make_unique<Rig> (bars); }
} // namespace

TEST (songmode_bars_natural_length_and_next_part)
{
    auto p = std::make_unique<Pattern>(); // 16 steps at 1/16: one bar of 4/4
    CHECK (songmode::songBars (*p, 0) == 1);
    CHECK (p->setNumStepsAt (0, 64) && songmode::songBars (*p, 0) == 4 && songmode::songBars (*p, 0, 3.0) == 6);
    CHECK (p->setPartBarsAt (0, 8) && songmode::songBars (*p, 0) == 8);
    CHECK (! p->setPartBarsAt (0, 65) && ! p->setPartBarsAt (0, -1) && p->getPartBarsAt (0) == 8);
    CHECK (p->setPartBarsAt (0, 0) && songmode::songBars (*p, 0) == 4);
    CHECK (! p->getSongMode());
}

TEST (songmode_at_bar_advances_on_the_bar_lines_and_the_last_part_goes_back_to_the_first)
{
    auto r = rig ({ 2, 1, 2 });
    r->play (0.0, 32.0);
    CHECK (r->changes.size() == 4);
    if (r->changes.size() == 4)
    {
        CHECK (near (r->changes[0].first, 8.0) && r->changes[0].second == 1);
        CHECK (near (r->changes[1].first, 12.0) && r->changes[1].second == 2);
        CHECK (near (r->changes[2].first, 20.0) && r->changes[2].second == 0); // after the last part, the first
        CHECK (near (r->changes[3].first, 28.0) && r->changes[3].second == 1);
    }

    // The selection is made inside the last bar (the editor shows it waiting and the Link timer sends it with a bar of lead).
    auto w = rig ({ 2, 1 });
    w->play (0.0, 4.0);
    CHECK (w->pattern.getSelectedPattern() == 0);
    w->play (w->next, 0.1);
    CHECK (w->pattern.getSelectedPattern() == 1 && w->sched.getPlayingSlot() == 0);

    auto off = rig ({ 2, 1, 2 });
    off->pattern.setSongMode (false); // Loop: the part repeats
    off->play (0.0, 32.0);
    CHECK (off->changes.empty() && off->pattern.getSelectedPattern() == 0);
}

TEST (songmode_end_of_pattern_and_immediate_switch_modes)
{
    // End of pattern, a 1-bar pattern: the pattern end from inside the last bar is the end of the part.
    auto aligned = rig ({ 2, 1 });
    aligned->pattern.setSwitchMode (patswitch::kPatternEnd);
    aligned->play (0.0, 13.0);
    CHECK (aligned->changes.size() == 2 && near (aligned->changes[0].first, 8.0) && near (aligned->changes[1].first, 12.0));

    // End of pattern, a 3-beat pattern in a 2-bar part: the first pattern end from the bar line at the end (9, not 6).
    auto odd = rig ({ 2, 1 });
    odd->pattern.setSwitchMode (patswitch::kPatternEnd);
    odd->pattern.setNumStepsAt (0, 12);
    odd->play (0.0, 10.0);
    CHECK (! odd->changes.empty() && near (odd->changes[0].first, 9.0) && odd->changes[0].second == 1);

    // Immediate: asked at the bar line at the end, it comes in at the start of that block.
    auto now = rig ({ 2, 1 });
    now->pattern.setSwitchMode (patswitch::kImmediate);
    now->play (0.0, 9.0);
    CHECK (! now->changes.empty() && now->changes[0].second == 1 && now->changes[0].first >= 8.0 - 1.0e-9
           && now->changes[0].first < 8.0 + kBlockPpq);
}

TEST (songmode_other_selections_win_and_a_part_counts_from_where_it_came_in)
{
    auto r = rig ({ 2, 1, 2 });
    r->block (0.0);
    r->pattern.setSelectedPattern (2); // ▼, the bar, a MIDI part note or Active Part
    r->play (kBlockPpq, 16.0);
    CHECK (r->changes.size() >= 2);
    if (r->changes.size() >= 2)
    {
        CHECK (near (r->changes[0].first, 4.0) && r->changes[0].second == 2);
        CHECK (near (r->changes[1].first, 12.0) && r->changes[1].second == 0);
    }

    // A selection already pending when the last bar begins is not replaced.
    auto pending = rig ({ 1, 1, 1 });
    pending->play (0.0, 2.0);
    pending->pattern.setSwitchMode (patswitch::kPatternEnd);
    pending->pattern.setNumStepsAt (0, 64); // the pattern ends at 16: the selection waits past the end of the part
    pending->pattern.setSelectedPattern (2);
    pending->play (pending->next, 6.0);
    CHECK (pending->pattern.getSelectedPattern() == 2 && pending->changes.empty());
}

TEST (songmode_host_loop_shorter_than_the_part_never_advances_and_a_jump_starts_the_count_again)
{
    // A 2-bar part in a 1-bar host loop: the block past the loop end selects the next part, and the wrap takes it back.
    auto loop = rig ({ 2, 1 });
    loop->loop (4.0, 3000);
    CHECK (loop->changes.empty() && loop->pattern.getSelectedPattern() == 0);

    auto jump = rig ({ 2, 2 });
    jump->play (0.0, 3.0);
    jump->play (40.0, 9.0); // locate to bar 11: two bars from there
    CHECK (jump->changes.size() == 1 && near (jump->changes[0].first, 48.0) && jump->changes[0].second == 1);
}

TEST (songmode_stopped_nothing_advances_and_the_start_plays_the_chosen_part)
{
    auto r = rig ({ 1, 1, 1 });
    r->play (0.0, 5.0); // part 2 came in at bar 2, and part 3 is selected for bar 3
    CHECK (r->sched.getPlayingSlot() == 1);
    for (int i = 0; i < 4; ++i)
        r->block (0.0, false);
    const int chosen = r->pattern.getSelectedPattern();
    CHECK (chosen == 1); // the stop took back the part Song mode had selected for bar 3
    r->changes.clear();
    r->play (0.0, 0.5);
    CHECK (r->sched.getPlayingSlot() == chosen); // the chosen part, not the first

    auto waltz = rig ({ 2, 2 });
    waltz->beatsPerBar = 3.0;
    waltz->pattern.setNumStepsAt (0, 12);
    waltz->pattern.setNumStepsAt (1, 12);
    waltz->play (0.0, 13.0);
    CHECK (waltz->changes.size() == 2 && near (waltz->changes[0].first, 6.0) && near (waltz->changes[1].first, 12.0));
}

TEST (songmode_bars_travel_with_the_parts_in_the_state_and_in_the_song)
{
    auto p = std::make_unique<Pattern>();
    drummer::DrummerState d;
    const auto stacks = std::make_unique<undo::SectionStacks>();
    p->setNumParts (3);
    p->setPartBarsAt (0, 8);
    p->setPartBarsAt (1, 4);
    CHECK (parts::duplicate (*p, d, *stacks, 0) == 1 && p->getPartBarsAt (1) == 8 && p->getPartBarsAt (2) == 4);
    CHECK (parts::move (*p, d, *stacks, 2, -1) == 1 && p->getPartBarsAt (1) == 4 && p->getPartBarsAt (2) == 8);
    CHECK (parts::remove (*p, d, *stacks, 0) && p->getPartBarsAt (0) == 4 && p->getPartBarsAt (1) == 8 && p->getPartBarsAt (3) == 0);
    CHECK (parts::insertBlankAfter (*p, d, *stacks, 0) == 1 && p->getPartBarsAt (1) == 0 && p->getPartBarsAt (2) == 8);

    // The project state (v2): Song mode and the bars come back; a bad list rejects it whole.
    p->setSongMode (true);
    juce::MemoryBlock block;
    state::write (*p, d, block);
    CHECK (block.toString().contains ("songMode=\"1\"") && block.toString().contains ("bars=\"4,0,8\""));
    auto q = std::make_unique<Pattern>();
    drummer::DrummerState qd;
    CHECK (state::read (*q, qd, block.getData(), static_cast<int> (block.getSize())));
    CHECK (q->getSongMode() && q->getPartBarsAt (0) == 4 && q->getPartBarsAt (1) == 0 && q->getPartBarsAt (2) == 8 && q->getPartBarsAt (3) == 0);
    for (const char* bad : { "bars=\"65\"", "bars=\"x\"", "bars=\"\"", "bars=\"4,-1\"", "songMode=\"2\"" })
    {
        const juce::String text = juce::String ("<TRADO version=\"1\" ") + bad + "><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>";
        CHECK (! state::read (*q, qd, text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8())));
        CHECK (q->getSongMode() && q->getPartBarsAt (2) == 8);
    }

    // A state without `songMode` and `bars` loads as Loop with every part at its natural length.
    const juce::String v1 ("<TRADO version=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>");
    CHECK (state::read (*q, qd, v1.toRawUTF8(), static_cast<int> (v1.getNumBytesAsUTF8())));
    CHECK (! q->getSongMode() && q->getPartBarsAt (0) == 0 && q->getPartBarsAt (2) == 0);

    // The song: `bars` only on the parts that have them; reading it back puts them on the parts.
    juce::MemoryBlock song;
    songio::writeSong (*p, d, song);
    CHECK (song.toString().contains ("\"bars\": 4") && song.toString().contains ("\"bars\": 8"));
    auto s = std::make_unique<Pattern>();
    drummer::DrummerState sd;
    CHECK (songio::readSong (*s, sd, song.getData(), static_cast<int> (song.getSize())));
    CHECK (s->getPartBarsAt (0) == 4 && s->getPartBarsAt (1) == 0 && s->getPartBarsAt (2) == 8 && ! s->getSongMode()); // Song mode is the instance's

    for (const char* bad : { "\"bars\": 0", "\"bars\": 65", "\"bars\": 2.5", "\"bars\": \"8\"" })
    {
        auto text = song.toString().replaceFirstOccurrenceOf ("\"bars\": 4", bad).toStdString();
        const auto r = songfile::parseAndValidate (text);
        CHECK (r.report.numErrors() > 0);
    }
}

TEST (songmode_send_to_casal_is_saved_and_a_state_without_it_opens_with_it_on)
{
    auto p = std::make_unique<Pattern>();
    drummer::DrummerState d;
    CHECK (p->getSendToCasal()); // a new instance sends, as before the switch existed

    p->setSendToCasal (false);
    juce::MemoryBlock block;
    state::write (*p, d, block);
    CHECK (block.toString().contains ("linkSend=\"0\"") && block.toString().startsWith ("<TRADO version=\"1\""));
    auto q = std::make_unique<Pattern>();
    drummer::DrummerState qd;
    CHECK (state::read (*q, qd, block.getData(), static_cast<int> (block.getSize())) && ! q->getSendToCasal());
    p->setSendToCasal (true);
    state::write (*p, d, block);
    CHECK (state::read (*q, qd, block.getData(), static_cast<int> (block.getSize())) && q->getSendToCasal());

    // A state without `linkSend` opens with Send to Casal on, even over an instance that had it off; a version other than 1 is refused.
    q->setSendToCasal (false);
    const juce::String v1 ("<TRADO version=\"1\" songMode=\"1\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>");
    CHECK (state::read (*q, qd, v1.toRawUTF8(), static_cast<int> (v1.getNumBytesAsUTF8())));
    CHECK (q->getSendToCasal() && q->getSongMode());
    const juce::String v2 ("<TRADO version=\"2\" songMode=\"0\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>");
    CHECK (! state::read (*q, qd, v2.toRawUTF8(), static_cast<int> (v2.getNumBytesAsUTF8())) && q->getSongMode());

    // A value that is not 0 or 1 rejects the whole state and leaves the instance as it was.
    q->setSendToCasal (false);
    const juce::String bad ("<TRADO version=\"1\" linkSend=\"2\"><ROW id=\"36\" note=\"36\" steps=\"1\"/></TRADO>");
    CHECK (! state::read (*q, qd, bad.toRawUTF8(), static_cast<int> (bad.getNumBytesAsUTF8())));
    CHECK (! q->getSendToCasal());

    // The song file does not carry it: it is the instance's.
    p->setSendToCasal (false);
    juce::MemoryBlock song;
    songio::writeSong (*p, d, song);
    auto s = std::make_unique<Pattern>();
    drummer::DrummerState sd;
    CHECK (songio::readSong (*s, sd, song.getData(), static_cast<int> (song.getSize())) && s->getSendToCasal());
}
