// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/playback_plan.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>
#include <modal/core/takes.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

// A track whose part has take 1 over its first four bars and take 2, newer, over bars 2 to 4,
// with take 1 chosen until bar 3, so the join is at bar 3, from take 1 to take 2, and take 2 has
// a bar of its own before it.
struct TwoTakes
{
    explicit TwoTakes(Ppqn ppqn)
        : song{ppqn}
        , bar{ppqn.whole()}
        , beat{ppqn.quarter()}
        , at{2 * bar}
        , track{song.addTrack("Keys")}
    {
    }

    // Puts the two takes, with events of their own.
    void takes(std::vector<Event> outgoing, std::vector<Event> incoming,
               const std::function<void(TrackContent&)>& also = {})
    {
        REQUIRE(song.updatePart(0, track,
                                [&](TrackContent& part)
                                {
                                    Take first{1, 0, 4 * bar, 1, {}, 0};
                                    Take second{2, bar, 4 * bar, 2, {}, 1};
                                    for (auto& event : outgoing)
                                        first.events.insert(event);
                                    for (auto& event : incoming)
                                        second.events.insert(event);
                                    part.takes = {first, second};
                                    assignTake(part, {bar, 2 * bar, 1});
                                    if (also)
                                        also(part);
                                }));
    }

    const TrackContent& part() const { return *song.sections()[0]->content(track); }

    // The join, from take 1 to take 2, and a rule chosen there.
    Join join() const { return {at, 1, 2}; }
    void choose(JoinStream stream, JoinRule rule)
    {
        REQUIRE(song.updatePart(0, track, [&](TrackContent& part)
                                { chooseJoinRule(part, join(), stream, rule); }));
    }
    std::vector<std::pair<Tick, int>> controller(int number) const
    {
        return performed(
            [number](const Event& event) -> std::optional<int>
            {
                const auto* cc = std::get_if<ControlChange>(&event.data);
                return cc && cc->controller == number ? std::optional<int>{cc->value}
                                                      : std::nullopt;
            });
    }

    Event note(Tick tick, int pitch, Tick length) const
    {
        return {tick, Note{static_cast<std::uint8_t>(pitch), 100, length}};
    }
    static Event pedal(Tick tick, int value, int controller = 64)
    {
        return {tick, ControlChange{static_cast<std::uint8_t>(controller),
                                    static_cast<std::uint8_t>(value)}};
    }
    static Event bend(Tick tick, int value)
    {
        return {tick, PitchBend{static_cast<std::int16_t>(value)}};
    }

    // A stream of the performed events, each with its tick and value.
    std::vector<std::pair<Tick, int>>
    performed(const std::function<std::optional<int>(const Event&)>& value) const
    {
        std::vector<std::pair<Tick, int>> found;
        for (const auto& event : song.performedEvents(track).all())
        {
            if (const auto v = value(event))
                found.emplace_back(event.tick, *v);
        }
        return found;
    }
    std::vector<std::pair<Tick, int>> sustain() const
    {
        return performed(
            [](const Event& event) -> std::optional<int>
            {
                const auto* cc = std::get_if<ControlChange>(&event.data);
                return cc && cc->controller == 64 ? std::optional<int>{cc->value} : std::nullopt;
            });
    }
    std::vector<std::pair<Tick, int>> bends() const
    {
        return performed(
            [](const Event& event) -> std::optional<int>
            {
                const auto* bent = std::get_if<PitchBend>(&event.data);
                return bent ? std::optional<int>{bent->value} : std::nullopt;
            });
    }
    // The notes performed, with their ticks and lengths.
    std::vector<std::pair<Tick, Tick>> notes(int pitch) const
    {
        std::vector<std::pair<Tick, Tick>> found;
        for (const auto& event : song.performedEvents(track).all())
        {
            if (const auto* played = std::get_if<Note>(&event.data);
                played && played->pitch == pitch)
                found.emplace_back(event.tick, played->duration);
        }
        return found;
    }

    Song song;
    Tick bar;
    Tick beat;
    Tick at;
    TrackId track;
};

using Stream = std::vector<std::pair<Tick, int>>;
using Notes = std::vector<std::pair<Tick, Tick>>;

} // namespace

TEST_CASE("a note of the same pitch from the incoming take retriggers one held across the join")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    // C5 from a beat before the join for two beats, and C5 again half a beat after it; and G4
    // held across, with nothing of its pitch to meet.
    j.takes({j.note(j.at - j.beat, 72, 2 * j.beat), j.note(j.at - j.beat, 67, 3 * j.beat)},
            {j.note(j.at + j.beat / 2, 72, j.beat)});
    CHECK(j.notes(72) == Notes{{j.at - j.beat, 3 * j.beat / 2}, {j.at + j.beat / 2, j.beat}});
    CHECK(j.notes(67) == Notes{{j.at - j.beat, 3 * j.beat}});
    CHECK(j.song.joinedNotes(j.track).size() == 1);
    CHECK(j.song.joinedNotes(j.track).front() == JoinedNote{j.at - j.beat, 72, j.at + j.beat / 2});
    // Stored as it was, for the editors.
    const auto& stored = j.song.events(j.track);
    REQUIRE(stored.size() == 3);
    CHECK(std::get<Note>(stored[0].data).duration + std::get<Note>(stored[1].data).duration ==
          5 * j.beat);

    SECTION("an edit of the cut note keeps its stored length")
    {
        REQUIRE(j.song.updateEvents(j.track,
                                    [&](EventList& events)
                                    {
                                        for (std::size_t i = 0; i < events.size(); ++i)
                                        {
                                            auto event = events[i];
                                            auto* note = std::get_if<Note>(&event.data);
                                            if (note && note->pitch == 72 && event.tick < j.at)
                                            {
                                                note->velocity = 50;
                                                events.erase(i);
                                                events.insert(event);
                                                return;
                                            }
                                        }
                                    }));
        CHECK(j.notes(72).front().second == 3 * j.beat / 2);
        bool found = false;
        for (const auto& event : j.part().take(1)->events.all())
        {
            if (const auto* note = std::get_if<Note>(&event.data); note && note->pitch == 72)
            {
                CHECK(note->duration == 2 * j.beat);
                CHECK(note->velocity == 50);
                found = true;
            }
        }
        CHECK(found);
    }
    SECTION("into None, the note keeps its end")
    {
        j.takes({j.note(j.at - j.beat, 72, 2 * j.beat)}, {j.note(j.at + j.beat / 2, 72, j.beat)},
                [&](TrackContent& part) { assignTake(part, {j.at, 4 * j.bar, 0}); });
        CHECK(j.notes(72) == Notes{{j.at - j.beat, 2 * j.beat}});
        CHECK(j.song.joinedNotes(j.track).empty());
    }
}

TEST_CASE("a part without anything to resolve at its joins performs as it plays")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    j.takes({j.note(0, 60, j.beat), TwoTakes::pedal(0, 20, 7)}, {j.note(j.at, 62, j.beat)});
    CHECK_FALSE(performComp(j.part(), resolveComp(j.part())));
    CHECK(&j.song.performedEvents(j.track) == &j.song.events(j.track));
}

TEST_CASE("a pedal held across a join is released by its take, unless the incoming take pedals")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;

    SECTION("released by the outgoing take, as nothing comes in")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + beat, 0)}, {});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + beat, 0}});
    }
    SECTION("into None, it keeps its release too")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + beat, 0)}, {},
                [&](TrackContent& part) { assignTake(part, {at, 4 * j.bar, 0}); });
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + beat, 0}});
    }
    SECTION("the incoming take's release first ends it")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + 2 * beat, 0)},
                {TwoTakes::pedal(at + beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + beat, 0}});
    }
    SECTION("an incoming press while it's down changes nothing, and its release ends it")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + 3 * beat, 0)},
                {TwoTakes::pedal(at + beat, 127), TwoTakes::pedal(at + 2 * beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + 2 * beat, 0}});
    }
    SECTION("an incoming press from before the join holds it down there")
    {
        j.takes({}, {TwoTakes::pedal(at - 2 * beat, 127), TwoTakes::pedal(at + beat, 0)});
        CHECK(j.sustain() == Stream{{at, 127}, {at + beat, 0}});
    }
    SECTION("held by both, the higher value plays, and the outgoing release isn't sent")
    {
        j.takes({TwoTakes::pedal(at - beat, 100), TwoTakes::pedal(at + beat, 0)},
                {TwoTakes::pedal(at - 2 * beat, 127), TwoTakes::pedal(at + 2 * beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 100}, {at, 127}, {at + 2 * beat, 0}});
    }
    SECTION("an incoming event at the join takes effect there")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + 2 * beat, 0)},
                {TwoTakes::pedal(at, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at, 0}});
    }
    SECTION("sostenuto and soft follow the same rule")
    {
        j.takes({TwoTakes::pedal(at - beat, 127, 66), TwoTakes::pedal(at + beat, 0, 66),
                 TwoTakes::pedal(at - beat, 127, 67), TwoTakes::pedal(at + beat, 0, 67)},
                {});
        std::vector<std::pair<int, Tick>> released;
        for (const auto& event : j.song.performedEvents(j.track).all())
        {
            if (const auto* cc = std::get_if<ControlChange>(&event.data); cc && cc->value == 0)
                released.emplace_back(cc->controller, event.tick);
        }
        CHECK(released == std::vector<std::pair<int, Tick>>{{66, at + beat}, {67, at + beat}});
    }
}

TEST_CASE("pitch bend and aftertouch take the incoming take's value at the join")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;

    SECTION("centre, where the incoming take hasn't bent")
    {
        j.takes({TwoTakes::bend(at - beat, 4096)}, {TwoTakes::bend(at + beat, -2048)});
        CHECK(j.bends() == Stream{{at - beat, 4096}, {at, 0}, {at + beat, -2048}});
    }
    SECTION("its own bend from before the join")
    {
        j.takes({TwoTakes::bend(at - beat, 4096)}, {TwoTakes::bend(at - 2 * beat, -2048)});
        CHECK(j.bends() == Stream{{at - beat, 4096}, {at, -2048}});
    }
    SECTION("nothing, where it bends at the join or the value's the same")
    {
        j.takes({TwoTakes::bend(at - beat, 4096)}, {TwoTakes::bend(at, 100)});
        CHECK(j.bends() == Stream{{at - beat, 4096}, {at, 100}});
        j.takes({TwoTakes::bend(at - beat, 0)}, {});
        CHECK(j.bends() == Stream{{at - beat, 0}});
    }
    SECTION("nothing into None")
    {
        j.takes({TwoTakes::bend(at - beat, 4096)}, {},
                [&](TrackContent& part) { assignTake(part, {at, 4 * j.bar, 0}); });
        CHECK(j.bends() == Stream{{at - beat, 4096}});
    }
    SECTION("aftertouch back to rest")
    {
        j.takes({{at - beat, ChannelPressure{90}}}, {});
        std::vector<std::pair<Tick, int>> pressed;
        for (const auto& event : j.song.performedEvents(j.track).all())
        {
            if (const auto* p = std::get_if<ChannelPressure>(&event.data))
                pressed.emplace_back(event.tick, p->value);
        }
        CHECK(pressed == Stream{{at - beat, 90}, {at, 0}});
    }
    SECTION("a ramp over the join decides the value there")
    {
        j.takes({TwoTakes::bend(at - beat, 4096)}, {});
        const ControllerRamp ramp{.lane = {.kind = Lane::Kind::PitchBend, .controller = 0},
                                  .start = at - beat / 2,
                                  .length = beat,
                                  .from = 0,
                                  .to = 1000};
        REQUIRE(j.song.addRamp(j.track, ramp).done());
        const auto bends = j.bends();
        CHECK(bends.front() == std::pair<Tick, int>{at - beat, 4096});
        CHECK(std::ranges::find(bends, std::pair<Tick, int>{at, 0}) == bends.end());
        CHECK(std::ranges::find(bends, std::pair<Tick, int>{at, 500}) != bends.end());
    }
}

TEST_CASE("playback, export, Bake and copies of the comp hear the join rules")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    j.takes({j.note(j.at - j.beat, 72, 2 * j.beat), TwoTakes::pedal(j.at - j.beat, 127),
             TwoTakes::pedal(j.at + j.beat, 0)},
            {j.note(j.at + j.beat / 2, 72, j.beat)});
    const auto performed = j.song.performedEvents(j.track);

    const auto exported = exportSmf(j.song);
    REQUIRE(exported.error.empty());
    const auto midi = importSmf(exported.bytes);
    REQUIRE(midi.song);
    const auto quarter = midi.song->ppqn().quarter();
    std::vector<std::pair<int, Tick>> imported;
    for (const auto& event : midi.song->events(midi.song->tracks().front()->id()).all())
    {
        if (const auto* note = std::get_if<Note>(&event.data))
            imported.emplace_back(note->pitch, note->duration);
        else if (const auto* cc = std::get_if<ControlChange>(&event.data); cc && cc->value == 0)
            imported.emplace_back(cc->controller, event.tick);
    }
    CHECK(imported == std::vector<std::pair<int, Tick>>{
                          {72, 3 * quarter / 2}, {72, quarter}, {64, 9 * quarter}});

    // Take from comp over the section, and then Bake in place, keep what's performed.
    REQUIRE(createTakeFromComp(j.song, 0, j.track, 0, 4 * j.bar) != 0);
    CHECK(j.song.performedEvents(j.track) == performed);
    REQUIRE(bakeComp(j.song, 0, j.track) != 0);
    CHECK(j.song.events(j.track) == performed);
    CHECK(j.song.joinedNotes(j.track).empty());
}

TEST_CASE("baking the comp to another track writes what plays, the source left as it was")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    j.takes({j.note(j.at - j.beat, 72, 2 * j.beat), TwoTakes::pedal(j.at - j.beat, 127),
             TwoTakes::pedal(j.at + j.beat, 0)},
            {j.note(j.at + j.beat / 2, 72, j.beat)});
    const ControllerRamp ramp{.lane = {.kind = Lane::Kind::Controller, .controller = 7},
                              .start = 3 * j.bar,
                              .length = j.beat,
                              .from = 0,
                              .to = 100};
    REQUIRE(j.song.addRamp(j.track, ramp).done());
    const auto copy = j.song.addTrack("Copy");
    const auto performed = j.song.performedEvents(j.track);
    const auto source = *j.song.sections()[0]->content(j.track);
    const auto part = [&](std::size_t section) -> const TrackContent&
    { return *j.song.sections()[section]->content(copy); };

    SECTION("the whole track: what plays, one plain take, the ramp still a ramp")
    {
        const auto made = bakeCompToTrack(j.song, j.track, copy, 0, j.song.end());
        REQUIRE(made != 0);
        CHECK(j.song.performedEvents(copy) == performed);
        CHECK(j.song.events(copy) == performed);
        REQUIRE(part(0).takes.size() == 1);
        CHECK(part(0).takes.front().id == made);
        CHECK(part(0).comp.empty());
        CHECK(part(0).ramps == std::vector<ControllerRamp>{ramp});
        CHECK(*j.song.sections()[0]->content(j.track) == source);
        CHECK(j.song.nextTakeId() == made + 1);
    }
    SECTION("across a section's start, one number in both")
    {
        j.song.splitSection(3 * j.bar, "B");
        const auto made = bakeCompToTrack(j.song, j.track, copy, 0, j.song.end());
        REQUIRE(made != 0);
        CHECK(j.song.performedEvents(copy) == performed);
        CHECK(part(0).takes.front().id == made);
        CHECK(part(1).takes.front().id == made);
    }
    SECTION("a range over a track with music: what it had outside the range stays")
    {
        j.song.updateEvents(copy,
                            [&](EventList& events)
                            {
                                events.insert(j.note(0, 40, j.beat));
                                events.insert(j.note(j.at, 41, j.beat));
                                events.insert(j.note(3 * j.bar, 42, j.beat));
                            });
        REQUIRE(bakeCompToTrack(j.song, j.track, copy, j.at, 3 * j.bar) != 0);
        std::vector<std::pair<Tick, int>> notes;
        for (const auto& event : j.song.performedEvents(copy).all())
        {
            if (const auto* note = std::get_if<Note>(&event.data))
                notes.emplace_back(event.tick, note->pitch);
        }
        // Its own at bars 1 and 4, the 41 at the range's start gone; the source's 72 starting
        // in the range, and not the one before it.
        CHECK(notes ==
              std::vector<std::pair<Tick, int>>{{0, 40}, {j.at + j.beat / 2, 72}, {3 * j.bar, 42}});
        CHECK(part(0).takes.size() == 1);
        CHECK(part(0).ramps.empty());
    }
    SECTION("nothing to bake")
    {
        CHECK(bakeCompToTrack(j.song, j.track, j.track, 0, j.song.end()) == 0);
        CHECK(bakeCompToTrack(j.song, j.track, copy, j.bar, j.bar) == 0);
        const auto empty = j.song.addTrack("Empty");
        CHECK(bakeCompToTrack(j.song, empty, copy, 0, j.song.end()) == 0);
    }
}

TEST_CASE("the join trial song reads, a case of each rule on a track of its own")
{
    std::ifstream file{std::string{MODAL_FIXTURE_DIR} + "/joins.modal", std::ios::binary};
    REQUIRE(file);
    const std::string text{std::istreambuf_iterator<char>{file}, {}};
    const auto read = readSong(text, kPpqn);
    REQUIRE(read.song);
    const auto& song = *read.song;
    const auto beat = kPpqn.quarter();
    const auto bar = kPpqn.whole();
    const auto id = [&](std::size_t track) { return song.tracks()[track]->id(); };
    // G4 held from 2:3 for a bar, retriggered by take 2's at 3:2.
    CHECK(song.joinedNotes(id(0)).size() == 1);
    CHECK(song.joinedNotes(id(0)).front() == JoinedNote{bar + 2 * beat, 67, 2 * bar + beat});
    // The pedal pressed at 2:3 released by take 1 at 3:3, then take 2's own at 4:1.
    std::vector<std::pair<Tick, int>> sustain;
    for (const auto& event : song.performedEvents(id(1)).all())
    {
        if (const auto* cc = std::get_if<ControlChange>(&event.data))
            sustain.emplace_back(event.tick, cc->value);
    }
    CHECK(sustain == std::vector<std::pair<Tick, int>>{{bar + 2 * beat, 127},
                                                       {2 * bar + 2 * beat, 0},
                                                       {3 * bar, 127},
                                                       {3 * bar + 3 * beat, 0}});
    // The bend from 2:3 back to centre at the join.
    std::vector<std::pair<Tick, int>> bends;
    for (const auto& event : song.performedEvents(id(2)).all())
    {
        if (const auto* bent = std::get_if<PitchBend>(&event.data))
            bends.emplace_back(event.tick, bent->value);
    }
    CHECK(bends == std::vector<std::pair<Tick, int>>{{bar + 2 * beat, 4096}, {2 * bar, 0}});

    // And the playback plan sends them: the pedal's release at 3:3, and the bend to centre.
    const auto plan = compilePlan(song, [](auto) { return DestinationId{1}; });
    std::vector<std::pair<Tick, int>> sent;
    for (const auto& event : plan.events)
    {
        const auto bytes = event.message.view();
        if (bytes.size() == 3 && (bytes[0] & 0x0F) > 2)
            continue; // the first three tracks' channels
        if (bytes.size() == 3 && (bytes[0] & 0xF0) == 0xB0 && bytes[1] == 64)
            sent.emplace_back(event.tick, bytes[2]);
        if (bytes.size() == 3 && (bytes[0] & 0xF0) == 0xE0)
            sent.emplace_back(event.tick, (bytes[2] << 7 | bytes[1]) - 8192);
    }
    CHECK(sent == std::vector<std::pair<Tick, int>>{{bar + 2 * beat, 127},
                                                    {bar + 2 * beat, 4096},
                                                    {2 * bar, 0},
                                                    {2 * bar + 2 * beat, 0},
                                                    {3 * bar, 127},
                                                    {3 * bar + 3 * beat, 0}});

    // Pedal held: take 2's press from 2:4, held at the join, added there until its release.
    std::vector<std::pair<Tick, int>> held;
    for (const auto& event : song.performedEvents(id(3)).all())
    {
        if (const auto* cc = std::get_if<ControlChange>(&event.data))
            held.emplace_back(event.tick, cc->value);
    }
    CHECK(held == std::vector<std::pair<Tick, int>>{{2 * bar, 127}, {2 * bar + beat, 0}});
    // Values: the program and CC 7 differ at entry from what's carried, so each is listed.
    const auto& values = *song.sections()[0]->content(id(4));
    const auto items = joinItems(values, partJoins(values).front());
    REQUIRE(items.size() == 2);
    CHECK(items[0].stream == JoinStream{JoinStream::Kind::Controller, 7});
    CHECK(items[0].carried == 100);
    CHECK(items[0].entry == 60);
    CHECK(items[0].next == 80);
    CHECK(items[1].stream == JoinStream{JoinStream::Kind::Program, 0});
    CHECK(items[1].carried == 5);
    CHECK(items[1].entry == 12);
    CHECK(items[1].next == 14);
}

TEST_CASE("a note pair across a join can be tied or keep the outgoing note instead")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    j.takes({j.note(j.at - beat, 60, 3 * beat)}, {j.note(j.at + beat, 60, 2 * beat)});
    CHECK(j.notes(60) == Notes{{j.at - beat, 2 * beat}, {j.at + beat, 2 * beat}});
    const auto items = joinItems(j.part(), j.join());
    REQUIRE(items.size() == 1);
    CHECK(items[0].stream == JoinStream{JoinStream::Kind::Note, 60});
    CHECK(items[0].rule == JoinRule::Retrigger);
    CHECK_FALSE(items[0].chosen);
    CHECK(items[0].outgoingStart == j.at - beat);
    CHECK(items[0].outgoingEnd == j.at + 2 * beat);
    CHECK(items[0].incomingStart == j.at + beat);
    CHECK(items[0].incomingEnd == j.at + 3 * beat);
    // Tied: the first attack, to the later end.
    j.choose({JoinStream::Kind::Note, 60}, JoinRule::Tie);
    CHECK(j.notes(60) == Notes{{j.at - beat, 4 * beat}});
    // Drawn as played: the outgoing note to its later end, the incoming one not played.
    CHECK(std::ranges::equal(j.song.joinedNotes(j.track),
                             std::vector<JoinedNote>{{j.at - beat, 60, j.at + 3 * beat},
                                                     {j.at + beat, 60, j.at + beat}}));
    CHECK(joinItems(j.part(), j.join())[0].chosen);
    // Kept: the outgoing note to its own end, without the incoming one.
    j.choose({JoinStream::Kind::Note, 60}, JoinRule::KeepOutgoing);
    CHECK(j.notes(60) == Notes{{j.at - beat, 3 * beat}});
    CHECK(std::ranges::equal(j.song.joinedNotes(j.track),
                             std::vector<JoinedNote>{{j.at + beat, 60, j.at + beat}}));
    // Back to the default, nothing's kept.
    j.choose({JoinStream::Kind::Note, 60}, JoinRule::Retrigger);
    CHECK(j.part().joins.empty());
    CHECK(j.notes(60) == Notes{{j.at - beat, 2 * beat}, {j.at + beat, 2 * beat}});
}

TEST_CASE("a pedal across a join can keep the outgoing release, or follow the incoming take")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;
    const JoinStream sustain{JoinStream::Kind::Controller, 64};
    SECTION("the outgoing release, though the incoming take holds the pedal")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + 2 * beat, 0)},
                {TwoTakes::pedal(at - 2 * beat, 127), TwoTakes::pedal(at + 3 * beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + 3 * beat, 0}});
        j.choose(sustain, JoinRule::OutgoingRelease);
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + 2 * beat, 0}});
    }
    SECTION("the incoming take's own state from the join")
    {
        j.takes({TwoTakes::pedal(at - beat, 127), TwoTakes::pedal(at + 2 * beat, 0)}, {});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + 2 * beat, 0}});
        const auto items = joinItems(j.part(), j.join());
        REQUIRE(items.size() == 1);
        CHECK(items[0].stream == sustain);
        CHECK(items[0].rule == JoinRule::Held);
        j.choose(sustain, JoinRule::IncomingOnly);
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at, 0}});
    }
}

TEST_CASE("pitch bend across a join can be carried or take the incoming take's next value")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;
    const JoinStream bend{JoinStream::Kind::PitchBend, 0};
    j.takes({TwoTakes::bend(at - beat, 4096)}, {TwoTakes::bend(at + beat, -2048)});
    CHECK(j.bends() == Stream{{at - beat, 4096}, {at, 0}, {at + beat, -2048}});
    const auto items = joinItems(j.part(), j.join());
    REQUIRE(items.size() == 1);
    CHECK(items[0].stream == bend);
    CHECK(items[0].rule == JoinRule::AtEntry);
    CHECK(items[0].carried == 4096);
    CHECK(items[0].entry == 0);
    CHECK(items[0].next == -2048);
    CHECK(items[0].nextAt == at + beat);
    j.choose(bend, JoinRule::Carry);
    CHECK(j.bends() == Stream{{at - beat, 4096}, {at + beat, -2048}});
    // Next moves take 2's first bend to the join, rather than sending it twice.
    j.choose(bend, JoinRule::Next);
    CHECK(j.bends() == Stream{{at - beat, 4096}, {at, -2048}});
}

TEST_CASE("a controller carried across a join can take the incoming take's value instead")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;
    const auto volume = [](Tick tick, int value)
    { return Event{tick, ControlChange{7, static_cast<std::uint8_t>(value)}}; };
    j.takes({volume(at - beat, 100)}, {volume(j.bar, 60), volume(at + beat, 80)});
    CHECK(j.controller(7) == Stream{{at - beat, 100}, {at + beat, 80}});
    const auto items = joinItems(j.part(), j.join());
    REQUIRE(items.size() == 1);
    CHECK(items[0].stream == JoinStream{JoinStream::Kind::Controller, 7});
    CHECK(items[0].rule == JoinRule::Carry);
    CHECK(items[0].carried == 100);
    CHECK(items[0].entry == 60);
    CHECK(items[0].next == 80);
    j.choose({JoinStream::Kind::Controller, 7}, JoinRule::AtEntry);
    CHECK(j.controller(7) == Stream{{at - beat, 100}, {at, 60}, {at + beat, 80}});
    j.choose({JoinStream::Kind::Controller, 7}, JoinRule::Next);
    CHECK(j.controller(7) == Stream{{at - beat, 100}, {at, 80}});
}

TEST_CASE("a program taken at a join brings the incoming take's bank before it")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    j.takes(
        {{0, ProgramChange{5}}},
        {{j.bar, ControlChange{0, 1}}, {j.bar, ControlChange{32, 2}}, {j.bar, ProgramChange{9}}});
    const JoinStream program{JoinStream::Kind::Program, 0};
    const auto items = joinItems(j.part(), j.join());
    CHECK(std::ranges::count(items, program, &JoinItem::stream) == 1);
    j.choose(program, JoinRule::AtEntry);
    std::vector<EventData> there;
    for (const auto& event : j.song.performedEvents(j.track).startingIn(j.at, j.at + 1))
        there.push_back(event.data);
    CHECK(there ==
          std::vector<EventData>{ControlChange{0, 1}, ControlChange{32, 2}, ProgramChange{9}});
}

TEST_CASE("a join sends no program already playing, as a synth may reload its sound on one")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const JoinStream program{JoinStream::Kind::Program, 0};
    // The program changes performed, with their ticks; and the bank selects.
    const auto programs = [&]
    {
        return j.performed(
            [](const Event& event) -> std::optional<int>
            {
                const auto* change = std::get_if<ProgramChange>(&event.data);
                return change ? std::optional<int>{change->program} : std::nullopt;
            });
    };
    using Stream = std::vector<std::pair<Tick, int>>;
    SECTION("the track's own program")
    {
        REQUIRE(j.song.updateTrack(j.track, [](Track& track) { track.programSetup.program = 9; }));
        j.takes({}, {Event{j.bar, ProgramChange{9}}});
        j.choose(program, JoinRule::AtEntry);
        CHECK(programs().empty());
    }
    SECTION("an earlier section's program")
    {
        j.takes({Event{0, ProgramChange{9}}}, {Event{j.bar, ProgramChange{9}}});
        REQUIRE(j.song.splitSection(j.bar, "Second"));
        REQUIRE(j.song.updatePart(
            1, j.track, [&](TrackContent& part)
            { chooseJoinRule(part, {j.at - j.bar, 1, 2}, program, JoinRule::AtEntry); }));
        CHECK(programs() == Stream{{0, 9}});
    }
    SECTION("the same program in the same bank, but not in another")
    {
        const bool other = GENERATE(false, true);
        j.takes({{0, ControlChange{0, 1}}, {0, ProgramChange{9}}},
                {{j.bar, ControlChange{0, static_cast<std::uint8_t>(other ? 2 : 1)}},
                 {j.bar, ProgramChange{9}}});
        j.choose(program, JoinRule::AtEntry);
        CHECK(programs() == (other ? Stream{{0, 9}, {j.at, 9}} : Stream{{0, 9}}));
        CHECK(j.controller(0) == (other ? Stream{{0, 1}, {j.at, 2}} : Stream{{0, 1}}));
    }
    SECTION("the next program, moved to the join rather than sent twice")
    {
        j.takes({Event{0, ProgramChange{5}}}, {Event{j.at + j.beat, ProgramChange{14}}});
        j.choose(program, JoinRule::Next);
        CHECK(programs() == Stream{{0, 5}, {j.at, 14}});
    }
}

TEST_CASE("a join moves within the time both its takes cover, its choices with it")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;
    // Each take with a note a beat before the join: take 1's plays until the join moves over it.
    j.takes({j.note(at - beat, 60, beat / 2), TwoTakes::bend(at - beat, 4096)},
            {j.note(at - beat, 64, beat / 2), TwoTakes::bend(at + beat, -2048)});
    const JoinStream bend{JoinStream::Kind::PitchBend, 0};
    j.choose(bend, JoinRule::Carry);
    using Why = JoinLimit::Why;
    const auto limits = joinLimits(j.part(), j.join());
    REQUIRE(limits);
    // Take 2 starts a bar before the join; take 1 runs to the part's end.
    CHECK(limits->earliest == JoinLimit{j.bar, Why::IncomingStarts, j.bar});
    CHECK(limits->latest == JoinLimit{4 * j.bar - 1, Why::PartEnds, 4 * j.bar});
    CHECK_FALSE(joinLimits(j.part(), {at + 1, 1, 2}));
    const auto move = [&](Tick to)
    {
        bool moved = false;
        j.song.updatePart(0, j.track,
                          [&](TrackContent& part) { moved = moveJoin(part, j.join(), to); });
        return moved;
    };
    SECTION("earlier, notes in the time it passes over changing take")
    {
        CHECK(j.notes(60) == std::vector<std::pair<Tick, Tick>>{{at - beat, beat / 2}});
        REQUIRE(move(at - beat));
        CHECK(partJoins(j.part()) == std::vector<Join>{{at - beat, 1, 2}});
        CHECK(j.notes(60).empty());
        CHECK(j.notes(64) == std::vector<std::pair<Tick, Tick>>{{at - beat, beat / 2}});
        REQUIRE(j.part().joins.size() == 1);
        CHECK(j.part().joins[0].at == at - beat);
        CHECK(j.part().joins[0].rule == JoinRule::Carry);
    }
    SECTION("later")
    {
        REQUIRE(move(at + beat));
        CHECK(partJoins(j.part()) == std::vector<Join>{{at + beat, 1, 2}});
        REQUIRE(j.part().joins.size() == 1);
        CHECK(j.part().joins[0].at == at + beat);
    }
    SECTION("to its limits, but not past them")
    {
        CHECK_FALSE(move(j.bar - 1));
        CHECK_FALSE(move(4 * j.bar));
        REQUIRE(move(j.bar));
        CHECK(partJoins(j.part()) == std::vector<Join>{{j.bar, 1, 2}});
    }
}

TEST_CASE("a choice at a join goes when the join does, and moves with it")
{
    TwoTakes j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    j.takes({TwoTakes::bend(j.at - beat, 4096)}, {TwoTakes::bend(j.at + beat, -2048)});
    const JoinStream bend{JoinStream::Kind::PitchBend, 0};
    j.choose(bend, JoinRule::Carry);
    REQUIRE(j.part().joins.size() == 1);
    SECTION("splitting the section moves it into the second")
    {
        REQUIRE(j.song.splitSection(j.bar, "Second"));
        const auto* part = j.song.sections()[1]->content(j.track);
        REQUIRE(part != nullptr);
        REQUIRE(part->joins.size() == 1);
        CHECK(part->joins[0].at == j.at - j.bar);
        CHECK(j.bends() == Stream{{j.at - beat, 4096}, {j.at + beat, -2048}});
    }
    SECTION("choosing take 1 over the join takes it away")
    {
        REQUIRE(j.song.updatePart(0, j.track, [&](TrackContent& part)
                                  { assignTake(part, {0, 4 * j.bar, 1}); }));
        CHECK(j.part().joins.empty());
    }
}

TEST_CASE("choices at joins are saved with the version of the rules, and read back")
{
    TwoTakes j{kPpqn};
    const auto beat = j.beat;
    j.takes({j.note(j.at - beat, 60, 3 * beat), TwoTakes::pedal(j.at - beat, 127),
             TwoTakes::pedal(j.at + 2 * beat, 0), TwoTakes::bend(j.at - beat, 4096)},
            {j.note(j.at + beat, 60, 2 * beat), TwoTakes::pedal(j.at - 2 * beat, 127),
             TwoTakes::pedal(j.at + 3 * beat, 0)});
    j.choose({JoinStream::Kind::Note, 60}, JoinRule::Tie);
    j.choose({JoinStream::Kind::Controller, 64}, JoinRule::OutgoingRelease);
    j.choose({JoinStream::Kind::PitchBend, 0}, JoinRule::Carry);
    j.choose({JoinStream::Kind::Program, 0}, JoinRule::Next);
    const auto text = writeSong(j.song);
    CHECK(text.find(" join-rules=1") != std::string::npos);
    CHECK(text.find("    join 3:1:0 1 2 note C4 tie\n"
                    "    join 3:1:0 1 2 cc 64 outgoing-release\n"
                    "    join 3:1:0 1 2 program next\n"
                    "    join 3:1:0 1 2 bend carry\n") != std::string::npos);
    const auto read = readSong(text, kPpqn);
    REQUIRE(read.song);
    const auto& part = *read.song->sections()[0]->content(read.song->tracks()[0]->id());
    CHECK(part.joins == j.part().joins);
    CHECK(read.song->performedEvents(read.song->tracks()[0]->id()) ==
          j.song.performedEvents(j.track));
}

TEST_CASE("a song made by later rules at joins is refused, and one without them follows rules 1")
{
    TwoTakes j{kPpqn};
    j.takes({j.note(0, 60, j.beat)}, {j.note(j.at, 62, j.beat)});
    const auto text = writeSong(j.song);
    const std::string field = " join-rules=1";
    const auto rules = text.find(field);
    REQUIRE(rules != std::string::npos);
    auto later = text;
    later.replace(rules, field.size(), " join-rules=2");
    const auto refused = readSong(later, kPpqn);
    CHECK_FALSE(refused.song);
    CHECK(refused.error.find("needs a newer Modal") != std::string::npos);
    auto without = text;
    without.erase(rules, field.size());
    CHECK(readSong(without, kPpqn).song);
    // A choice naming no join is refused.
    auto stray = text;
    const auto comp = stray.find("    comp ");
    REQUIRE(comp != std::string::npos);
    stray.insert(stray.find('\n', comp) + 1, "    join 2:1:0 1 2 bend carry\n");
    const auto strayRead = readSong(stray, kPpqn);
    CHECK_FALSE(strayRead.song);
    CHECK(strayRead.error.find("no join") != std::string::npos);
}
