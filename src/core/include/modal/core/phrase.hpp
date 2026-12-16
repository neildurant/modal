// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/tick.hpp>

#include <cstddef>
#include <cstdint>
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
// a note to the next, <c e g> is a chord, and | must fall on a bar line.
struct PhraseStart
{
    const MeterMap& meter; // the track's bars, for the bar checks
    Tick at = 0;           // where its first note goes
    int nearest = 60;      // the pitch its first note is nearest
    NoteFraction length{1, 4};
    std::uint8_t velocity = 100;
    // The text as typed so far, in Insert mode: a chord not yet closed, or a tie not yet
    // followed, at its end is allowed rather than refused.
    bool unfinished = false;
};

struct Phrase
{
    std::vector<Event> notes; // in order of time, as Note events
    Tick end = 0;             // where it ends, after its last note or rest
    int last = 60;            // the pitch a note after it would be nearest
};

struct PhraseError
{
    std::string message;
    std::size_t at = 0; // where in the text it went wrong
};

std::variant<Phrase, PhraseError> readPhrase(std::string_view text, const PhraseStart& start);

} // namespace modal::core
