// Trado's presence in the Link bus, driven through the real processor. Own segment per run, removed at the end.
#include "PluginProcessor.h"
#include "PartRateBox.h"
#include "SongIo.h"
#include "SongLibrary.h"
#include "check.h"
#include "pazo_link.h"

#include "TestPlatform.h"

namespace
{
struct PresenceBench
{
    std::string name = "/pwltp." + std::to_string (static_cast<long> (testProcessId()));
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getNonexistentChildFile ("trado-presence", "");
    juce::File mailbox = dir.getChildFile ("link.json");
    linkbus::Bus reader;

    PresenceBench()
    {
        CHECK (dir.createDirectory());
        linkbus::unlinkSegment (name.c_str());
        reader.open (name.c_str(), linkbus::nowMs());
    }

    ~PresenceBench()
    {
        reader.close();
        linkbus::unlinkSegment (name.c_str());
        dir.deleteRecursively();
    }

    int slots() const
    {
        int n = 0;
        for (int i = 0; i < linkbus::kSlots; ++i)
            n += reader.ownerOf (i) != 0 ? 1 : 0;
        return n;
    }

    linkbus::Presence first() const
    {
        linkbus::Presence p {};
        for (int i = 0; i < linkbus::kSlots; ++i)
        {
            uint32_t seen = linkbus::kNeverSeen;
            if (reader.ownerOf (i) != 0 && reader.read (i, seen, p) == linkbus::ReadResult::changed)
                break;
        }
        return p;
    }
};

void ticks (TradoProcessor& processor, int n = 9) // enough for one editRev look
{
    for (int i = 0; i < n; ++i)
        processor.runLinkTimerStep();
}

constexpr int kRateParts = 5;
constexpr int kEighth = 1;
using RateParts = std::array<trado::live::PartContent, kRateParts>;

std::string rateSong (bool explicitRate)
{
    auto text = juce::String (R"({"schema":1,"type":"song","name":"Rate Test","parts":[)");
    for (int i = 0; i < kRateParts; ++i)
    {
        if (i != 0)
            text << ",";
        text << R"({"length":16,"groove":{"swing":)" << 55 + i
             << R"(,"humanize_velocity":)" << 2 + i << R"(,"humanize_timing_ms":)" << 3 + i
             << R"(,"accent_velocity":)" << 95 + i << R"(,"beat_emphasis":)" << 5 + i
             << R"(,"note_length":)" << 65 + i << R"(,"flam_ms":)" << 25 + i;
        if (explicitRate)
            text << R"(,"rate":"1/8")";
        text << R"(},"rows":[{"instrument":"kick","steps":"1010","vel":")" << 81 + i << R"( 64 92 70","clk":"0010"}]})";
    }
    return (text + "]}").toStdString();
}

bool loadRateSong (TradoProcessor& processor, const std::string& text)
{
    return trado::songio::readSong (processor.getPattern(), processor.getDrummerState(), text.data(), static_cast<int> (text.size()));
}

void checkRateParts (const trado::Pattern& pattern, const RateParts& expected)
{
    CHECK (pattern.getNumParts() == kRateParts);
    for (int i = 0; i < kRateParts; ++i)
        CHECK (expected[static_cast<std::size_t> (i)].sameAs (pattern, i));
}
} // namespace

TEST (trado_presence_follows_send_to_casal_and_leaves_with_the_instance)
{
    PresenceBench bench;
    {
        TradoProcessor processor;
        processor.getPattern().setSendToCasal (true);
        ticks (processor);
        CHECK (bench.slots() == 0); // no startLink (tools, snapshots): never in the bus

        processor.startLink (bench.mailbox, bench.name.c_str());
        processor.getDrummerState().song.name = "Neon Live";
        ticks (processor);
        CHECK (bench.slots() == 1);

        const auto p = bench.first();
        CHECK (p.kind == linkbus::Kind::trado);
        CHECK (p.idView() == processor.getLinkId());
        CHECK (p.songNameView() == "Neon Live");
        CHECK (p.trackView() == "Drums");
        CHECK (p.activePart == 0 && p.songMode == 0 && p.playing == 0);

        const auto listed = pazolink::list (bench.reader).json;
        CHECK (listed.find ("\"kind\":\"trado\"") != std::string::npos);
        CHECK (listed.find ("\"active_part\":1") != std::string::npos);

        processor.getPattern().setSendToCasal (false);
        ticks (processor);
        CHECK (bench.slots() == 0);

        processor.getPattern().setSendToCasal (true);
        ticks (processor);
        CHECK (bench.slots() == 1);
    }
    CHECK (bench.slots() == 0);
}

TEST (trado_presence_edit_rev_counts_edits_and_not_performance)
{
    PresenceBench bench;
    TradoProcessor processor;
    auto& pattern = processor.getPattern();
    pattern.setNumParts (2);
    pattern.setSendToCasal (true);
    processor.startLink (bench.mailbox, bench.name.c_str());
    ticks (processor);
    const auto start = bench.first().editRev;

    pattern.setSelectedPattern (1);
    pattern.setSongMode (true);
    pattern.setHostSync (! pattern.getHostSync());
    pattern.setMute (0, true);
    pattern.setSolo (1, true);
    ticks (processor);
    auto p = bench.first();
    CHECK (p.activePart == 1 && p.songMode == 1);
    CHECK (p.editRev == start);

    const bool was = pattern.get (0, 3);
    pattern.set (0, 3, ! was);
    ticks (processor);
    CHECK (bench.first().editRev == start + 1);

    pattern.set (0, 3, was); // an undo is a change too
    ticks (processor);
    CHECK (bench.first().editRev == start + 2);

    ticks (processor);
    CHECK (bench.first().editRev == start + 2);
}

TEST (trado_part_rate_survives_selection_and_save)
{
    juce::ScopedJuceInitialiser_GUI gui;
    TradoProcessor processor;
    auto& pattern = processor.getPattern();
    trado::ui::PartRateBox box (pattern);
    CHECK (loadRateSong (processor, rateSong (true)));

    RateParts expected;
    for (int i = 0; i < kRateParts; ++i)
    {
        processor.setSelectedPatternFromEditor (i);
        box.syncFromPattern();
        CHECK (box.getSelectedId() == kEighth + 1);
        auto& part = expected[static_cast<std::size_t> (i)];
        trado::live::PartContent::capture (pattern, i, part);
        CHECK (part.groove == (trado::groove::Settings { 55 + i, 2 + i, 3 + i, 95 + i, 5 + i, 65 + i, 25 + i, kEighth }));
        CHECK (pattern.getCellAt (i, 0, 0).on && pattern.getCellAt (i, 0, 0).velocity == 81 + i);
        box.setSelectedId (trado::rate::kDefault + 1, juce::sendNotificationSync);
        part.groove.patternRate = trado::rate::kDefault;
    }
    checkRateParts (pattern, expected);

    for (int i = 0; i < kRateParts; ++i)
    {
        processor.setSelectedPatternFromEditor (i);
        box.syncFromPattern();
        CHECK (box.getSelectedId() == trado::rate::kDefault + 1);
        trado::undo::Snapshot before;
        trado::undo::capture (pattern, i, before);
        box.setSelectedId (kEighth + 1); // The ComboBox uses async notification for a user choice.

        CHECK (trado::undo::diff (before, pattern, i).empty()); // Part groove edits are outside the cell/track undo history.
        const int other = (i + 1) % kRateParts;
        processor.setSelectedPatternFromEditor (other);
        box.syncFromPattern();
        CHECK (box.getSelectedId() == expected[static_cast<std::size_t> (other)].groove.patternRate + 1);
        processor.setSelectedPatternFromEditor (i);
        box.syncFromPattern();
        CHECK (box.getSelectedId() == kEighth + 1);
        expected[static_cast<std::size_t> (i)].groove.patternRate = kEighth;
        checkRateParts (pattern, expected);
    }

    const juce::TemporaryFile savedFile (".tradosong");
    const auto& saved = savedFile.getFile();
    CHECK (trado::songfile::saveSongToFile (pattern, processor.getDrummerState(), saved));
    TradoProcessor reloaded;
    CHECK (loadRateSong (reloaded, saved.loadFileAsString().toStdString()));
    checkRateParts (reloaded.getPattern(), expected);

    juce::MemoryBlock state;
    processor.getStateInformation (state);
    reloaded.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (reloaded.getPattern().getSelectedPattern() == kRateParts - 1);
    checkRateParts (reloaded.getPattern(), expected);

    // Load the same five parts over non-default rates, with the old file omitting only rate.
    CHECK (loadRateSong (reloaded, rateSong (false)));
    for (auto& part : expected)
        part.groove.patternRate = trado::rate::kDefault;
    checkRateParts (reloaded.getPattern(), expected);
}

TEST (trado_part_rate_live_pull_serializes_all_five_parts)
{
    juce::ScopedJuceInitialiser_GUI gui;
    PresenceBench bench;
    TradoProcessor processor;
    auto& pattern = processor.getPattern();
    CHECK (loadRateSong (processor, rateSong (true)));
    RateParts expected;
    for (int i = 0; i < kRateParts; ++i)
        trado::live::PartContent::capture (pattern, i, expected[static_cast<std::size_t> (i)]);

    pattern.setSendToCasal (true);
    processor.startLink (bench.mailbox, bench.name.c_str());
    ticks (processor);

    // Save nothing to disk. Pull must see the edited part's live rate and the four untouched rates.
    constexpr int edited = 1;
    processor.setSelectedPatternFromEditor (edited);
    trado::ui::PartRateBox box (pattern);
    box.setSelectedId (trado::rate::kDefault + 1);
    expected[edited].groove.patternRate = trado::rate::kDefault;
    processor.setSelectedPatternFromEditor (kRateParts - 1);
    box.syncFromPattern();

    CHECK (bench.reader.bump (linkbus::Generation::pull));
    ticks (processor);
    const auto snapshotFile = liveedit::snapshotFile (bench.dir.getChildFile ("live"), processor.getLinkId());
    const auto snapshot = juce::JSON::parse (snapshotFile.loadFileAsString());
    CHECK (snapshot["kind"].toString() == "trado");
    CHECK (static_cast<int> (snapshot["active_part"]) == kRateParts);
    CHECK (static_cast<juce::int64> (snapshot["gen"]) == static_cast<juce::int64> (bench.reader.generation (linkbus::Generation::pull)));
    const auto payload = snapshot["payload"];
    const auto parts = payload["parts"];
    CHECK (parts.size() == kRateParts);
    for (int i = 0; i < kRateParts; ++i)
        CHECK (parts[i]["groove"]["rate"].toString() == (i == edited ? "" : "1/8"));
    TradoProcessor reloaded;
    CHECK (loadRateSong (reloaded, juce::JSON::toString (payload).toStdString()));
    checkRateParts (reloaded.getPattern(), expected);
}
