// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace modal::core
{

// The take playing at a section-relative tick, or zero where none does.
std::uint32_t activeSource(const TrackContent& part, Tick at);

// The active ranges in [from, to), including those where no take plays, in time order.
std::vector<TakeRange> activeTakeRanges(const TrackContent& part, Tick from, Tick to);

std::optional<std::uint32_t> playingTake(const TrackContent& part, Tick at);

// Whether the part has comped time, where there's a choice: two takes covering the same time, or
// a range where none is chosen. Only such parts show their takes (decided 27 November 2026); a part
// with one take looks as it did before takes.
bool hasComping(const TrackContent& part);

// Whether a range of the part is chosen silent, None.
bool hasNone(const TrackContent& part);

// What the part plays, each event with the take it comes from: where a range is chosen, that
// choice's take, and elsewhere the newest take covering the time. Playback, the editors, Bake and
// Take from comp all hear the part through it, so they can't disagree. `takes` is parallel to
// `events`.
struct ResolvedComp
{
    EventList events;
    std::vector<std::uint32_t> takes;
};
ResolvedComp resolveComp(const TrackContent& part);

// The events of resolveComp alone.
EventList playingEvents(const TrackContent& part);

// What a part performs: the comp with the rules for joins applied, where what plays changes
// from one source to another (decided 1 December 2026). The editors edit the comp as stored;
// playback, chase, export and Bake hear this.
// - A note keeps its end across a join, but one of the same pitch from another take starting
//   before it ends retriggers it, ending it there.
// - Sustain, sostenuto and soft are down at a join if either take holds them: the press
//   playing, until its take's own release, or an incoming press from before the join. The
//   press playing lasts until its release or the incoming take's first event of that pedal,
//   whichever comes first; its release is sent only if the incoming take isn't holding the
//   pedal there; and the incoming take's first event is dropped if it changes nothing.
// - Pitch bend and channel aftertouch take the incoming take's own value at the join, their
//   rest value if it has none, unless it has an event of its own there.
// Other controllers and programs carry on as they were. Into None or a gap nothing is added.
// A value a rule sets at a join is sent only if it differs from what's playing, a program
// with its bank; and a next value set there isn't sent again where the incoming take has it.
// A rule chosen at a join (see JoinRule) overrides these for its stream.
// Nothing, where the part has no join or the rules change nothing.
struct PerformedComp
{
    EventList events;
    std::vector<JoinedNote> notes; // played otherwise than stored, in time order
};
// The program and bank playing as a part starts, from the track's setup and the sections
// before it, so a join never sends the program already playing: a synth may reload its sound
// on one, cutting held notes (decided 2 December 2026).
struct ProgramState
{
    std::optional<int> program;
    std::optional<int> bankMsb;
    std::optional<int> bankLsb;

    friend bool operator==(const ProgramState&, const ProgramState&) = default;
};
std::optional<PerformedComp> performComp(const TrackContent& part, const ResolvedComp& resolved,
                                         const ProgramState& before = {});

// What the part performs, as performComp, or the comp where that changes nothing.
EventList performedEvents(const TrackContent& part);

// The version of the default rules at joins, saved with a song with takes (decided 2 December
// 2026), so a song keeps playing as it did if the defaults ever change: only the choices made
// are saved, and a song with a later version than this is refused. A song saved without one
// follows version 1, songs with takes from before the rules having been trial songs.
inline constexpr int kJoinRules = 1;

// A join in a part: where what plays changes from one source to another, a take or None (zero),
// a gap no take covers being None too. A section's start isn't one.
struct Join
{
    Tick at = 0;
    std::uint32_t outgoing = 0;
    std::uint32_t incoming = 0;

    friend bool operator==(const Join&, const Join&) = default;
};

// The part's joins, in time order.
std::vector<Join> partJoins(const TrackContent& part);

// Where a track's joins are in the song, in time order, for ]j and [j.
std::vector<Tick> joinTimes(const Song& song, TrackId track);

// Whether a rule is chosen at a join, rather than all its defaults.
bool hasChoices(const TrackContent& part, const Join& join);

// Something to choose at a join, for the inspector: a note overlapping one of its pitch across
// it, a pedal either take holds there, or a stream whose value the rules could change there.
struct JoinItem
{
    JoinStream stream;
    JoinRule rule = JoinRule::Retrigger; // chosen, or the default
    bool chosen = false;                 // whether the rule was chosen rather than the default
    // For notes, the two notes' extents.
    Tick outgoingStart = 0;
    Tick outgoingEnd = 0;
    Tick incomingStart = 0;
    Tick incomingEnd = 0;
    // For other streams, the value playing before the join, the incoming take's own there and
    // its first after the join, each where known.
    std::optional<int> carried;
    std::optional<int> entry;
    std::optional<int> next;
    std::optional<Tick> nextAt; // where next is
};

// What can be chosen at a join, notes first by pitch, then pedals, controllers, the program,
// pitch bend and aftertouch. A choice whose notes or values no longer apply is listed while
// the join is, and a controller a ramp covers at the join isn't, as the ramp wins.
std::vector<JoinItem> joinItems(const TrackContent& part, const Join& join);

// Chooses a rule for a stream at a join, the default removing the choice. False if that's what
// it is already.
bool chooseJoinRule(TrackContent& part, const Join& join, JoinStream stream, JoinRule rule);

// Where a join can be moved to (decided 2 December 2026): within the time both its takes
// cover, and short of the joins either side and the ends of the part's ranges. Each limit is
// the earliest or latest tick it can be at, with what sets it, to say so.
struct JoinLimit
{
    enum class Why : std::uint8_t
    {
        IncomingStarts, // the incoming take's start
        OutgoingEnds,   // the outgoing take's end
        JoinBefore,
        JoinAfter,
        PartStarts, // where the first range starts
        PartEnds,   // where the last ends
    };
    Tick at = 0;
    Why why = Why::JoinBefore;
    Tick edge = 0; // what sets it: a take's start or end, a join, or the part's start or end

    friend bool operator==(const JoinLimit&, const JoinLimit&) = default;
};
struct JoinLimits
{
    JoinLimit earliest;
    JoinLimit latest;
};
// Nothing if it isn't one of the part's joins.
std::optional<JoinLimits> joinLimits(const TrackContent& part, const Join& join);
// Moves a join: the outgoing range then ends, and the incoming one starts, there, notes starting
// in the time between changing take, and the choices at the join going with it. False if it
// isn't one of the part's joins, or the time is outside its limits.
bool moveJoin(TrackContent& part, const Join& join, Tick to);
// Removes choices whose join has gone, or whose rule doesn't suit their stream, and puts the
// rest in order. Edits to a part do this, so a choice goes when its join does.
void keepJoinChoices(TrackContent& part);

// Gives a number for a new take, from the song's count.
using NewTakeId = std::function<std::uint32_t()>;

// Applies an edit of the whole projected part, each event going into the take playing at its
// tick (decided 27 November 2026). In a gap no take covers, the take before the gap grows over
// it, or the take after if none comes before; in a part without takes, a new take covers the
// section, `length` long; and where none is chosen, a new take covers that range, chosen there.
// A part left with one take and nothing in it is left empty.
void replacePlayingEvents(TrackContent& part, EventList events, Tick length,
                          const NewTakeId& newId);

// Chooses a source for a range, replacing earlier choices inside it.
void assignTake(TrackContent& part, TakeRange range);

// Selects a take over the span it recorded.
bool chooseTake(Song& song, std::size_t section, TrackId track, std::uint32_t take);

// Makes a take play wherever it covers again, over earlier choices and None (decided 29 November
// 2026: over newer takes too, rather than only clearing the choices). Other takes are left alone.
// False if there's no such take, or it already plays over all its span.
bool restoreTake(Song& song, std::size_t section, TrackId track, std::uint32_t take);

// Turns what the part plays into one take over the section, with a new number, replacing the
// takes it came from; None's ranges become empty. Returns the new take's number, or zero if
// there's no comp to bake: no takes, or one with nothing chosen silent.
std::uint32_t bakeComp(Song& song, std::size_t section, TrackId track);

// Bakes what one track plays over a range of the song, from and to in song time, onto another
// (decided 2 December 2026): in each section it reaches, the destination's part becomes one
// take, with what it played outside the range and the source's events inside, join choices
// applied, and its choices gone. The source's ramps starting in the range go with their events,
// still ramps, replacing the destination's that touch it; the source is left as it was. Returns
// the take's number, one across the sections, or zero if nothing changed, as where the source's
// chord objects in the range would go to a track with a drum map.
std::uint32_t bakeCompToTrack(Song& song, TrackId source, TrackId destination, Tick from, Tick to);

// Discards a take, revealing what it covered: other takes, or silence.
struct Discarded
{
    bool done = false;
    std::optional<std::uint32_t> instead;
};
Discarded discardTake(Song& song, std::size_t section, TrackId track, std::uint32_t take);

// Takes made by hand (agreed 27 November 2026, revised 28 and 29 November 2026 and 1 December
// 2026), each with a new number and colour; copies are chosen where they apply. They work on the
// section-relative range given, and return the new take's number, or zero if there's no such
// section, track, take or range. Commands on a whole take are named for the take, those on what
// plays for the comp (decided 29 November 2026).

// An empty take over the range, to write an alternative part into, not chosen: what played
// there plays on (decided 1 December 2026).
std::uint32_t newTake(Song& song, std::size_t section, TrackId track, Tick from, Tick to);

// A copy of a whole take, every event in its span whether heard or not, chosen over that span.
std::uint32_t duplicateTake(Song& song, std::size_t section, TrackId track, std::uint32_t take);

// One take of what the comp plays over the range, its silences included, keeping the takes it
// came from.
std::uint32_t createTakeFromComp(Song& song, std::size_t section, TrackId track, Tick from,
                                 Tick to);

} // namespace modal::core
