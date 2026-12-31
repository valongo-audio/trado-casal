#pragma once

// The notices of the Drummer panel. No JUCE; message thread only (it allocates).
//
// Each notice names its cause and goes away when the cause is corrected: the panel recomputes them from the pattern and the Drummer
// state on the editor's UI timer and after every gesture (never on the audio thread). They use the generator's own input types
// (Context, TrackSettingsWarning), read from the pattern with live::contextFrom.
//
// - "Style not available: id" when the saved style is not in the library (nothing is generated then). A part with no style is manual:
//   "Sequencer part: drag the pad..." when a drag would start its recipe from another one (startStyle), "Choose a style" when nothing would.
// - Choke: CH and OH are not in the same choke group while the Drummer may play both (warned, never forced).
// - Track settings (§3.6): rotation, direction, own length or own rate of a row the Drummer writes, and the rate of the part, when they
//   are not at their default. A row the Drummer writes = not protected, and with hits in the section or a piece that is on. A protected
//   row is yours: no notice.
// - Swing per track: a row the Drummer writes that has its own swing. The Drummer's Swing slider and "Apply style groove" write
//   the part's swing only, so they do not reach it. Read from the pattern here: the generator does not know about it.

#include "DrummerLive.h"
#include "GrooveUndo.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace trado::drummer::notices
{

enum class Kind
{
    noStyle,            // no style chosen yet and no recipe a drag of the pad could start from (a hint, not a warning)
    manualPart,         // a manual part: dragging the pad starts its recipe from another (detail = that style's name; a hint)
    styleUnavailable,   // the saved style is not in the library (detail = its id)
    unsupportedLength,  // the section's length is not 16, 32 or 64 (value = the length)
    chokeNotShared,     // CH and OH do not share a choke group
    trackSetting,       // a setting of 3.6 (track = the generator's TrackSettingsWarning)
    trackSwing,         // a row the Drummer writes has its own swing (track.row = the row, value = the swing %)
    noMaterial,         // a piece that is on has no material in the style: it stays silent (a hint; value = the style::Piece)
    noRow,              // roles the style draws that no row of the kit carries: they are not written (a hint; detail = their names)
    unmappedInstruments // instruments of the song the kit has no row for: kept, not played (a hint; detail = their names)
};

struct PanelNotice
{
    Kind kind = Kind::noStyle;
    TrackSettingsWarning track {};
    std::string detail;
    int value = 0;

    bool isWarning() const noexcept { return kind != Kind::noStyle && kind != Kind::manualPart && kind != Kind::noMaterial && kind != Kind::noRow && kind != Kind::unmappedInstruments; }
};

/** What the notices depend on, as plain values (so the rules can be tested without a pattern). */
struct Input
{
    std::string styleId;            // the part's Recipe::style ("" = none)
    std::string startStyle;         // without a style: the name of the style a drag of the pad would start from (live::startRecipe; "" = none)
    bool styleFound = false;        // the id is in the library
    int sectionLength = kDefaultSteps;
    std::uint32_t protectedRows = 0;  // Drummer lock of the section | Generate lock
    std::uint32_t rowsWithHits = 0;   // rows with hits in the section
    std::uint32_t pieceRows = 0;      // rows of the roles the Drummer may play: piece on and material in the style
    std::array<int, style::kNumRoles> roleRows = style::defaultRoleRows(); // the row that carries each Role (-1 = none; inputFrom reads it from the pattern)
    Context context;                  // choke and the settings of 3.6 (live::contextFrom)
    std::uint32_t rolesWithoutRow = 0; // roles (bit = style::Role) the style draws for a piece that is on and that no row carries
    std::string unmappedNames;        // the song's instruments without a row ("hat_open, shaker"), "" = none
    std::uint32_t silentPieces = 0;   // pieces (bit = style::Piece) that are on and have no material in the style
    std::array<std::string, static_cast<std::size_t> (kMaxRows)> rowLabels {}; // the label of each row ("" = the voice table's: a test's Input has none)
    std::array<int, static_cast<std::size_t> (kMaxRows)> trackSwings {}; // own swing of each row, groove::kFollowGlobalSwing (0) = Auto
};

/** Rows of the roles whose piece is on in `pieces` (bit = style::Piece) and that the style lets play in `rolesWithMaterial` (bit =
    Role; inputFrom passes drummer::playableRoles: the roles the style has material for). `roleRows` says which row carries each role. */
inline std::uint32_t pieceRows (std::uint32_t pieces, std::uint32_t rolesWithMaterial,
                                const std::array<int, style::kNumRoles>& roleRows = style::defaultRoleRows()) noexcept
{
    std::uint32_t rows = 0;

    for (int r = 0; r < style::kNumRoles; ++r)
    {
        const auto role = static_cast<style::Role> (r);

        const int row = roleRows[static_cast<std::size_t> (r)];

        if (row >= 0 && (rolesWithMaterial >> r) & 1u && (pieces >> static_cast<int> (style::pieceOfRole (role))) & 1u)
            rows |= 1u << row;
    }

    return rows;
}

/** The rows the Drummer writes in the section: not protected, and with hits or played by a piece that is on. */
constexpr std::uint32_t drummerRows (const Input& in) noexcept
{
    return (in.rowsWithHits | in.pieceRows) & ~in.protectedRows & DrummerState::kAllRows;
}

/** The notices, most important first. Without a style (or with one that is not in the library) that is the only notice. */
inline std::vector<PanelNotice> collect (const Input& in)
{
    std::vector<PanelNotice> out;

    if (in.styleId.empty())
    {
        if (in.startStyle.empty())
            out.push_back ({ Kind::noStyle, {}, {}, 0 });
        else
            out.push_back ({ Kind::manualPart, {}, in.startStyle, 0 });

        return out;
    }

    if (! in.styleFound)
    {
        out.push_back ({ Kind::styleUnavailable, {}, in.styleId, 0 });
        return out;
    }

    if (! live::isSupportedLength (in.sectionLength))
        out.push_back ({ Kind::unsupportedLength, {}, {}, in.sectionLength });

    const auto mine = drummerRows (in);
    const auto sounding = mine | (in.protectedRows & in.rowsWithHits);
    const auto rowBit = [&in] (style::Role role)
    {
        const int row = in.roleRows[static_cast<std::size_t> (role)];
        return row >= 0 ? 1u << row : 0u;
    };
    const auto ch = rowBit (style::Role::hat), oh = rowBit (style::Role::hatOpen);

    if (! in.context.chokeShared && (sounding & ch) != 0 && (sounding & oh) != 0 && (mine & (ch | oh)) != 0)
        out.push_back ({ Kind::chokeNotShared, {}, {}, 0 });

    for (const auto& w : in.context.trackSettings)
    {
        const bool applies = w.row < 0 ? (w.setting == TrackSetting::patternRate && mine != 0)
                                       : (w.row < kMaxRows && w.setting != TrackSetting::patternRate && ((mine >> w.row) & 1u) != 0);

        if (applies)
            out.push_back ({ Kind::trackSetting, w, w.row >= 0 ? in.rowLabels[static_cast<std::size_t> (w.row)] : std::string(), 0 });
    }

    for (int row = 0; row < kMaxRows; ++row)
    {
        const int swing = in.trackSwings[static_cast<std::size_t> (row)];

        if (swing != groove::kFollowGlobalSwing && ((mine >> row) & 1u) != 0)
            out.push_back ({ Kind::trackSwing, { row, -1, TrackSetting::rotation, swing }, in.rowLabels[static_cast<std::size_t> (row)], swing });
    }

    // A piece that is on and has no material in the style stays silent: say so.
    for (int p = 0; p < style::kNumPieces; ++p)
    {
        const auto piece = static_cast<style::Piece> (p);
        std::uint32_t rows = 0;

        for (int r = 0; r < style::kNumRoles; ++r)
            if (style::pieceOfRole (static_cast<style::Role> (r)) == piece)
                rows |= rowBit (static_cast<style::Role> (r));

        if (((in.silentPieces >> p) & 1u) != 0 && (in.protectedRows & rows) != rows)
            out.push_back ({ Kind::noMaterial, {}, {}, p });
    }

    if (in.rolesWithoutRow != 0)
    {
        std::string names;

        for (int r = 0; r < style::kNumRoles; ++r)
            if ((in.rolesWithoutRow >> r) & 1u)
                names += (names.empty() ? "" : ", ") + std::string (style::roleName (static_cast<style::Role> (r)));

        out.push_back ({ Kind::noRow, {}, names, 0 });
    }

    if (! in.unmappedNames.empty())
        out.push_back ({ Kind::unmappedInstruments, {}, in.unmappedNames, 0 });

    return out;
}

/** The input of section `slot` as the pattern and the state (the part's recipe) are now. `st` is the part's style if the library has it
    (nullptr otherwise); `startStyle`, for a manual part, the name of the style a drag of the pad would start its recipe from. */
inline Input inputFrom (const Pattern& pattern, int slot, const DrummerState& state, const style::Style* st, const std::string& startStyle = {})
{
    const auto& recipe = state.recipe (slot);
    Input in;
    in.styleId = recipe.style;
    in.startStyle = recipe.style.empty() ? startStyle : std::string();
    in.styleFound = st != nullptr;
    in.sectionLength = pattern.getNumStepsAt (slot);
    in.protectedRows = locks::protectedRows (pattern, slot, state);
    in.rowsWithHits = locks::rowsWithHits (pattern, slot);
    for (int r = 0; r < style::kNumRoles; ++r)
        in.roleRows[static_cast<std::size_t> (r)] = pattern.getRowOfRole (r);

    in.pieceRows = st != nullptr ? pieceRows (recipe.pieces, playableRoles (*st), in.roleRows) : 0u;
    in.context = live::contextFrom (pattern, slot);

    if (st != nullptr) // roles the style draws, for a piece that is on, that no row of the kit has
        for (int r = 0; r < style::kNumRoles; ++r)
            if (((playableRoles (*st) >> r) & 1u) != 0 && in.roleRows[static_cast<std::size_t> (r)] < 0
                && ((recipe.pieces >> static_cast<int> (style::pieceOfRole (static_cast<style::Role> (r)))) & 1u) != 0)
                in.rolesWithoutRow |= 1u << r;

    for (const auto& u : state.unmapped)
        in.unmappedNames += (in.unmappedNames.empty() ? "" : ", ") + u.key;
    in.silentPieces = st != nullptr ? (recipe.pieces & ~style::piecesWithMaterial (*st) & DrummerState::kAllPieces) : 0u;

    for (int row = 0, numRows = pattern.getNumRows(); row < numRows; ++row)
    {
        in.trackSwings[static_cast<std::size_t> (row)] = pattern.getTrackSwing (row);
        const auto& roles = pattern.getRoles (row);
        static constexpr const char* names[] = { "Kick", "Snare", "Clap", "Rim", "Hat", "Ride", "Crash", "Toms", "Perc" };
        in.rowLabels[static_cast<std::size_t> (row)] = pattern.getRowLabel (row);
        if (! roles.empty())
            in.rowLabels[static_cast<std::size_t> (row)] = names[static_cast<int> (style::pieceOfRole (static_cast<style::Role> (roles.primary())))];
    }

    return in;
}

/** A proposed repair, computed without changing anything. Empty means the cause needs a choice. */
struct Repair
{
    std::string label;
    undo::Edit edit;
};

inline Repair repair (const Pattern& p, int slot, const PanelNotice& n)
{
    Repair out;
    auto add = [&] (undo::Kind kind, int row, int before, int after)
    {
        if (before != after)
            out.edit.push_back ({ kind, row, 0, static_cast<std::uint32_t> (before), static_cast<std::uint32_t> (after) });
    };
    const int row = n.track.row;
    if (n.kind == Kind::trackSwing && row >= 0 && row < p.getNumRows())
    {
        out.label = "Follow part swing";
        add (undo::Kind::swing, row, p.getTrackSwing (row), groove::kFollowGlobalSwing);
    }
    else if (n.kind == Kind::trackSetting)
    {
        if (n.track.setting == TrackSetting::patternRate)
        {
            out.label = "Reset part rate";
            if (isValidPatternSlot (slot) && p.getPatternRateAt (slot) != rate::kDefault)
                out.edit.push_back ({ undo::Kind::partGroove, static_cast<int> (undo::GrooveField::patternRate), 0,
                                     static_cast<std::uint32_t> (p.getPatternRateAt (slot)), rate::kDefault });
        }
        else if (row >= 0 && row < p.getNumRows())
            switch (n.track.setting)
            {
                case TrackSetting::rotation: out.label = "Reset rotation"; add (undo::Kind::rotation, row, p.getRotation (row), 0); break;
                case TrackSetting::direction: out.label = "Play forwards"; add (undo::Kind::direction, row, p.getDirection (row), direction::kForward); break;
                case TrackSetting::length: out.label = "Follow part length"; add (undo::Kind::trackLength, row, p.getTrackLength (row), 0); break;
                case TrackSetting::rate: out.label = "Follow part rate"; add (undo::Kind::rate, row, p.getTrackRate (row), rate::kFollowPattern); break;
                case TrackSetting::patternRate: break;
            }
    }
    else if (n.kind == Kind::chokeNotShared)
    {
        const int ch = p.getRowOfRole (static_cast<int> (style::Role::hat));
        const int oh = p.getRowOfRole (static_cast<int> (style::Role::hatOpen));
        if (ch < 0 || oh < 0 || ch == oh) return {};
        const int a = p.getChoke (ch), b = p.getChoke (oh);
        int group = 0;
        if ((a == 0) != (b == 0)) group = std::max (a, b);
        else if (a == 0 && b == 0)
        {
            int free = 0;
            for (int candidate = 1; candidate <= kMaxChokeGroup; ++candidate)
            {
                bool used = false;
                for (int r = 0; r < p.getNumRows(); ++r) used = used || p.getChoke (r) == candidate;
                if (! used) { group = candidate; ++free; }
            }
            if (free != 1) return {};
        }
        if (group == 0) return {};
        out.label = "Share hat choke";
        add (undo::Kind::choke, ch, a, group);
        add (undo::Kind::choke, oh, b, group);
    }
    if (out.edit.empty()) return {};
    return out;
}

inline const char* directionName (int d) noexcept
{
    switch (d)
    {
        case direction::kBackward: return "backwards";
        case direction::kPingPong: return "ping-pong";
        case direction::kRandom:   return "in random order";
        default:                   return "forwards";
    }
}

inline const char* rateName (int r) noexcept { return rate::isValid (r) ? rate::kLabels[static_cast<std::size_t> (r)] : "?"; }

/** The text the panel shows (English, like the rest of the UI). */
inline std::string text (const PanelNotice& n)
{
    switch (n.kind)
    {
        case Kind::noStyle:
            return "Choose a style. Nothing is written until you move a control";
        case Kind::manualPart:
            return "Sequencer part: drag the pad to start a Drummer recipe from " + n.detail + ", or choose a style";
        case Kind::styleUnavailable:
            return "Style not available: " + n.detail;
        case Kind::unsupportedLength:
            return "The Drummer writes 16, 32 or 64 steps: this part has " + std::to_string (n.value) + ", nothing is written";
        case Kind::chokeNotShared:
            return "CH and OH are not in the same choke group: the open hat will ring over the closed one";
        case Kind::noMaterial:
            return std::string ("This style has no ") + style::pieceName (static_cast<style::Piece> (n.value)) + ": it stays silent";
        case Kind::noRow:
            return "Your kit has no row for " + n.detail + ": the style draws them, they are not written";
        case Kind::unmappedInstruments:
            return "The song has no row for " + n.detail + ": kept, not played (row menu: Add row for song instrument)";
        case Kind::trackSetting:
        case Kind::trackSwing:
            break;
    }

    const auto& w = n.track;
    const std::string name = n.detail.empty() ? (w.row >= 0 && w.row < kMaxRows ? locks::rowLabel (w.row) : std::string()) : n.detail;

    if (n.kind == Kind::trackSwing)
        return name + " swing " + std::to_string (n.value) + " %: its own, the Drummer's Swing does not reach it";

    switch (w.setting)
    {
        case TrackSetting::rotation:
            return name + " rotated " + std::to_string (w.value) + ": what the Drummer writes will sound shifted";
        case TrackSetting::direction:
            return name + " plays " + directionName (w.value) + ": the Drummer writes it forwards";
        case TrackSetting::length:
            return name + " loops over " + std::to_string (w.value) + " steps: the Drummer writes the whole pattern";
        case TrackSetting::rate:
            return name + " runs at " + rateName (w.value) + ": the Drummer assumes 1/16";
        case TrackSetting::patternRate:
            return std::string ("This part runs at ") + rateName (w.value) + ": the Drummer assumes 1/16";
    }

    return {};
}

} // namespace trado::drummer::notices
