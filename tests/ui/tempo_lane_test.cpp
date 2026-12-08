// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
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

    // Keys typed, \t for Tab.
    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
            ws.handle(key == U'\t' ? Key::of(NamedKey::Tab) : Key::typed(key), 0);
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

TEST_CASE("the tempo lane refuses M d y p and the transforms and says why")
{
    Tempo t;
    t.line(U"lane tempo");
    t.type(U"gggl");
    const auto tempo = t.tempo();
    t.type(U"M");
    CHECK(t.ws.message().starts_with("A tempo change can't be muted"));
    t.type(U"dd");
    CHECK(t.ws.message().starts_with("In the tempo lane, x deletes a tempo change"));
    t.type(U"p");
    CHECK(t.ws.message().starts_with("p puts a track's events"));
    t.type(U",cr");
    CHECK(t.ws.message().starts_with("Tempo ramps can't be made"));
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
    CHECK(t.ws.message().starts_with("That tempo change is a ramp's"));
    t.type(U"x");
    CHECK(t.ws.message().starts_with("That tempo change is a ramp's"));
    CHECK(t.tempo() == tempo);
}
