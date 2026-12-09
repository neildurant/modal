// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/meter_map.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/song.hpp>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace modal::ui
{

// The rules for a ramp's settings, shared by the piano roll's lane and the settings panel, so a
// field takes and refuses the same in both. A tempo ramp is in the form the tempo lane has it
// (see ConductorLaneSource::laneRamp).

// Sets From, To, Shape, Amount or Density from what's typed; why not, if it can't be, the ramp
// then left as it was.
std::optional<std::string> setRampField(core::ControllerRamp& ramp, std::string_view heading,
                                        std::string_view text);

// Steps one of them, as Up and Down do, within its range; false if it isn't one of them.
bool stepRampField(core::ControllerRamp& ramp, std::string_view heading, int steps);

// Why the song refused a ramp on a lane, positions in a meter; the track is the one a
// controller ramp is on, none being needed for a tempo ramp.
std::string rampRefusal(const core::Song::RampEdit& edit, const core::Song& song,
                        const core::Lane& lane, std::optional<core::TrackId> track,
                        const core::MeterMap& meter);

// What a typed value makes of each one: 100 sets it, +30 and -10 change it by as much, and
// 80% scales it; or none if it isn't one of those, or past the highest it can be set to. A
// value is in whole numbers, a unit of the lane's values each, with decimals down to one of
// them where a unit is more (96.5 BPM is 9650 hundredths).
std::optional<std::function<int(int)>> valueChange(std::string_view text, int lowest, int highest,
                                                   int unit = 1);

} // namespace modal::ui
