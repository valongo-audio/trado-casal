#include "check.h"
#include "LinkMailbox.h"
#include "TradoLink.h"

#include <cmath>
#include "TestPlatform.h"

TEST (link_mailbox_trado_and_casal_messages_round_trip_and_validate)
{
    using namespace linkbox;

    // Trado message (part-only, no song).
    Message tradoMsg;
    tradoMsg.from = "trado-1";
    tradoMsg.id = "trado-1:7";
    tradoMsg.source = Source::trado;
    tradoMsg.part = 4;
    tradoMsg.atPpq = 32.0;

    const auto parsedTrado = readMessage (writeMessage (tradoMsg));
    CHECK (parsedTrado.has_value());
    if (parsedTrado)
    {
        CHECK (parsedTrado->source == Source::trado);
        CHECK (parsedTrado->id == "trado-1:7");
        CHECK (parsedTrado->from == "trado-1");
        CHECK (parsedTrado->part == 4);
        CHECK (parsedTrado->atPpq && std::abs (*parsedTrado->atPpq - 32.0) < 1e-9);
        CHECK (parsedTrado->song.path.empty() && parsedTrado->song.factory.empty());
    }

    // Trado stopped message (atPpq = null).
    tradoMsg.id = "trado-1:8";
    tradoMsg.atPpq = std::nullopt;
    const auto parsedStopped = readMessage (writeMessage (tradoMsg));
    CHECK (parsedStopped.has_value() && parsedStopped->source == Source::trado && ! parsedStopped->atPpq);

    // Casal message (with song).
    Message casalMsg;
    casalMsg.from = "casal-a";
    casalMsg.id = "casal-a:1";
    casalMsg.source = Source::casal;
    casalMsg.song = { "/Songs/demo.casalsong", "", "Demo" };
    casalMsg.part = 2;
    casalMsg.atPpq = 16.0;
    const auto parsedCasal = readMessage (writeMessage (casalMsg));
    CHECK (parsedCasal.has_value() && parsedCasal->source == Source::casal && parsedCasal->song.path == "/Songs/demo.casalsong");

    // Validation rejects bad source, Trado with song, Casal without a song object, out-of-range parts, bad atPpq.
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"other","part":0,"atPpq":null})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":1,"part":0,"atPpq":null})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"trado","song":{"path":"/a","factory":"","name":""},"part":0,"atPpq":null})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"casal","part":0,"atPpq":null})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"trado","part":32,"atPpq":null})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"trado","part":-1,"atPpq":null})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"trado","part":0,"atPpq":-1.0})").has_value());
    CHECK (! readMessage (R"({"id":"t:1","from":"t","source":"trado","part":0})").has_value());
}

TEST (trado_link_receives_casal_only_once_and_does_not_echo)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trado-link-follow-" + juce::Uuid().toString());
    const auto box = dir.getChildFile ("link.json");
    char name[linkbus::kMaxSegmentName + 1] {};
    CHECK (linkbus::segmentName (name, "/pwlf.", (uint32_t) testProcessId()));
    linkbus::unlinkSegment (name);
    linkbus::Bus sender;
    CHECK (sender.open (name, linkbus::nowMs()) == linkbus::OpenState::ready);
    linkbox::Message m;
    m.from = "casal"; m.id = "casal:1"; m.part = 1; m.atPpq = 8.0;
    CHECK (linkbox::writeMailbox (box, m));
    trado::link::LinkPublisher follower;
    follower.start (box, 0, "trado", name);
    CHECK (! follower.receiveCasal()); // a new instance does not follow stale messages
    m.id = "casal:2"; m.part = 0;
    CHECK (linkbox::writeMailbox (box, m));
    CHECK (sender.announce (linkbus::Generation::mailbox, linkbus::nowMs()));
    const auto incoming = follower.receiveCasal();
    CHECK (incoming && incoming->part == 0 && incoming->atPpq && *incoming->atPpq == 8.0);
    follower.syncObserved (0);
    CHECK (! follower.publishIfChanged (0, true, trado::patswitch::kImmediate, 2.0, 4.0, 16, trado::rate::kDefault));
    CHECK (linkbox::readMailbox (box)->id == "casal:2");
    CHECK (! follower.receiveCasal());
    m.id = "casal:3"; m.song.path = "/new-song";
    CHECK (linkbox::writeMailbox (box, m));
    CHECK (sender.announce (linkbus::Generation::mailbox, linkbus::nowMs()));
    CHECK (! follower.receiveCasal()); // loading a song is not a request to move Trado
    sender.close();
    linkbus::unlinkSegment (name);
    dir.deleteRecursively();
}

TEST (link_mailbox_bar_line_math_and_atomic_file_io)
{
    using namespace linkbox;

    CHECK (std::abs (barLineAtOrAfter (0.0, 4.0) - 0.0) < 1e-9);
    CHECK (std::abs (barLineAtOrAfter (4.0, 4.0) - 4.0) < 1e-9);
    CHECK (std::abs (barLineAtOrAfter (4.01, 4.0) - 8.0) < 1e-9);
    CHECK (std::abs (barLineAtOrAfter (3.0, 3.0) - 3.0) < 1e-9);
    CHECK (std::abs (barLineAhead (3.0, 120.0, 4.0) - 4.0) < 1e-9);
    CHECK (std::abs (barLineAhead (3.6, 120.0, 4.0) - 8.0) < 1e-9);

    const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("trado-link-mailbox-test-" + juce::Uuid().toString());
    const auto box = tempDir.getChildFile ("link.json");
    CHECK (! readMailbox (box).has_value());

    Message m;
    m.from = "trado-test";
    m.id = "trado-test:1";
    m.source = Source::trado;
    m.part = 3;
    m.atPpq = 12.0;
    CHECK (writeMailbox (box, m));
    const auto back = readMailbox (box);
    CHECK (back.has_value() && back->source == Source::trado && back->part == 3 && back->atPpq && std::abs (*back->atPpq - 12.0) < 1e-9);
    CHECK (! (stampOf (box) == Stamp {}));

    tempDir.deleteRecursively();
}

TEST (trado_link_publisher_boundaries_suppression_and_changes)
{
    using namespace trado::link;

    // Boundary calculation matches Scheduler::process across Bar, End of pattern, and Immediate.
    {
        const auto barMid = switchBoundaryPpq (trado::patswitch::kBar, 5.25, 4.0, 16, trado::rate::kDefault);
        CHECK (barMid && std::abs (*barMid - 8.0) < 1e-9);
        const auto barExact = switchBoundaryPpq (trado::patswitch::kBar, 8.0, 4.0, 16, trado::rate::kDefault);
        CHECK (barExact && std::abs (*barExact - 8.0) < 1e-9);

        // End of pattern: 32 1/16 steps = 8 beats (2 bars); at ppq 5.0 -> boundary 8.0; at ppq 9.0 -> boundary 16.0.
        const auto pat1 = switchBoundaryPpq (trado::patswitch::kPatternEnd, 5.0, 4.0, 32, trado::rate::kDefault);
        CHECK (pat1 && std::abs (*pat1 - 8.0) < 1e-9);
        const auto pat2 = switchBoundaryPpq (trado::patswitch::kPatternEnd, 9.0, 4.0, 32, trado::rate::kDefault);
        CHECK (pat2 && std::abs (*pat2 - 16.0) < 1e-9);

        // Immediate -> nullopt (Casal switches immediately too).
        const auto imm = switchBoundaryPpq (trado::patswitch::kImmediate, 5.25, 4.0, 16, trado::rate::kDefault);
        CHECK (! imm.has_value());
    }

    const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("trado-link-pub-test-" + juce::Uuid().toString());
    const auto box = tempDir.getChildFile ("link.json");

    LinkPublisher pub;
    // Inactive publisher never writes.
    CHECK (! pub.publishIfChanged (2, false, trado::patswitch::kBar, 0.0, 4.0, 16, trado::rate::kDefault));
    CHECK (! box.existsAsFile());

    // Starting records current part without broadcasting.
    pub.start (box, 0, "trado-inst");
    CHECK (pub.isActive() && pub.lastPart() == 0);
    CHECK (! box.existsAsFile());

    // Same part does not publish.
    CHECK (! pub.publishIfChanged (0, true, trado::patswitch::kBar, 2.0, 4.0, 16, trado::rate::kDefault));
    CHECK (! box.existsAsFile());

    // Changing part while stopped -> publishes source=trado, atPpq=nullopt.
    CHECK (pub.publishIfChanged (2, false, trado::patswitch::kBar, 2.0, 4.0, 16, trado::rate::kDefault));
    auto msg = linkbox::readMailbox (box);
    CHECK (msg.has_value() && msg->source == linkbox::Source::trado && msg->id == "trado-inst:1"
           && msg->part == 2 && ! msg->atPpq.has_value());

    // Changing part while playing (At bar) -> publishes exact bar boundary.
    CHECK (pub.publishIfChanged (4, true, trado::patswitch::kBar, 13.5, 4.0, 16, trado::rate::kDefault));
    msg = linkbox::readMailbox (box);
    CHECK (msg.has_value() && msg->source == linkbox::Source::trado && msg->id == "trado-inst:2"
           && msg->part == 4 && msg->atPpq && std::abs (*msg->atPpq - 16.0) < 1e-9);

    // State load / structural part edit calls syncObserved() -> no mailbox write on the new slot.
    pub.syncObserved (0);
    CHECK (! pub.publishIfChanged (0, true, trado::patswitch::kBar, 18.0, 4.0, 16, trado::rate::kDefault));
    msg = linkbox::readMailbox (box);
    CHECK (msg.has_value() && msg->id == "trado-inst:2" && msg->part == 4); // mailbox untouched

    // Next real part change (e.g. via Active Part automation or MIDI) publishes again.
    CHECK (pub.publishIfChanged (1, true, trado::patswitch::kPatternEnd, 17.0, 4.0, 32, trado::rate::kDefault));
    msg = linkbox::readMailbox (box);
    CHECK (msg.has_value() && msg->id == "trado-inst:3" && msg->part == 1
           && msg->atPpq && std::abs (*msg->atPpq - 24.0) < 1e-9);

    tempDir.deleteRecursively();
}

TEST (trado_link_publisher_announces_each_write_on_the_bus)
{
    using namespace trado::link;

    char name[linkbus::kMaxSegmentName + 1] {};
    CHECK (linkbus::segmentName (name, "/pwltp.", (uint32_t) testProcessId()));
    linkbus::unlinkSegment (name);
    linkbus::Bus reader;
    CHECK (reader.open (name, linkbus::nowMs()) == linkbus::OpenState::ready);

    const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("trado-link-bus-test-" + juce::Uuid().toString());
    const auto box = tempDir.getChildFile ("link.json");

    LinkPublisher pub;
    pub.start (box, 0, "trado-inst", name);
    const auto g0 = reader.generation (linkbus::Generation::mailbox);

    // Nothing written, nothing announced; the harmony counter is never Trado's.
    CHECK (! pub.publishIfChanged (0, false, trado::patswitch::kBar, 0.0, 4.0, 16, trado::rate::kDefault));
    CHECK (reader.generation (linkbus::Generation::mailbox) == g0);

    // Each real change: the file first, then one bump.
    CHECK (pub.publishIfChanged (2, false, trado::patswitch::kBar, 0.0, 4.0, 16, trado::rate::kDefault));
    CHECK (reader.generation (linkbus::Generation::mailbox) == g0 + 1);
    CHECK (linkbox::readMailbox (box).has_value());
    CHECK (pub.publishIfChanged (3, true, trado::patswitch::kBar, 1.0, 4.0, 16, trado::rate::kDefault));
    CHECK (reader.generation (linkbus::Generation::mailbox) == g0 + 2);
    CHECK (reader.generation (linkbus::Generation::harmony) == 0);

    // Trado takes no slot and shows no presence.
    for (int i = 0; i < linkbus::kSlots; ++i)
        CHECK (reader.ownerOf (i) == 0);

    // Send to Casal off: the change is seen but nothing is written or announced; turning it on again sends no stale jump.
    pub.setSending (false);
    CHECK (! pub.publishIfChanged (5, true, trado::patswitch::kBar, 2.0, 4.0, 16, trado::rate::kDefault));
    CHECK (pub.lastPart() == 5 && reader.generation (linkbus::Generation::mailbox) == g0 + 2);
    CHECK (linkbox::readMailbox (box)->part == 3);
    pub.setSending (true);
    CHECK (! pub.publishIfChanged (5, true, trado::patswitch::kBar, 2.0, 4.0, 16, trado::rate::kDefault));
    CHECK (pub.publishIfChanged (6, true, trado::patswitch::kBar, 3.0, 4.0, 16, trado::rate::kDefault));
    CHECK (reader.generation (linkbus::Generation::mailbox) == g0 + 3);

    // A segment name that cannot exist leaves the publisher without a bus: it still writes the file.
    LinkPublisher noBus;
    noBus.start (box, 0, "trado-2", "/this-segment-name-is-far-too-long-for-macos");
    CHECK (noBus.publishIfChanged (1, false, trado::patswitch::kBar, 0.0, 4.0, 16, trado::rate::kDefault));
    const auto m = linkbox::readMailbox (box);
    CHECK (m.has_value() && m->id == "trado-2:1" && m->part == 1);
    CHECK (reader.generation (linkbus::Generation::mailbox) == g0 + 3);

    reader.close();
    linkbus::unlinkSegment (name);
    tempDir.deleteRecursively();
}
