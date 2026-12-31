// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_object.hpp>
#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/tempo_map.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

namespace modal::core
{

// A span of a track whose sustain pedal follows its chord changes (agreed 31 December 2026): kept
// as its settings, the pedalling being worked out again whenever the music changes, until it's
// baked into sustain events. It hides the sustain events beneath it, from its start up to its
// end, which come back when it goes or is muted. Spans may touch, the pedalling then running on
// from one to the next, but not overlap.
struct PedalSpan
{
    // What counts as a chord change: the harmony changing, by the chord-name lane's rules, or
    // anything struck, a note on its own included, as re-pedalling takes it.
    enum class Follow : std::uint8_t
    {
        Harmony,
        Struck,
    };

    static constexpr std::chrono::milliseconds kMaxTime{1000}; // either way, for lift and press

    Tick start = 0;  // from its section's start or the song's
    Tick length = 1; // up to its end, not included
    Follow follow = Follow::Harmony;
    // When the pedal lifts and presses again, from each change, earlier being negative.
    std::chrono::milliseconds lift{-10};
    std::chrono::milliseconds press{60};
    // How near notes start to count as struck together. Kept here rather than read from the
    // settings, so that a song sounds the same on every machine.
    std::chrono::milliseconds together{30};
    bool muted = false; // kept but not played, nor hiding the events beneath it

    Tick end() const { return start + length; }
    bool valid() const;
    bool owns(const Event& event) const;
    bool overlaps(const PedalSpan& other) const
    {
        return start < other.end() && other.start < end();
    }

    friend bool operator==(const PedalSpan&, const PedalSpan&) = default;
};

// The music pedalling follows: a track's events and chord objects as they play, quantised if the
// track is, its meter and grid, the song's tempo, and where its sections start, its end last.
// What it refers to must outlast the call.
struct PedalMusic
{
    const EventList& events;
    std::span<const ChordObject> objects;
    const MeterMap& meter;
    Tick grid = 1;
    std::span<const Tick> sections;
    const TempoMap& tempo;
};

// The changes a span follows, rising: those from its start up to its end, after the one before
// it where that still sounds as it starts. Each is where its first note is played, not its grid
// line. The sustain already there is ignored, and so are the user's own chord names, which differ
// between machines.
std::vector<Tick> pedalChanges(const PedalSpan& span, const PedalMusic& music);

// The events with the spans' pedalling in place of the sustain events they hide. The pedal is
// held from each change to the next, through anything unnamed between, and at last until the notes
// end. Spans are in order of start, none overlapping.
EventList withPedalSpans(const PedalMusic& music, std::span<const PedalSpan> spans);

} // namespace modal::core
