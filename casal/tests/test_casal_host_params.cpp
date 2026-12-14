#include "check.h"

#include "CasalGeneratorService.h"
#include "CasalLibrary.h"
#include "CasalPattern.h"
#include "CasalState.h"
#include "HostParamMath.h"

#include <cmath>

using namespace casal;

TEST (casal_host_param_math_handles_transpose_and_bounds)
{
    CHECK (hostparam::parseIntText ("-12 st", kMinHostTranspose, kMaxHostTranspose, 0) == -12);
    CHECK (hostparam::parseIntText ("+7 st", kMinHostTranspose, kMaxHostTranspose, 0) == 7);
    CHECK (hostparam::parseIntText ("0 st", kMinHostTranspose, kMaxHostTranspose, 5) == 0);
    CHECK (hostparam::parseIntText ("99 st", kMinHostTranspose, kMaxHostTranspose, 0) == kMaxHostTranspose);
    CHECK (hostparam::parseIntText ("-99 st", kMinHostTranspose, kMaxHostTranspose, 0) == kMinHostTranspose);
    CHECK (hostparam::parseIntText ("bogus", kMinHostTranspose, kMaxHostTranspose, 3) == 3);

    for (int st = kMinHostTranspose; st <= kMaxHostTranspose; ++st)
    {
        const float n = hostparam::intToNormalised (st, kMinHostTranspose, kMaxHostTranspose);
        CHECK (hostparam::normalisedToInt (n, kMinHostTranspose, kMaxHostTranspose) == st);
    }
}

TEST (casal_host_params_state_round_trips_muted_and_transpose_and_rejects_invalid)
{
    PatternBank bank;
    CHECK (! bank.getMuted());
    CHECK (bank.getHostTranspose() == 0);

    bank.setMuted (true);
    bank.setHostTranspose (-7);
    CHECK (bank.getMuted());
    CHECK (bank.getHostTranspose() == -7);

    // Clamping at boundaries
    bank.setHostTranspose (99);
    CHECK (bank.getHostTranspose() == kMaxHostTranspose);
    bank.setHostTranspose (-99);
    CHECK (bank.getHostTranspose() == kMinHostTranspose);

    const auto xml = writeState (bank.snapshot());
    CHECK (xml != nullptr);
    const auto back = readState (xml.get());
    CHECK (back.has_value());
    CHECK (back->muted);
    CHECK (back->hostTranspose == kMinHostTranspose);

    PatternBank restored;
    restored.load (*back);
    CHECK (restored.getMuted());
    CHECK (restored.getHostTranspose() == kMinHostTranspose);

    // Out-of-range hostTranspose or muted rejects the document whole.
    auto badTranspose = writeState (bank.snapshot());
    badTranspose->setAttribute ("hostTranspose", 25);
    CHECK (! readState (badTranspose.get()).has_value());

    auto badMuted = writeState (bank.snapshot());
    badMuted->setAttribute ("muted", 2);
    CHECK (! readState (badMuted.get()).has_value());
}

TEST (casal_set_played_strum_respects_voice_lock_and_pin_lock_free)
{
    PatternBank bank;
    bank.slot (0).setStrum (2);
    CHECK (bank.slot (0).getStrum() == 2);

    // Open lock: writes part's own strum.
    bank.slot (0).setPlayedStrum (5);
    CHECK (bank.slot (0).getStrum() == 5);
    CHECK (bank.slot (0).snapshot().strum == 5);

    // Song Voice lock closed: updates the lock's strum without mutating part's own stored strum.
    bank.toggleVoiceLock();
    CHECK (bank.lockState() == PatternBank::LockState::InSong);
    bank.slot (0).setPlayedStrum (9);
    CHECK (bank.slot (0).getStrum() == 9);
    CHECK (bank.slot (1).getStrum() == 9);
    CHECK (bank.slot (0).snapshot().strum == 5);

    // Pinned voice: updates the pin's strum while keeping the song lock underneath intact.
    bank.cycleVoiceLock();
    CHECK (bank.lockState() == PatternBank::LockState::Pinned);
    bank.slot (0).setPlayedStrum (12);
    CHECK (bank.slot (0).getStrum() == 12);
    CHECK (bank.pinnedVoice().strum == 12);
    CHECK (bank.voiceLock().strum == 9);
}

TEST (casal_generator_service_rate_limits_respects_locks_and_skips_manual_parts)
{
    const auto lib = factoryLibrary();
    CHECK (lib != nullptr && lib->styles.size() > 0);
    const std::string styleId = lib->styles.names.id[0];

    PatternBank bank;
    // Part 0: has recipe; Part 1: manual (no recipe).
    bank.setRecipe (0, makeRecipe (styleId, 42, 50, 50));
    bank.slot (0).load (generate (bank.slot (0).snapshot(), lib->styles.items[0], lib->sources(), 42, 50, 50));
    bank.slot (0).setStep (PitchA, 3, 11);
    bank.slot (0).setLocked (PitchA, 3, true); // locked cell must survive pad automation

    bank.slot (1).setStep (Gate, 0, 1);
    bank.slot (1).setStep (PitchA, 0, 9);

    GeneratorService svc (30); // <= 30 Hz

    // First write succeeds immediately.
    CHECK (svc.applyPadAutomation (bank, *lib, 0, 0.90, 0.85, 1.000));
    CHECK (bank.recipe (0).x == 90 && bank.recipe (0).y == 85);
    CHECK (bank.slot (0).step (PitchA, 3) == 11); // lock preserved

    // Second write 10 ms later is throttled and queued as pending.
    CHECK (! svc.applyPadAutomation (bank, *lib, 0, 0.20, 0.30, 1.010));
    CHECK (svc.hasPending());
    CHECK (bank.recipe (0).x == 90);

    // Flushing after 40 ms (> 33.3 ms) applies the pending write.
    CHECK (svc.flushPending (bank, *lib, 1.045));
    CHECK (! svc.hasPending());
    CHECK (bank.recipe (0).x == 20 && bank.recipe (0).y == 30);
    CHECK (bank.slot (0).step (PitchA, 3) == 11); // lock still preserved

    // Manual part (slot 1, no recipe) is never modified.
    CHECK (! svc.applyPadAutomation (bank, *lib, 1, 0.80, 0.80, 2.000));
    CHECK (bank.slot (1).step (PitchA, 0) == 9);
}
