// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/scale.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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

    friend bool operator==(const Chord&, const Chord&) = default;
};

// A chord as typed: a root and a chord's name or another for it, FMaj7, Fmaj7, FM7 or F△7, then
// perhaps a bass note, G/B; or its notes as degrees, C(1 3 4)/E. A bass note that's one of the
// chord's is spelled as it, E/G# for E/Ab. None if it isn't one.
std::optional<Chord> parseChord(std::string_view text);

// Whether text says there's no chord: N.C. or NC, in either case.
bool isNoChord(std::string_view text);

// A chord's name in a key, or in none, as it's shown: by the standard names, whichever octaves its
// notes are in, or else its notes as degrees. A root in the key is spelled as the key spells it,
// D#m in B major, and one outside it as the chord has it. A bass note that's one of the chord's
// is spelled to suit the root, E/G#, and any other as a root is (decided 10 December 2026).
std::string chordText(const Chord& chord, const Key* key);

// The chord moved by semitones, its notes keeping their intervals; the new root and bass spelled
// as lead sheets usually are (Db, Eb, F#, Ab and Bb), a bass that's one of its notes to suit it.
Chord transposedChord(const Chord& chord, int semitones);

// The chord moved along a key's scale by degrees (agreed 15 December 2026): each of its notes
// moved as many degrees, keeping how far it is above or below the scale, and the result named,
// so in C major C up two degrees is Em and G7 up two is Bm7b5, keeping it in the key; where the
// notes moved make no standard name, its root is moved along the scale with its quality kept.
// Its root and bass are spelled by the key.
Chord transposedChordInKey(const Chord& chord, const Key& key, int degrees);

// A chord as the song file has it, which parseChord() reads as exactly the same one: its standard
// name if that means these notes, or else its notes as degrees.
std::string writtenChord(const Chord& chord);

// The chord some notes make (decided 15 November 2026). Its root and quality come from the notes'
// pitch classes, matched against the common chords (major, minor, diminished, augmented, sus2,
// sus4, 6ths, 7ths, Maj7, m7b5, dim7, 9ths and add9, 7ths with no fifth too), a root on the
// lowest note preferred, which is the bass. Where the notes don't make one, the highest is left
// out, as a melody over a chord, and tried again. None for fewer than three pitch classes, or
// none that match. Its notes are spelled as lead sheets usually are: Db, Eb, F#, Ab and Bb.
// With rarer, the chords that are otherwise only read, such as 7b5 and 7#9, are looked for too,
// on the lowest note alone, before leaving any note out.
std::optional<Chord> findChord(std::span<const std::uint8_t> pitches, bool rarer = false);

// That chord's name: FMaj7, Am7, Bm7b5, C/E.
std::optional<std::string> chordName(std::span<const std::uint8_t> pitches,
                                     const Key* key = nullptr);

} // namespace modal::core
