// SPDX-License-Identifier: GPL-3.0-or-later

// Finding the chords in notes played.

#include "support/ppqn.hpp"

#include <modal/core/chord_finding.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/transforms.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <utility>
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
        how.melody = melody;
        how.bass = bass;
        how.own = own;
        how.voiced = voiced;
        // Read here, as a caller finding a track a part at a time reads them once for it.
        const auto pedals = sustainHeard(events, sections.back());
        if (pedalsGiven)
        {
            how.pedals = pedals;
        }
        found = findChords(events, all, how);
    }

    Names names() const
    {
        Names result;
        for (const auto& object : found.objects)
        {
            result.push_back(chordText(object.chord, nullptr, own));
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

    // The pitches of notes taken that no chord then plays.
    Pitches unplayed() const
    {
        Pitches result;
        for (const auto i : found.used)
        {
            const auto& note = std::get<Note>(events[i].data);
            if (std::ranges::none_of(found.objects,
                                     [&](const ChordObject& object)
                                     {
                                         const auto pitches = chordObjectPitches(object, {});
                                         return object.start < events[i].tick + note.duration &&
                                                events[i].tick < object.end() &&
                                                std::ranges::find(pitches, note.pitch) !=
                                                    pitches.end();
                                     }))
            {
                result.push_back(note.pitch);
            }
        }
        return result;
    }

    Tick s;
    MeterMap meter;
    std::vector<Tick> sections;
    EventList events;
    std::vector<ChordObject> existing;
    ChordFinding::Line melody = ChordFinding::Line::Auto;
    ChordFinding::Line bass = ChordFinding::Line::Auto;
    std::vector<OwnChord> own;
    bool asPlayed = false;
    bool voiced = true;
    bool pedalsGiven = false;
    FoundChords found;
};

} // namespace

TEST_CASE("an altered dominant with the usual tensions is found as it was baked")
{
    Playing p{MODAL_ANY_PPQN()};
    ChordObject object;
    const auto play = [&](int bar)
    {
        for (const int pitch : chordObjectPitches(object, {}))
            p.play({pitch}, bar * 16 * p.s, 16 * p.s);
    };
    for (const auto tensions : usualTensions())
    {
        INFO(tensions);
        p.events = {};
        object.chord = *withTensions(*parseChord("G7alt"), tensions);
        object.registerPitch = 55;
        play(0);
        p.find();
        REQUIRE(p.names() == Names{"G7alt"});
        CHECK(tensionsText(p.found.objects[0].chord) == tensions);
        CHECK(chordObjectPitches(p.found.objects[0], {}) == chordObjectPitches(object, {}));
        CHECK(p.left().empty());
    }
    // Not where its notes have a name already, nor with its root elsewhere than lowest.
    p.events = {};
    object.chord = *parseChord("C7#9");
    play(0);
    object.chord = *parseChord("Db9"); // Db F Ab Cb Eb, some of G7alt's
    play(1);
    object.chord = *parseChord("G7alt/B");
    play(2);
    p.find();
    const auto names = p.names();
    CHECK(std::ranges::find(names, "C7#9") != names.end());
    CHECK(std::ranges::none_of(p.found.objects,
                               [](const ChordObject& each) { return each.chord.altered; }));
}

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
        p.melody = ChordFinding::Line::TakeIn;
        p.play({57, 60, 64, 67}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Am7"});
        CHECK(p.left().empty());
    }
    SECTION("notes making no chord are one and a note over it")
    {
        p.play({57, 60, 64, 67, 74}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Am7"});
        CHECK(p.left() == Pitches{74});
        p.melody = ChordFinding::Line::TakeIn;
        p.find();
        CHECK(p.names() == Names{"Am7"});
        CHECK(p.left() == Pitches{74});
    }
    SECTION("plain chords have no melody to keep, unless it's asked for")
    {
        p.play({57, 60, 64, 67}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Am7"});
    }
    SECTION("kept, a chord of four notes gives up its highest")
    {
        p.melody = ChordFinding::Line::Keep;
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
    p.melody = ChordFinding::Line::TakeIn;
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

TEST_CASE("chords found only to be named, with the pedal read once, are the ones found to be made")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.pedal(0, 15 * s);
    for (const auto& [pitch, at] : {std::pair{48, 0}, {55, 2}, {64, 4}, {55, 6}})
    {
        p.play({pitch}, at * s, 2 * s);
    }
    p.play({50, 53, 57}, 16 * s, 12 * s);
    p.play({72}, 20 * s, 2 * s);
    p.play({43, 53, 59, 62}, 32 * s, 16 * s);
    p.find();
    const auto names = p.names();
    const auto times = p.times();
    REQUIRE(names == Names{"C", "Dm", "G7"});
    REQUIRE_FALSE(p.found.used.empty());

    p.voiced = false;
    p.pedalsGiven = true;
    p.find();
    CHECK(p.names() == names);
    CHECK(p.times() == times);
    CHECK(p.found.used.empty());
}

TEST_CASE("notes that make no known chord stay, and are counted")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.melody = ChordFinding::Line::TakeIn;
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
    SECTION("a note held on past an object, in the chord after it")
    {
        // Agreed 26 December 2026: the D# held from the object makes B/F# of F# and B.
        ChordObject there;
        there.start = 0;
        there.length = 16 * s;
        there.chord = *parseChord("F7sus4");
        p.existing = {there};
        p.play({75}, 2 * s, 38 * s);
        p.play({66, 71}, 16 * s, 16 * s);
        p.find();
        CHECK(p.names() == Names{"B/F#"});
    }
    SECTION("a note struck fractionally before an object ends, meant for after it")
    {
        ChordObject there;
        there.start = 0;
        there.length = 16 * s;
        there.chord = *parseChord("C");
        p.existing = {there};
        p.play({53}, 16 * s - s / 4, 8 * s + s / 4);
        p.play({57, 60}, 16 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"F"});
        CHECK(p.times() == Ticks{16, 24});
        // Left as played, it starts within the object, but held past it, it's heard after it too
        // (agreed 26 December 2026).
        p.asPlayed = true;
        p.find();
        CHECK(p.names() == Names{"F"});
        CHECK(p.times() == Ticks{16, 24});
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

namespace
{

struct Timed
{
    int pitch;
    Tick start;
    Tick length;
};

// Notes as recorded, at 960 ticks a quarter, all at one velocity.
void record(Playing& p, std::initializer_list<Timed> notes)
{
    const auto scaled = [&](Tick tick) { return tick * p.s / 240; };
    for (const auto& note : notes)
    {
        p.events.insert({scaled(note.start),
                         Note{static_cast<std::uint8_t>(note.pitch), 100, scaled(note.length)}});
    }
}

} // namespace

TEST_CASE("a low line between struck chords stays a line, as recorded")
{
    Playing p{kPpqn};
    record(p, {{48, 0, 790},      {51, 417, 870},    {55, 911, 549},    {67, 1435, 942},
               {60, 1476, 877},   {63, 1484, 823},   {48, 2357, 828},   {53, 2897, 910},
               {48, 3258, 152},   {56, 3412, 492},   {65, 3910, 792},   {68, 3911, 811},
               {60, 3912, 927},   {48, 4775, 1017},  {50, 5197, 976},   {55, 5685, 461},
               {67, 6202, 1073},  {62, 6224, 926},   {60, 6226, 993},   {48, 7135, 1450},
               {51, 7638, 988},   {55, 8153, 444},   {67, 8618, 1035},  {60, 8639, 931},
               {63, 8646, 911},   {48, 9623, 1432},  {51, 10074, 961},  {55, 10567, 489},
               {67, 11046, 945},  {60, 11064, 867},  {63, 11072, 772},  {48, 11986, 1582},
               {53, 12457, 941},  {57, 12947, 451},  {69, 13415, 929},  {65, 13415, 856},
               {60, 13445, 859},  {48, 14300, 1473}, {52, 14756, 1023}, {55, 15262, 503},
               {62, 15790, 1095}, {59, 15798, 1110}, {67, 15807, 1322}, {48, 16859, 1468},
               {52, 17804, 381},  {67, 18288, 770},  {64, 18300, 695},  {60, 18316, 683}});
    p.find();
    CHECK(p.names() == Names{"Cm", "Fm/C", "Csus2", "Cm", "Cm", "F/C", "G/B", "C"});
    CHECK(p.times() == Ticks{6, 10, 16, 20, 26, 30, 36, 40, 46, 50, 56, 60, 66, 70, 76, 79});
    CHECK(p.found.used.size() == 24); // three to a chord, and none of the line
    CHECK(p.found.inexact == 0);
}

TEST_CASE("chords played unevenly, long then short, are found as recorded")
{
    Playing p{kPpqn};
    record(p, {{57, 0, 2035},     {50, 0, 1949},     {53, 20, 1971},    {60, 24, 2080},
               {57, 2428, 807},   {60, 2456, 842},   {53, 2486, 782},   {50, 2489, 711},
               {56, 3827, 1987},  {59, 3855, 1984},  {53, 3870, 1929},  {50, 3888, 1886},
               {59, 6229, 836},   {56, 6229, 639},   {53, 6231, 621},   {50, 6258, 625},
               {59, 7577, 2008},  {55, 7604, 1976},  {48, 7616, 1894},  {52, 7618, 1908},
               {52, 9929, 452},   {55, 9958, 514},   {48, 9964, 402},   {59, 9983, 556},
               {52, 11490, 1985}, {58, 11495, 1977}, {62, 11497, 1987}, {56, 11498, 1978},
               {52, 13891, 914},  {56, 13898, 868},  {58, 13906, 831},  {62, 13914, 809}});
    p.find();
    CHECK(p.names() == Names{"Dm7", "Dm7", "Ddim7", "Ddim7", "CMaj7", "CMaj7", "E7b5", "E7b5"});
    CHECK(p.times() == Ticks{0, 8, 10, 14, 16, 24, 26, 29, 32, 40, 42, 44, 48, 56, 58, 62});
    CHECK(p.left().empty());
    CHECK(p.found.inexact == 0);
}

TEST_CASE("a seventh with its fifth altered is found over another bass")
{
    Playing p{kPpqn};
    p.play({57, 59, 63, 67}, 0, 8 * p.s);
    p.play({60, 64, 67, 68}, 16 * p.s, 8 * p.s); // but a plain chord isn't hidden by a rare one
    p.find();
    CHECK(p.names() == Names{"B7#5/A", "C"});

    // A guitar part as recorded, its chords broken and then struck.
    Playing guitar{kPpqn};
    const auto s = guitar.s;
    guitar.play({56, 60}, 0, 2 * s);
    guitar.play({67, 65}, 1 * s, 3 * s);
    guitar.play({56, 60}, 3 * s, 2 * s);
    guitar.play({68, 63}, 4 * s, 2 * s);
    guitar.play({56, 60}, 6 * s, 2 * s);
    guitar.play({57, 59, 63, 67}, 8 * s, s / 2);
    guitar.play({57, 59, 63, 67}, 10 * s, 4 * s);
    guitar.find();
    CHECK(guitar.names().back() == "B7#5/A");
}

TEST_CASE("stabbed chords over a walking bass are found without it, as recorded")
{
    Playing p{kPpqn};
    p.sections = {0, 192 * p.s};
    record(p, {{48, 28, 965},     {72, 662, 265},    {67, 693, 231},    {64, 715, 224},
               {52, 999, 941},    {55, 1974, 824},   {72, 2523, 193},   {64, 2539, 178},
               {67, 2546, 156},   {57, 2832, 981},   {72, 3777, 710},   {67, 3797, 654},
               {58, 3808, 995},   {64, 3808, 574},   {67, 4456, 114},   {57, 4778, 914},
               {56, 5749, 115},   {55, 5753, 997},   {72, 6408, 219},   {64, 6427, 182},
               {67, 6428, 194},   {52, 6670, 870},   {48, 7598, 1014},  {72, 7673, 237},
               {64, 7682, 213},   {67, 7687, 237},   {72, 8339, 196},   {67, 8354, 190},
               {64, 8368, 164},   {52, 8591, 929},   {55, 9542, 900},   {72, 10159, 208},
               {67, 10170, 146},  {64, 10178, 144},  {57, 10454, 971},  {58, 11384, 966},
               {72, 12032, 265},  {67, 12050, 252},  {64, 12070, 238},  {57, 12359, 916},
               {55, 13331, 1000}, {72, 14038, 260},  {67, 14045, 215},  {64, 14055, 202},
               {52, 14335, 954},  {69, 15013, 1346}, {72, 15032, 1357}, {65, 15051, 1329},
               {53, 15366, 900},  {57, 16391, 842},  {60, 17313, 809},  {72, 17888, 268},
               {69, 17910, 230},  {65, 17931, 206},  {62, 18188, 899},  {63, 19081, 950},
               {72, 19725, 274},  {69, 19737, 230},  {65, 19768, 264},  {62, 20005, 1022},
               {60, 21053, 1054}, {72, 21765, 382},  {69, 21766, 266},  {65, 21809, 250},
               {57, 22057, 536},  {72, 22660, 283},  {64, 22661, 348},  {67, 22662, 308},
               {48, 22763, 1161}, {52, 23861, 1067}, {55, 24877, 862},  {72, 25524, 255},
               {64, 25525, 201},  {67, 25534, 175},  {57, 25766, 1060}, {58, 26787, 936},
               {72, 27426, 250},  {67, 27439, 229},  {64, 27441, 239},  {57, 27726, 860},
               {72, 28388, 227},  {67, 28414, 241},  {64, 28431, 200},  {55, 28687, 1015},
               {72, 29355, 271},  {67, 29383, 300},  {64, 29387, 212},  {52, 29658, 988},
               {72, 30308, 229},  {67, 30313, 219},  {64, 30345, 187},  {53, 30744, 589},
               {55, 30746, 406},  {67, 31686, 475},  {72, 31706, 463},  {71, 31736, 425},
               {65, 31741, 415},  {65, 32603, 683},  {72, 32606, 663},  {71, 32608, 657},
               {67, 32622, 643},  {67, 33614, 369},  {72, 33623, 361},  {71, 33638, 331},
               {65, 33669, 332},  {67, 34244, 282},  {72, 34246, 265},  {71, 34260, 246},
               {65, 34318, 255},  {64, 36490, 518},  {67, 36493, 551},  {71, 36500, 554},
               {72, 37407, 563},  {65, 37414, 568},  {69, 37417, 532},  {67, 38383, 1517},
               {64, 38399, 1479}, {72, 38455, 1384}, {71, 38461, 166},  {64, 40197, 374},
               {72, 40206, 520},  {67, 40212, 559},  {55, 43080, 700},  {48, 43749, 422}});
    p.find();
    CHECK(p.names() == Names{"C/E", "C/E",  "C/E",  "C/E", "C/E", "C/E", "C/E", "C/E", "C/E",
                             "F",   "F",    "F",    "F",   "C/E", "C/E", "C/E", "C/E", "C/E",
                             "C/E", "G7/F", "G7/F", "Em",  "F",   "C/E", "C/E"});
    CHECK(p.times() == Ticks{3,   4,   10,  11,  16,  18,  27,  28,  32,  33,  35,  36,  42,
                             43,  50,  51,  58,  60,  62,  68,  74,  76,  82,  83,  91,  92,
                             94,  96,  106, 107, 114, 115, 118, 119, 122, 124, 126, 127, 132,
                             142, 143, 144, 152, 154, 156, 158, 160, 166, 168, 170});
    // The bass, the note barely brushed after the third chord, the C over each G7/F, and the B
    // struck briefly inside the last C/E, an ornament (agreed 27 December 2026).
    CHECK(p.left() == Pitches{48, 52, 55, 57, 58, 67, 57, 56, 55, 52, 48, 52, 55, 57, 58,
                              57, 55, 52, 53, 57, 60, 62, 63, 62, 60, 57, 48, 52, 55, 57,
                              58, 57, 55, 52, 53, 55, 72, 72, 72, 72, 71, 55, 48});
    CHECK(p.found.inexact == 0);
    CHECK(p.found.unnamed == 0);

    // Whatever the settings, each note is left or played by a chord.
    for (const auto bass :
         {ChordFinding::Line::Auto, ChordFinding::Line::Keep, ChordFinding::Line::TakeIn})
    {
        for (const auto melody :
             {ChordFinding::Line::Auto, ChordFinding::Line::Keep, ChordFinding::Line::TakeIn})
        {
            p.bass = bass;
            p.melody = melody;
            p.find();
            CHECK(p.unplayed() == Pitches{});
            CHECK(p.found.inexact == 0);
        }
    }
    // Taking the bass in keeps each stab whole, the bass joining where it adds a note to it.
    p.melody = ChordFinding::Line::Auto;
    p.bass = ChordFinding::Line::TakeIn;
    p.find();
    CHECK(p.names() == Names{"C/E", "C/E",  "C7/Bb", "C/E", "C/E", "C/E", "C/E",   "C7/Bb", "C/E",
                             "F",   "F",    "F7/Eb", "F",   "C/E", "C/E", "C7/Bb", "C/E",   "C/E",
                             "C/E", "G7/F", "G7/F",  "Em",  "F",   "C/E", "C/E"});
    CHECK(p.found.unnamed == 0);
}

TEST_CASE("a bass line under chords is kept, or taken into them")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    p.play({36}, 0, 4 * s);
    p.play({64, 67, 72}, 2 * s, s);
    p.play({40}, 4 * s, 4 * s);
    p.play({64, 67, 72}, 6 * s, s);

    SECTION("by itself, as a walking bass is")
    {
        p.find();
        CHECK(p.names() == Names{"C/E", "C/E"});
        CHECK(p.left() == Pitches{36, 40});
    }
    SECTION("taken in, where an object reaches from it to the rest")
    {
        p.events = {};
        p.bass = ChordFinding::Line::TakeIn;
        p.play({48}, 0, 4 * s);
        p.play({64, 67, 72}, 2 * s, s);
        p.play({58}, 4 * s, 4 * s);
        p.play({64, 67, 72}, 6 * s, s);
        p.find();
        CHECK(p.names() == Names{"C/E", "C7/Bb"});
        CHECK(p.left() == Pitches{48}); // doubled in the first
        CHECK(p.times() == Ticks{2, 3, 6, 7});
        CHECK(p.found.inexact == 0);
        CHECK(p.found.unnamed == 0);
    }
    SECTION("kept from a chord that would play other notes with it")
    {
        p.bass = ChordFinding::Line::TakeIn;
        p.find();
        CHECK(p.names() == Names{"C/E", "C/E"});
        CHECK(p.left() == Pitches{36, 40});
    }
    SECTION("but not one struck as the chord ends")
    {
        p.events = {};
        p.bass = ChordFinding::Line::TakeIn;
        p.play({64, 67, 72}, 2 * s, s);
        p.play({57}, 3 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"C/E"});
        CHECK(p.times() == Ticks{2, 3});
        CHECK(p.left() == Pitches{57});
    }
    SECTION("taken in, without joining stabs over one note")
    {
        p.events = {};
        p.bass = ChordFinding::Line::TakeIn;
        p.play({58}, 0, 4 * s);
        p.play({64, 67, 72}, 0, s);
        p.play({64, 67, 72}, 3 * s, s);
        p.find();
        CHECK(p.names() == Names{"C7/Bb", "C7/Bb"});
        CHECK(p.times() == Ticks{0, 1, 3, 4});
    }
    SECTION("kept always, from a chord whole without it")
    {
        Playing held{MODAL_ANY_PPQN()};
        held.play({48, 60, 64, 67}, 0, 16 * held.s);
        held.find();
        CHECK(held.names() == Names{"C"});
        CHECK(held.left() == Pitches{48}); // the octave doubled, the one further off
        held.bass = ChordFinding::Line::Keep;
        held.find();
        CHECK(held.names() == Names{"C"});
        CHECK(held.left() == Pitches{48});
    }
}

TEST_CASE("of a note doubled in another octave, the one nearer the chord's others is in it")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    const auto played = [&] { return chordObjectPitches(p.found.objects.at(0), {}); };
    SECTION("over a bass struck by itself")
    {
        p.bass = ChordFinding::Line::TakeIn;
        const int low = GENERATE(48, 52, 55); // C, E and G, each doubled in the stab
        p.play({low}, 0, 4 * s);
        p.play({64, 67, 72}, 2 * s, s);
        p.find();
        CHECK(p.names() == Names{"C/E"});
        CHECK(played() == Pitches{64, 67, 72});
        CHECK(p.left() == Pitches{low});
    }
    SECTION("above it too")
    {
        p.play({48, 52, 55, 76}, 0, 8 * s);
        p.find();
        CHECK(played() == Pitches{48, 52, 55});
        CHECK(p.left() == Pitches{76});
    }
    SECTION("struck again on each beat, one chord still, each bass note left")
    {
        for (Tick beat = 0; beat < 4; ++beat)
        {
            p.play({48, 60, 64, 67}, 4 * beat * s, 4 * s);
        }
        p.find();
        CHECK(p.names() == Names{"C"});
        CHECK(p.times() == Ticks{0, 16});
        CHECK(p.left() == Pitches{48, 48, 48, 48});
    }
    SECTION("but a bass struck with the chord and near it is its own")
    {
        p.play({48, 55, 60, 64}, 0, 8 * s);
        p.find();
        CHECK(p.names() == Names{"C"});
        CHECK(played() == Pitches{48, 55, 64});
        CHECK(p.left() == Pitches{60});
    }
}

TEST_CASE("chords of the user's own are found as they're played, of three notes or more")
{
    Playing p{MODAL_ANY_PPQN()};
    const auto s = p.s;
    const auto define = [&](std::vector<std::pair<std::string, std::string>> names)
    {
        for (const auto& [name, degrees] : names)
            p.own.push_back(std::get<OwnChord>(parseOwnChord(name, degrees)));
    };
    // The names wanted (design.md, Your own chord names), of two for the same notes the first
    // shown.
    define({{"8", "1 3 5 8"},
            {"sus", "1 4 b7"},
            {"34", "1 3 4"},
            {"m34", "1 b3 4"},
            {"3", "1 3"},
            {"m3", "1 b3"},
            {"4", "1 4"},
            {"5", "1 5"},
            {"58", "1 5 8"},
            {"458", "1 4 5 8"},
            {"8sus4", "1 4 5 8"}});
    const auto played = [&](std::size_t i)
    { return chordObjectPitches(p.found.objects.at(i), {}); };

    SECTION("each exactly as played")
    {
        const std::vector<Pitches> chords{{60, 64, 67, 72}, {64, 67, 72, 76}, {60, 65, 70},
                                          {60, 64, 65},     {60, 63, 65},     {48, 55, 60},
                                          {60, 65, 67, 72}};
        for (std::size_t bar = 0; bar < chords.size(); ++bar)
        {
            for (const int pitch : chords[bar])
                p.play({pitch}, static_cast<Tick>(bar) * 16 * s, 16 * s);
        }
        p.find();
        REQUIRE(p.names() == Names{"C8", "C8/E", "Csus", "C34", "Cm34", "C58", "C458"});
        for (std::size_t i = 0; i < chords.size(); ++i)
        {
            INFO(i);
            CHECK(played(i) == chords[i]);
        }
        CHECK(p.left().empty());
        CHECK(p.found.inexact == 0);
    }
    SECTION("but not two notes, as any two struck together would be chords")
    {
        p.play({60, 64}, 0, 16 * s);
        p.play({60, 67}, 16 * s, 16 * s);
        p.find();
        CHECK(p.names().empty());
        CHECK(p.left() == Pitches{60, 64, 60, 67});
    }
    SECTION("an inversion of one without an 8 after the standard names")
    {
        p.play({65, 70, 72}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Fsus4"});
    }
    SECTION("the octave struck or not, another chord")
    {
        p.play({60, 64, 67}, 0, 16 * s);
        p.play({60, 64, 67, 72}, 16 * s, 16 * s);
        p.play({60, 64, 67}, 32 * s, 16 * s);
        p.find();
        CHECK(p.names() == Names{"C", "C8", "C"});
        CHECK(p.left().empty());
    }
    SECTION("but a tune's note over a held chord, though it makes one, stays")
    {
        p.play({60, 64, 67}, 0, 16 * s);
        p.play({72}, 4 * s, 4 * s);
        p.play({74}, 8 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"C"});
        CHECK(p.left() == Pitches{72, 74});
    }
    SECTION("one of two pitch classes, struck together, though a bass line is looked for")
    {
        SECTION("kept always")
        {
            p.bass = ChordFinding::Line::Keep;
        }
        SECTION("one walking under stabs before it")
        {
            p.play({36}, 0, 4 * s);
            p.play({60, 64, 67}, s, s);
            p.play({38}, 4 * s, 4 * s);
            p.play({62, 65, 69}, 5 * s, s);
        }
        p.play({48, 55, 60}, 16 * s, 16 * s);
        p.find();
        REQUIRE_FALSE(p.names().empty());
        CHECK(p.names().back() == "C58");
        CHECK(played(p.found.objects.size() - 1) == Pitches{48, 55, 60});
        CHECK(std::ranges::none_of(p.left(), [](int pitch) { return pitch >= 48; }));
    }
    SECTION("without them, doubled notes left aside as before")
    {
        p.own.clear();
        p.play({60, 64, 67, 72}, 0, 16 * s);
        p.play({48, 55, 60}, 16 * s, 16 * s);
        p.find();
        // C G C is the C struck again.
        CHECK(p.names() == Names{"C"});
        CHECK(p.times() == Ticks{0, 32});
        CHECK(p.left() == Pitches{72});
    }
}

TEST_CASE("whether a top note is a tune's is decided by what's near it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    SECTION("a held top note with no tune near is the chord's, though one plays bars before")
    {
        p.play({48, 52, 55}, 0, 16 * s);
        p.play({72}, 4 * s, 4 * s);
        p.play({74}, 8 * s, 4 * s);
        p.play({76}, 12 * s, 4 * s);
        p.play({53, 57, 60, 62}, 32 * s, 16 * s);
        p.find();
        CHECK(p.names() == Names{"C", "F6"});
    }
    SECTION("a low note apart from the chord over it is accounted for, not a note too many")
    {
        p.play({51, 65, 68, 73}, 0, 16 * s);
        p.find();
        CHECK(p.names() == Names{"Db/F"});
    }
    SECTION("a note held while a tune is struck over it is the chord's")
    {
        p.play({59, 63, 67, 70}, 0, 16 * s);
        p.play({73}, 8 * s, 2 * s);
        p.play({75}, 10 * s, 2 * s);
        p.play({73}, 12 * s, 2 * s);
        p.find();
        CHECK(p.names() == Names{"BMaj7#5"});
    }
    SECTION("but not one of the tune's, overlapped as the tune goes on legato")
    {
        p.play({60, 64, 67}, 0, 16 * s);
        p.play({74}, 4 * s, 4 * s + s / 4);
        p.play({71}, 8 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"C"});
    }
    SECTION("a short top note struck with a chord, stepping on to the next, is a tune's")
    {
        p.play({59, 63, 67}, 0, 4 * s);
        p.play({73}, 0, s);
        p.play({48, 52, 55, 72}, 4 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"Baug", "C"});
    }
}

TEST_CASE("a fast run of notes each overlapping the next isn't a chord")
{
    // Decided on trial, 25 December 2026: as a monophonic line played legato does, no three of
    // its notes ever sounding at once, though struck within chordwindow of each other.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    Tick at = 8 * s;
    for (const int pitch : {50, 52, 53, 55, 57, 59, 60})
    {
        p.play({pitch}, at, s / 4 + s / 16);
        at += s / 4;
    }
    p.find();
    CHECK(p.names().empty());
}

TEST_CASE("a chord struck again is held on unless voiced anew")
{
    // Agreed 23 December 2026, and on trial 25 December 2026: a player reads a new block as a
    // new chord, though its name is the same, so a new bass or other notes start one.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    SECTION("the same notes struck again are one chord")
    {
        p.play({53, 65, 68, 73}, 0, 8 * s);
        p.play({53, 65, 68, 73}, 8 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"Db/F"});
    }
    SECTION("and so are those of a strummed chord with fewer or more of the same in octaves")
    {
        p.play({48, 52, 55, 60}, 0, 8 * s);
        p.play({48, 52, 55, 60, 64}, 8 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"C"});
    }
    SECTION("but struck again over another bass apart below it, it's a new chord")
    {
        p.play({53, 65, 68, 73}, 0, 8 * s);
        p.play({51, 65, 68, 73}, 8 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"Db/F", "Db/F"});
        CHECK(p.times() == Ticks{0, 8, 8, 16});
    }
    SECTION("and so is one held over a new bass struck under it")
    {
        p.play({65, 68, 73}, 0, 16 * s);
        p.play({53}, 0, 4 * s);
        p.play({25, 37}, 8 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"Db/F", "Db"});
    }
    SECTION("but not one ending as the next note of a line is struck under it")
    {
        p.play({65, 68, 73}, 0, 8 * s + s / 2);
        p.play({53}, 0, 4 * s);
        p.play({49}, 8 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"Db/F"});
    }
}

TEST_CASE("a root and its third struck with one doubled is a chord")
{
    // Agreed 23 December 2026: B D# B is B, while two notes alone stay a line's.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    p.play({71, 75, 83}, 0, 8 * s);
    p.play({71, 75}, 16 * s, 8 * s);
    p.find();
    CHECK(p.names() == Names{"B"});
    CHECK(p.times() == Ticks{0, 8});
}

TEST_CASE("a tune dipping below the top of a held chord is the tune's")
{
    // Agreed 26 December 2026: Eb7sus4 held, the tune going down to a C below its Db and back, as
    // the left hand strikes its Ab again.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    p.play({51, 61}, 0, 24 * s);
    p.play({56}, 0, 11 * s);
    for (const auto& [pitch, at] : {std::pair{68, 4}, {70, 6}, {72, 8}, {68, 10}})
    {
        p.play({pitch}, at * s, 2 * s);
    }
    p.play({56}, 12 * s, 6 * s);
    p.play({60}, 12 * s, 4 * s);
    SECTION("between two of its notes")
    {
        p.play({70}, 16 * s, 2 * s);
        p.find();
        CHECK(p.names() == Names{"Eb7sus4"});
    }
    SECTION("with none after it, it's the chord's")
    {
        p.find();
        CHECK(p.names() == Names{"Eb7sus4", "Ab/Eb"});
    }
}

TEST_CASE("notes within an existing object still show where the tune is")
{
    // Agreed 26 December 2026: the Bb within the object before makes the held G over Ab/Eb a
    // tune's, as it would with no object there.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    ChordObject there;
    there.start = 0;
    there.length = 16 * s;
    there.chord = *parseChord("Eb7sus4");
    p.existing = {there};
    p.play({51, 56, 61}, 2 * s, 14 * s);
    p.play({70}, 14 * s, s + s / 2);
    p.play({51, 56, 60, 67}, 16 * s, 12 * s);
    p.find();
    CHECK(p.names() == Names{"Ab/Eb"});
}

TEST_CASE("a chord broken under one the pedal holds is a new one where it rises from its bass")
{
    // Agreed 26 December 2026: Eb Ab C broken under Ab/C held by the pedal is Ab/Eb.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    p.pedal(0, 30 * s);
    p.play({60, 63, 68}, 8 * s, 3 * s);
    SECTION("rising from its bass")
    {
        p.play({63}, 16 * s, 8 * s);
        p.play({68}, 20 * s, 4 * s);
        p.play({72}, 24 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"Ab/C", "Ab/Eb"});
    }
    SECTION("a tune falling over it")
    {
        p.play({72}, 16 * s, 4 * s);
        p.play({69}, 20 * s, 4 * s);
        p.play({65}, 24 * s, 4 * s);
        p.find();
        CHECK(p.names() == Names{"Ab/C"});
    }
}

TEST_CASE("a seventh without its third is found only where nothing else is")
{
    // Agreed 26 December 2026.
    const auto ppqn = MODAL_ANY_PPQN();
    Playing p{ppqn};
    const auto s = p.s;
    p.voiced = false;
    SECTION("alone")
    {
        p.play({64, 71, 75}, 0, 8 * s);
        p.find();
        CHECK(p.names() == Names{"EMaj7(no3)"});
    }
    SECTION("struck again without its third, it's the chord held")
    {
        p.play({54, 59, 63, 70}, 0, 16 * s);
        p.play({54, 59, 70}, 8 * s, 8 * s);
        p.find();
        CHECK(p.names() == Names{"BMaj7/F#"});
    }
    SECTION("struck again without its third after it ends, it's still the last chord")
    {
        p.play({61, 64, 66, 68}, 0, 2 * s);
        p.play({61, 64, 66}, 4 * s, 2 * s);
        p.find();
        CHECK(p.names() == Names{"Dbmadd11"});
    }
    SECTION("after a note the pedal holds makes a chord with them")
    {
        // Bb D Eb with the pedal's F is Bbadd11, not EbMaj7(no3)/Bb.
        p.pedal(0, 16 * s);
        p.play({58, 62, 65}, 0, 2 * s);
        p.play({58, 62, 63}, 8 * s, 2 * s);
        p.find();
        CHECK(p.names() == Names{"Bb", "Bbadd11"});
    }
}
