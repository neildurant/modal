// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace modal::ui
{

// A row of the band percussion ghosts show in: one drum of one track.
struct GhostDrum
{
    core::TrackId track;
    std::uint8_t pitch;

    friend bool operator==(const GhostDrum&, const GhostDrum&) = default;
};

// The rows for the percussion tracks among some ghosts, no more than most (agreed 28 December
// 2026): the drums played most over the whole song, so the rows stay put from page to page, with
// each track's most played before any track's second. Grouped by track, in the ghosts' order,
// higher pitches above lower as in the piano roll.
std::vector<GhostDrum> ghostDrums(const core::Song& song, std::span<const core::TrackId> ghosts,
                                  std::size_t most);

} // namespace modal::ui
