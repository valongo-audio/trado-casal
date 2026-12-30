#include "PatternState.h"

#include "Library.h"
#include "Rows.h"
#include "StyleParse.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace trado::state
{

namespace
{
    constexpr const char* kRootTag  = "TRADO";
    constexpr const char* kRowTag   = "ROW";

    /** Optional integer attribute: absent gives `fallback`; present it must be a plain non-negative integer within [lo, hi]. */
    bool parseOptionalInt (const juce::XmlElement& e, const char* name, int fallback, int lo, int hi, int& result)
    {
        if (! e.hasAttribute (name))
        {
            result = fallback;
            return true;
        }

        const auto text = e.getStringAttribute (name);

        if (text.isEmpty() || text.length() > 4 || ! text.containsOnly ("0123456789") || text.getIntValue() < lo || text.getIntValue() > hi)
            return false;

        result = text.getIntValue();
        return true;
    }

    /** Optional rate label ("1/16", "1/8T"...): absent gives `fallback`; present it must be one of the labels. */
    bool parseOptionalRate (const juce::XmlElement& e, int fallback, int& result)
    {
        if (! e.hasAttribute ("rate"))
        {
            result = fallback;
            return true;
        }

        const auto text = e.getStringAttribute ("rate");

        for (int r = 0; r < rate::kCount; ++r)
            if (text == rate::kLabels[static_cast<std::size_t> (r)])
            {
                result = r;
                return true;
            }

        return false;
    }

    constexpr const char* kPatternTag = "PATTERN";
    constexpr std::size_t kCellCount = static_cast<std::size_t> (kMaxRows * kMaxSteps);

    /** Cell values of one pattern as parsed from XML, one entry per row x step (row-major). */
    struct CellBuffers
    {
        std::array<bool, kCellCount> on {}, accents {}, flams {}, locks {};
        std::array<int, kCellCount> velocities {}, chances {}, repeats {}, conditions {}, offsets {}; // offsets: ms, E33

        CellBuffers()
        {
            velocities.fill (cell::kDefaultVelocity);
            chances.fill (cell::kDefaultChance);
            repeats.fill (cell::kDefaultRepeat);
        }

        std::uint32_t raw (int voice, int step) const noexcept
        {
            const auto i = static_cast<std::size_t> (voice * kMaxSteps + step);
            return cell::pack (on[i], velocities[i], chances[i], repeats[i]) | (accents[i] ? cell::kAccentMask : 0u)
                 | (flams[i] ? cell::kFlamMask : 0u) | (locks[i] ? cell::kLockMask : 0u) | (static_cast<std::uint32_t> (conditions[i]) << cell::kConditionShift)
                 | cell::packOffset (offsets[i]);
        }
    };

    /** The per-step value strings of `<ROW>` (also used by presets and the extra patterns): one element holds the 64 steps of a row. */
    void writeCells (juce::XmlElement& voice, const Pattern& pattern, int slot, int v)
    {
        std::array<std::uint32_t, kMaxSteps> raw {};

        for (int s = 0; s < kMaxSteps; ++s)
            raw[static_cast<std::size_t> (s)] = pattern.getRawAt (slot, v, s);

        writeRowCells (voice, raw);
    }

    /** Parses a space-separated list of up to 64 integers in [lo, hi] into `target` (voice `index`). Absent or short lists leave the defaults. */
    bool parseValueList (const juce::String& text, int maxDigits, int lo, int hi, std::array<int, kCellCount>& target, int index)
    {
        const auto tokens = juce::StringArray::fromTokens (text, " ", "");
        int next = 0;

        for (const auto& token : tokens)
        {
            if (next >= kMaxSteps)
                break; // extra values are ignored, like extra step characters

            if (token.isEmpty())
                continue; // repeated spaces

            if (token.length() > maxDigits || ! token.containsOnly ("0123456789") || token.getIntValue() < lo || token.getIntValue() > hi)
                return false;

            target[static_cast<std::size_t> (index * kMaxSteps + next++)] = token.getIntValue();
        }

        return true;
    }

    /** A signed integer in [lo, hi] as plain text: optional leading '-', then 1 to 3 digits (no '+', no spaces). */
    bool parseSignedToken (const juce::String& token, int lo, int hi, int& value)
    {
        const auto digits = token.startsWithChar ('-') ? token.substring (1) : token;

        if (digits.isEmpty() || digits.length() > 3 || ! digits.containsOnly ("0123456789"))
            return false;

        value = token.getIntValue();
        return value >= lo && value <= hi;
    }

    /** Optional signed integer attribute (the offset of a track, E33): absent gives `fallback`; present it must be a plain integer within [lo, hi]. */
    bool parseOptionalSignedInt (const juce::XmlElement& e, const char* name, int fallback, int lo, int hi, int& result)
    {
        if (! e.hasAttribute (name))
        {
            result = fallback;
            return true;
        }

        return parseSignedToken (e.getStringAttribute (name), lo, hi, result);
    }

    /** The signed twin of parseValueList: up to 64 integers in [lo, hi] separated by spaces (the offsets of the steps of a row, E33). */
    bool parseSignedValueList (const juce::String& text, int lo, int hi, std::array<int, kCellCount>& target, int index)
    {
        const auto tokens = juce::StringArray::fromTokens (text, " ", "");
        int next = 0;

        for (const auto& token : tokens)
        {
            if (next >= kMaxSteps)
                break;

            if (token.isEmpty())
                continue;

            if (! parseSignedToken (token, lo, hi, target[static_cast<std::size_t> (index * kMaxSteps + next)]))
                return false;

            ++next;
        }

        return true;
    }

    /** Parses the cell attributes of a `<ROW>` into `out`. A bad value fails (the caller rejects the whole input). "steps" is lenient
        (anything but "1" is off), the others strict; every one is optional, with the defaults a missing attribute always meant. */
    bool parseCells (const juce::XmlElement& voice, int index, CellBuffers& out)
    {
        const auto bits = voice.getStringAttribute ("steps");

        for (int s = 0; s < juce::jmin (bits.length(), kMaxSteps); ++s)
            out.on[static_cast<std::size_t> (index * kMaxSteps + s)] = (bits[s] == static_cast<juce::juce_wchar> ('1'));

        if (! parseValueList (voice.getStringAttribute ("vel"), 3, cell::kMinVelocity, cell::kMaxVelocity, out.velocities, index)
            || ! parseValueList (voice.getStringAttribute ("chance"), 3, cell::kMinChance, cell::kMaxChance, out.chances, index)
            || ! parseValueList (voice.getStringAttribute ("rep"), 3, cell::kMinRepeat, cell::kMaxRepeat, out.repeats, index)
            || ! parseValueList (voice.getStringAttribute ("cond"), 2, 0, condition::kCount - 1, out.conditions, index)
            || ! parseSignedValueList (voice.getStringAttribute ("ofs"), nudge::kMinMs, nudge::kMaxMs, out.offsets, index))
            return false;

        for (auto [name, target] : { std::pair<const char*, std::array<bool, kCellCount>*> { "acc", &out.accents },
                                      std::pair<const char*, std::array<bool, kCellCount>*> { "flam", &out.flams },
                                      std::pair<const char*, std::array<bool, kCellCount>*> { "clk", &out.locks } })
        {
            const auto text = voice.getStringAttribute (name);

            if (! text.containsOnly ("01"))
                return false;

            for (int s = 0; s < juce::jmin (text.length(), kMaxSteps); ++s)
                (*target)[static_cast<std::size_t> (index * kMaxSteps + s)] = (text[s] == static_cast<juce::juce_wchar> ('1'));
        }

        return true;
    }

    /** Is pattern `slot` indistinguishable from a new one (empty cells, 16 steps, no name, zero CC lanes)? Such patterns are not written. */
    bool isPristine (const Pattern& pattern, int slot)
    {
        if (pattern.getNumStepsAt (slot) != kDefaultSteps || ! pattern.getPatternName (slot).empty() || pattern.hasAnyCcDataAt (slot))
            return false;

        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                if (pattern.getRawAt (slot, v, s) != cell::kDefault)
                    return false;

        return true;
    }

    // --- CC automation lanes  ---------------------------------------------------------------------------------------

    constexpr const char* kCcTag = "CC";
    constexpr const char* kCcDataTag = "CCDATA";

    using CcConfigs = std::array<cc::LaneConfig, static_cast<std::size_t> (cc::kNumLanes)>;
    using CcSlotValues = std::array<std::array<std::uint8_t, static_cast<std::size_t> (kMaxSteps)>, static_cast<std::size_t> (cc::kNumLanes)>;

    void writeCcConfigs (juce::XmlElement& root, const Pattern& pattern)
    {
        for (int lane = 0; lane < cc::kNumLanes; ++lane)
        {
            const auto cfg = pattern.getCcLaneConfig (lane);

            if (cfg == cc::defaultConfig (lane))
                continue;

            auto* e = root.createNewChildElement (kCcTag);
            e->setAttribute ("lane", lane);
            e->setAttribute ("enabled", cfg.enabled ? 1 : 0);
            e->setAttribute ("cc", cfg.ccNumber);
            e->setAttribute ("ch", cfg.channel);
            e->setAttribute ("mode", cc::modeToName (cfg.mode));
            e->setAttribute ("length", cfg.length);
        }
    }

    void writeCcDataForSlot (juce::XmlElement& parent, const Pattern& pattern, int slot)
    {
        for (int lane = 0; lane < cc::kNumLanes; ++lane)
        {
            if (! pattern.hasCcDataAt (slot, lane))
                continue;

            auto* e = parent.createNewChildElement (kCcDataTag);
            e->setAttribute ("lane", lane);
            juce::String list;
            list.preallocateBytes (static_cast<std::size_t> (kMaxSteps) * 4);

            for (int s = 0; s < kMaxSteps; ++s)
            {
                if (s > 0)
                    list += ' ';

                list += juce::String (pattern.getCcValueAt (slot, lane, s));
            }

            e->setAttribute ("values", list);
        }
    }

    bool parseCcConfigs (const juce::XmlElement& root, CcConfigs& out)
    {
        for (int lane = 0; lane < cc::kNumLanes; ++lane)
            out[static_cast<std::size_t> (lane)] = cc::defaultConfig (lane);

        std::array<bool, static_cast<std::size_t> (cc::kNumLanes)> seen {};

        for (auto* e : root.getChildWithTagNameIterator (kCcTag))
        {
            int lane = 0;

            if (! e->hasAttribute ("lane") || ! parseOptionalInt (*e, "lane", 0, 0, cc::kNumLanes - 1, lane) || seen[static_cast<std::size_t> (lane)])
                return false;

            seen[static_cast<std::size_t> (lane)] = true;
            auto cfg = cc::defaultConfig (lane);
            int enabled = 0;

            if (! parseOptionalInt (*e, "enabled", 0, 0, 1, enabled)
                || ! parseOptionalInt (*e, "cc", cfg.ccNumber, cc::kMinNumber, cc::kMaxNumber, cfg.ccNumber)
                || ! parseOptionalInt (*e, "ch", cc::kFollowGlobalChannel, cc::kFollowGlobalChannel, 16, cfg.channel)
                || ! parseOptionalInt (*e, "length", cc::kFollowPartLength, cc::kFollowPartLength, kMaxSteps, cfg.length))
                return false;

            if (e->hasAttribute ("mode"))
            {
                const auto modeStr = e->getStringAttribute ("mode");

                if (modeStr == "latch")
                    cfg.mode = cc::Mode::latch;
                else if (modeStr == "slide")
                    cfg.mode = cc::Mode::slide;
                else
                    return false;
            }

            cfg.enabled = (enabled != 0);

            if (! cc::isValidConfig (cfg))
                return false;

            out[static_cast<std::size_t> (lane)] = cfg;
        }

        return true;
    }

    bool parseCcDataForParent (const juce::XmlElement& parent, CcSlotValues& out)
    {
        for (auto& laneVals : out)
            laneVals.fill (static_cast<std::uint8_t> (cc::kDefaultValue));

        std::array<bool, static_cast<std::size_t> (cc::kNumLanes)> seen {};

        for (auto* e : parent.getChildWithTagNameIterator (kCcDataTag))
        {
            int lane = 0;

            if (! e->hasAttribute ("lane") || ! parseOptionalInt (*e, "lane", 0, 0, cc::kNumLanes - 1, lane) || seen[static_cast<std::size_t> (lane)])
                return false;

            seen[static_cast<std::size_t> (lane)] = true;
            const auto tokens = juce::StringArray::fromTokens (e->getStringAttribute ("values"), " ", "");
            int next = 0;

            for (const auto& token : tokens)
            {
                if (next >= kMaxSteps)
                    break;

                if (token.isEmpty())
                    continue;

                if (token.length() > 3 || ! token.containsOnly ("0123456789")
                    || token.getIntValue() < cc::kMinValue || token.getIntValue() > cc::kMaxValue)
                    return false;

                out[static_cast<std::size_t> (lane)][static_cast<std::size_t> (next++)] = static_cast<std::uint8_t> (token.getIntValue());
            }
        }

        return true;
    }

    /** A pattern name from XML: control characters and over-long names are cut by Pattern::setPatternName; here only reject non-text. */
    std::string nameFromXml (const juce::XmlElement& e) { return e.getStringAttribute ("name").toStdString(); }

    void publish (Pattern& pattern, int slot, const CellBuffers& cells)
    {
        for (int v = 0; v < kMaxRows; ++v)
            for (int s = 0; s < kMaxSteps; ++s)
                pattern.setRawAt (slot, v, s, cells.raw (v, s));
    }

    // --- Groove of a part  -------------------------------------------------------------------------------------------

    constexpr const char* kGrooveTag = "GROOVE";

    /** The groove attributes (the seven values and the pattern rate, E31.10), every one written. */
    void writeGrooveAttributes (juce::XmlElement& e, const groove::Settings& g)
    {
        e.setAttribute ("swing", g.swing);
        e.setAttribute ("humvel", g.humanizeVelocity);
        e.setAttribute ("humtime", g.humanizeTiming);
        e.setAttribute ("accvel", g.accentVelocity);
        e.setAttribute ("beatemph", g.beatEmphasis);
        e.setAttribute ("notelen", g.noteLength);
        e.setAttribute ("flamtime", g.flamTime);
        e.setAttribute ("rate", rate::kLabels[static_cast<std::size_t> (g.patternRate)]);
    }

    /** The groove attributes of `e`, each optional (absent = its default). False = a value out of range or a rate that is not a label: reject the whole file. */
    bool parseGrooveAttributes (const juce::XmlElement& e, groove::Settings& g)
    {
        return parseOptionalInt (e, "swing", groove::kDefaultSwing, groove::kMinSwing, groove::kMaxSwing, g.swing)
            && parseOptionalInt (e, "humvel", groove::kDefaultHumanizeVelocity, 0, groove::kMaxHumanizeVelocity, g.humanizeVelocity)
            && parseOptionalInt (e, "humtime", groove::kDefaultHumanizeTiming, 0, groove::kMaxHumanizeTiming, g.humanizeTiming)
            && parseOptionalInt (e, "accvel", groove::kDefaultAccentVelocity, groove::kMinAccentVelocity, groove::kMaxAccentVelocity, g.accentVelocity)
            && parseOptionalInt (e, "beatemph", groove::kDefaultBeatEmphasis, 0, groove::kMaxBeatEmphasis, g.beatEmphasis)
            && parseOptionalInt (e, "notelen", notelen::kDefault, notelen::kMin, notelen::kMax, g.noteLength)
            && parseOptionalInt (e, "flamtime", flam::kDefaultMs, flam::kMinMs, flam::kMaxMs, g.flamTime)
            && parseOptionalRate (e, rate::kDefault, g.patternRate)
            && groove::isValid (g);
    }

    using Grooves = std::array<groove::Settings, static_cast<std::size_t> (kNumPatterns)>;

    /** One `<GROOVE slot= .../>` child of `root` per part below `count` whose groove is not the default (absent = the default). */
    void writeGrooves (juce::XmlElement& root, const Pattern& pattern, int count)
    {
        for (int slot = 0; slot < count; ++slot)
            if (const auto g = pattern.getGrooveAt (slot); g != groove::Settings {})
            {
                auto* e = root.createNewChildElement (kGrooveTag);
                e->setAttribute ("slot", slot);
                writeGrooveAttributes (*e, g);
            }
    }

    /** The GROOVE children of `root` into `out` (the parts without one get the default). False = a GROOVE without a slot, a slot out of
        [0, count) or repeated, or a value out of range: reject the whole file. */
    bool parseGrooves (const juce::XmlElement& root, int count, Grooves& out)
    {
        out.fill (groove::Settings {});
        std::array<bool, static_cast<std::size_t> (kNumPatterns)> seen {};

        for (auto* e : root.getChildWithTagNameIterator (kGrooveTag))
        {
            int slot = 0;

            if (! e->hasAttribute ("slot") || ! parseOptionalInt (*e, "slot", 0, 0, count - 1, slot) || seen[static_cast<std::size_t> (slot)]
                || ! parseGrooveAttributes (*e, out[static_cast<std::size_t> (slot)]))
                return false;

            seen[static_cast<std::size_t> (slot)] = true;
        }

        return true;
    }

    // --- Drummer  ------------------------------------------------------------------------------------

    using drummer::DrummerState;

    constexpr const char* kDrummerTag = "DRUMMER";
    constexpr const char* kRecipeTag = "RECIPE";
    constexpr const char* kStyleTag = "STYLE";
    constexpr const char* kUnmappedTag = "UNMAPPED";
    constexpr const char* kUnmappedPartTag = "PART";

    /** The Drummer lock mask of part `slot` (0-based, like the PATTERN element's "slot"): "locks0".."locks31". */
    juce::String lockAttribute (int slot) { return "locks" + juce::String (slot); }

    /** The Fills wheel of part `slot`: "fills0".."fills31", written only when not 0. */
    juce::String fillsAttribute (int slot) { return "fills" + juce::String (slot); }

    juce::String mannerAttribute (int piece) { return juce::String ("manner_") + style::kPieceNames[static_cast<std::size_t> (piece)]; }

    /** The shortest fixed-point text that reads back as exactly `v` (JUCE writes and reads numbers in the C locale), else 17-digit scientific. */
    juce::String formatDouble (double v)
    {
        for (int places = 1; places <= 17; ++places)
        {
            juce::String text (v, places);

            if (DrummerState::sameValue (text.getDoubleValue(), v))
                return text;
        }

        return juce::String (v, 17, true);
    }

    /** -?digits(.digits)?([eE][+-]?digits)? and nothing else (no spaces, "nan", "inf", ".5" or "1."). */
    bool isPlainDecimal (const juce::String& text)
    {
        if (text.isEmpty() || text.length() > 40)
            return false;

        auto p = text.getCharPointer();

        auto digits = [&p]
        {
            int n = 0;

            while (*p >= '0' && *p <= '9')
            {
                ++p;
                ++n;
            }

            return n;
        };

        if (*p == '-')
            ++p;

        if (digits() == 0)
            return false;

        if (*p == '.')
        {
            ++p;

            if (digits() == 0)
                return false;
        }

        if (*p == 'e' || *p == 'E')
        {
            ++p;

            if (*p == '+' || *p == '-')
                ++p;

            if (digits() == 0)
                return false;
        }

        return p.isEmpty();
    }

    /** Optional decimal attribute: absent gives `fallback`; present it must be a plain decimal within [lo, hi]. */
    bool parseOptionalDouble (const juce::XmlElement& e, const char* name, double fallback, double lo, double hi, double& result)
    {
        if (! e.hasAttribute (name))
        {
            result = fallback;
            return true;
        }

        const auto text = e.getStringAttribute (name);

        if (! isPlainDecimal (text))
            return false;

        const double v = text.getDoubleValue();

        if (! std::isfinite (v) || v < lo || v > hi)
            return false;

        result = v;
        return true;
    }

    /** Optional unsigned attribute of up to 20 digits: absent gives `fallback`; present it must be digits only, at most `hi` (no overflow). */
    bool parseOptionalUnsigned (const juce::XmlElement& e, const char* name, std::uint64_t fallback, std::uint64_t hi, std::uint64_t& result)
    {
        if (! e.hasAttribute (name))
        {
            result = fallback;
            return true;
        }

        const auto text = e.getStringAttribute (name);

        if (text.isEmpty() || text.length() > 20 || ! text.containsOnly ("0123456789"))
            return false;

        std::uint64_t v = 0;

        for (auto p = text.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const auto digit = static_cast<std::uint64_t> (*p - '0');

            if (v > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
                return false; // overflow

            v = v * 10 + digit;
        }

        if (v > hi)
            return false;

        result = v;
        return true;
    }

    /** The recipe of one part: `<RECIPE slot= style= complexity= intensity= seed= pieces= manner_<piece>=/>`, every attribute but the slot
        optional (absent = the default). False = invalid: reject the state. */
    bool parseRecipe (const juce::XmlElement& e, drummer::Recipe& out)
    {
        out = drummer::Recipe {};
        out.style = e.getStringAttribute ("style").toStdString();

        std::uint64_t seed = 0, pieces = 0;

        if (! DrummerState::isValidStyleId (out.style)
            || ! parseOptionalDouble (e, "complexity", DrummerState::kDefaultComplexity, 0.0, 1.0, out.complexity)
            || ! parseOptionalDouble (e, "intensity", DrummerState::kDefaultIntensity, 0.0, 1.0, out.intensity)
            || ! parseOptionalUnsigned (e, "seed", DrummerState::kDefaultSeed, std::numeric_limits<std::uint64_t>::max(), seed)
            || ! parseOptionalUnsigned (e, "pieces", 0, DrummerState::kAllPieces, pieces))
            return false;

        out.seed = seed;
        out.pieces = static_cast<std::uint32_t> (pieces);

        for (int p = 0; p < style::kNumPieces; ++p)
            if (! parseOptionalDouble (e, mannerAttribute (p).toRawUTF8(), 0.0, -DrummerState::kMannerLimit, DrummerState::kMannerLimit,
                                       out.manners[static_cast<std::size_t> (p)]))
                return false;

        return out.isValid();
    }

    /** Reads the optional DRUMMER element of the root into `out` (the default when absent): `advanced`, `locks<n>` and `fills<n>` as attributes,
        and one RECIPE child per part that has one (n and `slot` are 0-based, like the PATTERN element's "slot"). A part without a RECIPE is
        manual. False = invalid (two DRUMMER elements, a RECIPE without a slot, out of range or repeated, any value out of range): reject the state. */
    bool parseDrummer (const juce::XmlElement& root, DrummerState& out)
    {
        out = DrummerState {};
        const juce::XmlElement* element = nullptr;

        for (auto* e : root.getChildWithTagNameIterator (kDrummerTag))
        {
            if (element != nullptr)
                return false; // two of them

            element = e;
        }

        if (element == nullptr)
            return true;

        const auto& e = *element;
        std::uint64_t advanced = 0;

        if (! parseOptionalUnsigned (e, "advanced", 0, 1, advanced))
            return false;

        out.advanced = advanced != 0;

        for (int slot = 0; slot < kNumPatterns; ++slot)
        {
            std::uint64_t mask = 0;

            if (! parseOptionalUnsigned (e, lockAttribute (slot).toRawUTF8(), 0, DrummerState::kAllRows, mask))
                return false;

            out.locks[static_cast<std::size_t> (slot)] = static_cast<std::uint32_t> (mask);

            if (! parseOptionalDouble (e, fillsAttribute (slot).toRawUTF8(), DrummerState::kDefaultFills, 0.0, 1.0, out.fills[static_cast<std::size_t> (slot)]))
                return false;
        }

        std::array<bool, static_cast<std::size_t> (kNumPatterns)> seen {};

        for (auto* r : e.getChildWithTagNameIterator (kRecipeTag))
        {
            std::uint64_t slot = 0;

            if (! r->hasAttribute ("slot") || ! parseOptionalUnsigned (*r, "slot", 0, kNumPatterns - 1, slot) || seen[static_cast<std::size_t> (slot)])
                return false;

            seen[static_cast<std::size_t> (slot)] = true;

            if (! parseRecipe (*r, out.recipes[static_cast<std::size_t> (slot)]))
                return false;
        }

        // The song's own styles: the text of a valid style each, each id once. One that does not read rejects the state, like any bad value.
        std::set<std::string> ids;

        for (auto* st : e.getChildWithTagNameIterator (kStyleTag))
        {
            const auto text = st->getAllSubText().toStdString();
            const auto parsed = style::parseAndValidate (text);

            if (! parsed.parsed || parsed.report.numErrors() > 0 || ! ids.insert (parsed.style.id).second)
                return false;

            std::uint64_t kept = 0;

            if (! parseOptionalUnsigned (*st, "kept", 0, 1, kept))
                return false;

            out.songStyles.push_back (text);

            if (kept != 0)
                out.keptStyles.push_back (parsed.style.id);
        }

        // The instruments of the song that no row carries: `<UNMAPPED instrument= (settings) lockedParts=>` with a `<PART slot= (cells)/>` per part they hold.
        for (auto* u : e.getChildWithTagNameIterator (kUnmappedTag))
        {
            UnmappedInstrument in;
            in.key = u->getStringAttribute ("instrument").toStdString();
            std::uint64_t locked = 0;

            if (! isInstrumentKey (in.key) || ! parseTrackSettings (*u, in.settings) || ! parseOptionalUnsigned (*u, "lockedParts", 0, 0xFFFFFFFFull, locked)
                || out.unmapped.size() >= static_cast<std::size_t> (kMaxRows) * 2)
                return false;

            for (const auto& other : out.unmapped)
                if (other.key.size() == in.key.size() && juce::String (other.key).equalsIgnoreCase (juce::String (in.key)))
                    return false; // each instrument once

            in.lockedParts = static_cast<std::uint32_t> (locked);
            std::array<bool, static_cast<std::size_t> (kNumPatterns)> seenSlot {};

            for (auto* c : u->getChildWithTagNameIterator (kUnmappedPartTag))
            {
                std::uint64_t slot = 0;
                UnmappedInstrument::PartCells cells;

                if (! c->hasAttribute ("slot") || ! parseOptionalUnsigned (*c, "slot", 0, kNumPatterns - 1, slot) || seenSlot[static_cast<std::size_t> (slot)]
                    || ! parseRowCells (*c, cells.raw))
                    return false;

                seenSlot[static_cast<std::size_t> (slot)] = true;
                cells.slot = static_cast<int> (slot);
                in.parts.push_back (cells);
            }

            std::sort (in.parts.begin(), in.parts.end(), [] (const UnmappedInstrument::PartCells& a, const UnmappedInstrument::PartCells& b) { return a.slot < b.slot; });
            out.unmapped.push_back (std::move (in));
        }

        // A recipe names one of the song's styles and nothing else.
        for (const auto& r : out.recipes)
            if (r.hasStyle() && ids.count (r.style) == 0)
                return false;

        return out.isValid();
    }

    void writeRecipe (juce::XmlElement& drummer, int slot, const drummer::Recipe& r)
    {
        auto* e = drummer.createNewChildElement (kRecipeTag);
        e->setAttribute ("slot", slot);

        if (r.hasStyle())
            e->setAttribute ("style", juce::String::fromUTF8 (r.style.c_str()));

        e->setAttribute ("complexity", formatDouble (r.complexity));
        e->setAttribute ("intensity", formatDouble (r.intensity));
        e->setAttribute ("seed", juce::String (static_cast<juce::uint64> (r.seed)));
        e->setAttribute ("pieces", static_cast<int> (r.pieces));

        for (int p = 0; p < style::kNumPieces; ++p)
            e->setAttribute (mannerAttribute (p), formatDouble (r.manners[static_cast<std::size_t> (p)]));
    }

    void writeDrummer (juce::XmlElement& root, const DrummerState& d)
    {
        auto* e = root.createNewChildElement (kDrummerTag);
        e->setAttribute ("advanced", d.advanced ? 1 : 0);

        for (int slot = 0; slot < kNumPatterns; ++slot) // written only when set (absent = 0)
        {
            if (d.locks[static_cast<std::size_t> (slot)] != 0)
                e->setAttribute (lockAttribute (slot), juce::String (static_cast<juce::uint32> (d.locks[static_cast<std::size_t> (slot)]))); // up to 32 bits: not an int

            if (d.fills[static_cast<std::size_t> (slot)] > 0.0)
                e->setAttribute (fillsAttribute (slot), formatDouble (d.fills[static_cast<std::size_t> (slot)]));
        }

        // One RECIPE per part whose recipe is not the default: a manual part that never had one writes nothing.
        for (int slot = 0; slot < kNumPatterns; ++slot)
            if (const auto& r = d.recipe (slot); ! r.isDefault())
                writeRecipe (*e, slot, r);

        // The song's own styles, each as the text of its JSON. A recipe names one of them and nothing else: choosing a style copies it, so this
        // only completes a state that did not (a recipe of a factory style that never went through the copy), rather than write a project that cannot be read.
        auto styles = d.songStyles;

        for (const auto& r : d.recipes)
        {
            if (! r.hasStyle() || std::any_of (styles.begin(), styles.end(), [&r] (const std::string& t) { return style::parseStyle (t).style.id == r.style; }))
                continue;

            if (const auto text = style::factoryStyleText (r.style); ! text.empty())
                styles.push_back (text);
        }

        for (const auto& text : styles)
        {
            auto* st = e->createNewChildElement (kStyleTag);
            const auto id = style::parseStyle (text).style.id;

            if (std::find (d.keptStyles.begin(), d.keptStyles.end(), id) != d.keptStyles.end())
                st->setAttribute ("kept", 1); // it came in a song file: a saved song always carries it

            st->addTextElement (juce::String::fromUTF8 (text.c_str(), static_cast<int> (text.size())));
        }

        // The instruments without a row.
        for (const auto& in : d.unmapped)
        {
            auto* u = e->createNewChildElement (kUnmappedTag);
            u->setAttribute ("instrument", juce::String::fromUTF8 (in.key.c_str()));
            writeTrackSettings (*u, in.settings);

            if (in.lockedParts != 0)
                u->setAttribute ("lockedParts", juce::String (static_cast<juce::uint32> (in.lockedParts)));

            for (const auto& c : in.parts)
            {
                auto* part = u->createNewChildElement (kUnmappedPartTag);
                part->setAttribute ("slot", c.slot);
                writeRowCells (*part, c.raw);
            }
        }
    }
}


namespace
{
/** The attributes that name a row in the state: its id, the note it plays, its name, its icon and its roles. */
void writeRowIdentity (juce::XmlElement& row, const Pattern& pattern, int v)
{
    row.setAttribute ("id", pattern.getRowId (v));
    row.setAttribute ("note", pattern.getNote (v));

    if (! pattern.getRowName (v).empty())
        row.setAttribute ("name", juce::String::fromUTF8 (pattern.getRowName (v).c_str()));

    row.setAttribute ("icon", rowIconName (pattern.getRowIcon (v)));

    if (pattern.getRole (v) != Pattern::kNoRole)
        row.setAttribute ("role", style::roleNames (pattern.getRoles (v)).c_str());
}

/** The icon of a role's default row: what a row that names a role but no icon gets. */
IconId defaultIconForRole (int role) noexcept
{
    return role >= 0 && role < style::kNumRoles ? style::roleDefaults (role).icon : IconId::tomLow;
}

/** "kick", "tom6 tom5"... (the main role first, D122). Absent gives none. False = an empty list, a name that is not a role, a repeated one or a space too many. */
bool parseOptionalRoles (const juce::XmlElement& e, style::RoleList& roles)
{
    roles = {};
    return ! e.hasAttribute ("role") || style::rolesFromNames (e.getStringAttribute ("role").toStdString(), roles);
}

/** "kick", "tomLow"... Absent gives `fallback`. False = a name that is not a row icon. */
bool parseOptionalIcon (const juce::XmlElement& e, IconId fallback, IconId& icon)
{
    icon = fallback;

    if (! e.hasAttribute ("icon"))
        return true;

    return rowIconFromName (e.getStringAttribute ("icon").toStdString(), icon);
}
} // namespace

namespace
{
void writeState (const Pattern& pattern, const DrummerState* drummerState, juce::MemoryBlock& dest)
{
    juce::XmlElement root (kRootTag);
    root.setAttribute ("version", kVersion);
    root.setAttribute ("numSteps", pattern.getNumStepsAt (0)); // part 0, as in states saved before there was more than one part
    root.setAttribute ("channel", pattern.getMidiChannel());
    root.setAttribute ("sync", pattern.getHostSync() ? 1 : 0);

    if (pattern.getGenerateDensity() != gendensity::kDefault)
        root.setAttribute ("gendensity", pattern.getGenerateDensity());

    root.setAttribute ("inenabled", pattern.getInputEnabled() ? 1 : 0);
    root.setAttribute ("inchannel", pattern.getInputChannel());
    root.setAttribute ("inbase", pattern.getInputBase());
    root.setAttribute ("active", pattern.getSelectedPattern());

    // How many parts exist. Never fewer than the last part that holds something, so a hand-built pattern round-trips.
    int parts = pattern.getNumParts();

    for (int slot = kNumPatterns - 1; slot >= parts; --slot)
        if (! isPristine (pattern, slot))
        {
            parts = slot + 1;
            break;
        }

    root.setAttribute ("parts", parts);
    root.setAttribute ("switch", pattern.getSwitchMode());
    root.setAttribute ("songMode", pattern.getSongMode() ? 1 : 0); // E61.7
    root.setAttribute ("linkSend", pattern.getSendToCasal() ? 1 : 0); // E61.11

    // The bars of each part in Song mode, up to the last part that has them: "8,0,4" (0 = natural). Absent = all natural.
    {
        int lastWithBars = -1;

        for (int slot = 0; slot < kNumPatterns; ++slot)
            if (pattern.getPartBarsAt (slot) > 0)
                lastWithBars = slot;

        if (lastWithBars >= 0)
        {
            juce::StringArray bars;

            for (int slot = 0; slot <= lastWithBars; ++slot)
                bars.add (juce::String (pattern.getPartBarsAt (slot)));

            root.setAttribute ("bars", bars.joinIntoString (","));
        }
    }

    if (! pattern.getPatternName (0).empty())
        root.setAttribute ("name", juce::String::fromUTF8 (pattern.getPatternName (0).c_str()));

    for (int v = 0, rows = pattern.getNumRows(); v < rows; ++v)
    {
        auto* voice = root.createNewChildElement (kRowTag);
        writeRowIdentity (*voice, pattern, v); // id, note, name, icon, role
        voice->setAttribute ("mute", pattern.getMute (v) ? 1 : 0);
        voice->setAttribute ("solo", pattern.getSolo (v) ? 1 : 0);

        // Own rate only when the track does not follow the part's; direction, rotation and visibility always.
        if (pattern.getTrackRate (v) != rate::kFollowPattern)
            voice->setAttribute ("rate", rate::kLabels[static_cast<std::size_t> (pattern.getTrackRate (v))]);

        voice->setAttribute ("dir", pattern.getDirection (v));
        voice->setAttribute ("rot", pattern.getRotation (v));
        voice->setAttribute ("hidden", pattern.getHidden (v) ? 1 : 0);

        // Choke group (0 = none), always written so that "none" survives a change of the table's defaults.
        voice->setAttribute ("choke", pattern.getChoke (v));

        // Own note length only when the track does not follow the one of each part (absent = follow).
        if (pattern.getTrackNoteLength (v) != notelen::kFollowGlobal)
            voice->setAttribute ("len", pattern.getTrackNoteLength (v));

        // Own length  only when the track does not follow the pattern's (absent = follow). Not "len": that is the note length.
        if (pattern.getTrackLength (v) != tracklen::kFollowPattern)
            voice->setAttribute ("tracklen", pattern.getTrackLength (v));

        // Own level only when it is not the default 100 % (absent = 100).
        if (pattern.getLevel (v) != level::kDefault)
            voice->setAttribute ("level", pattern.getLevel (v));

        // Own swing  only when the track does not follow the one of each part (absent = Auto).
        if (pattern.getTrackSwing (v) != groove::kFollowGlobalSwing)
            voice->setAttribute ("swing", pattern.getTrackSwing (v));

        // Own time offset  only when it is not 0 ms (absent = 0). Signed.
        if (pattern.getTrackOffset (v) != nudge::kDefaultMs)
            voice->setAttribute ("offset", pattern.getTrackOffset (v));

        // Own MIDI channel  only when the track does not follow the instance's (absent = follow).
        if (pattern.getTrackChannel (v) != trkchan::kFollow)
            voice->setAttribute ("ch", pattern.getTrackChannel (v));

        // The lock is only written when set (absent = unlocked).
        if (pattern.getLocked (v))
            voice->setAttribute ("lock", 1);

        writeCells (*voice, pattern, 0, v); // part 0 lives in the root's ROW elements
    }

    // CC automation lanes: global config and part 0 step values.
    writeCcConfigs (root, pattern);
    writeCcDataForSlot (root, pattern, 0);

    // Parts 2..32: one PATTERN element each, only when they differ from a new pattern.
    for (int slot = 1; slot < kNumPatterns; ++slot)
    {
        if (isPristine (pattern, slot))
            continue;

        auto* extra = root.createNewChildElement (kPatternTag);
        extra->setAttribute ("slot", slot);
        extra->setAttribute ("numSteps", pattern.getNumStepsAt (slot));

        if (! pattern.getPatternName (slot).empty())
            extra->setAttribute ("name", juce::String::fromUTF8 (pattern.getPatternName (slot).c_str()));

        for (int v = 0, rows = pattern.getNumRows(); v < rows; ++v)
        {
            auto* voice = extra->createNewChildElement (kRowTag);
            voice->setAttribute ("id", pattern.getRowId (v));
            writeCells (*voice, pattern, slot, v);
        }

        writeCcDataForSlot (*extra, pattern, slot);
    }

    // The groove of every part: one GROOVE element per part whose groove is not the default, whatever the number of parts.
    writeGrooves (root, pattern, kNumPatterns);

    // The Drummer (decision 48): only when it differs from the default, so a project that never used it stays as before.
    if (drummerState != nullptr && ! drummerState->isDefault())
        writeDrummer (root, *drummerState);

    // The current song: its name, whether it is a factory one, and the fingerprint of the project as loaded or saved.
    if (drummerState != nullptr && ! drummerState->song.name.empty())
    {
        root.setAttribute ("song", juce::String::fromUTF8 (drummerState->song.name.c_str()));
        root.setAttribute ("songFactory", drummerState->song.factory ? 1 : 0);
        root.setAttribute ("songSaved", juce::String (static_cast<juce::uint64> (drummerState->song.savedFingerprint)));

        if (! drummerState->song.file.empty()) // optional too: the file Save writes
            root.setAttribute ("songFile", juce::String::fromUTF8 (drummerState->song.file.c_str()));

        if (drummerState->song.unfiled) // optional, so a project without it loads as before
            root.setAttribute ("songUnfiled", 1);
    }

    // What the current song says about itself (also a song without a name yet), optional too.
    if (drummerState != nullptr && ! drummerState->song.meta.empty())
    {
        const auto& meta = drummerState->song.meta;
        auto header = std::make_unique<juce::DynamicObject>();
        juce::Array<juce::var> tags;

        for (const auto& tag : meta.tags)
            tags.add (juce::String::fromUTF8 (tag.c_str()));

        header->setProperty ("description", juce::String::fromUTF8 (meta.description.c_str()));
        header->setProperty ("use", juce::String::fromUTF8 (meta.use.c_str()));
        header->setProperty ("energy", meta.energy);
        header->setProperty ("bpm", meta.bpm);
        header->setProperty ("tags", tags);
        root.setAttribute ("songHeader", juce::JSON::toString (juce::var (header.release()), true));
    }

    const auto text = root.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
    dest.replaceAll (text.toRawUTF8(), text.getNumBytesAsUTF8());
}

bool readState (Pattern& pattern, DrummerState* drummerState, const void* data, int sizeInBytes, juce::String* errorOut = nullptr)
{
    const auto fail = [errorOut] (const juce::String& reason)
    {
        if (errorOut != nullptr)
            *errorOut = reason;
        return false;
    };

    if (data == nullptr || sizeInBytes <= 0)
        return fail ("empty state payload");

    auto xml = juce::parseXML (juce::String::fromUTF8 (static_cast<const char*> (data), sizeInBytes));

    if (xml == nullptr)
        return fail ("malformed XML");

    if (! xml->hasTagName (kRootTag))
        return fail ("unexpected root tag");

    if (! xml->hasAttribute ("version"))
        return fail ("missing state version");

    // Only the current version is read; there is no migration (D156).
    int rawVersion = 0;
    if (! parseOptionalInt (*xml, "version", 0, kVersion, kVersion, rawVersion))
        return fail ("unsupported state version " + xml->getStringAttribute ("version").substring (0, 16));

    const int numSteps = xml->getIntAttribute ("numSteps", kDefaultSteps);

    if (! isValidNumSteps (numSteps))
        return fail ("invalid numSteps");

    // "channel" was added without a version bump: states saved before it load with the default.
    const int channel = xml->getIntAttribute ("channel", kMidiChannel);

    if (! isValidMidiChannel (channel))
        return fail ("invalid MIDI channel");

    // The groove of every part  with its pattern rate: GROOVE elements, a part without one has the default. Invalid rejects the state.
    const auto groovesStorage = std::make_unique<Grooves>();
    auto& grooves = *groovesStorage;

    if (! parseGrooves (*xml, kNumPatterns, grooves))
        return fail ("invalid groove settings");

    // The current song. Invalid rejects the state.
    drummer::DrummerState::CurrentSong currentSong;
    int songFactory = 0, songUnfiled = 0;

    if (xml->getStringAttribute ("song").length() > 256 || xml->getStringAttribute ("songFile").length() > 4096 || ! parseOptionalInt (*xml, "songFactory", 0, 0, 1, songFactory)
        || ! parseOptionalInt (*xml, "songUnfiled", 0, 0, 1, songUnfiled)
        || ! parseOptionalUnsigned (*xml, "songSaved", 0, std::numeric_limits<std::uint64_t>::max(), currentSong.savedFingerprint))
        return fail ("invalid song metadata");

    currentSong.name = xml->getStringAttribute ("song").toStdString();
    currentSong.file = xml->getStringAttribute ("songFile").toStdString();
    currentSong.factory = songFactory != 0;
    currentSong.unfiled = songUnfiled != 0;

    if (const auto text = xml->getStringAttribute ("songHeader"); text.isNotEmpty())
    {
        const auto header = juce::JSON::parse (text);

        if (! header.isObject())
            return fail ("invalid song metadata");

        currentSong.meta.description = header["description"].toString().toStdString();
        currentSong.meta.use = header["use"].toString().toStdString();
        currentSong.meta.energy = static_cast<int> (header["energy"]);
        currentSong.meta.bpm = static_cast<int> (header["bpm"]);

        if (const auto* tags = header["tags"].getArray())
            for (const auto& tag : *tags)
                currentSong.meta.tags.push_back (tag.toString().toStdString());
    }

    // Host sync: missing means on. Generate density: missing means 50 %.
    int sync = 1;
    int genDensity = gendensity::kDefault;

    if (! parseOptionalInt (*xml, "sync", 1, 0, 1, sync)
        || ! parseOptionalInt (*xml, "gendensity", gendensity::kDefault, gendensity::kMin, gendensity::kMax, genDensity))
        return fail ("invalid sync or generate density");

    // MIDI input settings, also without a version bump: missing means enabled, omni, base note 0.
    int inEnabled = midiin::kDefaultEnabled ? 1 : 0, inChannel = midiin::kDefaultChannel, inBase = midiin::kDefaultBase;

    if (! parseOptionalInt (*xml, "inenabled", inEnabled, 0, 1, inEnabled)
        || ! parseOptionalInt (*xml, "inchannel", midiin::kDefaultChannel, 0, 16, inChannel)
        || ! parseOptionalInt (*xml, "inbase", midiin::kDefaultBase, 0, midiin::kMaxBase, inBase))
        return fail ("invalid MIDI input settings");

    // write() always emits one ROW element per row, so a state without any is truncated or foreign.
    // (juce::parseXML accepts input that is cut off inside the root tag; loading it would wipe the grid.)
    if (xml->getChildByName (kRowTag) == nullptr)
        return fail ("missing ROW elements");

    // Parse into local buffers first, then publish: the audio thread never sees a cleared grid. The rows are read in order: that is the grid order.
    // Everything is heap-allocated: 32 parts of cells and the rows are a few MB, more than the stack of some hosts' threads (pluginval restores an
    // AU's state on its own thread). Loading runs on the message thread, where allocating is fine.
    struct Extra
    {
        bool present = false;
        int numSteps = kDefaultSteps;
        std::string name;
        CellBuffers cells;
        CcSlotValues ccValues {};
    };

    const auto extrasStorage = std::make_unique<std::array<Extra, static_cast<std::size_t> (kNumPatterns)>>();
    auto& extras = *extrasStorage; // extras[0] holds the cells of part 0

    CcConfigs ccConfigs {};

    if (! parseCcConfigs (*xml, ccConfigs) || ! parseCcDataForParent (*xml, extras[0].ccValues))
        return fail ("invalid CC lane data");

    rows::Layout layout;
    std::vector<int> ids; // the id of each row read, in order

    for (auto* element : xml->getChildWithTagNameIterator (kRowTag))
    {
        if (static_cast<int> (layout.rows.size()) >= kMaxRows)
            return fail ("too many ROW elements");

        rows::RowData row;
        int id = 0, note = 0;

        if (! element->hasAttribute ("id") || ! parseOptionalInt (*element, "id", 0, 1, kMaxRowId, id) || ! isValidRowId (id) || std::find (ids.begin(), ids.end(), id) != ids.end()
            || ! element->hasAttribute ("note") || ! parseOptionalInt (*element, "note", 0, 0, 127, note) || ! parseOptionalRoles (*element, row.roles))
            return fail ("invalid ROW id, note, or role");

        for (const auto& other : layout.rows)
            if ((other.roles.mask() & row.roles.mask()) != 0)
                return fail ("duplicate role across ROW elements"); // a role is on one row at most

        IconId iconId = IconId::tomLow;

        if (! parseOptionalIcon (*element, defaultIconForRole (row.roles.primary()), iconId))
            return fail ("invalid ROW icon");

        row.id = id;
        row.note = note;
        row.icon = iconId;
        row.name = nameFromXml (*element);

        // Mute, solo, rate, direction, rotation, visibility, choke, lengths, level, swing, offset and lock: all optional. Anything invalid rejects the whole state.
        int trackRate = rate::kFollowPattern, dir = 0, rot = 0, hid = 0, lck = 0, mute = 0, solo = 0;
        int choke = 0, trackLen = notelen::kFollowGlobal, lvl = level::kDefault, ownLength = 0, ownSwing = groove::kFollowGlobalSwing, trackOffset = nudge::kDefaultMs, trackChannel = trkchan::kFollow;

        if (! parseOptionalInt (*element, "mute", 0, 0, 1, mute)
            || ! parseOptionalInt (*element, "solo", 0, 0, 1, solo)
            || ! parseOptionalRate (*element, rate::kFollowPattern, trackRate)
            || ! parseOptionalInt (*element, "dir", 0, 0, direction::kCount - 1, dir)
            || ! parseOptionalInt (*element, "rot", 0, 0, kMaxRotation, rot)
            || ! parseOptionalInt (*element, "hidden", 0, 0, 1, hid)
            || ! parseOptionalInt (*element, "lock", 0, 0, 1, lck) // "lock": absent = unlocked
            || ! parseOptionalInt (*element, "choke", 0, 0, kMaxChokeGroup, choke) // "choke": absent = none
            || ! parseOptionalInt (*element, "len", notelen::kFollowGlobal, 0, notelen::kMax, trackLen)
            || ! notelen::isValidForTrack (trackLen) // "len": absent or 0 = follow the note length of each part; else 10..100
            || ! parseOptionalInt (*element, "tracklen", tracklen::kFollowPattern, 0, tracklen::kMax, ownLength) // "tracklen": absent or 0 = follow the pattern; else 1..64
            || ! parseOptionalInt (*element, "level", level::kDefault, level::kMin, level::kMax, lvl) // "level": absent = 100 %
            || ! parseOptionalInt (*element, "swing", groove::kFollowGlobalSwing, 0, groove::kMaxSwing, ownSwing)
            || ! groove::isValidTrackSwing (ownSwing) // "swing": absent = Auto (follows the swing of each part); else 50..75
            || ! parseOptionalSignedInt (*element, "offset", nudge::kDefaultMs, nudge::kMinMs, nudge::kMaxMs, trackOffset) // "offset": absent = 0 ms; else -63..63
            || ! parseOptionalInt (*element, "ch", trkchan::kFollow, 0, 16, trackChannel)) // "ch": absent or 0 = the instance's channel; else 1..16
            return fail ("invalid ROW track settings");

        row.mute = mute != 0;
        row.solo = solo != 0;
        row.rate = trackRate;
        row.direction = dir;
        row.rotation = rot;
        row.hidden = hid != 0;
        row.locked = lck != 0;
        row.choke = choke;
        row.noteLength = trackLen;
        row.level = lvl;
        row.trackLength = ownLength;
        row.swing = ownSwing;
        row.offset = trackOffset;
        row.channel = trackChannel;

        if (! parseCells (*element, static_cast<int> (layout.rows.size()), extras[0].cells))
            return fail ("invalid ROW cell data");

        ids.push_back (id);
        layout.rows.push_back (std::move (row));
    }

    // Parts 2..32: optional PATTERN elements. A state without them leaves them empty.
    for (auto* element : xml->getChildWithTagNameIterator (kPatternTag))
    {
        int slot = 0, steps = kDefaultSteps;

        if (! parseOptionalInt (*element, "slot", 0, 1, kNumPatterns - 1, slot) || ! element->hasAttribute ("slot")
            || extras[static_cast<std::size_t> (slot)].present
            || ! parseOptionalInt (*element, "numSteps", kDefaultSteps, 1, kMaxSteps, steps) || ! isValidNumSteps (steps))
            return fail ("invalid PATTERN slot or numSteps");

        auto& extra = extras[static_cast<std::size_t> (slot)];
        extra.present = true;
        extra.numSteps = steps;
        extra.name = nameFromXml (*element);

        for (auto* row : element->getChildWithTagNameIterator (kRowTag))
        {
            const auto found = std::find (ids.begin(), ids.end(), row->getIntAttribute ("id", 0));

            if (found != ids.end() && ! parseCells (*row, static_cast<int> (found - ids.begin()), extra.cells))
                return fail ("invalid PATTERN cell data");
        }

        if (! parseCcDataForParent (*element, extra.ccValues))
            return fail ("invalid PATTERN CC lane data");
    }

    int active = 0, switchMode = patswitch::kDefault, parts = kDefaultParts, songMode = 0, linkSend = 1;

    if (! parseOptionalInt (*xml, "active", 0, 0, kNumPatterns - 1, active)
        || ! parseOptionalInt (*xml, "parts", kDefaultParts, 1, kNumPatterns, parts)
        || ! parseOptionalInt (*xml, "switch", patswitch::kDefault, 0, patswitch::kCount - 1, switchMode))
        return fail ("invalid part selection or switch mode");

    // Song mode: `songMode` 0 or 1 (absent = Loop; the v1 -> v2 step writes it); `bars` is a list of 0..64, one per part.
    if (! parseOptionalInt (*xml, "songMode", 0, 0, 1, songMode)
        || ! parseOptionalInt (*xml, "linkSend", 1, 0, 1, linkSend)) // absent = on
        return fail ("invalid songMode or linkSend attribute");

    std::array<int, static_cast<std::size_t> (kNumPatterns)> partBars {};

    if (xml->hasAttribute ("bars"))
    {
        juce::StringArray items;
        items.addTokens (xml->getStringAttribute ("bars"), ",", {});

        if (items.isEmpty() || items.size() > kNumPatterns)
            return fail ("invalid bars attribute count");

        for (int i = 0; i < items.size(); ++i)
        {
            const auto item = items[i].trim();

            if (item.isEmpty() || item.length() > 2 || ! item.containsOnly ("0123456789") || item.getIntValue() > Pattern::kMaxPartBars)
                return fail ("invalid bars attribute value");

            partBars[static_cast<std::size_t> (i)] = item.getIntValue();
        }
    }

    // The Drummer (decision 48): validated even when the caller does not keep it, so an invalid one rejects the state either way.
    DrummerState drummer;

    if (! parseDrummer (*xml, drummer))
        return fail ("invalid DRUMMER state");

    // The rows and the cells of every part in one pass (Rows.h restore); the rows past the ones read go back to a blank.
    for (int slot = 0; slot < kNumPatterns; ++slot)
        for (std::size_t r = 0; r < layout.rows.size(); ++r)
            for (int step = 0; step < kMaxSteps; ++step)
                layout.rows[r].cells[static_cast<std::size_t> (slot * kMaxSteps + step)] = extras[static_cast<std::size_t> (slot)].cells.raw (static_cast<int> (r), step);

    rows::restore (pattern, layout);

    for (int slot = 1; slot < kNumPatterns; ++slot)
    {
        const auto& extra = extras[static_cast<std::size_t> (slot)];
        pattern.setNumStepsAt (slot, extra.numSteps);
        pattern.setPatternName (slot, extra.name);
    }

    for (int slot = 0; slot < kNumPatterns; ++slot)
        pattern.setGrooveAt (slot, grooves[static_cast<std::size_t> (slot)]);

    // Publish CC automation lanes in one pass.
    for (int lane = 0; lane < cc::kNumLanes; ++lane)
        pattern.setCcLaneConfig (lane, ccConfigs[static_cast<std::size_t> (lane)]);

    for (int slot = 0; slot < kNumPatterns; ++slot)
        for (int lane = 0; lane < cc::kNumLanes; ++lane)
            for (int step = 0; step < kMaxSteps; ++step)
                pattern.setCcValueAt (slot, lane, step, extras[static_cast<std::size_t> (slot)].ccValues[static_cast<std::size_t> (lane)][static_cast<std::size_t> (step)]);

    pattern.setHostSync (sync != 0);
    pattern.setGenerateDensity (genDensity);
    pattern.setInputEnabled (inEnabled != 0);
    pattern.setInputChannel (inChannel);
    pattern.setInputBase (inBase);

    pattern.setNumStepsAt (0, numSteps);
    pattern.setPatternName (0, nameFromXml (*xml));
    pattern.setSwitchMode (switchMode);
    pattern.setSongMode (songMode != 0);
    pattern.setSendToCasal (linkSend != 0);

    for (int slot = 0; slot < kNumPatterns; ++slot)
        pattern.setPartBarsAt (slot, partBars[static_cast<std::size_t> (slot)]);

    int highest = 0; // a part that holds something exists even if "parts" says fewer (a hand-written state)

    for (int slot = 1; slot < kNumPatterns; ++slot)
        if (extras[static_cast<std::size_t> (slot)].present)
            highest = slot;

    pattern.setNumParts (std::max ({ parts, highest + 1, active + 1 }));
    pattern.setSelectedPattern (active);
    pattern.setMidiChannel (channel);

    // The current song: absent = none. A name too long, a flag or a fingerprint that is not a number rejected the state above.
    drummer.song = currentSong;

    if (drummerState != nullptr)
        *drummerState = std::move (drummer); // settings only: loading never regenerates cells

    return true;
}
} // namespace

void write (const Pattern& pattern, const DrummerState& drummerState, juce::MemoryBlock& dest) { writeState (pattern, &drummerState, dest); }

void write (const Pattern& pattern, juce::MemoryBlock& dest) { writeState (pattern, nullptr, dest); }

bool read (Pattern& pattern, DrummerState& drummerState, const void* data, int sizeInBytes, juce::String* errorOut)
{
    return readState (pattern, &drummerState, data, sizeInBytes, errorOut);
}

bool read (Pattern& pattern, const void* data, int sizeInBytes) { return readState (pattern, nullptr, data, sizeInBytes); }

void writeRowCells (juce::XmlElement& row, const std::array<std::uint32_t, kMaxSteps>& raw)
{
    juce::String bits, accents, flams, locks;
    bool anyLock = false;
    juce::StringArray velocities, chances, repeats, conditions, offsets;
    bool anyOffset = false;

    for (const auto c : raw)
    {
        // The fields as Pattern::getCellAt decodes them (a condition out of range reads as Always).
        const auto condition = static_cast<int> ((c & cell::kConditionMask) >> cell::kConditionShift);
        bits += (c & cell::kOnBit) != 0 ? "1" : "0";
        accents += (c & cell::kAccentMask) != 0 ? "1" : "0";
        flams += (c & cell::kFlamMask) != 0 ? "1" : "0";

        const bool locked = (c & cell::kLockMask) != 0;
        locks += locked ? "1" : "0";
        anyLock = anyLock || locked;
        velocities.add (juce::String (static_cast<int> ((c & cell::kVelocityMask) >> cell::kVelocityShift)));
        chances.add (juce::String (static_cast<int> ((c & cell::kChanceMask) >> cell::kChanceShift)));
        repeats.add (juce::String (static_cast<int> ((c & cell::kRepeatMask) >> cell::kRepeatShift)));
        conditions.add (juce::String (condition::isValid (condition) ? condition : condition::kAlways));

        const int ofs = cell::offsetOf (c);
        offsets.add (juce::String (ofs));
        anyOffset = anyOffset || ofs != 0;
    }

    // Velocity, chance, repeat and condition are written for off steps too, so toggling a step back on restores it.
    row.setAttribute ("steps", bits);
    row.setAttribute ("vel", velocities.joinIntoString (" "));
    row.setAttribute ("chance", chances.joinIntoString (" "));
    row.setAttribute ("rep", repeats.joinIntoString (" "));
    row.setAttribute ("acc", accents);
    row.setAttribute ("flam", flams);
    row.setAttribute ("cond", conditions.joinIntoString (" "));

    if (anyOffset) // time offsets of the steps, in ms: written only when the row has one (absent = all 0), also for off steps
        row.setAttribute ("ofs", offsets.joinIntoString (" "));

    if (anyLock) // cell locks: written only when the row has one (absent = none)
        row.setAttribute ("clk", locks);
}

bool parseRowCells (const juce::XmlElement& row, std::array<std::uint32_t, kMaxSteps>& out)
{
    const auto cells = std::make_unique<CellBuffers>(); // kMaxRows x kMaxSteps buffers: too big for some hosts' stacks

    if (! parseCells (row, 0, *cells))
        return false;

    for (int s = 0; s < kMaxSteps; ++s)
        out[static_cast<std::size_t> (s)] = cells->raw (0, s);

    return true;
}

bool parseTrackSettings (const juce::XmlElement& e, TrackSettings& out)
{
    out = TrackSettings {};
    int rateIndex = rate::kFollowPattern, dir = 0, rot = 0, lck = 0, choke = kChokeOfRole, len = notelen::kFollowGlobal, own = 0, lvl = level::kDefault, sw = groove::kFollowGlobalSwing,
        offset = nudge::kDefaultMs;

    if (! parseOptionalRate (e, rate::kFollowPattern, rateIndex)
        || ! parseOptionalInt (e, "dir", 0, 0, direction::kCount - 1, dir)
        || ! parseOptionalInt (e, "rot", 0, 0, kMaxRotation, rot)
        || ! parseOptionalInt (e, "lock", 0, 0, 1, lck)
        || ! parseOptionalInt (e, "choke", kChokeOfRole, 0, kMaxChokeGroup, choke)
        || ! parseOptionalInt (e, "len", notelen::kFollowGlobal, 0, notelen::kMax, len) || ! notelen::isValidForTrack (len)
        || ! parseOptionalInt (e, "tracklen", tracklen::kFollowPattern, 0, tracklen::kMax, own)
        || ! parseOptionalInt (e, "level", level::kDefault, level::kMin, level::kMax, lvl)
        || ! parseOptionalInt (e, "swing", groove::kFollowGlobalSwing, 0, groove::kMaxSwing, sw) || ! groove::isValidTrackSwing (sw)
        || ! parseOptionalSignedInt (e, "offset", nudge::kDefaultMs, nudge::kMinMs, nudge::kMaxMs, offset))
        return false;

    out.rate = rateIndex;
    out.direction = dir;
    out.rotation = rot;
    out.locked = lck != 0;
    out.choke = choke;
    out.noteLength = len;
    out.trackLength = own;
    out.level = lvl;
    out.swing = sw;
    out.offset = offset;
    return true;
}

void writeTrackSettings (juce::XmlElement& e, const TrackSettings& s)
{
    const TrackSettings fresh;

    if (s.rate != fresh.rate)
        e.setAttribute ("rate", rate::kLabels[static_cast<std::size_t> (rate::isValid (s.rate) ? s.rate : rate::kDefault)]);

    if (s.direction != fresh.direction)
        e.setAttribute ("dir", s.direction);

    if (s.rotation != fresh.rotation)
        e.setAttribute ("rot", s.rotation);

    if (s.choke != fresh.choke)
        e.setAttribute ("choke", s.choke);

    if (s.noteLength != fresh.noteLength)
        e.setAttribute ("len", s.noteLength);

    if (s.trackLength != fresh.trackLength)
        e.setAttribute ("tracklen", s.trackLength);

    if (s.level != fresh.level)
        e.setAttribute ("level", s.level);

    if (s.swing != fresh.swing)
        e.setAttribute ("swing", s.swing);

    if (s.offset != fresh.offset)
        e.setAttribute ("offset", s.offset);

    if (s.locked != fresh.locked)
        e.setAttribute ("lock", 1);
}

// --- Kit (note map, E22.2) ------------------------------------------------------------------------------------------------------

namespace
{
constexpr const char* kKitTag = "TRADOKIT";
}

void writeKit (const Pattern& pattern, juce::MemoryBlock& dest)
{
    juce::XmlElement root (kKitTag);
    root.setAttribute ("version", kKitVersion);
    root.setAttribute ("channel", pattern.getMidiChannel());

    for (int v = 0, rows = pattern.getNumRows(); v < rows; ++v)
    {
        auto* row = root.createNewChildElement (kRowTag);
        row->setAttribute ("out", pattern.getNote (v));
        row->setAttribute ("name", juce::String::fromUTF8 (pattern.getRowLabel (v).c_str()));
        row->setAttribute ("icon", rowIconName (pattern.getRowIcon (v)));

        if (pattern.getRole (v) != Pattern::kNoRole)
            row->setAttribute ("role", style::roleNames (pattern.getRoles (v)).c_str());

        if (pattern.getTrackChannel (v) != trkchan::kFollow) // the row's own channel; absent = the kit's / the instance's
            row->setAttribute ("ch", pattern.getTrackChannel (v));
    }

    const auto text = root.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
    dest.replaceAll (text.toRawUTF8(), text.getNumBytesAsUTF8());
}

bool parseKit (const void* data, int sizeInBytes, Kit& out)
{
    if (data == nullptr || sizeInBytes <= 0)
        return false;

    const auto xml = juce::parseXML (juce::String::fromUTF8 (static_cast<const char*> (data), sizeInBytes));

    if (xml == nullptr || ! xml->hasTagName (kKitTag) || xml->getIntAttribute ("version", 0) != kKitVersion)
        return false;

    out.name = xml->getStringAttribute ("name").trim();

    if (xml->hasAttribute ("name") && (out.name.isEmpty() || out.name.length() > kMaxKitNameLength))
        return false;

    out.channel = 0;

    if (! parseOptionalInt (*xml, "channel", 0, 1, 16, out.channel))
        return false;

    out.rows.clear();

    for (auto* element : xml->getChildWithTagNameIterator (kRowTag))
    {
        if (static_cast<int> (out.rows.size()) >= kMaxRows)
            return false;

        KitRow row;

        if (! element->hasAttribute ("out") || ! parseOptionalInt (*element, "out", 0, 0, 127, row.out) || ! parseOptionalRoles (*element, row.roles))
            return false;

        for (const auto& other : out.rows)
            if ((other.roles.mask() & row.roles.mask()) != 0)
                return false; // a role is on one row at most

        if (! parseOptionalIcon (*element, defaultIconForRole (row.roles.primary()), row.icon) || ! parseOptionalInt (*element, "ch", 0, 1, 16, row.channel)) // "ch": absent = follow
            return false;

        row.name = element->hasAttribute ("name") ? element->getStringAttribute ("name").trim().toStdString() : std::string();

        if (element->hasAttribute ("name") && row.name.empty())
            return false;

        if (row.name.empty()) // after the main role's label, or the place in the kit
            row.name = ! row.roles.empty() ? std::string (style::roleDefaults (row.roles.primary()).label)
                                           : "Row " + std::to_string (out.rows.size() + 1);

        out.rows.push_back (std::move (row));
    }

    return ! out.rows.empty();
}

bool readKit (Pattern& pattern, const void* data, int sizeInBytes)
{
    Kit kit;

    if (! parseKit (data, sizeInBytes, kit))
        return false;

    if (kit.channel != 0)
        pattern.setMidiChannel (kit.channel);

    rows::restore (pattern, rows::planKit (pattern, kit.rows).layout);
    return true;
}

} // namespace trado::state
