// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/chord_scoring.hpp>
#include <modal/core/song.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <vector>

using namespace modal::core;

namespace
{

// A note as its pitch, start and length in beats, and velocity.
struct Played
{
    int pitch;
    double start;
    double length;
    int velocity = 90;
};

struct Scored
{
    Ppqn ppqn;
    Song song;
    TrackId id;

    Scored(Ppqn p, std::initializer_list<Played> notes)
        : ppqn{p}
        , song{p}
        , id{song.addTrack("Piano")}
    {
        const auto beats = [&](double count)
        { return static_cast<Tick>(count * static_cast<double>(ppqn.quarter())); };
        song.updateEvents(
            id,
            [&](EventList& events)
            {
                for (const auto& note : notes)
                    events.insert({beats(note.start), Note{static_cast<std::uint8_t>(note.pitch),
                                                           static_cast<std::uint8_t>(note.velocity),
                                                           beats(note.length)}});
            });
    }

    // The chords found, as "beat name", counting beats from 0.
    std::vector<std::string> chords() const
    {
        std::vector<std::string> result;
        for (const auto& chord : scoreTrackChords(song, id).chords)
            result.push_back(std::to_string(chord.start * 2 / ppqn.quarter() / 2.0).substr(0, 3) +
                             " " + chordText(chord.chord, nullptr));
        return result;
    }
};

} // namespace

TEST_CASE("chords found by scoring name a held triad and its inversion")
{
    const auto ppqn = MODAL_ANY_PPQN();
    CHECK(Scored(ppqn, {{60, 0, 4}, {64, 0, 4}, {67, 0, 4}}).chords() ==
          std::vector<std::string>{"0.0 C"});
    CHECK(Scored(ppqn, {{64, 0, 4}, {67, 0, 4}, {72, 0, 4}}).chords() ==
          std::vector<std::string>{"0.0 C/E"});
    CHECK(Scored(ppqn, {{57, 0, 4}, {60, 0, 4}, {64, 0, 4}, {67, 0, 4}}).chords() ==
          std::vector<std::string>{"0.0 Am7"});
}

TEST_CASE("chords found by scoring hold through a passing note and a tune over them")
{
    const auto ppqn = MODAL_ANY_PPQN();
    // A D passing between the beats.
    CHECK(Scored(ppqn, {{48, 0, 4}, {64, 0, 4}, {67, 0, 4}, {62, 1.5, 0.5}}).chords() ==
          std::vector<std::string>{"0.0 C"});
    // A tune stepping over the held chord.
    CHECK(
        Scored(ppqn,
               {{48, 0, 4}, {64, 0, 4}, {67, 0, 4}, {76, 0, 1}, {77, 1, 1}, {79, 2, 1}, {81, 3, 1}})
            .chords() == std::vector<std::string>{"0.0 C"});
}

TEST_CASE("chords found by scoring change at the bar line and leave out a single line and silence")
{
    const auto ppqn = MODAL_ANY_PPQN();
    CHECK(Scored(ppqn, {{60, 0, 4}, {64, 0, 4}, {67, 0, 4}, {53, 4, 4}, {57, 4, 4}, {60, 4, 4}})
              .chords() == std::vector<std::string>{"0.0 C", "4.0 F"});
    // A line of single notes is no chord.
    CHECK(Scored(ppqn, {{60, 0, 1}, {62, 1, 1}, {64, 1, 1}, {65, 3, 1}}).chords().empty());
    // The chord ends where its notes do.
    const Scored rest(ppqn, {{60, 0, 2}, {64, 0, 2}, {67, 0, 2}, {72, 3.5, 0.5}});
    const auto found = scoreTrackChords(rest.song, rest.id).chords;
    REQUIRE(found.size() == 1);
    CHECK(found[0].end == 2 * ppqn.quarter());
}

TEST_CASE("chords found by scoring say how each half beat was scored")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Scored passing(ppqn, {{48, 0, 4}, {64, 0, 4}, {67, 0, 4}, {62, 1.5, 0.5}});
    const auto scored = scoreTrackChords(passing.song, passing.id);
    REQUIRE(scored.slices.size() == 8);
    // Where the D passes, the C carries on though it isn't the best there alone.
    const auto& slice = scored.slices[3];
    REQUIRE(slice.taken);
    CHECK(chordText(*slice.taken, nullptr) == "C");
    CHECK_FALSE(slice.changed);
    REQUIRE(slice.best.size() == 4);
    CHECK(slice.best[0].total >= slice.best[1].total);
    CHECK(slice.best[0].total == slice.best[0].present + slice.best[0].extra +
                                     slice.best[0].missing + slice.best[0].bass +
                                     slice.best[0].simpler);
}

TEST_CASE("the weights chords are scored by are read from text for trying them")
{
    const auto read = chordScoringFrom("tune=0.25,changeOnBar=0.1");
    REQUIRE(read);
    CHECK(read->tune == 0.25);
    CHECK(read->changeOnBar == 0.1);
    CHECK(read->extra == ChordScoring{}.extra);
    CHECK(chordScoringFrom("")->tune == ChordScoring{}.tune);
    CHECK_FALSE(chordScoringFrom("loudness=1"));
    CHECK_FALSE(chordScoringFrom("tune=a"));
    CHECK_FALSE(chordScoringFrom("tune"));
}
