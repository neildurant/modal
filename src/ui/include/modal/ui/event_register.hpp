// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/edit_target.hpp>
#include <modal/core/song.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace modal::ui
{

// The unnamed register, shared by the views (decided for milestone 5): what was yanked or
// deleted. Either an area's events, a list for each of its tracks from the top down, their
// ticks from the area's start, and the area's length, which P makes room for (0 if it has
// none, as from the event list's rows); or whole sections, from the section strip.
struct EventRegister
{
    std::vector<std::vector<core::Event>> tracks;
    std::vector<std::shared_ptr<const core::Section>> sections;
    core::Tick span = 0;
    // Taken as bars (ib, ab, dd, or the arrangement's bars), its ticks from a bar line, so it's
    // put at the start of the cursor's bar rather than at the cursor (decided October 2026).
    bool bars = false;
    // The cursor's pitch when it was taken in the piano roll, which Alt-p puts at the cursor's
    // pitch then, the notes keeping their intervals to it (decided November 2026); taken
    // elsewhere, the lowest note is.
    std::optional<std::uint8_t> pitch = std::nullopt;

    std::vector<core::TrackCopy> wholeTracks = {};
    // Controller ramps taken with the events, for each track as tracks has them, their starts
    // from the register's start (decided 17 November 2026).
    std::vector<std::vector<core::ControllerRamp>> ramps = {};
    // And chord objects (agreed 14 December 2026), as ramps are.
    std::vector<std::vector<core::ChordObject>> chords = {};

    // Taken as whole bars (yy, dd, ab, as, it, ie, the arrangement's bars), each track's bars
    // over it, from its start, which a put keeps where the destination's differ (decided
    // 20 November 2026); none for a bar's or section's events (ib, is), which are notes in time.
    std::vector<core::MeterMap> meters = {};

    // For sections, the song they were taken from and its tracks then, so a put in another
    // song can give their content to its tracks of the same names (decided 20 November 2026).
    std::uint64_t fromSong = 0;
    std::vector<std::shared_ptr<const core::Track>> fromTracks = {};

    bool empty() const
    {
        return wholeTracks.empty() && sections.empty() &&
               std::ranges::all_of(tracks, [](const auto& events) { return events.empty(); }) &&
               std::ranges::all_of(ramps, [](const auto& each) { return each.empty(); }) &&
               std::ranges::all_of(chords, [](const auto& each) { return each.empty(); });
    }

    friend bool operator==(const EventRegister&, const EventRegister&) = default;
};

// What filled the unnamed register: a yank, which leaves the song as it is, or a delete, which
// takes what it fills the register with out of the song.
enum class Taken : std::uint8_t
{
    Yank,
    Delete,
};

// How a put of the register lands where it's edited, decided from the register, the edit
// target and the kind of put alone, so keys, the prompt and the palette agree (decided 30
// November 2026): its events go in, whole tracks go in as new tracks, or it's refused, saying
// why. Into a take, only one track's events, without ramps or chord objects, over what's there, as
// inserting would move the song's time (agreed 29 November 2026). Where the events land, and
// whether they fit there, is for the view putting them.
enum class PutKind : std::uint8_t
{
    Merge,  // p, over what's there
    Insert, // P, moving what's after it later
    Ending, // ending at the cursor
};
enum class PutAs : std::uint8_t
{
    Events,
    NewTracks,
};
struct PutRefusal
{
    std::string why;
    bool warning = false;

    friend bool operator==(const PutRefusal&, const PutRefusal&) = default;
};
std::variant<PutAs, PutRefusal> putAs(const EventRegister& reg,
                                      const std::optional<core::EditTarget>& target, PutKind kind);

// Notes the song a register's sections were taken from.
inline void takeSectionsFrom(EventRegister& reg, const core::Song& song)
{
    reg.fromSong = song.identity();
    reg.fromTracks.assign(song.tracks().begin(), song.tracks().end());
}

// Puts the register's events into the song at a time, its first track's onto a track (counting
// from 0) and the others onto those after it, as far as there are tracks, merging with what's
// there (see core::merged). Returns how many it put, and onto how many tracks.
struct Put
{
    std::size_t events = 0;
    std::size_t tracks = 0;
    std::size_t ramps = 0;
    std::size_t chords = 0;
    // A ramp or chord object that couldn't go where it would, and the track it was for, the
    // song left as it was on that track; puts are tried on a copy first, to refuse the whole.
    std::optional<core::Song::ContentEdit> refused = std::nullopt;
    core::TrackId refusedTrack{0};
};
Put putRegister(core::Song& song, const EventRegister& reg, std::size_t firstTrack, core::Tick at);

// Notes the bars of the tracks a register was taken from, from the first, over its span from a
// tick, for material taken as whole bars, which brings them.
void takeBars(EventRegister& reg, const core::Song& song, std::size_t first, core::Tick from);

// Gives the tracks a register is put on, from the first, the bars it brought, where theirs
// differ there (putRegister does, after the events). Returns whether any track's changed.
bool putBars(core::Song& song, const EventRegister& reg, std::size_t firstTrack, core::Tick at);

// What a put there will say of the bars it brings: ", keeping its 7/8", or nothing.
std::string keptBarsText(const core::Song& song, const EventRegister& reg, std::size_t firstTrack,
                         core::Tick at);

// Ripple, staying inside the section (see How far ripple reaches in the design). The end of
// the section holding a time.
core::Tick sectionEndAt(const core::Song& song, core::Tick tick);

// What a put added at the song's end to hold what it put, after a song had a number of
// sections: "; added section Section 3", or nothing.
std::string sectionsAddedText(const core::Song& song, std::size_t before);

// Removes the events starting in a span of time on tracks (counting from 0, first to last),
// stopping at the section's end, and moves those after it in the section earlier by its
// length, leaving silence at the section's end. Returns what it removed, as a register holds
// it, with the span's length.
EventRegister rippleDelete(core::Song& song, std::size_t first, std::size_t last, core::Tick from,
                           core::Tick to);

// The time a register's events take: its span, or without one, up to the last one's end.
core::Tick registerSpan(const EventRegister& reg);

// How many whole bars the section at a time must grow by to insert the register there without
// pushing an event on the tracks it goes onto past the section's end; 0 if it fits.
std::int64_t barsToInsert(const core::Song& song, const EventRegister& reg, std::size_t firstTrack,
                          core::Tick at);

// Inserts the register at a time: moves the events from there to the section's end later by
// its span, on the tracks it goes onto, then puts it there as putRegister does.
Put rippleInsert(core::Song& song, const EventRegister& reg, std::size_t firstTrack, core::Tick at);

// A chord object's notes as plain notes, as a register holds them (yic, agreed 15 December
// 2026): the pitches it plays, from its start, held for its length at its velocity, muted if
// it is.
EventRegister chordObjectNotes(const core::ChordObject& object, std::span<const int> pitches);

// The events starting in a span of time on tracks (counting from 0, first to last), as a
// register holds them, their ticks from its start, with its length.
EventRegister takeEvents(const core::Song& song, std::size_t first, std::size_t last,
                         core::Tick from, core::Tick to);

// A ramp on tracks (counting from 0, first to last) that a cut at a time, or either end of a
// span, would go through, as taking time out, inserting it or taking a span does: one starting
// before the time and ending at it or after. And a refusal naming it, saying what would cut it,
// which may be the tempo ramp a section's start would cut.
using RampCut = core::Song::RampAt;
std::optional<RampCut> rampCut(const core::Song& song, std::size_t first, std::size_t last,
                               core::Tick at);
std::optional<RampCut> rampCut(const core::Song& song, std::size_t first, std::size_t last,
                               core::Tick from, core::Tick to);
std::string rampCutText(const core::Song& song, const RampCut& cut);

// Why a ramp, or a chord object, couldn't go where it would, in words.
std::string rampRefusalText(const core::Song::RampEdit& edit);
std::string chordRefusalText(const core::Song::RampEdit& edit);
// Why chord objects can't be made on a track at all, as , h c and a phrase naming chords make them:
// a drum map, or a take being edited, `made` saying what would be done on the comp instead.
std::optional<std::string> chordPlaceRefusal(const core::Track& track,
                                             const std::optional<core::EditTarget>& target,
                                             std::string_view made);
std::string contentRefusalText(const core::Song::ContentEdit& edit);
// Why putting a register at a time, or inserting it there (the section growing by some bars
// first), would be refused for the ramps or chord objects, tried on a copy of the song: an
// insertion inside a ramp, or a ramp or chord object that wouldn't be allowed where it would go.
std::optional<std::string> contentPutRefusal(const core::Song& song, const EventRegister& reg,
                                             std::size_t firstTrack, core::Tick at, bool insert,
                                             std::int64_t bars);
// How many ramps a register holds, and how many chord objects.
std::size_t rampCount(const EventRegister& reg);
std::size_t chordCount(const EventRegister& reg);
// How many of the register's tracks it holds anything for: events, ramps or chord objects.
std::size_t registerWidth(const EventRegister& reg);

// Where a register put at a time goes, for the message after a put (decided November 2026):
// "bar 3" for one taken as bars, else its position, "3:2:120".
std::string putPlace(const core::MeterMap& meter, core::Tick at, bool bars);
// Where a register starts to end at a time (put-ending), or nothing if that's before the
// song's start.
std::optional<core::Tick> startToEnd(const EventRegister& reg, core::Tick end);

} // namespace modal::ui
