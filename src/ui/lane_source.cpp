// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/lane_source.hpp>

#include <algorithm>
#include <ranges>

namespace modal::ui
{

const LaneSource::Point* LaneSource::point(std::size_t index) const
{
    const auto all = points();
    const auto it = std::ranges::lower_bound(all, index, {}, &Point::index);
    return it != all.end() && it->index == index ? &*it : nullptr;
}

TrackLaneSource::TrackLaneSource(std::shared_ptr<const core::EventList> events, core::Lane lane,
                                 std::span<const core::ControllerRamp> ramps, core::Ppqn ppqn,
                                 EditEvents edit)
    : events_{std::move(events)}
    , lane_{lane}
    , ppqn_{ppqn}
    , edit_{std::move(edit)}
{
    const auto all = events_->all();
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        const auto& event = all[i];
        if (!lane_.shows(event.data))
            continue;
        const auto* note = std::get_if<core::Note>(&event.data);
        points_.push_back({.tick = event.tick,
                           .value = lane_.value(event.data),
                           .place = note != nullptr ? note->pitch : std::uint8_t{0},
                           .muted = event.muted,
                           .owned = core::ownedByRamp(event, ramps),
                           .index = i});
    }
}

int TrackLaneSource::limit(int value) const
{
    // As setting it in an event keeps it: a velocity from 1, as a note's can't be 0.
    const int low = lane_.kind == core::Lane::Kind::Velocity ? 1 : lane_.lowest();
    return std::clamp(value, low, lane_.highest());
}

int TrackLaneSource::rest() const
{
    // The middle of a controller's range, and pitch bend's and pressure's rest.
    return lane_.kind == core::Lane::Kind::Controller ? 64 : 0;
}

bool TrackLaneSource::matches(const core::EventQuery& query, const Point& point) const
{
    return core::matches(query, (*events_)[point.index].data, ppqn_);
}

bool TrackLaneSource::apply(std::string title, const Edit& edit, std::string_view mergeKey) const
{
    if (!edit_)
        return false;
    const auto& events = *events_;
    std::vector<std::size_t> erased = edit.removed;
    std::vector<core::Event> put;
    for (const auto& change : edit.changed)
    {
        erased.push_back(change.index);
        auto event = events[change.index];
        event.tick = change.tick;
        lane_.setValue(event.data, change.value);
        put.push_back(event);
    }
    for (const auto& [tick, value] : edit.added)
    {
        core::EventData data = core::ChannelPressure{0};
        if (lane_.kind == core::Lane::Kind::Controller)
            data = core::ControlChange{lane_.controller, 0};
        else if (lane_.kind == core::Lane::Kind::PitchBend)
            data = core::PitchBend{0};
        lane_.setValue(data, value);
        put.push_back({tick, data});
    }
    // Taken out from the last, so the earlier indices stay put, then put back.
    std::ranges::sort(erased, std::greater{});
    return edit_(
        std::move(title),
        [&](core::EventList& list)
        {
            for (const auto i : erased)
                list.erase(i);
            for (const auto& event : put)
                list.insert(event);
        },
        mergeKey);
}

} // namespace modal::ui
