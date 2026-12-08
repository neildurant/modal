// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/ui/lane_source.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <memory>
#include <string>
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
