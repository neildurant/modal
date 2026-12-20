// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chords.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>

#include <vector>

namespace modal::core
{

// A chord heard across a song's tracks, for the chord-name lane (agreed 20 December 2026).
struct HeardChord
{
    Tick start = 0;
    Tick end = 0;
    Chord chord;

    friend bool operator==(const HeardChord&, const HeardChord&) = default;
};

// The chords sounding across every pitched track that can be heard, in order and not overlapping:
// muted tracks and percussion are left out, and all but the soloed while any are. Chord objects
// are named as written. The rest go by how long each pitch class sounds, in every octave and on
// every track together: of all the ways of parting the song into chords, the one that fits what's
// heard best for the changes it makes, a change costing less at a bar than at a beat in one, and
// less there than off the beat. So short passing notes, and a melody over a chord, don't rename
// it (decided 20 December 2026, after trying , h f's rules, which are for one player's hands).
std::vector<HeardChord> songChords(const Song& song, OwnChords own = {});

} // namespace modal::core
