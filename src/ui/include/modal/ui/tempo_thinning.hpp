// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace modal::ui
{

// How , a t thins tempo changes: the most kept a quarter note, and the smallest change of tempo
// kept, in hundredths of a BPM.
struct TempoThinning
{
    static constexpr int kMostPer = 96;
    static constexpr int kMostStep = 100 * 100;

    int per = 4;
    int hundredths = 100;

    // Sets per or step from what's typed; why not, if it can't be.
    std::optional<std::string> set(std::string_view name, std::string_view text);
    std::string stepText() const;
    // Thins a range of the song, returning how many changes went.
    std::size_t apply(core::Song& song, std::pair<core::Tick, core::Tick> span) const;
};

} // namespace modal::ui
