// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/edit_target.hpp>

namespace modal::core
{

const EventList& targetEvents(const Song& song, const EditTarget& target)
{
    return song.events(target.track);
}

bool updateTargetEvents(Song& song, const EditTarget& target,
                        const std::function<void(EventList&)>& edit)
{
    return song.updateEvents(target.track, edit);
}

} // namespace modal::core
