// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace modal::core
{

// A scale, by the semitones of its notes above the tonic, from 0, rising, under 12: major is
// 0 2 4 5 7 9 11. Any number of notes, five for a pentatonic one.
struct Scale
{
    std::string name;
    std::vector<int> steps;
    std::string aliases = {}; // other names, separated by spaces: ionian for major

    friend bool operator==(const Scale&, const Scale&) = default;
};

// The scales built in (decided November 2026): major and minor, harmonic and melodic minor, the
// modes, the pentatonics, blues, whole tone and the two diminished scales; and the melodic
// minor's modes (added 14 December 2026).
std::span<const Scale> builtInScales();

// A scale's degrees as written in a modalrc's scale command: 1 b2 3 4 5 b6 b7, each 1 to 7
// with any flats or sharps before it, starting at 1 and rising; or why not.
std::variant<std::vector<int>, std::string> parseDegrees(std::string_view text);

// Those degrees as parseDegrees() reads them, for steps as a scale has them: 1 b2 3 4 5 b6 b7.
std::string degreesText(std::span<const int> steps);

// A key: a tonic, spelled as given (Eb, not D#), and a scale.
struct Key
{
    int tonic = 0; // 0 for C to 11 for B
    std::string tonicName = "C";
    Scale scale;

    // As it's typed: "D dorian".
    std::string text() const { return tonicName + " " + scale.name; }

    // Where a note is: the scale's note at or below it, as a degree counted from the tonic's
    // in octave -1 (so every note's is 0 or more), and how many semitones above that it is,
    // 0 for a note in the scale.
    struct Place
    {
        int degree;
        int above;
    };
    Place place(int pitch) const;
    int pitchOf(int degree) const;
    bool holds(int pitch) const { return place(pitch).above == 0; }

    friend bool operator==(const Key&, const Key&) = default;
};

// A pitch moved from one key into another with as many notes in its scale, by degree: the
// note at its degree in the first key, as Key::place() finds it, in the second, and as far above
// it. For a mode on the same tonic (decided 17 December 2026): C major to C dorian makes each E
// an Eb and each B a Bb, and leaves the others.
int pitchInMode(int pitch, const Key& from, const Key& to);

// A key as typed: a tonic (D, Eb, F#) and a scale's name or alias (dorian), in either case,
// major if there's none; or a tonic and m for minor (Dm). None if it isn't one.
std::optional<Key> parseKey(std::string_view text, std::span<const Scale> scales);

// The scale of that name or alias, ignoring case, among those.
const Scale* findScale(std::string_view name, std::span<const Scale> scales);

// The keys a passage is most likely in, best first (decided November 2026): the 24 major and
// minor keys ranked by how well the time each pitch class sounds matches their profiles
// (Krumhansl and Kessler's, as Krumhansl and Schmuckler's key-finding uses), the best three of
// them, then the other scales on the best one's tonic holding as much of the notes as it does,
// as dorian may, which the profiles can't tell from its major. Each note counts for its length.
// None for no notes.
struct Sounding
{
    int pitch;
    std::int64_t length;
};
std::vector<Key> suggestKeys(std::span<const Sounding> notes, std::span<const Scale> scales);

// The 24 major and minor keys, best first, with how well each matches those notes: 1 at best.
struct KeyMatch
{
    double score;
    Key key;
};
std::vector<KeyMatch> matchKeys(std::span<const Sounding> notes, std::span<const Scale> scales);

// A key signature as a MIDI file holds one: sharps from 1 to 7, or flats from -1 to -7, and
// whether it's for a minor key rather than a major one.
struct KeySignature
{
    int sharps = 0;
    bool minor = false;

    friend bool operator==(const KeySignature&, const KeySignature&) = default;
};

// The signature a key is written with (decided 10 December 2026): a mode's is the one with its
// sharps or flats (D dorian has none, as a minor key), and the harmonic and melodic minors, the
// pentatonics and blues have their major or minor key's. A key needing more than seven is
// respelled, G# major as Ab. None for a scale that has no signature, as whole tone.
std::optional<KeySignature> keySignature(const Key& key);

// A pitch class, 0 for C to 11 for B, as a key spells it (decided 10 December 2026): the scale's
// own notes as they're written in it, Eb in Bb major and E# in F# major, and every other black
// note as the signature's, with sharps where it has none. A scale without a signature has that of
// its tonic's major or minor, whichever has its third. Never a double sharp or flat. With no key,
// with sharps.
std::string pitchClassName(int pitchClass, const Key* key);

// A note number's name in a key, with its octave, as parsePitch() reads it: B#3 is middle C.
std::string pitchName(std::uint8_t pitch, const Key* key);

// The major or minor key of a signature; none outside seven flats to seven sharps.
std::optional<Key> keyOf(KeySignature signature);

// A key moved by semitones, its scale kept (decided 15 December 2026): its tonic spelled with the
// fewer sharps or flats in its signature, C major up one being Db major; where they're as many, F#
// and Gb major, with sharps going up and flats going down. By octaves, as it was.
Key transposedKey(const Key& key, int semitones);

// The tonics as offered for typing: C, C#, Db, D and so on.
std::span<const std::string_view> tonicNames();

} // namespace modal::core
