// trado_stylecheck: validates Drummer style files  from the command line.
//
//   trado_stylecheck <style.json>...
//
// For each file: every error and warning and a summary to review by eye: the anchor levels, the levels of every role (X and Y
// ranges, tab or euclid) and the fills by length. Exit code: 0 if no file has errors, 1 if any has, 2 on a usage or reading problem.
// Not part of the plugin: built only with -DTRADO_BUILD_STYLECHECK=ON.

#include "Style.h"
#include "StyleParse.h"
#include "StyleReport.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace trado::style;

namespace
{
bool readFile (const std::string& path, std::string& out)
{
    std::ifstream in (path, std::ios::binary);

    if (! in)
        return false;

    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

std::string number (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%g", v);
    return buf;
}

/** Returns the number of errors; -1 if the file could not be read. */
int check (const std::string& path)
{
    std::printf ("== %s\n", path.c_str());

    std::string text;

    if (! readFile (path, text))
    {
        std::printf ("  cannot read the file\n");
        return -1;
    }

    const auto result = parseAndValidate (text);

    for (const auto& i : result.report.issues)
        std::printf ("  %s %s: %s\n", i.severity == Severity::error ? "error  " : "warning", i.path.empty() ? "(file)" : i.path.c_str(), i.message.c_str());

    if (result.parsed)
    {
        const auto& s = result.style;
        std::printf ("\n  style %s \"%s\"\n", s.id.c_str(), s.name.c_str());

        if (! s.tags.empty())
        {
            std::string tags;

            for (const auto& t : s.tags)
                tags += (tags.empty() ? "" : ", ") + t;

            std::printf ("  tags: %s\n", tags.c_str());
        }

        auto range = [] (const Span& sp) { return "[" + number (sp.min) + ", " + number (sp.max) + ")"; };

        std::printf ("  anchor levels: %zu\n", s.anchor.size());

        for (const auto& a : s.anchor)
        {
            std::printf ("    %-12s x %s\n", a.id.c_str(), range (a.x).c_str());

            for (const auto& line : a.pattern)
                std::printf ("      %-9s %s\n", line.role.c_str(), line.text.c_str());
        }

        for (const auto& r : s.roles)
        {
            std::printf ("  %s\n", r.role.c_str());

            for (const auto& l : r.levels)
            {
                std::printf ("    x %-12s y %-12s %s\n", range (l.x).c_str(), l.y ? range (*l.y).c_str() : "-",
                             l.pattern ? l.pattern->c_str()
                                       : l.euclid ? ("euclid " + std::to_string (l.euclid->hits) + "/" + std::to_string (l.euclid->steps)).c_str() : "?");
            }
        }

        for (const auto& [name, list] : { std::pair<const char*, const std::vector<FillOption>*> { "beat", &s.fills.beat },
                                          { "half", &s.fills.half }, { "bar", &s.fills.bar } })
        {
            std::printf ("  fills %s: %zu\n", name, list->size());

            for (const auto& f : *list)
                std::printf ("    %-22s x %-12s y %s\n", f.id.c_str(), range (f.x).c_str(), f.y ? range (*f.y).c_str() : "-");
        }
    }

    std::printf ("\n  %d error(s), %d warning(s)\n\n", result.report.numErrors(), result.report.numWarnings());
    return result.report.numErrors();
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: %s <style.json>...\n", argv[0]);
        return 2;
    }

    bool anyError = false, unreadable = false;

    for (int i = 1; i < argc; ++i)
    {
        const int errors = check (argv[i]);
        unreadable = unreadable || errors < 0;
        anyError = anyError || errors > 0;
    }

    return unreadable ? 2 : anyError ? 1 : 0;
}
