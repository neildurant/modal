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
#include <variant>

namespace modal::ui
{

// What the inspector shows of a chord object (agreed 14 December 2026): its symbol spelled by
// the key where it starts, its start and length, the settings that voice it, its velocity, and
// the notes it plays, lowest first. Its notes and register are named by the key the song sets,
// notesKey, not one guessed from the notes, which is too uncertain to name single notes by.
Inspection chordObjectInspection(const core::ChordObject& object, std::span<const int> pitches,
                                 const core::MeterMap& meter, core::Ppqn ppqn, const core::Key* key,
                                 const core::Key* notesKey, core::OwnChords own = {});

// Sets Chord, Tensions (an altered dominant's, as b9 #5), Start, Length, Register, Inversion,
// Shape, Leading or Velocity from what's typed: a chord's name; a position or length as a note's
// are typed, in the bars of that meter; a note (G#2) or a change in semitones (+5); a number from
// -3 to 3 or a change (+1); a shape's name; off or nearest; or a velocity or change (+10, 80%). Why
// not if it can't be, the object then left as it was.
std::optional<std::string> setChordObjectField(core::ChordObject& object, std::string_view heading,
                                               std::string_view text, const core::MeterMap& meter,
                                               core::OwnChords own = {});

// Steps one of them, as Up and Down do, within its range: the chord a semitone, its register
// with it, as Alt-k does; the start, moving it whole, and the length, moving its end, by a time
// step; the register a semitone; the shape and leading through their choices. Why not where it
// can't, or nothing; false (as nothing to do) where it isn't one of them or can go no further.
std::variant<bool, std::string> stepChordObjectField(core::ChordObject& object,
                                                     std::string_view heading, int steps,
                                                     core::Tick timeStep);

// Why an object, by its index among its track's, can't be changed so: its Leading turned on with
// no chord object before it to lead from, where it would do nothing but lose its inversion
// (decided 15 December 2026).
std::optional<std::string> leadingRefusal(std::span<const core::ChordObject> objects,
                                          std::size_t index, const core::ChordObject& changed);

// A chord object's symbol with arrows for Leading (agreed 15 December 2026): one before it where
// its voicing follows the chord object before, and one after it where another's follows its own,
// so changing it changes that one too. Cut short with an ellipsis to fit a room in cells, the
// symbol giving way first, then the arrow before it, the arrow after being the one that warns.
std::u32string markedSymbol(std::u32string symbol, core::ChordLinks links, std::size_t room);

} // namespace modal::ui
