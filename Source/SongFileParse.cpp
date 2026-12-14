#include "SongFileParse.h"

#include "PatternState.h"
#include "StyleJson.h"
#include "StyleParse.h"

#include <cmath>
#include <limits>

namespace trado::songfile
{

using style::Code;
using style::Report;

namespace
{
/** The attributes of a song's <ROW> that hold cells (PatternState.cpp writeCells): bit strings, then lists of numbers. */
constexpr std::array<const char*, 4> kBitKeys { "steps", "acc", "flam", "clk" };
constexpr std::array<const char*, 5> kListKeys { "vel", "chance", "rep", "cond", "ofs" };

struct Reader : style::JsonReader
{
    explicit Reader (Report& r) : JsonReader (r) {}

    /** A key the song format does not have is an error, with its path (E39, D119; a style's reader only warns): a song is exact, so a misspelt key is never
        silently ignored. Hides the base class's, which every reading here calls. */
    void warnUnknown (const DynamicObject& o, const std::string& path, std::initializer_list<const char*> known)
    {
        for (const auto& nv : o.getProperties())
        {
            const auto name = nv.name.toString().toStdString();
            bool found = false;

            for (const char* k : known)
                found = found || name == k;

            if (! found)
                report.error (Code::unknownField, path.empty() ? name : path + "." + name, "unknown field: not part of the song format");
        }
    }

    /** A seed: an integer 0 .. 2^53-1, or a text of decimal digits up to 2^64-1 (what does not fit a JSON number exactly). */
    void seed (const DynamicObject& o, const std::string& path, std::uint64_t& out)
    {
        if (! has (o, "seed"))
            return;

        const auto v = get (o, "seed");
        const auto here = join (path, "seed");

        if (v.isString())
        {
            const auto text = v.toString().toStdString();
            std::uint64_t value = 0;
            bool ok = ! text.empty() && text.size() <= 20;

            for (char c : text)
            {
                if (! ok || c < '0' || c > '9')
                {
                    ok = false;
                    break;
                }

                const auto digit = static_cast<std::uint64_t> (c - '0');

                if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
                {
                    ok = false;
                    break;
                }

                value = value * 10 + digit;
            }

            if (ok)
                out = value;
            else
                report.error (Code::badSeed, here, "invalid seed \"" + text + "\": decimal digits up to 18446744073709551615");

            return;
        }

        if (! isNumber (v))
        {
            wrong (path, "seed", "an integer or a string of digits");
            return;
        }

        const double d = static_cast<double> (v);

        if (v.isInt() || v.isInt64())
        {
            const auto i = static_cast<juce::int64> (v);

            if (i >= 0 && static_cast<std::uint64_t> (i) <= kMaxNumberSeed)
            {
                out = static_cast<std::uint64_t> (i);
                return;
            }
        }
        else if (d == std::floor (d) && d >= 0.0 && d <= static_cast<double> (kMaxNumberSeed))
        {
            out = static_cast<std::uint64_t> (d);
            return;
        }

        report.error (Code::badSeed, here, "invalid seed: an integer from 0 to 9007199254740991 (larger values must be a string, e.g. \"18446744073709551615\")");
    }

    void readRecipe (const DynamicObject& o, const std::string& path, RecipeSpec& r)
    {
        warnUnknown (o, path, { "style", "x", "y", "pieces", "ways", "seed", "fill" });
        str (o, "style", path, r.style); // absent = empty: the validator reports it

        double d = 0.0;

        if (number (o, "x", path, d))
            r.x = d;

        if (number (o, "y", path, d))
            r.y = d;

        if (has (o, "pieces"))
        {
            const auto v = get (o, "pieces");
            const auto* arr = v.getArray();
            std::vector<std::string> names;
            bool ok = arr != nullptr;

            if (ok)
                for (const auto& item : *arr)
                {
                    ok = ok && item.isString();

                    if (ok)
                        names.push_back (item.toString().toStdString());
                }

            if (ok)
                r.pieces = std::move (names);
            else
                wrong (path, "pieces", "a list of piece names");
        }

        if (auto* ways = object (o, "ways", path, false))
        {
            const auto here = join (path, "ways");

            for (const auto& nv : ways->getProperties())
            {
                const auto piece = nv.name.toString().toStdString();

                if (isNumber (nv.value))
                    r.ways.emplace_back (piece, static_cast<double> (nv.value));
                else
                    report.error (Code::wrongType, here + "." + piece, "must be a number");
            }
        }

        seed (o, path, r.seed);
        str (o, "fill", path, r.fill);
    }

    void readGroove (const DynamicObject& o, const std::string& path, GrooveSpec& g)
    {
        warnUnknown (o, path, { "swing", "humanize_velocity", "humanize_timing_ms", "accent_velocity", "beat_emphasis", "note_length", "flam_ms", "rate" });
        integer (o, "swing", path, g.swing);
        integer (o, "humanize_velocity", path, g.humanizeVelocity);
        integer (o, "humanize_timing_ms", path, g.humanizeTiming);
        integer (o, "accent_velocity", path, g.accentVelocity);
        integer (o, "beat_emphasis", path, g.beatEmphasis);
        integer (o, "note_length", path, g.noteLength);
        integer (o, "flam_ms", path, g.flamTime);
        str (o, "rate", path, g.rate);
    }

    /** One row of a manual part. The cell attributes are the ones of a song's <ROW>, as texts with the same values, read by
        state::parseRowCells; on top of its rules a bit string may only hold 0 and 1 and no attribute may hold more than 64 steps. */
    void readRow (const DynamicObject& o, const std::string& path, RowCells& row)
    {
        warnUnknown (o, path, { "instrument", "steps", "vel", "chance", "rep", "acc", "flam", "cond", "ofs", "clk" });

        if (! has (o, "instrument"))
            missing (path, "instrument");
        else
            row.hasInstrument = str (o, "instrument", path, row.instrument);

        juce::XmlElement all ("ROW");
        bool ok = true;

        auto check = [&] (const char* key, bool bits)
        {
            if (! has (o, key))
                return;

            const auto v = get (o, key);

            if (! v.isString())
            {
                wrong (path, key, bits ? "a string of 0s and 1s" : "a space-separated string of numbers");
                ok = false;
                return;
            }

            const auto text = v.toString();
            const auto here = join (path, key);
            bool fine = true;

            if (bits)
            {
                if (! text.containsOnly ("01") || text.length() > kMaxSteps)
                {
                    report.error (Code::badCells, here, "must be a string of 0s and 1s with up to 64 steps");
                    fine = false;
                }
            }
            else
            {
                auto tokens = juce::StringArray::fromTokens (text, " ", "");
                tokens.removeEmptyStrings();

                if (tokens.size() > kMaxSteps)
                {
                    report.error (Code::badCells, here, "has more than 64 values");
                    fine = false;
                }
            }

            if (fine)
            {
                juce::XmlElement one ("ROW");
                one.setAttribute (key, text);
                std::array<std::uint32_t, kMaxSteps> scratch {};

                if (! state::parseRowCells (one, scratch))
                {
                    report.error (Code::badCells, here, std::string ("value out of range: ") + rangeOf (key));
                    fine = false;
                }
            }

            ok = ok && fine;
            all.setAttribute (key, text);
        };

        for (const char* key : kBitKeys)
            check (key, true);

        for (const char* key : kListKeys)
            check (key, false);

        if (ok && ! state::parseRowCells (all, row.raw))
            report.error (Code::badCells, path, "cells could not be read");
    }

    static const char* rangeOf (const char* key)
    {
        const std::string k (key);

        if (k == "vel")
            return "velocity 1 to 127";
        if (k == "chance")
            return "chance 0 to 100";
        if (k == "rep")
            return "Note Repeat 1 to 4";
        if (k == "cond")
            return "condition 0 to 11";
        if (k == "ofs")
            return "offset -63 to 63 ms";

        return "only 0 and 1";
    }

    void readPart (const DynamicObject& o, const std::string& path, PartSpec& p)
    {
        warnUnknown (o, path, { "name", "length", "bars", "recipe", "rows", "locks", "fillsWheel", "groove" });
        str (o, "name", path, p.name);

        if (! has (o, "length"))
            missing (path, "length");
        else
            p.hasLength = integer (o, "length", path, p.length);

        if (auto* r = object (o, "recipe", path, false))
        {
            RecipeSpec recipe;
            readRecipe (*r, join (path, "recipe"), recipe);
            p.recipe = std::move (recipe);
        }

        if (has (o, "rows"))
        {
            if (get (o, "rows").getArray() == nullptr)
            {
                wrong (path, "rows", "a list of rows");
            }
            else
            {
                std::vector<RowCells> rows;

                forEachObject (o, "rows", path, [&] (const DynamicObject& ro, const std::string& rp)
                {
                    RowCells row;
                    readRow (ro, rp, row);
                    rows.push_back (row);
                });

                p.rows = std::move (rows);
            }
        }

        if (has (o, "locks"))
        {
            const auto v = get (o, "locks");
            const auto* arr = v.getArray();
            bool ok = arr != nullptr;

            if (ok)
                for (const auto& item : *arr)
                {
                    ok = ok && item.isString();

                    if (ok)
                        p.locks.push_back (item.toString().toStdString());
                }

            if (! ok)
                wrong (path, "locks", "a list of instruments (a role like \"kick\", or \"name:\" followed by the row name)");
        }

        if (double wheel = 0.0; number (o, "fillsWheel", path, wheel))
            p.fillsWheel = wheel;

        if (has (o, "bars")) // Song mode: optional, 1..64 (checked by the validator)
            p.hasBars = integer (o, "bars", path, p.bars);

        if (auto* g = object (o, "groove", path, false))
            readGroove (*g, join (path, "groove"), p.groove);
    }

    /** The song's own styles: each one is read by the style parser from its own compact text, so a style embedded here is read with the very
        code of a style file. Its reading problems go to the report under `styles[i]`; validating it is the song validator's job. */
    void readStyles (const DynamicObject& root, SongFile& t)
    {
        if (! has (root, "styles"))
            return;

        const auto list = get (root, "styles");
        const auto* arr = list.getArray();

        if (arr == nullptr)
        {
            wrong ("", "styles", "a list of styles");
            return;
        }

        for (int i = 0; i < arr->size(); ++i)
        {
            const auto where = index ("styles", i);

            if ((*arr)[i].getDynamicObject() == nullptr)
            {
                report.error (Code::wrongType, where, "must be an object");
                continue;
            }

            EmbeddedStyle e;
            e.json = juce::JSON::toString ((*arr)[i], true).toStdString();
            auto parsed = style::parseStyle (e.json);

            for (auto& issue : parsed.report.issues)
            {
                issue.path = issue.path.empty() ? where : where + "." + issue.path;
                report.issues.push_back (std::move (issue));
            }

            e.style = std::move (parsed.style);
            t.styles.push_back (std::move (e));
        }
    }

    /** The track settings of the instruments: one object each, `instrument` and the attributes of a <ROW> (rate, dir, rot, choke, len, tracklen, level, swing,
        offset, lock), read by state::parseTrackSettings with the ranges of the project. */
    void readInstruments (const DynamicObject& root, SongFile& t)
    {
        if (! has (root, "instruments"))
            return;

        if (get (root, "instruments").getArray() == nullptr)
        {
            wrong ("", "instruments", "a list of instruments");
            return;
        }

        forEachObject (root, "instruments", "", [&] (const DynamicObject& o, const std::string& path)
        {
            warnUnknown (o, path, { "instrument", "rate", "dir", "rot", "choke", "len", "tracklen", "level", "swing", "offset", "lock" });
            InstrumentSpec spec;

            if (! has (o, "instrument"))
                missing (path, "instrument");
            else
                spec.hasInstrument = str (o, "instrument", path, spec.instrument);

            juce::XmlElement e ("ROW");
            bool ok = true;

            for (const char* key : { "rate", "dir", "rot", "choke", "len", "tracklen", "level", "swing", "offset", "lock" })
            {
                if (! has (o, key))
                    continue;

                const auto v = get (o, key);

                if (std::string (key) == "rate" ? v.isString() : (isNumber (v) && static_cast<double> (v) == std::floor (static_cast<double> (v))))
                {
                    e.setAttribute (key, v.toString());
                }
                else
                {
                    wrong (path, key, std::string (key) == "rate" ? "a rate label (\"1/16\", \"1/8T\"...)" : "an integer");
                    ok = false;
                }
            }

            if (ok && ! state::parseTrackSettings (e, spec.settings))
                report.error (Code::badRange, path, "a track setting is out of range (same ranges as a project <ROW>)");

            t.instruments.push_back (std::move (spec));
        });
    }

    void readRoot (const DynamicObject& root, SongFile& t)
    {
        warnUnknown (root, "", { "schema", "type", "name", "description", "use", "energy", "bpm", "tags", "styles", "instruments", "parts" });

        int schema = 0;

        if (integer (root, "schema", "", schema))
            t.schema = schema;

        str (root, "type", "", t.type);
        str (root, "name", "", t.name);
        str (root, "description", "", t.description);

        str (root, "use", "", t.use);

        if (has (root, "energy"))
            integer (root, "energy", "", t.energy);

        if (has (root, "bpm"))
            integer (root, "bpm", "", t.bpm);

        if (has (root, "tags"))
        {
            const auto v = get (root, "tags");
            const auto* arr = v.getArray();
            bool ok = arr != nullptr;

            if (ok)
                for (const auto& item : *arr)
                {
                    ok = ok && item.isString();

                    if (ok)
                        t.tags.push_back (item.toString().toStdString());
                }

            if (! ok)
                wrong ("", "tags", "a list of strings");
        }

        readStyles (root, t);
        readInstruments (root, t);

        if (! has (root, "parts"))
        {
            missing ("", "parts");
            return;
        }

        if (get (root, "parts").getArray() == nullptr)
        {
            wrong ("", "parts", "a list of parts");
            return;
        }

        forEachObject (root, "parts", "", [&] (const DynamicObject& o, const std::string& p)
        {
            PartSpec part;
            readPart (o, p, part);
            t.parts.push_back (std::move (part));
        });
    }
};
} // namespace

ParseResult parseSong (const std::string& jsonText)
{
    ParseResult result;
    juce::var root;
    const auto parsed = juce::JSON::parse (juce::String::fromUTF8 (jsonText.c_str(), static_cast<int> (jsonText.size())), root);

    if (parsed.failed())
    {
        result.report.error (Code::badJson, "", "invalid JSON: " + parsed.getErrorMessage().toStdString());
        return result;
    }

    auto* obj = root.getDynamicObject();

    if (obj == nullptr)
    {
        result.report.error (Code::badJson, "", "file must contain a JSON object");
        return result;
    }

    result.parsed = true;
    Reader (result.report).readRoot (*obj, result.value);
    return result;
}

ParseResult parseAndValidate (const std::string& jsonText)
{
    auto result = parseSong (jsonText);

    if (result.parsed)
        validate (result.value, result.report);

    return result;
}

} // namespace trado::songfile
