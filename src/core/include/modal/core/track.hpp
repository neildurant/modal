// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/drum_map.hpp>
#include <modal/core/event.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/time_offset.hpp>

#include <chrono>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace modal::core
{

// A track's events in send order: by tick, and at the same tick, non-note events (in the
// order added) before notes (in the order added).
class EventList
{
public:
    std::span<const Event> all() const { return events_; }
    std::size_t size() const { return events_.size(); }
    bool empty() const { return events_.empty(); }
    const Event& operator[](std::size_t index) const { return events_[index]; }

    // Events starting in [from, to).
    std::span<const Event> startingIn(Tick from, Tick to) const;

    // Inserts after the events already at its tick that it sorts with: after other non-note
    // events but before notes, or after everything for a note. Returns its index.
    std::size_t insert(Event event);

    void erase(std::size_t index);

    // Mutes or unmutes an event, which keeps its place.
    void setMuted(std::size_t index, bool muted) { events_[index].muted = muted; }

    friend bool operator==(const EventList&, const EventList&) = default;

private:
    std::vector<Event> events_;
};

// Keeps notes of one pitch from overlapping where an added note meets an old one, as the
// editor and the recorder never create overlaps: whichever starts first ends where the other
// starts, and at the same tick the added note replaces the old. Old notes that overlap each
// other, as an imported file's may, are left as they are.
void resolveOverlaps(std::vector<Event>& old, std::vector<Event>& added);

// Events with others added, put in without overlaps (see resolveOverlaps).
EventList merged(const EventList& old, std::vector<Event> added);

// Identifies a track for its whole life, across edits and song snapshots.
struct TrackId
{
    std::uint64_t value;

    friend constexpr auto operator<=>(TrackId, TrackId) = default;
};

// The bank and program a track asks for when playback starts, before its own events. Each is
// sent only if set: unset leaves the choice to the instrument or the track's events, and isn't
// the same as zero.
struct ProgramSetup
{
    std::optional<std::uint8_t> bankMsb; // 0-127, sent as controller 0
    std::optional<std::uint8_t> bankLsb; // 0-127, sent as controller 32
    std::optional<std::uint8_t> program; // 0-127

    bool empty() const { return !bankMsb && !bankLsb && !program; }

    friend bool operator==(const ProgramSetup&, const ProgramSetup&) = default;
};

// What quantising moves: starts, as q does; ends, keeping starts; both; or lengths, rounded to
// whole grid steps, keeping starts.
enum class QuantizeMove : std::uint8_t
{
    Starts,
    Ends,
    Both,
    Lengths,
};

// Quantising a track's notes as it plays, leaving them stored where they are (decided November
// 2026), by the quantise transform's rules, so that committing it gives what was heard. Its
// settings are kept while it's off, to compare the two.
struct PlaybackQuantize
{
    static constexpr int kMinSwing = 25;
    static constexpr int kMaxSwing = 75;

    bool on = false;
    std::optional<NoteFraction> grid; // none for the track's editing grid
    int strength = 100;               // how far towards the line, 0% to 100%
    int swing = 50;                   // 50% straight, 25% to 75%
    QuantizeMove move = QuantizeMove::Starts;

    bool valid() const
    {
        return strength >= 0 && strength <= 100 && swing >= kMinSwing && swing <= kMaxSwing;
    }

    friend bool operator==(const PlaybackQuantize&, const PlaybackQuantize&) = default;
};

// What to move by name, as typed and saved, and the name of each.
std::optional<QuantizeMove> quantizeMove(std::string_view name);
std::string_view quantizeMoveName(QuantizeMove move);

// What the piano roll's lane below the notes shows (decided 15 November 2026): the notes'
// velocities, a controller's values, pitch bend or channel pressure (aftertouch); or the song's
// tempo, the conductor's (decided 8 December 2026), which no track's events are on.
struct Lane
{
    enum class Kind : std::uint8_t
    {
        Velocity,
        Controller,
        PitchBend,
        Pressure,
        Tempo,
    };
    Kind kind = Kind::Velocity;
    std::uint8_t controller = 0; // for a controller

    // Whether an event is one the lane shows, its value there, and that value set, for a
    // controller, pitch bend or pressure lane; and the values it can have.
    bool shows(const EventData& data) const;
    int value(const EventData& data) const;
    void setValue(EventData& data, int value) const;
    int lowest() const { return kind == Kind::PitchBend ? PitchBend::kMin : 0; }
    int highest() const { return kind == Kind::PitchBend ? PitchBend::kMax : 127; }

    friend bool operator==(const Lane&, const Lane&) = default;
};

// How tall a track's lane is in the piano roll (decided 17 November 2026): its usual three
// rows, or a quarter or a half of the notes' and lane's height, for precise work; , c h steps
// through them. A song file writes them as rows, quarter and half.
enum class LaneHeight : std::uint8_t
{
    Rows,
    Quarter,
    Half,
};
std::string_view toString(LaneHeight height);
std::optional<LaneHeight> parseLaneHeight(std::string_view text);

// A lane as a song file and the prompt write it, velocity, cc74, bend, pressure or tempo; and
// read back, taking vel, a controller's number alone, pitchbend and aftertouch too, in any case.
std::string toString(const Lane& lane);
std::optional<Lane> parseLane(std::string_view text);

// Where another track's notes show as ghosts when that's a percussion track: in a band of their
// own, a row for each drum, or at their pitches (agreed 28 December 2026).
enum class GhostPercussion : std::uint8_t
{
    Band,
    Pitches,
};

// A track's settings. Its meter and events are held by the song's sections.
class Track
{
public:
    static constexpr int kMinChannel = 1;
    static constexpr int kMaxChannel = 16;
    static constexpr int kMaxTranspose = 127; // semitones either way
    static constexpr int kMaxVelocityOffset = 127;
    static constexpr auto kMaxTimeOffset = TimeOffset::kMaxMilliseconds;
    static constexpr NoteFraction kDefaultGrid{1, 16};
    static constexpr std::uint8_t kDefaultVelocity = 100;

    explicit Track(TrackId id);

    TrackId id() const { return id_; }
    Track withId(TrackId id) const
    {
        auto copy = *this;
        copy.id_ = id;
        return copy;
    }

    std::string name;
    std::string port; // output port name, resolved through the machine's port aliases
    // The input port: empty for the machine's default input, kAllInputs for every open input,
    // otherwise only the named port.
    std::string input;
    static constexpr std::string_view kAllInputs = "*";
    int channel = kMinChannel;
    bool mute = false;
    bool solo = false;
    bool arm = false;
    bool thru = true;       // while armed, send MIDI input on to the track's port and channel
    bool chaseNotes = true; // off for drums and other sounds where a late attack sounds wrong
    ProgramSetup programSetup;
    // Its notes are drums rather than pitches, so what reads or changes harmony leaves them out
    // (decided 20 December 2026). A first drum map turns it on (see Song::updateTrack), and it
    // can be on without one, or off with one that names a sampler's key switches.
    bool percussion = false;
    std::optional<DrumMap> drumMap; // no map unless explicitly chosen; saved with the track

    // Turns percussion on or off, and chasing the other way with it, as each kind of track
    // usually wants (decided after use, 20 December 2026); chasing can be set on its own after.
    void setPercussion(bool on)
    {
        if (on != percussion)
        {
            chaseNotes = !on;
        }
        percussion = on;
    }

    // Where voice-leading keeps this track's chords, as an instrument has a range that suits it
    // (decided 30 December 2026): those led nearest the one before, and no others.
    PitchRange leadingRange;

    // Applied at playback only; the stored events never change.
    int transpose = 0;
    int velocityOffset = 0;
    TimeOffset timeOffset{}; // negative sends early
    PlaybackQuantize quantize;

    // For editing (decided for milestone 5): the piano roll's grid, and the default note new
    // notes take, after Sequencer Plus Gold. The default length follows the grid until set.
    NoteFraction grid = kDefaultGrid;
    std::optional<NoteFraction> noteLength;
    std::uint8_t noteVelocity = kDefaultVelocity;
    // What its lane in the piano roll shows, kept with it as its grid is, and how tall.
    Lane lane;
    LaneHeight laneHeight = LaneHeight::Rows;
    // The tracks shown as ghosts behind it in the piano roll, by ID, none twice. The song keeps
    // them to tracks it has, other than this one.
    std::vector<TrackId> ghosts;
    // How percussion tracks among them show, by the kind of track this is until it's chosen.
    std::optional<GhostPercussion> ghostPercussion;

    GhostPercussion ghostPercussionShown() const
    {
        return ghostPercussion.value_or(percussion ? GhostPercussion::Pitches
                                                   : GhostPercussion::Band);
    }

    NoteFraction defaultLength() const { return noteLength.value_or(grid); }

    // Whether channel and the playback settings are in range.
    bool hasValidSettings(Ppqn ppqn = kPpqn) const;

    friend bool operator==(const Track&, const Track&) = default;

private:
    TrackId id_;
};

} // namespace modal::core
