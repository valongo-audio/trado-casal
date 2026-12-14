#include "StyleParse.h"

#include "StyleValidate.h"
#include "StyleJson.h"

namespace trado::style
{

namespace
{
struct Reader : JsonReader
{
    explicit Reader (Report& r) : JsonReader (r) {}

    bool span (const DynamicObject& o, const char* key, const std::string& path, Span& out, bool required)
    {
        if (! has (o, key))
        {
            if (required)
                missing (path, key);

            return false;
        }

        const auto v = get (o, key);
        const auto* arr = v.getArray();

        if (arr == nullptr || arr->size() != 2 || ! isNumber ((*arr)[0]) || ! isNumber ((*arr)[1]))
        {
            wrong (path, key, "a list of two numbers [min, max]");
            return false;
        }

        out = { static_cast<double> ((*arr)[0]), static_cast<double> ((*arr)[1]) };
        return true;
    }

    bool stringList (const var& v, std::vector<std::string>& out)
    {
        const auto* arr = v.getArray();

        if (arr == nullptr)
            return false;

        std::vector<std::string> names;

        for (const auto& item : *arr)
        {
            if (! item.isString())
                return false;

            names.push_back (item.toString().toStdString());
        }

        out = std::move (names);
        return true;
    }

    void symbolRanges (const DynamicObject& o, const std::string& path, SymbolRanges& out)
    {
        warnUnknown (o, path, { "accent", "normal", "ghost" });

        auto read = [&] (const char* key, std::optional<VelSpan>& dst)
        {
            if (! has (o, key))
                return;

            VelSpan s;

            if (velSpan (get (o, key), path, key, s))
                dst = s;
        };

        read ("accent", out.strong);
        read ("normal", out.normal);
        read ("ghost", out.ghost);
    }

    void roleTexts (const DynamicObject& o, const char* key, const std::string& path, std::vector<RoleText>& out)
    {
        auto* obj = object (o, key, path, false);

        if (obj == nullptr)
            return;

        const auto here = join (path, key);

        for (const auto& nv : obj->getProperties())
        {
            const auto role = nv.name.toString().toStdString();

            if (! nv.value.isString())
            {
                report.error (Code::wrongType, here + "." + role, "must be a string");
                continue;
            }

            out.push_back ({ role, nv.value.toString().toStdString() });
        }
    }

    void readStart (const DynamicObject& root, Style& s)
    {
        auto* o = object (root, "start", "", false);

        if (o == nullptr)
            return;

        warnUnknown (*o, "start", { "x", "y", "pieces" });
        number (*o, "x", "start", s.start.x);
        number (*o, "y", "start", s.start.y);

        if (has (*o, "pieces"))
        {
            std::vector<std::string> names;

            if (stringList (get (*o, "pieces"), names))
                s.start.pieces = std::move (names);
            else
                wrong ("start", "pieces", "a list of strings");
        }
    }

    void readSuggested (const DynamicObject& root, Style& s)
    {
        auto* o = object (root, "suggested", "", false);

        if (o == nullptr)
            return;

        warnUnknown (*o, "suggested", { "swing", "humanize_velocity", "humanize_timing_ms" });
        int v = 0;

        if (integer (*o, "swing", "suggested", v))
            s.suggested.swing = v;

        if (integer (*o, "humanize_velocity", "suggested", v))
            s.suggested.humanizeVelocity = v;

        if (integer (*o, "humanize_timing_ms", "suggested", v))
            s.suggested.humanizeTiming = v;
    }

    void readChoke (const DynamicObject& root, Style& s)
    {
        if (! has (root, "choke"))
            return;

        const auto v = get (root, "choke");
        const auto* groups = v.getArray();

        if (groups == nullptr)
        {
            wrong ("", "choke", "a list of role groups");
            return;
        }

        for (int i = 0; i < groups->size(); ++i)
        {
            std::vector<std::string> names;

            if (stringList ((*groups)[i], names))
                s.choke.push_back (std::move (names));
            else
                report.error (Code::wrongType, index ("choke", i), "must be a list of strings");
        }
    }

    void readDynamics (const DynamicObject& root, Style& s)
    {
        auto* o = object (root, "dynamics", "", false);

        if (o == nullptr)
            return;

        warnUnknown (*o, "dynamics", { "y_scale", "default", "roles" });

        Span scale { s.dynamics.yScaleLow, s.dynamics.yScaleHigh };

        if (span (*o, "y_scale", "dynamics", scale, false))
        {
            s.dynamics.yScaleLow = scale.min;
            s.dynamics.yScaleHigh = scale.max;
        }

        if (auto* def = object (*o, "default", "dynamics", false))
            symbolRanges (*def, "dynamics.default", s.dynamics.byDefault);

        if (auto* roles = object (*o, "roles", "dynamics", false))
        {
            for (const auto& nv : roles->getProperties())
            {
                const auto role = nv.name.toString().toStdString();
                const auto here = "dynamics.roles." + role;

                if (auto* ranges = nv.value.getDynamicObject())
                {
                    SymbolRanges r;
                    symbolRanges (*ranges, here, r);
                    s.dynamics.roles.emplace_back (role, r);
                }
                else
                {
                    report.error (Code::wrongType, here, "must be an object");
                }
            }
        }
    }

    void readValue (const DynamicObject& o, const char* key, const std::string& path, std::optional<int>& dst)
    {
        int v = 0;

        if (integer (o, key, path, v))
            dst = v;
    }

    void readValue (const DynamicObject& o, const char* key, const std::string& path, std::optional<bool>& dst)
    {
        if (! has (o, key))
            return;

        const auto v = get (o, key);

        if (v.isBool())
            dst = static_cast<bool> (v);
        else
            wrong (path, key, "true or false");
    }

    template <class T>
    void symbolValues (const DynamicObject& o, const std::string& path, Symbols<T>& out)
    {
        warnUnknown (o, path, { "accent", "normal", "ghost" });
        readValue (o, "accent", path, out.strong);
        readValue (o, "normal", path, out.normal);
        readValue (o, "ghost", path, out.ghost);
    }

    /** `feel`, `repeat`, `flam` and `chance`: { default: { accent, normal, ghost }, roles: { role: { accent, normal, ghost } } }. */
    template <class T>
    void readByRole (const DynamicObject& root, const char* key, ByRole<T>& out)
    {
        auto* o = object (root, key, "", false);

        if (o == nullptr)
            return;

        warnUnknown (*o, key, { "default", "roles" });

        if (auto* def = object (*o, "default", key, false))
            symbolValues (*def, std::string (key) + ".default", out.byDefault);

        if (auto* roles = object (*o, "roles", key, false))
        {
            for (const auto& nv : roles->getProperties())
            {
                const auto role = nv.name.toString().toStdString();
                const auto here = std::string (key) + ".roles." + role;

                if (auto* values = nv.value.getDynamicObject())
                {
                    Symbols<T> r;
                    symbolValues (*values, here, r);
                    out.roles.emplace_back (role, r);
                }
                else
                {
                    report.error (Code::wrongType, here, "must be an object");
                }
            }
        }
    }

    void readAnchorLevel (const DynamicObject& o, const std::string& path, AnchorLevel& l)
    {
        warnUnknown (o, path, { "id", "x", "weight", "pattern" });
        str (o, "id", path, l.id);
        span (o, "x", path, l.x, true);
        number (o, "weight", path, l.weight);
        roleTexts (o, "pattern", path, l.pattern);
    }

    void readRoleLevel (const DynamicObject& o, const std::string& path, RoleLevel& l)
    {
        warnUnknown (o, path, { "x", "y", "pattern", "euclid", "hit", "weight" });
        span (o, "x", path, l.x, true);

        Span y;

        if (span (o, "y", path, y, false))
            l.y = y;

        std::string text;

        if (str (o, "pattern", path, text))
            l.pattern = text;

        str (o, "hit", path, l.hit);
        number (o, "weight", path, l.weight);

        if (auto* e = object (o, "euclid", path, false))
        {
            const auto here = join (path, "euclid");
            warnUnknown (*e, here, { "hits", "steps", "rotation" });

            if (! has (*e, "hits"))
                missing (here, "hits");

            Euclid eu;
            integer (*e, "hits", here, eu.hits);
            integer (*e, "steps", here, eu.steps);
            integer (*e, "rotation", here, eu.rotation);
            l.euclid = eu;
        }
    }

    void readRoles (const DynamicObject& root, Style& s)
    {
        auto* o = object (root, "roles", "", false);

        if (o == nullptr)
            return;

        for (const auto& nv : o->getProperties())
        {
            RoleLevels rl;
            rl.role = nv.name.toString().toStdString();
            const auto here = "roles." + rl.role;

            const auto* arr = nv.value.getArray();

            if (arr == nullptr)
            {
                report.error (Code::wrongType, here, "must be a list of levels");
                continue;
            }

            for (int i = 0; i < arr->size(); ++i)
            {
                if (auto* item = (*arr)[i].getDynamicObject())
                {
                    RoleLevel l;
                    readRoleLevel (*item, index (here, i), l);
                    rl.levels.push_back (std::move (l));
                }
                else
                {
                    report.error (Code::wrongType, index (here, i), "must be an object");
                }
            }

            s.roles.push_back (std::move (rl));
        }
    }

    void readFillOption (const DynamicObject& o, const std::string& path, FillOption& f)
    {
        warnUnknown (o, path, { "id", "x", "y", "weight", "pattern" });
        str (o, "id", path, f.id);
        span (o, "x", path, f.x, true);

        Span y;

        if (span (o, "y", path, y, false))
            f.y = y;

        number (o, "weight", path, f.weight);
        roleTexts (o, "pattern", path, f.pattern);
    }

    void readFills (const DynamicObject& root, Style& s)
    {
        auto* o = object (root, "fills", "", false);

        if (o == nullptr)
            return;

        warnUnknown (*o, "fills", { "beat", "half", "bar" });

        auto readList = [&] (const char* key, std::vector<FillOption>& out)
        {
            forEachObject (*o, key, "fills", [&] (const DynamicObject& fo, const std::string& fp)
            {
                FillOption f;
                readFillOption (fo, fp, f);
                out.push_back (std::move (f));
            });
        };

        readList ("beat", s.fills.beat);
        readList ("half", s.fills.half);
        readList ("bar", s.fills.bar);
    }

    void readRoot (const DynamicObject& root, Style& s)
    {
        warnUnknown (root, "", { "schema", "type", "id", "name", "description", "tags", "start", "suggested", "choke",
                                 "dynamics", "feel", "repeat", "flam", "chance", "anchor", "roles", "fills" });

        int schema = 0;

        if (integer (root, "schema", "", schema))
            s.schema = schema;

        str (root, "type", "", s.type);
        str (root, "id", "", s.id);
        str (root, "name", "", s.name);
        str (root, "description", "", s.description);

        if (has (root, "tags") && ! stringList (get (root, "tags"), s.tags))
            wrong ("", "tags", "a list of strings");

        readStart (root, s);
        readSuggested (root, s);
        readChoke (root, s);
        readDynamics (root, s);
        readByRole (root, "feel", s.feel);
        readByRole (root, "repeat", s.repeat);
        readByRole (root, "flam", s.flam);
        readByRole (root, "chance", s.chance);

        forEachObject (root, "anchor", "", [&] (const DynamicObject& o, const std::string& p)
        {
            AnchorLevel l;
            readAnchorLevel (o, p, l);
            s.anchor.push_back (std::move (l));
        });

        readRoles (root, s);
        readFills (root, s);
    }
};
} // namespace

ParseResult parseStyle (const std::string& jsonText)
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
    Reader (result.report).readRoot (*obj, result.style);
    return result;
}

ParseResult parseAndValidate (const std::string& jsonText)
{
    auto result = parseStyle (jsonText);

    if (result.parsed)
        validate (result.style, result.report);

    return result;
}

} // namespace trado::style
