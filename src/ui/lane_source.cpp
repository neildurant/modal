// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/lane_source.hpp>

#include <algorithm>
#include <cmath>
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

ConductorLaneSource::ConductorLaneSource(const core::Song& song, EditSong edit, Refuse refuse)
    : song_{song}
    , edit_{std::move(edit)}
    , refuse_{std::move(refuse)}
{
    // As written: the muted too, grey, and the ramps' (decided 9 December 2026).
    const auto written = song_.writtenTempo();
    for (std::size_t i = 0; i < written.size(); ++i)
    {
        points_.push_back({.tick = written[i].change.tick,
                           .value = valueOf(written[i].change.tempo),
                           .place = 0,
                           .muted = written[i].change.muted,
                           .owned = written[i].ramp.has_value(),
                           .index = i});
    }
}

int ConductorLaneSource::valueOf(core::Tempo tempo)
{
    return static_cast<int>(std::lround(tempo.bpm() * kUnit));
}

core::Tempo ConductorLaneSource::tempoOf(int value)
{
    return core::Tempo::fromBpm(static_cast<double>(value) / kUnit);
}

int ConductorLaneSource::limit(int value) const
{
    return std::clamp(value, lowest(), highest());
}

int ConductorLaneSource::rest() const
{
    return valueOf(core::kDefaultTempo); // never wanted, a song's tempo starting at its start
}

std::pair<int, int> ConductorLaneSource::scale() const
{
    // 0 to 200 BPM, as most music falls within it, growing in steps of 50 to fit a faster
    // tempo in the song (decided 8 December 2026).
    constexpr int kStep = 50 * kUnit;
    int top = 200 * kUnit;
    for (const auto& point : points_)
        top = std::max(top, (point.value + kStep - 1) / kStep * kStep);
    return {0, top};
}

std::string ConductorLaneSource::text(int value) const
{
    return bpmText(value);
}

core::ControllerRamp ConductorLaneSource::laneRamp(const core::TempoRamp& ramp)
{
    core::ControllerRamp result;
    result.lane.kind = core::Lane::Kind::Tempo;
    result.start = ramp.start;
    result.length = ramp.length;
    result.from = valueOf(ramp.from);
    result.to = valueOf(ramp.to);
    result.shape = ramp.shape;
    result.amount = ramp.amount;
    result.density = ramp.density;
    result.muted = ramp.muted;
    return result;
}

core::TempoRamp ConductorLaneSource::tempoRamp(const core::ControllerRamp& ramp,
                                               const core::TempoRamp* before)
{
    const auto tempo = [&](int value, core::Tempo was)
    { return before != nullptr && valueOf(was) == value ? was : tempoOf(value); };
    core::TempoRamp result;
    result.start = ramp.start;
    result.length = ramp.length;
    result.from = tempo(ramp.from, before != nullptr ? before->from : core::Tempo{});
    result.to = tempo(ramp.to, before != nullptr ? before->to : core::Tempo{});
    result.shape = ramp.shape;
    result.amount = ramp.amount;
    result.density = ramp.density;
    result.muted = ramp.muted;
    return result;
}

std::string ConductorLaneSource::bpmText(int value)
{
    // 120, 96.5, 96.25: the hundredths only where there are any.
    auto result = std::to_string(value / kUnit);
    if (const int hundredths = value % kUnit; hundredths != 0)
    {
        result += hundredths % 10 == 0
                      ? "." + std::to_string(hundredths / 10)
                      : (hundredths < 10 ? ".0" : ".") + std::to_string(hundredths);
    }
    return result;
}

bool ConductorLaneSource::matches(const core::EventQuery&, const Point&) const
{
    return false; // a search finds events, which the tempo isn't
}

bool ConductorLaneSource::sectionStart(core::Tick tick) const
{
    for (std::size_t i = 0; i < song_.sections().size(); ++i)
    {
        if (song_.sectionStart(i) == tick)
            return true;
    }
    return false;
}

bool ConductorLaneSource::inRamp(core::Tick tick) const
{
    return std::ranges::any_of(song_.tempoRamps(),
                               [&](const core::TempoRamp& ramp) { return ramp.owns(tick); });
}

std::optional<std::string> ConductorLaneSource::refusal(const Edit& edit) const
{
    for (const auto index : edit.removed)
    {
        if (points_[index].owned)
            return "That tempo change is a ramp's, made and changed with it";
        if (sectionStart(points_[index].tick))
            return "A section's own tempo at its start can be changed, but not deleted";
    }
    for (const auto& change : edit.changed)
    {
        const auto& point = points_[change.index];
        if (point.owned)
            return "That tempo change is a ramp's, made and changed with it";
        if (change.tick != point.tick && sectionStart(point.tick))
            return "A section's own tempo stays at its start";
        if (inRamp(change.tick))
            return "That's inside a tempo ramp, which makes the tempo there";
    }
    for (const auto& [tick, value] : edit.added)
    {
        if (inRamp(tick))
            return "That's inside a tempo ramp, which makes the tempo there";
    }
    return std::nullopt;
}

bool ConductorLaneSource::apply(std::string title, const Edit& edit,
                                std::string_view mergeKey) const
{
    if (!edit_)
        return false;
    if (const auto why = refusal(edit))
    {
        if (refuse_)
            refuse_(*why);
        return false;
    }
    // Those moved or removed taken out first, so one moved onto another's old place stays; a
    // muted change stays muted as it's changed.
    std::vector<core::Tick> removed;
    std::vector<core::TempoChange> set;
    for (const auto index : edit.removed)
        removed.push_back(points_[index].tick);
    for (const auto& change : edit.changed)
    {
        const auto& point = points_[change.index];
        if (change.tick != point.tick)
            removed.push_back(point.tick);
        set.push_back({change.tick, tempoOf(limit(change.value)), point.muted});
    }
    for (const auto& [tick, value] : edit.added)
        set.push_back({tick, tempoOf(limit(value))});
    return edit_(
        std::move(title),
        [&](core::Song& song)
        {
            song.updateTempoChanges(
                [&](std::vector<core::TempoChange>& changes)
                {
                    std::erase_if(changes, [&](const core::TempoChange& c)
                                  { return std::ranges::find(removed, c.tick) != removed.end(); });
                    changes.insert(changes.end(), set.begin(), set.end());
                });
        },
        mergeKey);
}

} // namespace modal::ui
