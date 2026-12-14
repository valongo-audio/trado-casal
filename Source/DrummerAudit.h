#pragma once

// Drummer ear-audit tool: the body of tools/drummer_audit, as a function so the tests can run it without the binary.
// For each style it writes a grid of .mid files (the generator's phrases played by the real scheduler through OfflineRender and
// MidiExport), a drag file (X = 0 .. 1 in steps of 0.1, phrase after phrase), a guide file (a hand-written guide row with the phrase
// on top) and audit.csv for the verdicts. Same input => same bytes: no timestamps, no randomness. Development tool, message thread only.

#include "Style.h"

#include <iosfwd>
#include <string>
#include <vector>

namespace trado::audit
{

struct GuideSpec
{
    std::string role;  // JSON role name: "kick", "snare", ...
    std::string text;  // 16 characters of X x o., repeated every bar
};

struct Options
{
    std::vector<std::string> styles;  // factory ids or paths to .json files; empty = every factory style
    std::string outDir;               // required
    bool full = false;                // the 18-file grid of the spec instead of the 6-file short one
    double fills = 0.5;               // the Fills wheel (0.5 = half a bar)
    double bpm = 100.0;
    int repeats = 2;                  // laps of the 64-step pattern in each grid and guide file
    std::vector<GuideSpec> guides;    // empty = the style's default syncopated kick
};

/** The default guide of a style (a syncopated kick that is not the groove), by id or genre prefix; a generic one for the others. */
GuideSpec defaultGuide (const std::string& styleId);

/** The default guide of a parsed style: checks its id first, then its genre tags, falling back to the generic kick guide. */
GuideSpec defaultGuide (const style::Style& style);

/** True if `text` is 16 characters of X x o . */
bool isValidGuideText (const std::string& text);

/** X values and Y values of the grid and its seeds. */
std::vector<double> gridX (bool full);
std::vector<double> gridY();
std::vector<int> gridSeeds (bool full);

/** The CSV header and the quoting used for the note field. */
std::string csvHeader();

/** Parses the command line (without argv[0]). Returns false and writes the reason to `err` on a usage problem. */
bool parseArgs (const std::vector<std::string>& args, Options& out, std::ostream& err);

/** Runs the audit; progress and the final listing go to `out`, problems to `err`. Exit code: 0 ok, 1 usage or style problem, 2 write problem. */
int runAudit (const Options& options, std::ostream& out, std::ostream& err);

/** parseArgs + runAudit (what main does). */
int runAuditMain (const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

} // namespace trado::audit
