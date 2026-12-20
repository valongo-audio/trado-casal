#pragma once

// Instance transpose in octave steps; intermediate host semitones are preserved.
namespace casal::octave
{
constexpr bool canStep (int semitones, int direction) noexcept
{
    const int next = semitones + direction * 12;
    return (direction == -1 || direction == 1) && next >= -24 && next <= 24;
}
constexpr int step (int semitones, int direction) noexcept
{
    return canStep (semitones, direction) ? semitones + direction * 12 : semitones;
}
}
