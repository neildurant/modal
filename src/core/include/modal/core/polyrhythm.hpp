// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/tick.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace modal::core
{

// Notes spaced evenly against the bar, as 5 against 4 or 7 over two bars (agreed 2 January
// 2027; see design.md, MIDI transforms).
struct Polyrhythm
{
    // What the notes are spread over: the whole range, or each bar or beat of it in turn.
    enum class Over : std::uint8_t
    {
        Range,
        EachBar,
        EachBeat,
    };

    static constexpr int kMaxNotes = 128;

    int notes = 5; // 1 to kMaxNotes
    Over over = Over::Range;
    std::optional<NoteFraction> length = {}; // none for up to the next note
    std::uint8_t pitch = 60;
    std::uint8_t velocity = 100;
};

// The notes for the time from `from` up to `to`, in order, none overlapping. Each is placed from
// the start of what it's spread over and rounded to the nearest tick, so roundings never add up.
// A bar or beat only partly in the range has those of its notes that start there. A length is cut
// short at the next note, and at the range's end. None at all where the notes would be closer
// together than a tick.
std::optional<std::vector<Event>> polyrhythmNotes(const MeterMap& meter, Tick from, Tick to,
                                                  const Polyrhythm& rhythm);

} // namespace modal::core
