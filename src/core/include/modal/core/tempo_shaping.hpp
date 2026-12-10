// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/tempo_map.hpp>
#include <modal/core/tick.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace modal::core
{

// Edits of the song's tempo over a range of time, from one tick up to another (decided
// 9 December 2026). Each leaves the tempo as it plays outside the range as it was. A ramp ending
// on the tick a range starts or ends at belongs to the time before it.

// How a tempo is scaled, a percentage of it, or shifted, by an offset in BPM.
struct TempoScale
{
    enum class Kind : std::uint8_t
    {
        Percent,
        Offset,
    };

    Kind kind = Kind::Percent;
    double amount = 100;

    // The tempo it makes of one, or nothing if that's outside the range Modal accepts.
    std::optional<Tempo> of(Tempo tempo) const;
    // Whether it leaves every tempo as it is.
    bool unchanged() const { return amount == (kind == Kind::Percent ? 100 : 0); }
    // As it's typed: 95%, +4, -2.5.
    std::string text() const;

    friend bool operator==(const TempoScale&, const TempoScale&) = default;
};

// A percentage, as 95%, or a change in BPM with its sign, as +4, to two decimals; nothing if
// it's neither, or a percentage of nothing.
std::optional<TempoScale> parseTempoScale(std::string_view text);

enum class TempoScaleRefusal : std::uint8_t
{
    None,
    PartOfRamp, // a ramp, muted or not, is partly in the range
    OutOfRange, // a tempo would be one Modal doesn't accept
};

struct TempoScaleResult
{
    TempoScaleRefusal refusal = TempoScaleRefusal::None;
    std::size_t ramp = 0;        // the ramp partly in the range, in tempoRamps()
    Tempo tempo = kDefaultTempo; // the tempo that would be out of range, as it is now

    bool done() const { return refusal == TempoScaleRefusal::None; }
};

// Scales or shifts the tempo: the changes in the range, muted and hidden ones too, so they fit
// if they're heard again, and From and To of the ramps in it. A change is added at its start,
// and one at its end going back to the tempo there, where there's none, replacing a muted one.
// The song is left as it was if it's refused. A ramp partly in the range is refused even where
// the scale changes nothing, so it can be found before one's chosen.
TempoScaleResult scaleTempo(Song& song, Tick from, Tick to, TempoScale scale);

// Thinning and removing repeats leave ramps, muted changes, those a ramp hides and each
// section's own tempo at its start alone. They return how many changes they removed.

// How many tempo changes play in a range, the ramps' left out and the sections' own counted.
std::size_t plainTempoChanges(const Song& song, Tick from, Tick to);

// Thins runs of tempo changes, a run ending at a gap longer than runGap, a ramp or a section's
// start: the first and last of each kept, and others at least spacing after the last kept and
// step BPM or more from it.
std::size_t thinTempo(Song& song, Tick from, Tick to, Tick spacing, double step, Tick runGap);

// Removes changes repeating the tempo already in effect, but not one with a ramp or a muted
// change between it and the change before, as it would be heard if those were edited.
std::size_t removeRepeatedTempo(Song& song, Tick from, Tick to);

} // namespace modal::core
