#include "DrummerAudit.h"

#include "Drummer.h"
#include "DrummerWrite.h"
#include "Library.h"
#include "MidiExport.h"
#include "OfflineRender.h"
#include "StyleParse.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <ostream>
#include <sstream>

namespace trado::audit
{

namespace
{
constexpr int kPhraseSteps = 64;
constexpr int kPhraseSeed = 1;

struct Row
{
    std::string file, style, x, y, seed, guide;
};

std::string num (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%g", v);
    return buf;
}

std::string quoted (const std::string& s)
{
    std::string r = "\"";

    for (char c : s)
        r += c == '"' ? std::string ("\"\"") : std::string (1, c);

    return r + "\"";
}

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

bool endsWith (const std::string& s, const std::string& suffix)
{
    return s.size() >= suffix.size() && s.compare (s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

/** A style from a factory id or a .json path. Writes the problem to `err` and returns false when it cannot be used. */
bool loadStyle (const std::string& what, style::Style& out, std::ostream& err)
{
    std::string text;
    std::string origin = what;

    std::vector<std::string> factoryIds;
    bool found = false;

    if (! endsWith (what, ".json"))
    {
        for (const auto& s : style::embeddedFactory())
        {
            const auto parsed = style::parseAndValidate (s.text);
            factoryIds.push_back (parsed.style.id);

            if (! found && parsed.style.id == what)
            {
                text = s.text;
                origin = s.fileName;
                found = true;
            }
        }

        if (! found)
        {
            err << "unknown style '" << what << "'; factory styles:";

            for (const auto& id : factoryIds)
                err << ' ' << id;

            err << " (or give a .json path)\n";
            return false;
        }
    }
    else if (! readFile (what, text))
    {
        err << "cannot read " << what << '\n';
        return false;
    }

    const auto parsed = style::parseAndValidate (text);

    if (! parsed.parsed || ! parsed.report.ok())
    {
        err << origin << ": the style has errors\n";

        for (const auto& i : parsed.report.issues)
            if (i.severity == style::Severity::error)
                err << "  " << i.path << ": " << i.message << '\n';

        return false;
    }

    out = parsed.style;
    return true;
}

/** The pattern the tool plays: empty, 64 steps, 1/16, no rotation, straight, no humanize (so the material is heard clean). */
void configure (Pattern& p)
{
    p.setNumSteps (kPhraseSteps);
    p.setPatternRate (rate::kDefault);
    p.setSwing (groove::kDefaultSwing);
    p.setHumanizeVelocity (0);
    p.setHumanizeTiming (0);
}

offline::Options renderOptions (const Options& o, int laps)
{
    offline::Options r;
    r.bpm = o.bpm;
    r.laps = laps;
    return r;
}

midiexport::FileOptions fileOptions (const Options& o, const std::string& stem)
{
    midiexport::FileOptions f;
    f.bpm = o.bpm;
    f.channel = kMidiChannel;
    f.ticksPerQuarter = 960;
    f.trackName = stem;
    return f;
}

bool writeMid (const offline::Result& result, const Options& o, const juce::File& file)
{
    return midiexport::write (result, fileOptions (o, file.getFileNameWithoutExtension().toStdString()), file);
}

drummer::Controls controlsFor (const style::Style& st, const Options& o, double x, double y)
{
    auto c = drummer::startControls (st, o.fills);
    c.complexity = x;
    c.intensity = y;
    return c;
}

drummer::Guides makeGuides (const style::Style& st, const std::vector<GuideSpec>& specs)
{
    drummer::Guides g;

    for (const auto& spec : specs)
    {
        style::Role role {};
        style::roleFromName (spec.role, role);
        g.protect (role);

        for (int step = 0; step < kPhraseSteps; ++step)
        {
            const char c = spec.text[static_cast<std::size_t> (step % 16)];

            if (c == 'X' || c == 'x' || c == 'o')
            {
                const auto span = style::resolveVelocity (st, spec.role, c);
                g.setHit (role, step, static_cast<std::uint8_t> ((span.min + span.max) / 2));
            }
        }
    }

    return g;
}

/** The whole guide as one cell of the CSV: kick=X..x... snare=... */
std::string guideLabel (const std::vector<GuideSpec>& specs)
{
    std::string s;

    for (const auto& g : specs)
        s += (s.empty() ? "" : " ") + g.role + "=" + g.text;

    return s;
}

offline::Result renderPlan (const drummer::DrumPlan& plan, std::uint32_t protectedRows, const Options& o, int laps)
{
    Pattern p;
    configure (p);
    drummer::writePlan (p, plan, protectedRows);
    return offline::render (p, renderOptions (o, laps));
}
} // namespace

namespace
{
struct GuideEntry
{
    const char* key;
    const char* pattern;
};

// Per-style / per-genre syncopated kick guides: each is 16 steps of X/x/o/. and intentionally differs from the straight groove
// so the audit hears how the Drummer responds to a user-locked kick. More specific prefixes come before shorter ones.
constexpr GuideEntry kGuideTable[] = {
    { "electro-breaks", "X.....x..x......" },
    { "chicago-house",  "X...X...X..xX..." },
    { "acid-house",     "X...X...X..xX..." },
    { "miami-bass",     "X..x..X...x...x." },
    { "boom-bap",       "X.....x.X..x..x." },
    { "hip-hop",        "X.....x.X..x..x." },
    { "reggaeton",      "X..x..x.X..x..x." },
    { "breakbeat",      "X.....x..x......" },
    { "country",        "X.......X.x....." },
    { "reggae",         "......X...x...X." },
    { "techno",         "X...X..xX...X.x." },
    { "electro",        "X..x..X...x...x." },
    { "ballad",         "X.....x...x....." },
    { "grunge",         "X..x..x.X.x....." },
    { "house",          "X...X...X..xX..." },
    { "metal",          "X.xx..X.X.xx..x." },
    { "disco",          "X...X...X..xX.x." },
    { "blues",          "X.....x.X...x..." },
    { "latin",          "X..x..x.X..x..x." },
    { "rock",           "X..x..x.X.x....." },
    { "punk",           "X.x...X.X.x...x." },
    { "funk",           "X..x..x...x..x.." },
    { "soul",           "X.....x.X.x....." },
    { "jazz",           "X.....x...x..x.." },
    { "trap",           "X.....x.X..x..x." },
    { "pop",            "X..x..x.X..x...." },
    { "edm",            "X...X...X.x.X..x" },
    { "rnb",            "X..x......x..x.." },
};

constexpr const char* kFallbackKickGuide = "X..x..x.X.x.....";

const char* findGuideForKey (const std::string& text)
{
    for (const auto& e : kGuideTable)
    {
        const std::string key (e.key);

        if (text == key || (text.size() > key.size() && text.compare (0, key.size(), key) == 0 && text[key.size()] == '-'))
            return e.pattern;
    }

    return nullptr;
}
} // namespace

GuideSpec defaultGuide (const std::string& styleId)
{
    if (const char* pat = findGuideForKey (styleId))
        return { "kick", pat };

    return { "kick", kFallbackKickGuide };
}

GuideSpec defaultGuide (const style::Style& style)
{
    if (const char* pat = findGuideForKey (style.id))
        return { "kick", pat };

    for (const auto& tag : style.tags)
        if (const char* pat = findGuideForKey (tag))
            return { "kick", pat };

    return { "kick", kFallbackKickGuide };
}

bool isValidGuideText (const std::string& text)
{
    return text.size() == 16 && std::all_of (text.begin(), text.end(), [] (char c) { return c == 'X' || c == 'x' || c == 'o' || c == '.'; });
}

std::vector<double> gridX (bool) { return { 0.2, 0.5, 0.8 }; }
std::vector<double> gridY() { return { 0.3, 0.8 }; }
std::vector<int> gridSeeds (bool full) { return full ? std::vector<int> { 1, 2, 3 } : std::vector<int> { 1 }; }

std::string csvHeader() { return "archivo,estilo,x,y,seed,guia,veredicto,nota"; }

bool parseArgs (const std::vector<std::string>& args, Options& o, std::ostream& err)
{
    for (std::size_t i = 0; i < args.size(); ++i)
    {
        const auto& a = args[i];
        const auto need = [&] (std::string& value)
        {
            if (i + 1 >= args.size())
            {
                err << a << " needs a value\n";
                return false;
            }

            value = args[++i];
            return true;
        };
        std::string v;

        if (a == "--full")
            o.full = true;
        else if (a == "--style" || a == "--out" || a == "--fills" || a == "--bpm" || a == "--repeats" || a == "--guide")
        {
            if (! need (v))
                return false;

            if (a == "--style")
                o.styles.push_back (v);
            else if (a == "--out")
                o.outDir = v;
            else if (a == "--guide")
            {
                const auto colon = v.find (':');
                style::Role r {};

                if (colon == std::string::npos || ! style::roleFromName (v.substr (0, colon), r))
                {
                    err << "--guide wants role:text, e.g. kick:\"X...x...\" (roles of the style JSON)\n";
                    return false;
                }

                std::string text = v.substr (colon + 1);

                if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
                    text = text.substr (1, text.size() - 2);

                if (! isValidGuideText (text))
                {
                    err << "--guide text must be 16 characters of X x o . (got '" << text << "')\n";
                    return false;
                }

                o.guides.push_back ({ v.substr (0, colon), text });
            }
            else
            {
                char* end = nullptr;
                const double d = std::strtod (v.c_str(), &end);

                if (end == v.c_str() || *end != '\0' || ! std::isfinite (d))
                {
                    err << a << " wants a number (got '" << v << "')\n";
                    return false;
                }

                if (a == "--fills")
                    o.fills = std::min (std::max (d, 0.0), 1.0);
                else if (a == "--bpm")
                    o.bpm = std::min (std::max (d, 20.0), 400.0);
                else
                    o.repeats = std::min (std::max (static_cast<int> (d), 1), 16);
            }
        }
        else
        {
            err << "unknown option " << a << '\n';
            return false;
        }
    }

    if (o.outDir.empty())
    {
        err << "usage: drummer_audit --out <dir> [--style <id|file.json>]... [--full] [--fills 0.5] [--bpm 100] [--repeats 2]"
               " [--guide role:\"X...x...........\"]...\n";
        return false;
    }

    return true;
}

int runAudit (const Options& options, std::ostream& out, std::ostream& err)
{
    std::vector<std::string> wanted = options.styles;

    if (wanted.empty())
        for (const auto& s : style::embeddedFactory())
            wanted.push_back (style::parseAndValidate (s.text).style.id);

    std::vector<style::Style> styles;

    for (const auto& w : wanted)
    {
        style::Style st;

        if (! loadStyle (w, st, err))
            return 1;

        styles.push_back (std::move (st));
    }

    std::vector<std::string> written;

    for (const auto& st : styles)
    {
        const juce::File dir = juce::File (options.outDir).getChildFile (st.id);

        if (! dir.createDirectory().wasOk())
        {
            err << "cannot create " << dir.getFullPathName() << '\n';
            return 2;
        }

        std::vector<Row> rows;
        const auto emit = [&] (const std::string& name, const offline::Result& r, Row row)
        {
            const juce::File f = dir.getChildFile (name);

            if (! writeMid (r, options, f))
                return false;

            row.file = st.id + "/" + name;
            row.style = st.id;
            rows.push_back (row);
            written.push_back (f.getFullPathName().toStdString());
            return true;
        };

        // Grid.
        for (double x : gridX (options.full))
            for (double y : gridY())
                for (int seed : gridSeeds (options.full))
                {
                    const auto plan = drummer::generate (st, controlsFor (st, options, x, y), static_cast<std::uint64_t> (seed), kPhraseSteps);
                    const auto name = st.id + "_x" + num (x) + "_y" + num (y) + "_s" + std::to_string (seed) + ".mid";

                    if (! emit (name, renderPlan (plan, 0, options, options.repeats), { "", "", num (x), num (y), std::to_string (seed), "" }))
                    {
                        err << "cannot write " << name << '\n';
                        return 2;
                    }
                }

        // Drag: X = 0, 0.1 ... 1 at Y = 0.5, one lap each, phrase after phrase.
        {
            offline::Result all;

            for (int i = 0; i <= 10; ++i)
            {
                const double x = i / 10.0;
                const auto plan = drummer::generate (st, controlsFor (st, options, x, 0.5), kPhraseSeed, kPhraseSteps);
                const auto lap = renderPlan (plan, 0, options, 1);
                const std::int64_t offset = all.lengthTicks;
                const std::int64_t next = offset + lap.lengthTicks;

                for (auto n : lap.notes)
                {
                    n.tickOff = std::max (std::min (n.tickOff, lap.lengthTicks), n.tickOn + 1);  // a tail never runs into the next phrase
                    n.tickOn += offset;
                    n.tickOff += offset;
                    all.notes.push_back (n);
                }

                all.lengthTicks = next;
                all.lengthSamples += lap.lengthSamples;
            }

            const auto name = st.id + "_drag.mid";

            if (! emit (name, all, { "", "", "0-1", "0.5", std::to_string (kPhraseSeed), "" }))
            {
                err << "cannot write " << name << '\n';
                return 2;
            }
        }

        // Guide: a hand-written guide row, the phrase on top.
        {
            const std::vector<GuideSpec> specs = options.guides.empty() ? std::vector<GuideSpec> { defaultGuide (st) } : options.guides;
            const auto guides = makeGuides (st, specs);
            const auto plan = drummer::generate (st, controlsFor (st, options, 0.5, 0.5), kPhraseSeed, guides, kPhraseSteps);
            const auto name = st.id + "_guide.mid";

            if (! emit (name, renderPlan (plan, 0, options, options.repeats), { "", "", "0.5", "0.5", std::to_string (kPhraseSeed), guideLabel (specs) }))
            {
                err << "cannot write " << name << '\n';
                return 2;
            }
        }

        std::string csv = csvHeader() + "\n";

        for (const auto& r : rows)
            csv += r.file + "," + r.style + "," + r.x + "," + r.y + "," + r.seed + "," + quoted (r.guide) + ",," + quoted ("") + "\n";

        std::ofstream f (dir.getChildFile ("audit.csv").getFullPathName().toStdString(), std::ios::binary | std::ios::trunc);
        f << csv;

        if (! f)
        {
            err << "cannot write audit.csv in " << dir.getFullPathName() << '\n';
            return 2;
        }

        written.push_back (dir.getChildFile ("audit.csv").getFullPathName().toStdString());
    }

    out << "Written " << written.size() << " files:\n";

    for (const auto& w : written)
        out << "  " << w << '\n';

    out << "\nWhat to listen for (SPEC-v3 7.2): is the anchor firm? Does the fill lead into the 1? Do the ghosts decorate or dirty?\n"
           "Does the dynamics breathe? Could a person play it? Is the style recognisable across the whole pad?\n"
           "In the drag file: any odd jumps? Mark each file in audit.csv: veredicto = bueno / regular / malo, and a note.\n";
    return 0;
}

int runAuditMain (const std::vector<std::string>& args, std::ostream& out, std::ostream& err)
{
    Options o;
    return parseArgs (args, o, err) ? runAudit (o, out, err) : 1;
}

} // namespace trado::audit
