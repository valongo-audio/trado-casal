#pragma once

// Drummer styles, schema 1: the JSON reading primitives the parser uses (juce_core). Internal to the parser.
// Every wrong type or missing field goes to the report; nothing throws.

#include "StyleReport.h"
#include "Style.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <initializer_list>
#include <string>

namespace trado::style
{

struct JsonReader
{
    using DynamicObject = juce::DynamicObject;
    using Identifier = juce::Identifier;
    using var = juce::var;

    explicit JsonReader (Report& r) : report (r) {}

    Report& report;

    static std::string join (const std::string& path, const char* key)
    {
        return path.empty() ? std::string (key) : path + "." + key;
    }

    static std::string index (const std::string& path, int i)
    {
        return path + "[" + std::to_string (i) + "]";
    }

    static bool has (const DynamicObject& o, const char* key) { return o.hasProperty (Identifier (key)); }
    static var get (const DynamicObject& o, const char* key) { return o.getProperty (Identifier (key)); }

    static bool isNumber (const var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }

    void missing (const std::string& path, const char* key)
    {
        report.error (Code::missingField, join (path, key), "missing required field");
    }

    void wrong (const std::string& path, const char* key, const char* expected)
    {
        report.error (Code::wrongType, join (path, key), std::string ("must be ") + expected);
    }

    void warnUnknown (const DynamicObject& o, const std::string& path, std::initializer_list<const char*> known)
    {
        for (const auto& nv : o.getProperties())
        {
            const auto name = nv.name.toString().toStdString();
            bool found = false;

            for (const char* k : known)
                found = found || name == k;

            if (! found)
                report.warning (Code::unknownField, path.empty() ? name : path + "." + name, "unknown field (ignored)");
        }
    }

    /** The object stored under `key`, or nullptr (reporting a wrong type if the key exists but is not an object). */
    DynamicObject* object (const DynamicObject& o, const char* key, const std::string& path, bool required)
    {
        if (! has (o, key))
        {
            if (required)
                missing (path, key);

            return nullptr;
        }

        const auto v = get (o, key);

        if (auto* child = v.getDynamicObject())
            return child;

        wrong (path, key, "an object");
        return nullptr;
    }

    bool str (const DynamicObject& o, const char* key, const std::string& path, std::string& out, bool required = false)
    {
        if (! has (o, key))
        {
            if (required)
                missing (path, key);

            return false;
        }

        const auto v = get (o, key);

        if (! v.isString())
        {
            wrong (path, key, "a string");
            return false;
        }

        out = v.toString().toStdString();
        return true;
    }

    bool number (const DynamicObject& o, const char* key, const std::string& path, double& out)
    {
        if (! has (o, key))
            return false;

        const auto v = get (o, key);

        if (! isNumber (v))
        {
            wrong (path, key, "a number");
            return false;
        }

        out = static_cast<double> (v);
        return true;
    }

    bool integer (const DynamicObject& o, const char* key, const std::string& path, int& out)
    {
        double d = 0.0;

        if (! number (o, key, path, d))
            return false;

        if (d != std::floor (d) || std::fabs (d) > 1.0e9)
        {
            wrong (path, key, "an integer");
            return false;
        }

        out = static_cast<int> (d);
        return true;
    }

    bool velSpan (const var& v, const std::string& path, const char* key, VelSpan& out)
    {
        const auto* arr = v.getArray();

        if (arr == nullptr || arr->size() != 2 || ! isNumber ((*arr)[0]) || ! isNumber ((*arr)[1]))
        {
            wrong (path, key, "a list of two integers [min, max]");
            return false;
        }

        const double a = static_cast<double> ((*arr)[0]), b = static_cast<double> ((*arr)[1]);

        if (a != std::floor (a) || b != std::floor (b) || std::fabs (a) > 1.0e9 || std::fabs (b) > 1.0e9)
        {
            wrong (path, key, "a list of two integers [min, max]");
            return false;
        }

        out = { static_cast<int> (a), static_cast<int> (b) };
        return true;
    }

    template <typename Fn>
    void forEachObject (const DynamicObject& o, const char* key, const std::string& path, Fn&& fn)
    {
        if (! has (o, key))
            return;

        const auto v = get (o, key);
        const auto* arr = v.getArray();
        const auto here = join (path, key);

        if (arr == nullptr)
        {
            wrong (path, key, "a list");
            return;
        }

        for (int i = 0; i < arr->size(); ++i)
        {
            if (auto* item = (*arr)[i].getDynamicObject())
                fn (*item, index (here, i));
            else
                report.error (Code::wrongType, index (here, i), "must be an object");
        }
    }
};

} // namespace trado::style
