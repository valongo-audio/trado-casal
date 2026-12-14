#pragma once

// Drummer styles, schema 1: the validator. No JUCE. Reports every problem with its JSON path (StyleReport.h).

#include "Style.h"
#include "StyleReport.h"

namespace trado::style
{

/** Checks a style and appends every error and warning to `report` (all of them, not just the first).
    If `schema` or `type` are not supported the rest is not checked: a future schema may mean anything. */
void validate (const Style& style, Report& report);

/** Convenience: validate into a fresh report. */
inline Report validate (const Style& style)
{
    Report r;
    validate (style, r);
    return r;
}

/** Step of the pad grid the choke check samples (X and Y from 0 to 1). */
inline constexpr double kCheckStep = 0.05;

} // namespace trado::style
