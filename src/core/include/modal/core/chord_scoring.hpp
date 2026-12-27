// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chords.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>
#include <modal/core/track_chords.hpp>

#include <optional>
#include <string_view>
#include <vector>

namespace modal::core
{

// A trial, on its own branch (step 4c, agreed 26 December 2026): a track's chords found by scoring
// each chord the rules know at each half beat from the notes sounding, and taking the best path
// through them, changing chord at a cost, rather than by rules in order.

// What the scores weigh, each in proportion to the notes sounding in a half beat.
struct ChordScoring
{
    double struck = 1.5;      // a note struck in the half beat, against one held into it
    double pedalled = 0.6;    // a note held only by the pedal
    double tune = 0.35;       // a note struck alone over those sounding, as a tune's
    double extra = 0.5;       // notes sounding that aren't the chord's, taken from its score
    double missingRoot = 0.3; // a chord's notes that don't sound
    double missingThird = 0.3;
    double missingFifth = 0.08;
    double missingOther = 0.3; // a sixth, seventh or ninth the name says is there
    double bassRoot = 0.15;    // the lowest note the root
    double bassForeign = 0.1;  // the lowest note none of the chord's
    double tooFew = 0.5;       // fewer than three of the chord's notes sounding
    double none = 0.35;        // the score of no chord
    double changeOnBar = 0.25; // changing chord at a bar line, on a beat and between beats
    double changeOnBeat = 0.45;
    double changeOffBeat = 0.7;
    double sounding = 0.05; // the least share of a half beat's notes a chord's note counts with
};

// The weights with some changed, from text such as "tune=0.3,extra=0.6", for trying them; none
// where a name is unknown or a value isn't a number.
std::optional<ChordScoring> chordScoringFrom(std::string_view text, ChordScoring weights = {});

// One chord's score in a half beat, and what makes it up.
struct ChordScore
{
    Chord chord;
    double total = 0;
    double present = 0;
    double extra = 0;
    double missing = 0;
    double bass = 0;
    double simpler = 0;
};

// A half beat as it was scored: its best few chords, the chord taken there and what changing to
// it cost, for seeing why a chord was found.
struct ScoredSlice
{
    Tick start = 0;
    Tick end = 0;
    std::vector<ChordScore> best;
    std::optional<Chord> taken;
    double change = 0; // the cost of changing chord here, paid where the chord taken changes
    bool changed = false;
};

struct ScoredChords
{
    std::vector<LaneChord> chords;
    std::vector<ScoredSlice> slices;
};

// The track's chords found by scoring, its notes alone, chord objects left out.
ScoredChords scoreTrackChords(const Song& song, TrackId id, const ChordScoring& weights = {});

} // namespace modal::core
