// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modal::ui
{

// The dynamics as velocities, ppp 16 to fff 127 in steps of 16, as many sequencers map them
// (decided 7 December 2026, for the default note's velocity), offered as "80 mf", softest first.
std::vector<std::string> dynamicChoices();

// A velocity from 1 to 127, typed as a number or a dynamic, in either case, or as offered
// ("80 mf", the number counting); nothing if it isn't one.
std::optional<std::uint8_t> parseVelocity(std::string_view text);

} // namespace modal::ui
