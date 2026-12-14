#pragma once

// Reading what a chat returns, shared by Trado (songs) and Casal (presets): the text of a reply, not a clean file. A model wraps
// the JSON in a sentence, in a ```json block, writes typographic quotes or leaves a trailing comma. jsonCandidates finds the objects, normalised
// repairs those slips. The product then reads each candidate with its own parser (Trado: importSong in SongFileImport.h; Casal: importPreset).
// No JUCE; nothing here knows what the JSON means. Message thread only.

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace chatjson
{

/** Every top-level JSON object in `text`, in the order worth trying: those inside ``` blocks first, then the ones in the whole text. Each runs from its
    `{` to the matching `}`, skipping strings and escapes. */
inline std::vector<std::string> jsonCandidates (const std::string& text)
{
    std::vector<std::string> out;

    const auto add = [&out] (std::string s)
    {
        if (! s.empty() && std::find (out.begin(), out.end(), s) == out.end())
            out.push_back (std::move (s));
    };

    const auto balanced = [] (const std::string& s, std::size_t from, std::size_t& end) -> std::string
    {
        end = std::string::npos;
        const auto open = s.find ('{', from);

        if (open == std::string::npos)
            return {};

        int depth = 0;
        bool inString = false;

        for (std::size_t i = open; i < s.size(); ++i)
        {
            const char c = s[i];

            if (inString)
            {
                if (c == '\\')
                    ++i;
                else if (c == '"')
                    inString = false;

                continue;
            }

            if (c == '"')
                inString = true;
            else if (c == '{')
                ++depth;
            else if (c == '}' && --depth == 0)
            {
                end = i + 1;
                return s.substr (open, i - open + 1);
            }
        }

        end = std::string::npos; // never closes
        return {};
    };

    const auto allIn = [&] (const std::string& s)
    {
        std::size_t end = 0;

        for (std::size_t from = 0; from < s.size();)
        {
            add (balanced (s, from, end));

            if (end == std::string::npos)
                break;

            from = end;
        }
    };

    // A fenced block first: ```json ... ``` (the language tag is optional).
    for (std::size_t at = text.find ("```"); at != std::string::npos; at = text.find ("```", at + 3))
    {
        const auto end = text.find ("```", at + 3);

        if (end == std::string::npos)
            break;

        allIn (text.substr (at + 3, end - at - 3));
        at = end; // the closing fence is not the opening one of the next block
    }

    allIn (text);
    return out;
}

/** The first of jsonCandidates, or empty. */
inline std::string extractJson (const std::string& text)
{
    const auto all = jsonCandidates (text);
    return all.empty() ? std::string() : all.front();
}

/** `json` with the slips of a chat undone: typographic double quotes become straight ones, a byte-order mark and non-breaking spaces go, and a comma
    right before a closing bracket is dropped. Only called once the text as it came did not read, so a name with a typographic quote survives. */
inline std::string normalised (const std::string& json)
{
    std::string out;
    out.reserve (json.size());

    for (std::size_t i = 0; i < json.size();)
    {
        const auto rest = std::string_view (json).substr (i);
        const auto starts = [&rest] (std::string_view s) { return rest.substr (0, s.size()) == s; };

        if (starts ("\xE2\x80\x9C") || starts ("\xE2\x80\x9D") || starts ("\xE2\x80\x9E") || starts ("\xE2\x80\x9F")) // “ ” „ ‟
        {
            out += '"';
            i += 3;
        }
        else if (starts ("\xE2\x80\x98") || starts ("\xE2\x80\x99")) // ‘ ’
        {
            out += '\'';
            i += 3;
        }
        else if (starts ("\xEF\xBB\xBF"))
        {
            i += 3;
        }
        else if (starts ("\xC2\xA0"))
        {
            out += ' ';
            i += 2;
        }
        else
        {
            out += json[i++];
        }
    }

    // Trailing commas outside strings.
    std::string clean;
    clean.reserve (out.size());
    bool inString = false;

    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const char c = out[i];

        if (inString)
        {
            clean += c;

            if (c == '\\' && i + 1 < out.size())
                clean += out[++i];
            else if (c == '"')
                inString = false;

            continue;
        }

        if (c == '"')
        {
            inString = true;
        }
        else if (c == ',')
        {
            auto next = i + 1;

            while (next < out.size() && (out[next] == ' ' || out[next] == '\n' || out[next] == '\r' || out[next] == '\t'))
                ++next;

            if (next < out.size() && (out[next] == '}' || out[next] == ']'))
                continue;
        }

        clean += c;
    }

    return clean;
}

} // namespace chatjson
