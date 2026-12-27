// SPDX-License-Identifier: GPL-3.0-or-later

// The key each section's notes suggest, by which chords are spelled where the song sets none.

#include "support/ppqn.hpp"

#include <modal/core/chords.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/song.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

using namespace modal::core;

namespace
{

// A track playing a scale's notes up twice, a beat each, from a bar.
void playIn(Song& song, TrackId id, std::initializer_list<int> scale, Tick fromBar)
{
    const auto q = song.ppqn().quarter();
    song.updateEvents(id,
                      [&](EventList& events)
                      {
                          Tick at = fromBar * 4 * q;
                          for (int repeat = 0; repeat < 2; ++repeat)
                          {
                              for (const int pitch : scale)
                              {
                                  events.insert(
                                      {at, Note{static_cast<std::uint8_t>(pitch), 80, q}});
                                  at += q;
                              }
                          }
                      });
}

std::string spelled(std::string_view chord, const Key* key)
{
    return chordText(parseChord(chord).value(), key);
}

} // namespace

TEST_CASE("chords are spelled by the key each section's notes suggest where none is set")
{
    // Agreed 26 December 2026.
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Song song{ppqn};
    const auto bar = 4 * ppqn.quarter();
    const auto id = song.addTrack("Keys");
    playIn(song, id, {64, 66, 68, 69, 71, 73, 75, 76}, 0); // E major
    playIn(song, id, {61, 63, 65, 66, 68, 70, 72, 73}, 4); // Db major
    REQUIRE(song.splitSection(4 * bar, "B"));
    SectionKeys keys;
    const auto* first = chordSpellingKey(song, id, 0, keys.at(song, 0));
    const auto* second = chordSpellingKey(song, id, 5 * bar, keys.at(song, 5 * bar));
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK(spelled("Dbm", first) == "C#m");
    CHECK(spelled("Abm", first) == "G#m");
    CHECK(spelled("F#", second) == "Gb");
    CHECK(spelled("DbMaj7", second) == "DbMaj7");
    SECTION("a key the song sets comes first")
    {
        song.setKey(0, parseKey("Db major", builtInScales()));
        CHECK(spelled("Dbm", chordSpellingKey(song, id, 0, keys.at(song, 0))) == "Dbm");
    }
    SECTION("found again when the notes change")
    {
        song.updateEvents(id,
                          [](EventList& events)
                          {
                              while (!events.empty())
                              {
                                  events.erase(events.size() - 1);
                              }
                          });
        playIn(song, id, {61, 63, 65, 66, 68, 70, 72, 73}, 0);
        CHECK(spelled("F#", chordSpellingKey(song, id, 0, keys.at(song, 0))) == "Gb");
    }
    SECTION("none on a percussion track, nor with too few notes to tell")
    {
        const auto drums = song.addTrack("Drums");
        song.updateTrack(drums, [](Track& track) { track.percussion = true; });
        CHECK(chordSpellingKey(song, drums, 0, keys.at(song, 0)) == nullptr);
        Song sparse{ppqn};
        const auto few = sparse.addTrack("Few");
        playIn(sparse, few, {64, 68}, 0);
        SectionKeys others;
        CHECK(others.at(sparse, 0) == nullptr);
    }
}

TEST_CASE("a section's key is clear where its notes are plainly in one")
{
    // Agreed 27 December 2026.
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    const auto scales = builtInScales();
    const auto bar = 4 * ppqn.quarter();
    Song song{ppqn};
    const auto id = song.addTrack("Keys");
    const auto chords =
        [&](std::initializer_list<std::initializer_list<int>> progression, Tick fromBar, int times)
    {
        song.updateEvents(
            id,
            [&](EventList& events)
            {
                auto at = fromBar * bar;
                for (int n = 0; n < times; ++n)
                {
                    for (const auto& chord : progression)
                    {
                        for (const int pitch : chord)
                        {
                            events.insert({at, Note{static_cast<std::uint8_t>(pitch), 80, bar}});
                        }
                        at += bar;
                    }
                }
            });
    };
    SECTION("one key throughout")
    {
        chords({{60, 64, 67}, {65, 69, 72}, {67, 71, 74}, {60, 64, 67}}, 0, 6);
        const auto found = findSectionKey(song, 0, scales);
        REQUIRE(found.clear);
        CHECK(found.clear->text() == "C major");
        CHECK(found.changes.empty());
    }
    SECTION("a change of key, at about its bar line")
    {
        chords({{60, 64, 67}, {65, 69, 72}, {67, 71, 74}, {60, 64, 67}}, 0, 4);
        chords({{63, 67, 70}, {68, 72, 75}, {70, 74, 77}, {63, 67, 70}}, 16, 4);
        const auto found = findSectionKey(song, 0, scales);
        REQUIRE(found.changes.size() == 1);
        CHECK(found.changes[0].before.text() == "C major");
        CHECK(found.changes[0].after.text() == "Eb major");
        const auto at = song.meter().toBarBeatTick(found.changes[0].at).bar;
        CHECK(at >= 15);
        CHECK(at <= 19);
        // Parted there, each has its own.
        REQUIRE(song.splitSection(16 * bar, "B"));
        CHECK(findSectionKey(song, 0, scales).clear->text() == "C major");
        CHECK(findSectionKey(song, 1, scales).clear->text() == "Eb major");
        CHECK(findSectionKey(song, 1, scales).changes.empty());
    }
    SECTION("not where it could as well be another, nor with few notes")
    {
        CHECK_FALSE(findSectionKey(song, 0, scales).clear);
        chords({{60, 62, 64}, {66, 68, 70}}, 0, 4); // the whole-tone scale
        CHECK_FALSE(findSectionKey(song, 0, scales).clear);
    }
    SECTION("from chord objects, but not muted ones")
    {
        for (const auto& [name, at] :
             {std::pair{"C", 0}, std::pair{"F", 1}, std::pair{"G", 2}, std::pair{"C", 3}})
        {
            ChordObject object;
            object.start = at * bar;
            object.length = bar;
            object.chord = parseChord(name).value();
            REQUIRE(song.addChordObject(id, object).done());
        }
        const auto found = findSectionKey(song, 0, scales);
        REQUIRE(found.clear);
        CHECK(found.clear->text() == "C major");
        SectionKeys keys;
        REQUIRE(keys.at(song, 0) != nullptr);
        CHECK(keys.at(song, 0)->text() == "C major");
        for (std::size_t i = 0; i < 4; ++i)
        {
            auto muted = song.chordObjects(id)[i];
            muted.muted = true;
            REQUIRE(song.replaceChordObject(id, i, muted).done());
        }
        CHECK_FALSE(findSectionKey(song, 0, scales).clear);
    }
}
