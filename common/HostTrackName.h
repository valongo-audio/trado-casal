#pragma once

// The host's track name as the Link bus carries it (Casal and Trado): trimmed, without control characters and cut at a UTF-8
// boundary within `maxBytes`. Empty when the host gives nothing usable.
#include <juce_core/juce_core.h>

#include <string>

namespace hosttrack
{
inline constexpr size_t kMaxNameBytes = 32;

inline std::string sanitize (const juce::String& raw, size_t maxBytes = kMaxNameBytes)
{
    const auto utf8 = raw.trim().toStdString();
    std::string out;
    out.reserve (maxBytes);
    for (size_t i = 0; i < utf8.size();)
    {
        const unsigned char c = (unsigned char) utf8[i];
        if (c < 0x20 || c == 0x7f)
        {
            ++i;
            continue;
        }
        size_t len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len > utf8.size() || out.size() + len > maxBytes)
            break;
        out.append (utf8, i, len);
        i += len;
    }
    return out;
}
} // namespace hosttrack
