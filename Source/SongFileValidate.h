#pragma once

// Songs, schema 1: the validator. No JUCE. Reports every problem with its JSON path (StyleReport.h), like the
// style validator: the ranges of every value (the same as the saved state), that every recipe's style is in the library and its pieces exist,
// the part lengths and the number of parts, and the song's own styles (style::validate: the rules of the factory ones).

#include "Style.h"
#include "StyleReport.h"
#include "SongFile.h"

#include <functional>
#include <string>
#include <utility>

namespace trado::songfile
{

/** Finds a style of the library by id (nullptr = not there). The library itself needs JUCE; the validator and the batch writer only ask this. */
using StyleLookup = std::function<const style::Style* (const std::string& id)>;

/** The lookup a song resolves its recipes with: its own styles and nothing else: a song is portable, so it never depends on the factory
    styles, the user's folder or the catalogue of the day. `t` must outlive the result. */
inline StyleLookup embeddedLookup (const SongFile& t)
{
    return [&t] (const std::string& id) -> const style::Style*
    {
        for (const auto& e : t.styles)
            if (e.style.id == id)
                return &e.style;

        return nullptr;
    };
}

/** Checks a song and appends every error and warning to `report` (all of them, not just the first). If `schema` or `type` are not
    supported the rest is not checked. */
void validate (const SongFile& t, style::Report& report);

/** Convenience: validate into a fresh report. */
inline style::Report validate (const SongFile& t)
{
    style::Report r;
    validate (t, r);
    return r;
}

} // namespace trado::songfile
