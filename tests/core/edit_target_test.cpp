// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/edit_target.hpp>
#include <modal/core/song.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <utility>
#include <variant>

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

TEST_CASE("a take's edit target reads and edits all its events, in song time, within its span")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const auto bar = ppqn.whole();
    Song song{ppqn};
    const auto track = song.addTrack("Bass");
    REQUIRE(song.splitSection(2 * bar, "Verse"));
    // In the second section: take 1 over its first two bars, a note in each, and take 2 over
    // the second bar, chosen there, so take 1's second note isn't heard.
    REQUIRE(song.updatePart(1, track,
                            [&](TrackContent& part)
                            {
                                Take first{1, 0, 2 * bar, 0, {}, 0};
                                first.events.insert({0, Note{60, 90, ppqn.quarter()}});
                                first.events.insert({bar, Note{62, 90, ppqn.quarter()}});
                                Take second{2, bar, 2 * bar, 0, {}, 1};
                                second.events.insert({bar, Note{64, 90, ppqn.quarter()}});
                                part.takes = {first, second};
                            }));
    const auto section = song.sections()[1]->id();
    const EditTarget target{track, TakeRef{section, 1}};
    const auto start = song.sectionStart(1);

    const auto& events = targetEvents(song, target);
    REQUIRE(events.size() == 2);
    CHECK(events[0].tick == start);
    CHECK(events[1].tick == start + bar);
    CHECK(std::get<Note>(events[1].data).pitch == 62);
    CHECK(targetSpan(song, target) == std::pair{start, start + 2 * bar});
    CHECK_FALSE(targetSpan(song, EditTarget{track}));

    // Edited where it isn't heard, and what's heard there is left alone.
    REQUIRE(updateTargetEvents(song, target, [&](EventList& list)
                               { list.insert({start + bar + ppqn.quarter(), Note{65, 90, 1}}); }));
    CHECK(song.sections()[1]->content(track)->take(1)->events.size() == 3);
    CHECK(song.sections()[1]->content(track)->take(1)->events[2].tick == bar + ppqn.quarter());
    CHECK(targetEvents(song, target).size() == 3);
    CHECK(song.events(track).size() == 2); // take 1's first note, take 2's

    // Refused outside its span, before or after.
    CHECK_FALSE(updateTargetEvents(song, target, [&](EventList& list)
                                   { list.insert({start - 1, Note{65, 90, 1}}); }));
    CHECK_FALSE(updateTargetEvents(song, target, [&](EventList& list)
                                   { list.insert({start + 2 * bar, Note{65, 90, 1}}); }));
    CHECK(targetEvents(song, target).size() == 3);

    // A take that's gone has nothing, and can't be edited.
    const EditTarget gone{track, TakeRef{section, 9}};
    CHECK(targetEvents(song, gone).empty());
    CHECK_FALSE(updateTargetEvents(song, gone, [](EventList&) {}));
}
