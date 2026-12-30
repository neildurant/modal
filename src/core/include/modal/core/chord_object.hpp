// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chords.hpp>
#include <modal/core/event.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace modal::core
{

// A chord object (agreed 14 December 2026): a chord on an ordinary track, kept as its symbol and
// voicing rather than as notes, so it's re-voiced by changing its settings, and played as the
// notes it makes, held for its length. Baking makes those notes ordinary ones.
struct ChordObject
{
    // The voicing panel's Shape, applied after the inversion.
    enum class Shape : std::uint8_t
    {
        None,
        Close,
        Spread,
        Drop2,
        Drop3,
    };

    static constexpr int kMaxInversion = 3;
    static constexpr int kDefaultRegister = 60; // C4
    static constexpr int kDefaultVelocity = 100;

    Tick start = 0;  // where it starts, from its section's start or the song's
    Tick length = 1; // how long its notes are held
    Chord chord;
    // Where it sounds: its bass goes to the octave nearest this pitch, and its other notes above
    // it, before the inversion and shape (see baseVoicing).
    int registerPitch = kDefaultRegister;
    int inversion = 0; // up for positive, down for negative, to kMaxInversion either way
    Shape shape = Shape::None;
    // Voiced nearest the chord object before it on the track, its inversion chosen for it.
    bool nearest = false;
    int velocity = kDefaultVelocity;
    bool muted = false; // kept and shown, but not played

    Tick end() const { return start + length; }

    // Whether its settings make sense: a length, and a register, inversion and velocity in range.
    bool valid() const;

    // Whether it and another overlap, which two on a track mustn't. Touching is allowed.
    bool collides(const ChordObject& other) const
    {
        return start < other.end() && other.start < end();
    }

    friend bool operator==(const ChordObject&, const ChordObject&) = default;
};

// The chord at a register before any inversion or shape, lowest first: its notes stacked above
// the root as its name gives them, so a ninth stays a ninth, inverted until a slash chord's bass
// note is lowest where it's one of them (C/E as E G C), or with that bass below them where it
// isn't (G/A as A G B D), an 8 being over whichever is lowest (C8/E as E G C E); then moved by
// octaves so the bass is nearest the register, the lower where two are as near. Notes outside 0-127
// are left out.
std::vector<int> baseVoicing(const Chord& chord, int registerPitch);

// The pitches an object plays, lowest first: its base voicing, then its inversion and shape, or
// with nearest its shape and the voicing nearest those before (lowest first; none for the first),
// as the voicing transforms make them. Where they can't be made in 0-127, its base voicing. One led
// from those before keeps within a range, as nearestVoicing() does; any other is where it was put.
std::vector<int> chordObjectPitches(const ChordObject& object, std::span<const int> before,
                                    PitchRange within = {});

// An altered dominant with the usual tensions that move least from the chord before, its pitches
// lowest first, as voicingDistance() measures it, each tried as the object would play it, led
// where its Leading is on (agreed 15 December 2026); the first of them where two move as little.
// Chosen once, unlike Leading, as tensions are the chord's notes and not only its voicing. None
// where it isn't one, or there's no chord before.
std::optional<Chord> nearestTensions(const ChordObject& object, std::span<const int> before,
                                     PitchRange within = {});

// Each object's pitches, lowest first, in their order: what chordObjectNotes plays for each, and
// for a muted one what it would play, led from the unmuted one before, so it can be shown. The
// range is their track's leadingRange, asked for each time so that nothing shows a chord other
// than as it plays.
std::vector<std::vector<int>> chordObjectVoicings(std::span<const ChordObject> objects,
                                                  PitchRange within);

// How many of the objects led from one before reach outside the range, no voicing of theirs
// fitting it.
std::size_t ledOutside(std::span<const ChordObject> objects, PitchRange within);

// The notes chord objects play, in order of start, at their own ticks: each unmuted object's,
// held for its length at its velocity, each led from the unmuted one before where it's nearest.
std::vector<Event> chordObjectNotes(std::span<const ChordObject> objects, PitchRange within);

// The object transposed by semitones, its symbol and its register together, as Alt-k and the
// transforms move one; false, leaving it, where its register would leave 0-127.
bool transposeChordObject(ChordObject& object, int semitones);

// The object transposed along a key's scale by degrees: its symbol as transposedChordInKey moves
// it, and its register by as many degrees; false, leaving it, where the register would leave
// 0-127.
bool transposeChordObjectInKey(ChordObject& object, const Key& key, int degrees,
                               OwnChords own = {});

// The object moved from one key into another with as many notes: its symbol as chordInMode()
// moves it, and its register by pitchInMode(); false, leaving it, where the register would leave
// 0-127.
bool changeChordObjectMode(ChordObject& object, const Key& from, const Key& to, OwnChords own = {});

// Whether an object, by its index among its track's in order of start, has one before it to be
// led from: one that isn't muted, however far back.
bool hasChordBefore(std::span<const ChordObject> objects, std::size_t index);

// How each object is tied to the others by Leading, to mark where a voicing can change without
// being touched (agreed 15 December 2026).
struct ChordLinks
{
    bool led = false;   // its voicing follows the one before
    bool leads = false; // another's voicing follows its own

    friend bool operator==(const ChordLinks&, const ChordLinks&) = default;
};
std::vector<ChordLinks> chordLinks(std::span<const ChordObject> objects);

// The object with Leading off and the register and inversion that play these pitches, lowest
// first, as it was led to them, so it keeps its voicing when what it was led from goes; none
// where no inversion does.
std::optional<ChordObject> unledAs(ChordObject object, std::span<const int> pitches);

// Puts baked notes among a track's own, no two of one pitch overlapping (agreed 15 December
// 2026): whichever starts first ends where the other starts, and at the same tick the track's
// own stays and the baked one is left out, so a melody over the chords keeps its notes. Where
// only one of the two is muted, the one heard is left whole: the muted one ends where it starts,
// or is left out.
struct BakedNotes
{
    std::size_t notes = 0;  // put in
    std::size_t muted = 0;  // of those, how many are muted
    std::size_t fitted = 0; // how many met one of the track's own, put in or left out
};
BakedNotes insertBaked(EventList& own, std::vector<Event> baked);

// A shape's name in a song file and the :voice command, none, close, spread, drop-2 or drop-3;
// and the shape of a name, in any case.
std::string_view toString(ChordObject::Shape shape);
std::optional<ChordObject::Shape> parseChordShape(std::string_view text);

} // namespace modal::core
