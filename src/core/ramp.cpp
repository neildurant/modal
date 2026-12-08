// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/ramp.hpp>
#include <modal/core/transforms.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>
#include <ranges>
#include <utility>

namespace modal::core
{

namespace
{

constexpr std::array<std::pair<ControllerRamp::Shape, std::string_view>, 4> kShapes{{
    {ControllerRamp::Shape::Linear, "linear"},
    {ControllerRamp::Shape::Curve, "curve"},
    {ControllerRamp::Shape::SCurve, "scurve"},
    {ControllerRamp::Shape::EqualPower, "equalpower"},
}};

EventData dataOf(const Lane& lane, int value)
{
    switch (lane.kind)
    {
    case Lane::Kind::PitchBend:
        return PitchBend{static_cast<std::int16_t>(value)};
    case Lane::Kind::Pressure:
        return ChannelPressure{static_cast<std::uint8_t>(value)};
    case Lane::Kind::Controller:
    case Lane::Kind::Velocity:
    case Lane::Kind::Tempo:
        break;
    }
    return ControlChange{lane.controller, static_cast<std::uint8_t>(value)};
}

// How far a shape has gone from one value to the other at a fraction of the way, from 0 to 1.
double shapedFraction(ControllerRamp::Shape shape, int amount, bool rising, double x)
{
    using Shape = ControllerRamp::Shape;
    switch (shape)
    {
    case Shape::Linear:
        break;
    case Shape::Curve:
    {
        // Up to the fourth power either way.
        const double power = 1.0 + 3.0 * std::abs(amount) / ControllerRamp::kMaxAmount;
        return amount >= 0 ? std::pow(x, power) : 1.0 - std::pow(1.0 - x, power);
    }
    case Shape::SCurve:
        return (1.0 - std::cos(std::numbers::pi * x)) / 2.0;
    case Shape::EqualPower:
        // Rising as a fade in's gain, falling as a fade out's.
        return rising ? std::sin(x * std::numbers::pi / 2.0)
                      : 1.0 - std::cos(x * std::numbers::pi / 2.0);
    }
    return x;
}

// How far a ramp from a start through a length has gone at a tick, from 0 to 1.
double fractionAt(Tick start, Tick length, Tick tick)
{
    return std::clamp(static_cast<double>(tick - start) / static_cast<double>(length), 0.0, 1.0);
}

} // namespace

bool rampable(const Lane& lane)
{
    switch (lane.kind)
    {
    case Lane::Kind::Controller:
        return isThinnable(lane.controller);
    case Lane::Kind::PitchBend:
    case Lane::Kind::Pressure:
        return true;
    case Lane::Kind::Velocity:
    case Lane::Kind::Tempo:
        break;
    }
    return false;
}

bool ControllerRamp::valid() const
{
    const auto inLane = [this](int value)
    { return value >= lane.lowest() && value <= lane.highest(); };
    return rampable(lane) && start >= 0 && length > 0 && inLane(from) && inLane(to) &&
           amount >= -kMaxAmount && amount <= kMaxAmount && density >= 1 && density <= kMaxDensity;
}

bool ControllerRamp::owns(const Event& event) const
{
    return event.tick >= start && event.tick <= end() && lane.shows(event.data);
}

bool ControllerRamp::collides(const ControllerRamp& other) const
{
    const bool sameStream =
        lane.kind == other.lane.kind &&
        (lane.kind != Lane::Kind::Controller || lane.controller == other.lane.controller);
    return sameStream && !(end() < other.start || other.end() < start);
}

double ControllerRamp::valueAt(Tick tick) const
{
    return from +
           (to - from) * shapedFraction(shape, amount, to >= from, fractionAt(start, length, tick));
}

bool TempoRamp::valid() const
{
    return start >= 0 && length > 0 && from.isValid() && to.isValid() &&
           shape != Shape::EqualPower && amount >= -ControllerRamp::kMaxAmount &&
           amount <= ControllerRamp::kMaxAmount && density >= 1 &&
           density <= ControllerRamp::kMaxDensity;
}

double TempoRamp::bpmAt(Tick tick) const
{
    const double first = from.bpm();
    const double last = to.bpm();
    return first + (last - first) * shapedFraction(shape, amount, last >= first,
                                                   fractionAt(start, length, tick));
}

std::vector<TempoChange> tempoRampChanges(const TempoRamp& ramp, Ppqn ppqn)
{
    std::vector<TempoChange> changes;
    const auto add = [&](Tick tick, Tempo tempo, bool always)
    {
        if (!changes.empty() && changes.back().tick == tick)
        {
            // Steps finer than a tick, as at a low PPQN.
            if (always)
            {
                changes.back().tempo = tempo;
            }
            return;
        }
        if (!always && !changes.empty() && changes.back().tempo == tempo)
        {
            return;
        }
        changes.push_back({tick, tempo});
    };
    const Tick quarter = ppqn.quarter();
    for (std::int64_t k = 0;; ++k)
    {
        const Tick tick = ramp.start + k * quarter / ramp.density;
        if (tick >= ramp.end())
        {
            break;
        }
        add(tick, k == 0 ? ramp.from : Tempo::fromBpm(ramp.bpmAt(tick)), k == 0);
    }
    add(ramp.end(), ramp.to, true);
    return changes;
}

std::vector<TempoChange> withTempoRamps(std::span<const TempoChange> source,
                                        std::span<const TempoRamp> ramps, Ppqn ppqn)
{
    std::vector<TempoChange> changes;
    for (const auto& change : source)
    {
        if (std::ranges::none_of(ramps,
                                 [&](const TempoRamp& ramp) { return ramp.owns(change.tick); }))
        {
            changes.push_back(change);
        }
    }
    for (const auto& ramp : ramps)
    {
        std::ranges::copy(tempoRampChanges(ramp, ppqn), std::back_inserter(changes));
    }
    std::ranges::stable_sort(changes, {}, &TempoChange::tick);
    return changes;
}

std::string_view toString(ControllerRamp::Shape shape)
{
    for (const auto& [each, name] : kShapes)
    {
        if (each == shape)
        {
            return name;
        }
    }
    return "linear";
}

std::optional<ControllerRamp::Shape> parseRampShape(std::string_view text)
{
    for (const auto& [shape, name] : kShapes)
    {
        if (text == name)
        {
            return shape;
        }
    }
    return std::nullopt;
}

std::vector<Event> rampEvents(const ControllerRamp& ramp, Ppqn ppqn)
{
    std::vector<Event> events;
    const auto add = [&](Tick tick, int value, bool always)
    {
        if (!events.empty() && events.back().tick == tick)
        {
            // Steps finer than a tick, as at a low PPQN.
            if (always)
            {
                events.back().data = dataOf(ramp.lane, value);
            }
            return;
        }
        if (!always && !events.empty() && ramp.lane.value(events.back().data) == value)
        {
            return;
        }
        events.push_back({.tick = tick, .data = dataOf(ramp.lane, value), .muted = ramp.muted});
    };
    const auto rounded = [&](Tick tick)
    {
        return std::clamp(static_cast<int>(std::lround(ramp.valueAt(tick))), ramp.lane.lowest(),
                          ramp.lane.highest());
    };
    const Tick quarter = ppqn.quarter();
    for (std::int64_t k = 0;; ++k)
    {
        const Tick tick = ramp.start + k * quarter / ramp.density;
        if (tick >= ramp.end())
        {
            break;
        }
        add(tick, rounded(tick), k == 0);
    }
    add(ramp.end(), ramp.to, true);
    return events;
}

bool ownedByRamp(const Event& event, std::span<const ControllerRamp> ramps)
{
    return std::ranges::any_of(ramps, [&](const ControllerRamp& ramp) { return ramp.owns(event); });
}

std::size_t leaveOutRampPoints(std::vector<Event>& events, std::span<const ControllerRamp> ramps)
{
    std::size_t owning = 0;
    for (const auto& ramp : ramps)
    {
        owning += std::erase_if(events, [&](const Event& event) { return ramp.owns(event); }) > 0;
    }
    return owning;
}

EventList withRamps(const EventList& source, std::span<const ControllerRamp> ramps, Ppqn ppqn)
{
    EventList events;
    for (const auto& event : source.all())
    {
        if (!ownedByRamp(event, ramps))
        {
            events.insert(event);
        }
    }
    for (const auto& ramp : ramps)
    {
        for (auto& event : rampEvents(ramp, ppqn))
        {
            events.insert(std::move(event));
        }
    }
    return events;
}

std::optional<std::size_t> changedRampPoints(const EventList& before, const EventList& after,
                                             std::span<const ControllerRamp> ramps)
{
    for (std::size_t i = 0; i < ramps.size(); ++i)
    {
        const auto owned = [&](const Event& event) { return ramps[i].owns(event); };
        if (!std::ranges::equal(before.all() | std::views::filter(owned),
                                after.all() | std::views::filter(owned)))
        {
            return i;
        }
    }
    return std::nullopt;
}

} // namespace modal::core
