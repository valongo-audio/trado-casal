#include "check.h"

#include "CasalHarmonyLink.h"

using namespace casal;
using namespace casal::link;

namespace
{
void note (PatternBank& bank, int part) { bank.slot (part).setStep (Gate, 0, 1); }

HarmonyMessage sent (const FieldMask& mask, const PatternBank& bank, const Library& lib)
{
    auto m = harmonyMessage (mask, bank, lib);
    m.from = "a";
    m.id = "a:1";
    m.song.factory = "pop-ballad";
    return m;
}
} // namespace

TEST (casal_harmony_link_sends_only_what_changed_in_parts_in_use)
{
    PatternBank bank;
    note (bank, 1);
    auto reference = commonOf (bank);
    CHECK (! changedFields (reference, commonOf (bank), false).any());

    bank.slot (1).setRoot (4);
    bank.slot (1).setSwing (60); // not shared
    auto mask = changedFields (reference, commonOf (bank), false);
    CHECK (mask.part[1] == KeyField && mask.part[0] == 0);
    takeFields (reference, commonOf (bank), mask);

    bank.slot (1).setChord (0, 5, 0);
    bank.setPartName (1, "Chorus");
    mask = changedFields (reference, commonOf (bank), false);
    CHECK (mask.part[1] == (NameField | ChordField));
    CHECK (changedFields (reference, commonOf (bank), true).part[1] == NameField); // own harmony: no chords
    takeFields (reference, commonOf (bank), mask);

    // A part not in use keeps its change waiting until it has a name or notes.
    bank.slot (7).setRoot (2);
    CHECK (! changedFields (reference, commonOf (bank), false).any());
    note (bank, 7);
    CHECK (changedFields (reference, commonOf (bank), false).part[7] == KeyField);

    // A name taken away travels even if the part is left unused.
    bank.setPartName (2, "Bridge");
    takeFields (reference, commonOf (bank), changedFields (reference, commonOf (bank), false));
    bank.setPartName (2, "");
    CHECK (changedFields (reference, commonOf (bank), false).part[2] == NameField);
}

TEST (casal_harmony_link_a_change_arrives_whole_and_leaves_the_rest_of_the_part)
{
    const auto lib = factoryLibrary();
    PatternBank a, b;
    auto reference = commonOf (a);
    a.setPartName (0, "Verse");
    a.slot (0).setRoot (4);
    a.slot (0).setMode (1);
    a.slot (0).setHarmonize (1);
    a.slot (0).setShape (lib->qualities.indexOf ("m7"));
    a.slot (0).setStepsPerChord (8);
    a.slot (0).setChordLength (3);
    a.slot (0).setChord (1, 5, 1 + lib->qualities.indexOf ("maj7"));
    a.slot (0).setChordSteps (2, 32);
    const auto mask = changedFields (reference, commonOf (a), false);
    const auto message = readHarmony (writeHarmony (sent (mask, a, *lib)));
    CHECK (message.has_value());
    if (! message)
        return;
    CHECK (message->parts.size() == 1 && message->qualities.isEmpty());

    b.slot (0).setSwing (63);
    b.slot (0).setStep (PitchA, 3, 9);
    const auto in = readIncoming (*message, lib, false);
    CHECK (in.has_value());
    if (! in)
        return;
    const auto changed = applyIncoming (b, *in);
    CHECK (changed.part[0] == (NameField | KeyField | ChordField));
    const auto got = b.slot (0).snapshot();
    CHECK (b.partName (0) == "Verse" && got.root == 4 && got.mode == 1);
    CHECK (chordOf (got) == chordOf (a.slot (0).snapshot()));
    CHECK (got.swing == 63 && got.steps[PitchA][3] == 9); // the track's own work stays
    CHECK (! applyIncoming (b, *in).any());                // the same again changes nothing

    // With own harmony the chords are not for this instance.
    PatternBank own;
    const auto skip = readIncoming (*message, lib, true);
    CHECK (skip && skip->mask.part[0] == (NameField | KeyField));
    CHECK (skip && applyIncoming (own, *skip).part[0] == (NameField | KeyField));
}

TEST (casal_harmony_link_a_custom_quality_travels_with_the_chord_that_uses_it)
{
    const auto factory = factoryLibrary();
    const auto custom = buildLibrary (R"({"qualities":[{"id":"quartal","name":"Quartal","suffix":"q","intervals":[0,5,10]}]})");
    CHECK (custom != nullptr);
    if (custom == nullptr)
        return;
    PatternBank a, b;
    const auto reference = commonOf (a);
    a.slot (0).setChord (0, 0, 1 + custom->qualities.indexOf ("quartal"));
    const auto message = readHarmony (writeHarmony (sent (changedFields (reference, commonOf (a), false), a, *custom)));
    CHECK (message && message->qualities.size() == 1);
    if (! message)
        return;
    const auto in = readIncoming (*message, factory, false);
    CHECK (in && in->library != factory);
    if (! in)
        return;
    const int at = in->library->qualities.indexOf ("quartal");
    CHECK (at == factory->qualities.size); // appended: no index moves
    applyIncoming (b, *in);
    CHECK (b.slot (0).snapshot().chordQuality[0] == 1 + at);
    CHECK (readIncoming (*message, in->library, false)->library == in->library); // known: the library stays

    auto unknown = *message;
    unknown.qualities.clear();
    CHECK (! readIncoming (unknown, factory, false).has_value()); // a chord it cannot name: nothing is applied
}

TEST (casal_harmony_link_rejects_bad_messages)
{
    const juce::String ok = R"({"id":"a:1","from":"a","song":{"path":"","factory":"x","name":""},"parts":[{"part":2,"key":{"root":"E","scale":"Major"}}]})";
    CHECK (readHarmony (ok).has_value());
    const auto rejects = [] (const juce::String& text) { CHECK (! readHarmony (text).has_value()); };
    rejects ("");
    rejects (ok.replace ("\"part\":2", "\"part\":32"));
    rejects (ok.replace ("\"root\":\"E\"", "\"root\":\"H\""));
    rejects (ok.replace ("\"scale\":\"Major\"", "\"scale\":\"Nope\""));
    rejects (ok.replace ("\"id\":\"a:1\"", "\"id\":\"b:1\""));
    rejects (ok.replace ("\"factory\":\"x\"", "\"factory\":\"\""));
    rejects (ok.replace ("\"key\":{\"root\":\"E\",\"scale\":\"Major\"}", "\"chord\":{\"cells\":[]}")); // a piece of a chord lane
    rejects (ok.replace ("\"parts\":[{\"part\":2,\"key\":{\"root\":\"E\",\"scale\":\"Major\"}}]", "\"parts\":[]"));
}
