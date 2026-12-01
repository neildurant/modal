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
struct Join
{
    explicit Join(Ppqn ppqn)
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
    Join j{MODAL_ANY_PPQN()};
    // C5 from a beat before the join for two beats, and C5 again half a beat after it; and G4
    // held across, with nothing of its pitch to meet.
    j.takes({j.note(j.at - j.beat, 72, 2 * j.beat), j.note(j.at - j.beat, 67, 3 * j.beat)},
            {j.note(j.at + j.beat / 2, 72, j.beat)});
    CHECK(j.notes(72) == Notes{{j.at - j.beat, 3 * j.beat / 2}, {j.at + j.beat / 2, j.beat}});
    CHECK(j.notes(67) == Notes{{j.at - j.beat, 3 * j.beat}});
    CHECK(j.song.noteCuts(j.track).size() == 1);
    CHECK(j.song.noteCuts(j.track).front() == NoteCut{j.at - j.beat, 72, j.at + j.beat / 2});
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
        CHECK(j.song.noteCuts(j.track).empty());
    }
}

TEST_CASE("a part without anything to resolve at its joins performs as it plays")
{
    Join j{MODAL_ANY_PPQN()};
    j.takes({j.note(0, 60, j.beat), Join::pedal(0, 20, 7)}, {j.note(j.at, 62, j.beat)});
    CHECK_FALSE(performComp(j.part(), resolveComp(j.part())));
    CHECK(&j.song.performedEvents(j.track) == &j.song.events(j.track));
}

TEST_CASE("a pedal held across a join is released by its take, unless the incoming take pedals")
{
    Join j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;

    SECTION("released by the outgoing take, as nothing comes in")
    {
        j.takes({Join::pedal(at - beat, 127), Join::pedal(at + beat, 0)}, {});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + beat, 0}});
    }
    SECTION("into None, it keeps its release too")
    {
        j.takes({Join::pedal(at - beat, 127), Join::pedal(at + beat, 0)}, {},
                [&](TrackContent& part) { assignTake(part, {at, 4 * j.bar, 0}); });
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + beat, 0}});
    }
    SECTION("the incoming take's release first ends it")
    {
        j.takes({Join::pedal(at - beat, 127), Join::pedal(at + 2 * beat, 0)},
                {Join::pedal(at + beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + beat, 0}});
    }
    SECTION("an incoming press while it's down changes nothing, and its release ends it")
    {
        j.takes({Join::pedal(at - beat, 127), Join::pedal(at + 3 * beat, 0)},
                {Join::pedal(at + beat, 127), Join::pedal(at + 2 * beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at + 2 * beat, 0}});
    }
    SECTION("an incoming press from before the join holds it down there")
    {
        j.takes({}, {Join::pedal(at - 2 * beat, 127), Join::pedal(at + beat, 0)});
        CHECK(j.sustain() == Stream{{at, 127}, {at + beat, 0}});
    }
    SECTION("held by both, the higher value plays, and the outgoing release isn't sent")
    {
        j.takes({Join::pedal(at - beat, 100), Join::pedal(at + beat, 0)},
                {Join::pedal(at - 2 * beat, 127), Join::pedal(at + 2 * beat, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 100}, {at, 127}, {at + 2 * beat, 0}});
    }
    SECTION("an incoming event at the join takes effect there")
    {
        j.takes({Join::pedal(at - beat, 127), Join::pedal(at + 2 * beat, 0)}, {Join::pedal(at, 0)});
        CHECK(j.sustain() == Stream{{at - beat, 127}, {at, 0}});
    }
    SECTION("sostenuto and soft follow the same rule")
    {
        j.takes({Join::pedal(at - beat, 127, 66), Join::pedal(at + beat, 0, 66),
                 Join::pedal(at - beat, 127, 67), Join::pedal(at + beat, 0, 67)},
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
    Join j{MODAL_ANY_PPQN()};
    const auto beat = j.beat;
    const auto at = j.at;

    SECTION("centre, where the incoming take hasn't bent")
    {
        j.takes({Join::bend(at - beat, 4096)}, {Join::bend(at + beat, -2048)});
        CHECK(j.bends() == Stream{{at - beat, 4096}, {at, 0}, {at + beat, -2048}});
    }
    SECTION("its own bend from before the join")
    {
        j.takes({Join::bend(at - beat, 4096)}, {Join::bend(at - 2 * beat, -2048)});
        CHECK(j.bends() == Stream{{at - beat, 4096}, {at, -2048}});
    }
    SECTION("nothing, where it bends at the join or the value's the same")
    {
        j.takes({Join::bend(at - beat, 4096)}, {Join::bend(at, 100)});
        CHECK(j.bends() == Stream{{at - beat, 4096}, {at, 100}});
        j.takes({Join::bend(at - beat, 0)}, {});
        CHECK(j.bends() == Stream{{at - beat, 0}});
    }
    SECTION("nothing into None")
    {
        j.takes({Join::bend(at - beat, 4096)}, {},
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
        j.takes({Join::bend(at - beat, 4096)}, {});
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
    Join j{MODAL_ANY_PPQN()};
    j.takes({j.note(j.at - j.beat, 72, 2 * j.beat), Join::pedal(j.at - j.beat, 127),
             Join::pedal(j.at + j.beat, 0)},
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
    CHECK(j.song.noteCuts(j.track).empty());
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
    CHECK(song.noteCuts(id(0)).size() == 1);
    CHECK(song.noteCuts(id(0)).front() == NoteCut{bar + 2 * beat, 67, 2 * bar + beat});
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
}
