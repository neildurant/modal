// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chords.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <optional>
#include <string>
#include <string_view>

using namespace modal::core;

namespace
{

Chord chord(std::string_view text)
{
    const auto parsed = parseChord(text);
    REQUIRE(parsed);
    return *parsed;
}

// The chord in effect, as text.
std::string at(const Song& song, Tick tick)
{
    const auto* found = song.chordAt(tick);
    return found ? chordText(*found, nullptr) : "none";
}

// The chords written, with their bars: "1 C, 3 Em9".
std::string written(const Song& song)
{
    std::string text;
    for (const auto& change : song.chords())
    {
        text += (text.empty() ? "" : ", ") +
                std::to_string(song.meter().toBarBeatTick(change.tick).bar) + " " +
                (change.chord ? writtenChord(*change.chord) : "N.C.");
    }
    return text;
}

// Sections A, B and C of four bars of 4/4, with C and Em9 in A and an N.C. in C.
Song withChords(Ppqn ppqn)
{
    const Tick bar = ppqn.whole();
    Song song{ppqn};
    song.renameSection(0, "A");
    song.resizeSection(0, -4);
    song.insertEmptySection(1, "B", 4);
    song.insertEmptySection(2, "C", 4);
    song.setChord(2 * bar, chord("Em9"));
    song.setChord(0, chord("C"));
    song.setChord(8 * bar, std::nullopt);
    return song;
}

} // namespace

TEST_CASE("a chord lasts to the next or its section's end")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const Tick bar = ppqn.whole();
    auto song = withChords(ppqn);
    CHECK(written(song) == "1 C, 3 Em9, 9 N.C.");
    CHECK(at(song, 2 * bar - 1) == "C");
    CHECK(at(song, 2 * bar) == "Em9");
    CHECK(at(song, 4 * bar - 1) == "Em9");
    CHECK(at(song, 4 * bar) == "none");
    CHECK(at(song, 8 * bar) == "none");
    CHECK(at(song, 12 * bar) == "none"); // past the end
    song.setChord(2 * bar, chord("G/B"));
    CHECK(written(song) == "1 C, 3 G/B, 9 N.C.");
    CHECK(song.removeChord(2 * bar));
    CHECK_FALSE(song.removeChord(2 * bar));
    CHECK(at(song, 2 * bar) == "C");
    song.setChord(13 * bar, chord("F"));
    CHECK(song.end() == 14 * bar);
}

TEST_CASE("chords go with their section, and stay where they were as it's split and joined")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const Tick bar = ppqn.whole();
    auto song = withChords(ppqn);
    const auto before = song;

    SECTION("split and joined")
    {
        REQUIRE(song.splitSection(bar, "A2"));
        CHECK(written(song) == "1 C, 2 C, 3 Em9, 9 N.C.");
        REQUIRE(song.joinSections(0));
        CHECK(song == before);
    }
    SECTION("split at a chord")
    {
        REQUIRE(song.splitSection(2 * bar, "A2"));
        CHECK(written(song) == written(before));
    }
    SECTION("split before any chord")
    {
        REQUIRE(song.splitSection(6 * bar, "B2"));
        CHECK(written(song) == written(before));
    }
    SECTION("joined with a section that has none, where it stops")
    {
        REQUIRE(song.joinSections(0));
        CHECK(written(song) == "1 C, 3 Em9, 5 N.C., 9 N.C.");
        REQUIRE(song.joinSections(0)); // N.C. already
        CHECK(written(song) == "1 C, 3 Em9, 5 N.C.");
    }
    SECTION("shortened")
    {
        REQUIRE(song.resizeSection(0, -2));
        REQUIRE(song.resizeSection(0, 2));
        CHECK(at(song, 3 * bar) == "C");
    }
    SECTION("bars inserted go on with the chord before")
    {
        REQUIRE(song.insertBars(2 * bar, 2).done);
        CHECK(written(song) == "1 C, 5 Em9, 11 N.C.");
        REQUIRE(song.removeBars(2 * bar, 2).done);
        CHECK(song == before);
        REQUIRE(song.insertBars(0, 1).done); // nothing before
        CHECK(written(song) == "2 C, 4 Em9, 10 N.C.");
    }
    SECTION("bars removed")
    {
        REQUIRE(song.removeBars(bar, 2).done);
        CHECK(written(song) == "1 C, 2 Em9, 7 N.C.");
    }
}

TEST_CASE("a song's end is fitted after its last chord")
{
    const Tick bar = kPpqn.whole();
    Song song;
    song.setChord(9 * bar, chord("E7"));
    song.setChord(2 * bar, chord("Am"));
    song.removeChord(9 * bar);
    song.fitToContent();
    CHECK(song.end() == 3 * bar);
}

TEST_CASE("chords are saved with the song, by their notes where no name means them")
{
    const Tick bar = kPpqn.whole();
    auto song = withChords(kPpqn);
    song.setChord(5 * bar, chord("C(1 3 4)/E"));
    song.setChord(6 * bar, chord("F#m7b5"));
    const auto text = writeSong(song);
    CHECK(text.find("  chord 1:1:0 C\n") != std::string::npos);
    CHECK(text.find("  chord 3:1:0 Em9\n") != std::string::npos);
    CHECK(text.find("  chord 2:1:0 \"C(1 3 4)/E\"\n") != std::string::npos);
    CHECK(text.find("  chord 3:1:0 F#m7b5\n") != std::string::npos);
    CHECK(text.find("  chord 1:1:0 N.C.\n") != std::string::npos);
    const auto read = readSong(text);
    INFO(read.error);
    REQUIRE(read.song);
    CHECK(*read.song == song);
    CHECK(writeSong(*read.song) == text);
}

TEST_CASE("a song file's chord lines say what's wrong with them")
{
    const auto error = [](const std::string& lines)
    {
        auto text = writeSong(Song{});
        const auto tempo = text.find("  tempo 1:1:0");
        REQUIRE(tempo != std::string::npos);
        text.insert(text.find('\n', tempo) + 1, lines);
        return readSong(text).error;
    };
    CHECK(error("  chord 1:1:0 Em9\n").empty());
    CHECK(error("  chord 1:1:0 H7\n").find("unknown chord") != std::string::npos);
    CHECK(error("  chord 1:1:0\n").find("a chord line is") != std::string::npos);
    CHECK(error("  chord 9:1:0 C\n").find("past the end") != std::string::npos);
    CHECK(error("  chord 1:1:0 C\n  chord 1:1:0 D\n").find("already a chord") != std::string::npos);
}
