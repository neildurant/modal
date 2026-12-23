// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chords.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <chrono>
#include <cstddef>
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

        bool operator==(const Entry& other) const;
    };
    static constexpr std::size_t kKept = 4;

    std::map<TrackId, std::vector<Entry>> entries_; // each track's, the latest first
    std::size_t found_ = 0;
};

} // namespace modal::core
