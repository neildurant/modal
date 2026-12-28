// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/ghost_drums.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

using namespace modal;
using ui::GhostDrum;
using ui::ghostDrums;

namespace
{

// A track playing each pitch so many times.
core::TrackId drums(core::Song& song, const char* name,
                    std::initializer_list<std::pair<std::uint8_t, int>> played,
                    bool percussion = true)
{
    const auto id = song.addTrack(name);
    song.updateTrack(id, [&](core::Track& track) { track.percussion = percussion; });
    const auto step = song.ppqn().quarter();
    song.updateEvents(id,
                      [&](core::EventList& events)
                      {
                          for (const auto& [pitch, times] : played)
                              for (int i = 0; i < times; ++i)
                                  events.insert({i * step, core::Note{pitch, 90, step / 4}});
                      });
    return id;
}

using Rows = std::vector<GhostDrum>;

} // namespace

TEST_CASE("the ghosts' band has the drums played most, higher above lower")
{
    core::Song song;
    const auto kit = drums(song, "Kit", {{36, 8}, {38, 4}, {42, 16}, {49, 1}, {51, 2}});
    const std::array ghosts{kit};
    CHECK(ghostDrums(song, ghosts, 6) ==
          Rows{{kit, 51}, {kit, 49}, {kit, 42}, {kit, 38}, {kit, 36}});
    CHECK(ghostDrums(song, ghosts, 3) == Rows{{kit, 42}, {kit, 38}, {kit, 36}});
    CHECK(ghostDrums(song, ghosts, 0).empty());
}

TEST_CASE("tracks sharing the ghosts' band each have their most played drum first")
{
    core::Song song;
    const auto hats = drums(song, "Hats", {{42, 30}, {46, 20}, {44, 10}});
    const auto kick = drums(song, "Kick", {{36, 2}});
    const auto bass = drums(song, "Bass", {{40, 50}}, false);
    const std::array ghosts{hats, bass, kick};
    // The kick has its row though each hat is played more; the bass isn't percussion.
    CHECK(ghostDrums(song, ghosts, 3) == Rows{{hats, 46}, {hats, 42}, {kick, 36}});
    CHECK(ghostDrums(song, ghosts, 2) == Rows{{hats, 42}, {kick, 36}});
}

TEST_CASE("muted hits don't count towards the ghosts' band")
{
    core::Song song;
    const auto kit = drums(song, "Kit", {{36, 1}, {38, 1}});
    song.updateEvents(kit, [](core::EventList& events) { events.setMuted(0, true); });
    CHECK(ghostDrums(song, std::array{kit}, 6) == Rows{{kit, 38}});
}
