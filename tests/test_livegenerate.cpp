#include "check.h"

#include "LiveGenerate.h"

#include <vector>

using namespace trado;
using gen::LiveSession;
using gen::LiveSettings;
using gen::Mode;
using gen::Touch;

namespace
{
void fill (Pattern& p, int voice)
{
    for (int s = 0; s < kMaxSteps; ++s)
    {
        p.set (voice, s, s % 3 == 0);
        p.setVelocity (voice, s, 40 + s);
    }
}

std::vector<std::uint32_t> raws (const Pattern& p, int voice)
{
    std::vector<std::uint32_t> v;

    for (int s = 0; s < kMaxSteps; ++s)
        v.push_back (p.getRaw (voice, s));

    return v;
}

LiveSettings settings()
{
    LiveSettings s;
    s.touch = { true, true, false, false, false };
    return s;
}
} // namespace

TEST (live_generate_equals_the_button_with_the_same_values_and_seed)
{
    for (Mode mode : { Mode::euclid, Mode::randomise, Mode::vary })
    {
        Pattern live, button;
        fill (live, 3);
        fill (button, 3);
        const auto s = settings();

        if (mode == Mode::euclid)
            gen::euclid::apply (button, 3, s.hits, s.steps, s.rotation);
        else if (mode == Mode::randomise)
            gen::randomise (button, 3, s.touch, s.density, 77);
        else
            gen::vary (button, 3, s.touch, s.variation, 77);

        LiveSession session;
        session.begin (live, 3);
        session.update (live, mode, s, 77);
        CHECK (raws (live, 3) == raws (button, 3));
    }
}

TEST (live_generate_does_not_accumulate)
{
    Pattern once, many;
    fill (once, 1);
    fill (many, 1);
    auto s = settings();
    s.variation = 40;

    LiveSession a, b;
    a.begin (once, 1);
    a.update (once, Mode::vary, s, 5);

    b.begin (many, 1);

    for (int i = 0; i < 10; ++i)
        b.update (many, Mode::vary, s, 5); // the same values and seed, again and again

    CHECK (raws (once, 1) == raws (many, 1));
}

TEST (live_generate_moving_and_coming_back_gives_the_original)
{
    Pattern p;
    fill (p, 2);
    const auto original = raws (p, 2);
    auto s = settings();

    LiveSession session;
    session.begin (p, 2);
    s.variation = 60;
    CHECK (session.update (p, Mode::vary, s, 9) > 0);
    CHECK (raws (p, 2) != original);
    s.variation = 0;
    session.update (p, Mode::vary, s, 9);
    CHECK (raws (p, 2) == original);

    s.density = 100;
    session.update (p, Mode::randomise, s, 9);
    CHECK (raws (p, 2) != original);
    s.hits = 0;
    s.steps = 16;
    session.update (p, Mode::euclid, s, 9); // an empty rhythm, then the original is not what is written
    session.end();
    CHECK (! session.active());
}

TEST (live_generate_writes_only_the_cells_that_differ)
{
    Pattern p;
    fill (p, 0);
    LiveSession session;
    session.begin (p, 0);
    auto s = settings();
    s.variation = 25;
    const int first = session.update (p, Mode::vary, s, 4);
    CHECK (first > 0 && first <= 8);
    CHECK (session.update (p, Mode::vary, s, 4) == 0); // identical result: nothing to write
}

TEST (live_generate_leaves_a_locked_track_and_the_other_tracks_alone)
{
    Pattern p;
    fill (p, 0);
    fill (p, 1);
    p.setLocked (0, true);
    const auto lockedBefore = raws (p, 0), otherBefore = raws (p, 1);

    LiveSession session;
    session.begin (p, 0);
    CHECK (session.update (p, Mode::randomise, settings(), 3) == 0);
    CHECK (raws (p, 0) == lockedBefore && raws (p, 1) == otherBefore);

    p.setLocked (0, false);
    session.begin (p, 0);
    CHECK (session.update (p, Mode::randomise, settings(), 3) > 0);
    CHECK (raws (p, 1) == otherBefore);
}

TEST (live_generate_stops_when_the_selected_pattern_changes)
{
    Pattern p;
    fill (p, 0);
    LiveSession session;
    session.begin (p, 0);
    p.setSelectedPattern (2);
    const auto other = raws (p, 0);
    CHECK (session.update (p, Mode::randomise, settings(), 3) == 0);
    CHECK (raws (p, 0) == other);
    CHECK (LiveSession().update (p, Mode::vary, settings(), 1) == 0); // no gesture in progress
}

TEST (live_generate_euclid_feel_varies_only_the_new_steps_and_is_repeatable)
{
    // Bug 13: with feel, the steps the rhythm switches on get a slight velocity variation; the ones that were already on, and feel 0, stay as they are.
    // The result is the velocity of each of the 16 steps, -1 for a step that is off.
    auto run = [] (int feel, std::uint32_t seed)
    {
        Pattern live;
        live.set (0, 0, true);
        live.setVelocity (0, 0, 77); // already on: untouched
        LiveSession session;
        session.begin (live, 0);
        LiveSettings s;
        s.hits = 8;
        s.steps = 16;
        s.feel = feel;
        session.update (live, Mode::euclid, s, seed);
        std::vector<int> v;

        for (int step = 0; step < 16; ++step)
            v.push_back (live.get (0, step) ? live.getVelocity (0, step) : -1);

        return v;
    };

    const auto flat = run (0, 1);
    const auto felt = run (100, 1);
    CHECK (flat[0] == 77 && felt[0] == 77);
    int different = 0;

    for (int s = 1; s < 16; ++s)
    {
        CHECK ((flat[static_cast<std::size_t> (s)] < 0) == (felt[static_cast<std::size_t> (s)] < 0)); // the rhythm is the same
        CHECK (flat[static_cast<std::size_t> (s)] < 0 || flat[static_cast<std::size_t> (s)] == cell::kDefaultVelocity);
        different += felt[static_cast<std::size_t> (s)] >= 0 && felt[static_cast<std::size_t> (s)] != cell::kDefaultVelocity ? 1 : 0;
    }

    CHECK (different > 0);
    CHECK (run (100, 1) == felt); // the same seed gives the same feel
}
