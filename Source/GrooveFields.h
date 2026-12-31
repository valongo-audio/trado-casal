#pragma once

#include "Pattern.h"

namespace trado::undo
{
// Only UI writes use these fields. Host parameters continue writing atomics directly.
enum class GrooveField { swing, humanizeVelocity, humanizeTiming, accentVelocity, beatEmphasis, noteLength, flamTime, patternRate };

inline int grooveValue (const groove::Settings& g, GrooveField field) noexcept
{
    switch (field)
    {
        case GrooveField::swing: return g.swing;
        case GrooveField::humanizeVelocity: return g.humanizeVelocity;
        case GrooveField::humanizeTiming: return g.humanizeTiming;
        case GrooveField::accentVelocity: return g.accentVelocity;
        case GrooveField::beatEmphasis: return g.beatEmphasis;
        case GrooveField::noteLength: return g.noteLength;
        case GrooveField::flamTime: return g.flamTime;
        case GrooveField::patternRate: return g.patternRate;
    }
    return 0;
}

inline bool writeGroove (Pattern& p, int slot, GrooveField field, int value) noexcept
{
    switch (field)
    {
        case GrooveField::swing: return p.setSwingAt (slot, value);
        case GrooveField::humanizeVelocity: return p.setHumanizeVelocityAt (slot, value);
        case GrooveField::humanizeTiming: return p.setHumanizeTimingAt (slot, value);
        case GrooveField::accentVelocity: return p.setAccentVelocityAt (slot, value);
        case GrooveField::beatEmphasis: return p.setBeatEmphasisAt (slot, value);
        case GrooveField::noteLength: return p.setNoteLengthAt (slot, value);
        case GrooveField::flamTime: return p.setFlamTimeAt (slot, value);
        case GrooveField::patternRate: return p.setPatternRateAt (slot, value);
    }
    return false;
}
} // namespace trado::undo
