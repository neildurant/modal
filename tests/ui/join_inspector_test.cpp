// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/core/song.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/join_inspector.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

using namespace modal;
using core::JoinRule;
using core::JoinStream;
using ui::JoinInspector;

namespace
{

// A track with take 1 chosen until bar 3 and take 2 from there: take 1 holds C4 from beat 3 of
// bar 2 to beat 3 of bar 3, which take 2 plays again from beat 2 to beat 4, and bends up to
// +4096 in bar 2, take 2 bending down to -2048 at beat 2.
struct JoinSong
{
    explicit JoinSong(core::Ppqn ppqn)
        : bar{ppqn.whole()}
        , beat{ppqn.quarter()}
        , at{2 * bar}
        , document{made(ppqn)}
    {
        document.setListener([this](const core::Song&) { ++heard; });
    }

    core::Song made(core::Ppqn ppqn)
    {
        core::Song song{ppqn};
        track = song.addTrack("Keys");
        REQUIRE(
            song.updatePart(0, track,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 4 * bar, 1, {}, 0};
                                core::Take second{2, bar, 4 * bar, 2, {}, 1};
                                first.events.insert({at - 2 * beat, core::Note{60, 100, 4 * beat}});
                                first.events.insert({at - 2 * beat, core::PitchBend{4096}});
                                second.events.insert({at + beat, core::Note{60, 100, 2 * beat}});
                                second.events.insert({at + beat, core::PitchBend{-2048}});
                                part.takes = {first, second};
                                core::assignTake(part, {bar, 2 * bar, 1});
                            }));
        return song;
    }

    ui::JoinPlace place() const { return {track, 0, {at, 1, 2}}; }
    const core::TrackContent& part(const core::Song& song) const
    {
        return *song.sections()[0]->content(track);
    }
    // The C4s as the song shown plays them.
    std::vector<std::pair<core::Tick, core::Tick>> notes() const
    {
        std::vector<std::pair<core::Tick, core::Tick>> found;
        for (const auto& event : document.playbackSong().performedEvents(track).all())
        {
            if (const auto* note = std::get_if<core::Note>(&event.data))
                found.emplace_back(event.tick, note->duration);
        }
        return found;
    }

    core::Tick bar;
    core::Tick beat;
    core::Tick at;
    core::TrackId track{};
    core::Document document;
    int heard = 0;
};

JoinInspector opened(JoinSong& s)
{
    auto result = JoinInspector::open(s.document, s.place());
    REQUIRE(std::holds_alternative<JoinInspector>(result));
    return std::get<JoinInspector>(std::move(result));
}

// The panel's text run that reads so, if there is one.
const ui::TextRun* run(const ui::Region& region, std::u32string_view text)
{
    for (const auto& found : region.text)
    {
        if (found.text == text)
            return &found;
    }
    return nullptr;
}

constexpr ui::CellSize kCell{10, 20};
// The piano roll's panel: a title and three rows under it.
constexpr ui::Rect kPanel{0, 0, 1000, 4 * kCell.height + kCell.height / 2};

} // namespace

TEST_CASE("the join inspector lists a join's items, notes first, with their rules and buttons")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    const auto items = inspector.items();
    REQUIRE(items.size() == 2);
    CHECK(ui::joinItemName(items[0]) == "C4 overlap");
    CHECK(ui::joinRuleName(items[0].rule) == "Retrigger");
    CHECK(ui::joinItemName(items[1]) == "Pitch bend");
    CHECK(ui::joinRuleName(items[1].rule) == "Value at entry");
    CHECK(ui::joinRuleButton(items[1], JoinRule::Carry) == "Carry +4096");
    CHECK(ui::joinRuleButton(items[1], JoinRule::AtEntry) == "Entry 0");
    CHECK(ui::joinRuleButton(items[1], JoinRule::Next) == "Next -2048");
    const auto& meter = s.document.song().meter(s.track);
    CHECK(ui::joinSentence(items[0], JoinRule::Retrigger, s.place().join, meter, 0) ==
          "Release Take 1 at 3:2, then play Take 2 to 3:4.");
    CHECK(ui::joinSentence(items[0], JoinRule::Tie, s.place().join, meter, 0) ==
          "Keep the first attack and hold one note to 3:4.");
    CHECK(ui::joinSentence(items[0], JoinRule::KeepOutgoing, s.place().join, meter, 0) ==
          "Hold Take 1 to 3:3 and skip the Take 2 note.");
    CHECK(ui::joinSentence(items[1], JoinRule::Carry, s.place().join, meter, 0) ==
          "Hold +4096 until the first Take 2 bend at 3:2.");
    inspector.cancel();
}

TEST_CASE("the join inspector's choices are heard at once, and Cancel leaves the song as it was")
{
    JoinSong s{MODAL_ANY_PPQN()};
    const auto version = s.document.version();
    auto inspector = opened(s);
    // Opening it changes nothing heard.
    const auto opening = s.heard;
    CHECK(s.notes() ==
          decltype(s.notes()){{s.at - 2 * s.beat, 3 * s.beat}, {s.at + s.beat, 2 * s.beat}});
    // Right steps to Tie, heard at once; the song beneath is unchanged.
    CHECK_FALSE(inspector.stepRule(1));
    CHECK(inspector.focused()->rule == JoinRule::Tie);
    CHECK(inspector.changed());
    CHECK(s.heard > opening);
    CHECK(s.notes() == decltype(s.notes()){{s.at - 2 * s.beat, 5 * s.beat}});
    CHECK(s.part(s.document.underlying()).joins.empty());
    // Past the last rule, nothing changes.
    CHECK_FALSE(inspector.stepRule(1));
    CHECK(inspector.focused()->rule == JoinRule::KeepOutgoing);
    const auto atEnd = s.heard;
    CHECK_FALSE(inspector.stepRule(1));
    CHECK(s.heard == atEnd);
    // The bend's third rule, Next, by number.
    CHECK(inspector.moveItem(1));
    CHECK_FALSE(inspector.moveItem(1));
    CHECK_FALSE(inspector.chooseRule(2));
    CHECK(inspector.focused()->rule == JoinRule::Next);
    CHECK(inspector.chooseRule(3) == "Pitch bend has 3 choices");
    // Cancelled: heard as it was, no undo step.
    const auto before = s.heard;
    inspector.cancel();
    CHECK(s.heard == before + 1);
    CHECK_FALSE(s.document.hasPreview());
    CHECK(s.document.version() == version);
    CHECK_FALSE(s.document.canUndo());
    CHECK(s.notes() ==
          decltype(s.notes()){{s.at - 2 * s.beat, 3 * s.beat}, {s.at + s.beat, 2 * s.beat}});
}

TEST_CASE("the join inspector keeps its choices as one undo step, heard once")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    CHECK_FALSE(inspector.chooseRule(1)); // Tie
    CHECK(inspector.moveItem(1));
    CHECK_FALSE(inspector.chooseRule(1)); // Carry
    const auto before = s.heard;
    CHECK(inspector.keep({}) == "Rules kept at the join at 3:1 on Keys in Section 1");
    // The rules were heard as they were chosen, so keeping them is heard once, as the song.
    CHECK(s.heard == before + 1);
    CHECK_FALSE(s.document.hasPreview());
    const auto& joins = s.part(s.document.underlying()).joins;
    REQUIRE(joins.size() == 2);
    CHECK(core::hasChoices(s.part(s.document.underlying()), s.place().join));
    CHECK(s.notes() == decltype(s.notes()){{s.at - 2 * s.beat, 5 * s.beat}});
    // One step undoes both.
    REQUIRE(s.document.undo());
    CHECK(s.part(s.document.underlying()).joins.empty());
    CHECK_FALSE(s.document.canUndo());
}

TEST_CASE("the join inspector makes no undo step when nothing changed")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    CHECK_FALSE(inspector.chooseRule(1));
    CHECK_FALSE(inspector.chooseRule(0)); // back to Retrigger
    CHECK_FALSE(inspector.changed());
    CHECK(inspector.keep({}) == "No change at the join at 3:1 on Keys in Section 1");
    CHECK_FALSE(s.document.canUndo());
    CHECK_FALSE(s.document.hasPreview());
}

TEST_CASE("the join inspector refuses what it can't choose, and a join with nothing to choose")
{
    JoinSong s{MODAL_ANY_PPQN()};
    {
        auto inspector = opened(s);
        // Only one inspector's audition at a time.
        const auto again = JoinInspector::open(s.document, s.place());
        REQUIRE(std::holds_alternative<std::string>(again));
        CHECK(std::get<std::string>(again) == "Not while another preview is shown");
        inspector.cancel();
    }
    // Without the takes' events, nothing overlaps and no value changes at the join, but it
    // opens, to be moved, with nothing to choose.
    core::Song song = s.document.underlying();
    REQUIRE(song.updatePart(0, s.track,
                            [&](core::TrackContent& part)
                            {
                                part.takes[0].events = {};
                                part.takes[1].events = {};
                            }));
    core::Document empty{std::move(song)};
    auto none = JoinInspector::open(empty, s.place());
    REQUIRE(std::holds_alternative<JoinInspector>(none));
    auto& clean = std::get<JoinInspector>(none);
    CHECK(clean.items().empty());
    CHECK(clean.focused() == nullptr);
    CHECK_FALSE(clean.moveItem(1));
    CHECK(clean.stepRule(1) == std::string{modal::ui::kNothingToChoose});
    CHECK(clean.chooseRule(0) == std::string{modal::ui::kNothingToChoose});
    clean.cancel();
}

TEST_CASE("the join inspector's Tab goes round the items and its buttons")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    CHECK(inspector.button() == JoinInspector::Button::None);
    inspector.tab(1);
    CHECK(inspector.button() == JoinInspector::Button::Keep);
    inspector.tab(1);
    CHECK(inspector.button() == JoinInspector::Button::Cancel);
    inspector.tab(1);
    CHECK(inspector.button() == JoinInspector::Button::None);
    inspector.tab(-1);
    CHECK(inspector.button() == JoinInspector::Button::Cancel);
    // Moving among the items leaves the buttons.
    inspector.moveItem(1);
    CHECK(inspector.button() == JoinInspector::Button::None);
    inspector.cancel();
}

TEST_CASE("the join the inspector opens on is one at the cursor or else the nearest in its bar")
{
    JoinSong s{MODAL_ANY_PPQN()};
    const auto& song = s.document.song();
    for (const auto at : {s.at, s.at + s.beat, s.at + s.bar - 1})
    {
        const auto found = ui::joinAt(song, s.track, at);
        REQUIRE(std::holds_alternative<ui::JoinPlace>(found));
        CHECK(std::get<ui::JoinPlace>(found).join == s.place().join);
    }
    const auto before = ui::joinAt(song, s.track, s.at - 1);
    REQUIRE(std::holds_alternative<std::string>(before));
    CHECK(std::get<std::string>(before) == "No join in this bar: ]j goes to the next");
}

TEST_CASE("the join inspector's panel shows the items and the focused one's rules and sentence")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    const auto& song = s.document.song();
    const ui::Style lit{ui::Role::CursorText, ui::Role::Cursor, ui::kBold};
    {
        const auto panel = ui::joinInspectorRegion(inspector, song, kPanel, kCell);
        const auto where = ui::positionText(song.meter(s.track), s.at);
        CHECK(run(panel, ui::decodeUtf8("Take join · " + where)) != nullptr);
        // The items, the focused one lit, its rule bright and the others' dim.
        const auto* note = run(panel, U" C4 overlap ");
        REQUIRE(note != nullptr);
        CHECK(note->style == lit);
        REQUIRE(run(panel, U"Retrigger") != nullptr);
        CHECK(run(panel, U"Retrigger")->style.foreground == ui::Role::Text);
        REQUIRE(run(panel, U"Value at entry") != nullptr);
        CHECK(run(panel, U"Value at entry")->style.foreground == ui::Role::Dim);
        // The focused one's detail: its notes, its rules as buttons, the chosen one lit.
        CHECK(run(panel, U"C4 · Take 1 (2:3 to 3:3) · Take 2 (3:2 to 3:4)") != nullptr);
        REQUIRE(run(panel, U" Retrigger ") != nullptr);
        CHECK(run(panel, U" Retrigger ")->style.background == ui::Role::Cursor);
        REQUIRE(run(panel, U" Keep outgoing ") != nullptr);
        CHECK(run(panel, U" Keep outgoing ")->style.background == ui::Role::Bar);
        CHECK(run(panel, U"Release Take 1 at 3:2, then play Take 2 to 3:4.") != nullptr);
        REQUIRE(run(panel, U"[ Keep ]") != nullptr);
        CHECK(run(panel, U"[ Keep ]")->style.foreground == ui::Role::Text);
        CHECK(run(panel, U"[ Cancel ]") != nullptr);
    }
    // The bend, its values on its buttons.
    inspector.moveItem(1);
    inspector.chooseRule(1); // Carry
    {
        const auto panel = ui::joinInspectorRegion(inspector, song, kPanel, kCell);
        CHECK(run(panel, U" Pitch bend ")->style == lit);
        CHECK(run(panel, U" C4 overlap ")->style.background == ui::Role::Panel);
        CHECK(run(panel, U"Pitch bend") != nullptr);
        CHECK(run(panel, U" Carry +4096 ")->style.background == ui::Role::Cursor);
        CHECK(run(panel, U" Entry 0 ")->style.background == ui::Role::Bar);
        CHECK(run(panel, U" Next -2048 ") != nullptr);
        CHECK(run(panel, U"Hold +4096 until the first Take 2 bend at 3:2.") != nullptr);
    }
    // On Keep, the button lit and the item no longer.
    inspector.tab(1);
    {
        const auto panel = ui::joinInspectorRegion(inspector, song, kPanel, kCell);
        CHECK(run(panel, U"[ Keep ]")->style == lit);
        CHECK(run(panel, U" Pitch bend ")->style.background == ui::Role::Selection);
    }
    inspector.cancel();
}

TEST_CASE("the join inspector's panel scrolls its items to keep the focused one in sight")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    // Room for the title and one item.
    const ui::Rect small{0, 0, 1000, 2 * kCell.height + kCell.height / 2};
    auto panel = ui::joinInspectorRegion(inspector, s.document.song(), small, kCell);
    CHECK(run(panel, U" C4 overlap ") != nullptr);
    CHECK(run(panel, U" Pitch bend ") == nullptr);
    inspector.moveItem(1);
    panel = ui::joinInspectorRegion(inspector, s.document.song(), small, kCell);
    CHECK(run(panel, U" C4 overlap ") == nullptr);
    CHECK(run(panel, U" Pitch bend ") != nullptr);
    inspector.cancel();
}

TEST_CASE("the join inspector labels what a note's rule doesn't play, and the values at the join")
{
    JoinSong s{MODAL_ANY_PPQN()};
    auto inspector = opened(s);
    const auto& join = s.place().join;
    const auto& note = inspector.items()[0];
    const auto retriggered = ui::joinNoteMark(note, JoinRule::Retrigger, join);
    REQUIRE(retriggered);
    CHECK(retriggered->text == "Take 1 C4, released early");
    CHECK(retriggered->from == s.at + s.beat);
    CHECK(retriggered->to == s.at + 2 * s.beat);
    const auto tied = ui::joinNoteMark(note, JoinRule::Tie, join);
    REQUIRE(tied);
    CHECK(tied->text == "Take 2 C4, tied over");
    CHECK(tied->from == s.at + s.beat);
    CHECK(tied->to == s.at + 3 * s.beat);
    CHECK(ui::joinNoteMark(note, JoinRule::KeepOutgoing, join)->text == "Take 2 C4, skipped");
    const auto& bend = inspector.items()[1];
    CHECK_FALSE(ui::joinNoteMark(bend, JoinRule::Carry, join));
    CHECK(ui::joinValueLabel(bend, JoinRule::Carry, join) == "+4096 carried");
    CHECK(ui::joinValueLabel(bend, JoinRule::AtEntry, join) == "0 at Take 2 entry");
    CHECK(ui::joinValueLabel(bend, JoinRule::Next, join) == "-2048 first Take 2 event");
    CHECK(ui::laneStream(core::Lane{core::Lane::Kind::PitchBend, 0}) ==
          JoinStream{JoinStream::Kind::PitchBend, 0});
    CHECK(ui::laneStream(core::Lane{core::Lane::Kind::Controller, 64}) ==
          JoinStream{JoinStream::Kind::Controller, 64});
    CHECK_FALSE(ui::laneStream(core::Lane{}));
    inspector.cancel();
}

TEST_CASE(
    "the join inspector shows an item's lane: a controller's, a pedal's, bend's or aftertouch's")
{
    using core::Lane;
    CHECK(ui::streamLane({JoinStream::Kind::Controller, 64}) == Lane{Lane::Kind::Controller, 64});
    CHECK(ui::streamLane({JoinStream::Kind::PitchBend, 0}) == Lane{Lane::Kind::PitchBend, 0});
    CHECK(ui::streamLane({JoinStream::Kind::Pressure, 0}) == Lane{Lane::Kind::Pressure, 0});
    CHECK_FALSE(ui::streamLane({JoinStream::Kind::Note, 60}));
    CHECK_FALSE(ui::streamLane({JoinStream::Kind::Program, 0}));
}
