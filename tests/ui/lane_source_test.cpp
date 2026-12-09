// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/ui/lane_source.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace modal;
using ui::LaneSource;
using ui::TrackLaneSource;

namespace
{

constexpr core::Lane kVolume{core::Lane::Kind::Controller, 7};

// A note and controller 1 the volume lane doesn't show, a muted volume event, and one a ramp
// owns.
std::shared_ptr<const core::EventList> someEvents(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    auto events = std::make_shared<core::EventList>();
    events->insert({0, core::Note{60, 90, q}});
    events->insert({0, core::ControlChange{7, 10}});
    events->insert({q, core::ControlChange{1, 5}});
    events->insert({q, core::ControlChange{7, 100}, true});
    events->insert({2 * q, core::ControlChange{7, 64}});
    return events;
}

// Records what an edit asks for, making it on a copy.
struct Edits
{
    core::EventList events;
    std::string title;
    std::string mergeKey;

    TrackLaneSource::EditEvents function()
    {
        return [this](std::string t, const std::function<void(core::EventList&)>& change,
                      std::string_view key)
        {
            change(events);
            title = std::move(t);
            mergeKey = std::string{key};
            return true;
        };
    }
};

} // namespace

TEST_CASE("a track's lane source has the lane's events as points, by their index", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    const auto events = someEvents(ppqn);
    const core::ControllerRamp ramp{.lane = kVolume, .start = 2 * q, .length = q};
    const TrackLaneSource source{events, kVolume, {&ramp, 1}, ppqn, {}};

    const auto points = source.points();
    REQUIRE(points.size() == 3);
    CHECK(points[0].tick == 0);
    CHECK(points[0].value == 10);
    CHECK(points[0].index == 0); // a controller goes before a note at the same tick
    CHECK_FALSE(points[0].muted);
    CHECK_FALSE(points[0].owned);
    CHECK(points[1].tick == q);
    CHECK(points[1].value == 100);
    CHECK(points[1].index == 3);
    CHECK(points[1].muted);
    CHECK(points[2].index == 4);
    CHECK(points[2].owned);
    for (const auto& point : points)
        CHECK(point.place == 0);

    REQUIRE(source.point(3) != nullptr);
    CHECK(source.point(3)->value == 100);
    CHECK(source.point(1) == nullptr); // the note, which the lane doesn't show
    CHECK(source.point(9) == nullptr);
}

TEST_CASE("a track's lane source has the range of values its lane's events can have", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto events = someEvents(ppqn);

    const TrackLaneSource volume{events, kVolume, {}, ppqn, {}};
    CHECK(volume.lowest() == 0);
    CHECK(volume.highest() == 127);
    CHECK(volume.limit(200) == 127);
    CHECK(volume.limit(-5) == 0);
    CHECK(volume.rest() == 64);

    const TrackLaneSource bend{events, core::Lane{core::Lane::Kind::PitchBend}, {}, ppqn, {}};
    CHECK(bend.limit(-9000) == core::PitchBend::kMin);
    CHECK(bend.rest() == 0);

    // A velocity from 1, and the note's pitch kept as its place.
    const TrackLaneSource velocity{events, core::Lane{}, {}, ppqn, {}};
    CHECK(velocity.limit(0) == 1);
    REQUIRE(velocity.points().size() == 1);
    CHECK(velocity.points()[0].place == 60);
    CHECK(velocity.points()[0].value == 90);
}

TEST_CASE("a track's lane source finds what a search does", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const TrackLaneSource source{someEvents(ppqn), kVolume, {}, ppqn, {}};
    const auto low = core::parseQuery("cc7<50").query;
    REQUIRE(low);
    CHECK(source.matches(*low, source.points()[0]));       // 10
    CHECK_FALSE(source.matches(*low, source.points()[2])); // 64
}

TEST_CASE("a track's lane source edits its events as one change", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    const auto events = someEvents(ppqn);
    Edits edits{*events, {}, {}};
    const TrackLaneSource source{events, kVolume, {}, ppqn, edits.function()};

    LaneSource::Edit edit;
    edit.removed = {0};
    edit.changed = {{3, 3 * q, 120}}; // moved and changed, still muted
    edit.added = {{q / 2, 300}};      // limited to the highest
    CHECK(source.apply("Title", edit, "key"));
    CHECK(edits.title == "Title");
    CHECK(edits.mergeKey == "key");

    std::vector<core::Event> expected{
        {0, core::Note{60, 90, q}},
        {q / 2, core::ControlChange{7, 127}},
        {q, core::ControlChange{1, 5}},
        {2 * q, core::ControlChange{7, 64}},
        {3 * q, core::ControlChange{7, 120}, true},
    };
    const auto all = edits.events.all();
    CHECK(std::vector<core::Event>(all.begin(), all.end()) == expected);
}

TEST_CASE("a lane source made for reading edits nothing", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const TrackLaneSource source{someEvents(ppqn), kVolume, {}, ppqn, {}};
    LaneSource::Edit edit;
    edit.removed.push_back(0);
    CHECK_FALSE(source.apply("Title", edit, {}));
}

TEST_CASE("the conductor's lane source has the song's tempo changes in hundredths of a BPM",
          "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    song.updateTempo(
        [&](core::TempoMap& tempo)
        {
            tempo.set(4 * q, core::Tempo::fromBpm(96.5));
            tempo.set(8 * q, core::Tempo::fromBpm(96.5)); // a repeat, kept as written
        });
    const ui::ConductorLaneSource source{song, {}, {}};
    const auto points = source.points();
    REQUIRE(points.size() == 3);
    CHECK(points[0].tick == 0);
    CHECK(points[0].value == 12000);
    CHECK(points[1].tick == 4 * q);
    CHECK(points[1].value == 9650);
    CHECK(points[2].value == 9650);
    CHECK(source.unit() == 100);
    CHECK(source.lowest() == 100);     // 1 BPM
    CHECK(source.highest() == 100000); // 1000 BPM
    CHECK(source.limit(0) == 100);

    // Shown with decimals only where there are any.
    CHECK(source.text(12000) == "120");
    CHECK(source.text(9650) == "96.5");
    CHECK(source.text(9625) == "96.25");
    CHECK(source.text(10005) == "100.05");

    // A tempo back from its value is the one it came from, to the microsecond.
    for (const auto bpm : {120.0, 96.5, 33.33, 1.0, 1000.0})
    {
        const auto tempo = core::Tempo::fromBpm(bpm);
        CHECK(ui::ConductorLaneSource::tempoOf(ui::ConductorLaneSource::valueOf(tempo)) == tempo);
    }

    // For reading only, it edits nothing.
    LaneSource::Edit edit;
    edit.removed.push_back(1);
    CHECK_FALSE(source.apply("Title", edit, {}));
}

TEST_CASE("the conductor's lane source scales to 200 BPM, growing in steps of 50", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    core::Song song{ppqn};
    CHECK(ui::ConductorLaneSource{song, {}, {}}.scale() == std::pair{0, 20000});
    song.updateTempo([&](core::TempoMap& tempo)
                     { tempo.set(ppqn.quarter(), core::Tempo::fromBpm(201)); });
    CHECK(ui::ConductorLaneSource{song, {}, {}}.scale() == std::pair{0, 25000});
    song.updateTempo([&](core::TempoMap& tempo)
                     { tempo.set(ppqn.quarter(), core::Tempo::fromBpm(250)); });
    CHECK(ui::ConductorLaneSource{song, {}, {}}.scale() == std::pair{0, 25000});
}

TEST_CASE("the conductor's lane source edits the song's tempo, refusing a section's start",
          "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    song.updateTempo([&](core::TempoMap& tempo) { tempo.set(4 * q, core::Tempo::fromBpm(90)); });
    std::string refused;
    std::string title;
    const ui::ConductorLaneSource source{
        song,
        [&](std::string t, const std::function<void(core::Song&)>& change, std::string_view)
        {
            title = std::move(t);
            change(song);
            return true;
        },
        [&](std::string why) { refused = std::move(why); }};

    LaneSource::Edit start;
    start.removed.push_back(0);
    CHECK_FALSE(source.apply("Delete", start, {}));
    CHECK(refused.starts_with("A section's own tempo at its start can be changed"));

    // Moved and changed, and one added, together.
    LaneSource::Edit edit;
    edit.changed.push_back({1, 6 * q, 8050});
    edit.added.emplace_back(2 * q, 10000);
    CHECK(source.apply("Edit", edit, {}));
    CHECK(title == "Edit");
    const auto changes = song.tempo().changes();
    REQUIRE(changes.size() == 3);
    CHECK(changes[1] == core::TempoChange{2 * q, core::Tempo::fromBpm(100)});
    CHECK(changes[2] == core::TempoChange{6 * q, core::Tempo::fromBpm(80.5)});
}

TEST_CASE("a tempo ramp in the lane's values and back keeps the tempos it had", "[lane]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const core::TempoRamp ramp{.start = ppqn.quarter(),
                               .length = 4 * ppqn.quarter(),
                               .from = core::Tempo{612'345}, // 97.98... BPM
                               .to = core::Tempo::fromBpm(60),
                               .shape = core::TempoRamp::Shape::Curve,
                               .amount = 30,
                               .density = 4,
                               .muted = true};
    const auto shown = ui::ConductorLaneSource::laneRamp(ramp);
    CHECK(shown.lane.kind == core::Lane::Kind::Tempo);
    CHECK(shown.start == ramp.start);
    CHECK(shown.length == ramp.length);
    CHECK(shown.from == 9798);
    CHECK(shown.to == 6000);
    CHECK(shown.shape == ramp.shape);
    CHECK(shown.amount == 30);
    CHECK(shown.density == 4);
    CHECK(shown.muted);

    // Moved, it keeps its exact tempos; a value changed is the tempo typed.
    auto moved = shown;
    moved.start += ppqn.quarter();
    auto back = ui::ConductorLaneSource::tempoRamp(moved, &ramp);
    CHECK(back.from == ramp.from);
    CHECK(back.to == ramp.to);
    CHECK(back.start == 2 * ppqn.quarter());
    CHECK(back.muted);
    moved.to = 9650;
    back = ui::ConductorLaneSource::tempoRamp(moved, &ramp);
    CHECK(back.to == core::Tempo::fromBpm(96.5));
    CHECK(ui::ConductorLaneSource::tempoRamp(shown).from == core::Tempo::fromBpm(97.98));
}
