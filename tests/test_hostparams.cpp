#include "check.h"
#include "DrummerService.h"
#include "HostParamMath.h"
#include "Pattern.h"
#include "PatternState.h"

#include <limits>
#include <vector>

TEST (hostparam_int_normalisation_round_trips_every_range)
{
    struct Range { int lo, hi; };
    const Range ranges[] = {
        { trado::groove::kMinSwing, trado::groove::kMaxSwing },
        { 0, trado::groove::kMaxHumanizeVelocity },
        { 0, trado::groove::kMaxHumanizeTiming },
        { trado::groove::kMinAccentVelocity, trado::groove::kMaxAccentVelocity },
        { trado::gendensity::kMin, trado::gendensity::kMax },
    };

    for (const auto& r : ranges)
    {
        float prev = -1.0f;

        for (int v = r.lo; v <= r.hi; ++v)
        {
            const float n = trado::hostparam::intToNormalised (v, r.lo, r.hi);
            CHECK (n >= 0.0f && n <= 1.0f);
            CHECK (n > prev);
            CHECK (trado::hostparam::normalisedToInt (n, r.lo, r.hi) == v);
            prev = n;
        }

        CHECK (trado::hostparam::intToNormalised (r.lo - 10, r.lo, r.hi) == 0.0f);
        CHECK (trado::hostparam::intToNormalised (r.hi + 10, r.lo, r.hi) == 1.0f);
        CHECK (trado::hostparam::normalisedToInt (-0.5f, r.lo, r.hi) == r.lo);
        CHECK (trado::hostparam::normalisedToInt (1.5f, r.lo, r.hi) == r.hi);
        CHECK (trado::hostparam::normalisedToInt (std::numeric_limits<float>::quiet_NaN(), r.lo, r.hi) == r.lo);
        CHECK (trado::hostparam::normalisedToInt (-std::numeric_limits<float>::infinity(), r.lo, r.hi) == r.lo);
        CHECK (trado::hostparam::normalisedToInt (std::numeric_limits<float>::infinity(), r.lo, r.hi) == r.hi);
    }
}

TEST (hostparam_text_parsing_handles_units_clamping_and_invalid)
{
    CHECK (trado::hostparam::parseIntText ("62 %", 50, 75, 50) == 62);
    CHECK (trado::hostparam::parseIntText (" 14 ms ", 0, 20, 0) == 14);
    CHECK (trado::hostparam::parseIntText ("127", 1, 127, 127) == 127);
    CHECK (trado::hostparam::parseIntText ("0", 50, 75, 50) == 50);
    CHECK (trado::hostparam::parseIntText ("999", 50, 75, 50) == 75);
    CHECK (trado::hostparam::parseIntText ("-5", 0, 100, 50) == 0);
    CHECK (trado::hostparam::parseIntText ("", 0, 100, 50) == 50);
    CHECK (trado::hostparam::parseIntText ("abc", 0, 100, 50) == 50);
    CHECK (trado::hostparam::parseIntText ("50foo", 0, 100, 50) == 50);

    CHECK (trado::hostparam::parseBoolText ("On"));
    CHECK (trado::hostparam::parseBoolText (" 1 "));
    CHECK (trado::hostparam::parseBoolText ("true"));
    CHECK (trado::hostparam::parseBoolText ("YES"));
    CHECK (! trado::hostparam::parseBoolText ("Off"));
    CHECK (! trado::hostparam::parseBoolText ("0"));
    CHECK (! trado::hostparam::parseBoolText ("false"));
    CHECK (! trado::hostparam::parseBoolText (""));
}

TEST (hostparam_generate_density_persists_in_v15_and_rejects_invalid_and_old_version)
{
    trado::Pattern p;
    CHECK (p.getGenerateDensity() == trado::gendensity::kDefault);
    CHECK (! p.setGenerateDensity (-1));
    CHECK (! p.setGenerateDensity (101));
    CHECK (p.getGenerateDensity() == trado::gendensity::kDefault);
    CHECK (p.setGenerateDensity (77));
    CHECK (p.getGenerateDensity() == 77);

    juce::MemoryBlock blob;
    trado::state::write (p, blob);

    trado::Pattern restored;
    CHECK (trado::state::read (restored, blob.getData(), static_cast<int> (blob.getSize())));
    CHECK (restored.getGenerateDensity() == 77);

    // Out-of-range gendensity rejects the whole state.
    const juce::String badHigh = "<TRADO version=\"1\" gendensity=\"101\"><ROW id=\"36\" note=\"36\"/></TRADO>";
    const juce::String badText = "<TRADO version=\"1\" gendensity=\"abc\"><ROW id=\"36\" note=\"36\"/></TRADO>";
    const juce::String oldVer  = "<TRADO version=\"14\"><ROW id=\"36\" note=\"36\"/></TRADO>";
    CHECK (! trado::state::read (restored, badHigh.toRawUTF8(), static_cast<int> (badHigh.getNumBytesAsUTF8())));
    CHECK (! trado::state::read (restored, badText.toRawUTF8(), static_cast<int> (badText.getNumBytesAsUTF8())));
    CHECK (! trado::state::read (restored, oldVer.toRawUTF8(), static_cast<int> (oldVer.getNumBytesAsUTF8())));
    CHECK (restored.getGenerateDensity() == 77); // untouched on failure
}

TEST (hostparam_unit_text_parsing_for_pad_xy)
{
    CHECK (std::abs (trado::hostparam::parseUnitText ("0 %") - 0.0f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("50 %") - 0.5f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("100 %") - 1.0f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("0.25") - 0.25f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("0.75") - 0.75f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("150 %") - 1.0f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("-10 %") - 0.0f) < 1e-5f);
    CHECK (std::abs (trado::hostparam::parseUnitText ("bogus", 0.5f) - 0.5f) < 1e-5f);
}

TEST (drummer_service_pad_automation_is_deterministic_rate_limited_and_respects_d55)
{
    trado::Pattern p;
    p.setNumParts (2);
    p.setNumStepsAt (0, 16);
    p.setNumStepsAt (1, 16);

    trado::drummer::DrummerState ds;
    trado::drummer::DrummerService svc;
    const auto& lib = svc.getLibrary (ds.songStyles);
    const auto* rock = lib.find ("rock");
    CHECK (rock != nullptr);

    // Part 0 has a Drummer recipe; part 1 is manual (no recipe).
    trado::drummer::live::chooseStyle (ds.recipe (0), rock->style);
    ds.recipe (0).seed = 42;

    // Lock one cell by hand  on part 0, voice 0, step 3, and lock voice 1 on part 0.
    p.setRawAt (0, 0, 3, trado::cell::pack (true, 123, 100, 1) | trado::cell::kLockMask);
    ds.setLocked (0, 1, true);
    p.setRawAt (0, 1, 5, trado::cell::pack (true, 88, 100, 1));

    // Manual part 1 has a hand-drawn step that automation must never overwrite.
    p.setRawAt (1, 0, 0, trado::cell::pack (true, 111, 100, 1));
    CHECK (! svc.applyPadAutomation (p, ds, 1, 0.9, 0.9, 1.0));
    CHECK (p.getRawAt (1, 0, 0) == trado::cell::pack (true, 111, 100, 1));

    // Apply Pad XY on part 0 at t = 1.0 -> writes immediately.
    CHECK (svc.applyPadAutomation (p, ds, 0, 0.1, 0.2, 1.0));
    CHECK (p.getRawAt (0, 0, 3) == (trado::cell::pack (true, 123, 100, 1) | trado::cell::kLockMask));
    CHECK (p.getRawAt (0, 1, 5) == trado::cell::pack (true, 88, 100, 1));

    // Snapshot part 0 cells at (0.1, 0.2).
    std::vector<std::uint32_t> snapA;
    for (int v = 0; v < p.getNumRows(); ++v)
        for (int s = 0; s < 16; ++s)
            snapA.push_back (p.getRawAt (0, v, s));

    // Rapid update 5 ms later (above 30 Hz) is throttled and queued.
    CHECK (! svc.applyPadAutomation (p, ds, 0, 0.95, 0.9, 1.005));
    CHECK (svc.hasPending());

    // After 1/30 s (~34 ms), flushPending applies the queued (0.95, 0.9).
    CHECK (svc.flushPending (p, ds, 1.04));
    CHECK (! svc.hasPending());
    CHECK (std::abs (ds.recipe (0).complexity - 0.95) < 1e-6);
    CHECK (std::abs (ds.recipe (0).intensity - 0.9) < 1e-6);

    // Moving back to (0.1, 0.2) with the same seed reproduces the exact same cells (deterministic).
    CHECK (svc.applyPadAutomation (p, ds, 0, 0.1, 0.2, 1.1));
    std::vector<std::uint32_t> snapB;
    for (int v = 0; v < p.getNumRows(); ++v)
        for (int s = 0; s < 16; ++s)
            snapB.push_back (p.getRawAt (0, v, s));
    CHECK (snapA == snapB);
}
