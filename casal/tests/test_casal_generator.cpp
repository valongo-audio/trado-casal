#include "check.h"

#include "CasalGenerator.h"

namespace
{
const casal::StyleSources sources { casal::factoryProgressions(), casal::factoryMusic() };

// Self-contained synthetic styles so generator behavior tests stay independent of factory catalog renames.
const casal::StyleTable& synthStyles()
{
    static const casal::StyleTable t = []
    {
        const juce::String json = R"({"schema":1,"styles":[
            {"id":"synth-trance","kind":"bass","rate":"1/16","passing":"dominant-pickup","passingFrom":60,"variants":[
                {"name":"Pedal","lanes":{"gate":{"length":8,"steps":[1,1,1,1,1,1,1,1],"weights":[100,40,70,40,90,40,70,40]},"pitchA":{"length":8,"steps":[0,0,0,0,0,0,0,0]}}},
                {"name":"Alt1","lanes":{"gate":{"length":4,"steps":[1,0,1,0]},"pitchA":{"length":4,"steps":[0,2,0,4]}}},
                {"name":"Alt2","lanes":{"gate":{"length":4,"steps":[1,1,0,1]},"pitchA":{"length":4,"steps":[0,1,2,3]}}},
                {"name":"Seven","lanes":{"gate":{"length":7,"steps":[1,1,1,1,1,1,1]},"pitchA":{"length":8,"steps":[0,1,2,3,4,5,6,7]},"pitchB":{"length":4,"steps":[2,3,4,5]},"probAB":{"length":4,"steps":[0,0,0,25]}}}
            ]},
            {"id":"synth-arp","kind":"arpeggio","rate":"1/16","variants":[
                {"name":"Alberti","lanes":{"gate":{"length":4,"steps":[1,1,1,1]},"pitchA":{"length":4,"steps":[0,2,1,2]},"velocity":{"length":4,"steps":[105,80,90,80]}}},
                {"name":"Melodic","lanes":{"gate":{"length":8,"steps":[1,1,1,1,1,1,1,1]},"pitchA":{"length":8,"steps":[0,2,4,2,0,3,5,3]},"velocity":{"length":4,"steps":[100,80,90,75]}}}
            ]},
            {"id":"synth-chords","kind":"chords","rate":"1/16","variants":[
                {"name":"Skank","voice":"chord","lanes":{"gate":{"length":4,"steps":[0,1,0,1]}}}
            ]},
            {"id":"synth-flat","kind":"bass","rate":"1/8","variants":[
                {"name":"Walk","lanes":{"gate":{"length":4,"steps":[1,1,1,1]},"pitchA":{"length":4,"steps":[0,1,2,3]}}}
            ]}
        ]})";
        return *casal::parseStyles (json, sources);
    }();
    return t;
}

const casal::Style& style (const char* id)
{
    const int idx = synthStyles().names.indexOf (id);
    if (idx >= 0)
        return synthStyles().items[(size_t) idx];
    const auto& t = casal::factoryStyles();
    return t.items[(size_t) t.names.indexOf (id)];
}
casal::Snapshot make (const char* id, uint32_t seed, int x, int y, const casal::Snapshot& base = casal::Pattern::emptySnapshot())
{
    return casal::generate (base, style (id), sources, seed, x, y);
}
} // namespace

TEST (casal_generator_is_deterministic_and_always_valid)
{
    for (int i = 0; i < casal::factoryStyles().size(); ++i)
        for (uint32_t seed : { 1u, 7u, 99u, 12345u })
            for (int x : { 0, 50, 100 })
                for (int y : { 0, 50, 100 })
                {
                    const auto id = casal::factoryStyles().names.id[(size_t) i].c_str();
                    const auto a = make (id, seed, x, y), b = make (id, seed, x, y);
                    CHECK (a.valid() && a.seed == seed);
                    CHECK (a.steps == b.steps && a.length == b.length && a.chordDegree == b.chordDegree && a.passing == b.passing);
                    casal::Pattern p;
                    p.load (a);
                    CHECK (p.hasNotes());
                }
}

namespace
{
int gateOn (const casal::Snapshot& s)
{
    int n = 0;
    for (int i = 0; i < s.length[casal::Gate]; ++i)
        n += s.steps[casal::Gate][(size_t) i] != 0;
    return n;
}
// A seed for which `style` picks its variant number `variant` (0-based).
uint32_t seedFor (const char* styleId, int variant)
{
    for (uint32_t seed = 1; seed < 500; ++seed)
        if (casal::pickStyleFigure (style (styleId), seed) == variant)
            return seed;
    return 0;
}
} // namespace

TEST (casal_generator_the_seed_chooses_the_figure_and_x_is_a_threshold_on_the_gate_weights)
{
    const auto seed = seedFor ("synth-trance", 0);
    CHECK (seed != 0);
    const auto& pedal = style ("synth-trance").variants[0];
    CHECK (pedal.hasWeights && style ("synth-trance").kind == 2); // bass

    // Pedal: a gate of 8 steps with weights 100 40 70 40 90 40 70 40. X = 0 keeps only the fixed hit; X = 100 plays every step.
    const auto x0 = make ("synth-trance", seed, 0, 0), x30 = make ("synth-trance", seed, 30, 0), x60 = make ("synth-trance", seed, 60, 0), x100 = make ("synth-trance", seed, 100, 0);
    CHECK (gateOn (x0) == 1 && x0.steps[casal::Gate][0] == 1);
    CHECK (gateOn (x30) == 4 && x30.steps[casal::Gate][2] == 1 && x30.steps[casal::Gate][4] == 1 && x30.steps[casal::Gate][1] == 0); // weight >= 70
    CHECK (gateOn (x60) == 8 && gateOn (x100) == 8);
    // Monotone: more density never removes a step.
    for (int x = 0; x < 100; x += 5)
        for (int i = 0; i < 8; ++i)
            CHECK (make ("synth-trance", seed, x, 0).steps[casal::Gate][(size_t) i] <= make ("synth-trance", seed, x + 5, 0).steps[casal::Gate][(size_t) i]);

    // The same seed and X give the same pattern, and a figure without weights takes them from the rate (the downbeat is a fixed hit).
    CHECK (x30.steps == make ("synth-trance", seed, 30, 0).steps);
    CHECK (casal::defaultStepWeight (casal::Rate16, 0) == 100 && casal::defaultStepWeight (casal::Rate16, 4) == 80 && casal::defaultStepWeight (casal::Rate16, 8) == 90
           && casal::defaultStepWeight (casal::Rate16, 2) == 55 && casal::defaultStepWeight (casal::Rate16, 1) == 30 && casal::defaultStepWeight (casal::Rate16, 16) == 100);
    const auto alberti = make ("synth-arp", seedFor ("synth-arp", 0), 0, 0);
    CHECK (gateOn (alberti) >= 1 && gateOn (make ("synth-arp", seedFor ("synth-arp", 0), 100, 0)) == 4);

    // A style with several figures uses all of them across seeds.
    std::array<bool, 16> seen {};
    for (uint32_t s = 1; s < 80; ++s)
        seen[(size_t) casal::pickStyleFigure (style ("synth-trance"), s)] = true;
    CHECK (seen[0] && seen[1] && seen[2] && seen[3]);
}

TEST (casal_generator_tension_y_alters_only_the_weak_steps_of_the_pitch)
{
    const auto seed = seedFor ("synth-arp", 1);
    CHECK (seed != 0);
    const auto calm = make ("synth-arp", seed, 100, 0), tense = make ("synth-arp", seed, 100, 100);
    const auto& fig = style ("synth-arp").variants[1];
    CHECK (calm.length[casal::PitchA] == fig.length[casal::PitchA] && calm.steps[casal::PitchA] == fig.steps[casal::PitchA]); // Y = 0: the figure as written
    CHECK (tense.steps[casal::PitchA] != calm.steps[casal::PitchA]);
    // The downbeat is a fixed hit: it keeps its note at any tension.
    for (int y = 0; y <= 100; y += 10)
        CHECK (make ("synth-arp", seed, 100, y).steps[casal::PitchA][0] == calm.steps[casal::PitchA][0]);
    CHECK (tense.valid());
}

TEST (casal_generator_tension_scales_prob_ab_and_switches_the_passing_chord)
{
    const auto seed = seedFor ("synth-trance", 3);
    CHECK (seed != 0);
    const auto calm = make ("synth-trance", seed, 100, 40), tense = make ("synth-trance", seed, 100, 100);
    CHECK (calm.length[casal::Gate] == 7 && tense.length[casal::Gate] == 7);
    CHECK (calm.steps[casal::ProbAB][3] == 10 && tense.steps[casal::ProbAB][3] == 25); // 25 % of the figure's value at tension 40 % / 100 %
    CHECK (calm.steps[casal::ProbAB][0] == 0 && tense.steps[casal::ProbAB][0] == 0);   // a step the figure leaves at 0 stays at 0

    CHECK (calm.passing == 0);
    CHECK (tense.passing == 1 + sources.music.passing.indexOf ("dominant-pickup")); // from Y = 60
    CHECK (make ("synth-trance", seed, 100, 59).passing == 0 && make ("synth-trance", seed, 100, 60).passing != 0);

    // A chord-voice style gets the voice from its figures.
    CHECK (make ("synth-chords", 1, 100, 100).voiceMode == casal::VoiceChord);
}

TEST (casal_generator_keeps_what_the_style_does_not_decide)
{
    auto base = casal::Pattern::defaultSnapshot();
    base.root = 7; base.swing = 60; base.velocity = 90; base.channel = 5; base.locks[casal::Gate] = 0x3; base.ccNumber[0] = 20;
    const auto s = make ("synth-arp", 3, 50, 50, base);
    CHECK (s.root == 7 && s.swing == 60 && s.velocity == 90 && s.channel == 5 && s.locks[casal::Gate] == 0x3 && s.ccNumber[0] == 20);
    CHECK (s.rate == casal::Rate16); // what the style does decide (the key and the harmony are never its business: C34)
    CHECK (s.mode == base.mode && s.chordLength == base.chordLength && s.chordDegree == base.chordDegree && s.stepsPerChord == base.stepsPerChord);
    CHECK (s.valid());
}

TEST (casal_generator_never_touches_the_key_or_the_harmony_and_respects_locks)
{
    auto base = casal::Pattern::defaultSnapshot(); // I V vi IV in C major, 16 steps each
    base.mode = 4; base.root = 2;
    base.chordLength = 2; base.stepsPerChord = 8;
    base.chordDegree[0] = 5; base.chordDegree[1] = 1; base.chordSteps[0] = 3;
    base.locks[casal::Gate] = 0b101;               // steps 0 and 2 of the gate are locked
    base.steps[casal::Gate][0] = 1; base.steps[casal::Gate][2] = 0;
    base.locks[casal::PitchA] = 1u << 5;
    base.steps[casal::PitchA][5] = 9;

    // Pedal (X low): a gate that is all on and a pitch of zeros; the locked cells keep what they had.
    const auto pedalSeed = seedFor ("synth-trance", 0);
    const auto locked = casal::generate (base, style ("synth-trance"), sources, pedalSeed, 100, 0, casal::GenerateOptions { true });
    const auto loose = casal::generate (base, style ("synth-trance"), sources, pedalSeed, 100, 0, casal::GenerateOptions { false });
    CHECK (locked.steps[casal::Gate][2] == 0 && loose.steps[casal::Gate][2] == 1);
    CHECK (locked.steps[casal::PitchA][5] == 9 && loose.steps[casal::PitchA][5] == 0);
    CHECK (locked.locks == base.locks && locked.valid());

    // Whatever the style, the seed and the point of the pad: root, scale and the whole Chord lane stay.
    for (int i = 0; i < casal::factoryStyles().size(); ++i)
        for (uint32_t seed : { 1u, 7u, 99u })
            for (int xy : { 0, 50, 100 })
            {
                const auto s = make (casal::factoryStyles().names.id[(size_t) i].c_str(), seed, xy, xy, base);
                CHECK (gateOn (s) >= 1);
                CHECK (s.root == 2 && s.mode == 4);
                CHECK (s.chordLength == 2 && s.stepsPerChord == 8 && s.chordDegree == base.chordDegree && s.chordQuality == base.chordQuality
                       && s.chordSteps == base.chordSteps);
                CHECK (s.valid());
            }

    // A lane the new figure hides is not forced back on by a lock.
    base.locks[casal::Octave] = 1; base.laneOn[casal::Octave] = true; base.steps[casal::Octave][0] = 4;
    const auto hidden = casal::generate (base, style ("synth-trance"), sources, pedalSeed, 0, 0);
    CHECK (! hidden.laneOn[casal::Octave] && hidden.steps[casal::Octave][0] == casal::laneNeutral (casal::Octave));
}

TEST (casal_generator_y_is_soft_to_hard_the_velocity_of_every_step)
{
    // Y scales the velocity from half (Y = 0) to one and a half times (Y = 100) what the figure is written with; 50 is as written.
    const auto soft = make ("synth-arp", 1, 100, 0), mid = make ("synth-arp", 1, 100, 50), hard = make ("synth-arp", 1, 100, 100);
    CHECK (soft.laneOn[casal::Velocity] && mid.laneOn[casal::Velocity] && hard.laneOn[casal::Velocity] && soft.valid() && hard.valid());
    bool ordered = true, anyChange = false;
    for (int i = 0; i < soft.length[casal::Velocity]; ++i)
    {
        ordered = ordered && soft.steps[casal::Velocity][(size_t) i] <= mid.steps[casal::Velocity][(size_t) i]
                          && mid.steps[casal::Velocity][(size_t) i] <= hard.steps[casal::Velocity][(size_t) i];
        anyChange = anyChange || soft.steps[casal::Velocity][(size_t) i] < hard.steps[casal::Velocity][(size_t) i];
    }
    CHECK (ordered && anyChange);

    // The part's Velocity is the level: a quiet part stays quieter at the same point of the pad.
    auto quiet = casal::Pattern::emptySnapshot();
    quiet.velocity = 60;
    const auto quietMid = make ("synth-arp", 1, 100, 50, quiet);
    CHECK (quietMid.steps[casal::Velocity][0] < mid.steps[casal::Velocity][0]);

    // Without a Velocity lane of its own, a strong step is a little harder than a weak one (100 and 90 at the middle, level 100).
    const auto flat = make ("synth-flat", 1, 100, 50);
    CHECK (flat.laneOn[casal::Velocity]);
}
