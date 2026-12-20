#include "check.h"

#include "CasalCcNames.h"
#include "CasalState.h"
#include "CasalSynthProfiles.h"
#include "CasalUndo.h"

// Synth profiles as data: the factory file, the reader and validator, the user folder, what choosing one does and the saved state.
namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("casal-synths", "");
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
    void write (const juce::String& name, const juce::String& text) const { dir.getChildFile (name).replaceWithText (text); }
};

// A valid profile text for the file `id`.json, with one piece replaced by a variant to break.
juce::String profileText (const juce::String& id, const juce::String& bend = "2", const juce::String& slide = "\"pitch-bend\"",
                          const juce::String& ccs = R"([{ "cc": 1, "name": "Brightness", "neutral": 0 }])", const juce::String& extra = {})
{
    return "{ \"id\": \"" + id + "\", \"name\": \"" + id + " synth\", \"bendRange\": " + bend + ", \"slideMode\": " + slide
         + ", \"defaultCc\": " + ccs + extra + " }";
}

bool accepts (const juce::String& text, const juce::String& fileId, juce::String* why = nullptr)
{
    return casal::synth::parseProfile (juce::JSON::parse (text), fileId, why).has_value();
}

const casal::synth::Discard* find (const casal::synth::Table& t, const juce::String& file)
{
    for (const auto& d : t.discarded)
        if (d.file == file)
            return &d;
    return nullptr;
}
} // namespace

TEST (casal_synth_profiles_the_factory_vital_profile_is_the_contract)
{
    const auto t = casal::synth::factoryTable();
    CHECK (t.discarded.empty());
    const auto* vital = t.find ("vital");
    CHECK (vital != nullptr);
    if (vital == nullptr)
        return;
    CHECK (vital->name == "Vital" && vital->bendRange == 2 && vital->slideMode == 0 && vital->rank == 1 && ! vital->user);
    CHECK (vital->cc.size() == 2);
    if (vital->cc.size() == 2)
    {
        CHECK ((vital->cc[0] == casal::synth::CcInfo { 1, "Brightness", 0 }));
        CHECK ((vital->cc[1] == casal::synth::CcInfo { 74, "Space", 0 }));
    }
    CHECK (casal::synth::findCc (*vital, 74) != nullptr && casal::synth::findCc (*vital, 11) == nullptr);
}

TEST (casal_synth_profiles_the_factory_surge_xt_profile_is_the_contract)
{
    const auto t = casal::synth::factoryTable();
    CHECK (t.discarded.empty());
    const auto* surge = t.find ("surge-xt");
    CHECK (surge != nullptr);
    if (surge == nullptr)
        return;
    CHECK (surge->name == "Surge XT" && surge->bendRange == 2 && surge->slideMode == 0 && surge->rank == 2 && ! surge->user);
    CHECK (surge->cc.size() == 2);
    if (surge->cc.size() == 2)
    {
        CHECK ((surge->cc[0] == casal::synth::CcInfo { 1, "Intensity", 0 }));
        CHECK ((surge->cc[1] == casal::synth::CcInfo { 74, "Character", 0 }));
    }
    CHECK (casal::synth::findCc (*surge, 74) != nullptr && casal::synth::findCc (*surge, 11) == nullptr);
}

TEST (casal_synth_profiles_the_factory_arturia_profile_names_the_default_controllers)
{
    const auto& t = casal::synth::factoryTable();
    const auto* arturia = t.find ("arturia");
    CHECK (arturia != nullptr);
    if (arturia == nullptr)
        return;
    CHECK (arturia->name == "Arturia" && arturia->bendRange == 2 && arturia->slideMode == 0 && arturia->rank == 3 && ! arturia->user);
    CHECK (arturia->cc.size() == 3);
    if (arturia->cc.size() == 3)
    {
        CHECK ((arturia->cc[0] == casal::synth::CcInfo { 74, "Brightness", 64 }));
        CHECK ((arturia->cc[1] == casal::synth::CcInfo { 71, "Timbre", 64 }));
        CHECK ((arturia->cc[2] == casal::synth::CcInfo { 77, "Movement", 64 }));
    }
}

TEST (casal_synth_profiles_the_validator_rejects_what_the_schema_does_not_allow)
{
    CHECK (accepts (profileText ("a1-b"), "a1-b"));
    CHECK (accepts (profileText ("a", "24", "\"portamento\"", "[]", ", \"rank\": 7"), "a"));
    CHECK (accepts (profileText ("a", "2.0", "\"pitch-bend\"", R"([{"cc":1.0,"name":"x","neutral":0.0}])", ", \"rank\": 2147483647.0"), "a"));
    CHECK (accepts (profileText ("a", "1", "\"pitch-bend\"", R"([{"cc":0,"name":"x","neutral":127},{"cc":127,"name":"y","neutral":0},{"cc":5,"name":"z","neutral":1}])"), "a"));

    juce::String why;
    CHECK (! accepts (profileText ("a"), "b", &why) && why.contains ("file name"));                    // the id is the file name
    CHECK (! accepts (profileText ("A"), "A") && ! accepts (profileText ("a b"), "a b") && ! accepts (profileText (""), ""));
    CHECK (! accepts (profileText (juce::String::repeatedString ("a", 33)), juce::String::repeatedString ("a", 33)));
    CHECK (! accepts (profileText ("a", "0"), "a") && ! accepts (profileText ("a", "25"), "a"));       // bendRange 1..24
    CHECK (! accepts (profileText ("a", "2.5"), "a") && ! accepts (profileText ("a", "\"2\""), "a"));  // a whole number
    CHECK (! accepts (profileText ("a", "4294967298"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitchBend\""), "a", &why) && why.contains ("slideMode")); // the song's names
    CHECK (! accepts (profileText ("a", "2", "1"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", "[]", ", \"colour\": 1"), "a", &why) && why.contains ("colour")); // no other key
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", "[]", ", \"rank\": \"1\""), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", "[]", ", \"rank\": 2147483648"), "a"));
    CHECK (! accepts (R"({ "id": "a", "name": "A", "bendRange": 2, "slideMode": "pitch-bend" })", "a"));                     // defaultCc is required
    CHECK (! accepts (R"({ "id": "a", "bendRange": 2, "slideMode": "pitch-bend", "defaultCc": [] })", "a"));                 // so is name
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":1,"name":"a","neutral":0},{"cc":2,"name":"b","neutral":0},{"cc":3,"name":"c","neutral":0},{"cc":4,"name":"d","neutral":0}])"), "a")); // up to 3
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":1,"name":"a","neutral":0},{"cc":1,"name":"b","neutral":0}])"), "a", &why) && why.contains ("twice"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":128,"name":"a","neutral":0}])"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":4294967297,"name":"a","neutral":0}])"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":1,"name":"a","neutral":128}])"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":1,"name":"","neutral":0}])"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", "[{\"cc\":1,\"name\":\"" + juce::String::repeatedString ("n", 25) + "\",\"neutral\":0}]"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":1,"name":"a"}])"), "a"));
    CHECK (! accepts (profileText ("a", "2", "\"pitch-bend\"", R"([{"cc":1,"name":"a","neutral":0,"x":1}])"), "a"));
}

TEST (casal_synth_profiles_read_explicit_and_unversioned_v1)
{
    auto legacy = juce::JSON::parse (profileText ("a"));
    const auto oldProfile = casal::synth::parseProfile (legacy, "a");
    legacy.getDynamicObject()->setProperty ("schema", 1);
    const auto explicitProfile = casal::synth::parseProfile (legacy, "a");
    CHECK (oldProfile && explicitProfile && oldProfile->bendRange == explicitProfile->bendRange
           && oldProfile->slideMode == explicitProfile->slideMode && oldProfile->cc == explicitProfile->cc);

    for (const auto* invalid : { "0", "2", "1.5", "\"1\"", "true", "null" })
    {
        const auto text = profileText ("a", "2", "\"pitch-bend\"", "[]", ", \"schema\": " + juce::String (invalid));
        juce::String why;
        CHECK (! accepts (text, "a", &why) && why.contains ("schema"));
    }
}

TEST (casal_synth_profiles_the_user_folder_adds_replaces_and_discards_with_a_reason)
{
    // No folder: only the factory ones.
    const auto none = casal::synth::loadTable (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("casal-no-such-synths"));
    CHECK (none.profiles.size() == casal::synth::factoryTable().profiles.size() && none.discarded.empty());

    TempDir t;
    t.write ("lead-synth.json", profileText ("lead-synth", "12", "\"portamento\"", R"([{"cc":11,"name":"Expression","neutral":127}])"));
    t.write ("vital.json", profileText ("vital", "7"));              // replaces the factory one
    t.write ("broken.json", "{ not json");
    t.write ("wrong-id.json", profileText ("other"));
    t.write ("bad-bend.json", profileText ("bad-bend", "99"));
    t.write ("notes.txt", "ignored");
    const auto table = casal::synth::loadTable (t.dir);

    const auto* mine = table.find ("lead-synth");
    CHECK (mine != nullptr && mine->user && mine->bendRange == 12 && mine->slideMode == 1);
    CHECK (mine != nullptr && mine->cc.size() == 1 && mine->cc[0].neutral == 127);
    const auto* vital = table.find ("vital");
    CHECK (vital != nullptr && vital->user && vital->bendRange == 7 && vital->name == "vital synth");
    CHECK (table.profiles.size() == casal::synth::factoryTable().profiles.size() + 1); // factory (vital replaced) + lead-synth
    CHECK (find (table, "broken.json") != nullptr && find (table, "broken.json")->reason.contains ("JSON"));
    CHECK (find (table, "wrong-id.json") != nullptr && find (table, "wrong-id.json")->reason.contains ("file name"));
    CHECK (find (table, "bad-bend.json") != nullptr && find (table, "bad-bend.json")->reason.contains ("bendRange"));
    CHECK (table.discarded.size() == 3);
    CHECK (table.find ("other") == nullptr && table.find ("broken") == nullptr);
}

TEST (casal_synth_profiles_choosing_sets_bend_and_slide_only_and_assigns_no_lane)
{
    const auto table = casal::synth::factoryTable();
    casal::PatternBank bank;
    bank.setBendRange (12);
    bank.setSlideMode (1);
    const auto before = bank.snapshot();

    CHECK (casal::synth::choose (bank, table, "")); // Generic: nothing but the id
    CHECK (bank.getBendRange() == 12 && bank.getSlideMode() == 1 && bank.getSynthProfile().empty());

    CHECK (! casal::synth::choose (bank, table, "no-such-synth")); // refused, nothing changes
    CHECK (bank.getBendRange() == 12 && bank.getSlideMode() == 1 && bank.getSynthProfile().empty());

    CHECK (casal::synth::choose (bank, table, "vital"));
    CHECK (bank.getBendRange() == 2 && bank.getSlideMode() == 0 && bank.getSynthProfile() == "vital");
    CHECK (casal::synth::active (bank, table) == table.find ("vital"));

    bank.setBendRange (12);
    bank.setSlideMode (1);
    CHECK (casal::synth::choose (bank, table, "surge-xt"));
    CHECK (bank.getBendRange() == 2 && bank.getSlideMode() == 0 && bank.getSynthProfile() == "surge-xt");
    CHECK (casal::synth::active (bank, table) == table.find ("surge-xt"));

    // No CC lane is assigned: the controller numbers and every cell are the pattern's own.
    const auto after = bank.snapshot();
    for (size_t i = 0; i < after.patterns.size(); ++i)
        CHECK (after.patterns[i] == before.patterns[i]);

    // Choosing Generic again keeps what the profile set, and an id the table no longer has is a Generic instance.
    CHECK (casal::synth::choose (bank, table, ""));
    CHECK (bank.getBendRange() == 2 && bank.getSynthProfile().empty() && casal::synth::active (bank, table) == nullptr);
    bank.setSynthProfile ("gone");
    CHECK (casal::synth::active (bank, table) == nullptr);
}

TEST (casal_state_v1_synth_profile_round_trips_rejects_invalid_and_older_versions)
{
    CHECK (casal::kStateVersion == 1);

    casal::PatternBank bank;
    bank.setBendRange (2);
    bank.setSynthProfile ("vital");
    const auto xml = casal::writeState (bank.snapshot());
    CHECK (xml != nullptr && xml->getIntAttribute ("version") == 1 && xml->getStringAttribute ("synthProfile") == "vital");

    // Round trip, and the default (Generic) is "" in the file.
    const auto loaded = casal::readState (xml.get());
    CHECK (loaded.has_value() && loaded->synthProfile == "vital");
    casal::PatternBank other;
    if (loaded)
    {
        other.load (*loaded);
        CHECK (other.getSynthProfile() == "vital");
    }
    CHECK (casal::writeState (casal::PatternBank().snapshot())->getStringAttribute ("synthProfile", "x").isEmpty());

    // A well-formed id the table does not have stays (the selector shows it as missing); nothing is rejected.
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("synthProfile", "deleted-synth");
        const auto kept = casal::readState (&copy);
        CHECK (kept.has_value() && kept->synthProfile == "deleted-synth");
    }
    // An invalid id rejects the whole state; so does a v5 without the attribute.
    for (const char* bad : { "Vital", "a b", "vital!", "é", "123456789012345678901234567890123" })
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("synthProfile", juce::String::fromUTF8 (bad));
        CHECK (! casal::readState (&copy).has_value());
    }
    {
        juce::XmlElement copy (*xml);
        copy.removeAttribute ("synthProfile");
        CHECK (! casal::readState (&copy).has_value());
    }
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("version", 2);
        CHECK (! casal::readState (&copy).has_value()); // any other version
    }

    // A v4 or v5 session is refused whole, with no migration (D156), even when its fields are valid.
    for (const int old : { 4, 5 })
    {
        juce::XmlElement copy (*xml);
        copy.setAttribute ("version", old);
        CHECK (! casal::readState (&copy).has_value());
    }
}

// The CC lane header and menu: the names come from the profile, the menu puts its block on top, picking one is one edit.
TEST (casal_cc_names_label_the_profile_controllers_first_then_the_usual_ones)
{
    const auto table = casal::synth::factoryTable();
    const auto* vital = table.find ("vital");
    CHECK (vital != nullptr);
    namespace cc = casal::ccnames;
    CHECK (cc::label (vital, 1) == "CC 1 \xc2\xb7 Brightness");   // the profile's name, not "Mod wheel"
    CHECK (cc::label (vital, 74) == "CC 74 \xc2\xb7 Space");       // not "Cutoff"
    CHECK (cc::label (vital, 11) == "CC 11 \xc2\xb7 Expression"); // a usual one the profile does not name
    const auto* surge = table.find ("surge-xt");
    CHECK (surge != nullptr);
    CHECK (cc::label (surge, 1) == "CC 1 \xc2\xb7 Intensity");
    CHECK (cc::label (surge, 74) == "CC 74 \xc2\xb7 Character");
    CHECK (cc::label (surge, 11) == "CC 11 \xc2\xb7 Expression");
    CHECK (cc::label (nullptr, 1) == "CC 1 \xc2\xb7 Mod wheel" && cc::label (nullptr, 74) == "CC 74 \xc2\xb7 Cutoff"); // Generic
    CHECK (cc::label (vital, 3) == "CC 3" && cc::label (nullptr, 127) == "CC 127");
    CHECK (cc::label (vital, casal::kCcOff) == "Off");
    CHECK (cc::nameOf (nullptr, 3).empty());
}

TEST (casal_cc_names_the_menu_plan_puts_the_profile_block_on_top_without_repeating_it)
{
    const auto table = casal::synth::factoryTable();
    const auto none = casal::ccnames::menuPlan (nullptr);
    CHECK (none.profileBlock.empty() && none.common.size() == std::size (casal::ccnames::kCommon));

    const auto plan = casal::ccnames::menuPlan (table.find ("vital"));
    CHECK ((plan.profileBlock == std::vector<int> { 1, 74 }));
    CHECK (plan.common.size() == std::size (casal::ccnames::kCommon) - 2);
    for (int n : plan.common)
        CHECK (n != 1 && n != 74);
}

TEST (casal_cc_names_assign_sets_the_neutral_only_on_an_undrawn_lane_and_is_one_edit)
{
    const auto parsed = casal::synth::parseProfile (juce::JSON::parse (profileText ("exp", "2", "\"pitch-bend\"",
        R"([{ "cc": 11, "name": "Expression", "neutral": 127 }, { "cc": 1, "name": "Brightness", "neutral": 0 }])")), "exp");
    CHECK (parsed.has_value());
    if (! parsed)
        return;
    casal::PatternBank bank;
    auto& p = bank.current();
    const int lane = casal::Cc1;

    // An undrawn lane takes the neutral of the controller; the number and the cells are ONE edit of the part.
    casal::PartHistory h;
    std::array<casal::PartState, casal::kPatterns> now;
    for (int i = 0; i < casal::kPatterns; ++i)
        now[(size_t) i] = { bank.slot (i).snapshot(), bank.recipe (i) };
    h.reset (now);
    CHECK (casal::ccnames::assign (p, lane, 11, &*parsed));
    CHECK (p.ccNumber (lane) == 11);
    for (int i = 0; i < casal::kMaxSteps; ++i)
        CHECK (p.step (lane, i) == 127);
    const auto after = casal::PartState { p.snapshot(), bank.recipe (0) };
    CHECK (! h.settle (0, after, false)); // first look: it was moving
    CHECK (h.settle (0, after, false) && h.size (0) == 1);
    CHECK (! h.settle (0, after, false) && h.size (0) == 1);

    // A drawn lane is never touched; a controller with neutral 0, Off, an unnamed number and Generic only set the number.
    p.setStep (lane, 5, 40);
    CHECK (! casal::ccnames::assign (p, lane, 11, &*parsed) && p.step (lane, 5) == 40 && p.step (lane, 0) == 127);
    casal::PatternBank other;
    auto& q = other.current();
    CHECK (! casal::ccnames::assign (q, lane, 1, &*parsed) && q.ccNumber (lane) == 1 && q.step (lane, 0) == 0);
    CHECK (! casal::ccnames::assign (q, lane, 11, nullptr) && q.ccNumber (lane) == 11 && q.step (lane, 0) == 0);
    CHECK (! casal::ccnames::assign (q, lane, 99, &*parsed) && q.ccNumber (lane) == 99 && q.step (lane, 0) == 0);
    CHECK (! casal::ccnames::assign (q, lane, casal::kCcOff, &*parsed) && q.ccNumber (lane) == casal::kCcOff);
}

TEST (casal_synth_profiles_the_last_choice_starts_a_new_instance)
{
    juce::TemporaryFile temp ("txt");
    const auto file = temp.getFile();
    const auto& table = casal::synth::factoryTable();

    casal::PatternBank untouched;
    casal::synth::applyLastChoice (untouched, table, file); // no file yet
    CHECK (untouched.getSynthProfile().empty());

    CHECK (casal::synth::saveLastChoice (file, "arturia"));
    casal::PatternBank fresh;
    casal::synth::applyLastChoice (fresh, table, file);
    CHECK (fresh.getSynthProfile() == "arturia" && fresh.getBendRange() == 2 && fresh.getSlideMode() == 0);

    for (const char* id : { "", "deleted-synth" })
    {
        CHECK (casal::synth::saveLastChoice (file, id));
        casal::PatternBank other;
        casal::synth::applyLastChoice (other, table, file);
        CHECK (other.getSynthProfile().empty());
    }
}
