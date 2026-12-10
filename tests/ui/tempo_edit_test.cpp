// SPDX-License-Identifier: GPL-3.0-or-later

// Scaling, shifting and thinning the tempo, and removing repeats, from any view with time.

#include "support/fake_clock.hpp"
#include "support/playback.hpp"
#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/core/player.hpp>
#include <modal/core/tempo_shaping.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

// Four bars of 4/4 at 120 in two sections, A and B from bar 3, with a note at each bar's start.
core::Song fourBars(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Piano");
    song.updateEvents(id,
                      [&](core::EventList& events)
                      {
                          for (int bar = 0; bar < 4; ++bar)
                              events.insert({bar * 4 * q, core::Note{60, 90, q}});
                      });
    song.fitToContent();
    REQUIRE(song.splitSection(8 * q, "B"));
    return song;
}

struct Scaling
{
    explicit Scaling(core::Ppqn ppqn = core::kPpqn)
        : q{ppqn.quarter()}
        , document{fourBars(ppqn)}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { registry.runLine(line); });
        ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
        player.update(document.song());
        ws.setPlayer(&player);
    }

    // Keys typed, \t for Tab, \n for Enter and \x1b for Escape.
    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
            ws.handle(key == U'\t'     ? Key::of(NamedKey::Tab)
                      : key == U'\n'   ? Key::of(NamedKey::Enter)
                      : key == U'\x1b' ? Key::of(NamedKey::Escape)
                                       : Key::typed(key),
                      0);
    }
    void keep() { ws.handle(Key::of(NamedKey::Enter, kCtrl), 0); }
    // A ramp in the song, as a file or the tempo lane might have left it.
    void add(core::Tick start, core::Tick length, double to = 60)
    {
        document.edit("Add", {},
                      [&](core::Song& song)
                      {
                          REQUIRE(song.addTempoRamp({.start = start,
                                                     .length = length,
                                                     .from = core::Tempo::fromBpm(120),
                                                     .to = core::Tempo::fromBpm(to)})
                                      .done());
                      });
    }
    // The song's ramps, and those shown, a draft's among them.
    std::span<const core::TempoRamp> kept() const { return document.underlying().tempoRamps(); }
    std::span<const core::TempoRamp> shown() const { return document.song().tempoRamps(); }
    bool shows(std::u32string_view text) const
    {
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.text.find(text) != std::u32string::npos)
                    return true;
        return false;
    }

    core::Tick q;
    test::RecordingSink sink;
    test::FakeClock clock;
    core::Engine engine{sink, clock};
    core::Player player{engine, [](std::string_view) { return core::DestinationId{1}; }};
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

const auto k60 = core::Tempo::fromBpm(60);
const auto k120 = core::Tempo::fromBpm(120);

} // namespace

TEST_CASE("the leader then a and s scales the arrangement's bar in the settings panel")
{
    Scaling s{MODAL_ANY_PPQN()};
    s.type(U"l,as");
    CHECK(s.shows(U"Scale the tempo"));
    CHECK(s.shows(U"100%"));
    s.type(U"50%\n");
    CHECK(s.shows(U"120 → 60 BPM"));
    CHECK(s.document.song().tempo().tempoAt(4 * s.q) == k60);
    CHECK(s.document.underlying().tempo().tempoAt(4 * s.q) == k120);
    s.keep();
    const auto& song = s.document.underlying();
    CHECK(song.tempo().tempoAt(4 * s.q - 1) == k120);
    CHECK(song.tempo().tempoAt(4 * s.q) == k60);
    CHECK(song.tempo().tempoAt(8 * s.q) == k120);
    CHECK(s.ws.message() == "Scaled the tempo to 50%");
    CHECK(s.ws.mode() == Mode::Normal);
    // . does it to another bar, and each is an undo step.
    s.type(U"l.");
    CHECK(song.tempo().tempoAt(8 * s.q) == k60);
    CHECK(song.tempo().tempoAt(12 * s.q) == k120);
    s.type(U"uu");
    CHECK(song == fourBars(song.ppqn()));
}

TEST_CASE("scaling the tempo steps by 1, refuses what isn't a scale, and Escape cancels")
{
    Scaling s;
    const auto before = s.document.underlying();
    s.type(U",as");
    s.ws.handle(Key::of(NamedKey::Down), 0);
    CHECK(s.shows(U"99%"));
    s.type(U"95\n");
    CHECK(s.ws.message().starts_with("Scale the tempo by a percentage, as 95%"));
    s.type(U"\x1b\x1b");
    s.type(U",as+4\n");
    CHECK(s.shows(U"120 → 124 BPM"));
    s.ws.handle(Key::of(NamedKey::Up), 0);
    CHECK(s.shows(U"+5"));
    s.type(U"+900\n");
    CHECK(s.ws.message() == "That would take 120 BPM outside 1 to 1000 BPM");
    s.type(U"\x1b\x1b");
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK_FALSE(s.document.hasPreview());
    CHECK(s.document.song() == before);
}

TEST_CASE("the tempo is scaled over the selection, and over the section on the strip")
{
    Scaling s{MODAL_ANY_PPQN()};
    const auto& song = s.document.underlying();
    s.type(U"lvl:");
    s.type(U"tempo-scale -60\n");
    CHECK(song.tempo().tempoAt(4 * s.q - 1) == k120);
    CHECK(song.tempo().tempoAt(4 * s.q) == k60);
    CHECK(song.tempo().tempoAt(12 * s.q - 1) == k60);
    CHECK(song.tempo().tempoAt(12 * s.q) == k120);
    CHECK(s.ws.message() == "Changed the tempo by -60 BPM");
    CHECK(s.ws.mode() == Mode::Normal);
    s.type(U"ugggs:tempo-scale 50%\n");
    CHECK(song.tempo().tempoAt(0) == k60);
    CHECK(song.tempo().tempoAt(8 * s.q) == k120);
    s.type(U"uvie,as50%\n");
    s.keep();
    CHECK(song.tempo().tempoAt(0) == k60);
    CHECK(song.tempo().tempoAt(8 * s.q) == k60);
}

TEST_CASE("scaling the tempo keeps a ramp in the range a ramp, and is refused for part of one")
{
    Scaling s{MODAL_ANY_PPQN()};
    s.add(0, 8 * s.q - 1);
    s.type(U"gg,as");
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.ws.message().starts_with("The tempo ramp from 1:1:0"));
    CHECK(s.ws.message().ends_with("select all of it, or bake it with ,aR first"));
    s.type(U"vl,as50%\n");
    CHECK(s.shows(U"60–120 → 30–60 BPM"));
    s.keep();
    REQUIRE(s.kept().size() == 1);
    CHECK(s.kept()[0].from == k60);
    CHECK(s.kept()[0].to == core::Tempo::fromBpm(30));
}

TEST_CASE("tempo changes selected in the tempo lane or the conductor's list scale while they hold")
{
    Scaling s{MODAL_ANY_PPQN()};
    s.document.edit("Add", {},
                    [&](core::Song& song)
                    {
                        song.updateTempo(
                            [&](core::TempoMap& tempo)
                            {
                                tempo.set(s.q, core::Tempo::fromBpm(100));
                                tempo.set(2 * s.q, core::Tempo::fromBpm(80));
                                tempo.set(5 * s.q, k120);
                            });
                    });
    const auto changes = s.document.underlying().tempo().changes().size();
    const auto check = [&]
    {
        const auto& tempo = s.document.underlying().tempo();
        CHECK(tempo.changes().size() == changes); // none added
        CHECK(tempo.tempoAt(0) == k120);
        CHECK(tempo.tempoAt(s.q) == core::Tempo::fromBpm(50));
        CHECK(tempo.tempoAt(5 * s.q - 1) == core::Tempo::fromBpm(40));
        CHECK(tempo.tempoAt(5 * s.q) == k120);
    };
    SECTION("the lane")
    {
        s.type(U"gr:lane tempo\n");
        s.type(U"gl\tv\t,as50%\n");
        s.keep();
        check();
    }
    SECTION("the conductor's list")
    {
        s.type(U"gcgg");
        while (s.ws.eventList().cursor().tick < s.q)
            s.type(U"j");
        s.type(U"vj,as50%\n");
        s.keep();
        check();
    }
}

TEST_CASE("a track's events selected in its list scale the tempo of their bars")
{
    Scaling s{MODAL_ANY_PPQN()};
    s.type(U"l");
    s.type(U"ge");
    REQUIRE(s.ws.eventList().cursor().tick == 4 * s.q);
    s.type(U"v,as50%\n");
    s.keep();
    const auto& tempo = s.document.underlying().tempo();
    CHECK(tempo.tempoAt(4 * s.q - 1) == k120);
    CHECK(tempo.tempoAt(4 * s.q) == k60);
    CHECK(tempo.tempoAt(8 * s.q - 1) == k60);
    CHECK(tempo.tempoAt(8 * s.q) == k120);
}

TEST_CASE("the leader then a and t thins a baked ramp's tempo changes in the settings panel")
{
    Scaling s{MODAL_ANY_PPQN()};
    s.add(0, 8 * s.q - 1);
    s.type(U"gg,at");
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.ws.message().starts_with("A tempo ramp isn't thinned"));
    s.type(U",aR");
    const auto baked = s.document.underlying();
    const auto count = [&](const core::Song& song)
    { return core::plainTempoChanges(song, 0, 8 * s.q); };
    const auto before = count(baked);
    s.type(U"vl,at");
    CHECK(s.shows(U"Thin the tempo changes"));
    const auto atFour = count(s.document.song());
    CHECK(atFour < before);
    s.type(U"1\n");
    CHECK(s.document.song() != baked);
    CHECK(count(s.document.song()) < atFour);
    CHECK(s.document.underlying() == baked);
    s.type(U"\t10.5\n");
    const auto thinned = s.document.song();
    s.keep();
    const auto& song = s.document.underlying();
    CHECK(song == thinned);
    CHECK(song.tempo().tempoAt(0) == k120);
    CHECK(song.tempo().tempoAt(8 * s.q - 1) == k60);
    CHECK(s.ws.message() == "Removed " + std::to_string(before - count(song)) + " tempo changes");
    s.type(U"u");
    CHECK(song == baked);
    // Given whole, at once.
    s.type(U"ggvl:");
    s.type(U"tempo-thin per=1 step=10.5\n");
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(song == thinned);
}

TEST_CASE("thinning the tempo refuses settings that make no sense, and time with nothing to thin")
{
    Scaling s;
    const auto before = s.document.underlying();
    s.type(U",at");
    CHECK(s.ws.message() == "There are too few tempo changes here to thin");
    CHECK(s.registry.runLine("tempo-thin per=0").message ==
          "Keep from 1 to 96 tempo changes a quarter note");
    CHECK(s.registry.runLine("tempo-thin step=-1")
              .message.starts_with("The smallest change of tempo kept"));
    CHECK(s.registry.runLine("tempo-thin 4").message.starts_with("Use :tempo-thin"));
    CHECK(s.document.song() == before);
}

TEST_CASE("the leader then a and d removes repeated tempo changes at once")
{
    Scaling s{MODAL_ANY_PPQN()};
    s.document.edit("Add", {},
                    [&](core::Song& song)
                    {
                        song.updateTempo(
                            [&](core::TempoMap& tempo)
                            {
                                tempo.set(s.q, k120);
                                tempo.set(2 * s.q, k60);
                                tempo.set(5 * s.q, k60);
                            });
                    });
    const auto before = s.document.underlying();
    s.type(U"gg,ad");
    CHECK(s.ws.message() == "Removed 1 tempo change");
    CHECK(core::plainTempoChanges(s.document.song(), 0, 8 * s.q) == 3);
    s.type(U"l.");
    CHECK(core::plainTempoChanges(s.document.song(), 0, 8 * s.q) == 2);
    const auto version = s.document.version();
    s.type(U",ad");
    CHECK(s.ws.message() == "No tempo change here repeats the one before it");
    CHECK(s.document.version() == version);
    s.type(U"uuggvl,ad");
    CHECK(s.ws.message() == "Removed 2 tempo changes");
    CHECK(s.ws.mode() == Mode::Normal);
    s.type(U"u");
    CHECK(s.document.song() == before);
}
