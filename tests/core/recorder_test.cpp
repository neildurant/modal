// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/edit_track.hpp"
#include "support/ppqn.hpp"

#include <modal/core/recorder.hpp>
#include <modal/core/takes.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

using namespace modal::core;
using namespace modal::test;
using namespace std::chrono_literals;
using std::chrono::nanoseconds;
using Bytes = std::vector<std::uint8_t>;

namespace
{

constexpr std::uint64_t kPlay = 7;
constexpr InputId kInput{0};

// A song at 120 BPM, so a quarter note is 500 ms at any resolution.
Song songAt(Ppqn ppqn)
{
    Song song{ppqn};
    song.updateTempo([&](TempoMap& tempo) { tempo.set(0, Tempo{500'000}); });
    return song;
}

TrackId addTrack(Song& song, int channel, const std::function<void(EditTrack&)>& edit = {})
{
    const auto id = song.addTrack();
    editTrack(song, id,
              [&](EditTrack& track)
              {
                  track.channel = channel;
                  track.arm = true;
                  if (edit)
                  {
                      edit(track);
                  }
              });
    return id;
}

StampedInput stamped(nanoseconds songTime, const Bytes& bytes, InputId input = kInput,
                     std::uint64_t play = kPlay)
{
    StampedInput result;
    result.input = input;
    result.play = play;
    result.songTime = songTime;
    result.chunk.time = 10s + songTime;
    result.chunk.size = static_cast<std::uint8_t>(bytes.size());
    std::ranges::copy(bytes, result.chunk.bytes.begin());
    return result;
}

std::vector<Event> eventsOf(const Song& song, TrackId id)
{
    const auto events = song.events(id).all();
    return {events.begin(), events.end()};
}

Event note(Tick tick, std::uint8_t pitch, Tick duration, std::uint8_t velocity = 100,
           std::uint8_t releaseVelocity = 64)
{
    return {tick, Note{pitch, velocity, duration, releaseVelocity}};
}

Event cc(Tick tick, std::uint8_t controller, std::uint8_t value)
{
    return {tick, ControlChange{controller, value}};
}

} // namespace

TEST_CASE("a take is recorded onto the armed track, at the ticks it was played")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 3);
    const auto unarmed = addTrack(song, 4, [](EditTrack& track) { track.arm = false; });

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(0ms, {0x95, 60, 100})); // input channel 6: rechannelised
    recorder.receive(stamped(250ms, {0x85, 60, 30}));
    recorder.receive(stamped(500ms, {0x90, 62, 90}));
    recorder.receive(stamped(500ms, {0xB0, 7, 100}));
    recorder.receive(stamped(625ms, {0xE0, 0, 0x40}));
    recorder.receive(stamped(750ms, {0x90, 62, 0})); // a note-on at velocity 0 is a note-off
    recorder.receive(stamped(1000ms, {0xC0, 5}));
    recorder.receive(stamped(1000ms, {0xD0, 40}));
    recorder.receive(stamped(1000ms, {0xA0, 62, 50}));
    const Song result = recorder.finish(4 * q);

    CHECK(eventsOf(result, id) == std::vector<Event>{
                                      note(0, 60, q / 2, 100, 30),
                                      cc(q, 7, 100),
                                      note(q, 62, q / 2, 90, 64),
                                      {q + q / 4, PitchBend{0}},
                                      {2 * q, ProgramChange{5}},
                                      {2 * q, ChannelPressure{40}},
                                      {2 * q, PolyPressure{62, 50}},
                                  });
    CHECK(result.track(id)->channel == 3);
    CHECK(result.events(unarmed).empty());
    CHECK(song.events(id).empty()); // the song recorded onto is unchanged
}

TEST_CASE("input from another play, or while stopped, isn't recorded")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(0ms, {0x90, 60, 100}, kInput, 0));
    recorder.receive(stamped(0ms, {0x90, 61, 100}, kInput, kPlay + 1));
    CHECK(eventsOf(recorder.finish(ppqn.whole()), id).empty());
}

TEST_CASE("a track's time offset is taken off, so the take plays back as it was heard")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto late = addTrack(song, 1, [](EditTrack& track) { track.timeOffset = 125ms; });
    const auto early = addTrack(song, 2, [](EditTrack& track) { track.timeOffset = -125ms; });

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(625ms, {0x90, 60, 100}));
    recorder.receive(stamped(875ms, {0x80, 60, 64}));
    const Song result = recorder.finish(4 * q);
    CHECK(eventsOf(result, late) == std::vector<Event>{note(q, 60, q / 2)});
    CHECK(eventsOf(result, early) == std::vector<Event>{note(q + q / 2, 60, q / 2)});
}

TEST_CASE("from a count-in, only what's held at the record point is kept, starting there")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    // Recording from bar 2, with a one-bar count-in (or pre-roll).
    Recorder recorder{song, kPlay, 4 * q};
    recorder.receive(stamped(500ms, {0x90, 60, 100})); // played and let go
    recorder.receive(stamped(750ms, {0x80, 60, 64}));
    recorder.receive(stamped(1000ms, {0xB0, 1, 50})); // other controllers are dropped
    recorder.receive(stamped(1500ms, {0xB0, 64, 127}));
    recorder.receive(stamped(1750ms, {0x90, 64, 80})); // still held at the record point
    recorder.receive(stamped(1875ms, {0xB0, 66, 127}));
    recorder.receive(stamped(1900ms, {0xB0, 66, 0})); // let go again
    recorder.receive(stamped(1950ms, {0x90, 65, 70}));
    recorder.receive(stamped(2000ms, {0x80, 65, 64})); // released exactly at the record point
    recorder.receive(stamped(2500ms, {0x80, 64, 64}));
    recorder.receive(stamped(2500ms, {0xB0, 64, 0}));

    CHECK(eventsOf(recorder.finish(8 * q), id) == std::vector<Event>{
                                                      cc(4 * q, 64, 127),
                                                      note(4 * q, 64, q, 80),
                                                      cc(5 * q, 64, 0),
                                                  });
}

TEST_CASE("input before the song's start is a count-in to bar 1")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(-500ms, {0x90, 60, 100}));
    recorder.receive(stamped(-250ms, {0x80, 60, 64})); // dropped
    recorder.receive(stamped(-125ms, {0x90, 62, 100}));
    recorder.receive(stamped(250ms, {0x80, 62, 64}));
    CHECK(eventsOf(recorder.finish(4 * q), id) == std::vector<Event>{note(0, 62, q / 2)});
}

TEST_CASE("notes held when recording stops end there and the pedal state carries")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(0ms, {0xB0, 64, 100}));
    recorder.receive(stamped(0ms, {0x90, 60, 100}));
    recorder.receive(stamped(250ms, {0x90, 62, 100}));
    recorder.receive(stamped(750ms, {0x80, 62, 64}));  // after the stop
    recorder.receive(stamped(500ms, {0x90, 64, 100})); // at the stop: not recorded
    recorder.receive(stamped(500ms, {0xB0, 7, 100}));

    CHECK(eventsOf(recorder.finish(q), id) == std::vector<Event>{
                                                  cc(0, 64, 100),
                                                  note(0, 60, q),
                                                  note(q / 2, 62, q / 2),
                                              });
}

TEST_CASE("a loop's next pass starts again what was held as the last ended, and counts only "
          "what's played in it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    // The first pass, of two beats: a pedal down and a note held over its end.
    Recorder first{song, kPlay, 0};
    first.receive(stamped(0ms, {0xB0, 64, 100}));
    first.receive(stamped(0ms, {0x90, 60, 100}));
    first.receive(stamped(250ms, {0x80, 60, 64}));
    first.receive(stamped(750ms, {0x90, 62, 90}));
    CHECK(first.played(2 * q));
    CHECK(eventsOf(first.finish(2 * q), id) == std::vector<Event>{
                                                   cc(0, 64, 100),
                                                   note(0, 60, q / 2),
                                                   note(q + q / 2, 62, q / 2, 90),
                                               });

    // The second: the note and pedal held from the start, and let go in it.
    auto second = first.nextPass(0);
    CHECK_FALSE(second.played(2 * q));
    second.receive(stamped(250ms, {0x80, 62, 64}));
    second.receive(stamped(500ms, {0xB0, 64, 0}));
    CHECK(second.played(2 * q)); // the pedal let up
    CHECK(eventsOf(second.finish(2 * q), id) == std::vector<Event>{
                                                    cc(0, 64, 100),
                                                    note(0, 62, q / 2, 90),
                                                    cc(q, 64, 0),
                                                });

    // Only letting go of what was held is nothing played.
    auto third = first.nextPass(0);
    third.receive(stamped(250ms, {0x80, 62, 64}));
    CHECK_FALSE(third.played(2 * q));
    third.receive(stamped(500ms, {0x90, 64, 100}));
    CHECK(third.played(2 * q));
    CHECK_FALSE(third.played(q));
}

TEST_CASE("replacing masks events starting in the recorded range and keeps notes running in")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1,
                             [&](EditTrack& track)
                             {
                                 track.events.insert(note(0, 50, 6 * q)); // runs into the range
                                 track.events.insert(note(q, 51, q));     // ends before it
                                 track.events.insert(cc(4 * q, 7, 10));
                                 track.events.insert(note(5 * q, 52, 4 * q)); // starts in it
                                 track.events.insert(note(8 * q, 53, q));     // at the stop
                             });

    Recorder recorder{song, kPlay, 4 * q};
    recorder.receive(stamped(2500ms, {0x90, 60, 100}));
    recorder.receive(stamped(3000ms, {0x80, 60, 64}));
    CHECK(eventsOf(recorder.finish(8 * q), id) == std::vector<Event>{
                                                      note(0, 50, 6 * q),
                                                      note(q, 51, q),
                                                      note(5 * q, 60, q),
                                                      note(8 * q, 53, q),
                                                  });
}

TEST_CASE("replacing carries the old pedal state across its recorded range")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1,
                             [&](EditTrack& track)
                             {
                                 track.events.insert(cc(0, 64, 127)); // down at the record point
                                 track.events.insert(cc(5 * q, 64, 0));
                                 track.events.insert(cc(7 * q, 66, 90)); // down at the stop
                                 track.events.insert(cc(9 * q, 66, 0));
                                 track.events.insert(cc(q, 67, 127)); // up again before the range
                                 track.events.insert(cc(2 * q, 67, 0));
                             });

    Recorder recorder{song, kPlay, 4 * q};
    recorder.receive(stamped(2500ms, {0x90, 60, 100}));
    recorder.receive(stamped(3000ms, {0x80, 60, 64}));
    CHECK(eventsOf(recorder.finish(8 * q), id) == std::vector<Event>{
                                                      cc(0, 64, 127),
                                                      cc(q, 67, 127),
                                                      cc(2 * q, 67, 0),
                                                      note(5 * q, 60, q),
                                                      cc(9 * q, 66, 0),
                                                  });
}

TEST_CASE("a pedal held into the record point sets the incoming pedal value")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id =
        addTrack(song, 1, [&](EditTrack& track) { track.events.insert(cc(0, 64, 127)); });

    Recorder recorder{song, kPlay, 4 * q};
    recorder.receive(stamped(1500ms, {0xB0, 64, 100}));
    recorder.receive(stamped(2500ms, {0xB0, 64, 0}));
    CHECK(eventsOf(recorder.finish(8 * q), id) == std::vector<Event>{
                                                      cc(0, 64, 127),
                                                      cc(4 * q, 64, 100),
                                                      cc(5 * q, 64, 0),
                                                  });
}

TEST_CASE("overdubbing keeps what was there, ending overlapping notes of one pitch")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1,
                             [&](EditTrack& track)
                             {
                                 track.events.insert(note(0, 60, 2 * q)); // the take's note cuts it
                                 track.events.insert(note(3 * q, 62, q)); // cuts the take's note
                                 track.events.insert(note(4 * q, 64, q)); // the take's note wins
                                 track.events.insert(note(4 * q, 65, q, 50)); // another pitch
                                 track.events.insert(cc(0, 64, 127));
                             });

    Recorder recorder{song, kPlay, 0, RecordMode::Overdub};
    recorder.receive(stamped(500ms, {0x90, 60, 100}));
    recorder.receive(stamped(1000ms, {0x90, 62, 100}));
    recorder.receive(stamped(2000ms, {0x90, 64, 90}));
    recorder.receive(stamped(2000ms, {0xB0, 64, 127}));
    recorder.receive(stamped(2250ms, {0x80, 60, 64}));
    recorder.receive(stamped(2250ms, {0x80, 62, 64}));
    recorder.receive(stamped(2250ms, {0x80, 64, 64}));

    // The take's pedal is let go at the stop, so the old one goes down again.
    CHECK(eventsOf(recorder.finish(6 * q), id) == std::vector<Event>{
                                                      cc(0, 64, 127),
                                                      note(0, 60, q),
                                                      note(q, 60, 3 * q + q / 2),
                                                      note(2 * q, 62, q),
                                                      note(3 * q, 62, q),
                                                      cc(4 * q, 64, 127),
                                                      note(4 * q, 65, q, 50),
                                                      note(4 * q, 64, q / 2, 90),
                                                      cc(6 * q, 64, 0),
                                                      cc(6 * q, 64, 127),
                                                  });
}

TEST_CASE("a repeated note ends the one already sounding on that pitch")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(0ms, {0x90, 60, 100}, InputId{0}));
    recorder.receive(stamped(500ms, {0x91, 60, 90}, InputId{1})); // the same key elsewhere
    recorder.receive(stamped(750ms, {0x80, 60, 64}, InputId{0})); // ended already: ignored
    recorder.receive(stamped(1000ms, {0x81, 60, 64}, InputId{1}));
    recorder.receive(stamped(1500ms, {0x90, 62, 100}));
    recorder.receive(stamped(1500ms, {0x90, 62, 80})); // at the same tick: replaces it
    recorder.receive(stamped(2000ms, {0x80, 62, 64}));
    CHECK(eventsOf(recorder.finish(8 * q), id) == std::vector<Event>{
                                                      note(0, 60, q),
                                                      note(q, 60, q, 90),
                                                      note(3 * q, 62, q, 80),
                                                  });
}

TEST_CASE("a note whose note-off comes on the same tick lasts one tick")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(0ms, {0x90, 60, 100}));
    recorder.receive(stamped(0ms, {0x80, 60, 64}));
    CHECK(eventsOf(recorder.finish(ppqn.whole()), id) == std::vector<Event>{note(0, 60, 1)});
}

TEST_CASE("every armed track gets the take, on its own channel")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto a = addTrack(song, 1);
    const auto b = addTrack(song, 10);

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(0ms, {0x90, 60, 100}));
    recorder.receive(stamped(500ms, {0x80, 60, 64}));
    const Song result = recorder.finish(4 * q);
    CHECK(eventsOf(result, a) == std::vector<Event>{note(0, 60, q)});
    CHECK(eventsOf(result, b) == std::vector<Event>{note(0, 60, q)});
}

TEST_CASE("a SysEx is recorded whole from its chunks, and one cut short is dropped")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);

    Bytes sysEx(InputChunk::kMaxBytes + 4, 0x01);
    sysEx.front() = 0xF0;
    sysEx.back() = 0xF7;
    const auto chunks = [&](nanoseconds songTime, InputId input)
    {
        auto first =
            stamped(songTime, Bytes(sysEx.begin(), sysEx.begin() + InputChunk::kMaxBytes), input);
        first.chunk.more = true;
        auto rest = stamped(songTime + 1ms,
                            Bytes(sysEx.begin() + InputChunk::kMaxBytes, sysEx.end()), input);
        rest.first = false;
        return std::pair{first, rest};
    };

    Recorder recorder{song, kPlay, 0};
    const auto [a, aRest] = chunks(500ms, InputId{0});
    const auto [b, bRest] = chunks(1000ms, InputId{1});
    recorder.receive(a);
    recorder.receive(b); // from another input, in between
    recorder.receive(aRest);
    recorder.receive(stamped(1250ms, {0x90, 60, 100}, InputId{1})); // b was cut short
    recorder.receive(bRest);                                        // so this is ignored
    recorder.receive(stamped(1500ms, {0x80, 60, 64}, InputId{1}));

    const auto events = eventsOf(recorder.finish(4 * q), id);
    REQUIRE(events.size() == 2);
    CHECK(events[0] == Event{q, makeSysEx(sysEx)});
    CHECK(events[1] == note(2 * q + q / 2, 60, q / 2));
}

TEST_CASE("stopping at or before the record point leaves the song unchanged")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id =
        addTrack(song, 1, [&](EditTrack& track) { track.events.insert(note(4 * q, 50, q)); });

    Recorder recorder{song, kPlay, 4 * q};
    recorder.receive(stamped(1500ms, {0x90, 60, 100}));
    CHECK(eventsOf(recorder.finish(4 * q), id) == std::vector<Event>{note(4 * q, 50, q)});
}

TEST_CASE("recording removes a musical offset across tempo changes")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    auto song = songAt(ppqn);
    const auto id =
        addTrack(song, 1, [&](EditTrack& track) { track.timeOffset = TimeOffset::ticks(q / 2); });
    song.updateTempo([&](TempoMap& tempo) { tempo.set(q, Tempo{1000000}); });
    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(1000ms, {0x90, 60, 100}));
    recorder.receive(stamped(1500ms, {0x80, 60, 64}));
    CHECK(eventsOf(recorder.finish(4 * q), id) == std::vector<Event>{note(q, 60, q / 2)});
}

TEST_CASE("recording filters named inputs, the default for none and every one for All, and "
          "leaves missing-input tracks unchanged")
{
    const auto ppqn = MODAL_ANY_PPQN();
    auto song = songAt(ppqn);
    const auto all = addTrack(song, 1);
    const auto keys = addTrack(song, 2);
    const auto missing = addTrack(song, 3);
    const auto standard = addTrack(song, 4); // the default input, InputId 0 here
    song.updateTrack(all, [](Track& track) { track.input = Track::kAllInputs; });
    song.updateTrack(keys, [](Track& track) { track.input = "Keys"; });
    song.updateTrack(missing, [](Track& track) { track.input = "Gone"; });
    song.updateEvents(missing,
                      [&](EventList& events) { events.insert({0, Note{50, 90, ppqn.quarter()}}); });
    Recorder recorder{song, kPlay, 0, RecordMode::Replace,
                      [](std::string_view name) -> std::optional<InputId>
                      {
                          return name == "Keys" ? std::optional{InputId{1}}
                                 : name.empty() ? std::optional{InputId{0}}
                                                : std::nullopt;
                      }};
    recorder.receive(stamped(0ms, {0x90, 60, 100}, InputId{0}));
    recorder.receive(stamped(0ms, {0x90, 62, 90}, InputId{1}));
    recorder.receive(stamped(50ms, {0xB0, 1, 80}, InputId{0}));
    recorder.receive(stamped(100ms, {0xB0, 64, 127}, InputId{1}));
    recorder.receive(stamped(200ms, {0x80, 60, 0}, InputId{0}));
    recorder.receive(stamped(250ms, {0x80, 62, 0}, InputId{1}));
    const auto result = recorder.finish(ppqn.quarter());
    CHECK(result.events(missing) == song.events(missing));
    CHECK(result.events(all).size() == 4); // both notes, CC and pedal down
    REQUIRE(result.events(keys).size() == 2);
    CHECK(std::get<Note>(result.events(keys).all()[0].data).pitch == 62);
    CHECK(std::get<ControlChange>(result.events(keys).all()[1].data).controller == 64);
    REQUIRE(result.events(standard).size() == 2); // input 0's note and CC
    CHECK(std::get<Note>(result.events(standard).all()[0].data).pitch == 60);
}

TEST_CASE("a take writing a ramp's controller in its span removes the ramp, and only then")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);
    const Lane modulation{.kind = Lane::Kind::Controller, .controller = 1};
    const Lane expression{.kind = Lane::Kind::Controller, .controller = 11};
    REQUIRE(song.addRamp(id, {.lane = modulation, .start = q, .length = q, .from = 0, .to = 100})
                .done());
    REQUIRE(song.addRamp(id, {.lane = expression, .start = q, .length = q, .from = 0, .to = 100})
                .done());

    Recorder recorder{song, kPlay, 0};
    recorder.receive(stamped(750ms, {0xB0, 1, 64}));   // modulation inside its ramp
    recorder.receive(stamped(1500ms, {0xB0, 11, 50})); // expression after its ramp
    const Song result = recorder.finish(4 * q);
    REQUIRE(result.ramps(id).size() == 1);
    CHECK(result.ramps(id)[0].lane == expression);
    CHECK(std::ranges::count(eventsOf(result, id), cc(q + q / 2, 1, 64)) == 1);
    CHECK(song.ramps(id).size() == 2); // the song recorded onto is unchanged
}

namespace
{

const TrackContent& partOf(const Song& song, TrackId id, std::size_t section = 0)
{
    const auto* part = song.sections()[section]->content(id);
    REQUIRE(part != nullptr);
    return *part;
}

} // namespace

TEST_CASE("a replace recording is stacked above the original part, keeping both")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole(); // 2 s at 120 BPM
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);
    song.updateEvents(id, [&](EventList& events)
                      { events.insert(note(bar, 40, q)); }); // entered by hand, in bar 2

    Recorder first{song, kPlay, bar};
    first.receive(stamped(2000ms, {0x90, 60, 100}));
    first.receive(stamped(2500ms, {0x80, 60, 64}));
    const auto once = first.finish(2 * bar);
    {
        const auto& part = partOf(once, id);
        REQUIRE(part.takes.size() == 2);
        const auto& before = part.takes[0];
        CHECK(before.from == 0);
        CHECK(before.to == song.end());
        CHECK(before.recorded == 0);
        CHECK(std::vector<Event>(before.events.all().begin(), before.events.all().end()) ==
              std::vector<Event>{note(bar, 40, q)});
        const auto& take = part.takes[1];
        CHECK(take.from == bar);
        CHECK(take.to == 2 * bar);
        CHECK(take.recorded > 0);
        CHECK(std::vector<Event>(take.events.all().begin(), take.events.all().end()) ==
              std::vector<Event>{note(bar, 60, q, 100, 64)});
        REQUIRE(once.events(id).size() == 1);
        CHECK(once.events(id)[0] == take.events[0]);
    }

    // Again over the same bar, keeping both earlier layers.
    Recorder second{once, kPlay, bar};
    second.receive(stamped(2000ms, {0x90, 62, 100}));
    second.receive(stamped(2500ms, {0x80, 62, 64}));
    const auto twice = second.finish(2 * bar);
    const auto& part = partOf(twice, id);
    REQUIRE(part.takes.size() == 3);
    CHECK(part.takes[0] == partOf(once, id).takes[0]);
    CHECK(part.takes[1] == partOf(once, id).takes[1]);
    CHECK(part.takes[2].id == 3);
    REQUIRE(twice.events(id).size() == 1);
    CHECK(twice.events(id)[0] == Event{bar, Note{62, 100, q, 64}});
}

TEST_CASE("a recording crossing sections is a take in each it was played in")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);
    song.splitSection(2 * bar, "B");
    song.splitSection(3 * bar, "C");

    // From bar 2 to bar 5, played in bars 2 and 3 only.
    Recorder recorder{song, kPlay, bar};
    recorder.receive(stamped(3000ms, {0x90, 60, 100}));
    recorder.receive(stamped(3500ms, {0x80, 60, 64}));
    recorder.receive(stamped(5000ms, {0x90, 62, 100}));
    recorder.receive(stamped(5500ms, {0x80, 62, 64}));
    const auto result = recorder.finish(4 * bar);

    const auto& a = partOf(result, id, 0);
    REQUIRE(a.takes.size() == 1);
    CHECK(a.takes[0].from == bar);
    CHECK(a.takes[0].to == 2 * bar);
    CHECK(a.takes[0].events.size() == 1);
    const auto& b = partOf(result, id, 1);
    REQUIRE(b.takes.size() == 1);
    CHECK(b.takes[0].from == 0);
    CHECK(b.takes[0].to == bar);
    CHECK(b.takes[0].events[0].tick == 2 * q);           // 5 s, half a bar into B
    CHECK(a.takes[0].recorded == b.takes[0].recorded);   // one recording
    CHECK(result.sections()[2]->content(id) == nullptr); // nothing played in C
    REQUIRE(result.events(id).size() == 2);
}

TEST_CASE("an overdub merges into the take there and makes no new one")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);
    song.updateEvents(id, [&](EventList& events) { events.insert(note(bar, 40, q)); });

    Recorder recorder{song, kPlay, bar, RecordMode::Overdub};
    recorder.receive(stamped(2500ms, {0x90, 60, 100}));
    recorder.receive(stamped(3000ms, {0x80, 60, 64}));
    const auto result = recorder.finish(2 * bar);
    // The one take entering the first note made, holding both.
    REQUIRE(partOf(result, id).takes.size() == 1);
    CHECK(partOf(result, id).takes[0].events.size() == 2);
    REQUIRE(result.events(id).size() == 2);
}

TEST_CASE("a replace pass with nothing played leaves the part as it was")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);
    song.updateEvents(id, [&](EventList& events) { events.insert(note(bar, 40, q)); });
    const auto before = partOf(song, id);

    Recorder recorder{song, kPlay, 0, RecordMode::Replace};
    const auto silent = recorder.finish(4 * bar);
    CHECK(partOf(silent, id) == before);
    CHECK(silent.events(id).size() == 1);

    SECTION("but a note played, however short, makes a take")
    {
        recorder.receive(stamped(2500ms, {0x90, 60, 100}));
        recorder.receive(stamped(2600ms, {0x80, 60, 64}));
        const auto played = recorder.finish(4 * bar);
        CHECK(partOf(played, id).takes.size() == 2);
    }
}

TEST_CASE("an overdub merges each note into the take playing where it starts")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn); // eight bars of 4/4, a bar two seconds long
    const auto id = addTrack(song, 1);
    // Entered material, one take over the section, and a replace pass over bars 3 and 4.
    song.updateEvents(id, [&](EventList& events) { events.insert(note(0, 40, q)); });
    EventList pass;
    pass.insert(note(2 * bar, 50, q));
    song.addRecordedTake(id, 2 * bar, 4 * bar, 1000, pass);
    const auto entered = partOf(song, id).takes[0].id;
    const auto replaced = partOf(song, id).takes[1].id;
    const auto owner = [&](const Song& in, Tick at) { return activeSource(partOf(in, id), at); };

    SECTION("over the takes, each note joins the one playing, and no take is made")
    {
        Recorder recorder{song, kPlay, bar, RecordMode::Overdub};
        recorder.receive(stamped(3000ms, {0x90, 60, 100})); // bar 2½, the entered take
        recorder.receive(stamped(3250ms, {0x80, 60, 64}));
        recorder.receive(stamped(6000ms, {0x90, 62, 100})); // bar 4, the pass
        recorder.receive(stamped(6250ms, {0x80, 62, 64}));
        recorder.receive(stamped(10000ms, {0x90, 64, 100})); // bar 6, the entered take again
        recorder.receive(stamped(10250ms, {0x80, 64, 64}));
        const auto result = recorder.finish(6 * bar);
        const auto& part = partOf(result, id);
        REQUIRE(part.takes.size() == 2);
        CHECK(part.takes[0].events.size() == 3);
        CHECK(part.takes[1].events.size() == 2);
        CHECK(owner(result, 3 * bar / 2) == entered);
        CHECK(owner(result, 3 * bar) == replaced);
        CHECK(owner(result, 5 * bar) == entered);
        CHECK(result.events(id).size() == 5);
    }
    SECTION("where none is chosen, the overdub starts a take there")
    {
        REQUIRE(song.updatePart(0, id, [&](TrackContent& part)
                                { assignTake(part, {6 * bar, 7 * bar, 0}); }));
        Recorder recorder{song, kPlay, 6 * bar, RecordMode::Overdub};
        recorder.receive(stamped(12500ms, {0x90, 60, 100}));
        recorder.receive(stamped(12750ms, {0x80, 60, 64}));
        const auto result = recorder.finish(7 * bar);
        const auto& part = partOf(result, id);
        REQUIRE(part.takes.size() == 3);
        CHECK(part.takes[2].from == 6 * bar);
        CHECK(part.takes[2].to == 7 * bar);
        CHECK(owner(result, 6 * bar + q) == part.takes[2].id);
    }
}

TEST_CASE("an overdub past a take's end grows the take over the gap")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    const Tick q = ppqn.quarter();
    Song song = songAt(ppqn);
    const auto id = addTrack(song, 1);
    // A replace pass over bars 3 and 4 alone, the rest of the part a gap.
    EventList pass;
    pass.insert(note(2 * bar, 50, q));
    song.addRecordedTake(id, 2 * bar, 4 * bar, 1000, pass);

    Recorder recorder{song, kPlay, 2 * bar, RecordMode::Overdub};
    recorder.receive(stamped(5000ms, {0x90, 60, 100}));  // bar 3½, in the take
    recorder.receive(stamped(9000ms, {0x80, 60, 64}));   // held across its end
    recorder.receive(stamped(10000ms, {0x90, 62, 100})); // bar 6, past it
    recorder.receive(stamped(10250ms, {0x80, 62, 64}));
    const auto result = recorder.finish(7 * bar);
    const auto& part = partOf(result, id);
    REQUIRE(part.takes.size() == 1);
    CHECK(part.takes[0].from == 2 * bar);
    CHECK(part.takes[0].to == 8 * bar); // grown over the gap, to the section's end
    REQUIRE(part.takes[0].events.size() == 3);
    // The held note keeps its length.
    CHECK(std::get<Note>(part.takes[0].events[1].data).duration == 2 * bar);
    CHECK_FALSE(hasComping(part));
}
