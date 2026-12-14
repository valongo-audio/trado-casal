#pragma once

#include <cctype>
#include <string>

namespace trado
{

/** Note names with the Studio One convention: middle C (60) is C3, so note 36 is C1. */
inline std::string noteName (int note)
{
    static constexpr const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    if (note < 0 || note > 127)
        return "-";

    return std::string (names[note % 12]) + std::to_string (note / 12 - 2);
}

/** Parses "C1", "c#1", "Db1", "-" prefixed octaves ("C-2") or a plain number 0..127.
    Returns the MIDI note, or -1 if the text is not a valid note. */
inline int parseNote (const std::string& text)
{
    std::string s;

    for (const char c : text)
        if (! std::isspace (static_cast<unsigned char> (c)))
            s += c;

    if (s.empty())
        return -1;

    std::size_t pos = 0;
    int base = 0;

    if (std::isdigit (static_cast<unsigned char> (s[0])))
    {
        for (const char c : s)
            if (! std::isdigit (static_cast<unsigned char> (c)) || s.size() > 3)
                return -1;

        const int n = std::stoi (s);
        return n <= 127 ? n : -1;
    }

    switch (std::toupper (static_cast<unsigned char> (s[0])))
    {
        case 'C': base = 0;  break;
        case 'D': base = 2;  break;
        case 'E': base = 4;  break;
        case 'F': base = 5;  break;
        case 'G': base = 7;  break;
        case 'A': base = 9;  break;
        case 'B': base = 11; break;
        default:  return -1;
    }

    pos = 1;

    if (pos < s.size() && s[pos] == '#')      { ++base; ++pos; }
    else if (pos < s.size() && s[pos] == 'b') { --base; ++pos; }

    if (pos >= s.size() || s.size() - pos > 3)
        return -1;

    std::size_t digits = pos;

    if (s[digits] == '-')
        ++digits;

    if (digits >= s.size())
        return -1;

    for (std::size_t i = digits; i < s.size(); ++i)
        if (! std::isdigit (static_cast<unsigned char> (s[i])))
            return -1;

    const int octave = std::stoi (s.substr (pos));
    const int note = (octave + 2) * 12 + base;
    return (note >= 0 && note <= 127) ? note : -1;
}

} // namespace trado
