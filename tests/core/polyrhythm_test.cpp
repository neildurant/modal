// SPDX-License-Identifier: GPL-3.0-or-later

// Notes spaced evenly against the bar.

#include "support/ppqn.hpp"

#include <modal/core/polyrhythm.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdlib>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

using Ticks = std::vector<Tick>;
using Over = Polyrhythm::Over;

std::vector<Event> made(const MeterMap& meter, Tick from, Tick to, const Polyrhythm& rhythm)
{
    auto notes = polyrhythmNotes(meter, from, to, rhythm);
    REQUIRE(notes);
    return *notes;
}

Ticks starts(const std::vector<Event>& notes)
{
    Ticks result;
    for (const auto& event : notes)
        result.push_back(event.tick);
    return result;
}

Ticks lengths(const std::vector<Event>& notes)
{
    Ticks result;
    for (const auto& event : notes)
        result.push_back(std::get<Note>(event.data).duration);
    return result;
}

} // namespace

TEST_CASE("a polyrhythm spaces its notes evenly over a range", "[core][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const MeterMap meter{ppqn};
    const Tick bar = ppqn.whole();

    const auto notes = made(meter, bar, 2 * bar, {.notes = 3, .pitch = 62, .velocity = 90});
    CHECK(starts(notes) == Ticks{bar, bar + bar / 3, bar + 2 * bar / 3});
    CHECK(lengths(notes) == Ticks(3, bar / 3));
    for (const auto& event : notes)
    {
        CHECK(std::get<Note>(event.data).pitch == 62);
        CHECK(std::get<Note>(event.data).velocity == 90);
    }
}

TEST_CASE("a polyrhythm off the ticks never drifts", "[core][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const int count = GENERATE(5, 7, 11, 128);
    const MeterMap meter{ppqn};
    const Tick span = 2 * ppqn.whole();

    const auto notes = made(meter, 0, span, {.notes = count});
    REQUIRE(notes.size() == static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        // Within half a tick of its exact place, and held up to the next.
        const auto exact = static_cast<Tick>(i) * span;
        CHECK(2 * std::abs(notes[i].tick * count - exact) <= count);
        const Tick next = i + 1 < notes.size() ? notes[i + 1].tick : span;
        CHECK(notes[i].tick + std::get<Note>(notes[i].data).duration == next);
    }
}

TEST_CASE("a polyrhythm over each bar follows the meter", "[core][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    MeterMap meter{ppqn};
    meter.set(4 * q, {3, 4});

    const auto notes = made(meter, 0, 7 * q, {.notes = 2, .over = Over::EachBar});
    CHECK(starts(notes) == Ticks{0, 2 * q, 4 * q, 4 * q + 3 * q / 2});
    CHECK(lengths(notes) == Ticks{2 * q, 2 * q, 3 * q / 2, 3 * q / 2});
}

TEST_CASE("a polyrhythm over each beat follows the meter's beat", "[core][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    MeterMap meter{ppqn, {1, 4}};
    meter.set(q, {2, 8});

    const auto notes = made(meter, 0, 2 * q, {.notes = 3, .over = Over::EachBeat});
    CHECK(starts(notes) == Ticks{0, q / 3, 2 * q / 3, q, q + q / 6, q + q / 3, q + q / 2,
                                 q + 2 * q / 3, q + 5 * q / 6});
}

TEST_CASE("a bar partly in a polyrhythm's range has the notes that start there",
          "[core][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const MeterMap meter{ppqn};

    // From beat 3 to half a beat into beat 2 of the next bar.
    const auto notes = made(meter, 2 * q, 5 * q + q / 2, {.notes = 4, .over = Over::EachBar});
    CHECK(starts(notes) == Ticks{2 * q, 3 * q, 4 * q, 5 * q});
    CHECK(lengths(notes) == Ticks{q, q, q, q / 2});
}

TEST_CASE("a polyrhythm's length is cut short at the next note", "[core][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    const MeterMap meter{ppqn};

    CHECK(lengths(made(meter, 0, 4 * q, {.notes = 4, .length = NoteFraction{1, 16}})) ==
          Ticks(4, q / 4));
    CHECK(lengths(made(meter, 0, 4 * q, {.notes = 4, .length = NoteFraction{1, 2}})) ==
          Ticks(4, q));
}

TEST_CASE("a polyrhythm closer together than a tick is refused", "[core][polyrhythm]")
{
    const MeterMap meter{Ppqn{96}};
    CHECK(polyrhythmNotes(meter, 0, 5, {.notes = 5}));
    CHECK_FALSE(polyrhythmNotes(meter, 0, 4, {.notes = 5}));
    CHECK_FALSE(polyrhythmNotes(meter, 0, 96, {.notes = 97, .over = Over::EachBeat}));
}
