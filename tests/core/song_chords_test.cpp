// SPDX-License-Identifier: GPL-3.0-or-later

// The chords heard across a song's tracks, for the chord-name lane.

#include "support/ppqn.hpp"

#include <modal/core/chords.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_chords.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace modal::core;

namespace
{

// A song of several tracks in 4/4, its times in beats.
struct Band
{
    explicit Band(Ppqn ppqn)
        : q{ppqn.quarter()}
        , song{ppqn}
    {
    }

    TrackId part(std::initializer_list<int> pitches, Tick beat, Tick beats)
    {
        const auto id = song.addTrack("Part");
        play(id, pitches, beat, beats);
        return id;
    }
    void play(TrackId id, std::initializer_list<int> pitches, Tick beat, Tick beats)
    {
        song.updateEvents(id,
                          [&](EventList& events)
                          {
                              for (const int pitch : pitches)
                              {
                                  events.insert({beat * q, Note{static_cast<std::uint8_t>(pitch),
                                                                80, beats * q}});
                              }
                          });
    }

    std::vector<std::string> names() const
    {
        std::vector<std::string> result;
        for (const auto& heard : songChords(song))
        {
            result.push_back(std::to_string(heard.start / q) + " " +
                             chordText(heard.chord, nullptr) + " " + std::to_string(heard.end / q));
        }
        return result;
    }

    Tick q;
    Song song;
};

using Names = std::vector<std::string>;

bool named(const Track& track, std::string_view list)
{
    while (!list.empty())
    {
        const auto comma = std::min(list.find(','), list.size());
        if (!list.substr(0, comma).empty() &&
            track.name.find(list.substr(0, comma)) != std::string::npos)
        {
            return true;
        }
        list.remove_prefix(std::min(comma + 1, list.size()));
    }
    return false;
}

} // namespace

TEST_CASE("a song's chords are found across its tracks together")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    band.part({36}, 0, 4);                // a bass
    band.part({64, 67}, 0, 4);            // two notes of a pad
    const auto c = band.part({72}, 0, 4); // and a part on its own
    CHECK(band.names() == Names{"0 C 4"});

    band.play(c, {69, 72, 77}, 4, 4);
    CHECK(band.names() == Names{"0 C 4", "4 F/A 8"});
}

TEST_CASE("a song's chords leave out what isn't heard, and percussion")
{
    Band band{kPpqn};
    const auto chords = band.part({60, 64, 67}, 0, 4);
    const auto other = band.part({61, 63, 66}, 0, 4);
    const auto set = [&](TrackId id, auto change) { band.song.updateTrack(id, change); };

    set(other, [](Track& track) { track.mute = true; });
    CHECK(band.names() == Names{"0 C 4"});
    set(other, [](Track& track) { track.mute = false; });
    set(chords, [](Track& track) { track.solo = true; });
    CHECK(band.names() == Names{"0 C 4"});
    set(chords, [](Track& track) { track.solo = false; });
    set(other, [](Track& track) { track.setPercussion(true); });
    CHECK(band.names() == Names{"0 C 4"});
}

TEST_CASE("a song's chords read each track with its own pedal")
{
    Band band{kPpqn};
    const auto keys = band.part({60, 64, 67}, 0, 1);
    band.song.updateEvents(keys,
                           [&](EventList& events)
                           {
                               events.insert({0, ControlChange{64, 127}});
                               events.insert({4 * band.q, ControlChange{64, 0}});
                           });
    // Short notes on another track aren't held on by it.
    band.part({65, 69, 74}, 4, 1);
    CHECK(band.names() == Names{"0 C 4", "4 Dm/F 5"});
}

TEST_CASE("chord objects are named as written among a song's chords")
{
    Band band{kPpqn};
    const auto pad = band.song.addTrack("Pad");
    ChordObject object;
    object.start = 0;
    object.length = 4 * band.q;
    object.chord = parseChord("Am7").value();
    band.song.addChordObject(pad, object);
    REQUIRE(band.song.chordObjects(pad).size() == 1);
    band.part({60, 64, 67}, 4, 4);
    band.part({62}, 0, 4); // a melody over it doesn't rename it
    CHECK(band.names() == Names{"0 Am7 4", "4 C 8"});
}

TEST_CASE("a song's chords are named over a bass of their own")
{
    Band band{kPpqn};
    band.part({43}, 0, 4);
    band.part({62, 66, 69}, 0, 4);
    CHECK(band.names() == Names{"0 D/G 4"});
}

TEST_CASE("a song's chords keep an altered fifth that's the top of the chord")
{
    Band band{kPpqn};
    band.part({33}, 0, 4);
    band.part({57, 59, 63, 67}, 0, 4);
    CHECK(band.names() == Names{"0 B7#5/A 4"});
}

TEST_CASE("a melody and passing notes don't rename a song's chords")
{
    Band band{kPpqn};
    band.part({36}, 0, 4);
    band.part({60, 64, 67}, 0, 4);
    const auto tune = band.part({76}, 0, 1);
    band.play(tune, {77}, 1, 1);
    band.play(tune, {79}, 2, 1);
    band.play(tune, {81}, 3, 1);
    CHECK(band.names() == Names{"0 C 4"});
}

TEST_CASE("a tune played over a track's own chords isn't taken for part of them")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    band.part({36}, 0, 4);
    const auto keys = band.part({60, 64, 67}, 0, 4);
    band.play(keys, {81}, 0, 1); // an A with the chord, which moves on by itself
    band.play(keys, {79}, 1, 1);
    band.play(keys, {76}, 2, 2);
    CHECK(band.names() == Names{"0 C 4"});

    // The same A sounding only as the chord does is part of it.
    Band held{ppqn};
    held.part({36}, 0, 4);
    held.part({60, 64, 67, 81}, 0, 4);
    CHECK(held.names() == Names{"0 C6 4"});
}

TEST_CASE("a song's chords keep what's held under a tune that moves on")
{
    Band band{kPpqn};
    band.part({38}, 0, 4);
    const auto keys = band.part({53, 57, 60}, 0, 4);
    band.play(keys, {67}, 0, 1); // the tune, over a C that's held
    band.play(keys, {65}, 1, 1);
    band.play(keys, {69}, 2, 2);
    CHECK(band.names() == Names{"0 Dm7 4"});
}

// Prints a MIDI file's chords bar by bar, to compare with what's heard: MODAL_CHORDS_FILE names
// the file, and MODAL_CHORDS_LEAVE the tracks to leave out besides channel 10, by parts of their
// names, with commas between.
TEST_CASE("a MIDI file's chords, printed bar by bar", "[.chords]")
{
    const char* file = std::getenv("MODAL_CHORDS_FILE");
    REQUIRE(file != nullptr);
    const char* leave = std::getenv("MODAL_CHORDS_LEAVE");
    auto imported = importSmfFile(file);
    REQUIRE(imported.song);
    auto& song = *imported.song;
    std::vector<TrackId> drums;
    for (const auto& track : song.tracks())
    {
        if (track->channel == 10 || (leave != nullptr && named(*track, leave)))
        {
            drums.push_back(track->id());
        }
    }
    for (const auto id : drums)
    {
        song.updateTrack(id, [](Track& track) { track.setPercussion(true); });
    }
    const auto began = std::chrono::steady_clock::now();
    const auto chords = songChords(song);
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - began;
    const auto& meter = song.meter();
    std::int64_t bar = -1;
    for (const auto& heard : chords)
    {
        const auto at = meter.toBarBeatTick(heard.start);
        if (at.bar != bar)
        {
            bar = at.bar;
            std::cout << "\n" << bar << ":";
        }
        const auto beat = meter.signatureAt(heard.start).beatLength().toTicks(meter.ppqn());
        const auto tenths = [&](Tick ticks) { return (10 * ticks + beat / 2) / beat; };
        const auto from = 10 * (at.beat - 1) + tenths(at.tick);
        const auto length = tenths(heard.end - heard.start);
        std::cout << "  [" << from / 10 + 1 << "." << from % 10 << "] "
                  << chordText(heard.chord, spellingKey(song, std::nullopt, heard.start)) << " ("
                  << length / 10 << "." << length % 10 << ")";
    }
    std::cout << "\n" << chords.size() << " chords in " << took.count() << " ms\n";
}
