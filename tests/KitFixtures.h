#pragma once

// Synthetic note maps are kept in tests/data/kits/ and read from there.

#include "NoteMaps.h"

#include <fstream>
#include <iterator>
#include <string>

namespace kitfixture
{
/** The kit tests/data/kits/<file> as a Factory map (name, rows). Empty rows if it cannot be read. */
inline trado::notemap::Factory load (const char* file)
{
    trado::notemap::Factory map;
    std::ifstream in (std::string (TRADO_TEST_DATA_DIR) + "/kits/" + file, std::ios::binary);
    const std::string text ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());

    if (! trado::notemap::parseFactory (text.c_str(), map))
        map = {};

    return map;
}
} // namespace kitfixture
