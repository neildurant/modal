// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/edit_target.hpp>
#include <modal/core/song.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace modal::core;

TEST_CASE("a track's edit target reads and edits what the track plays")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Song song{ppqn};
    const auto track = song.addTrack("Bass");
    REQUIRE(song.updateEvents(track, [&](EventList& events)
                              { events.insert({0, Note{60, 90, ppqn.quarter()}}); }));
    const EditTarget target{track};
    CHECK(&targetEvents(song, target) == &song.events(track));
    REQUIRE(updateTargetEvents(song, target, [&](EventList& events)
                               { events.insert({ppqn.whole(), Note{62, 90, ppqn.quarter()}}); }));
    REQUIRE(song.events(track).size() == 2);
    CHECK(song.events(track)[1].tick == ppqn.whole());
}
