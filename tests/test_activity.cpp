#include "check.h"

#include "Activity.h"

using namespace trado;

TEST (activity_hit_counts_per_voice_and_ignores_out_of_range)
{
    VoiceHits hits;
    hits.hit (0);
    hits.hit (0);
    hits.hit (kDefaultRows - 1);
    hits.hit (-1);
    hits.hit (kMaxRows);

    CHECK (hits.get (0) == 2u);
    CHECK (hits.get (kDefaultRows - 1) == 1u);
    CHECK (hits.get (1) == 0u);
    CHECK (hits.get (-1) == 0u && hits.get (kMaxRows) == 0u);
}

TEST (activity_meter_lights_on_change_and_fades_to_zero)
{
    VoiceHits hits;
    ActivityMeter meter;
    meter.sync (hits);

    CHECK (! meter.tick (hits)); // nothing moved, nothing to repaint
    CHECK (meter.getLevel (3) == 0.0f);

    hits.hit (3);
    CHECK (meter.tick (hits));
    CHECK (meter.getLevel (3) == 1.0f);
    CHECK (meter.getLevel (2) == 0.0f);

    int ticks = 0;

    while (meter.getLevel (3) > 0.0f && ticks < 100)
    {
        meter.tick (hits);
        ++ticks;
    }

    CHECK (ticks >= 8 && ticks <= 10); // about 270 ms at 30 Hz
    CHECK (! meter.tick (hits)); // fully off: no more repaints
}

TEST (activity_meter_retriggers_and_ignores_hits_from_before_sync)
{
    VoiceHits hits;
    hits.hit (5);

    ActivityMeter meter;
    meter.sync (hits);
    meter.tick (hits);
    CHECK (meter.getLevel (5) == 0.0f); // happened before the editor existed

    hits.hit (5);
    meter.tick (hits);
    meter.tick (hits);
    meter.tick (hits);
    CHECK (meter.getLevel (5) < 1.0f);

    hits.hit (5);
    meter.tick (hits);
    CHECK (meter.getLevel (5) == 1.0f); // a new hit while fading lights it fully again
}

TEST (activity_meter_survives_counter_wraparound)
{
    VoiceHits hits;
    hits.count[2].store (0xFFFFFFFFu);

    ActivityMeter meter;
    meter.sync (hits);
    hits.hit (2); // wraps to 0

    meter.tick (hits);
    CHECK (meter.getLevel (2) == 1.0f);
}
