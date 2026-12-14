#include "SongFileValidate.h"

#include "Roles.h"
#include "StyleValidate.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

namespace trado::songfile
{

using style::Code;
using style::Report;

namespace
{
std::string num (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%g", v);
    return buf;
}

std::string quote (const std::string& s) { return "\"" + s + "\""; }

std::string at (const std::string& base, int i) { return base + "[" + std::to_string (i) + "]"; }

bool hasControlCharacters (const std::string& s)
{
    return std::any_of (s.begin(), s.end(), [] (char c) { return static_cast<unsigned char> (c) < 0x20 || c == 0x7f; });
}

/** The grammar of a style's tags (StyleValidate.cpp): a-z, 0-9 and -, 1 to 24 characters. */
bool validTag (const std::string& tag)
{
    if (tag.empty() || tag.size() > style::kMaxTagLength)
        return false;

    return std::all_of (tag.begin(), tag.end(), [] (char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

constexpr const char* kInstrumentHelp = "a role (kick, snare, hat_open, kick_sub...) or \"name:\" followed by the row name (up to 16 bytes)";

/** An instrument key for comparing: a name matches without regard to case. */
std::string lowerKey (std::string key)
{
    for (auto& c : key)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

    return key;
}

struct Validator
{
    Validator (const SongFile& t, Report& r) : tpl (t), styles (embeddedLookup (t)), report (r) {}

    const SongFile& tpl;
    const StyleLookup styles;
    Report& report;

    void checkName (const std::string& path, const std::string& name, std::size_t maxBytes)
    {
        if (name.size() > maxBytes)
            report.error (Code::badName, path, "name is " + std::to_string (name.size()) + " bytes: maximum is " + std::to_string (maxBytes));
        else if (hasControlCharacters (name))
            report.error (Code::badName, path, "name contains control characters");
    }

    void checkUnit (const std::string& path, double v, const char* what)
    {
        if (! drummer::DrummerLimits::isValidUnit (v))
            report.error (Code::badRange, path, std::string (what) + " " + num (v) + " is invalid: must be between 0 and 1");
    }

    void checkInt (const std::string& path, int v, bool ok, const char* range)
    {
        if (! ok)
            report.error (Code::badGrooveSetting, path, std::to_string (v) + " is invalid: " + range);
    }

    void checkHeader()
    {
        if (tpl.name.empty())
            report.error (Code::missingName, "name", "missing name");
        else
            checkName ("name", tpl.name, kMaxNameBytes);

        if (! tpl.use.empty() && ! validTag (tpl.use))
            report.error (Code::badTag, "use", "invalid use " + quote (tpl.use) + ": single tag, only a-z, 0-9 and -, 1 to 24 characters");

        if (tpl.energy != 0 && (tpl.energy < kMinEnergy || tpl.energy > kMaxEnergy))
            report.error (Code::badRange, "energy", "energy " + std::to_string (tpl.energy) + " out of range: " + std::to_string (kMinEnergy) + " to " + std::to_string (kMaxEnergy));

        if (tpl.bpm != 0 && (tpl.bpm < kMinBpm || tpl.bpm > kMaxBpm))
            report.error (Code::badRange, "bpm", "bpm " + std::to_string (tpl.bpm) + " out of range: " + std::to_string (kMinBpm) + " to " + std::to_string (kMaxBpm));

        if (tpl.tags.size() > style::kMaxTags)
            report.error (Code::badTag, "tags", std::to_string (tpl.tags.size()) + " tags: maximum is " + std::to_string (style::kMaxTags));

        std::set<std::string> seen;

        for (std::size_t i = 0; i < tpl.tags.size(); ++i)
        {
            const auto& t = tpl.tags[i];

            if (! validTag (t))
                report.error (Code::badTag, at ("tags", static_cast<int> (i)), "invalid tag " + quote (t) + ": only a-z, 0-9 and -, 1 to 24 characters");
            else if (! seen.insert (t).second)
                report.error (Code::badTag, at ("tags", static_cast<int> (i)), "duplicate tag " + quote (t));
        }
    }

    void checkGroove (const std::string& path, const GrooveSpec& g)
    {
        checkInt (path + ".swing", g.swing, groove::isValidSwing (g.swing), "swing must be 50 to 75");
        checkInt (path + ".humanize_velocity", g.humanizeVelocity, groove::isValidHumanizeVelocity (g.humanizeVelocity), "must be 0 to 30");
        checkInt (path + ".humanize_timing_ms", g.humanizeTiming, groove::isValidHumanizeTiming (g.humanizeTiming), "must be 0 to 20 ms");
        checkInt (path + ".accent_velocity", g.accentVelocity, groove::isValidAccentVelocity (g.accentVelocity), "must be 1 to 127");
        checkInt (path + ".beat_emphasis", g.beatEmphasis, groove::isValidBeatEmphasis (g.beatEmphasis), "must be 0 to 20");
        checkInt (path + ".note_length", g.noteLength, notelen::isValid (g.noteLength), "must be 10 to 100 %");
        checkInt (path + ".flam_ms", g.flamTime, flam::isValidMs (g.flamTime), "must be 5 to 50 ms");

        if (rateFromLabel (g.rate) < 0)
        {
            std::string labels;

            for (const char* l : rate::kLabels)
                labels += (labels.empty() ? "" : ", ") + std::string (l);

            report.error (Code::badGrooveSetting, path + ".rate", "invalid rate " + quote (g.rate) + ": " + labels);
        }
    }

    void checkRecipe (const std::string& path, const RecipeSpec& r, int length)
    {
        const style::Style* st = nullptr;

        if (r.style.empty())
            report.error (Code::missingId, path + ".style", "missing style id");
        else if (! drummer::DrummerLimits::isValidStyleId (r.style))
            report.error (Code::badId, path + ".style", "invalid id " + quote (r.style) + ": only a-z, 0-9, _ and -, 1 to 64 characters");
        else if ((st = styles ? styles (r.style) : nullptr) == nullptr)
            report.error (Code::unknownStyle, path + ".style", "style " + quote (r.style) + " is not in the song's embedded styles");

        if (r.x)
            checkUnit (path + ".x", *r.x, "x");

        if (r.y)
            checkUnit (path + ".y", *r.y, "y");

        const std::uint32_t material = st != nullptr ? style::piecesWithMaterial (*st) : drummer::DrummerLimits::kAllPieces;
        std::uint32_t on = material;

        if (r.pieces)
        {
            on = 0;

            for (std::size_t i = 0; i < r.pieces->size(); ++i)
            {
                const auto& name = (*r.pieces)[i];
                const auto here = at (path + ".pieces", static_cast<int> (i));
                style::Piece p {};

                if (! style::pieceFromName (name, p))
                {
                    report.error (Code::unknownPiece, here, "unknown piece " + quote (name) + ": kick, snare, clap, rim, hihat, ride, crash, toms, or perc");
                    continue;
                }

                const auto bit = 1u << static_cast<int> (p);

                if ((on & bit) != 0)
                    report.error (Code::unknownPiece, here, "duplicate piece " + quote (name));
                else if ((material & bit) == 0)
                    report.warning (Code::pieceWithoutMaterial, here, "style has no material for " + quote (name) + ": will be silent");

                on |= bit;
            }
        }

        if (st != nullptr && (on & material) == 0)
            report.warning (Code::noPieces, path + ".pieces", "no sounding pieces: the part will be empty");

        for (const auto& [name, way] : r.ways)
        {
            const auto here = path + ".ways." + name;
            style::Piece p {};

            if (! style::pieceFromName (name, p))
                report.error (Code::unknownPiece, here, "unknown piece " + quote (name));
            else if (! drummer::DrummerLimits::isValidManner (way))
                report.error (Code::badRange, here, "invalid way " + num (way) + ": must be between -0.5 and 0.5");
        }

        Fill fill {};

        if (! fillFromName (r.fill, fill))
            report.error (Code::badFill, path + ".fill", "invalid fill " + quote (r.fill) + ": none, beat, half, or bar");
        else if (fill != Fill::none && length == kDefaultSteps)
            report.warning (Code::fillIgnored, path + ".fill", "a 16-step part does not play fills (Drummer only plays fills on 32 and 64 steps)");
    }

    void checkRows (const std::string& path, const std::vector<RowCells>& rows)
    {
        if (rows.size() > static_cast<std::size_t> (kMaxRows))
            report.error (Code::badRowId, path, std::to_string (rows.size()) + " rows: maximum is " + std::to_string (kMaxRows));

        std::set<std::string> seen;

        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            const auto& key = rows[i].instrument;
            const auto here = at (path, static_cast<int> (i)) + ".instrument";

            if (! rows[i].hasInstrument)
                continue; // absent: reported by the parser

            if (! isInstrumentKey (key))
                report.error (Code::badRowId, here, "invalid instrument " + quote (key) + ": " + kInstrumentHelp);
            else if (! seen.insert (lowerKey (key)).second)
                report.error (Code::badRowId, here, "duplicate instrument " + quote (key) + " in part");
        }
    }

    void checkLocks (const std::string& path, const std::vector<std::string>& locks)
    {
        std::set<std::string> seen;

        for (std::size_t i = 0; i < locks.size(); ++i)
        {
            const auto here = at (path, static_cast<int> (i));

            if (! isInstrumentKey (locks[i]))
                report.error (Code::badRowId, here, "invalid instrument " + quote (locks[i]) + ": " + kInstrumentHelp);
            else if (! seen.insert (lowerKey (locks[i])).second)
                report.error (Code::badRowId, here, "duplicate instrument " + quote (locks[i]) + " in locks");
        }
    }

    /** The track settings of the instruments: each instrument once. */
    void checkInstruments()
    {
        std::set<std::string> seen;

        for (std::size_t i = 0; i < tpl.instruments.size(); ++i)
        {
            const auto& spec = tpl.instruments[i];
            const auto here = at ("instruments", static_cast<int> (i)) + ".instrument";

            if (! spec.hasInstrument)
                continue; // absent: reported by the parser

            if (! isInstrumentKey (spec.instrument))
                report.error (Code::badRowId, here, "invalid instrument " + quote (spec.instrument) + ": " + kInstrumentHelp);
            else if (! seen.insert (lowerKey (spec.instrument)).second)
                report.error (Code::badRowId, here, "duplicate instrument " + quote (spec.instrument) + " in instruments");
        }
    }

    /** The song's own styles: each one with the rules of a factory style (style::validate, its issues under `styles[i]`) and each id once.
        An id that a factory style has is no error: inside the song the embedded one wins (D91). */
    void checkEmbedded()
    {
        std::set<std::string> seen;

        for (std::size_t i = 0; i < tpl.styles.size(); ++i)
        {
            const auto base = at ("styles", static_cast<int> (i));
            const auto& st = tpl.styles[i].style;
            Report inner;
            style::validate (st, inner);

            for (auto& issue : inner.issues)
                report.issues.push_back ({ issue.severity, issue.code, issue.path.empty() ? base : base + "." + issue.path, std::move (issue.message) });

            if (! st.id.empty() && ! seen.insert (st.id).second)
                report.error (Code::duplicateId, base + ".id", "duplicate id " + quote (st.id) + " among the song's embedded styles");
        }
    }

    void checkPart (const std::string& path, const PartSpec& p)
    {
        checkName (path + ".name", p.name, kMaxPartNameBytes);

        if (p.hasBars && (p.bars < 1 || p.bars > 64))
            report.error (Code::badPartLength, path + ".bars", "invalid bars " + std::to_string (p.bars) + ": 1 to 64 (omit bars for natural length)");

        if (p.hasLength && ! isValidNumSteps (p.length)) // absent: reported by the parser
            report.error (Code::badPartLength, path + ".length", "invalid length " + std::to_string (p.length) + ": 1 to 64 steps");

        if (! p.recipe.has_value() && ! p.rows.has_value())
            report.error (Code::badPart, path, "missing recipe (a Drummer part), rows (manual steps), or both");

        if (p.recipe && p.hasLength && ! isDrummerLength (p.length))
            report.error (Code::badPartLength, path + ".length", "a part with a Drummer recipe must be 16, 32, or 64 steps; other lengths are only for manual rows");

        if (p.recipe)
            checkRecipe (path + ".recipe", *p.recipe, p.length);

        if (p.rows)
            checkRows (path + ".rows", *p.rows);

        checkLocks (path + ".locks", p.locks);

        if (p.fillsWheel)
        {
            checkUnit (path + ".fillsWheel", *p.fillsWheel, "fillsWheel");
            Fill f {};

            if (p.recipe && drummer::DrummerLimits::isValidUnit (*p.fillsWheel) && fillFromName (p.recipe->fill, f) && f != fillOfWheel (*p.fillsWheel))
                report.warning (Code::fillIgnored, path + ".fillsWheel", "fillsWheel falls in a different zone than recipe.fill: fillsWheel takes precedence");
        }

        checkGroove (path + ".groove", p.groove);
    }

    void run()
    {
        if (tpl.schema != kSchema)
        {
            report.error (Code::unsupportedSchema, "schema", tpl.schema == 0 ? "missing schema (must be " + std::to_string (kSchema) + ")" : "unsupported schema " + std::to_string (tpl.schema) + ": must be " + std::to_string (kSchema));
            return;
        }

        if (tpl.type != kType)
        {
            report.error (Code::unsupportedType, "type", "unsupported type " + quote (tpl.type) + ": must be \"song\"");
            return;
        }

        checkHeader();
        checkEmbedded();
        checkInstruments();

        if (tpl.parts.empty() || tpl.parts.size() > static_cast<std::size_t> (kMaxParts))
            report.error (Code::badPartCount, "parts", std::to_string (tpl.parts.size()) + " parts: must have 1 to " + std::to_string (kMaxParts));

        for (std::size_t i = 0; i < tpl.parts.size(); ++i)
            checkPart (at ("parts", static_cast<int> (i)), tpl.parts[i]);
    }
};
} // namespace

void validate (const SongFile& t, Report& report)
{
    Validator (t, report).run();
}

} // namespace trado::songfile
