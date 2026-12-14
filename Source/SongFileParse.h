#pragma once

// Songs, schema 1: JSON text -> SongFile. The model and the validator do not need JUCE; this file pair
// does (juce::JSON, and the cells of a manual part are read with state::parseRowCells, the rules of a song's <ROW>).

#include "Library.h"
#include "StyleReport.h"
#include "SongFile.h"
#include "SongFileValidate.h"

#include <string>

namespace trado::songfile
{

struct ParseResult
{
    SongFile value;              // filled as far as the file allowed; defaults applied to absent optional fields
    style::Report report;        // reading problems (bad JSON, wrong types, missing required fields, cells that do not read) and unknown fields
    bool parsed = false;         // false if the text was not a JSON object
};

/** Reads a song file (UTF-8 JSON). Never throws; every problem goes to the report with its JSON path. It does not check ranges nor the
    library (see validate). */
ParseResult parseSong (const std::string& jsonText);

/** parseSong followed by validate (when the text was a JSON object): the one call a loader or a tool needs. A recipe resolves against the song's own styles only. */
ParseResult parseAndValidate (const std::string& jsonText);

} // namespace trado::songfile
