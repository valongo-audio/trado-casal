#include "SongFileWrite.h"

#include "PatternState.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace trado::songfile
{

namespace
{
std::string quoted (const std::string& s)
{
    return "\"" + juce::JSON::escapeString (juce::String::fromUTF8 (s.c_str(), static_cast<int> (s.size()))).toStdString() + "\"";
}

/** Digits of the mantissa of a number text (before any exponent). */
int mantissaDigits (const char* text)
{
    int n = 0;

    for (const char* c = text; *c != 0 && *c != 'e' && *c != 'E'; ++c)
        n += (*c >= '0' && *c <= '9') ? 1 : 0;

    return n;
}

/** Joins "key": value pairs into an object at `indent`. */
std::string object (const std::vector<std::string>& members, const std::string& indent)
{
    if (members.empty())
        return "{}";

    std::string out = "{\n";

    for (std::size_t i = 0; i < members.size(); ++i)
        out += indent + "  " + members[i] + (i + 1 < members.size() ? ",\n" : "\n");

    return out + indent + "}";
}

std::string member (const char* key, const std::string& value) { return quoted (key) + ": " + value; }

std::string grooveOf (const GrooveSpec& g, const std::string& indent)
{
    const GrooveSpec d;
    std::vector<std::string> m;

    const auto add = [&m] (const char* key, int value, int def)
    {
        if (value != def)
            m.push_back (member (key, std::to_string (value)));
    };

    add ("swing", g.swing, d.swing);
    add ("humanize_velocity", g.humanizeVelocity, d.humanizeVelocity);
    add ("humanize_timing_ms", g.humanizeTiming, d.humanizeTiming);
    add ("accent_velocity", g.accentVelocity, d.accentVelocity);
    add ("beat_emphasis", g.beatEmphasis, d.beatEmphasis);
    add ("note_length", g.noteLength, d.noteLength);
    add ("flam_ms", g.flamTime, d.flamTime);

    if (g.rate != d.rate)
        m.push_back (member ("rate", quoted (g.rate)));

    return m.empty() ? std::string() : object (m, indent);
}

std::string recipeOf (const RecipeSpec& r, const std::string& indent)
{
    std::vector<std::string> m;
    m.push_back (member ("style", quoted (r.style)));

    if (r.x)
        m.push_back (member ("x", exactNumber (*r.x)));

    if (r.y)
        m.push_back (member ("y", exactNumber (*r.y)));

    if (r.pieces)
    {
        std::string list = "[";

        for (std::size_t i = 0; i < r.pieces->size(); ++i)
            list += (i > 0 ? ", " : "") + quoted ((*r.pieces)[i]);

        m.push_back (member ("pieces", list + "]"));
    }

    std::vector<std::string> ways;

    for (const auto& [piece, way] : r.ways)
        if (way < 0.0 || way > 0.0)
            ways.push_back (quoted (piece) + ": " + exactNumber (way));

    if (! ways.empty())
    {
        std::string w = "{ ";

        for (std::size_t i = 0; i < ways.size(); ++i)
            w += (i > 0 ? ", " : "") + ways[i];

        m.push_back (member ("ways", w + " }"));
    }

    // A JSON number is exact only up to 2^53 - 1; the dice draws 64-bit seeds, which go as a text of digits.
    m.push_back (member ("seed", r.seed <= kMaxNumberSeed ? std::to_string (r.seed) : quoted (std::to_string (r.seed))));

    if (r.fill != "none")
        m.push_back (member ("fill", quoted (r.fill)));

    return object (m, indent);
}

std::string rowOf (const RowCells& row)
{
    juce::XmlElement e ("ROW");
    state::writeRowCells (e, row.raw);
    std::string out = "{ " + member ("instrument", quoted (row.instrument));

    for (const char* key : { "steps", "vel", "chance", "rep", "acc", "flam", "cond", "ofs", "clk" })
        if (e.hasAttribute (key))
            out += ", " + member (key, quoted (e.getStringAttribute (key).toStdString()));

    return out + " }";
}

/** One instrument's track settings: its key and the attributes of a <ROW> that are not those of a new track (state::writeTrackSettings), numbers as numbers. */
std::string instrumentOf (const InstrumentSpec& spec)
{
    juce::XmlElement e ("ROW");
    state::writeTrackSettings (e, spec.settings);
    std::string out = "{ " + member ("instrument", quoted (spec.instrument));

    for (const char* key : { "rate", "dir", "rot", "choke", "len", "tracklen", "level", "swing", "offset", "lock" })
        if (e.hasAttribute (key))
            out += ", " + member (key, std::string (key) == "rate" ? quoted (e.getStringAttribute (key).toStdString()) : e.getStringAttribute (key).toStdString());

    return out + " }";
}

std::string partOf (const PartSpec& p, const std::string& indent)
{
    std::vector<std::string> m;

    if (! p.name.empty())
        m.push_back (member ("name", quoted (p.name)));

    m.push_back (member ("length", std::to_string (p.length)));

    if (p.bars > 0) // Song mode: only when the part says it; absent = its natural length
        m.push_back (member ("bars", std::to_string (p.bars)));

    if (p.recipe)
        m.push_back (member ("recipe", recipeOf (*p.recipe, indent + "  ")));

    if (p.rows)
    {
        if (p.rows->empty())
        {
            m.push_back (member ("rows", "[]"));
        }
        else
        {
            std::string list = "[\n";

            for (std::size_t i = 0; i < p.rows->size(); ++i)
                list += indent + "    " + rowOf ((*p.rows)[i]) + (i + 1 < p.rows->size() ? ",\n" : "\n");

            m.push_back (member ("rows", list + indent + "  ]"));
        }
    }

    if (! p.locks.empty())
    {
        std::string list = "[";

        for (std::size_t i = 0; i < p.locks.size(); ++i)
            list += (i > 0 ? ", " : "") + quoted (p.locks[i]);

        m.push_back (member ("locks", list + "]"));
    }

    if (p.fillsWheel)
        m.push_back (member ("fillsWheel", exactNumber (*p.fillsWheel)));

    if (const auto g = grooveOf (p.groove, indent + "  "); ! g.empty())
        m.push_back (member ("groove", g));

    return object (m, indent);
}
} // namespace

std::string exactNumber (double v)
{
    if (! std::isfinite (v))
        return "0";

    char text[40] {};

    // The shortest %g that reads back exactly. JUCE's JSON reader keeps 18 significant digits, counting the zeros after the point, so a text with
    // more mantissa digits than 17 is not trusted: then the exponent form, whose digits are all significant.
    for (int precision = 1; precision <= 17; ++precision)
    {
        std::snprintf (text, sizeof (text), "%.*g", precision, v);
        const double back = std::strtod (text, nullptr); // the same locale as snprintf

        if (mantissaDigits (text) <= 17 && ! (back < v) && ! (v < back))
        {
            for (char* c = text; *c != 0; ++c)
                if (*c == ',')
                    *c = '.'; // a C library in another locale: JSON always takes a point

            return text;
        }
    }

    std::snprintf (text, sizeof (text), "%.16e", v);

    for (char* c = text; *c != 0; ++c)
        if (*c == ',')
            *c = '.';

    return text;
}

std::string writeSong (const SongFile& t)
{
    std::vector<std::string> m;
    m.push_back (member ("schema", std::to_string (kSchema)));
    m.push_back (member ("type", quoted (kType)));
    m.push_back (member ("name", quoted (t.name)));

    if (! t.description.empty())
        m.push_back (member ("description", quoted (t.description)));

    if (! t.use.empty())
        m.push_back (member ("use", quoted (t.use)));

    if (t.energy > 0)
        m.push_back (member ("energy", std::to_string (t.energy)));

    if (t.bpm > 0)
        m.push_back (member ("bpm", std::to_string (t.bpm)));

    if (! t.tags.empty())
    {
        std::string list = "[";

        for (std::size_t i = 0; i < t.tags.size(); ++i)
            list += (i > 0 ? ", " : "") + quoted (t.tags[i]);

        m.push_back (member ("tags", list + "]"));
    }

    if (! t.styles.empty())
    {
        std::string list = "[\n";

        for (std::size_t i = 0; i < t.styles.size(); ++i)
        {
            juce::var v;
            const bool ok = juce::JSON::parse (juce::String::fromUTF8 (t.styles[i].json.c_str(), static_cast<int> (t.styles[i].json.size())), v).wasOk();
            list += "    " + (ok ? juce::JSON::toString (v, false).toStdString() : std::string ("{}")) + (i + 1 < t.styles.size() ? ",\n" : "\n");
        }

        m.push_back (member ("styles", list + "  ]"));
    }

    if (! t.instruments.empty())
    {
        std::string list = "[\n";

        for (std::size_t i = 0; i < t.instruments.size(); ++i)
            list += "    " + instrumentOf (t.instruments[i]) + (i + 1 < t.instruments.size() ? ",\n" : "\n");

        m.push_back (member ("instruments", list + "  ]"));
    }

    std::string parts = "[\n";

    for (std::size_t i = 0; i < t.parts.size(); ++i)
        parts += "    " + partOf (t.parts[i], "    ") + (i + 1 < t.parts.size() ? ",\n" : "\n");

    m.push_back (member ("parts", parts + "  ]"));
    return object (m, "") + "\n";
}

} // namespace trado::songfile
