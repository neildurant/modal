// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/armed_range.hpp>
#include <modal/core/song.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>

using namespace modal::core;

namespace
{

// Eight bars of 4/4 in three sections, A (bars 1-2), B (3-5) and C (6-8).
Song threeSections(Ppqn ppqn)
{
    Song song{ppqn};
    const Tick bar = ppqn.whole();
    song.renameSection(0, "A");
    song.splitSection(2 * bar, "B");
    song.splitSection(5 * bar, "C");
    return song;
}

std::optional<ArmedSpan> spanOf(const Song& song, const ArmedRange& range)
{
    return find(song, range).span;
}

} // namespace

TEST_CASE("A section keeps its id through edits, and a new or copied one has its own",
          "[song][armed]")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    auto song = threeSections(ppqn);
    const Tick bar = ppqn.whole();
    const auto id = [&](std::size_t i) { return song.sections()[i]->id(); };
    const auto a = id(0);
    const auto b = id(1);
    const auto c = id(2);
    CHECK(a != b);
    CHECK(b != c);

    const Song before = song;
    song.renameSection(1, "Verse");
    song.resizeSection(1, 2);
    CHECK(id(1) == b);
    CHECK(song.moveSection(1, 1) == 2);
    CHECK(id(2) == b);
    CHECK(id(1) == c);
    song = before; // as undo does
    CHECK(id(1) == b);

    // Bars inserted into B, at its start and in its middle, and removed from it.
    REQUIRE(song.insertBars(2 * bar, 1).done);
    CHECK(id(1) == b);
    REQUIRE(song.insertBars(4 * bar, 1).done);
    CHECK(id(1) == b);
    REQUIRE(song.removeBars(2 * bar, 1).done); // from its start, the rest staying B
    CHECK(id(1) == b);
    REQUIRE(song.removeBars(3 * bar, 1).done); // from its middle
    CHECK(id(1) == b);
    CHECK(song.sections().size() == 3);

    // Split off, the first part stays the section; copied in, a section is new.
    song.splitSection(3 * bar, "B2");
    CHECK(id(1) == b);
    CHECK(id(2) != b);
    const std::vector<std::shared_ptr<const Section>> copy{song.sections()[0]};
    song.insertSections(1, copy);
    CHECK(id(0) == a);
    CHECK(id(1) != a);

    // Joined, it's the first.
    song.joinSections(0);
    CHECK(id(0) == a);
}

TEST_CASE("An armed section follows its section, and is gone with it", "[song][armed]")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    auto song = threeSections(ppqn);
    const Tick bar = ppqn.whole();
    const auto range = ArmedRange::section(song, 1);
    CHECK(spanOf(song, range) == ArmedSpan{2 * bar, 5 * bar});

    song.resizeSection(0, 1); // A a bar longer, so B moves along
    CHECK(spanOf(song, range) == ArmedSpan{3 * bar, 6 * bar});
    song.renameSection(1, "Verse");
    song.resizeSection(1, -1);
    CHECK(spanOf(song, range) == ArmedSpan{3 * bar, 5 * bar});
    song.moveSection(1, -1);
    CHECK(spanOf(song, range) == ArmedSpan{0, 2 * bar});

    song.removeSections(0, 1);
    const auto found = find(song, range);
    CHECK_FALSE(found.span);
    CHECK(found.gone == "its section is gone");
}

TEST_CASE("Armed labels follow their labels, by section and name", "[song][armed]")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    auto song = threeSections(ppqn);
    const Tick bar = ppqn.whole();
    song.setLabel(bar, "in");                // in A
    song.setLabel(6 * bar + bar / 2, "out"); // in C
    const auto range = ArmedRange::labels(song, 0, 1);
    CHECK(spanOf(song, range) == ArmedSpan{bar, 6 * bar + bar / 2});

    song.resizeSection(1, 1); // B grows, so C and its label move along
    CHECK(spanOf(song, range) == ArmedSpan{bar, 7 * bar + bar / 2});

    // Moved within its section, a label is followed.
    song.removeLabel(bar);
    song.setLabel(bar / 2, "in");
    CHECK(spanOf(song, range) == ArmedSpan{bar / 2, 7 * bar + bar / 2});

    // Its end before its start.
    auto swapped = song;
    swapped.moveSection(2, -2);
    CHECK(find(swapped, range).gone == "out is no longer after in");

    song.removeLabel(7 * bar + bar / 2);
    CHECK(find(song, range).gone == "the label out is gone");
}

TEST_CASE("A label moved keeps its name, and the ranges between labels follow it", "[song][armed]")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    auto song = threeSections(ppqn);
    const Tick bar = ppqn.whole();
    song.setLabel(bar, "in");      // in A
    song.setLabel(6 * bar, "out"); // in C
    song.setLabel(7 * bar, "in");  // in C too
    song.loop = ArmedRange::labels(song, 0, 1);
    song.punch = ArmedRange::labels(song, 0, 1);

    SECTION("within its section")
    {
        const auto moved = moveLabel(song, 0, bar / 2);
        CHECK(moved.done);
        CHECK(moved.name == "in");
        CHECK(song.labels()[0].tick == bar / 2);
        CHECK(spanOf(song, *song.loop) == ArmedSpan{bar / 2, 6 * bar});
    }
    SECTION("into another section, numbered where it has one of that name, followed there")
    {
        // A's in, the loop's start, to bar 6 in C, beside C's own in.
        const auto moved = moveLabel(song, 0, 5 * bar + bar / 2);
        CHECK(moved.done);
        CHECK(moved.name == "in (2)");
        CHECK(spanOf(song, *song.loop) == ArmedSpan{5 * bar + bar / 2, 6 * bar});
        CHECK(spanOf(song, *song.punch) == ArmedSpan{5 * bar + bar / 2, 6 * bar});
        // The other in, C's, left as it was.
        CHECK(std::ranges::count(song.labels(), "in", &Label::name) == 1);
    }
    SECTION("refused onto another label, or crossing a range's ends, changing nothing")
    {
        const auto before = song;
        auto moved = moveLabel(song, 0, 7 * bar);
        CHECK_FALSE(moved.done);
        CHECK(moved.refused == "in is there already");
        moved = moveLabel(song, 0, 6 * bar + bar / 2);
        CHECK(moved.refused == "That would put the punch range's start after its end");
        moved = moveLabel(song, 1, bar / 2);
        CHECK(moved.refused == "That would put the punch range's end before its start");
        moved = moveLabel(song, 1, 6 * bar);
        CHECK(moved.refused == "out is here already");
        CHECK(song == before);
    }
    SECTION("a label no range is armed between moves past them")
    {
        const auto moved = moveLabel(song, 2, bar / 2);
        CHECK(moved.done);
        CHECK(moved.name == "in (2)");
        CHECK(spanOf(song, *song.loop) == ArmedSpan{bar, 6 * bar});
    }
}

TEST_CASE("An armed span of time stays in time, cut short at the song's end", "[song][armed]")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    auto song = threeSections(ppqn);
    const Tick bar = ppqn.whole();
    const auto range = ArmedRange::time(3 * bar, 7 * bar);
    CHECK(spanOf(song, range) == ArmedSpan{3 * bar, 7 * bar});
    song.insertBars(0, 1);
    CHECK(spanOf(song, range) == ArmedSpan{3 * bar, 7 * bar});
    song.removeSections(2, 1); // C goes: the song ends at bar 6
    CHECK(spanOf(song, range) == ArmedSpan{3 * bar, 6 * bar});
    song.removeSections(1, 1);
    CHECK(find(song, range).gone == "the song now ends before it");
}
