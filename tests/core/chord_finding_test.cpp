// SPDX-License-Identifier: GPL-3.0-or-later

// Finding the chords in notes played.

#include "support/ppqn.hpp"

#include <modal/core/chord_finding.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/transforms.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

using Names = std::vector<std::string>;
using Ticks = std::vector<Tick>;
using Pitches = std::vector<int>;

// Notes in 4/4 over two sections of four bars, with a grid of sixteenths (s).
struct Playing
{
    explicit Playing(Ppqn ppqn)
        : s{ppqn.quarter() / 4}
        , meter{ppqn}
        , sections{0, 64 * s, 128 * s}
    {
    }

    void play(std::initializer_list<int> pitches, Tick start, Tick length, int velocity = 80)
    {
        for (const int pitch : pitches)
        {
            events.insert({start, Note{static_cast<std::uint8_t>(pitch),
                                       static_cast<std::uint8_t>(velocity), length}});
        }
    }
    void pedal(Tick down, Tick up)
    {
        events.insert({down, ControlChange{64, 127}});
        events.insert({up, ControlChange{64, 0}});
    }

    void find()
    {
        std::vector<std::size_t> all;
        for (std::size_t i = 0; i < events.size(); ++i)
        {
            all.push_back(i);
        }
        ChordFinding how{.meter = meter, .sections = sections, .existing = existing};
        how.together = [this](Tick first, Tick tick) { return tick - first <= s / 4; };
        if (!asPlayed)
        {
            how.snap = [this](Tick tick) { return nearestGridLine(meter, tick, s); };
        }
        how.shortest = s;
        how.keepTop = keepTop;
        found = findChords(events, all, how);
    }

    Names names() const
    {
        Names result;
        for (const auto& object : found.objects)
        {
            result.push_back(chordText(object.chord, nullptr));
        }
        return result;
    }
    // Their starts and ends, in sixteenths.
    Ticks times() const
    {
        Ticks result;
        for (const auto& object : found.objects)
        {
            result.push_back(object.start / s);
            result.push_back(object.end() / s);
        }
        return result;
    }
    // The pitches left as notes, in order.
    Pitches left() const
    {
        Pitches result;
        for (std::size_t i = 0; i < events.size(); ++i)
        {
            if (const auto* note = std::get_if<Note>(&events[i].data);
                note != nullptr && std::ranges::find(found.used, i) == found.used.end())
            {
                result.push_back(note->pitch);
            }
        }
        return result;
    }

    Tick s;
    MeterMap meter;
    std::vector<Tick> sections;
    EventList events;
    std::vector<ChordObject> existing;
    bool keepTop = true;
    bool asPlayed = false;
    FoundChords found;
};

} // namespace

TEST_CASE("chords held a while each are found as they're voiced")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.play({60, 64, 67}, 0, 16 * s, 70);
    p.play({57, 60, 64}, 16 * s, 16 * s, 90);
    p.play({57, 60, 65}, 32 * s, 8 * s);
    p.find();
    CHECK(p.names() == Names{"C", "Am", "F/A"});
    CHECK(p.times() == Ticks{0, 16, 16, 32, 32, 40});
    CHECK(p.left().empty());
    CHECK(p.found.inexact == 0);
    CHECK(p.found.unnamed == 0);
    REQUIRE(p.found.objects.size() == 3);
    CHECK(p.found.objects[0].velocity == 70);
    CHECK(p.found.objects[1].velocity == 90);
    CHECK(chordObjectPitches(p.found.objects[2], {}) == Pitches{57, 60, 65});
    CHECK_FALSE(p.found.objects[2].nearest);
}

TEST_CASE("a chord struck again on each beat is found as one, and a rest ends it")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    for (int beat = 0; beat < 3; ++beat)
    {
        p.play({60, 64, 67}, beat * 4 * s, 2 * s);
    }
    p.play({60, 64, 67}, 16 * s, 4 * s);
    p.find();
    CHECK(p.names() == Names{"C", "C"});
    CHECK(p.times() == Ticks{0, 10, 16, 20});
    CHECK(p.left().empty());
}

TEST_CASE("a chord played loosely is found, tidied to the grid or left as played")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    const auto little = s / 6;
    // Rolled from slightly ahead of the bar, and let go one by one.
    p.play({60}, 16 * s - little, 15 * s);
    p.play({64}, 16 * s, 16 * s);
    p.play({67}, 16 * s + little, 16 * s);
    p.play({62}, 32 * s + little, 14 * s);
    p.play({65}, 32 * s, 15 * s);
    p.play({69}, 32 * s + 2 * little, 15 * s);

    SECTION("to the grid")
    {
        p.find();
        CHECK(p.names() == Names{"C", "Dm"});
        CHECK(p.times() == Ticks{16, 32, 32, 47});
    }
    SECTION("as played")
    {
        p.asPlayed = true;
        p.find();
        REQUIRE(p.names() == Names{"C", "Dm"});
        CHECK(p.found.objects[0].start == 16 * s - little);
        CHECK(p.found.objects[0].end() == 32 * s);
    }
    CHECK(p.left().empty());
}

TEST_CASE("a chord pushed ahead of the bar is found where it's struck")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.play({60, 64, 67}, 0, 14 * s);
    p.play({59, 62, 67}, 14 * s, 18 * s);
    p.find();
    CHECK(p.names() == Names{"C", "G/B"});
    CHECK(p.times() == Ticks{0, 14, 14, 32});
}

TEST_CASE("finding chords keeps the top line as notes, or takes it into them")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;

    SECTION("kept, each chord is what's under it")
    {
        p.play({48, 52, 55}, 0, 16 * s);
        p.play({72}, 0, 4 * s);
        p.play({74}, 4 * s, 4 * s);
        p.play({76}, 8 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"C"});
        CHECK(p.times() == Ticks{0, 16});
        CHECK(p.left() == Pitches{72, 74, 76});
    }
    SECTION("taken in, its notes are part of the chords")
    {
        p.keepTop = false;
        p.play({57, 60, 64, 67}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Am7"});
        CHECK(p.left().empty());
    }
    SECTION("kept, a chord of four notes gives up its highest")
    {
        p.play({57, 60, 64, 67}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Am"});
        CHECK(p.left() == Pitches{67});
    }
}

TEST_CASE("short notes between beats don't change the chord found, and stay")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.keepTop = false;
    p.play({48, 55, 64}, 0, 16 * s);
    p.play({50}, 6 * s, 2 * s);
    p.find();
    CHECK(p.names() == Names{"C"});
    CHECK(p.times() == Ticks{0, 16});
    CHECK(p.left() == Pitches{50});
}

TEST_CASE("a chord broken over the pedal is found, and the pedal doesn't blur two into one")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;

    SECTION("broken, a note to each eighth")
    {
        p.pedal(0, 15 * s);
        p.play({48}, 0, 2 * s);
        p.play({55}, 2 * s, 2 * s);
        p.play({64}, 4 * s, 2 * s);
        p.play({55}, 6 * s, 2 * s);
        p.find();
        CHECK(p.names() == Names{"C"});
        CHECK(p.times() == Ticks{0, 15});
        CHECK(p.left().empty());
    }
    SECTION("broken up and down, its highest note kept as the top line")
    {
        p.pedal(0, 16 * s);
        int at = 0;
        for (const int pitch : {48, 55, 60, 64, 67, 64, 60, 55})
        {
            p.play({pitch}, at * s, 2 * s);
            at += 2;
        }
        p.find();
        CHECK(p.names() == Names{"C"});
        CHECK(p.times() == Ticks{0, 16});
        for (const int left : p.left())
        {
            const auto held = chordObjectPitches(p.found.objects.front(), {});
            CHECK(std::ranges::find(held, left) == held.end());
        }
        CHECK(p.left().size() <= 2);
    }
    SECTION("lifted late")
    {
        p.pedal(0, 19 * s);
        p.play({48, 52, 55}, 0, 12 * s);
        p.play({50, 53, 57}, 16 * s, 16 * s);
        p.find();
        CHECK(p.names() == Names{"C", "Dm"});
        CHECK(p.times() == Ticks{0, 16, 16, 32});
    }
}

TEST_CASE("notes that make no known chord stay, and are counted")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.keepTop = false;
    p.play({60, 61, 62, 63}, 0, 8 * s);
    p.play({60, 67}, 16 * s, 8 * s);
    p.play({60}, 32 * s, 8 * s);
    p.find();
    CHECK(p.found.objects.empty());
    CHECK(p.found.used.empty());
    CHECK(p.found.unnamed == 1);
}

TEST_CASE("chords found keep to their sections and clear of the chord objects there")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;

    SECTION("a section")
    {
        p.play({60, 64, 67}, 60 * s, 8 * s);
        p.find();
        REQUIRE(p.names() == Names{"C", "C"}); // struck again, as splitting a section does
        CHECK(p.times() == Ticks{60, 64, 64, 68});
        CHECK(p.left().empty());
    }
    SECTION("an object there")
    {
        ChordObject there;
        there.start = 8 * s;
        there.length = 8 * s;
        there.chord = *parseChord("F");
        p.existing = {there};
        p.play({60, 64, 67}, 0, 12 * s);
        p.play({62, 65, 69}, 10 * s, 4 * s); // within it
        p.play({55, 59, 62}, 16 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"C", "G"});
        CHECK(p.times() == Ticks{0, 8, 16, 24});
        CHECK(p.left() == Pitches{62, 65, 69});
    }
}

TEST_CASE("a chord found is voiced as near as its settings allow to the pitches played")
{
    const auto voiced = [](const char* name, const Pitches& pitches)
    { return chordObjectPitches(voicedNearest(*parseChord(name), pitches), {}); };
    CHECK(voiced("Am7", {57, 60, 64, 67}) == Pitches{57, 60, 64, 67});
    CHECK(voiced("C/E", {64, 67, 72}) == Pitches{64, 67, 72});
    CHECK(voiced("C", {48, 55, 64}) == Pitches{48, 55, 64});
    // A doubled bass can't be had; the bass stays where it was.
    CHECK(voiced("C", {48, 60, 64, 67}).size() == 3);
    CHECK(voiced("C", {48, 60, 64, 67}).front() == 48);
}
