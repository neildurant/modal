// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/smf_builder.hpp"

#include <modal/core/scale.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace modal::core;
using modal::test::makeSmf;
using modal::test::SmfTrack;

namespace
{

Key key(std::string_view text)
{
    const auto parsed = parseKey(text, builtInScales());
    REQUIRE(parsed);
    return *parsed;
}

Key hijaz()
{
    return {2, "D", {"hijaz", {0, 1, 4, 5, 7, 8, 10}, "freygish"}};
}

// The key in effect, as text.
std::string at(const Song& song, Tick tick)
{
    const auto* found = song.keyAt(tick);
    return found ? found->text() : "none";
}

// Sections A, B and C of four bars of 4/4.
Song threeSections(Ppqn ppqn)
{
    Song song{ppqn};
    song.renameSection(0, "A");
    song.resizeSection(0, -4);
    song.insertEmptySection(1, "B", 4);
    song.insertEmptySection(2, "C", 4);
    return song;
}

} // namespace

TEST_CASE("a key is set to the next key change or the section's end, and in no other section")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const Tick bar = ppqn.whole();
    auto song = threeSections(ppqn);
    CHECK(song.keys().empty());

    song.setKey(2 * bar, key("D minor"));
    CHECK(at(song, 2 * bar - 1) == "none");
    CHECK(at(song, 2 * bar) == "D minor");
    CHECK(at(song, 4 * bar) == "none");
    CHECK(at(song, 8 * bar) == "none");
    CHECK(at(song, 12 * bar) == "none"); // past the end

    song.setKey(0, key("G major"));
    CHECK(at(song, 0) == "G major");
    CHECK(at(song, 2 * bar) == "D minor");
    song.setKey(bar, std::nullopt);
    CHECK(at(song, bar) == "none");
    CHECK(at(song, 2 * bar) == "D minor");
}

TEST_CASE("a section keeps its key, or its having none, wherever it's moved")
{
    const Tick bar = kPpqn.whole();
    auto song = threeSections(kPpqn);
    song.setKey(0, 4 * bar, key("D minor"));
    song.setKey(8 * bar, 12 * bar, key("F major"));
    REQUIRE(song.keys().size() == 3); // B's having none among them
    CHECK_FALSE(song.keys()[1].key);

    song.moveSection(0, 2); // B C A
    CHECK(at(song, 0) == "none");
    CHECK(at(song, 4 * bar) == "F major");
    CHECK(at(song, 8 * bar) == "D minor");
    song.moveSection(0, 1); // C B A
    CHECK(at(song, 0) == "F major");
    CHECK(at(song, 4 * bar) == "none");
}

TEST_CASE("setting a key over a span puts back the key there before at its end")
{
    const Tick bar = kPpqn.whole();
    auto song = threeSections(kPpqn);
    song.setKey(0, 12 * bar, key("C major"));
    song.setKey(6 * bar, key("G major"));
    REQUIRE(song.setKey(2 * bar, 7 * bar, key("D major")));
    CHECK(at(song, 2 * bar - 1) == "C major");
    CHECK(at(song, 2 * bar) == "D major");
    CHECK(at(song, 6 * bar) == "D major");
    CHECK(at(song, 7 * bar) == "G major");
    CHECK(at(song, 8 * bar) == "C major");

    const auto before = song;
    CHECK_FALSE(song.setKey(bar, bar, key("E major")));
    CHECK_FALSE(song.setKey(bar, 13 * bar, key("E major")));
    CHECK(song == before);
}

TEST_CASE("removing a key change lets the key before it in its section go on")
{
    const Tick bar = kPpqn.whole();
    auto song = threeSections(kPpqn);
    song.setKey(0, 12 * bar, key("C major"));
    song.setKey(2 * bar, key("G major"));
    CHECK_FALSE(song.removeKey(bar));
    REQUIRE(song.removeKey(2 * bar));
    CHECK(at(song, 2 * bar) == "C major");
    REQUIRE(song.removeKey(4 * bar)); // B's own, so it has none rather than A's
    CHECK(at(song, 4 * bar) == "none");
    CHECK(at(song, 8 * bar) == "C major");
}

TEST_CASE("keys stay where they were as sections are split, joined, resized and added")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const Tick bar = ppqn.whole();
    auto song = threeSections(ppqn);
    song.setKey(0, 4 * bar, key("C major"));
    song.setKey(3 * bar, 4 * bar, key("G major"));
    const auto before = song;

    SECTION("split and joined")
    {
        REQUIRE(song.splitSection(2 * bar, "A2"));
        REQUIRE(song.sections()[1]->keys().size() == 2);
        CHECK(at(song, 2 * bar) == "C major");
        CHECK(at(song, 3 * bar) == "G major");
        REQUIRE(song.joinSections(0));
        CHECK(song == before);
    }
    SECTION("split at a change")
    {
        REQUIRE(song.splitSection(3 * bar, "A2"));
        CHECK(song.sections()[0]->keys().size() == 1);
        REQUIRE(song.sections()[1]->keys().size() == 1);
        CHECK(at(song, 3 * bar) == "G major");
    }
    SECTION("joined with a section in no key")
    {
        REQUIRE(song.joinSections(0));
        CHECK(at(song, 4 * bar - 1) == "G major");
        CHECK(at(song, 4 * bar) == "none");
        CHECK(song.sections()[0]->keys().size() == 3);
    }
    SECTION("shortened")
    {
        REQUIRE(song.resizeSection(0, -1));
        CHECK(song.sections()[0]->keys().size() == 1);
        REQUIRE(song.resizeSection(0, 1));
        CHECK(at(song, 3 * bar) == "C major");
    }
    SECTION("an empty section added is in no key")
    {
        song.insertEmptySection(1, "New", 2);
        CHECK(at(song, 4 * bar - 1) == "G major");
        CHECK(at(song, 4 * bar) == "none");
        song.insertEmptySection(0, "First", 2);
        CHECK(at(song, 0) == "none");
        CHECK(at(song, 2 * bar) == "C major");
    }
    SECTION("bars inserted and removed")
    {
        REQUIRE(song.insertBars(bar, 2).done);
        CHECK(at(song, 2 * bar) == "C major");
        CHECK(at(song, 5 * bar) == "G major");
        CHECK(at(song, 6 * bar) == "none");
        REQUIRE(song.removeBars(bar, 2).done);
        CHECK(song == before);
        REQUIRE(song.removeBars(0, 3).done);
        CHECK(at(song, 0) == "G major");
        CHECK(at(song, bar) == "none");
    }
}

TEST_CASE("a song's end is fitted after its last key change")
{
    const Tick bar = kPpqn.whole();
    Song song;
    song.setKey(9 * bar, key("E minor"));
    CHECK(song.end() == 10 * bar);
    song.setKey(2 * bar, key("C major"));
    song.removeKey(9 * bar);
    song.fitToContent();
    CHECK(song.end() == 3 * bar);
}

TEST_CASE("keys are saved with the song, with the degrees of a scale that isn't built in")
{
    const Tick bar = kPpqn.whole();
    auto song = threeSections(kPpqn);
    song.setKey(0, 4 * bar, key("Eb lydian"));
    song.setKey(bar, 2 * bar, std::nullopt);
    song.setKey(8 * bar, hijaz());
    // Built in by name, but not by its notes.
    song.setKey(10 * bar, Key{4, "E", {"dorian", {0, 1, 4}}});

    const auto text = writeSong(song);
    CHECK(text.find("  key 1:1:0 Eb lydian\n") != std::string::npos);
    CHECK(text.find("  key 2:1:0 none\n") != std::string::npos);
    CHECK(text.find("  key 1:1:0 D \"hijaz\" degrees=\"1 b2 3 4 5 b6 b7\"\n") != std::string::npos);
    CHECK(text.find("  key 3:1:0 E \"dorian\" degrees=\"1 b2 3\"\n") != std::string::npos);
    const auto read = readSong(text);
    INFO(read.error);
    REQUIRE(read.song);
    CHECK(*read.song == song);
    CHECK(writeSong(*read.song) == text);
}

TEST_CASE("a song file's key lines say what's wrong with them")
{
    const auto error = [](const std::string& lines)
    {
        auto text = writeSong(Song{});
        const auto tempo = text.find("  tempo 1:1:0");
        REQUIRE(tempo != std::string::npos);
        text.insert(text.find('\n', tempo) + 1, lines);
        return readSong(text).error;
    };
    CHECK(error("  key 1:1:0 C major\n").empty());
    CHECK(error("  key 1:1:0 H major\n").find("unknown key") != std::string::npos);
    CHECK(error("  key 1:1:0 C nonsense\n").find("unknown key") != std::string::npos);
    CHECK(error("  key 1:1:0 C\n").find("a key line is") != std::string::npos);
    CHECK(error("  key 1:1:0 C \"x\" degrees=\"2 3\"\n").find("start at 1") != std::string::npos);
    CHECK(error("  key 1:1:0 C \"x\" notes=\"1 3\"\n").find("unknown key setting") !=
          std::string::npos);
    CHECK(error("  key 9:1:0 C major\n").find("past the end") != std::string::npos);
    CHECK(error("  key 1:1:0 C major\n  key 1:1:0 D major\n").find("already a key") !=
          std::string::npos);
}

TEST_CASE("a key's signature has its sharps or flats, as a major or a minor key")
{
    const auto signature = [](std::string_view text) { return keySignature(key(text)); };
    CHECK(signature("C major") == KeySignature{0, false});
    CHECK(signature("E major") == KeySignature{4, false});
    CHECK(signature("Cb major") == KeySignature{-7, false});
    CHECK(signature("Bb minor") == KeySignature{-5, true});
    CHECK(signature("D dorian") == KeySignature{0, true});
    CHECK(signature("F lydian") == KeySignature{0, false});
    CHECK(signature("B locrian") == KeySignature{0, true});
    CHECK(signature("A harmonic-minor") == KeySignature{0, true});
    CHECK(signature("G# major") == KeySignature{-4, false}); // as Ab
    CHECK_FALSE(signature("C whole-tone"));
    CHECK_FALSE(keySignature(hijaz()));
    CHECK_FALSE(keyOf({8, false}));
    for (int sharps = -7; sharps <= 7; ++sharps)
    {
        for (const bool minor : {false, true})
        {
            const auto found = keyOf({sharps, minor});
            REQUIRE(found);
            CHECK(keySignature(*found) == KeySignature{sharps, minor});
        }
    }
    CHECK(keyOf({-3, true})->text() == "C minor");
    CHECK(keyOf({6, false})->text() == "F# major");
}

TEST_CASE("key signatures are read from a MIDI file, the first track's where they differ")
{
    SmfTrack conductor;
    conductor.meta(0, 0x59, {0xFD, 1}).meta(4 * 96, 0x59, {2, 0}).end();
    SmfTrack clarinet;
    clarinet.meta(0, 0x59, {0xFF, 1})
        .meta(0, 0x59, {9, 0})
        .event(0, {0x90, 60, 100})
        .event(96, {0x80, 60, 0})
        .end();
    const auto result = importSmf(makeSmf(1, 96, {conductor, clarinet}));
    REQUIRE(result.song);
    CHECK(at(*result.song, 0) == "C minor");
    CHECK(at(*result.song, kPpqn.whole()) == "D major");
    CHECK(result.song->keys().size() == 2);
    REQUIRE(result.warnings.size() == 1);
    CHECK(result.warnings[0].find("invalid key signature") != std::string::npos);
}

TEST_CASE("a MIDI file's lone C major at the start is left out as no key chosen")
{
    // Decided 26 December 2026: many programs write it when no key was chosen.
    const auto imported = [](std::vector<std::pair<std::uint32_t, std::uint8_t>> signatures)
    {
        SmfTrack conductor;
        for (const auto& [tick, sharps] : signatures)
            conductor.meta(tick, 0x59, {sharps, 0});
        conductor.end();
        SmfTrack piano;
        piano.meta(0, 0x59, {0, 0}).event(0, {0x90, 60, 100}).event(96, {0x80, 60, 0}).end();
        const auto result = importSmf(makeSmf(1, 96, {conductor, piano}));
        REQUIRE(result.song);
        return result.song->keys().size();
    };
    CHECK(imported({{0, 0}}) == 0);              // on both tracks
    CHECK(imported({{0, 0}, {4 * 96, 2}}) == 2); // changed later: chosen
    CHECK(imported({{0, 0xFD}}) == 1);           // the first track's, three flats
}

TEST_CASE("keys are written to a MIDI file as signatures, those without one left out")
{
    const Tick bar = kPpqn.whole();
    auto song = threeSections(kPpqn);
    song.setKey(0, 12 * bar, key("Eb major")); // in every section, written once
    song.setKey(10 * bar, key("D dorian"));
    song.setKey(11 * bar, key("C whole-tone"));
    const auto result = exportSmf(song);
    REQUIRE(result.error.empty());
    REQUIRE(result.warnings.size() == 1);
    CHECK(result.warnings[0] == "left out 1 key(s) whose scale has no key signature");
    const auto back = importSmf(result.bytes);
    REQUIRE(back.song);
    REQUIRE(back.song->keys().size() == 2);
    CHECK(at(*back.song, 0) == "Eb major");
    CHECK(at(*back.song, 10 * bar) == "A minor");
}

TEST_CASE("a key moved keeps its scale and takes the name with fewer sharps or flats")
{
    const auto moved = [](std::string_view from, int by)
    { return transposedKey(key(from), by).text(); };
    CHECK(moved("C major", 2) == "D major");
    CHECK(moved("C major", 1) == "Db major");
    CHECK(moved("D minor", -1) == "C# minor");
    CHECK(moved("G dorian", 1) == "G# dorian");
    CHECK(moved("F major", 1) == "F# major"); // six sharps or six flats
    CHECK(moved("G major", -1) == "Gb major");
    CHECK(moved("C major", -13) == "B major");
    CHECK(moved("C# major", 12) == "C# major");
    CHECK(transposedKey(key("C major"), 3).tonic == 3);
    const auto own = transposedKey(hijaz(), 2);
    CHECK(own.text() == "E hijaz");
    CHECK(own.scale == hijaz().scale);
}

TEST_CASE("the keys in a span are moved, each by itself, those around it staying")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const Tick bar = ppqn.whole();
    auto song = threeSections(ppqn);
    CHECK_FALSE(song.transposeKeys(0, 12 * bar, 2)); // none yet
    song.setKey(0, 6 * bar, key("C major"));         // A, and half of B
    song.setKey(2 * bar, 4 * bar, key("G major"));
    const auto before = song;

    CHECK(song.transposeKeys(bar, 5 * bar, 2));
    CHECK(at(song, 0) == "C major");
    CHECK(at(song, bar) == "D major");
    CHECK(at(song, 2 * bar) == "A major");
    CHECK(at(song, 4 * bar) == "D major");
    CHECK(at(song, 5 * bar) == "C major");
    CHECK(at(song, 6 * bar) == "none");
    CHECK(at(song, 8 * bar) == "none");
    CHECK(song.transposeKeys(bar, 5 * bar, -2));
    CHECK(song == before);

    CHECK_FALSE(song.transposeKeys(bar, bar, 2));
    CHECK_FALSE(song.transposeKeys(8 * bar, 12 * bar, 2));
    CHECK_FALSE(song.transposeKeys(0, 13 * bar, 2));
}
