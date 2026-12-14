// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace modal::core
{

// Merging tracks (decided 8 December 2026): what each source performs goes into a target track,
// the sources left as they were.

// What a merge would ask about for one source: the playback settings it differs from the target
// in, which a merge can make it sound as it did through, and whether both have drum maps that
// differ, whose names may not match. Channel and port aren't compared, as moving notes to
// another sound is what a merge is for.
struct MergeDifference
{
    TrackId source;
    bool transpose = false;
    bool velocity = false;
    bool timeOffset = false;
    bool quantize = false;
    bool drumMap = false;

    bool settings() const { return transpose || velocity || timeOffset || quantize; }
};

// The sources that differ from the target in something to ask about, in the order given.
std::vector<MergeDifference> mergeDifferences(const Song& song, std::span<const TrackId> sources,
                                              TrackId target);

enum class MergeSound : std::uint8_t
{
    AsStored,   // the events as the sources hold them, the target's settings then applying
    AsOnSource, // each source's settings, less the target's, put into its events first
};

struct MergeRefusal
{
    TrackId track; // the source at fault, or the target
    Tick at = 0;
    std::string reason;
};

struct Merged
{
    std::size_t events = 0; // put into the target, ramps' points aside
    std::size_t ramps = 0;
    std::size_t chords = 0;        // chord objects
    std::size_t leftInPlace = 0;   // notes a source's quantise left where they're stored
    bool quantizeFallback = false; // a source's quantise playing it as stored, as playback does
};

// Merges what each source performs, the join rules applied, into the target, as an overdub
// would: into the take playing at each place, notes of a pitch meeting one already there by the
// rule `p` follows, one source after another. Muted events stay muted, and a source's ramps
// and chord objects come as themselves. With AsOnSource, a source's events are transposed, offset
// in velocity and moved in time by its settings less the target's, its quantise applied first where
// it's on, so they sound through the target's settings as they did; the target's quantise then
// applies too. Refused, leaving the song as it was, for an unknown or repeated track, the target
// among the sources, a pitch or time out of range, or a ramp meeting one of its controller on the
// target.
std::variant<Merged, MergeRefusal> mergeTracks(Song& song, std::span<const TrackId> sources,
                                               TrackId target, MergeSound sound);

} // namespace modal::core
