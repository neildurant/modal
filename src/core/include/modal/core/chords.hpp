// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/scale.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace modal::core
{

// A chord as its notes rather than a name (decided 10 December 2026), as names differ and some
// chords have none: a root, the notes above it and a bass note. It's a symbol, not a voicing.
struct Chord
{
    int root = 0; // 0 for C to 11 for B
    std::string rootName = "C";
    // In semitones above the root, rising, from 1 to 24, so a ninth (14) isn't a second (2).
    std::vector<int> above;
    int bass = 0; // the root where there's no other
    std::string bassName = "C";
    // An altered dominant, C7alt (agreed 15 December 2026): its name says only that its fifth and
    // ninth are altered, so above holds the 3, the b7 and the tensions chosen for it.
    bool altered = false;

    friend bool operator==(const Chord&, const Chord&) = default;
};

// A name of the user's own for a chord (agreed 16 December 2026), from modalrc: what follows the
// root, and the notes it means, exactly, as a chord has them above its root.
struct OwnChord
{
    std::string name;
    std::vector<int> above;

    friend bool operator==(const OwnChord&, const OwnChord&) = default;
};
// In the order defined: of two for the same notes, the first is shown and both are read.
using OwnChords = std::span<const OwnChord>;

// A name and its degrees, 8 and 1 3 5 8, or why they aren't one.
std::variant<OwnChord, std::string> parseOwnChord(std::string_view name, std::string_view degrees);

// Whether a chord has its root again an octave up, as C8 and C458, the 8 of which goes with
// whichever note is lowest: C8/E is E G C E.
bool hasOctave(const Chord& chord);

// The chord's notes as it's named, from its bass up, its root from 0 to 11: stacked above the
// root, inverted until a bass that's one of them is lowest, or with any other bass below them.
std::vector<int> stackedChord(const Chord& chord);

// A chord as typed: a root and a chord's name or another for it, FMaj7, Fmaj7, FM7 or F△7, then
// perhaps a bass note, G/B; or its notes as degrees, C(1 3 4)/E. A bass note that's one of the
// chord's is spelled as it, E/G# for E/Ab. C7alt or Calt may say its tensions, C7alt(b9 b13),
// and otherwise has the first of the usual ones. The user's own names are tried first. None if it
// isn't one.
std::optional<Chord> parseChord(std::string_view text, OwnChords own = {});

// The tensions an altered dominant usually has, a ninth and a fifth, the default first.
std::span<const std::string_view> usualTensions();

// An altered dominant's tensions, as #9 b13; empty for any other chord.
std::string tensionsText(const Chord& chord);

// The altered dominant with other tensions, from one to four of b5, #5, b9, #9, #11 and b13 in
// any order; none where they aren't that, or two are the same note, b5 and #11 or #5 and b13, or
// the chord isn't one.
std::optional<Chord> withTensions(const Chord& chord, std::string_view tensions);

// The chord over another of its own notes, a pitch class from 0 to 11, spelled as the chord
// spells it; none if the note isn't one of the chord's.
std::optional<Chord> overBass(const Chord& chord, int bass);

// Whether text says there's no chord: N.C. or NC, in either case.
bool isNoChord(std::string_view text);

// A chord's name in a key, or in none, as it's shown: by one of the user's own for exactly its
// notes; or by the standard names, whichever octaves its notes are in, unless it has a note in
// two, which those don't say; or else its notes as degrees. A root in the key is spelled as the key
// spells it, D#m in B major, and one outside it as the chord has it. A bass note that's one of the
// chord's is spelled to suit the root, E/G#, and any other as a root is (decided 10 December 2026).
std::string chordText(const Chord& chord, const Key* key, OwnChords own = {});

// The name as it would be typed for the same chord: as it's shown, but for an altered dominant's
// tensions, which its name leaves out, C7alt(b9 b13)/E, unless they're the default; and by its
// notes as degrees where its name would be read as others.
std::string typedChord(const Chord& chord, const Key* key, OwnChords own = {});

// The chord moved by semitones, its notes keeping their intervals; the new root and bass spelled
// as lead sheets usually are (Db, Eb, F#, Ab and Bb), a bass that's one of its notes to suit it.
Chord transposedChord(const Chord& chord, int semitones);

// The chord moved along a key's scale by degrees (agreed 15 December 2026): each of its notes
// moved as many degrees, keeping how far it is above or below the scale, and the result named,
// so in C major C up two degrees is Em and G7 up two is Bm7b5, keeping it in the key; where the
// notes moved make no standard name, its root is moved along the scale with its quality kept, as
// an altered dominant's always is, since moving its notes would undo its alterations.
// One with a note in two octaves keeps both, and one whose notes then have a name of the user's
// own is that. Its root and bass are spelled by the key.
Chord transposedChordInKey(const Chord& chord, const Key& key, int degrees, OwnChords own = {});

// A chord moved from one key into another with as many notes, each chord tone by pitchInMode()
// and the result named, as transposedChordInKey() names it: G7 in C major is Gm7 in C dorian,
// and C is Cm in C minor.
Chord chordInMode(const Chord& chord, const Key& from, const Key& to, OwnChords own = {});

// A chord as the song file has it, which parseChord() reads as exactly the same one: its standard
// name if that means these notes, or else its notes as degrees; an altered dominant with its
// tensions, unless they're the default.
std::string writtenChord(const Chord& chord);

// The chord some notes make (decided 15 November 2026). Its root and quality come from the notes'
// pitch classes, matched against the common chords (major, minor, diminished, augmented, sus2,
// sus4, 6ths, 7ths, Maj7, m7b5, dim7, 9ths and add9, 7ths with no fifth too), a root on the
// lowest note preferred, which is the bass. Where the notes don't make one, the highest is left
// out, as a melody over a chord, and tried again. None for fewer than three pitch classes, or
// none that match. Its notes are spelled as lead sheets usually are: Db, Eb, F#, Ab and Bb.
// With rarer, the chords that are otherwise only read, such as 7b5 and 7#9, are looked for too,
// on the lowest note alone but for 7#5 and 7b5, B7#5/A, before leaving any note out; and before
// them altered dominants with the usual tensions.
// The user's own names come before any of those where the notes are exactly one's, from the lowest
// up; or, for one with an 8, exactly an inversion of it, C8/E.
// As last resorts, where nothing else names the notes, a seventh without its third, EMaj7(no3),
// and then other inversions of the user's own names, which would otherwise take Fsus4 as Csus/F;
// with lastResorts unset, neither. With fourthInverted, a chord with its fourth added on any root
// too, as for a short stab whose top note can't be a tune's, Dadd11/A (agreed 27 December 2026).
std::optional<Chord> findChord(std::span<const std::uint8_t> pitches, bool rarer = false,
                               OwnChords own = {}, bool lastResorts = true,
                               bool fourthInverted = false);

// That chord's name: FMaj7, Am7, Bm7b5, C/E.
std::optional<std::string> chordName(std::span<const std::uint8_t> pitches,
                                     const Key* key = nullptr, OwnChords own = {});

} // namespace modal::core
