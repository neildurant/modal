// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_object.hpp>
#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace modal::core
{

// Finding the chords in notes played, to make them chord objects (agreed 15 December 2026). It
// keeps the harmony rather than the performance, and goes by rules of thumb that will sometimes
// be wrong.
struct ChordFinding
{
    const MeterMap& meter;
    // Where the song's sections start, and its end last: an object stays within one.
    std::span<const Tick> sections = {};
    // The chord objects already there, in order, which are left alone and fitted round.
    std::span<const ChordObject> existing = {};
    // Whether a note at a tick is struck with one at an earlier tick (chordwindow).
    std::function<bool(Tick first, Tick tick)> together = {};
    // Where an object starting or ending at a tick goes; nothing to leave it as played.
    std::function<Tick(Tick)> snap = {};
    // Where a caller finding a track's chords a part at a time starts looking: a note from before
    // it, its key still held there, is heard from it on as held, never as struck.
    Tick from = 0;
    // The least length an object is given.
    Tick shortest = 1;
    // A line above or below the chords: kept as notes; or taken into the chords; or kept only
    // where it moves by itself, as a melody does over a struck chord or a walking bass under
    // one, and the top or bottom of a run of plain chords doesn't.
    enum class Line
    {
        Auto,
        Keep,
        TakeIn,
    };
    // A chord takes the melody's note only where it makes none without it, and never the bass's.
    Line melody = Line::Auto;
    Line bass = Line::Auto;
    // The user's own names, found for three different notes or more, as they're played.
    OwnChords own = {};
    // Where the sustain pedal holds notes on, as sustainHeard() gives them, for a caller finding
    // a track's chords a part at a time; nothing to read them from the events here.
    std::optional<std::span<const PedalRegion>> pedals = {};
    // Whether to voice each object as nearly as it was played and say which notes it replaces;
    // without, only each chord and its time, for naming them, which is much quicker.
    bool voiced = true;
};

// How a chord is voiced where it starts, to tell it struck again voiced anew from held.
struct ChordVoicing
{
    int bass = -1;            // the pitch class of its lowest note, or of a bass apart below it
    bool bassStruck = false;  // whether that is struck there
    std::vector<int> pitches; // those of its notes there, held or struck, rising
    std::size_t struck = 0;   // how many different pitches of them are struck there
};

struct FoundChords
{
    std::vector<ChordObject> objects;
    std::vector<std::size_t> used; // the notes they take the place of, by index, rising
    std::size_t inexact = 0;       // objects playing other pitches than those played
    std::size_t unnamed = 0;       // places with three or more different notes but no known chord
    // For each object, how it's voiced where it starts.
    std::vector<ChordVoicing> voicings;
};

// Whether a chord struck again voiced so, after voiced so, is voiced anew: over a bass struck
// other than the one struck where it began, or with three or more of its notes struck and other
// pitch classes among them, not only the same in other octaves (agreed 23 December 2026). It's then
// a new chord, though its name is the same.
bool voicedAnew(const ChordVoicing& before, const ChordVoicing& after);

// The chords in some of a track's events, by index, rising, the pedal read from all of them;
// muted notes and those starting within an existing object, or snapping into one, are passed
// over.
FoundChords findChords(const EventList& events, std::span<const std::size_t> which,
                       const ChordFinding& how);

// Where the sustain pedal is down in a track's events, its muted events left out, to the song's
// end.
std::vector<PedalRegion> sustainHeard(const EventList& events, Tick songEnd);

// The chord object, at no time yet, whose Register, Inversion and Shape play nearest these
// pitches, lowest first; with Leading off.
ChordObject voicedNearest(const Chord& chord, std::span<const int> pitches);

} // namespace modal::core
