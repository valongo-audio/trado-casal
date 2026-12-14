#pragma once

// Which step of a lane plays at a global step: the step count, rotated and walked in the lane's own direction. Pure and stateless (the
// random direction is a hash of the step, the lane and the seed), so the same position always reads the same step in any block. Shared by
// the engine, the lane view's playing light and the cycle.
#include "CasalHarmony.h"

#include <numeric>
#include "CasalPattern.h"

namespace casal
{
inline long long laneFloorMod (long long a, long long m) { return ((a % m) + m) % m; }

// The index (0 to length - 1) the lane reads at global step `k` with the given direction and rotation.
inline int laneStepIndex (int length, int direction, int rotation, int rateShift, long long k, int lane, uint32_t seed)
{
    length = std::max (length, 1);
    const long long scaled = rateShift >= 0 ? k * (1LL << rateShift) : (k - laneFloorMod (k, 1LL << -rateShift)) / (1LL << -rateShift);
    const long long n = scaled + rotation;
    switch (direction)
    {
        case DirReverse:
            return (int) (length - 1 - laneFloorMod (n, length));
        case DirPingPong:
        {
            if (length == 1)
                return 0;
            const long long period = 2LL * length - 2, m = laneFloorMod (n, period);
            return (int) (m < length ? m : period - m);
        }
        case DirRandom:
            return (int) (hash64 (n, 60 + lane, seed) % (uint64_t) length);
        default:
            return (int) laneFloorMod (n, length);
    }
}

template <typename P>
inline int laneStepIndex (const P& p, int lane, long long k)
{
    return laneStepIndex (p.length (lane), p.getDirection (lane), p.getRotation (lane), p.getRateShift (lane), k, lane, p.getSeed());
}

// Steps after which the lane repeats exactly: the length, twice minus two for a ping-pong, 0 for a random lane (it never repeats).
inline long long laneRepeatSteps (int length, int direction, int rateShift = 0)
{
    if (direction == DirRandom)
        return 0;
    const long long period = direction == DirPingPong ? std::max (1, 2 * length - 2) : length;
    if (rateShift > 0) // read faster: the walk comes back to its start sooner (when the speed divides the period)
        return period / std::gcd (period, 1LL << rateShift);
    if (rateShift < 0) // read slower: every index lasts 2^n steps
        return period * (1LL << -rateShift);
    return period;
}
} // namespace casal
