// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_object.hpp>
#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/tick.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace modal::core
{

// Entering a phrase typed as text (agreed 16 December 2026), as LilyPond writes notes:
// c4 d e f | g2 g. Letters are pitches, with # and b after them; each note is the nearest of
// its letter to the one before, ' and , an octave further; a number after a note is its length's
// denominator, with . for dotted and t for a triplet, lasting until another; r is a rest, ~ ties
// a note to the next, <c e g> is a chord, and | must fall on a bar line. A chord's name in quotes,
// "Dm7"2, is a chord object (agreed 17 December 2026), placed by its lowest note: the first nearest
// where a first note would go, one after a note nearest that note, and one after a chord at that
// chord's register, so a progression stays where it is; a note after it goes from its lowest.
struct PhraseStart
{
    const MeterMap& meter; // the track's bars, for the bar checks
    Tick at = 0;           // where its first note goes
    int nearest = 60;      // the pitch its first note is nearest
    NoteFraction length{1, 4};
    std::uint8_t velocity = 100;
    OwnChords own = {}; // the user's own chord names, read with the standard ones
    // The text as typed so far, in Insert mode: nothing yet, a chord not yet closed, or a tie
    // not yet followed, at its end is allowed rather than refused.
    bool unfinished = false;
};

// The last note, rest or chord in a text, which Insert mode may still be typing.
struct PhraseTail
{
    std::size_t from = 0; // where in the text it starts
    // Whether it runs to the text's end, so what's typed next could change it: c may become
    // c#, or 3 the length 32. A mistake is open only if that could put it right.
    bool open = false;
    bool unclosed = false;                // a chord without its > yet
    bool naming = false;                  // a chord's name without its closing quote yet
    std::vector<std::size_t> struck = {}; // its notes among the phrase's, or those it's tied to
    // A named chord's object among the phrase's, or the one it's tied to.
    std::optional<std::size_t> chord = std::nullopt;
};

struct Phrase
{
    std::vector<Event> notes;        // in order of time, as Note events
    std::vector<ChordObject> chords; // the chords named, in order of time, at ticks as notes are
    Tick end = 0;                    // where it ends, after its last note or rest
    int last = 60;                   // the pitch a note after it would be nearest
    PhraseTail tail = {};
};

struct PhraseError
{
    std::string message;
    std::size_t at = 0; // where in the text it went wrong
    PhraseTail tail = {};
};

std::variant<Phrase, PhraseError> readPhrase(std::string_view text, const PhraseStart& start);

} // namespace modal::core
