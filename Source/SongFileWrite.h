#pragma once

// Songs, schema 1: SongFile -> JSON text, what saving the song as a song writes. The text reads back
// with parseSong into the same SongFile: numbers exactly (a pad position is written with as many digits as it takes to read back the same
// double), seeds above 2^53 - 1 as texts, the cells of a manual part as the attributes of a song's <ROW> (state::writeRowCells). Values at their
// default are left out (a groove value, the ways at 0, the fill "none"); the pieces are always written (absent would mean "every piece"). Needs
// JUCE (the string escaping and the row writer).

#include "SongFile.h"

#include <string>

namespace trado::songfile
{

/** The JSON of a song, indented by two spaces, UTF-8. */
std::string writeSong (const SongFile& t);

/** The shortest decimal text that reads back as exactly `v` (a finite double), always with a '.' as the decimal point. */
std::string exactNumber (double v);

} // namespace trado::songfile
