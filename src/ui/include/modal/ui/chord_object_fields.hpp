// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_object.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/scale.hpp>
#include <modal/ui/inspector.hpp>

#include <span>

namespace modal::ui
{

// What the inspector shows of a chord object (agreed 14 December 2026): its symbol spelled by
// the key where it starts, its start and length, the settings that voice it, its velocity, and
// the notes it plays, lowest first.
Inspection chordObjectInspection(const core::ChordObject& object, std::span<const int> pitches,
                                 const core::MeterMap& meter, core::Ppqn ppqn,
                                 const core::Key* key);

} // namespace modal::ui
