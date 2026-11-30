// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace modal::core
{

// One take of a track's part, by its section's id, which edits keep, and its number.
struct TakeRef
{
    std::uint64_t section;
    std::uint32_t take;

    friend bool operator==(const TakeRef&, const TakeRef&) = default;
};

// What an editor reads and edits on a track: what the track plays, its comp across the sections,
// or one take's events, all of them, heard or not (agreed 29 November 2026), each in song time.
// Editors read and write their events through it rather than through the song's track directly,
// so what they edit is explicit (decided 29 November 2026, rather than a document layer showing
// editors a different song and writing their edits back).
struct EditTarget
{
    explicit EditTarget(TrackId track, std::optional<TakeRef> take = std::nullopt)
        : track{track}
        , take{take}
    {
    }

    TrackId track;
    std::optional<TakeRef> take;

    friend bool operator==(const EditTarget&, const EditTarget&) = default;
};

// The index of the section with an id, or none if it's gone.
std::optional<std::size_t> sectionWithId(const Song& song, std::uint64_t id);

// A take target's take and its section's index, or none for the comp or a take that's gone.
struct TargetTake
{
    std::size_t section;
    const Take* take;
};
std::optional<TargetTake> targetTake(const Song& song, const EditTarget& target);

// The time a take target's events can be in, in song time: its take's span. None for the comp.
std::optional<std::pair<Tick, Tick>> targetSpan(const Song& song, const EditTarget& target);

// An immutable read of the target's events in song time, empty for a take that's gone. The
// result owns its list, so references and spans into it last as long as the read is kept.
std::shared_ptr<const EventList> targetEvents(const Song& song, const EditTarget& target);

// Edits the target's events, in song time, as Song::updateEvents does for the comp. False if the
// track or take is gone, or for a take, if an event would start outside its span.
bool updateTargetEvents(Song& song, const EditTarget& target,
                        const std::function<void(EventList&)>& edit);

} // namespace modal::core
