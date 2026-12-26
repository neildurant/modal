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
