// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/ramp.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tempo_shaping.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <initializer_list>
#include <utility>
#include <vector>

using namespace modal::core;

namespace
{

Tempo bpm(double value)
{
    return Tempo::fromBpm(value);
}

using Kind = TempoScale::Kind;

// Eight bars of 4/4 in two sections of four, each at 100 BPM.
struct Fixture
{
    Ppqn ppqn = MODAL_ANY_PPQN();
    Tick q = ppqn.quarter();
    Tick bar = ppqn.whole();
    Song song{ppqn};

    Fixture()
    {
        song.updateTempo([](TempoMap& tempo) { tempo.set(0, bpm(100)); });
        REQUIRE(song.end() == 8 * bar);
        song.splitSection(4 * bar, "Second");
        REQUIRE(song.sections().size() == 2);
    }

    void add(Tick tick, double value, bool muted = false)
    {
        song.updateTempoChanges([&](std::vector<TempoChange>& changes)
                                { changes.push_back({tick, bpm(value), muted}); });
    }
    void ramp(Tick start, Tick end, double from, double to, bool muted = false)
    {
        REQUIRE(song.addTempoRamp({.start = start,
                                   .length = end - start,
                                   .from = bpm(from),
                                   .to = bpm(to),
                                   .muted = muted})
                    .done());
    }
    // The tempo changes beneath the ramps, muted ones too.
    std::vector<TempoChange> changes() const
    {
        std::vector<TempoChange> result;
        for (std::size_t i = 0; i < song.sections().size(); ++i)
        {
            for (auto change : song.sections()[i]->tempo())
            {
                change.tick += song.sectionStart(i);
                result.push_back(change);
            }
        }
        return result;
    }
    Tempo at(Tick tick) const { return song.tempo().tempoAt(tick); }
};

using Changes = std::vector<TempoChange>;

} // namespace

TEST_CASE("Scaling the tempo changes only the range, adding changes at its edges")
{
    Fixture f;
    f.add(f.bar + f.q, 80);
    CHECK(scaleTempo(f.song, f.bar, 2 * f.bar, {Kind::Percent, 50}).done());
    CHECK(f.changes() == Changes{{0, bpm(100)},
                                 {f.bar, bpm(50)},
                                 {f.bar + f.q, bpm(40)},
                                 {2 * f.bar, bpm(80)},
                                 {4 * f.bar, bpm(100)}});
    // Again, the edges being there already.
    CHECK(scaleTempo(f.song, f.bar, 2 * f.bar, {Kind::Offset, 10}).done());
    CHECK(f.changes() == Changes{{0, bpm(100)},
                                 {f.bar, bpm(60)},
                                 {f.bar + f.q, bpm(50)},
                                 {2 * f.bar, bpm(80)},
                                 {4 * f.bar, bpm(100)}});
}

TEST_CASE("Scaling whole sections needs no changes at their edges")
{
    Fixture f;
    CHECK(scaleTempo(f.song, 0, 4 * f.bar, {Kind::Offset, 4}).done());
    CHECK(f.changes() == Changes{{0, bpm(104)}, {4 * f.bar, bpm(100)}});
    CHECK(scaleTempo(f.song, 4 * f.bar, 8 * f.bar, {Kind::Offset, 4}).done());
    CHECK(f.changes() == Changes{{0, bpm(104)}, {4 * f.bar, bpm(104)}});
    CHECK(f.song.end() == 8 * f.bar);
}

TEST_CASE("A tempo scale is a percentage or a signed change in BPM")
{
    CHECK(parseTempoScale("95%") == TempoScale{Kind::Percent, 95});
    CHECK(parseTempoScale(" 102.5% ") == TempoScale{Kind::Percent, 102.5});
    CHECK(parseTempoScale("+4") == TempoScale{Kind::Offset, 4});
    CHECK(parseTempoScale("-2.5") == TempoScale{Kind::Offset, -2.5});
    for (const auto* text : {"", "95", "%", "+", "0%", "-5%", "+5%", "+-4", "4x", "+4x", "inf%"})
    {
        CAPTURE(text);
        CHECK_FALSE(parseTempoScale(text));
    }
    for (const auto* text : {"95%", "102.5%", "+4", "-2.5", "+0"})
        CHECK(parseTempoScale(text)->text() == text);
}

TEST_CASE("Scaling by nothing changes nothing")
{
    Fixture f;
    const auto before = f.song;
    CHECK(scaleTempo(f.song, f.bar, 2 * f.bar, {Kind::Percent, 100}).done());
    CHECK(scaleTempo(f.song, f.bar, 2 * f.bar, {Kind::Offset, 0}).done());
    CHECK(f.song == before);
}

TEST_CASE("Scaling the tempo scales the ends of a ramp in the range, and what's beneath it")
{
    Fixture f;
    f.add(f.bar + f.q, 120);          // hidden
    f.add(2 * f.bar + f.q, 60, true); // muted
    f.ramp(f.bar, 2 * f.bar - 1, 100, 80);
    CHECK(scaleTempo(f.song, f.bar, 3 * f.bar, {Kind::Percent, 50}).done());
    REQUIRE(f.song.tempoRamps().size() == 1);
    CHECK(f.song.tempoRamps()[0].from == bpm(50));
    CHECK(f.song.tempoRamps()[0].to == bpm(40));
    CHECK(f.changes() == Changes{{0, bpm(100)},
                                 {f.bar, bpm(50)}, // beneath the ramp, if it's taken away
                                 {f.bar + f.q, bpm(60)},
                                 {2 * f.bar + f.q, bpm(30), true},
                                 {3 * f.bar, bpm(80)},
                                 {4 * f.bar, bpm(100)}});
    CHECK(f.at(f.bar - 1) == bpm(100));
    CHECK(f.at(3 * f.bar - 1) == bpm(40));
    CHECK(f.at(3 * f.bar) == bpm(80));
}

TEST_CASE("Scaling the tempo beside a ramp ending on the range's edge keeps the ramp whole")
{
    Fixture f;
    f.ramp(f.bar, 2 * f.bar, 100, 80);
    // After it: the change goes just past the ramp's last tick, where it isn't hidden.
    auto after = f.song;
    CHECK(scaleTempo(after, 2 * f.bar, 3 * f.bar, {Kind::Percent, 50}).done());
    CHECK(after.tempoRamps()[0].to == bpm(80));
    CHECK(after.tempo().tempoAt(2 * f.bar + 1) == bpm(40));
    CHECK(after.tempo().tempoAt(3 * f.bar) == bpm(80));
    // Over it.
    CHECK(scaleTempo(f.song, f.bar, 2 * f.bar, {Kind::Percent, 50}).done());
    CHECK(f.song.tempoRamps()[0].to == bpm(40));
    CHECK(f.at(2 * f.bar + 1) == bpm(80));
}

TEST_CASE("Scaling the tempo is refused for part of a ramp, or a tempo out of range")
{
    Fixture f;
    f.ramp(f.bar, 3 * f.bar - 1, 100, 80);
    const auto before = f.song;
    for (const auto& [from, to] : {std::pair{Tick{0}, 2 * f.bar}, std::pair{2 * f.bar, 4 * f.bar},
                                   std::pair{f.bar + f.q, 2 * f.bar}})
    {
        const auto result = scaleTempo(f.song, from, to, {Kind::Percent, 50});
        CHECK(result.refusal == TempoScaleRefusal::PartOfRamp);
        CHECK(result.ramp == 0);
    }
    auto result = scaleTempo(f.song, 0, 4 * f.bar, {Kind::Offset, -90});
    CHECK(result.refusal == TempoScaleRefusal::OutOfRange);
    CHECK(result.tempo == bpm(80));
    result = scaleTempo(f.song, 4 * f.bar, 5 * f.bar, {Kind::Percent, 1001});
    CHECK(result.refusal == TempoScaleRefusal::OutOfRange);
    CHECK(result.tempo == bpm(100));
    CHECK(f.song == before);
    // The very ends of the range are taken.
    CHECK(scaleTempo(f.song, 4 * f.bar, 5 * f.bar, {Kind::Percent, 1000}).done());
    CHECK(f.at(4 * f.bar) == bpm(1000));
}

TEST_CASE("Thinning the tempo keeps each run's first and last changes and those far enough apart")
{
    Fixture f;
    const auto e = f.q / 8;
    for (int i = 0; i <= 8; ++i)
        f.add(f.bar + i * e, 100 - i);
    f.add(3 * f.bar, 91.5); // a run of its own
    auto spaced = f.song;
    CHECK(thinTempo(spaced, 0, 4 * f.bar, f.q / 2, 0, f.q) == 6);
    CHECK(spaced.tempo().tempoAt(f.bar + 4 * e) == bpm(96));
    CHECK(spaced.tempo().tempoAt(f.bar + 8 * e - 1) == bpm(96));
    CHECK(spaced.tempo().tempoAt(f.bar + 8 * e) == bpm(92));
    CHECK(spaced.tempo().tempoAt(3 * f.bar) == bpm(91.5));
    // By how far it changes.
    CHECK(thinTempo(f.song, 0, 4 * f.bar, 0, 3, f.q) == 5);
    CHECK(f.changes() == Changes{{0, bpm(100)},
                                 {f.bar, bpm(100)},
                                 {f.bar + 3 * e, bpm(97)},
                                 {f.bar + 6 * e, bpm(94)},
                                 {f.bar + 8 * e, bpm(92)},
                                 {3 * f.bar, bpm(91.5)},
                                 {4 * f.bar, bpm(100)}});
}

TEST_CASE("Thinning the tempo leaves ramps, muted changes, sections' own and those outside alone")
{
    Fixture f;
    const auto e = f.q / 8;
    f.ramp(f.bar, 2 * f.bar - 1, 100, 80);
    f.add(f.bar + e, 70); // hidden
    for (int i = 0; i < 4; ++i)
        f.add(2 * f.bar + i * e, 70 + i, true);
    for (int i = 1; i < 4; ++i)
    {
        f.add(4 * f.bar - i * e, 90 + i);
        f.add(4 * f.bar + i * e, 90 + i);
    }
    const auto before = f.song;
    CHECK(thinTempo(f.song, 0, 4 * f.bar - 3 * e, f.q, 0, f.q) == 0);
    CHECK(f.song == before);
    CHECK(thinTempo(f.song, 0, 8 * f.bar, f.q, 0, f.q) == 3);
    CHECK(f.at(4 * f.bar) == bpm(100));
    CHECK(f.at(4 * f.bar - 1) == bpm(91));
    CHECK(f.song.tempoRamps().size() == 1);
}

TEST_CASE("Removing repeated tempos keeps every tempo as it plays")
{
    Fixture f;
    f.add(f.bar, 100);
    f.add(f.bar + f.q, 100);
    f.add(2 * f.bar, 90);
    f.add(3 * f.bar, 90);
    f.add(5 * f.bar, 100);
    CHECK(removeRepeatedTempo(f.song, 0, 4 * f.bar) == 3);
    CHECK(f.changes() == Changes{{0, bpm(100)},
                                 {2 * f.bar, bpm(90)},
                                 {4 * f.bar, bpm(100)},
                                 {5 * f.bar, bpm(100)}}); // outside the range
    CHECK(removeRepeatedTempo(f.song, 0, 4 * f.bar) == 0);
}

TEST_CASE("Removing repeated tempos keeps one after a ramp or a muted change")
{
    const bool muted = GENERATE(false, true);
    Fixture f;
    f.ramp(f.bar, 2 * f.bar - 1, 100, 100, muted);
    f.add(2 * f.bar, 100);
    f.add(4 * f.bar + f.q, 80, true);
    f.add(5 * f.bar, 100);
    f.add(6 * f.bar, 100); // repeats the one kept
    const auto before = f.changes().size();
    CHECK(removeRepeatedTempo(f.song, 0, 8 * f.bar) == 1);
    CHECK(f.changes().size() == before - 1);
    CHECK(f.changes().back() == TempoChange{5 * f.bar, bpm(100)});
}
