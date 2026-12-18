// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chords.hpp>
#include <modal/core/scale.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace modal::core
{

// How one chord moves to the next: what makes the change smooth or bold.
struct ChordMove
{
    int shared = 0; // notes in both, in any octave
    int root = 0;   // the root's move by the shorter way, in semitones, from -5 to 6

    friend bool operator==(const ChordMove&, const ChordMove&) = default;
};
ChordMove chordMove(const Chord& from, const Chord& to);

// A chord to try in place of another, and why (agreed 18 December 2026).
struct ChordSubstitute
{
    enum class Kind : std::uint8_t
    {
        Colour,   // on the same root, richer or plainer
        Shares,   // a third away, with most of the same notes
        Tritone,  // a dominant's, a tritone away
        Borrowed, // the same degree of the parallel minor or major
        Follows,  // where the chord before leads
        Leads,    // towards the chord after
    };

    Chord chord;
    Kind kind = Kind::Colour;
    std::string reason;              // "relative major", "tritone sub of C7"
    std::optional<ChordMove> before; // from the chord before, where there is one
    std::optional<ChordMove> after;  // to the chord after
};

// What's around a chord: those before and after it and the key there, each null for none.
struct ChordSurroundings
{
    const Chord* before = nullptr;
    const Chord* after = nullptr;
    const Key* key = nullptr;
    OwnChords own = {}; // to name chords in the reasons
};

// The chords to offer in place of one, in the order of their kinds, and within a kind those that
// move least from the chord before and to the one after first. None is the chord itself or either
// of its neighbours, and none is there twice. Colours keep a slash chord's bass; the others are
// in root position. In a key, colours add only its notes, but for dominants' tensions and on
// roots outside it; with no key, none are borrowed and the rest go by plain intervals.
std::vector<ChordSubstitute> chordSubstitutes(const Chord& chord, const ChordSurroundings& around);

} // namespace modal::core
