#include "check.h"
#include "drummer_fixture.h"

#include "DrummerNotices.h"

// Notices of the Drummer panel: each one appears with its cause and goes away when the cause is corrected.

using namespace trado;
using namespace trado::drummer;

namespace
{
const style::Style& rock() { return fixture::factory ("rock"); }

DrummerState rockState()
{
    DrummerState s;
    live::chooseStyle (s.recipe (0), rock());
    return s;
}

std::vector<notices::PanelNotice> noticesOf (const Pattern& p, const DrummerState& s, const style::Style* st = &rock())
{
    return notices::collect (notices::inputFrom (p, p.getSelectedPattern(), s, st));
}

bool has (const std::vector<notices::PanelNotice>& list, notices::Kind kind, TrackSetting setting = TrackSetting::rotation, int row = -2)
{
    for (const auto& n : list)
        if (n.kind == kind && (kind != notices::Kind::trackSetting || (n.track.setting == setting && (row == -2 || n.track.row == row))))
            return true;

    return false;
}

const int kick = style::roleRow (style::Role::kick);
const int ch = style::roleRow (style::Role::hat);
const int oh = style::roleRow (style::Role::hatOpen);
} // namespace

TEST (drummernotices_style_missing_or_not_in_the_library)
{
    Pattern p;
    DrummerState s;
    auto list = noticesOf (p, s, nullptr);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::noStyle && ! list[0].isWarning());

    s.recipe (0).style = "bossa_nova"; // a project from a library that had it: it loads, keeps its id and says so
    p.setRotation (kick, 2);
    list = noticesOf (p, s, nullptr);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::styleUnavailable && list[0].isWarning());
    CHECK (notices::text (list[0]) == "Style not available: bossa_nova");

    // Choosing a style of the library corrects it.
    s = rockState();
    p.setRotation (kick, 0);
    CHECK (noticesOf (p, s).empty());
}

TEST (drummernotices_each_part_says_what_its_own_recipe_has)
{
    Pattern p;
    auto s = rockState(); // rock in part 1 only
    s.recipe (2).style = "bossa_nova";

    p.setSelectedPattern (0);
    CHECK (noticesOf (p, s).empty());

    p.setSelectedPattern (1); // a manual part: no style yet
    auto list = noticesOf (p, s, nullptr);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::noStyle);
    CHECK (notices::inputFrom (p, 1, s, nullptr).styleId.empty());

    p.setSelectedPattern (2);
    list = noticesOf (p, s, nullptr);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::styleUnavailable && notices::text (list[0]) == "Style not available: bossa_nova");

    // A piece that is on but has no material is the part's: part 1 with every piece on says so, part 0 as rock chose them does not.
    s.recipe (1) = s.recipe (0);
    s.recipe (1).pieces = DrummerState::kAllPieces;
    const auto silent = DrummerState::kAllPieces & ~style::piecesWithMaterial (rock());
    CHECK (notices::inputFrom (p, 1, s, &rock()).silentPieces == silent);
    CHECK (notices::inputFrom (p, 0, s, &rock()).silentPieces == 0u);
}

TEST (drummernotices_choke_appears_while_ch_and_oh_are_apart_and_goes_away_when_they_share_a_group)
{
    Pattern p;
    auto s = rockState();
    s.recipe (0).setPieceOn (style::Piece::hihat, true);
    const bool rockHasOpenHat = ((style::rolesWithMaterial (rock()) >> static_cast<int> (style::Role::hatOpen)) & 1u) != 0;
    CHECK (rockHasOpenHat);

    CHECK (! has (noticesOf (p, s), notices::Kind::chokeNotShared)); // CH and OH share group 1 by default
    p.setChoke (oh, 0);
    const auto list = noticesOf (p, s);
    CHECK (has (list, notices::Kind::chokeNotShared));
    p.setChoke (oh, 2);
    p.setChoke (ch, 2); // the same group again (another one)
    CHECK (! has (noticesOf (p, s), notices::Kind::chokeNotShared));

    // With the hi-hat off and no hits in its rows the Drummer plays neither: no notice.
    p.setChoke (oh, 0);
    s.recipe (0).setPieceOn (style::Piece::hihat, false);
    CHECK (! has (noticesOf (p, s), notices::Kind::chokeNotShared));
    // Both rows locked: they are yours, the Drummer does not write them.
    s.recipe (0).setPieceOn (style::Piece::hihat, true);
    s.setLocked (0, ch, true);
    s.setLocked (0, oh, true);
    CHECK (! has (noticesOf (p, s), notices::Kind::chokeNotShared));
}

TEST (drummernotices_track_settings_of_rows_the_drummer_writes)
{
    Pattern p;
    auto s = rockState();
    CHECK (s.recipe (0).isPieceOn (style::Piece::kick));

    p.setRotation (kick, 3);
    auto list = noticesOf (p, s);
    CHECK (has (list, notices::Kind::trackSetting, TrackSetting::rotation, kick));
    CHECK (notices::text (list.back()) == "Kick rotated 3: what the Drummer writes will sound shifted");

    // Corrected: the notice goes away.
    p.setRotation (kick, 0);
    CHECK (noticesOf (p, s).empty());

    // A protected kick is yours: no notice while it is locked.
    p.setRotation (kick, 3);
    s.setLocked (0, kick, true);
    CHECK (! has (noticesOf (p, s), notices::Kind::trackSetting));
    s.setLocked (0, kick, false);

    // Kick off and its row empty: the Drummer writes nothing there. With hits (left from before) it warns again.
    s.recipe (0).setPieceOn (style::Piece::kick, false);
    CHECK (! has (noticesOf (p, s), notices::Kind::trackSetting));
    p.set (kick, 0, true);
    CHECK (has (noticesOf (p, s), notices::Kind::trackSetting, TrackSetting::rotation, kick));
    p.set (kick, 0, false);
    s.recipe (0).setPieceOn (style::Piece::kick, true);
    p.setRotation (kick, 0);

    // Direction, own length, own rate and the pattern's rate.
    p.setDirection (ch, direction::kBackward);
    p.setTrackLength (kick, 12);
    p.setTrackRate (ch, rate::kDefault + 1);
    p.setPatternRate (rate::kDefault - 1);
    list = noticesOf (p, s);
    CHECK (has (list, notices::Kind::trackSetting, TrackSetting::direction, ch));
    CHECK (has (list, notices::Kind::trackSetting, TrackSetting::length, kick));
    CHECK (has (list, notices::Kind::trackSetting, TrackSetting::rate, ch));
    CHECK (has (list, notices::Kind::trackSetting, TrackSetting::patternRate));

    bool sawPatternRate = false;
    for (const auto& n : list)
        if (n.kind == notices::Kind::trackSetting && n.track.setting == TrackSetting::patternRate)
            sawPatternRate = notices::text (n) == "This part runs at 1/8: the Drummer assumes 1/16"; // the rate of the part
    CHECK (sawPatternRate);

    // Every cause corrected: no notice at all.
    p.setDirection (ch, direction::kForward);
    p.setTrackLength (kick, tracklen::kFollowPattern);
    p.setTrackRate (ch, rate::kFollowPattern);
    p.setPatternRate (rate::kDefault);
    CHECK (noticesOf (p, s).empty());
}

TEST (drummernotices_rules_on_plain_input)
{
    notices::Input in;
    in.styleId = "rock";
    in.styleFound = true;
    in.sectionLength = 24; // Pattern cannot have it today; the rule is still there
    CHECK (has (notices::collect (in), notices::Kind::unsupportedLength));
    CHECK (notices::text (notices::collect (in)[0]) == "The Drummer writes 16, 32 or 64 steps: this part has 24, nothing is written");

    in.sectionLength = 16;
    in.context.trackSettings.push_back ({ -1, -1, TrackSetting::patternRate, 0 });
    CHECK (notices::collect (in).empty()); // the Drummer writes no row: the pattern rate does not matter to it
    in.pieceRows = 1u << kick;
    CHECK (notices::collect (in).size() == 1);
    in.protectedRows = 1u << kick;
    CHECK (notices::collect (in).empty());

    CHECK (notices::pieceRows (1u << static_cast<int> (style::Piece::hihat), (1u << static_cast<int> (style::Role::hat))) == (1u << ch));
    CHECK (notices::pieceRows (0, ~0u) == 0);
}

TEST (drummernotices_a_piece_without_material_says_why_it_is_silent)
{
    // Rock has no rim of its own: a rim that is switched on stays silent, and the panel says so.
    Pattern p;
    auto s = rockState();
    CHECK (! has (noticesOf (p, s), notices::Kind::noMaterial));  // rim off: nothing to say

    s.recipe (0).setPieceOn (style::Piece::rim, true);
    const auto list = noticesOf (p, s);
    CHECK (has (list, notices::Kind::noMaterial));

    for (const auto& n : list)
        if (n.kind == notices::Kind::noMaterial)
            CHECK (! n.isWarning() && notices::text (n) == "This style has no rim: it stays silent");

    // The rim row is not the Drummer's: the style has nothing for it.
    CHECK ((notices::inputFrom (p, 0, s, &rock()).pieceRows & (1u << style::roleRow (style::Role::rim))) == 0);
}

TEST (drummernotices_a_row_the_drummer_writes_with_its_own_swing)
{
    Pattern p;
    auto s = rockState();
    CHECK (s.recipe (0).isPieceOn (style::Piece::hihat) && noticesOf (p, s).empty());

    auto swingNotice = [] (const std::vector<notices::PanelNotice>& list, int row)
    {
        for (const auto& n : list)
            if (n.kind == notices::Kind::trackSwing && n.track.row == row)
                return &n;

        return static_cast<const notices::PanelNotice*> (nullptr);
    };

    p.setTrackSwing (ch, 62);
    auto list = noticesOf (p, s);
    const auto* n = swingNotice (list, ch);
    CHECK (n != nullptr && n->isWarning() && n->value == 62);
    CHECK (n != nullptr && notices::text (*n) == "Hat swing 62 %: its own, the Drummer's Swing does not reach it");

    // The global swing does not matter: only a track's own one.
    p.setTrackSwing (ch, groove::kFollowGlobalSwing);
    p.setSwing (70);
    CHECK (noticesOf (p, s).empty());

    // A protected row is yours; a row the Drummer does not write (piece off, row empty) gets no notice either.
    p.setTrackSwing (ch, 62);
    s.setLocked (0, ch, true);
    CHECK (swingNotice (noticesOf (p, s), ch) == nullptr);
    s.setLocked (0, ch, false);
    s.recipe (0).setPieceOn (style::Piece::hihat, false);
    CHECK (swingNotice (noticesOf (p, s), ch) == nullptr);
    p.set (ch, 0, true); // hits left from before: the Drummer writes the row again
    CHECK (swingNotice (noticesOf (p, s), ch) != nullptr);

    // Back to Auto: the notice goes away.
    p.setTrackSwing (ch, groove::kFollowGlobalSwing);
    CHECK (swingNotice (noticesOf (p, s), ch) == nullptr);
}

// a part without a style is manual; when a drag of the pad would start its recipe from another, the notice says so.
TEST (drummernotices_a_sequencer_part_says_a_drag_starts_its_recipe)
{
    notices::Input in;
    auto list = notices::collect (in);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::noStyle);

    in.startStyle = "Rock";
    list = notices::collect (in);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::manualPart && ! list[0].isWarning());
    CHECK (notices::text (list[0]).find ("Sequencer part") == 0 && notices::text (list[0]).find ("Rock") != std::string::npos);

    // inputFrom passes it on only for a part without a style.
    Pattern p;
    DrummerState state;
    CHECK (notices::inputFrom (p, 1, state, nullptr, "Rock").startStyle == "Rock");
    live::chooseStyle (state.recipe (1), fixture::factory ("rock"));
    CHECK (notices::inputFrom (p, 1, state, &fixture::factory ("rock"), "Rock").startStyle.empty());
}

// Bug 24: patternRate warnings have w.row == -1; collect must not index rowLabels with a negative row.
TEST (drummernotices_pattern_rate_warning_leaves_detail_empty_bug24)
{
    notices::Input in;
    in.styleId = "rock";
    in.styleFound = true;
    in.pieceRows = 1u << kick;
    in.rowLabels[static_cast<std::size_t> (kick)] = "Kick";
    in.context.trackSettings.push_back ({ -1, -1, TrackSetting::patternRate, rate::kDefault - 1 });

    const auto list = notices::collect (in);
    CHECK (list.size() == 1);
    CHECK (list[0].kind == notices::Kind::trackSetting && list[0].track.setting == TrackSetting::patternRate);
    CHECK (list[0].track.row == -1 && list[0].detail.empty());
    CHECK (notices::text (list[0]) == "This part runs at 1/8: the Drummer assumes 1/16");
}

TEST (drummernotices_repairs_are_read_only_until_clicked_and_each_is_one_undo)
{
    const TrackSetting settings[] = { TrackSetting::rotation, TrackSetting::direction, TrackSetting::length, TrackSetting::rate, TrackSetting::patternRate };
    for (const auto setting : settings)
    {
        Pattern p;
        auto state = rockState();
        p.setRotation (kick, 3);
        p.setDirection (kick, direction::kBackward);
        p.setTrackLength (kick, 7);
        p.setTrackRate (kick, 1);
        p.setPatternRate (1);
        const auto before = p.getGroove();
        for (const auto& notice : noticesOf (p, state))
        {
            if (notice.kind != notices::Kind::trackSetting || notice.track.setting != setting) continue;
            const auto fix = notices::repair (p, 0, notice);
            CHECK (! fix.label.empty() && fix.edit.size() == 1);
            CHECK (p.getRotation (kick) == 3 && p.getGroove() == before); // proposing never writes
            undo::SectionStacks stacks;
            undo::apply (p, fix.edit, false); // explicit button only
            CHECK (stacks[0].push (fix.edit) && stacks[0].size() == 1);
            CHECK (! has (noticesOf (p, state), notices::Kind::trackSetting, setting));
            CHECK (undo::undoSection (p, stacks, 0));
            CHECK (has (noticesOf (p, state), notices::Kind::trackSetting, setting));
            CHECK (undo::redoSection (p, stacks, 0));
            CHECK (! has (noticesOf (p, state), notices::Kind::trackSetting, setting));
        }
    }
    Pattern p;
    auto state = rockState();
    p.setTrackSwing (kick, 64);
    const auto list = noticesOf (p, state);
    CHECK (list.size() == 1 && list[0].kind == notices::Kind::trackSwing);
    auto fix = notices::repair (p, 0, list[0]);
    CHECK (fix.edit.size() == 1 && p.getTrackSwing (kick) == 64);
    undo::apply (p, fix.edit, false);
    CHECK (p.getTrackSwing (kick) == groove::kFollowGlobalSwing);
    undo::apply (p, fix.edit, true);
    CHECK (p.getTrackSwing (kick) == 64);
}

TEST (drummernotices_ambiguous_causes_never_offer_a_repair)
{
    Pattern p;
    for (const auto kind : { notices::Kind::noStyle, notices::Kind::manualPart, notices::Kind::styleUnavailable,
                             notices::Kind::unsupportedLength, notices::Kind::noMaterial, notices::Kind::noRow,
                             notices::Kind::unmappedInstruments })
        CHECK (notices::repair (p, 0, { kind, {}, {}, 0 }).edit.empty());
    const notices::PanelNotice notice { notices::Kind::chokeNotShared, {}, {}, 0 };
    p.setChoke (ch, 0);
    p.setChoke (oh, 0);
    CHECK (notices::repair (p, 0, notice).edit.empty()); // several free groups
    p.setChoke (ch, 2);
    p.setChoke (oh, 3);
    CHECK (notices::repair (p, 0, notice).edit.empty()); // two existing groups
    p.setChoke (oh, 0);
    const auto fix = notices::repair (p, 0, notice);
    CHECK (fix.edit.size() == 1 && p.getChoke (ch) == 2 && p.getChoke (oh) == 0);
    undo::apply (p, fix.edit, false);
    CHECK (p.getChoke (ch) == 2 && p.getChoke (oh) == 2);
    undo::apply (p, fix.edit, true);
    CHECK (p.getChoke (ch) == 2 && p.getChoke (oh) == 0);
    // Exactly one unused group: sharing it changes both hats in one edit.
    p.setChoke (ch, 0);
    for (int group = 1; group < kMaxChokeGroup; ++group)
    {
        const int row = group <= 4 ? group - 1 : group + 1;
        p.setChoke (row, group);
    }
    const auto unique = notices::repair (p, 0, notice);
    CHECK (unique.edit.size() == 2);
    undo::SectionStacks stacks;
    undo::apply (p, unique.edit, false);
    stacks[0].push (unique.edit);
    CHECK (stacks[0].size() == 1 && p.getChoke (ch) == 8 && p.getChoke (oh) == 8);
    CHECK (undo::undoSection (p, stacks, 0));
    CHECK (p.getChoke (ch) == 0 && p.getChoke (oh) == 0);
}
