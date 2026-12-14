#pragma once

// Live Generate: moving a Generate control regenerates the track while the gesture lasts. Pure: no JUCE, message thread
// only (it allocates the auxiliary pattern once per session).
//
// A session remembers the cells of one track as they were BEFORE the gesture. Every update runs the real generator (Generate.h) on an
// auxiliary Pattern that holds that original, so the result never accumulates and equals what the old button gave for the same
// values and seed. Only the cells that differ from what the live pattern holds are then written: the live pattern is never put back
// to the original first, so the audio thread cannot read a half restored track. Locked tracks are not changed (the generators refuse
// them). The undo entry of the whole gesture is the caller's business (begin / end of the editor's undo edit).

#include "Generate.h"

#include <array>
#include <cstdint>
#include <memory>

namespace trado::gen
{

enum class Mode { euclid, randomise, vary };

struct LiveSettings
{
    int hits = 4, steps = 16, rotation = 0; // euclid
    Touch touch;
    int density = 50, variation = 25;       // %
    int feel = 0;                           // euclid: velocity variation of the new steps, 0..100 % (bug 13)
};

class LiveSession
{
public:
    bool active() const noexcept { return isActive; }

    /** Starts a gesture on `voice`: remembers its cells, length and lock as they are now. */
    void begin (const Pattern& live, int voiceIndex)
    {
        if (voiceIndex < 0 || voiceIndex >= live.getNumRows())
            return;

        if (! aux)
            aux = std::make_unique<Pattern>();

        voice = voiceIndex;
        slot = live.getSelectedPattern();

        for (int s = 0; s < kMaxSteps; ++s)
            original[static_cast<std::size_t> (s)] = live.getRaw (voice, s);

        // The generators read the track's effective length and its lock; the cells are copied on every update.
        aux->setNumSteps (live.getNumSteps());
        aux->setTrackLength (voice, live.getTrackLength (voice));
        aux->setLocked (voice, live.getLocked (voice));
        isActive = true;
    }

    /** Regenerates the track from the remembered original and writes the cells that differ. Returns how many cells were written
        (0 when nothing changed, the arguments are invalid, the track is locked, or the selected pattern is not the one the gesture began on). */
    int update (Pattern& live, Mode mode, const LiveSettings& settings, std::uint32_t seed)
    {
        if (! isActive || live.getSelectedPattern() != slot)
            return 0;

        aux->setNumSteps (live.getNumSteps());
        aux->setTrackLength (voice, live.getTrackLength (voice));
        aux->setLocked (voice, live.getLocked (voice));

        for (int s = 0; s < kMaxSteps; ++s)
            aux->setRaw (voice, s, original[static_cast<std::size_t> (s)]);

        switch (mode)
        {
            case Mode::euclid:
                if (euclid::apply (*aux, voice, settings.hits, settings.steps, settings.rotation))
                    euclid::humanise (*aux, voice, original, settings.feel, seed);

                break;
            case Mode::randomise: randomise (*aux, voice, settings.touch, settings.density, seed); break;
            case Mode::vary:      vary (*aux, voice, settings.touch, settings.variation, seed); break;
        }

        int written = 0;

        for (int s = 0; s < kMaxSteps; ++s)
        {
            const auto bits = aux->getRaw (voice, s);

            if (live.getRaw (voice, s) != bits)
            {
                live.setRaw (voice, s, bits);
                ++written;
            }
        }

        return written;
    }

    void end() noexcept { isActive = false; }

private:
    std::unique_ptr<Pattern> aux;
    std::array<std::uint32_t, kMaxSteps> original {};
    int voice = 0, slot = 0;
    bool isActive = false;
};

} // namespace trado::gen
