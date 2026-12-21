// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chords.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <functional>
#include <vector>

namespace modal::core
{

struct LaneChord
{
    Tick start = 0;
    Tick end = 0;
    Chord chord;

    bool operator==(const LaneChord&) const = default;
};

// The chords of one track, for the chord-name lane (decided 21 December 2026): its chord objects
// as written, and between them the chords , h f would find in its notes, as played, a melody or
// bass line kept out where it moves by itself. One chord found again with nothing between is one
// held. Nothing for a percussion track. `together` says whether a note at a tick is struck with
// one at an earlier tick, as chordwindow does.
std::vector<LaneChord> trackChords(const Song& song, TrackId id,
                                   const std::function<bool(Tick first, Tick tick)>& together,
                                   OwnChords own = {});

} // namespace modal::core
