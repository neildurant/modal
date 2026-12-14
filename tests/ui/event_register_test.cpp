// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/song.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/view_parts.hpp>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

// One track's note, as yanked from the piano roll.
EventRegister oneNote()
{
    EventRegister reg;
    reg.tracks.push_back({{0, core::Note{60, 100, 120}}});
    return reg;
}

std::variant<PutAs, PutRefusal> refused(std::string why, bool warning = false)
{
    return PutRefusal{std::move(why), warning};
}

} // namespace

TEST_CASE("a put's register decides whether events or new tracks go in, or why not")
{
    core::Song song;
    const auto id = song.addTrack("Keys");
    const core::EditTarget comp{id};
    const core::EditTarget take{id, core::TakeRef{1, 2}};
    const std::optional<core::EditTarget> none;
    const auto oneTrack =
        refused("Only one track's events, without ramps or chord objects, go into a take");

    // Nothing, or sections, go nowhere but the strip, wherever the put is.
    for (const auto& target : {none, std::optional{comp}, std::optional{take}})
    {
        CHECK(putAs({}, target, PutKind::Merge) ==
              refused("Nothing yanked or deleted to put", true));
        EventRegister sections;
        sections.sections.push_back(song.sections().front());
        CHECK(putAs(sections, target, PutKind::Merge) ==
              refused("The register holds sections: put them on the section strip", true));
    }

    // Events go in, by any kind of put, except into a take, where none are inserted.
    for (const auto kind : {PutKind::Merge, PutKind::Insert, PutKind::Ending})
    {
        CHECK(putAs(oneNote(), comp, kind) == std::variant<PutAs, PutRefusal>{PutAs::Events});
        CHECK(putAs(oneNote(), take, kind) ==
              (kind == PutKind::Insert ? refused("Not while editing a take")
                                       : std::variant<PutAs, PutRefusal>{PutAs::Events}));
    }

    // Whole tracks go in as new tracks, though not into a take; nor do two tracks' events,
    // or ramps.
    EventRegister tracks;
    tracks.wholeTracks.push_back(*song.copyTrack(id));
    CHECK(putAs(tracks, comp, PutKind::Insert) ==
          std::variant<PutAs, PutRefusal>{PutAs::NewTracks});
    CHECK(putAs(tracks, take, PutKind::Merge) == oneTrack);
    auto two = oneNote();
    two.tracks.push_back(two.tracks.front());
    CHECK(putAs(two, comp, PutKind::Merge) == std::variant<PutAs, PutRefusal>{PutAs::Events});
    CHECK(putAs(two, take, PutKind::Merge) == oneTrack);
    auto ramped = oneNote();
    ramped.ramps.push_back({core::ControllerRamp{.lane = {core::Lane::Kind::Controller, 1}}});
    CHECK(putAs(ramped, take, PutKind::Merge) == oneTrack);
}

TEST_CASE("Events go into a take merged over what's there, unless they overlap or are outside it")
{
    const auto ppqn = core::kPpqn;
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    core::Song song{ppqn};
    const auto keys = song.addTrack("Keys");
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                part.takes = {first};
                            }));
    const core::EditTarget take{keys, core::TakeRef{song.sections()[0]->id(), 1}};
    const auto why = [&](std::vector<core::Event> added)
    {
        const auto result = addedToTake(song, take, std::move(added));
        return std::holds_alternative<std::string>(result) ? std::get<std::string>(result)
                                                           : std::string{};
    };
    CHECK(why({{beat / 2, core::Note{60, 90, beat}}}).starts_with("Would overlap the C4"));
    CHECK(why({{bar, core::Note{62, 90, beat}}}).starts_with("Outside take 1"));
    const auto merged = addedToTake(song, take, {{beat, core::Note{62, 90, beat}}});
    REQUIRE(std::holds_alternative<core::EventList>(merged));
    CHECK(std::get<core::EventList>(merged).size() == 2);
}
