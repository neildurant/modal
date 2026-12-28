// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/meter_map.hpp>
#include <modal/core/transforms.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <numeric>
#include <utility>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

EventList listOf(const std::vector<Event>& events)
{
    EventList list;
    for (const auto& event : events)
    {
        list.insert(event);
    }
    return list;
}

std::vector<Event> eventsOf(const Transformed& result)
{
    REQUIRE(std::holds_alternative<EventList>(result));
    const auto& list = std::get<EventList>(result);
    return {list.all().begin(), list.all().end()};
}

Refusal refusalOf(const Transformed& result)
{
    REQUIRE(std::holds_alternative<Refusal>(result));
    return std::get<Refusal>(result);
}

Event note(Tick tick, std::uint8_t pitch, Tick length, std::uint8_t velocity = 100)
{
    return {tick, Note{pitch, velocity, length}};
}

Event pedal(Tick tick, std::uint8_t value, std::uint8_t controller = 64)
{
    return {tick, ControlChange{controller, value}};
}

std::vector<std::size_t> allOf(const EventList& list)
{
    std::vector<std::size_t> all(list.size());
    std::iota(all.begin(), all.end(), std::size_t{0});
    return all;
}

} // namespace

TEST_CASE("transposing moves only the notes taken, and refuses going past the ends")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 60, q), pedal(q, 127), note(q, 64, q), note(2 * q, 67, q)});
    const std::vector<std::size_t> first{0, 1, 2}; // C, the pedal and E
    CHECK(eventsOf(transpose(list, first, 2)) ==
          std::vector{note(0, 62, q), pedal(q, 127), note(q, 66, q), note(2 * q, 67, q)});
    CHECK(eventsOf(transpose(list, first, -60)).front() == note(0, 0, q));

    const auto high = refusalOf(transpose(list, allOf(list), 61));
    CHECK(high.reason == Refusal::Reason::AboveHighest);
    CHECK(high.event == note(2 * q, 67, q));
    CHECK(refusalOf(transpose(list, allOf(list), -61)).reason == Refusal::Reason::BelowLowest);

    // Onto a note sounding at the pitch it goes to: refused, naming it.
    const auto held = listOf({note(0, 64, 4 * q), note(2 * q, 67, q)});
    const auto onto = refusalOf(transpose(held, std::vector<std::size_t>{1}, -3));
    CHECK(onto.reason == Refusal::Reason::Overlap);
    CHECK(onto.event == note(2 * q, 64, q));
    CHECK(onto.other == note(0, 64, 4 * q));
}

TEST_CASE("shifting moves events in time, running into a note of its pitch shortens it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const Tick end = 8 * q;
    const auto list =
        listOf({note(0, 60, q), pedal(q / 2, 127), note(q, 64, q), note(2 * q, 60, q)});

    // The first two (the C and the pedal) a quarter later: the C runs into the next C.
    const std::vector<std::size_t> two{0, 1};
    CHECK(eventsOf(shift(list, two, q / 2, end, false)) ==
          std::vector{note(q / 2, 60, q), pedal(q, 127), note(q, 64, q), note(2 * q, 60, q)});
    const auto later = eventsOf(shift(list, two, 3 * q / 2, end, false));
    CHECK(later == std::vector{note(q, 64, q), note(3 * q / 2, 60, q / 2), pedal(2 * q, 127),
                               note(2 * q, 60, q)});

    // Only the notes, as in the piano roll.
    CHECK(eventsOf(shift(list, two, q / 2, end, true))[0] == pedal(q / 2, 127));

    // Onto the same start, before the start or past the end: refused.
    CHECK(refusalOf(shift(list, two, 2 * q, end, false)).reason == Refusal::Reason::Overlap);
    CHECK(refusalOf(shift(list, two, -1, end, false)).reason == Refusal::Reason::BeforeStart);
    CHECK(refusalOf(shift(list, allOf(list), 6 * q, end, false)).reason ==
          Refusal::Reason::PastEnd);
}

TEST_CASE("the nearest grid line, counted from each bar line")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    MeterMap meter{ppqn, {7, 8}};
    const Tick bar = 7 * q / 2;
    CHECK(nearestGridLine(meter, q / 3, q) == 0);
    CHECK(nearestGridLine(meter, q / 2, q) == q); // halfway: the later
    CHECK(nearestGridLine(meter, 3 * q + q / 5, q) == 3 * q);
    CHECK(nearestGridLine(meter, 3 * q + q / 3, q) == bar); // the bar line is nearer
    CHECK(nearestGridLine(meter, bar + q / 4, q) == bar);
    CHECK(nearestGridLine(meter, bar + 3 * q / 4, q) == bar + q);
}

TEST_CASE("quantising moves notes' starts, and pedals with them when asked")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const MeterMap meter{ppqn};
    const auto nearest = [&](Tick tick) { return nearestGridLine(meter, tick, q); };
    const Tick e = q / 8; // a little early or late

    // A chord played early, the pedal down just after it and up just before the next.
    const auto list = listOf({pedal(0, 0), note(q - e, 60, q), note(q - e, 64, q), pedal(q, 127),
                              pedal(2 * q - 2 * e, 0), note(2 * q + e, 62, q),
                              pedal(2 * q + 2 * e, 127), pedal(2 * q + 3 * e, 10, 1)});
    const auto all = allOf(list);
    CHECK(hasPedals(list, all));
    CHECK_FALSE(hasPedals(list, std::vector<std::size_t>{1, 2, 5}));

    // Without the pedals, only the notes move, their lengths kept.
    const auto plain = eventsOf(quantize(list, all, nearest, false));
    CHECK(plain == std::vector{pedal(0, 0), pedal(q, 127), note(q, 60, q), note(q, 64, q),
                               pedal(2 * q - 2 * e, 0), note(2 * q, 62, q),
                               pedal(2 * q + 2 * e, 127), pedal(2 * q + 3 * e, 10, 1)});

    // With them, each pedal by as far as the latest note at or before it moved; the one before
    // any note stays, and other controllers don't move.
    const auto pedalled = eventsOf(quantize(list, all, nearest, true));
    CHECK(pedalled == std::vector{pedal(0, 0), note(q, 60, q), note(q, 64, q), pedal(q + e, 127),
                                  pedal(2 * q - e, 0), note(2 * q, 62, q), pedal(2 * q + e, 127),
                                  pedal(2 * q + 3 * e, 10, 1)});
}

TEST_CASE("a pedal moved past the next of its pedal is refused")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const MeterMap meter{ppqn};
    const auto nearest = [&](Tick tick) { return nearestGridLine(meter, tick, q); };
    // A note played early, its pedal down just after it, and the pedal up on the beat outside
    // the range, which stays: the pedal down would move past it.
    const auto list = listOf({note(3 * q / 4, 60, q), pedal(7 * q / 8, 127), pedal(q, 0)});
    const auto refused = refusalOf(quantize(list, std::vector<std::size_t>{0, 1}, nearest, true));
    CHECK(refused.reason == Refusal::Reason::Order);
    CHECK(refused.event == pedal(9 * q / 8, 127));
    CHECK(refused.other == pedal(q, 0));
    CHECK(std::holds_alternative<EventList>(
        quantize(list, std::vector<std::size_t>{0, 1}, nearest, false)));
}

TEST_CASE("velocity changes are a value, a change or a percentage, kept within 1 to 127")
{
    CHECK(parseVelocityChange("80") == VelocityChange{VelocityChange::Kind::Set, 80});
    CHECK(parseVelocityChange(" +10 ") == VelocityChange{VelocityChange::Kind::Add, 10});
    CHECK(parseVelocityChange("-10") == VelocityChange{VelocityChange::Kind::Add, -10});
    CHECK(parseVelocityChange("80%") == VelocityChange{VelocityChange::Kind::Percent, 80});
    CHECK_FALSE(parseVelocityChange("0"));
    CHECK_FALSE(parseVelocityChange("128"));
    CHECK_FALSE(parseVelocityChange("loud"));
    CHECK_FALSE(parseVelocityChange(""));
    CHECK_FALSE(parseVelocityChange("+"));

    constexpr VelocityLimits hard{.soft = false, .floor = 1};
    CHECK(changedVelocity(100, {VelocityChange::Kind::Add, 40}, hard) == 127);
    CHECK(changedVelocity(5, {VelocityChange::Kind::Add, -10}, hard) == 1);
    CHECK(changedVelocity(90, {VelocityChange::Kind::Percent, 50}, hard) == 45);
    CHECK(changedVelocity(3, {VelocityChange::Kind::Percent, 10}, hard) == 1);

    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 60, q, 50), pedal(q, 127), note(q, 64, q, 70)});
    CHECK(eventsOf(changeVelocity(list, allOf(list), {VelocityChange::Kind::Add, 10})) ==
          std::vector{note(0, 60, q, 60), pedal(q, 127), note(q, 64, q, 80)});
}

TEST_CASE("humanising moves notes and velocities by up to the amounts, at random")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 60, q), note(q, 60, q), pedal(q, 127), note(2 * q, 64, q)});
    // A random source that gives its highest, then its lowest, in turn.
    bool high = true;
    const auto random = [&](std::int64_t low, std::int64_t most)
    {
        high = !high;
        return high ? low : most;
    };
    const auto shifted =
        eventsOf(humanize(list, allOf(list), [&](Tick) { return q / 10; }, 8, 4 * q, random));
    // Each note: its time by the highest, its velocity by the lowest.
    CHECK(shifted == std::vector{note(q / 10, 60, q, 92), pedal(q, 127),
                                 note(q + q / 10, 60, q, 92), note(2 * q + q / 10, 64, q, 92)});
}

TEST_CASE("cutting notes at a time splits those sounding across it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    // C4 for a half note, released at 90; E4 for a quarter; G4 from an eighth in; a pedal.
    const Event c4{0, Note{60, 100, 2 * q, 90}};
    const auto events = listOf({c4, note(0, 64, q), note(q / 2, 67, 2 * q), pedal(q / 2, 127)});
    // At q: the C4 and the G4 sound across it, the E4 ends there; only C4 and E4 are taken.
    const auto cut = cutAt(events, q, [](const Note& n) { return n.pitch != 67; });
    std::vector<std::pair<Tick, Note>> notes;
    for (const auto& event : cut.all())
    {
        if (const auto* n = std::get_if<Note>(&event.data))
        {
            notes.emplace_back(event.tick, *n);
        }
    }
    REQUIRE(notes.size() == 4);
    CHECK(notes[0].first == 0);
    CHECK(notes[0].second.pitch == 60);
    CHECK(notes[0].second.duration == q);
    CHECK(notes[0].second.releaseVelocity == Note{}.releaseVelocity);
    CHECK(notes[1].second.pitch == 64); // ending at q, as it was
    CHECK(notes[1].second.duration == q);
    CHECK(notes[2].second.pitch == 67); // not taken: whole
    CHECK(notes[2].second.duration == 2 * q);
    CHECK(notes[3].first == q);
    CHECK(notes[3].second.pitch == 60);
    CHECK(notes[3].second.duration == q);
    CHECK(notes[3].second.releaseVelocity == 90);
    CHECK(notes[3].second.velocity == 100);
    CHECK(cut.size() == events.size() + 1); // the pedal too
}

TEST_CASE("relative velocity changes ease off near the limit they go towards, with a soft knee")
{
    using enum VelocityChange::Kind;
    // In the middle, in full.
    CHECK(changedVelocity(60, {Add, 10}) == 70);
    CHECK(changedVelocity(60, {Percent, 150}) == 90);
    // Towards the top, eased, short of 127, louder notes staying louder.
    const auto a = changedVelocity(100, {Add, 40});
    const auto b = changedVelocity(110, {Add, 40});
    CHECK(a > 111);
    CHECK(a < b);
    CHECK(b < 127);
    CHECK(changedVelocity(120, {Add, 5}) > 120);
    // Away from a limit, in full, even from it.
    CHECK(changedVelocity(127, {Add, -10}) == 117);
    CHECK(changedVelocity(5, {Add, 10}) == 15);
    // Towards the floor, eased, never below it.
    CHECK(changedVelocity(20, {Add, -30}) > 1);
    CHECK(changedVelocity(20, {Add, -30}, {.soft = true, .floor = 10}) > 10);
    CHECK(changedVelocity(60, {Set, 5}, {.soft = true, .floor = 10}) == 10);
    // Hard: clipped.
    CHECK(changedVelocity(100, {Add, 40}, {.soft = false, .floor = 1}) == 127);
}

TEST_CASE("lifting and lowering move velocities part of the way to the limits, keeping order")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list =
        listOf({note(0, 60, q, 27), pedal(q, 127), note(q, 64, q, 77), note(2 * q, 64, q, 127)});
    CHECK(eventsOf(liftVelocity(list, allOf(list), 50)) ==
          std::vector{note(0, 60, q, 77), pedal(q, 127), note(q, 64, q, 102),
                      note(2 * q, 64, q, 127)});
    CHECK(
        eventsOf(lowerVelocity(list, allOf(list), 50, {.soft = true, .floor = 7})) ==
        std::vector{note(0, 60, q, 17), pedal(q, 127), note(q, 64, q, 42), note(2 * q, 64, q, 67)});
    CHECK(eventsOf(limitVelocity(list, allOf(list), 40, 100)) ==
          std::vector{note(0, 60, q, 40), pedal(q, 127), note(q, 64, q, 77),
                      note(2 * q, 64, q, 100)});
    CHECK(parsePercent("25%") == 25);
    CHECK(parsePercent(" 25 ") == 25);
    CHECK_FALSE(parsePercent("101%"));
    CHECK_FALSE(parsePercent("lots"));
}

TEST_CASE("a velocity ramp goes from one value to the other by time, or scales the notes' own")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 60, q, 50), note(0, 64, q, 70), note(q, 64, q, 70),
                              note(2 * q, 64, q, 70), note(4 * q, 60, q, 100)});
    CHECK(eventsOf(rampVelocity(list, allOf(list), {.percent = false, .from = 60, .to = 100})) ==
          std::vector{note(0, 60, q, 60), note(0, 64, q, 60), note(q, 64, q, 70),
                      note(2 * q, 64, q, 80), note(4 * q, 60, q, 100)});
    CHECK(eventsOf(rampVelocity(list, allOf(list), {.percent = true, .from = 100, .to = 50})) ==
          std::vector{note(0, 60, q, 50), note(0, 64, q, 70), note(q, 64, q, 61),
                      note(2 * q, 64, q, 53), note(4 * q, 60, q, 50)});
    CHECK(parseVelocityRange("60-100", true) == VelocityRamp{false, 60, 100});
    CHECK(parseVelocityRange(" 80% - 120% ", true) == VelocityRamp{true, 80, 120});
    CHECK_FALSE(parseVelocityRange("80%-120%", false));
    CHECK_FALSE(parseVelocityRange("80%-120", true));
    CHECK_FALSE(parseVelocityRange("0-100", false));
    CHECK_FALSE(parseVelocityRange("60", false));
}

TEST_CASE("compressing, expanding and shaping velocities work about each note's local average")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 60, q, 40), pedal(q, 127), note(q, 64, q, 80)});
    const auto all = [&](Tick) { return 8 * q; };
    using Kind = VelocityDynamics::Kind;
    CHECK(eventsOf(velocityDynamics(list, allOf(list), {.kind = Kind::Compress, .window = all})) ==
          std::vector{note(0, 60, q, 50), pedal(q, 127), note(q, 64, q, 70)});
    CHECK(eventsOf(velocityDynamics(list, allOf(list), {.kind = Kind::Expand, .window = all})) ==
          std::vector{note(0, 60, q, 30), pedal(q, 127), note(q, 64, q, 90)});
    // A threshold leaves the others alone.
    CHECK(eventsOf(velocityDynamics(list, allOf(list),
                                    {.kind = Kind::Compress, .window = all, .above = 70})) ==
          std::vector{note(0, 60, q, 40), pedal(q, 127), note(q, 64, q, 70)});
    // A fixed centre.
    CHECK(eventsOf(velocityDynamics(list, allOf(list),
                                    {.kind = Kind::Compress,
                                     .percent = 100,
                                     .window = all,
                                     .centre = VelocityDynamics::Centre::Fixed,
                                     .fixed = 64})) ==
          std::vector{note(0, 60, q, 64), pedal(q, 127), note(q, 64, q, 64)});
    // A window holding each note alone: shaping scales its own distance from the average.
    const auto own = [](Tick) { return Tick{1}; };
    CHECK(eventsOf(velocityDynamics(list, allOf(list),
                                    {.kind = Kind::Shape, .percent = 150, .window = own})) ==
          std::vector{note(0, 60, q, 30), pedal(q, 127), note(q, 64, q, 90)});
}

TEST_CASE("the chord tools change each chord's velocities, leaving single notes alone")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list =
        listOf({note(0, 64, q, 70), note(0, 60, q, 60), note(1, 67, q, 80), note(q, 72, q, 90)});
    const auto together = [](Tick first, Tick tick) { return tick - first <= 2; };
    const auto chords = chordsOf(list, allOf(list), together);
    REQUIRE(chords.size() == 2);
    CHECK(chords[0].size() == 3);
    const auto with = [&](ChordVelocity how, VelocityRamp amount)
    {
        std::vector<int> velocities;
        for (const auto& event : eventsOf(chordVelocity(list, allOf(list), together, how, amount)))
        {
            velocities.push_back(std::get<Note>(event.data).velocity);
        }
        return velocities;
    };
    // In the list's order: E4 at 0, C4 at 0, G4 at 1, C5 at q.
    CHECK(with(ChordVelocity::Accent, {.from = 10}) == std::vector{60, 50, 90, 90});
    CHECK(with(ChordVelocity::Balance, {.from = 70, .to = 90}) == std::vector{80, 70, 90, 90});
    CHECK(with(ChordVelocity::Compress, {.from = 50}) == std::vector{70, 65, 75, 90});
    CHECK(with(ChordVelocity::Expand, {.from = 50}) == std::vector{70, 55, 85, 90});
}

TEST_CASE("voicings move a chord's notes by octaves, each note keeping its own place")
{
    using V = std::vector<int>;
    const auto of = [](V pitches, Voicing how, int amount = 1)
    { return voiced(pitches, how, amount).value_or(V{}); };
    // C major, C4 E4 G4.
    CHECK(of({60, 64, 67}, Voicing::InvertUp) == V{72, 64, 67});
    CHECK(of({60, 64, 67}, Voicing::InvertUp, 2) == V{72, 76, 67});
    CHECK(of({60, 64, 67}, Voicing::InvertDown) == V{60, 64, 55});
    CHECK(of({60, 64, 67}, Voicing::InvertDown, 3) == V{48, 52, 55});
    // Wider than an octave: the moved note goes past the other end.
    CHECK(of({48, 64, 67}, Voicing::InvertUp) == V{72, 64, 67});
    // Cmaj7 in close position, C4 E4 G4 B4: drop-2 and drop-3.
    CHECK(of({60, 64, 67, 71}, Voicing::Drop, 2) == V{60, 64, 55, 71});
    CHECK(of({60, 64, 67, 71}, Voicing::Drop, 3) == V{60, 52, 67, 71});
    // Closing keeps the bass; a doubled C stays an octave above it.
    CHECK(of({48, 64, 67, 72}, Voicing::Close) == V{48, 52, 55, 60});
    CHECK(of({48, 55, 64, 79}, Voicing::Close) == V{48, 55, 52, 67});
    // Spreading raises every other note from the second lowest.
    CHECK(of({60, 64, 67, 71}, Voicing::Spread) == V{60, 76, 67, 83});
    // Refused: past 127, notes meeting, too few notes.
    CHECK_FALSE(voiced(V{120, 124, 127}, Voicing::InvertUp, 1));
    CHECK_FALSE(voiced(V{2, 5, 9}, Voicing::InvertDown, 1));
    CHECK_FALSE(voiced(V{60, 72, 79}, Voicing::Drop, 2));
    CHECK_FALSE(voiced(V{60}, Voicing::InvertUp, 1));
    CHECK_FALSE(voiced(V{60, 64}, Voicing::Drop, 3));
}

TEST_CASE("voicings applied in turn take the chord lowest first as each step leaves it")
{
    using V = std::vector<int>;
    using S = std::vector<VoicingStep>;
    const auto of = [](V pitches, S steps) { return voiced(pitches, steps).value_or(V{}); };
    // No steps: as played.
    CHECK(of({60, 64, 67, 71}, {}) == V{60, 64, 67, 71});
    // Cmaj7's first inversion, E4 G4 B4 C5, then drop-2: B4 down to B3, the note second from
    // the top of the inverted chord rather than of the notes' own order.
    CHECK(of({60, 64, 67, 71}, {{.how = Voicing::InvertUp, .amount = 1},
                                {.how = Voicing::Drop, .amount = 2}}) == V{72, 64, 67, 59});
    // Inverted down, then closed above the new bass, B3: C4 E4 G4 packed above it.
    CHECK(of({60, 64, 67, 71}, {{.how = Voicing::InvertDown, .amount = 1},
                                {.how = Voicing::Close, .amount = 1}}) == V{60, 64, 67, 59});
    // Any step refused refuses the whole.
    CHECK_FALSE(voiced(V{60, 64, 67}, S{{.how = Voicing::InvertUp, .amount = 1},
                                        {.how = Voicing::Drop, .amount = 3},
                                        {.how = Voicing::InvertUp, .amount = 20}}));
}

TEST_CASE("voicing chords in several steps passes over chords too small for a drop")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto together = [](Tick first, Tick tick) { return tick - first <= 2; };
    // A triad and a dyad: drop-3 takes only the triad.
    const auto list =
        listOf({note(0, 60, q), note(0, 64, q), note(0, 67, q), note(q, 60, q), note(q, 64, q)});
    const std::vector<VoicingStep> steps{{.how = Voicing::InvertUp, .amount = 1},
                                         {.how = Voicing::Drop, .amount = 3}};
    const auto done = voiceChords(list, allOf(list), together, steps);
    CHECK(done.changed == 1);
    CHECK(done.left == 0);
    // E4 G4 C5, then E4 down to E3, each note in its own place.
    CHECK(eventsOf(done.events) == std::vector{note(0, 72, q), note(0, 52, q), note(0, 67, q),
                                               note(q, 60, q), note(q, 64, q)});
}

TEST_CASE("the distance between voicings pairs notes in order, or each to the nearest")
{
    using V = std::vector<int>;
    CHECK(voicingDistance(V{60, 64, 67}, V{60, 65, 69}) == 3);
    // A triad to a dyad: 60 and 64 to 62, 67 to 69, then 62 to 60 or 64, 69 to 67.
    CHECK(voicingDistance(V{60, 64, 67}, V{62, 69}) == 2 + 2 + 2 + 2 + 2);
}

TEST_CASE("the nearest voicing moves least from the chord before, by inversion and octave")
{
    using V = std::vector<int>;
    using S = std::vector<VoicingStep>;
    const auto of = [](V pitches, V before, S shape = {})
    { return nearestVoicing(pitches, before, shape).value_or(V{}); };
    // After C4 E4 G4: F A C as C4 F4 A4, and G B D as B3 D4 G4; each in the chord's own order.
    CHECK(of({65, 69, 72}, {60, 64, 67}) == V{65, 69, 60});
    CHECK(of({67, 71, 74}, {60, 64, 67}) == V{67, 59, 62});
    // Two as near: the one nearer the chord as played. After C4 F#4, Eb A as played, not the
    // A3 Eb4 below it.
    CHECK(of({63, 69}, {60, 66}) == V{63, 69});
    // An octave up from the chord before, it comes down.
    CHECK(of({72, 76, 79}, {60, 64, 67}) == V{60, 64, 67});
    // Shaped: after Cmaj7 in drop-2, G3 C4 E4 B4, Fmaj7's nearest drop-2 is F3 C4 E4 A4.
    CHECK(of({65, 69, 72, 76}, {55, 60, 64, 71}, {{.how = Voicing::Drop, .amount = 2}}) ==
          V{53, 69, 60, 64});
    // Too few notes for the shape, or one note.
    CHECK_FALSE(nearestVoicing(V{60, 64}, V{60, 64, 67}, S{{.how = Voicing::Drop, .amount = 3}}));
    CHECK_FALSE(nearestVoicing(V{60}, V{60, 64, 67}, S{}));
}

TEST_CASE("voicing chords nearest each other starts from the chord before the notes taken")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto together = [](Tick first, Tick tick) { return tick - first <= 2; };
    // C major, then F and G major in root position, a melody note between them.
    auto list = listOf({note(0, 60, q), note(0, 64, q), note(0, 67, q), note(q, 65, q),
                        note(q, 69, q), note(q, 72, q), note(q + q / 2, 84, q / 2),
                        note(2 * q, 67, q), note(2 * q, 71, q), note(2 * q, 74, q)});
    const std::vector<std::size_t> taken{3, 4, 5, 6, 7, 8, 9};
    const auto led = voiceChordsNearest(list, taken, together, {});
    CHECK(led.changed == 2);
    CHECK(led.left == 0);
    // F as C4 F4 A4 after the C major before them; G from that as D4 G4 B4, the nearer of two
    // as near to the G as played; the melody note left alone.
    CHECK(eventsOf(led.events) == std::vector{note(0, 60, q), note(0, 64, q), note(0, 67, q),
                                              note(q, 65, q), note(q, 69, q), note(q, 60, q),
                                              note(q + q / 2, 84, q / 2), note(2 * q, 67, q),
                                              note(2 * q, 71, q), note(2 * q, 62, q)});

    // With nothing before, the first chord leads as played.
    const auto alone = listOf({note(q, 65, q), note(q, 69, q), note(q, 72, q), note(2 * q, 67, q),
                               note(2 * q, 71, q), note(2 * q, 74, q)});
    CHECK(voiceChordsNearest(alone, allOf(alone), together, {}).changed == 0);

    // A muted chord before leads nothing.
    for (std::size_t i = 0; i < 3; ++i)
    {
        list.setMuted(i, true);
    }
    CHECK(voiceChordsNearest(list, taken, together, {}).changed == 0);
}

TEST_CASE("voicing chords changes only their pitches, leaving single notes and those it can't "
          "voice")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto together = [](Tick first, Tick tick) { return tick - first <= 2; };
    // A loosely played C major, a single note, and a chord too high to invert up.
    const auto list = listOf({note(0, 64, q, 70), note(0, 60, 2 * q, 60), note(1, 67, q, 80),
                              note(q, 50, q), note(2 * q, 120, q), note(2 * q, 127, q)});
    const auto up = voiceChords(list, allOf(list), together, Voicing::InvertUp, 1);
    CHECK(up.changed == 1);
    CHECK(up.left == 1);
    CHECK(eventsOf(up.events) == std::vector{note(0, 64, q, 70), note(0, 72, 2 * q, 60),
                                             note(1, 67, q, 80), note(q, 50, q),
                                             note(2 * q, 120, q), note(2 * q, 127, q)});
    // A note meeting another of its pitch outside the chord refuses the whole change.
    const auto held = listOf({note(0, 72, 4 * q), note(q, 60, q), note(q, 64, q)});
    const std::vector<std::size_t> chord{1, 2};
    CHECK(refusalOf(voiceChords(held, chord, together, Voicing::InvertUp, 1).events).reason ==
          Refusal::Reason::Overlap);
}

TEST_CASE("transposing and inverting in a key go by its degrees, notes outside it keeping their "
          "distance above the scale's")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto key = *parseKey("D dorian", builtInScales());
    const auto list = listOf({note(0, 62, q), note(q, 66, q), pedal(q, 127), note(2 * q, 72, q)});
    CHECK(eventsOf(transposeInKey(list, allOf(list), key, 2)) ==
          std::vector{note(0, 65, q), pedal(q, 127), note(q, 70, q), note(2 * q, 76, q)});
    CHECK(eventsOf(transposeInKey(list, allOf(list), key, -7)) ==
          std::vector{note(0, 50, q), pedal(q, 127), note(q, 54, q), note(2 * q, 60, q)});
    // About D4: F#4, F4 and one above, goes to B3 and one above.
    CHECK(eventsOf(invertInKey(list, allOf(list), key, 62)) ==
          std::vector{note(0, 62, q), pedal(q, 127), note(q, 60, q), note(2 * q, 52, q)});
    CHECK(eventsOf(invert(list, allOf(list), 62)) ==
          std::vector{note(0, 62, q), pedal(q, 127), note(q, 58, q), note(2 * q, 52, q)});
    CHECK(refusalOf(transposeInKey(list, allOf(list), key, 70)).reason ==
          Refusal::Reason::AboveHighest);
}

TEST_CASE("changing mode keeps each note's degree, notes outside the scale keeping their distance "
          "above the scale's")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto major = *parseKey("C major", builtInScales());
    const auto dorian = *parseKey("C dorian", builtInScales());
    // C4 E4 F#4 B4 and a pedal, then E5 and B2 in other octaves.
    const std::vector played{note(0, 60, q),     pedal(q, 127),      note(q, 64, q),
                             note(2 * q, 66, q), note(3 * q, 71, q), note(4 * q, 76, q),
                             note(5 * q, 47, q)};
    const auto list = listOf(played);
    const auto changed = eventsOf(changeMode(list, allOf(list), major, dorian));
    CHECK(changed == std::vector{note(0, 60, q), pedal(q, 127), note(q, 63, q), note(2 * q, 66, q),
                                 note(3 * q, 70, q), note(4 * q, 75, q), note(5 * q, 46, q)});
    // And back again.
    const auto back = listOf(changed);
    CHECK(eventsOf(changeMode(back, allOf(back), dorian, major)) == played);
    // G9 is the fifth degree, G#9 in lydian augmented, past the highest note.
    const auto augmented = *parseKey("C lydian-augmented", builtInScales());
    const auto high = listOf({note(0, 127, q)});
    CHECK(refusalOf(changeMode(high, allOf(high), major, augmented)).reason ==
          Refusal::Reason::AboveHighest);
}

TEST_CASE("retrograde reverses the notes' order, mirroring the rhythm")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 60, q), note(q, 64, 2 * q), pedal(q, 127)});
    CHECK(eventsOf(retrograde(list, allOf(list))) ==
          std::vector{note(0, 64, 2 * q), pedal(q, 127), note(2 * q, 60, q)});
}

TEST_CASE("quantising can go part of the way, and move ends or lengths instead of starts")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(q / 8, 60, q + q / 2), note(2 * q, 64, q - q / 8)});
    const auto nearest = [&](Tick tick) { return (tick + q / 2) / q * q; };
    const auto step = [&](Tick) { return q; };
    using Move = QuantizeHow::Move;
    CHECK(eventsOf(quantize(list, allOf(list), nearest, false, {.strength = 50})) ==
          std::vector{note(q / 16, 60, q + q / 2), note(2 * q, 64, q - q / 8)});
    // Ends: onto the grid, starts kept.
    CHECK(eventsOf(quantize(list, allOf(list), nearest, false, {.move = Move::Ends})) ==
          std::vector{note(q / 8, 60, 2 * q - q / 8), note(2 * q, 64, q)});
    // Both.
    CHECK(eventsOf(quantize(list, allOf(list), nearest, false, {.move = Move::Both})) ==
          std::vector{note(0, 60, 2 * q), note(2 * q, 64, q)});
    // Lengths, in whole steps, starts kept: 1.5 steps rounds to 2.
    CHECK(eventsOf(
              quantize(list, allOf(list), nearest, false, {.move = Move::Lengths, .step = step})) ==
          std::vector{note(q / 8, 60, 2 * q), note(2 * q, 64, q)});
}

TEST_CASE("swing moves every second grid line within its pair")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const MeterMap meter{ppqn};
    const auto eighth = q / 2;
    CHECK(nearestGridLine(meter, q / 2, eighth) == q / 2);
    CHECK(nearestGridLine(meter, q / 2, eighth, 66) == q * 66 / 100);
    CHECK(nearestGridLine(meter, q / 2 - q / 16, eighth, 66) == q * 66 / 100);
    CHECK(nearestGridLine(meter, q / 8, eighth, 66) == 0);
    CHECK(nearestGridLine(meter, q - q / 16, eighth, 66) == q);
    CHECK(nearestGridLine(meter, q / 2, eighth, 40) == q * 40 / 100);
}

TEST_CASE("stretching scales time and lengths about a tick, the range's first event")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(q, 60, q), note(2 * q, 64, q / 2), pedal(3 * q, 127)});
    CHECK(eventsOf(stretch(list, allOf(list), 2, 1, q, 100 * q, false)) ==
          std::vector{note(q, 60, 2 * q), note(3 * q, 64, q), pedal(5 * q, 127)});
    CHECK(eventsOf(stretch(list, allOf(list), 1, 2, q, 100 * q, true)) ==
          std::vector{note(q, 60, q / 2), note(q + q / 2, 64, q / 4), pedal(2 * q, 127)});
    CHECK(refusalOf(stretch(list, allOf(list), 4, 1, q, 6 * q, false)).reason ==
          Refusal::Reason::PastEnd);
}

TEST_CASE("stretching notes takes their pedalling, a pedal left down with its lift")
{
    // Agreed 28 December 2026.
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const Tick late = q / 8;
    // The pedal's lift before the notes stays; the last press's lift is after those taken.
    const auto list = listOf({pedal(q, 0),
                              note(2 * q, 60, q),
                              pedal(2 * q + late, 127),
                              {3 * q, ControlChange{1, 40}},
                              pedal(3 * q + late, 0),
                              pedal(3 * q + 2 * late, 100),
                              note(4 * q, 64, q),
                              pedal(5 * q, 90),
                              pedal(6 * q, 0),
                              pedal(20 * q, 127),
                              pedal(21 * q, 0)});
    std::vector<std::size_t> which{0, 1, 2, 3, 4, 5, 6};
    CHECK(eventsOf(stretch(list, which, 2, 1, 2 * q, 100 * q, true)) ==
          eventsOf(Transformed{listOf({pedal(q, 0),
                                       note(2 * q, 60, 2 * q),
                                       pedal(2 * q + 2 * late, 127),
                                       {3 * q, ControlChange{1, 40}},
                                       pedal(4 * q + 2 * late, 0),
                                       pedal(4 * q + 4 * late, 100),
                                       note(6 * q, 64, 2 * q),
                                       pedal(8 * q, 90),
                                       pedal(10 * q, 0),
                                       pedal(20 * q, 127),
                                       pedal(21 * q, 0)})}));
    // With everything taken, a pedal left down still takes its lift.
    const auto held = listOf({note(0, 60, q), pedal(q, 127), pedal(3 * q, 0)});
    which = {0, 1};
    CHECK(eventsOf(stretch(held, which, 4, 1, 0, 100 * q, false)) ==
          std::vector{note(0, 60, 4 * q), pedal(4 * q, 127), pedal(12 * q, 0)});
    // Refused past the next of its pedal, but not past another pedal's.
    const auto run = listOf({note(0, 60, q), pedal(q, 127), pedal(2 * q, 0), pedal(3 * q, 127)});
    which = {0, 1, 2};
    const auto refused = refusalOf(stretch(run, which, 2, 1, 0, 100 * q, true));
    CHECK(refused.reason == Refusal::Reason::Order);
    CHECK(refused.event.tick == 4 * q);
    REQUIRE(refused.other);
    CHECK(refused.other->tick == 3 * q);
    const auto other =
        listOf({note(0, 60, q), pedal(q, 127), pedal(2 * q, 0), pedal(3 * q, 127, 67)});
    CHECK(std::holds_alternative<EventList>(stretch(other, which, 2, 1, 0, 100 * q, true)));
}

TEST_CASE("stretching chord objects keeps them touching")
{
    // Agreed 28 December 2026.
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto object = [](Tick start, Tick end)
    {
        ChordObject made;
        made.start = start;
        made.length = end - start;
        made.chord = *parseChord("C");
        return made;
    };
    const std::vector objects{object(q, 2 * q), object(2 * q, 3 * q), object(20 * q, 21 * q)};
    const std::vector<std::size_t> which{0, 1};
    CHECK(stretchChordObjects(objects, which, 2, 1, q) ==
          std::vector{object(q, 3 * q), object(3 * q, 5 * q), objects[2]});
    CHECK(stretchChordObjects(objects, which, 1, 2, 0) ==
          std::vector{object(q / 2, q), object(q, q + q / 2), objects[2]});
    // Whatever the rounding, and never shorter than a tick.
    const std::vector odd{object(1, 6), object(6, 11), object(11, 12)};
    const std::vector<std::size_t> all{0, 1, 2};
    CHECK(stretchChordObjects(odd, all, 1, 3, 0) ==
          std::vector{object(0, 2), object(2, 3), object(3, 4)});
}

TEST_CASE("chord objects' lengths stop at the next one and at their section's end")
{
    // Agreed 28 December 2026. Sections of 1000.
    const auto limit = [](Tick tick) { return (tick / 1000 + 1) * 1000; };
    using Spans = std::vector<std::pair<Tick, Tick>>;
    const auto run =
        [&](const Spans& spans, std::vector<std::size_t> which, LengthChange how, Tick amount = 0)
    {
        std::vector<ChordObject> objects;
        for (const auto& [start, end] : spans)
        {
            ChordObject made;
            made.start = start;
            made.length = end - start;
            made.chord = *parseChord("C");
            objects.push_back(made);
        }
        Spans now;
        for (const auto& each : changeChordObjectLengths(objects, which, how, amount, limit))
            now.emplace_back(each.start, each.end());
        return now;
    };
    const Spans spans{{0, 100}, {200, 250}, {900, 950}, {1200, 1300}, {1400, 1500}};
    CHECK(run(spans, {0, 1, 2, 3}, LengthChange::Legato) ==
          Spans{{0, 200}, {200, 900}, {900, 1000}, {1200, 1300}, {1400, 1500}});
    CHECK(run(spans, {0, 2, 3}, LengthChange::Fixed, 150) ==
          Spans{{0, 150}, {200, 250}, {900, 1000}, {1200, 1350}, {1400, 1500}});
    CHECK(run(spans, {0, 1, 3}, LengthChange::Percent, 300) ==
          Spans{{0, 200}, {200, 350}, {900, 950}, {1200, 1400}, {1400, 1500}});
    CHECK(run({{0, 10}}, {0}, LengthChange::Percent, 1) == Spans{{0, 1}});
}

TEST_CASE("legato holds each note or chord until the next, but for the last; lengths can be set or "
          "scaled")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf(
        {note(0, 60, q / 4), note(1, 64, q / 4), note(q, 67, q / 4), note(2 * q, 72, q / 8)});
    const auto together = [](Tick first, Tick tick) { return tick - first <= 2; };
    CHECK(eventsOf(changeLengths(list, allOf(list), LengthChange::Legato, 0, together)) ==
          std::vector{note(0, 60, q), note(1, 64, q - 1), note(q, 67, q), note(2 * q, 72, q / 8)});
    CHECK(eventsOf(changeLengths(list, allOf(list), LengthChange::Fixed, q / 2, together)) ==
          std::vector{note(0, 60, q / 2), note(1, 64, q / 2), note(q, 67, q / 2),
                      note(2 * q, 72, q / 2)});
    CHECK(eventsOf(changeLengths(list, allOf(list), LengthChange::Percent, 200, together)) ==
          std::vector{note(0, 60, q / 2), note(1, 64, q / 2), note(q, 67, q / 2),
                      note(2 * q, 72, q / 4)});
}

TEST_CASE("quantising a short note's start and end makes it a step long, not nothing")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(q + q / 8, 60, q / 8)});
    const auto nearest = [&](Tick tick) { return (tick + q / 2) / q * q; };
    const auto step = [&](Tick) { return q; };
    using Move = QuantizeHow::Move;
    CHECK(eventsOf(quantize(list, allOf(list), nearest, false,
                            {.move = Move::Both, .step = step})) == std::vector{note(q, 60, q)});
    CHECK(
        eventsOf(quantize(list, allOf(list), nearest, false, {.move = Move::Ends, .step = step})) ==
        std::vector{note(q + q / 8, 60, q - q / 8)});
}

TEST_CASE("thinning keeps each gesture's ends and events far enough apart and changed enough, "
          "never the switches'")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const Tick tick = q / 48;
    std::vector<Event> all;
    for (int n = 0; n <= 20; ++n)
    {
        all.push_back({n * tick, ControlChange{1, static_cast<std::uint8_t>(n)}});
        all.push_back({n * tick, ControlChange{64, static_cast<std::uint8_t>(n % 2 * 127)}});
    }
    // A second gesture, long after: two events, both kept.
    all.push_back({10 * q, ControlChange{1, 50}});
    all.push_back({10 * q + tick, ControlChange{1, 50}});
    const auto list = listOf(all);
    const auto count = [](const Transformed& result, int controller)
    {
        return std::ranges::count_if(
            eventsOf(result), [&](const Event& event)
            { return std::get<ControlChange>(event.data).controller == controller; });
    };
    const auto thinned = thin(list, allOf(list), {}, 4 * tick, 2, q);
    CHECK(count(thinned, 1) == 8); // 0, 4, 8, 12, 16, 20 and the second gesture's two
    CHECK(count(thinned, 64) == 21);
    // Only another controller: none thinned.
    CHECK(count(thin(list, allOf(list), {ControlStreams::Kind::Controller, 7}, 4 * tick, 2, q),
                1) == 23);
}

TEST_CASE("thinning preserves every reset inside a dense gesture")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto unit = ppqn.quarter() / 16;
    using Curve = std::variant<ControlChange, PitchBend, ChannelPressure, PolyPressure>;
    const auto reset = GENERATE(Curve{ControlChange{74, 0}}, Curve{PitchBend{0}},
                                Curve{ChannelPressure{0}}, Curve{PolyPressure{60, 0}});
    const auto point = [&](int n, int value)
    {
        return std::visit(
            [&](auto data) -> Event
            {
                data.value = static_cast<decltype(data.value)>(value);
                return {n * unit, data};
            },
            reset);
    };
    const auto list =
        listOf({point(0, 5), point(1, 6), point(2, 0), point(3, 0), point(4, 5), point(5, 6)});
    ControlStreams what;
    if (GENERATE(false, true))
    {
        what = reset.index() == 0   ? ControlStreams{ControlStreams::Kind::Controller, 74}
               : reset.index() == 1 ? ControlStreams{ControlStreams::Kind::Bend}
                                    : ControlStreams{ControlStreams::Kind::Aftertouch};
    }
    CHECK(eventsOf(thin(list, allOf(list), what, ppqn.quarter(), 64, ppqn.quarter())) ==
          std::vector<Event>{point(0, 5), point(2, 0), point(3, 0), point(5, 6)});
}

TEST_CASE("thinning keeps the selected resets of the stream it thins")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto unit = q / 16;
    const auto list = listOf({pedal(0, 10, 1), pedal(unit, 0, 1), pedal(2 * unit, 0, 11),
                              pedal(3 * unit, 11, 1), pedal(4 * unit, 0, 1), pedal(5 * unit, 12, 1),
                              pedal(6 * unit, 127, 64), note(7 * unit, 60, q)});
    auto selected = allOf(list);
    selected.erase(selected.begin() + 1); // an unselected reset stays untouched
    CHECK(eventsOf(thin(list, selected, {ControlStreams::Kind::Controller, 1}, q, 64, q)) ==
          std::vector<Event>{list[0], list[1], list[2], list[4], list[5], list[6], list[7]});
}

TEST_CASE("a retained bend reset is the reference for later thinning decisions")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto unit = q / 8;
    SECTION("spacing is counted from the reset")
    {
        const auto list = listOf({{0, PitchBend{100}},
                                  {unit, PitchBend{90}},
                                  {2 * unit, PitchBend{0}},
                                  {3 * unit, PitchBend{-10}},
                                  {4 * unit, PitchBend{-11}},
                                  {5 * unit, PitchBend{-12}}});
        CHECK(eventsOf(thin(list, allOf(list), {}, 2 * unit, 2, q)) ==
              std::vector<Event>{list[0], list[2], list[4], list[5]});
    }
    SECTION("value change is measured from the reset")
    {
        const auto list = listOf({{0, PitchBend{5}},
                                  {unit, PitchBend{0}},
                                  {2 * unit, PitchBend{8}},
                                  {3 * unit, PitchBend{11}},
                                  {4 * unit, PitchBend{12}}});
        CHECK(eventsOf(thin(list, allOf(list), {}, 0, 10, q)) ==
              std::vector<Event>{list[0], list[1], list[3], list[4]});
    }
}

TEST_CASE("remapping changes a controller or a pitch, and removing drops the events chosen")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(0, 36, q), pedal(0, 127, 1), note(q, 38, q)});
    CHECK(eventsOf(remapController(list, allOf(list), 1, 11)) ==
          std::vector{pedal(0, 127, 11), note(0, 36, q), note(q, 38, q)});
    CHECK(eventsOf(remapPitch(list, allOf(list), 36, 35)) ==
          std::vector{pedal(0, 127, 1), note(0, 35, q), note(q, 38, q)});
    CHECK(eventsOf(removed(list, allOf(list), [](const Event& e) { return e.isNote(); })) ==
          std::vector{pedal(0, 127, 1)});
}

TEST_CASE("stretching about a tick before the track's first event moves it too, in lowest terms")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const auto list = listOf({note(q, 60, q)});
    CHECK(eventsOf(stretch(list, allOf(list), 2, 1, 0, 100 * q, false)) ==
          std::vector{note(2 * q, 60, 2 * q)});
    CHECK(eventsOf(stretch(list, allOf(list), 7000, 7000, 0, 100 * q, false)) ==
          std::vector{note(q, 60, q)});
}

TEST_CASE("thinning leaves alone controllers that aren't curves")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    std::vector<Event> all;
    for (const int controller : {6, 69, 96, 0, 101, 7})
    {
        for (int n = 0; n < 4; ++n)
        {
            all.push_back({n, ControlChange{static_cast<std::uint8_t>(controller), 10}});
        }
    }
    const auto list = listOf(all);
    const auto kept = eventsOf(thin(list, allOf(list), {}, q, 2, q));
    CHECK(kept.size() == 22); // the volume's four down to its first and last, the rest kept
    CHECK_FALSE(isThinnable(6));
    CHECK_FALSE(isThinnable(38));
    CHECK_FALSE(isThinnable(69));
    CHECK(isThinnable(1));
    CHECK(isThinnable(11));
    CHECK(isThinnable(74));
}

TEST_CASE("thinning leaves the high resolution velocity prefix with its note")
{
    // CC88 gives the next note's velocity its low bits, so it's part of that note.
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    std::vector<Event> all;
    for (int n = 0; n < 3; ++n)
    {
        all.push_back({n * q, ControlChange{88, static_cast<std::uint8_t>(10 * n)}});
        all.push_back(note(n * q, 60, q / 2));
    }
    const auto list = listOf(all);
    CHECK(eventsOf(thin(list, allOf(list), {}, 4 * q, 2, q)).size() == 6);
    CHECK_FALSE(isThinnable(88));
    CHECK(isThinnable(87));
    CHECK(isThinnable(89));
}

TEST_CASE("legato holds a note until the next chord's earliest note, not its lowest")
{
    const auto list = listOf({note(0, 60, 10), note(100, 64, 10), note(120, 60, 10)});
    const auto together = [](Tick first, Tick tick) { return tick - first <= 30; };
    CHECK(eventsOf(changeLengths(list, allOf(list), LengthChange::Legato, 0, together)).front() ==
          note(0, 60, 100));
}

TEST_CASE("controller scaling preserves resets and shapes only selected continuous streams")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto list = listOf({{0, ControlChange{1, 0}},
                              {q, ControlChange{1, 20}},
                              {2 * q, ControlChange{1, 80}},
                              {3 * q, ControlChange{1, 100}},
                              {q, ControlChange{7, 60}},
                              {q, ControlChange{64, 127}},
                              {q, ControlChange{0, 4}},
                              note(0, 60, q)});
    const ControlStreams mod{ControlStreams::Kind::Controller, 1};
    const auto changed = [&](ControlScale how)
    { return eventsOf(scaleControls(list, allOf(list), mod, how)); };
    auto expected = std::vector<Event>{list.all().begin(), list.all().end()};
    const auto setting = [&](int at20, int at80, int at100)
    {
        auto result = expected;
        for (auto& event : result)
        {
            if (auto* cc = std::get_if<ControlChange>(&event.data); cc && cc->controller == 1)
            {
                cc->value = static_cast<std::uint8_t>(cc->value == 20    ? at20
                                                      : cc->value == 80  ? at80
                                                      : cc->value == 100 ? at100
                                                                         : 0);
            }
        }
        return result;
    };
    CHECK(changed({ControlScale::Kind::Percent, 50}) == setting(10, 40, 50));
    CHECK(changed({ControlScale::Kind::Offset, -40}) == setting(0, 40, 60));
    CHECK(changed({ControlScale::Kind::Offset, 70}) == setting(90, 127, 127));
    CHECK(changed({ControlScale::Kind::Fit, 30, 110}) == setting(30, 90, 110));
    CHECK(changed({ControlScale::Kind::Fit, 60, 60}) == setting(60, 60, 60));
    // Selecting only the 80 leaves the reset and other values out; a constant contour stays.
    const auto at80 =
        std::ranges::find_if(list.all(), [q](const auto& e) { return e.tick == 2 * q; });
    const std::vector<std::size_t> one{static_cast<std::size_t>(at80 - list.all().begin())};
    CHECK(eventsOf(scaleControls(list, one, mod, {ControlScale::Kind::Fit, 20, 100})) == expected);
    // A subset never collects another controller or the unselected values.
    CHECK(eventsOf(scaleControls(list, one, mod, {ControlScale::Kind::Percent, 200}))[one[0]] ==
          Event{2 * q, ControlChange{1, 127}});
}

TEST_CASE("controller centres, inversion and clipping respect pan, balance and bend")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto list = listOf({{0, ControlChange{10, 0}},
                              {q, ControlChange{10, 32}},
                              {2 * q, ControlChange{10, 64}},
                              {3 * q, ControlChange{10, 127}},
                              {0, ControlChange{8, 64}},
                              {q, ControlChange{8, 100}},
                              {0, PitchBend{-8192}},
                              {q, PitchBend{0}},
                              {2 * q, PitchBend{8191}},
                              {0, ChannelPressure{0}},
                              {q, ChannelPressure{5}},
                              {0, PolyPressure{60, 0}},
                              {q, PolyPressure{60, 11}}});
    const auto all = allOf(list);
    const auto values = [](const Transformed& changed, const auto& get)
    {
        std::vector<int> result;
        for (const auto& event : eventsOf(changed))
        {
            if (const auto value = get(event.data))
            {
                result.push_back(*value);
            }
        }
        return result;
    };
    const auto cc = [](int controller)
    {
        return [controller](const EventData& data) -> std::optional<int>
        {
            const auto* value = std::get_if<ControlChange>(&data);
            return value && value->controller == controller ? std::optional<int>{value->value}
                                                            : std::nullopt;
        };
    };
    const auto bend = [](const EventData& data) -> std::optional<int>
    {
        const auto* value = std::get_if<PitchBend>(&data);
        return value ? std::optional<int>{value->value} : std::nullopt;
    };
    CHECK(values(scaleControls(list, all, {}, {ControlScale::Kind::Percent, 50}), cc(10)) ==
          std::vector<int>{0, 48, 64, 96});
    CHECK(values(scaleControls(list, all, {}, {ControlScale::Kind::Percent, 50}), cc(8)) ==
          std::vector<int>{64, 82});
    CHECK(values(invertControls(list, all, {}), cc(10)) == std::vector<int>{127, 96, 64, 1});
    CHECK(values(invertControls(list, all, {}), cc(8)) == std::vector<int>{64, 28});
    CHECK(values(invertControls(list, all, {}), bend) == std::vector<int>{8191, 0, -8191});
    CHECK(values(scaleControls(list, all, {}, {ControlScale::Kind::Percent, 50}), bend) ==
          std::vector<int>{-4096, 0, 4096});
    CHECK(values(limitControls(list, all, {ControlStreams::Kind::Bend}, -1000, 1000), bend) ==
          std::vector<int>{-1000, 0, 1000});
    CHECK(values(limitControls(list, all, {ControlStreams::Kind::Bend}, 100, 1000), bend) ==
          std::vector<int>{100, 0, 1000});
    const auto pressure = [](const EventData& data) -> std::optional<int>
    {
        if (const auto* value = std::get_if<ChannelPressure>(&data))
        {
            return value->value;
        }
        if (const auto* value = std::get_if<PolyPressure>(&data))
        {
            return value->value;
        }
        return std::nullopt;
    };
    CHECK(values(scaleControls(list, all, {ControlStreams::Kind::Aftertouch},
                               {ControlScale::Kind::Percent, 50}),
                 pressure) == std::vector<int>{0, 0, 3, 6});
    CHECK(values(limitControls(list, all, {ControlStreams::Kind::Aftertouch}, 20, 100), pressure) ==
          std::vector<int>{0, 0, 20, 20});
    CHECK(values(invertControls(list, all, {ControlStreams::Kind::Aftertouch}), pressure) ==
          std::vector<int>{127, 127, 122, 116});
}

TEST_CASE("shaping fits each aftertouch stream separately and leaves controller actions alone")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto list = listOf({{0, ChannelPressure{10}},
                              {q, ChannelPressure{20}},
                              {0, PolyPressure{60, 40}},
                              {q, PolyPressure{60, 80}},
                              {0, PolyPressure{61, 70}},
                              {q, PolyPressure{61, 70}}});
    CHECK(eventsOf(scaleControls(list, allOf(list), {ControlStreams::Kind::Aftertouch},
                                 {ControlScale::Kind::Fit, 30, 90})) ==
          eventsOf(Transformed{listOf({{0, ChannelPressure{30}},
                                       {0, PolyPressure{60, 30}},
                                       {0, PolyPressure{61, 70}},
                                       {q, ChannelPressure{90}},
                                       {q, PolyPressure{60, 90}},
                                       {q, PolyPressure{61, 70}}})}));
    for (int cc = 0; cc <= 127; ++cc)
    {
        if (isThinnable(cc))
        {
            continue;
        }
        const auto actions = listOf({{0, ControlChange{static_cast<std::uint8_t>(cc), 23}}});
        const auto expected = std::vector<Event>{actions[0]};
        CHECK(eventsOf(invertControls(actions, allOf(actions), {})) == expected);
        CHECK(eventsOf(scaleControls(actions, allOf(actions), {},
                                     {ControlScale::Kind::Offset, 10})) == expected);
        CHECK(eventsOf(limitControls(actions, allOf(actions), {}, 30, 100)) == expected);
    }
}

TEST_CASE("controller shaping parses signed bend ranges and refuses invalid values")
{
    const ControlStreams cc{ControlStreams::Kind::Controller, 1};
    const ControlStreams bend{ControlStreams::Kind::Bend};
    REQUIRE(parseControlRange("-8192-8191", bend));
    CHECK(parseControlRange("-8192-8191", bend)->first == -8192);
    CHECK(parseControlRange("-4000--1000", bend)->second == -1000);
    CHECK(parseControlScale("+16383", bend)->first == 16383);
    CHECK(parseControlScale("1000%", cc)->first == 1000);
    CHECK(parseControlRange("0-127", cc)->second == 127);
    for (const auto text : {"-1-127", "0-128", "80-20", "20", "", "0-10x", "0-10-20"})
    {
        CHECK_FALSE(parseControlRange(text, cc));
    }
    for (const auto text : {"80", "1001%", "-10%", "+128", "80%extra", "9999999999999999", "+"})
    {
        CHECK_FALSE(parseControlScale(text, cc));
    }
    CHECK_FALSE(parseControlRange("-8193-8191", bend));
    CHECK_FALSE(parseControlRange("-8192-8192", bend));
}

TEST_CASE("controller smoothing uses original values in centred windows and keeps gesture ends")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto unit = q / 16;
    const auto list = listOf({{0, ControlChange{1, 10}},
                              {unit, ControlChange{1, 100}},
                              {2 * unit, ControlChange{1, 10}},
                              {3 * unit, ControlChange{1, 100}},
                              {4 * unit, ControlChange{1, 10}},
                              {unit, ControlChange{7, 70}},
                              {unit, ControlChange{64, 127}},
                              note(0, 60, q)});
    const auto values = [&](int strength, Tick width)
    {
        std::vector<int> result;
        const auto changed = smoothControls(
            list, allOf(list), {ControlStreams::Kind::Controller, 1},
            [width](Tick) { return width; }, strength, q);
        for (const auto& event : eventsOf(changed))
        {
            if (const auto* cc = std::get_if<ControlChange>(&event.data); cc && cc->controller == 1)
            {
                result.push_back(cc->value);
            }
        }
        return result;
    };
    CHECK(values(50, 2 * unit) == std::vector<int>{10, 70, 40, 70, 10});
    CHECK(values(100, 2 * unit) == std::vector<int>{10, 40, 70, 40, 10});
    CHECK(values(0, 2 * unit) == std::vector<int>{10, 100, 10, 100, 10});
    CHECK(values(100, unit) == std::vector<int>{10, 100, 10, 100, 10});
    const auto changed =
        eventsOf(smoothControls(list, allOf(list), {}, [unit](Tick) { return 2 * unit; }, 100, q));
    for (const auto& event : list.all())
    {
        if (const auto* cc = std::get_if<ControlChange>(&event.data); !cc || cc->controller != 1)
        {
            CHECK(std::ranges::find(changed, event) != changed.end());
        }
    }
}

TEST_CASE("controller smoothing preserves every reset, separate streams and unselected values")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto u = q / 16;
    const auto list = listOf({{0, PitchBend{-100}},
                              {u, PitchBend{100}},
                              {2 * u, PitchBend{0}},
                              {3 * u, PitchBend{0}},
                              {4 * u, PitchBend{100}},
                              {5 * u, PitchBend{-100}},
                              {2 * q, PitchBend{200}},
                              {2 * q + u, PitchBend{800}},
                              {2 * q + 2 * u, PitchBend{200}},
                              {0, ChannelPressure{10}},
                              {u, ChannelPressure{100}},
                              {2 * u, ChannelPressure{10}},
                              {0, PolyPressure{60, 90}},
                              {u, PolyPressure{60, 30}},
                              {2 * u, PolyPressure{60, 90}},
                              {0, PolyPressure{61, 50}},
                              {u, PolyPressure{61, 50}},
                              {2 * u, PolyPressure{61, 50}}});
    const auto changed =
        eventsOf(smoothControls(list, allOf(list), {}, [u](Tick) { return 2 * u; }, 100, q));
    std::vector<int> bends, pressure, poly60, poly61;
    for (const auto& event : changed)
    {
        if (const auto* b = std::get_if<PitchBend>(&event.data))
        {
            bends.push_back(b->value);
        }
        if (const auto* p = std::get_if<ChannelPressure>(&event.data))
        {
            pressure.push_back(p->value);
        }
        if (const auto* p = std::get_if<PolyPressure>(&event.data))
        {
            (p->pitch == 60 ? poly60 : poly61).push_back(p->value);
        }
    }
    CHECK(bends == std::vector<int>{-100, 0, 0, 0, 0, -100, 200, 400, 200});
    CHECK(pressure == std::vector<int>{10, 40, 10});
    CHECK(poly60 == std::vector<int>{90, 70, 90});
    CHECK(poly61 == std::vector<int>{50, 50, 50});
    const auto onlyPressure = eventsOf(smoothControls(
        list, allOf(list), {ControlStreams::Kind::Aftertouch}, [u](Tick) { return 2 * u; }, 50, q));
    for (const auto& event : list.all())
    {
        if (std::holds_alternative<PitchBend>(event.data))
        {
            CHECK(std::ranges::find(onlyPressure, event) != onlyPressure.end());
        }
    }
    // The selected points define the smoothing contour and its endpoints.
    const auto list2 = listOf({{0, ControlChange{1, 100}},
                               {u, ControlChange{1, 10}},
                               {2 * u, ControlChange{1, 100}},
                               {3 * u, ControlChange{1, 10}},
                               {4 * u, ControlChange{1, 100}}});
    const std::vector<std::size_t> selected{1, 2, 3};
    CHECK(eventsOf(smoothControls(
              list2, selected, {}, [u](Tick) { return 2 * u; }, 100, q)) ==
          eventsOf(Transformed{listOf({{0, ControlChange{1, 100}},
                                       {u, ControlChange{1, 10}},
                                       {2 * u, ControlChange{1, 40}},
                                       {3 * u, ControlChange{1, 10}},
                                       {4 * u, ControlChange{1, 100}}})}));
}

TEST_CASE("controller repeat removal uses held context, preserves unknown first values and "
          "isolates streams")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto list = listOf({{0, ControlChange{1, 0}},
                              {q, ControlChange{1, 0}},
                              {2 * q, ControlChange{1, 20}},
                              {3 * q, ControlChange{1, 20}},
                              {4 * q, ControlChange{1, 0}},
                              {5 * q, ControlChange{1, 0}},
                              {0, PitchBend{0}},
                              {q, PitchBend{0}},
                              {0, ChannelPressure{20}},
                              {q, ChannelPressure{20}},
                              {0, PolyPressure{60, 20}},
                              {q, PolyPressure{60, 20}},
                              {q, PolyPressure{61, 20}},
                              {0, ControlChange{64, 127}},
                              {q, ControlChange{64, 127}},
                              {0, ControlChange{0, 1}},
                              {q, ControlChange{0, 1}},
                              note(0, 60, q)});
    const auto expected = listOf({{0, ControlChange{1, 0}},
                                  {0, PitchBend{0}},
                                  {0, ChannelPressure{20}},
                                  {0, PolyPressure{60, 20}},
                                  {0, ControlChange{64, 127}},
                                  {0, ControlChange{0, 1}},
                                  note(0, 60, q),
                                  {q, PolyPressure{61, 20}},
                                  {q, ControlChange{64, 127}},
                                  {q, ControlChange{0, 1}},
                                  {2 * q, ControlChange{1, 20}},
                                  {4 * q, ControlChange{1, 0}}});
    CHECK(eventsOf(dedupeControls(list, allOf(list), {})) == eventsOf(Transformed{expected}));
    // An unselected earlier value still tells us what is held; later unselected events stay.
    const auto mod = listOf({{0, ControlChange{1, 40}},
                             {q, ControlChange{1, 40}},
                             {2 * q, ControlChange{1, 80}},
                             {3 * q, ControlChange{1, 40}},
                             {4 * q, ControlChange{1, 40}}});
    const std::vector<std::size_t> selected{1, 3};
    CHECK(eventsOf(dedupeControls(mod, selected, {})) ==
          eventsOf(Transformed{listOf({mod[0], mod[2], mod[3], mod[4]})}));
    const auto bendOnly = eventsOf(dedupeControls(list, allOf(list), {ControlStreams::Kind::Bend}));
    CHECK(bendOnly.size() == list.size() - 1);
    CHECK(std::ranges::count(bendOnly, Event{q, ControlChange{1, 0}}) == 1);
}

TEST_CASE("controller repeat removal forgets held values after reset, program and SysEx messages")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto barrier = GENERATE(EventData{ControlChange{121, 0}}, EventData{ProgramChange{5}},
                                  EventData{SysEx{std::make_shared<const std::vector<std::uint8_t>>(
                                      std::initializer_list<std::uint8_t>{0xf0, 0x7e, 0xf7})}});
    const auto list = listOf({{0, ControlChange{1, 40}},
                              {0, PitchBend{10}},
                              {q, barrier},
                              {2 * q, ControlChange{1, 40}},
                              {2 * q, PitchBend{10}},
                              {3 * q, ControlChange{1, 40}},
                              {3 * q, PitchBend{10}}});
    const auto expected = listOf({list[0], list[1], list[2], list[3], list[4]});
    CHECK(eventsOf(dedupeControls(list, allOf(list), {})) == eventsOf(Transformed{expected}));
    const std::vector<std::size_t> selected{3, 4, 5, 6};
    CHECK(eventsOf(dedupeControls(list, selected, {})) == eventsOf(Transformed{expected}));
}

TEST_CASE("controller smoothing protects interior repeated resets for every continuous kind")
{
    const auto u = MODAL_ANY_PPQN().quarter() / 16;
    const auto reset = GENERATE(EventData{ControlChange{1, 0}}, EventData{PitchBend{0}},
                                EventData{ChannelPressure{0}}, EventData{PolyPressure{60, 0}});
    EventList events;
    Tick at = 0;
    for (const int value : {20, 80, 0, 0, 100, 20})
    {
        auto data = reset;
        std::visit(
            [value](auto& each)
            {
                if constexpr (requires { each.value; })
                {
                    each.value = static_cast<decltype(each.value)>(value);
                }
            },
            data);
        events.insert({at, data});
        at += u;
    }
    const auto result = eventsOf(
        smoothControls(events, allOf(events), {}, [u](Tick) { return 2 * u; }, 100, 16 * u));
    CHECK(result[0] == events[0]);
    CHECK(result[1] != events[1]);
    CHECK(result[2].data == reset);
    CHECK(result[3].data == reset);
    CHECK(result[5] == events[5]);
}

TEST_CASE("controller cleanup never shapes or deduplicates switches and controller actions")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    for (const int controller : {0, 32, 64, 65, 68, 88, 96, 98, 100, 120, 121, 127})
    {
        INFO(controller);
        const auto cc = static_cast<std::uint8_t>(controller);
        const auto events = listOf({{0, ControlChange{cc, 10}},
                                    {q / 8, ControlChange{cc, 100}},
                                    {q / 4, ControlChange{cc, 10}}});
        CHECK(eventsOf(smoothControls(
                  events, allOf(events), {}, [q](Tick) { return q; }, 100, q)) ==
              eventsOf(Transformed{events}));
        const auto repeats = listOf({{0, ControlChange{cc, 10}},
                                     {q / 8, ControlChange{cc, 10}},
                                     {q / 4, ControlChange{cc, 10}}});
        CHECK(eventsOf(dedupeControls(repeats, allOf(repeats), {})) ==
              eventsOf(Transformed{repeats}));
    }
}

TEST_CASE("program remapping changes only matching selected messages, leaving bank data alone")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto events = listOf({{0, ControlChange{0, 2}},
                                {0, ControlChange{32, 3}},
                                {0, ProgramChange{5}},
                                {q, ProgramChange{8}},
                                {2 * q, ProgramChange{5}},
                                note(q, 60, q),
                                {q, PitchBend{12}}});
    const std::vector<std::size_t> selected{0, 1, 2, 3, 4, 5};
    CHECK(eventsOf(remapProgram(events, selected, 5, 127)) ==
          eventsOf(Transformed{listOf({{0, ControlChange{0, 2}},
                                       {0, ControlChange{32, 3}},
                                       {0, ProgramChange{127}},
                                       {q, ProgramChange{8}},
                                       {q, PitchBend{12}},
                                       note(q, 60, q),
                                       {2 * q, ProgramChange{5}}})}));
}

TEST_CASE("controller retrograde reverses held intervals and leaves an event at the right edge")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const auto lane = GENERATE(Lane{Lane::Kind::Controller, 1}, Lane{Lane::Kind::PitchBend},
                               Lane{Lane::Kind::Pressure});
    const auto data = [lane](int value) -> EventData
    {
        if (lane.kind == Lane::Kind::PitchBend)
        {
            return PitchBend{static_cast<std::int16_t>(value)};
        }
        if (lane.kind == Lane::Kind::Pressure)
        {
            return ChannelPressure{static_cast<std::uint8_t>(value)};
        }
        return ControlChange{lane.controller, static_cast<std::uint8_t>(value)};
    };
    const auto events = listOf({{0, data(10)},
                                {2 * q, data(100)},
                                {4 * q, data(40)},
                                {5 * q, data(77)},
                                {3 * q, ControlChange{7, 88}},
                                note(3 * q, 60, q)});
    const auto reversed = eventsOf(retrogradeControls(events, allOf(events), lane, q, 5 * q));
    const auto expected = listOf({{0, data(10)},
                                  {q, data(40)},
                                  {2 * q, data(100)},
                                  {3 * q, ControlChange{7, 88}},
                                  note(3 * q, 60, q),
                                  {4 * q, data(10)},
                                  {5 * q, data(77)}});
    CHECK(reversed == eventsOf(Transformed{expected}));
    const auto held = [lane](const EventList& list, Tick at) -> std::optional<int>
    {
        std::optional<int> value;
        for (const auto& event : list.all())
        {
            if (event.tick <= at && lane.shows(event.data))
            {
                value = lane.value(event.data);
            }
        }
        return value;
    };
    const auto backwards = listOf(reversed);
    const auto twice =
        listOf(eventsOf(retrogradeControls(backwards, allOf(backwards), lane, q, 5 * q)));
    for (const auto at : {q, q + 1, 2 * q - 1, 2 * q, 3 * q, 4 * q - 1, 4 * q, 5 * q - 1})
    {
        CHECK(held(backwards, at) == held(events, q + (5 * q - 1 - at)));
        CHECK(held(twice, at) == held(events, at));
    }
    CHECK(held(backwards, 5 * q) == 77);
}

TEST_CASE("controller retrograde holds its new final value without restoring the outside tail")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const Lane lane{Lane::Kind::Controller, 1};
    const auto events = listOf({{0, ControlChange{1, 10}},
                                {2 * q, ControlChange{1, 100}},
                                {4 * q, ControlChange{1, 40}},
                                {6 * q, ControlChange{1, 99}}});
    CHECK(eventsOf(retrogradeControls(events, allOf(events), lane, q, 5 * q)) ==
          eventsOf(Transformed{listOf({events[0],
                                       {q, ControlChange{1, 40}},
                                       {2 * q, ControlChange{1, 100}},
                                       {4 * q, ControlChange{1, 10}},
                                       events[3]})}));
    // The manual's one-bar example: a short 20 followed by three beats at 100.
    const auto example = listOf({{0, ControlChange{1, 20}}, {q, ControlChange{1, 100}}});
    CHECK(
        eventsOf(retrogradeControls(example, allOf(example), lane, 0, 4 * q)) ==
        eventsOf(Transformed{listOf({{0, ControlChange{1, 100}}, {3 * q, ControlChange{1, 20}}})}));
    const auto constant = listOf({{0, ControlChange{1, 10}}, {2 * q, ControlChange{1, 10}}});
    CHECK(eventsOf(retrogradeControls(constant, allOf(constant), lane, q, 5 * q)) ==
          eventsOf(Transformed{constant}));
}

TEST_CASE("controller retrograde refuses unknown context and incomplete selections")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const Lane lane{Lane::Kind::Controller, 1};
    const auto unknown = listOf({{2 * q, ControlChange{1, 20}}, {3 * q, ControlChange{1, 80}}});
    CHECK(refusalOf(retrogradeControls(unknown, allOf(unknown), lane, q, 4 * q)).reason ==
          Refusal::Reason::UnknownControlValue);
    const EventList empty;
    CHECK(refusalOf(retrogradeControls(empty, {}, lane, q, 4 * q)).reason ==
          Refusal::Reason::UnknownControlValue);
    const auto events = listOf(
        {{q, ControlChange{1, 0}}, {2 * q, ControlChange{1, 0}}, {3 * q, ControlChange{1, 80}}});
    const std::vector<std::size_t> partial{0, 2};
    CHECK(refusalOf(retrogradeControls(events, partial, lane, q, 4 * q)).reason ==
          Refusal::Reason::PartialControlContour);
}

TEST_CASE("controller retrograde respects reset, program and SysEx context barriers")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const Lane lane{Lane::Kind::Controller, 1};
    const auto barrier = GENERATE(EventData{ControlChange{121, 0}}, EventData{ProgramChange{5}},
                                  EventData{SysEx{std::make_shared<const std::vector<std::uint8_t>>(
                                      std::initializer_list<std::uint8_t>{0xf0, 0x7e, 0xf7})}});
    const auto unknown =
        listOf({{0, ControlChange{1, 10}}, {q / 2, barrier}, {2 * q, ControlChange{1, 80}}});
    CHECK(refusalOf(retrogradeControls(unknown, allOf(unknown), lane, q, 4 * q)).reason ==
          Refusal::Reason::UnknownControlValue);
    const auto interrupted =
        listOf({{q, ControlChange{1, 10}}, {2 * q, barrier}, {3 * q, ControlChange{1, 80}}});
    CHECK(refusalOf(retrogradeControls(interrupted, allOf(interrupted), lane, q, 4 * q)).reason ==
          Refusal::Reason::ControlStateChange);
    // A value explicitly sent at the start, after the barrier, is known again.
    const auto restored =
        listOf({{q, barrier}, {q, ControlChange{1, 10}}, {2 * q, ControlChange{1, 80}}});
    CHECK(std::holds_alternative<EventList>(
        retrogradeControls(restored, allOf(restored), lane, q, 4 * q)));
    const auto right =
        listOf({{q, ControlChange{1, 10}}, {2 * q, ControlChange{1, 80}}, {4 * q, barrier}});
    CHECK(
        std::holds_alternative<EventList>(retrogradeControls(right, allOf(right), lane, q, 4 * q)));
}

TEST_CASE("controller retrograde handles simultaneous messages and times near the tick limit")
{
    const auto q = MODAL_ANY_PPQN().quarter();
    const Lane lane{Lane::Kind::Controller, 1};
    const auto events = listOf({{0, ControlChange{1, 10}},
                                {q, ControlChange{1, 20}},
                                {q, ControlChange{1, 30}},
                                {2 * q, ControlChange{1, 40}}});
    CHECK(eventsOf(retrogradeControls(events, allOf(events), lane, 0, 4 * q)) ==
          eventsOf(Transformed{listOf({{0, ControlChange{1, 40}},
                                       {2 * q, ControlChange{1, 30}},
                                       {3 * q, ControlChange{1, 20}},
                                       {3 * q, ControlChange{1, 10}}})}));
    const auto end = std::numeric_limits<Tick>::max();
    const auto start = end - 4 * q;
    const auto late = listOf({{start, ControlChange{1, 10}},
                              {start + q, ControlChange{1, 80}},
                              {start + 3 * q, ControlChange{1, 20}}});
    CHECK(eventsOf(retrogradeControls(late, allOf(late), lane, start, end)) ==
          eventsOf(Transformed{listOf({{start, ControlChange{1, 20}},
                                       {start + q, ControlChange{1, 80}},
                                       {start + 3 * q, ControlChange{1, 10}}})}));
}

TEST_CASE("quantising chord objects keeps them touching and never overlapping")
{
    // Agreed 28 December 2026. A grid of 100, sections of 1000.
    const auto object = [](Tick start, Tick end)
    {
        ChordObject made;
        made.start = start;
        made.length = end - start;
        made.chord = *parseChord("C");
        return made;
    };
    const auto nearest = [](Tick tick) { return (tick + 50) / 100 * 100; };
    const auto limit = [](Tick tick) { return (tick / 1000 + 1) * 1000; };
    using Spans = std::vector<std::pair<Tick, Tick>>;
    QuantizeHow how{.step = [](Tick) { return Tick{100}; }};
    std::size_t left = 0;
    std::vector<std::pair<Tick, Tick>> moved;
    const auto run = [&](const Spans& spans, std::vector<std::size_t> which)
    {
        std::vector<ChordObject> objects;
        for (const auto& [start, end] : spans)
            objects.push_back(object(start, end));
        const auto result = quantizeChordObjects(objects, which, nearest, how, limit);
        left = result.leftInPlace;
        moved = result.moved;
        Spans now;
        for (const auto& each : result.objects)
            now.emplace_back(each.start, each.end());
        return now;
    };
    // Its length kept, but one that touched the next still does.
    CHECK(run({{10, 150}, {310, 490}, {490, 700}}, {0, 1, 2}) ==
          Spans{{0, 140}, {300, 500}, {500, 710}});
    CHECK(moved == Spans{{10, -10}, {310, -10}, {490, 10}});
    // One not taken still ends where the next one now starts.
    CHECK(run({{10, 330}, {330, 400}, {410, 500}}, {1}) ==
          Spans{{10, 300}, {300, 370}, {410, 500}});
    // Shortened rather than run into the next, or into the next section.
    CHECK(run({{160, 290}, {295, 380}, {960, 1010}}, {0, 1}) ==
          Spans{{200, 300}, {300, 385}, {960, 1000}});
    CHECK(run({{860, 990}}, {0}) == Spans{{900, 1000}});
    // Played just before a section, it goes to its start.
    CHECK(run({{980, 1500}}, {0}) == Spans{{1000, 1520}});
    CHECK(left == 0);
    // Two onto one line: the one that would move further stays, whichever comes first.
    CHECK(run({{190, 230}, {240, 400}}, {0, 1}) == Spans{{200, 240}, {240, 400}});
    CHECK(left == 1);
    CHECK(run({{160, 200}, {210, 400}}, {0, 1}) == Spans{{160, 200}, {200, 390}});
    CHECK(left == 1);
    // Nor does one pass another left where it is.
    CHECK(run({{220, 230}, {240, 400}}, {1}) == Spans{{220, 230}, {240, 400}});
    CHECK(left == 1);
    // Part of the way, and ends or lengths.
    how.strength = 50;
    CHECK(run({{20, 150}}, {0}) == Spans{{10, 140}});
    how.strength = 100;
    how.move = QuantizeMove::Both;
    CHECK(run({{20, 180}, {220, 230}}, {0, 1}) == Spans{{0, 200}, {200, 300}});
    how.move = QuantizeMove::Lengths;
    CHECK(run({{20, 180}}, {0}) == Spans{{20, 220}});
}
