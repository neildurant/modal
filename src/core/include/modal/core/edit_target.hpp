// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/track.hpp>

#include <functional>

namespace modal::core
{

// What an editor reads and edits on a track: what the track plays, its comp across the sections,
// in song time. Editors read and write their events through it rather than through the song's
// track directly, so what they edit is explicit (decided 29 November 2026, rather than a document
// layer showing editors a different song and writing their edits back).
struct EditTarget
{
    TrackId track;

    friend bool operator==(const EditTarget&, const EditTarget&) = default;
};

// The target's events, in song time.
const EventList& targetEvents(const Song& song, const EditTarget& target);

// Edits the target's events, in song time, as Song::updateEvents does for the comp. False if the
// track is gone.
bool updateTargetEvents(Song& song, const EditTarget& target,
                        const std::function<void(EventList&)>& edit);

} // namespace modal::core
