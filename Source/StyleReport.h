#pragma once

// Drummer styles: the list of problems found while parsing and validating a style file, and a song. No JUCE.
// Every problem has a stable code (tests and tools key on it), the JSON path it refers to and a human message.

#include <string>
#include <utility>
#include <vector>

namespace trado::style
{

enum class Severity { error, warning };

enum class Code
{
    // Reading the file
    badJson,              // not JSON, or the top level is not an object
    wrongType,            // a field has the wrong JSON type (or a non-integer where an integer is needed)
    missingField,         // a required field is absent

    // Errors found by the validator
    unsupportedSchema,    // schema differs from style::kSchema
    reservedType,         // type "profile": reserved for v4
    unsupportedType,      // type is not "style"
    missingId,
    badId,                // not [a-z0-9_-]+ or longer than 64
    badTag,               // a tag that is not [a-z0-9-]+ up to 24, a repeated tag, or more than 12
    duplicateId,          // two anchor levels or two fills of one length with the same id
    missingName,
    unknownRole,
    unknownPiece,
    pieceWithoutMaterial, // start.pieces names a piece the style cannot play
    badChar,              // a pattern character outside "- g O o X x"
    badLength,            // a bar with the wrong number of steps, or too many bars
    badPattern,           // a pattern without its | delimiters, empty, or with an empty bar
    barCountMismatch,     // roles of one anchor level with a different number of bars
    badLevel,             // a role level with both a pattern and euclid, or with neither
    anchorRole,           // the anchor holds a role it cannot (only kick, snare, clap, rim) or a role is in anchor and roles
    badChoke,             // a choke group with fewer than two roles, a repeated role, or a role in two groups
    chokeConflict,        // two roles of one choke group hit the same step
    noAnchor,             // the style has no anchor level
    missingKick,          // anchor level without a kick line
    missingBackbeat,      // anchor level without snare, clap or rim
    badRange,             // x / y outside 0-1 or min >= max
    badVelocity,          // velocity range outside 1-127 or min > max
    badWeight,            // weight <= 0
    badRule,              // y_scale outside its range
    badGrooveSetting,     // swing / humanize outside range
    badStart,             // start.x / start.y outside 0-1
    badEuclid,            // hits / steps / rotation outside range
    coverageGap,          // some X value has no anchor level

    // Errors of a song (SongFileValidate.h, E32.1); the song reuses the codes above where they mean the same
    unknownStyle,         // a recipe names a style the library does not have
    badPartCount,         // no parts, or more than 32
    badPart,              // a part with both a recipe and rows, or with neither
    badPartLength,        // a part length other than 16, 32 or 64
    badName,              // a name too long or with control characters
    badCells,             // a row of a manual part whose cells do not read (steps, vel, chance, rep, acc, flam, cond, clk)
    badRowId,             // a row id outside 1-9999, or repeated in one part
    badSeed,              // a seed that is not an integer 0 .. 2^53-1 or a text of decimal digits up to 2^64-1
    badFill,              // a fill other than none, beat, half or bar

    // Warnings (the file still loads)
    unknownField,
    tooManyLevels,        // more than 4 anchor levels
    chokeFeelDiffers,     // roles of one choke group with different feel (warning)
    fillIgnored,          // song: a fill on a part of 16 steps (the Drummer only plays fills on 32 or 64)
    noPieces,             // song: a recipe with every piece off (the part stays empty)
};

struct Issue
{
    Severity severity = Severity::error;
    Code code = Code::badJson;
    std::string path;     // e.g. "anchor[1].pattern.kick"
    std::string message;
};

struct Report
{
    std::vector<Issue> issues;

    void error (Code code, std::string path, std::string message)
    {
        issues.push_back ({ Severity::error, code, std::move (path), std::move (message) });
    }

    void warning (Code code, std::string path, std::string message)
    {
        issues.push_back ({ Severity::warning, code, std::move (path), std::move (message) });
    }

    int numErrors() const
    {
        int n = 0;

        for (const auto& i : issues)
            n += i.severity == Severity::error ? 1 : 0;

        return n;
    }

    int numWarnings() const { return static_cast<int> (issues.size()) - numErrors(); }
    bool ok() const { return numErrors() == 0; }

    bool has (Code code) const
    {
        for (const auto& i : issues)
            if (i.code == code)
                return true;

        return false;
    }

    int count (Code code) const
    {
        int n = 0;

        for (const auto& i : issues)
            n += i.code == code ? 1 : 0;

        return n;
    }
};

} // namespace trado::style
