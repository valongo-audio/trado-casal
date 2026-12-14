#pragma once

// Drummer styles, schema 1: JSON text -> Style. The model and the validator do not need JUCE; this file pair does.

#include "Style.h"
#include "StyleReport.h"

#include <string>

namespace trado::style
{

struct ParseResult
{
    Style style;     // filled as far as the file allowed; defaults applied to absent optional fields
    Report report;   // reading problems (bad JSON, wrong types, missing required fields) and unknown-field warnings
    bool parsed = false;  // false if the text was not a JSON object (style is then empty)
};

/** Reads a style file (UTF-8 JSON). Never throws; every problem goes to the report. It does not validate values (see validate). */
ParseResult parseStyle (const std::string& jsonText);

/** parseStyle followed by validate (when the text was a JSON object): the one call a loader needs. */
ParseResult parseAndValidate (const std::string& jsonText);

} // namespace trado::style
