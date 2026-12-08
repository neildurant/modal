// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/playback.hpp"
#include "support/ppqn.hpp"

#include <modal/core/merge.hpp>
#include <modal/core/takes.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

using namespace modal::core;
using namespace modal::test;
using namespace std::chrono_literals;

namespace
{

Event note(Tick tick, int pitch, Tick length, int velocity = 100)
{
    return {tick,
            Note{static_cast<std::uint8_t>(pitch), static_cast<std::uint8_t>(velocity), length}};
}

Event controller(Tick tick, int number, int value)
{
    return {tick,
            ControlChange{static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value)}};
}

Merged merge(Song& song, std::vector<TrackId> sources, TrackId target,
             MergeSound sound = MergeSound::AsStored)
{
    auto result = mergeTracks(song, sources, target, sound);
    if (const auto* refusal = std::get_if<MergeRefusal>(&result))
    {
        FAIL(refusal->reason);
    }
    return std::get<Merged>(result);
}

std::string refused(Song& song, std::vector<TrackId> sources, TrackId target,
                    MergeSound sound = MergeSound::AsStored)
{
    const auto before = song;
    auto result = mergeTracks(song, sources, target, sound);
    REQUIRE(std::holds_alternative<MergeRefusal>(result));
    CHECK(song == before);
    return std::get<MergeRefusal>(result).reason;
}

std::vector<Event> eventsOf(const Song& song, TrackId id)
{
    return {song.events(id).all().begin(), song.events(id).all().end()};
}

} // namespace

TEST_CASE("Merging puts what a track plays into another, leaving it as it was")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto target = addTrack(song, 1,
                                 [&](EditTrack& track)
                                 {
                                     track.events.insert(note(0, 60, 2 * q));
                                     track.events.insert(note(4 * q, 64, q));
                                 });
    auto muted = note(2 * q, 67, q);
    muted.muted = true;
    const auto source = addTrack(song, 2,
                                 [&](EditTrack& track)
                                 {
                                     track.transpose = 7; // disregarded as stored
                                     track.events.insert(note(q, 60, q, 80));
                                     track.events.insert(muted);
                                     track.events.insert(controller(3 * q, 1, 50));
                                 });
    const auto sourceBefore = eventsOf(song, source);
    const auto settingsBefore = *song.track(source);

    const auto merged = merge(song, {source}, target);
    CHECK(merged.events == 3);
    CHECK(merged.ramps == 0);
    // The target's C4 ends where the source's starts, as a put does; the muted G4 stays muted.
    CHECK(eventsOf(song, target) == std::vector<Event>{note(0, 60, q), note(q, 60, q, 80), muted,
                                                       controller(3 * q, 1, 50),
                                                       note(4 * q, 64, q)});
    CHECK(eventsOf(song, source) == sourceBefore);
    CHECK(*song.track(source) == settingsBefore);
}

TEST_CASE("Several tracks merge in turn into one above or below them")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto first =
        addTrack(song, 1, [&](EditTrack& track) { track.events.insert(note(0, 60, 2 * q)); });
    const auto target =
        addTrack(song, 2, [&](EditTrack& track) { track.events.insert(note(3 * q, 48, q)); });
    const auto third =
        addTrack(song, 3, [&](EditTrack& track) { track.events.insert(note(0, 60, q, 70)); });

    merge(song, {first, third}, target);
    // The second source's C4, at the same tick, replaces the first's, as it's put after it.
    CHECK(eventsOf(song, target) == std::vector<Event>{note(0, 60, q, 70), note(3 * q, 48, q)});
    CHECK(song.events(first).size() == 1);
    CHECK(song.events(third).size() == 1);
}

TEST_CASE("A merged track's ramps come as ramps, and one meeting the target's is refused")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto target =
        addTrack(song, 1, [&](EditTrack& track) { track.events.insert(note(0, 60, q)); });
    const auto source = addTrack(song, 2);
    const ControllerRamp ramp{.lane = {.kind = Lane::Kind::Controller, .controller = 11},
                              .start = q,
                              .length = 2 * q,
                              .from = 20,
                              .to = 100,
                              .muted = true};
    REQUIRE(song.addRamp(source, ramp).done());

    SECTION("the ramp, muted, and its points made again on the target")
    {
        const auto merged = merge(song, {source}, target);
        CHECK(merged.ramps == 1);
        CHECK(merged.events == 0);
        REQUIRE(song.ramps(target).size() == 1);
        CHECK(song.ramps(target)[0] == ramp);
        CHECK(song.events(target).size() == song.events(source).size() + 1);
        CHECK(song.ramps(source).size() == 1);
    }
    SECTION("refused where the target has a ramp of that controller there")
    {
        auto other = ramp;
        other.start = 2 * q;
        REQUIRE(song.addRamp(target, other).done());
        CHECK(refused(song, {source}, target).find("cc11 ramp") != std::string::npos);
    }
}

TEST_CASE("What a track plays goes into the takes playing on the target")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto target = addTrack(song, 1);
    const auto source = addTrack(song, 2);
    // On the target, take 2 covers bars 2 to 4, but take 1 is chosen over bar 2.
    REQUIRE(song.updatePart(0, target,
                            [&](TrackContent& part)
                            {
                                Take first{1, 0, 4 * bar, 0, {}, 0};
                                Take second{2, bar, 4 * bar, 0, {}, 1};
                                first.events.insert(note(0, 60, q));
                                second.events.insert(note(bar, 62, q));
                                part.takes = {first, second};
                                assignTake(part, {bar, 2 * bar, 1});
                            }));
    // On the source, take 4 over bar 3 is heard over take 3, whose own note there isn't.
    REQUIRE(song.updatePart(0, source,
                            [&](TrackContent& part)
                            {
                                Take first{3, 0, 4 * bar, 0, {}, 0};
                                Take second{4, 2 * bar, 3 * bar, 0, {}, 1};
                                first.events.insert(note(bar + q, 64, q));
                                first.events.insert(note(2 * bar, 65, q));
                                second.events.insert(note(2 * bar + q, 67, q));
                                part.takes = {first, second};
                            }));
    song.reserveTakeIds(5);
    REQUIRE(song.ramps(source).empty());

    merge(song, {source}, target);
    const auto& part = *song.sections()[0]->content(target);
    REQUIRE(part.takes.size() == 2);
    // Bar 2's E4 into take 1, chosen there; bar 3's G4 into take 2, playing there.
    CHECK(part.takes[0].events.all().size() == 2);
    CHECK(part.takes[0].events.all()[1] == note(bar + q, 64, q));
    CHECK(part.takes[1].events.all().size() == 2);
    CHECK(part.takes[1].events.all()[1] == note(2 * bar + q, 67, q));
    // Take 3's F4, not heard, isn't merged; what plays is C4, E4 and G4, take 2's D4 being in
    // bar 2, where take 1 is chosen.
    CHECK(song.events(target).size() == 3);
}

TEST_CASE("Merging as on the source puts the difference in its settings into the events")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto target = addTrack(song, 1,
                                 [&](EditTrack& track)
                                 {
                                     track.transpose = 5;
                                     track.velocityOffset = -10;
                                 });
    const auto source = addTrack(song, 2,
                                 [&](EditTrack& track)
                                 {
                                     track.transpose = 2;
                                     track.velocityOffset = 10;
                                     track.events.insert(note(q, 60, q, 80));
                                     track.events.insert({2 * q, PolyPressure{60, 40}});
                                 });

    SECTION("transpose and velocity, by the source's less the target's")
    {
        merge(song, {source}, target, MergeSound::AsOnSource);
        CHECK(eventsOf(song, target) ==
              std::vector<Event>{note(q, 57, q, 100), {2 * q, PolyPressure{57, 40}}});
    }
    SECTION("a musical time offset, by the difference")
    {
        editTrack(song, source,
                  [&](EditTrack& track) { track.timeOffset = TimeOffset::ticks(q / 2); });
        editTrack(song, target,
                  [&](EditTrack& track) { track.timeOffset = TimeOffset::ticks(q / 4); });
        merge(song, {source}, target, MergeSound::AsOnSource);
        CHECK(song.events(target).all()[0] == note(q + q / 4, 57, q, 100));
    }
    SECTION("milliseconds on one and a musical offset on the other")
    {
        // At 120 BPM, 250 ms is half a quarter note.
        editTrack(song, source, [&](EditTrack& track) { track.timeOffset = 250ms; });
        editTrack(song, target,
                  [&](EditTrack& track) { track.timeOffset = TimeOffset::ticks(q / 4); });
        merge(song, {source}, target, MergeSound::AsOnSource);
        CHECK(song.events(target).all()[0] == note(q + q / 4, 57, q, 100));
    }
    SECTION("as stored, nothing changes")
    {
        merge(song, {source}, target);
        CHECK(eventsOf(song, target) ==
              std::vector<Event>{note(q, 60, q, 80), {2 * q, PolyPressure{60, 40}}});
    }
    SECTION("refused where a note would go out of range, the song left as it was")
    {
        editTrack(song, source, [&](EditTrack& track) { track.events.insert(note(3 * q, 2, q)); });
        CHECK(refused(song, {source}, target, MergeSound::AsOnSource).starts_with("Transposing"));
    }
}

TEST_CASE("Merging as on the source quantises it first, unless the target quantises alike")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto target = addTrack(song, 1);
    const auto source = addTrack(song, 2,
                                 [&](EditTrack& track)
                                 {
                                     track.quantize.on = true;
                                     track.quantize.grid = NoteFraction{1, 4};
                                     track.events.insert(note(q + q / 8, 60, q / 2));
                                 });

    SECTION("the target not quantising: the source's quantise put into its events")
    {
        merge(song, {source}, target, MergeSound::AsOnSource);
        CHECK(song.events(target).all()[0].tick == q);
    }
    SECTION("the target quantising alike: left to the target's")
    {
        editTrack(song, target,
                  [&](EditTrack& track)
                  {
                      track.quantize.on = true;
                      track.quantize.grid = NoteFraction{1, 4};
                  });
        merge(song, {source}, target, MergeSound::AsOnSource);
        CHECK(song.events(target).all()[0].tick == q + q / 8);
    }
}

TEST_CASE("A merge asks about differing settings, and drum maps only where both have one")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song = songAt(ppqn);
    const auto target = addTrack(song, 1);
    const auto alike = addTrack(song, 2, [](EditTrack& track) { track.port = "Other"; });
    const auto offset = addTrack(song, 3, [](EditTrack& track) { track.velocityOffset = 5; });
    const std::array<TrackId, 2> sources{alike, offset};

    auto differences = mergeDifferences(song, sources, target);
    REQUIRE(differences.size() == 1);
    CHECK(differences[0].source == offset);
    CHECK(differences[0].velocity);
    CHECK_FALSE(differences[0].transpose);
    CHECK_FALSE(differences[0].drumMap);

    // A map on one side alone is nothing to ask about.
    editTrack(song, alike, [](EditTrack& track) { track.drumMap = generalMidiDrumMap(); });
    CHECK(mergeDifferences(song, sources, target).size() == 1);
    // On both, the same map is nothing either; different maps are.
    editTrack(song, target, [](EditTrack& track) { track.drumMap = generalMidiDrumMap(); });
    CHECK(mergeDifferences(song, sources, target).size() == 1);
    editTrack(song, target, [](EditTrack& track) { track.drumMap->name = "Studio kit"; });
    differences = mergeDifferences(song, sources, target);
    REQUIRE(differences.size() == 2);
    CHECK(differences[0].source == alike);
    CHECK(differences[0].drumMap);
    CHECK_FALSE(differences[0].settings());
}

TEST_CASE("A merge is refused into one of its sources, or with a track twice")
{
    Song song = songAt(MODAL_ANY_PPQN());
    const auto target = addTrack(song, 1);
    const auto source = addTrack(song, 2);
    CHECK(refused(song, {target}, target) == "A track can't be merged into itself");
    CHECK(refused(song, {source, source}, target) == "The same track is merged twice");
    CHECK(refused(song, {}, target) == "No tracks to merge");
}
