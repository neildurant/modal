// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace modal::core;

namespace
{

using Ids = std::vector<TrackId>;

// Drums, Bass and Keys, with the Keys' ghosts the other two.
struct Band
{
    explicit Band(Ppqn ppqn)
        : song{ppqn}
        , drums{song.addTrack("Drums")}
        , bass{song.addTrack("Bass")}
        , keys{song.addTrack("Keys")}
    {
        song.updateTrack(keys, [&](Track& track) { track.ghosts = {bass, drums}; });
    }

    Ids ghosts(TrackId id) const { return song.track(id)->ghosts; }

    Song song;
    TrackId drums;
    TrackId bass;
    TrackId keys;
};

} // namespace

TEST_CASE("a track's ghosts are other tracks of the song, none twice")
{
    Band b{MODAL_ANY_PPQN()};
    CHECK(b.ghosts(b.keys) == Ids{b.drums, b.bass});
    b.song.updateTrack(b.keys,
                       [&](Track& track) { track.ghosts = {b.bass, b.keys, TrackId{99}, b.bass}; });
    CHECK(b.ghosts(b.keys) == Ids{b.bass});
}

TEST_CASE("a track deleted is no longer a ghost, and moving tracks keeps ghosts")
{
    Band b{MODAL_ANY_PPQN()};
    REQUIRE(b.song.moveTracks(0, 1, 2));
    CHECK(b.ghosts(b.keys) == Ids{b.drums, b.bass});
    const auto before = b.song;
    b.song.removeTrack(b.drums);
    CHECK(b.ghosts(b.keys) == Ids{b.bass});
    CHECK(before.track(b.keys)->ghosts == Ids{b.drums, b.bass});
}

TEST_CASE("percussion ghosts show by the kind of track they're behind, until it's chosen")
{
    Track track{TrackId{1}};
    CHECK(track.ghostPercussionShown() == GhostPercussion::Band);
    track.setPercussion(true);
    CHECK(track.ghostPercussionShown() == GhostPercussion::Pitches);
    track.ghostPercussion = GhostPercussion::Band;
    CHECK(track.ghostPercussionShown() == GhostPercussion::Band);
    track.setPercussion(false);
    track.ghostPercussion = GhostPercussion::Pitches;
    CHECK(track.ghostPercussionShown() == GhostPercussion::Pitches);
}

TEST_CASE("ghosts are saved with the song")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Band b{ppqn};
    CHECK(writeSong(b.song).find("ghostpercussion") == std::string::npos);
    // One further down the file than the track it's behind, too.
    b.song.updateTrack(b.drums,
                       [&](Track& track)
                       {
                           track.ghosts = {b.keys};
                           track.ghostPercussion = GhostPercussion::Pitches;
                       });
    b.song.updateTrack(b.bass, [](Track& track) { track.ghostPercussion = GhostPercussion::Band; });
    const auto back = readSong(writeSong(b.song), ppqn);
    INFO(back.error);
    REQUIRE(back.song);
    CHECK(*back.song == b.song);

    const std::string header = "modal-song 1\nsong \"Kit\" ppqn=960\n";
    const std::string tail = "section \"A\" bars=1\nmeter 1:1:0 4/4\ntempo 1:1:0 120\n";
    const auto missing = readSong(header + "track 1 \"Keys\" ghosts=1,7\n" + tail);
    INFO(missing.error);
    REQUIRE(missing.song);
    CHECK(missing.song->tracks()[0]->ghosts.empty());
    for (const std::string wrong : {"ghosts=", "ghosts=1,", "ghosts=x", "ghostpercussion=on"})
    {
        INFO(wrong);
        CHECK_FALSE(readSong(header + "track 1 \"Keys\" " + wrong + "\n" + tail).song);
    }
}

TEST_CASE("a track copied keeps its ghosts, found by name in another song")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Band b{ppqn};
    const auto copy = b.song.copyTrack(b.keys);
    REQUIRE(copy);
    const auto again = b.song.insertTrack(3, *copy);
    REQUIRE(again);
    CHECK(b.ghosts(*again) == Ids{b.drums, b.bass});

    Song other{ppqn};
    const auto lead = other.addTrack("Lead"); // with the ID the drums have in the first
    const auto bass = other.addTrack("Strings");
    const auto drums = other.addTrack("Drums");
    CHECK(lead == b.drums);
    CHECK(bass == b.bass);
    const auto put = other.insertTrack(3, *copy);
    REQUIRE(put);
    CHECK(other.track(*put)->ghosts == Ids{drums});
}

TEST_CASE("sections copied to another song bring their new tracks' ghosts")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Band b{ppqn};
    const Tick q = ppqn.quarter();
    for (const auto id : {b.bass, b.keys})
    {
        b.song.updateEvents(id, [&](EventList& events) { events.insert({0, Note{60, 100, q}}); });
    }
    Song other{ppqn};
    other.addTrack("Lead");
    const auto drums = other.addTrack("Drums");
    CHECK(other.insertSectionsFrom(1, b.song.sections(), b.song.tracks()) ==
          std::vector<std::string>{"Bass", "Keys"});
    REQUIRE(other.tracks().size() == 4);
    // The bass came too, and the drums, with nothing in the section, were there by name.
    CHECK(other.tracks()[3]->ghosts == Ids{drums, other.tracks()[2]->id()});
}
