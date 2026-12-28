// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/ghost_drums.hpp>

#include <algorithm>
#include <array>
#include <tuple>
#include <variant>

namespace modal::ui
{

std::vector<GhostDrum> ghostDrums(const core::Song& song, std::span<const core::TrackId> ghosts,
                                  std::size_t most)
{
    struct Played
    {
        std::size_t place; // the track's, among the ghosts
        std::uint8_t pitch;
        std::size_t times;
        bool first; // its track's most played
    };
    std::vector<Played> drums;
    for (std::size_t place = 0; place < ghosts.size(); ++place)
    {
        const auto* track = song.track(ghosts[place]);
        if (track == nullptr || !track->percussion)
            continue;
        std::array<std::size_t, 128> times{};
        const auto& sounding = song.soundingEvents(ghosts[place]);
        for (const auto& event : sounding.all())
        {
            if (const auto* note = std::get_if<core::Note>(&event.data); note && !event.muted)
                ++times[note->pitch];
        }
        const auto top = std::ranges::max_element(times);
        for (std::size_t pitch = 0; pitch < times.size(); ++pitch)
        {
            if (times[pitch] > 0)
                drums.push_back({place, static_cast<std::uint8_t>(pitch), times[pitch],
                                 times.begin() + static_cast<std::ptrdiff_t>(pitch) == top});
        }
    }
    std::ranges::stable_sort(
        drums, [](const Played& a, const Played& b)
        { return std::tuple{a.first, a.times} > std::tuple{b.first, b.times}; });
    drums.resize(std::min(drums.size(), most));
    std::ranges::sort(drums, [](const Played& a, const Played& b)
                      { return a.place != b.place ? a.place < b.place : a.pitch > b.pitch; });
    std::vector<GhostDrum> rows;
    for (const auto& drum : drums)
        rows.push_back({ghosts[drum.place], drum.pitch});
    return rows;
}

} // namespace modal::ui
