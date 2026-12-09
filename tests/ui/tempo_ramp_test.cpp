// SPDX-License-Identifier: GPL-3.0-or-later

// The Tempo group's ramps, made and changed from any view with time.

#include "support/fake_clock.hpp"
#include "support/playback.hpp"
#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/core/player.hpp>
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

struct Ramps
{
    explicit Ramps(core::Ppqn ppqn = core::kPpqn)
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

TEST_CASE("the leader then a and r ramps the arrangement's bar in the settings panel, on To")
{
    Ramps r{MODAL_ANY_PPQN()};
    r.type(U"l,ar");
    CHECK(r.ws.shown() == ViewKind::Arrangement);
    CHECK(r.shows(U"New tempo ramp"));
    CHECK(r.shows(U"2:1:0")); // as many digits as the PPQN has
    CHECK_FALSE(r.shows(U"Start"));
    REQUIRE(r.shown().size() == 1);
    CHECK(r.shown()[0].start == 4 * r.q);
    CHECK(r.shown()[0].end() == 8 * r.q - 1);
    CHECK(r.shown()[0].from == k120);
    CHECK(r.shown()[0].density == core::TempoRamp::kDefaultDensity);

    // To first, each change shown at once, the song itself as it was until it's kept.
    r.type(U"60\n");
    CHECK(r.shown()[0].to == k60);
    CHECK(r.kept().empty());
    r.keep();
    REQUIRE(r.kept().size() == 1);
    CHECK(r.kept()[0].to == k60);
    CHECK(r.ws.message() == "Made the tempo ramp");
    CHECK(r.document.latestStep()->title == "Make a tempo ramp");
    CHECK_FALSE(r.document.hasPreview());
    r.type(U"u");
    CHECK(r.kept().empty());
}

TEST_CASE("Escape in a new tempo ramp's panel leaves the song and its history alone")
{
    Ramps r;
    const auto version = r.document.version();
    r.type(U",ar60\n\x1b");
    CHECK(r.shown().empty());
    CHECK_FALSE(r.document.hasPreview());
    CHECK(r.document.version() == version);
    CHECK_FALSE(r.document.canUndo());
    r.type(U"l"); // the keys are the view's again
    CHECK(r.ws.arrangement().cursor().tick == 4 * r.q);
}

TEST_CASE("a tempo ramp's panel takes and refuses what the tempo lane does")
{
    Ramps r;
    r.type(U",ar96.5\n");
    CHECK(ConductorLaneSource::valueOf(r.shown()[0].to) == 9650);
    r.type(U"1001\n");
    CHECK(r.shows(U"A tempo goes from 1 to 1000 BPM"));
    CHECK(ConductorLaneSource::valueOf(r.shown()[0].to) == 9650);
    r.type(U"\x1b"); // the typing, then the panel
    r.ws.handle(Key::of(NamedKey::Up), 0);
    CHECK(ConductorLaneSource::valueOf(r.shown()[0].to) == 9750);
    r.type(U"\t");
    r.ws.handle(Key::of(NamedKey::Down), 0);
    CHECK(r.shown()[0].shape != core::TempoRamp::Shape::Linear);
    CHECK(r.shown()[0].shape != core::TempoRamp::Shape::EqualPower);
}

TEST_CASE("a tempo ramp goes over the selected time in each view")
{
    Ramps r{MODAL_ANY_PPQN()};
    SECTION("the arrangement's bars")
    {
        r.type(U"vl,ar");
        REQUIRE(r.shown().size() == 1);
        CHECK(r.shown()[0].start == 0);
        CHECK(r.shown()[0].end() == 8 * r.q - 1);
    }
    SECTION("the piano roll's grid steps")
    {
        r.type(U"gr:grid 1/4\nlvl,ar");
        REQUIRE(r.shown().size() == 1);
        CHECK(r.shown()[0].start == r.q);
        CHECK(r.shown()[0].end() == 3 * r.q - 1);
    }
    SECTION("the event list's rows")
    {
        // Down to the first row at bar 2, past the others at the start.
        r.type(U"geggv");
        const auto& rows = r.ws.eventList().list().rows();
        for (std::size_t row = 0; row < rows.size() && rows[row].tick < 4 * r.q; ++row)
            r.type(U"j");
        r.type(U",ar");
        REQUIRE(r.shown().size() == 1);
        CHECK(r.shown()[0].start == 0);
        CHECK(r.shown()[0].end() == 4 * r.q);
    }
    r.type(U"60\n");
    r.keep();
    CHECK(r.kept().size() == 1);
    CHECK(r.ws.mode() == Mode::Normal);
}

TEST_CASE("a tempo ramp across sections or over another is refused, opening nothing")
{
    Ramps r;
    r.type(U"lvl,ar");
    CHECK(r.ws.message() == "A ramp keeps to its section");
    CHECK(r.shown().empty());
    r.type(U"\x1b");
    r.add(4 * r.q, 2 * r.q);
    r.type(U"0vl,ar");
    CHECK(r.ws.message() == "That would touch or overlap the ramp at 2:1:000");
    CHECK_FALSE(r.document.hasPreview());
}

TEST_CASE("on the section strip a tempo ramp goes over the section")
{
    Ramps r;
    r.type(U"lk");
    REQUIRE(r.ws.arrangement().cursor().tick == 0);
    r.type(U",ar60\n");
    r.keep();
    REQUIRE(r.kept().size() == 1);
    CHECK(r.kept()[0].start == 0);
    CHECK(r.kept()[0].end() == 8 * r.q - 1);
}

TEST_CASE("the leader then a and r opens the tempo ramp here, its changes one undo step")
{
    Ramps r{MODAL_ANY_PPQN()};
    r.add(6 * r.q, r.q);
    SECTION("anywhere in the arrangement's bar")
    {
        r.type(U"l");
    }
    SECTION("anywhere in the strip's section")
    {
        r.type(U"k");
    }
    SECTION("at the piano roll's cursor")
    {
        r.type(U"gr:grid 1/4\ngg6l");
    }
    r.type(U",ar");
    CHECK(r.shows(U"Tempo ramp"));
    CHECK_FALSE(r.shows(U"New tempo ramp"));
    r.type(U"80\n");
    CHECK(r.kept()[0].to == k60);
    r.keep();
    REQUIRE(r.kept().size() == 1);
    CHECK(r.kept()[0].to == core::Tempo::fromBpm(80));
    CHECK(r.kept()[0].start == 6 * r.q);
    CHECK(r.document.latestStep()->title == "Change the tempo ramp");
    r.type(U"u");
    CHECK(r.kept()[0].to == k60);

    // Kept as it was, there's nothing to undo.
    const auto version = r.document.version();
    r.type(U",ar");
    r.keep();
    CHECK(r.ws.message() == "The tempo ramp is as it was");
    CHECK(r.document.version() == version);
}

TEST_CASE("a selection wholly inside a tempo ramp opens the ramp")
{
    Ramps r{MODAL_ANY_PPQN()};
    r.add(0, 8 * r.q - 1);
    SECTION("one of its bars in the arrangement")
    {
        r.type(U"v,ar");
    }
    SECTION("all of it")
    {
        r.type(U"vl,ar");
    }
    SECTION("its section on the strip")
    {
        r.type(U"kv,ar");
    }
    SECTION("some of it in the piano roll")
    {
        r.type(U"gr:grid 1/4\nggllvl,ar");
    }
    SECTION("some of it in the tempo lane")
    {
        r.type(U"gr:grid 1/4\n:lane tempo\nggllglvl,ar");
        REQUIRE(r.ws.pianoRoll().draftingRamp());
    }
    CHECK(r.shows(U"Tempo ramp"));
    CHECK_FALSE(r.shows(U"New tempo ramp"));
    CHECK(r.ws.mode() == Mode::CommandLine);
    r.type(U"\x1b");
    CHECK(r.ws.mode() == Mode::Normal);
    REQUIRE(r.kept().size() == 1);
    CHECK(r.kept()[0].end() == 8 * r.q - 1);
}

TEST_CASE("in the tempo lane the leader then a and r uses the lane's inspector")
{
    Ramps r;
    r.type(U"gr:lane tempo\ngggl,ar");
    REQUIRE(r.ws.pianoRoll().draftingRamp());
    CHECK(r.ws.pianoRoll().inspectorEditor().heading() == "To");
    r.type(U"60\n");
    r.keep();
    REQUIRE(r.kept().size() == 1);
    // In it, the ramp itself, rather than another over it.
    r.type(U",ar");
    REQUIRE(r.ws.pianoRoll().draftingRamp());
    r.type(U"\x1b");
    CHECK(r.kept().size() == 1);
}

TEST_CASE("Space plays the song with a tempo ramp's draft")
{
    Ramps r{MODAL_ANY_PPQN()};
    r.type(U",ar60\n");
    r.player.update(r.document.song());
    r.type(U" ");
    REQUIRE(r.player.playing());
    test::runUntil(r.engine, r.clock, test::kStart + std::chrono::seconds{5});
    std::vector<std::chrono::nanoseconds> notes;
    for (const auto& sent : r.sink.sent)
        if ((sent.bytes[0] & 0xf0) == 0x90 && sent.bytes[2] > 0)
            notes.push_back(sent.due);
    REQUIRE(notes.size() >= 2);
    // The bar is 2 s at 120 and 4 s at 60; slowing evenly from one to the other it's between.
    CHECK(notes[1] - notes[0] > std::chrono::milliseconds{2500});
    CHECK(notes[1] - notes[0] < std::chrono::milliseconds{3500});
}

TEST_CASE("the leader then a and R bakes the tempo ramp here, the tempo playing as before")
{
    Ramps r{MODAL_ANY_PPQN()};
    r.add(6 * r.q, r.q);
    const auto changes = [&]
    {
        const auto all = r.document.song().tempo().changes();
        return std::vector<core::TempoChange>{all.begin(), all.end()};
    };
    const auto played = changes();
    SECTION("in the arrangement's bar")
    {
        r.type(U"l");
    }
    SECTION("in the strip's section")
    {
        r.type(U"k");
    }
    SECTION("at the piano roll's cursor")
    {
        r.type(U"gr:grid 1/4\ngg6l");
    }
    SECTION("in the tempo lane")
    {
        r.type(U"gr:grid 1/4\n:lane tempo\ngg6lgl");
    }
    r.type(U",aR");
    CHECK(r.kept().empty());
    CHECK(changes() == played);
    CHECK(r.ws.message().starts_with("The tempo ramp at 2:3:0"));
    CHECK(r.document.latestStep()->title == "Bake the tempo ramp");
    r.type(U"u");
    CHECK(r.kept().size() == 1);
}

TEST_CASE("baking with no tempo ramp here is refused, and refusals for one say how to bake it")
{
    Ramps r;
    r.add(2 * r.q, 4 * r.q);
    const auto version = r.document.version();
    r.type(U"2l,aR"); // bar 3, the ramp being from bar 1 into bar 2
    CHECK(r.ws.message().ends_with("put the cursor in one first"));
    CHECK(r.document.version() == version);

    // A section can't start inside it.
    r.type(U"gr:grid 1/4\ngg5l");
    CHECK(r.registry.runLine("section-split C").message ==
          "That would cut the tempo ramp at 1:3:000: move it in the tempo lane, or , a R bakes it");

    // Its changes in the conductor's list are edited through it, from there.
    r.type(U"gcgg");
    const auto& rows = r.ws.eventList().list().rows();
    for (std::size_t row = 0; row < rows.size() && rows[row].tick <= 2 * r.q; ++row)
        r.type(U"j");
    r.type(U"x");
    CHECK(r.ws.message() == "That's a change of the tempo ramp at 1:3:000: , a r changes the ramp, "
                            "and , a R bakes it");
    r.type(U",ar80\n");
    r.keep();
    REQUIRE(r.kept().size() == 1);
    CHECK(r.kept()[0].to == core::Tempo::fromBpm(80));
}
