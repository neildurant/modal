// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_finding.hpp>
#include <modal/core/chord_object.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/event.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace modal::core
{

struct LaneChord
{
    Tick start = 0;
    Tick end = 0;
    Chord chord;

    bool operator==(const LaneChord&) const = default;
};

// The chords of one track, for the chord-name lane (decided 21 December 2026): its chord objects
// as written, and between them the chords , h f would find in its notes, as played, a melody or
// bass line kept out where it moves by itself, a bar at a time with the bars either side, each
// note in the bar of its nearest grid line (decided 23 December 2026). One chord found again with
// nothing between is one held. Nothing for a percussion track. `together` says whether a note at a
// tick is struck with one at an earlier tick, as chordwindow does.
std::vector<LaneChord> trackChords(const Song& song, TrackId id,
                                   const std::function<bool(Tick first, Tick tick)>& together,
                                   OwnChords own = {});

// What a track's chords were found from, bar by bar, so that after an edit to its notes only the
// bars the edit could change are found again (decided 23 December 2026).
struct TrackChordBars
{
    struct Bar
    {
        std::vector<Event> notes;           // those in it, by their nearest grid line
        std::vector<Event> held;            // those from before its window, held into it
        std::vector<ChordObject> before;    // chords found in earlier bars reaching into its window
        std::vector<ChordObject> chords;    // those found starting in it
        std::vector<ChordVoicing> voicings; // how each is voiced where it starts
        bool searched = false;              // whether there were notes to search around it
    };
    std::int64_t first = 0; // the bar bars.front() is
    std::vector<Bar> bars;
    std::vector<PedalRegion> pedals;
};

struct TrackChords
{
    std::vector<LaneChord> chords;
    TrackChordBars bars;
    std::size_t searched = 0; // bars searched, rather than kept from before
};

// As trackChords, keeping a bar's chords from `before`, found in the same song but for the
// track's notes, where its notes, its neighbours' and the chords reaching it are unchanged: as
// each bar is found with the bars either side, after the chords before it, a bar further on is
// found again only where the change carries on to it.
TrackChords findTrackChords(const Song& song, TrackId id,
                            const std::function<bool(Tick first, Tick tick)>& together,
                            OwnChords own = {}, const TrackChordBars* before = nullptr);

// What chords are found in, for a caller with notes other than a track's stored ones, as
// harmonyChanges() has: its events, the chord objects among them, the meter, the grid their starts
// go to, and where the song's sections start, its end last. What it refers to must outlast the
// call.
struct ChordSource
{
    const EventList& events;
    std::span<const ChordObject> objects;
    const MeterMap& meter;
    Tick grid = 1;
    std::span<const Tick> sections;
};
TrackChords findTrackChords(const ChordSource& source,
                            const std::function<bool(Tick first, Tick tick)>& together,
                            OwnChords own = {}, const TrackChordBars* before = nullptr);

// Where the harmony changes from one tick up to another, rising, for re-pedalling to follow
// (decided 31 December 2026): where each chord found in the source starts, a chord struck again
// as it was being none, after the one before the stretch where that still sounds as it starts.
// Each is where its first note is played, not its grid line. The sustain already there is
// ignored, as these changes are to decide it.
std::vector<Tick> harmonyChanges(const ChordSource& source, Tick from, Tick to,
                                 const std::function<bool(Tick first, Tick tick)>& together);

// Each track's chords as last found, for the lane to draw without finding them again: a track's
// are found again only when what they're found from changes, its events, chord objects, meter,
// grid or percussion setting, the song's sections or tempo, the chord window or the user's own
// chord names. A few are kept for each track, so undoing an edit finds none again.
class TrackChordCache
{
public:
    std::span<const LaneChord> chords(const Song& song, TrackId id,
                                      std::chrono::milliseconds window, OwnChords own = {});
    // How many times chords have been found rather than kept, for tests.
    std::size_t found() const { return found_; }
    // How many bars have been searched in finding them, for tests.
    std::size_t searched() const { return searched_; }

private:
    struct Entry
    {
        std::shared_ptr<const EventList> events;
        std::vector<ChordObject> objects;
        MeterMap meter;
        std::vector<Tick> sections;
        Tick grid = 0;
        bool percussion = false;
        std::vector<TempoChange> tempo;
        std::chrono::milliseconds window{};
        std::vector<OwnChord> own;
        std::vector<LaneChord> chords;
        TrackChordBars bars;

        bool operator==(const Entry& other) const;
        // Whether all but its notes are the same, so its bars can be kept where they're unchanged.
        bool sameButNotes(const Entry& other) const;
    };
    static constexpr std::size_t kKept = 4;

    std::map<TrackId, std::vector<Entry>> entries_; // each track's, the latest first
    std::size_t found_ = 0;
    std::size_t searched_ = 0;
};

} // namespace modal::core
