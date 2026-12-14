// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_object.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/scale.hpp>
#include <modal/ui/inspector.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace modal::ui
{

// What the inspector shows of a chord object (agreed 14 December 2026): its symbol spelled by
// the key where it starts, its start and length, the settings that voice it, its velocity, and
// the notes it plays, lowest first.
Inspection chordObjectInspection(const core::ChordObject& object, std::span<const int> pitches,
                                 const core::MeterMap& meter, core::Ppqn ppqn,
                                 const core::Key* key);

// Sets Chord, Register, Inversion, Shape, Leading or Velocity from what's typed: a chord's name,
// a note (G#2) or a change in semitones (+5), a number from -3 to 3 or a change (+1), a shape's
// name, off or nearest, or a velocity or change (+10, 80%); why not if it can't be, the object
// then left as it was. Start and Length are the view's, which knows the bars and grid.
std::optional<std::string> setChordObjectField(core::ChordObject& object, std::string_view heading,
                                               std::string_view text);

// Steps one of them, as Up and Down do, within its range: the chord a semitone, its register
// with it, as Alt-k does; the register a semitone; the shape and leading through their
// choices. False if it isn't one of them or can go no further.
bool stepChordObjectField(core::ChordObject& object, std::string_view heading, int steps);

} // namespace modal::ui
