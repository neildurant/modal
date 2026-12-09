// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

// Four bars of 4/4 in two sections, A and B from bar 3, with a piano part's note in bars 1 and
// 4; the tempo 120 from the start, 90 from bar 2, and B's own 100 at its start.
core::Song twoSections(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Piano");
    song.updateEvents(id,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{60, 90, q}});
                          events.insert({15 * q, core::Note{62, 90, q}});
                      });
    song.fitToContent();
    song.updateTempo(
        [&](core::TempoMap& tempo)
        {
            tempo.set(4 * q, core::Tempo::fromBpm(90));
            tempo.set(8 * q, core::Tempo::fromBpm(100));
        });
    REQUIRE(song.splitSection(8 * q, "B"));
    return song;
}

struct Tempo
{
    explicit Tempo(core::Ppqn ppqn = core::kPpqn)
        : ppqn{ppqn}
        , document{twoSections(ppqn)}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { registry.runLine(line); });
        ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
        type(U"gr");
        line(U"grid 1/4"); // a grid step a beat
    }

    // Keys typed, \t for Tab, \n for Enter and \x1b for Escape.
    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            ws.handle(key == U'\t'     ? Key::of(NamedKey::Tab)
                      : key == U'\n'   ? Key::of(NamedKey::Enter)
                      : key == U'\x1b' ? Key::of(NamedKey::Escape)
                                       : Key::typed(key),
                      0);
        }
    }
    // Ctrl-Enter, keeping what the inspector's changed.
    void keep() { press(Key::of(NamedKey::Enter, kCtrl)); }
    void goTo(std::string_view heading)
    {
        for (int i = 0; i < 10 && view().inspectorEditor().heading() != heading; ++i)
            type(U"\t");
        REQUIRE(view().inspectorEditor().heading() == heading);
    }
    std::span<const core::TempoRamp> ramps() const { return document.song().tempoRamps(); }
    // Whether a run of the frame's text is this.
    bool shows(std::u32string_view text) const
    {
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.text == text)
                    return true;
        return false;
    }
    // Where the tempo strip's thin lines are, at its changes, a ramp's in the accent colour.
    std::vector<int> stems() const
    {
        std::vector<int> found;
        for (const auto& region : ws.frame())
            for (const auto& shape : region.under)
                if ((shape.role == Role::EventSign || shape.role == Role::Accent) &&
                    shape.alpha == 150)
                    found.push_back(shape.rect.x);
        return found;
    }
    void press(const Key& key) { ws.handle(key, 0); }
    void enter() { press(Key::of(NamedKey::Enter)); }
    void line(std::u32string_view text)
    {
        type(U":");
        type(text);
        enter();
    }

    core::Tick q() const { return ppqn.quarter(); }
    const core::Track& track() const { return *document.song().tracks()[0]; }
    const PianoRollView& view() const { return ws.pianoRoll(); }

    // The tempo as it plays: each change's tick and its hundredths of a BPM.
    std::vector<std::pair<core::Tick, int>> tempo() const
    {
        std::vector<std::pair<core::Tick, int>> result;
        for (const auto& change : document.song().tempo().changes())
            result.emplace_back(change.tick, ConductorLaneSource::valueOf(change.tempo));
        return result;
    }

    std::u32string inspector() const
    {
        std::vector<TextRun> runs;
        for (const auto& region : ws.frame())
        {
            if (region.background == Role::Panel)
                runs.insert(runs.end(), region.text.begin(), region.text.end());
        }
        std::ranges::sort(runs, [](const TextRun& a, const TextRun& b)
                          { return a.y != b.y ? a.y < b.y : a.x < b.x; });
        std::u32string text;
        for (const auto& run : runs)
            text += run.text + U" ";
        return text;
    }

    bool inspectorHas(std::u32string_view text) const
    {
        return inspector().find(text) != std::u32string::npos;
    }

    core::Ppqn ppqn;
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("the tempo lane, second in , c c, shows the song's tempo in a track's piano roll")
{
    Tempo t;
    t.type(U",cc");
    REQUIRE(t.view().laneChooser() != nullptr);
    t.press(Key::of(NamedKey::Down));
    t.enter();
    CHECK(t.track().lane.kind == core::Lane::Kind::Tempo);
    CHECK(t.view().laneLabel() == "tempo");
    // Kept with the track, as a song file writes it.
    CHECK(core::toString(t.track().lane) == "tempo");
    CHECK(core::parseLane("tempo") == t.track().lane);
    t.type(U"gggl");
    CHECK(t.view().laneNote() == 0u);
    CHECK(t.inspectorHas(U"Tempo"));
    CHECK(t.inspectorHas(U"120"));
    // Tab goes change to change, and between them the inspector shows the tempo held there.
    t.type(U"\t");
    CHECK(t.view().time() == 4 * t.q());
    CHECK(t.inspectorHas(U"90"));
    t.type(U"l");
    CHECK_FALSE(t.view().laneNote());
    CHECK(t.inspectorHas(U"No tempo change"));
    CHECK(t.inspectorHas(U"90"));
}

TEST_CASE("the tempo lane's keys change the song's tempo, in BPM, decimals allowed")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Tempo t{ppqn};
    const auto q = t.q();
    const auto events = t.document.song().events(t.track().id());
    t.line(U"lane tempo");
    t.type(U"gggl");
    // Ctrl-a and Ctrl-x step by 1 BPM.
    t.press(Key::typed(U'a', kCtrl));
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 12100});
    t.press(Key::typed(U'x', kCtrl));
    t.press(Key::typed(U'x', kCtrl));
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 11900});
    // A number and Enter sets it; Enter alone asks, with decimals and changes.
    t.type(U"100");
    t.enter();
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 10000});
    t.enter();
    CHECK(t.ws.commandLine().text() == U"100");
    t.press(Key::of(NamedKey::Backspace));
    t.press(Key::of(NamedKey::Backspace));
    t.press(Key::of(NamedKey::Backspace));
    t.type(U"96.5");
    t.enter();
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 9650});
    t.enter();
    CHECK(t.ws.commandLine().text() == U"96.5");
    t.type(U"+10");
    t.enter();
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 10650});
    // A tempo goes from 1 to 1000 BPM.
    t.type(U"1001");
    t.enter();
    CHECK(t.ws.message().starts_with("A tempo goes from 1 to 1000 BPM"));
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 10650});
    // The track's events are untouched, and u undoes the song's tempo.
    CHECK(t.document.song().events(t.track().id()) == events);
    t.type(U"u");
    CHECK(t.tempo().front() == std::pair{core::Tick{0}, 9650});
    CHECK(t.tempo().size() == 3);
    CHECK(t.tempo().back() == std::pair{8 * q, 10000});
}

TEST_CASE("o adds a tempo change at the tempo there, x deletes one, and Alt-l moves one")
{
    Tempo t;
    const auto q = t.q();
    t.line(U"lane tempo");
    t.type(U"gggl");
    t.type(U"ll"); // beat 3, at 120
    t.type(U"o");
    CHECK(t.tempo() == std::vector<std::pair<core::Tick, int>>{
                           {0, 12000}, {2 * q, 12000}, {4 * q, 9000}, {8 * q, 10000}});
    t.type(U"80");
    t.enter();
    CHECK(t.tempo()[1] == std::pair{2 * q, 8000});
    // Again there is refused.
    t.type(U"o");
    CHECK(t.ws.message().starts_with("There's a tempo change here already"));
    // Alt-l moves it a grid step.
    t.press(Key::typed(U'l', kAlt));
    CHECK(t.tempo()[1] == std::pair{3 * q, 8000});
    CHECK(t.view().time() == 3 * q);
    // Onto another is refused.
    t.press(Key::typed(U'l', kAlt));
    CHECK(t.ws.message().starts_with("Another tempo change is there already"));
    CHECK(t.tempo()[2] == std::pair{4 * q, 9000});
    CHECK(t.tempo()[1] == std::pair{3 * q, 8000});
    // x deletes it, without the register; u brings it back.
    const auto before = t.ws.registerArea();
    t.type(U"x");
    CHECK(t.tempo() ==
          std::vector<std::pair<core::Tick, int>>{{0, 12000}, {4 * q, 9000}, {8 * q, 10000}});
    CHECK(t.ws.registerArea() == before);
    t.type(U"u");
    CHECK(t.tempo()[1] == std::pair{3 * q, 8000});
}

TEST_CASE("a section's own tempo at its start can be changed in the tempo lane, not deleted")
{
    Tempo t;
    const auto q = t.q();
    t.line(U"lane tempo");
    t.type(U"gggl");
    t.type(U"x");
    CHECK(t.ws.message().starts_with("A section's own tempo at its start can be changed"));
    t.press(Key::typed(U'l', kAlt));
    CHECK(t.ws.message().starts_with("A section's own tempo stays at its start"));
    // B's at its start, bar 3.
    t.type(U"\t\t");
    REQUIRE(t.view().time() == 8 * q);
    t.type(U"x");
    CHECK(t.ws.message().starts_with("A section's own tempo at its start can be changed"));
    t.type(U"110");
    t.enter();
    CHECK(t.tempo().back() == std::pair{8 * q, 11000});
    // The change in bar 2 isn't a section's: it goes.
    t.press(Key::of(NamedKey::Tab, kShift));
    REQUIRE(t.view().time() == 4 * q);
    t.type(U"x");
    CHECK(t.tempo() == std::vector<std::pair<core::Tick, int>>{{0, 12000}, {8 * q, 11000}});
}

TEST_CASE("the tempo lane refuses d y p and the transforms and says why")
{
    Tempo t;
    t.line(U"lane tempo");
    t.type(U"gggl");
    const auto tempo = t.tempo();
    t.type(U"dd");
    CHECK(t.ws.message().starts_with("In the tempo lane, x deletes a tempo change"));
    t.type(U"p");
    CHECK(t.ws.message().starts_with("p puts a track's events"));
    t.type(U"v\ty");
    CHECK(t.ws.message().starts_with("In the tempo lane, x deletes a tempo change"));
    CHECK(t.tempo() == tempo);
}

TEST_CASE("a tempo ramp's changes in the tempo lane are its own, and edits inside it refused")
{
    Tempo t;
    const auto q = t.q();
    auto song = t.document.song();
    REQUIRE(song.addTempoRamp({.start = 5 * q,
                               .length = 2 * q,
                               .from = core::Tempo::fromBpm(100),
                               .to = core::Tempo::fromBpm(60)})
                .done());
    t.document.edit("Ramp", {}, [&](core::Song& s) { s = song; });
    t.line(U"lane tempo");
    t.type(U"gggl");
    t.type(U"\t\t"); // the ramp's first change, at 5q
    REQUIRE(t.view().time() == 5 * q);
    const auto tempo = t.tempo();
    t.press(Key::typed(U'a', kCtrl));
    CHECK(t.ws.message().starts_with("That's a tempo ramp's: e or Enter changes the ramp"));
    t.type(U"o");
    CHECK(t.ws.message().starts_with("That's a tempo ramp's"));
    CHECK(t.tempo() == tempo);
    CHECK(t.inspectorHas(U"Tempo ramp"));
    CHECK(t.inspectorHas(U"100"));
    CHECK(t.inspectorHas(U"60"));

    // x deletes the ramp, without the register, the tempo changes it hid playing again.
    t.type(U"x");
    CHECK(t.ramps().empty());
    CHECK(t.ws.message() == "Deleted the tempo ramp: the tempo changes it hid play again");
    CHECK(t.document.latestStep()->title == "Delete the tempo ramp");
    t.type(U"u");
    CHECK(t.ramps().size() == 1);
    CHECK(t.tempo() == tempo);
}

TEST_CASE("making a tempo ramp with , c r takes the cursor's bar and opens on To in BPM")
{
    Tempo t{MODAL_ANY_PPQN()};
    const auto q = t.q();
    const auto before = t.tempo();
    t.line(U"lane tempo");
    t.type(U"gggl5l"); // in bar 2, at 90 BPM
    t.type(U",cr");
    REQUIRE(t.ramps().size() == 1);
    CHECK(t.ramps()[0].start == 4 * q);
    CHECK(t.ramps()[0].end() == 8 * q - 1);
    CHECK(t.ramps()[0].from == core::Tempo::fromBpm(90));
    CHECK(t.ramps()[0].to == core::Tempo::fromBpm(90));
    CHECK(t.ramps()[0].density == core::TempoRamp::kDefaultDensity);
    CHECK(t.view().draftingRamp());
    CHECK(t.view().inspectorEditor().heading() == "To");
    CHECK(t.inspectorHas(U"Tempo ramp"));

    t.type(U"60.5\n");
    CHECK(t.ramps()[0].to == core::Tempo::fromBpm(60.5)); // at once, to hear
    t.keep();
    CHECK_FALSE(t.view().draftingRamp());
    CHECK(t.ws.message() == "Made the ramp");
    const auto& tempo = t.document.song().tempo();
    CHECK(tempo.tempoAt(4 * q) == core::Tempo::fromBpm(90));
    CHECK(tempo.tempoAt(8 * q - 1) == core::Tempo::fromBpm(60.5));
    CHECK(tempo.tempoAt(8 * q) == core::Tempo::fromBpm(100)); // B's own
    CHECK(t.tempo().size() > before.size());

    // One undo takes it all back.
    t.type(U"u");
    CHECK(t.ramps().empty());
    CHECK(t.tempo() == before);
}

TEST_CASE("a tempo ramp's fields take BPM with decimals, and its shapes leave out equal power")
{
    using Shape = core::ControllerRamp::Shape;
    Tempo t;
    t.line(U"lane tempo");
    t.type(U"gggl5l,cr");
    t.goTo("From");
    t.type(U"1001\t");
    CHECK(t.ws.message() == "A tempo goes from 1 to 1000 BPM");
    t.press(Key::typed(U'u', kCtrl)); // cleared, to put right
    t.type(U"+10.25\t");
    CHECK(t.ramps()[0].from == core::Tempo::fromBpm(100.25));
    REQUIRE(t.view().inspectorEditor().heading() == "To");
    t.press(Key::of(NamedKey::Up));
    CHECK(t.ramps()[0].to == core::Tempo::fromBpm(91)); // by 1 BPM
    t.goTo("Shape");
    t.press(Key::of(NamedKey::Up)); // round from the first to the last, S-curve
    CHECK(t.ramps()[0].shape == Shape::SCurve);
    t.press(Key::of(NamedKey::Down));
    CHECK(t.ramps()[0].shape == Shape::Linear);
    t.keep();
    CHECK(t.ramps()[0].from == core::Tempo::fromBpm(100.25));
}

TEST_CASE("a tempo ramp moves with Alt, keeps to its section, and is baked with , c R")
{
    Tempo t{MODAL_ANY_PPQN()};
    const auto q = t.q();
    t.line(U"lane tempo");
    t.type(U"gggl,cr60\n");
    t.keep();
    REQUIRE(t.ramps().size() == 1);
    t.press(Key::typed(U'l', kAlt));
    CHECK(t.ramps()[0].start == q);
    CHECK(t.document.latestStep()->title == "Move the tempo ramp");
    t.press(Key::typed(U'l', kAlt));
    t.press(Key::typed(U'l', kAlt));
    t.press(Key::typed(U'l', kAlt));
    t.press(Key::typed(U'l', kAlt)); // into B
    CHECK(t.ws.message() == "A ramp keeps to its section");
    CHECK(t.ramps()[0].start == 4 * q);

    // Baked, its changes are ordinary ones, played as before.
    const auto played = t.tempo();
    t.type(U",cR");
    CHECK(t.ramps().empty());
    CHECK(t.tempo() == played);
    CHECK(t.ws.message() == "The ramp is tempo changes now, to edit one by one");
    CHECK(t.document.latestStep()->title == "Bake the tempo ramp");
    t.type(U"u");
    CHECK(t.ramps().size() == 1);
}

TEST_CASE("a tempo ramp shows as a comb in the tempo strip, and as its own in the conductor's list")
{
    Tempo t;
    t.line(U"lane tempo");
    REQUIRE(t.stems().size() == 2); // 90 at bar 2, and B's 100
    t.type(U"gggl5l,cr60\n");
    t.keep();
    // A line at each of its changes, thinned where they crowd.
    const auto stems = t.stems();
    CHECK(stems.size() > 5);
    CHECK(std::ranges::adjacent_find(stems, [](int a, int b) { return b - a < 3; }) == stems.end());
    CHECK_FALSE(t.shows(U"90 \u2192 60"));

    // In the conductor's list a change the ramp makes is its, refused as an edit.
    t.type(U"gc");
    const auto& rows = t.ws.eventList().list().rows();
    const auto at =
        std::ranges::find_if(rows, [&](const EventRow& row)
                             { return row.kind == RowKind::Tempo && row.tick == 5 * t.q(); });
    REQUIRE(at != rows.end());
    t.type(U"gg");
    for (auto i = rows.begin(); i != at; ++i)
        t.type(U"j");
    CHECK(t.inspectorHas(U"Tempo ramp"));
    t.type(U"x");
    CHECK(t.ws.message().starts_with("That's a change of the tempo ramp at 2:1:000"));
    CHECK(t.ramps().size() == 1);
}

TEST_CASE("a tempo ramp over a selection, and Escape on a new one making none")
{
    Tempo t{MODAL_ANY_PPQN()};
    const auto q = t.q();
    const auto before = t.tempo();
    t.line(U"lane tempo");
    t.type(U"gggllv2l,cr");
    REQUIRE(t.ramps().size() == 1);
    CHECK(t.ramps()[0].start == q);
    CHECK(t.ramps()[0].end() == 3 * q);
    t.type(U"\x1b");
    CHECK(t.ramps().empty());
    CHECK(t.tempo() == before);
    CHECK(t.ws.message() == "No ramp made");
    CHECK_FALSE(t.document.canRedo());
}

TEST_CASE("M mutes a tempo change or ramp in the tempo lane: kept and shown, not played")
{
    Tempo t{MODAL_ANY_PPQN()};
    const auto q = t.q();
    const auto& song = [&]() -> const core::Song& { return t.document.song(); };
    t.line(U"lane tempo");
    t.type(U"gggl\t"); // 90 at bar 2
    REQUIRE(t.view().time() == 4 * q);
    REQUIRE(t.stems().size() == 2);
    t.type(U"M");
    CHECK(song().tempo().tempoAt(4 * q) == core::Tempo::fromBpm(120));
    CHECK(t.stems().size() == 1); // not in the tempo strip, as it isn't heard
    CHECK(song().writtenTempo()[1].change ==
          core::TempoChange{4 * q, core::Tempo::fromBpm(90), true});
    CHECK(t.document.latestStep()->title == "Mute tempo 90");
    // Changed, it stays muted.
    t.press(Key::typed(U'a', kCtrl));
    CHECK(song().writtenTempo()[1].change ==
          core::TempoChange{4 * q, core::Tempo::fromBpm(91), true});
    t.type(U"M");
    CHECK(song().tempo().tempoAt(4 * q) == core::Tempo::fromBpm(91));

    // A section's own tempo at its start can't be.
    t.type(U"\t");
    REQUIRE(t.view().time() == 8 * q);
    t.type(U"M");
    CHECK(t.ws.message().starts_with("A section's own tempo at its start can't be muted"));
    CHECK_FALSE(song().writtenTempo()[2].change.muted);

    // A ramp, as a whole: it plays nothing, and what it hid plays again.
    t.type(U"gg5l,cr60\n");
    t.keep();
    REQUIRE(t.ramps().size() == 1);
    t.type(U"M");
    CHECK(t.ramps()[0].muted);
    CHECK(t.document.latestStep()->title == "Mute the tempo ramp");
    CHECK(song().tempo().tempoAt(8 * q - 1) == core::Tempo::fromBpm(91));
    // Moved or changed, it stays muted.
    t.press(Key::typed(U'h', kAlt));
    CHECK(t.ramps()[0].start == 3 * q);
    CHECK(t.ramps()[0].muted);
    t.type(U"u");
    t.type(U"e");
    t.goTo("To");
    t.type(U"70\n");
    t.keep();
    CHECK(t.ramps()[0].to == core::Tempo::fromBpm(70));
    CHECK(t.ramps()[0].muted);
    t.type(U"uu");
    CHECK_FALSE(t.ramps()[0].muted);
}

TEST_CASE("M mutes tempo changes and ramps in the conductor's list, not its meters or labels")
{
    Tempo t;
    const auto q = t.q();
    const auto& song = [&]() -> const core::Song& { return t.document.song(); };
    t.type(U"gc");
    // The list's rows as they are, rebuilt by each edit.
    const auto rowAt = [&](RowKind kind, core::Tick tick)
    {
        const auto& rows = t.ws.eventList().list().rows();
        return static_cast<std::size_t>(
            std::ranges::find_if(rows, [&](const EventRow& row)
                                 { return row.kind == kind && row.tick == tick; }) -
            rows.begin());
    };
    const auto goTo = [&](std::size_t row)
    {
        t.type(U"gg");
        for (std::size_t i = 0; i < row; ++i)
            t.type(U"j");
    };
    goTo(rowAt(RowKind::Tempo, 4 * q));
    t.type(U"M");
    CHECK(song().tempo().tempoAt(4 * q) == core::Tempo::fromBpm(120));
    CHECK(t.document.latestStep()->title == "Mute 1 tempo change in the conductor");
    // Still a row, muted; stepped, it stays muted.
    REQUIRE(rowAt(RowKind::Tempo, 4 * q) < t.ws.eventList().list().rows().size());
    goTo(rowAt(RowKind::Tempo, 4 * q));
    t.type(U"ll"); // the tempo's field
    t.press(Key::typed(U'a', kCtrl));
    CHECK(song().writtenTempo()[1].change ==
          core::TempoChange{4 * q, core::Tempo::fromBpm(91), true});
    goTo(rowAt(RowKind::Tempo, 8 * q));
    t.type(U"M");
    CHECK(t.ws.message().starts_with("A section's own tempo at its start can't be muted"));
    goTo(rowAt(RowKind::Meter, 0));
    t.type(U"M");
    CHECK(t.ws.message().starts_with("Only tempo changes and tempo ramps can be muted"));
    goTo(rowAt(RowKind::Tempo, 4 * q));
    t.type(U"M");
    CHECK(song().tempo().tempoAt(4 * q) == core::Tempo::fromBpm(91));
}

TEST_CASE("Visual M in the tempo lane mutes the changes and ramps it takes, together")
{
    Tempo t{MODAL_ANY_PPQN()};
    const auto q = t.q();
    auto song = t.document.song();
    REQUIRE(song.addTempoRamp({.start = 5 * q,
                               .length = 2 * q,
                               .from = core::Tempo::fromBpm(100),
                               .to = core::Tempo::fromBpm(60)})
                .done());
    t.document.edit("Ramp", {}, [&](core::Song& s) { s = song; });
    t.line(U"lane tempo");
    t.type(U"gggl4lv3lM"); // from 90 at bar 2 into the ramp
    CHECK(t.ramps()[0].muted);
    CHECK(t.document.song().writtenTempo()[1].change.muted);
    CHECK(t.document.latestStep()->title == "Mute 1 tempo change and 1 tempo ramp");
    CHECK(t.document.song().tempo().tempoAt(6 * q) == core::Tempo::fromBpm(120));
}

TEST_CASE("the leader then a and l steps each view's tempo strip on its own, kept with the song")
{
    Tempo t{MODAL_ANY_PPQN()};
    const auto& song = [&]() -> const core::Song& { return t.document.song(); };
    // Small until chosen, the tempo changing in this song.
    CHECK(t.view().tempoRows() == 1);
    t.type(U",al");
    CHECK(song().rollTempoStrip == core::TempoStrip::Large);
    CHECK(t.view().tempoRows() == 3);
    CHECK(t.ws.message() == "The piano roll's tempo strip is large");
    CHECK(t.shows(U"90"));
    t.type(U",al");
    CHECK(song().rollTempoStrip == core::TempoStrip::Hidden);
    CHECK(t.view().tempoRows() == 0);
    t.type(U",al");
    CHECK(song().rollTempoStrip == core::TempoStrip::Small);
    CHECK(t.view().tempoRows() == 1);
    // Stepped one after another, one undo step, back to none chosen.
    t.type(U"u");
    CHECK_FALSE(song().rollTempoStrip);

    // The arrangement's apart from the piano roll's.
    t.line(U"tempo-strip hidden");
    t.type(U"ga");
    CHECK(t.ws.arrangement().page().tempoRows() == 1);
    t.type(U",al");
    CHECK(song().arrangeTempoStrip == core::TempoStrip::Large);
    CHECK(t.ws.arrangement().page().tempoRows() == 3);
    CHECK(song().rollTempoStrip == core::TempoStrip::Hidden);
    CHECK(t.ws.message() == "The arrangement's tempo strip is large");
    t.line(U"tempo-strip small");
    CHECK(song().arrangeTempoStrip == core::TempoStrip::Small);
    CHECK(t.registry.runLine("tempo-strip tall").message ==
          "Use :tempo-strip, or :tempo-strip hidden, small or large");
    CHECK(song().arrangeTempoStrip == core::TempoStrip::Small);

    // Where there's no ruler, it says where it is.
    t.type(U"gc");
    t.type(U",al");
    CHECK(t.ws.message().find("the piano roll") != std::string::npos);
    CHECK(song().arrangeTempoStrip == core::TempoStrip::Small);
}

TEST_CASE("a large tempo strip is drawn small where the window is too short for it")
{
    Tempo t;
    t.line(U"tempo-strip large");
    REQUIRE(t.view().tempoRows() == 3);
    // Room for a row of strip in each view, but not three.
    t.ws.resize(120 * kCell.width, 15 * kCell.height, kCell);
    CHECK(t.view().tempoRows() == 1);
    t.type(U"ga");
    t.line(U"tempo-strip large");
    CHECK(t.ws.arrangement().page().tempoRows() == 1);
    t.ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
    CHECK(t.ws.arrangement().page().tempoRows() == 3);
}
