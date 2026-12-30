// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/transforms.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace modal::core
{

namespace
{

struct Entry
{
    Event event;
    bool changed = false;
    std::size_t from = 0; // its index in the events
};

Tick endOf(const Event& event)
{
    return event.tick + std::max<Tick>(std::get<Note>(event.data).duration, 1);
}

// The events with those taken replaced by their changed selves, in the same order; refused
// where notes of a pitch would overlap and one of them was changed. With trim, a note run into
// the next of its pitch ends where that starts.
std::variant<std::vector<Entry>, Refusal> finishEntries(const EventList& events,
                                                        std::span<const std::size_t> which,
                                                        std::span<const Event> changed, bool trim)
{
    std::vector<Entry> all;
    all.reserve(events.size());
    std::size_t taken = 0;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (taken < which.size() && which[taken] == i)
        {
            all.push_back({changed[taken], changed[taken] != events[i], i});
            ++taken;
        }
        else
        {
            all.push_back({events[i], false, i});
        }
    }

    std::vector<std::size_t> notes;
    for (std::size_t k = 0; k < all.size(); ++k)
    {
        if (all[k].event.isNote())
        {
            notes.push_back(k);
        }
    }
    const auto pitch = [&](std::size_t k) { return std::get<Note>(all[k].event.data).pitch; };
    std::ranges::stable_sort(notes,
                             [&](std::size_t a, std::size_t b)
                             {
                                 return std::pair{pitch(a), all[a].event.tick} <
                                        std::pair{pitch(b), all[b].event.tick};
                             });
    for (std::size_t n = 1; n < notes.size(); ++n)
    {
        auto& a = all[notes[n - 1]];
        auto& b = all[notes[n]];
        if (pitch(notes[n - 1]) != pitch(notes[n]) || !(a.changed || b.changed) ||
            endOf(a.event) <= b.event.tick)
        {
            continue;
        }
        if (trim && a.event.tick < b.event.tick)
        {
            std::get<Note>(a.event.data).duration = b.event.tick - a.event.tick;
            a.changed = true;
            continue;
        }
        const auto& [mine, theirs] = b.changed ? std::pair{b, a} : std::pair{a, b};
        return Refusal{Refusal::Reason::Overlap, mine.event, theirs.event};
    }

    std::ranges::stable_sort(all, {}, [](const Entry& e) { return e.event.tick; });
    return all;
}

Transformed finish(const EventList& events, std::span<const std::size_t> which,
                   std::span<const Event> changed, bool trim)
{
    auto entries = finishEntries(events, which, changed, trim);
    if (const auto* refusal = std::get_if<Refusal>(&entries))
    {
        return *refusal;
    }
    EventList result;
    for (auto& entry : std::get<std::vector<Entry>>(entries))
    {
        result.insert(std::move(entry.event));
    }
    return result;
}

std::vector<Event> takenEvents(const EventList& events, std::span<const std::size_t> which)
{
    std::vector<Event> taken;
    taken.reserve(which.size());
    for (const auto i : which)
    {
        taken.push_back(events[i]);
    }
    return taken;
}

std::uint8_t clampedVelocity(std::int64_t velocity)
{
    return static_cast<std::uint8_t>(std::clamp<std::int64_t>(velocity, 1, 127));
}

std::uint8_t limited(double velocity, VelocityLimits limits)
{
    const auto floor = std::clamp(limits.floor, 1, 127);
    return static_cast<std::uint8_t>(std::clamp<std::int64_t>(std::llround(velocity), floor, 127));
}

// The soft knee towards the top, as a curve from a velocity with no limit to one under 127,
// the same below the knee, and its inverse; the bottom's mirrors it above the floor.
double kneeTop(double u)
{
    const double start = 127.0 - kVelocityKnee;
    return u <= start ? u : start + kVelocityKnee * (1.0 - std::exp(-(u - start) / kVelocityKnee));
}

double unkneeTop(double v)
{
    const double start = 127.0 - kVelocityKnee;
    v = std::min(v, 126.5); // 127 itself as just under, to come back from
    return v <= start ? v : start - kVelocityKnee * std::log(1.0 - (v - start) / kVelocityKnee);
}

double kneeBottom(double u, double floor)
{
    const double start = floor + kVelocityKnee;
    return u >= start ? u : start - kVelocityKnee * (1.0 - std::exp(-(start - u) / kVelocityKnee));
}

double unkneeBottom(double v, double floor)
{
    const double start = floor + kVelocityKnee;
    v = std::max(v, floor + 0.5);
    return v >= start ? v : start + kVelocityKnee * std::log(1.0 - (start - v) / kVelocityKnee);
}

template <typename Change>
Transformed changeNotes(const EventList& events, std::span<const std::size_t> which, Change change)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        if (auto* note = std::get_if<Note>(&event.data))
        {
            note->velocity = change(*note, event.tick);
        }
    }
    return finish(events, which, changed, false);
}

std::optional<int> number(std::string_view text)
{
    int value = 0;
    const auto* last = text.data() + text.size();
    const auto [end, error] = std::from_chars(text.data(), last, value);
    if (text.empty() || error != std::errc{} || end != last)
    {
        return std::nullopt;
    }
    return value;
}

std::string_view trimmed(std::string_view text)
{
    while (!text.empty() && text.front() == ' ')
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ')
    {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace

Transformed transpose(const EventList& events, std::span<const std::size_t> which, int semitones)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr)
        {
            continue;
        }
        const int to = note->pitch + semitones;
        if (to > 127 || to < 0)
        {
            return Refusal{to > 127 ? Refusal::Reason::AboveHighest : Refusal::Reason::BelowLowest,
                           event, std::nullopt};
        }
        note->pitch = static_cast<std::uint8_t>(to);
    }
    return finish(events, which, changed, false);
}

namespace
{

Transformed repitched(const EventList& events, std::span<const std::size_t> which,
                      const std::function<int(int)>& to)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr)
        {
            continue;
        }
        const int pitch = to(note->pitch);
        if (pitch > 127 || pitch < 0)
        {
            return Refusal{pitch > 127 ? Refusal::Reason::AboveHighest
                                       : Refusal::Reason::BelowLowest,
                           event, std::nullopt};
        }
        note->pitch = static_cast<std::uint8_t>(pitch);
    }
    return finish(events, which, changed, false);
}

} // namespace

Transformed transposeInKey(const EventList& events, std::span<const std::size_t> which,
                           const Key& key, int degrees)
{
    return repitched(events, which,
                     [&](int pitch)
                     {
                         const auto at = key.place(pitch);
                         return key.pitchOf(at.degree + degrees) + at.above;
                     });
}

Transformed invertInKey(const EventList& events, std::span<const std::size_t> which, const Key& key,
                        int pivot)
{
    const auto about = key.place(pivot).degree;
    return repitched(events, which,
                     [&](int pitch)
                     {
                         const auto at = key.place(pitch);
                         return key.pitchOf(2 * about - at.degree) + at.above;
                     });
}

Transformed changeMode(const EventList& events, std::span<const std::size_t> which, const Key& from,
                       const Key& to)
{
    return repitched(events, which, [&](int pitch) { return pitchInMode(pitch, from, to); });
}

Transformed invert(const EventList& events, std::span<const std::size_t> which, int pivot)
{
    return repitched(events, which, [&](int pitch) { return 2 * pivot - pitch; });
}

Transformed retrograde(const EventList& events, std::span<const std::size_t> which,
                       std::optional<std::pair<Tick, Tick>> around)
{
    std::optional<Tick> first;
    std::optional<Tick> last;
    if (around)
    {
        first = around->first;
        last = around->second;
    }
    for (const auto i : which)
    {
        if (events[i].isNote())
        {
            first = std::min(first.value_or(events[i].tick), events[i].tick);
            last = std::max(last.value_or(endOf(events[i])), endOf(events[i]));
        }
    }
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        if (event.isNote())
        {
            event.tick = *first + *last - endOf(event);
        }
    }
    return finish(events, which, changed, false);
}

Transformed shift(const EventList& events, std::span<const std::size_t> which, Tick by, Tick end,
                  bool notesOnly)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        if (notesOnly && !event.isNote())
        {
            continue;
        }
        const auto was = event;
        event.tick += by;
        if (event.tick < 0 || event.tick >= end)
        {
            return Refusal{event.tick < 0 ? Refusal::Reason::BeforeStart : Refusal::Reason::PastEnd,
                           was, std::nullopt};
        }
    }
    return finish(events, which, changed, true);
}

namespace
{

// A ratio of times, in its lowest terms and bounded, so the scaling can't overflow (found in a
// code review, November 2026).
struct Ratio
{
    std::int64_t numerator;
    std::int64_t denominator;

    Ratio(std::int64_t over, std::int64_t under)
        : numerator(over / std::gcd(over, under))
        , denominator(under / std::gcd(over, under))
    {
        assert(numerator >= 1 && denominator >= 1 && numerator <= kMaxStretchTerm &&
               denominator <= kMaxStretchTerm && numerator <= kMaxStretch * denominator &&
               denominator <= kMaxStretch * numerator);
    }

    Tick of(Tick ticks) const { return ticks * numerator / denominator; }
};

// Those taken, with what follows of each pedal they leave down, to where it's lifted.
std::vector<std::size_t> withLifts(const EventList& events, std::span<const std::size_t> which)
{
    std::vector<std::size_t> taken(which.begin(), which.end());
    for (const int controller : {64, 66, 67})
    {
        const auto value = [&](std::size_t i) -> std::optional<int>
        {
            const auto* change = std::get_if<ControlChange>(&events[i].data);
            return change != nullptr && change->controller == controller
                       ? std::optional<int>{change->value}
                       : std::nullopt;
        };
        std::optional<std::size_t> last;
        for (const auto i : which)
        {
            if (value(i))
            {
                last = i;
            }
        }
        if (!last || *value(*last) < 64)
        {
            continue;
        }
        std::vector<std::size_t> after;
        for (auto i = *last + 1; i < events.size(); ++i)
        {
            const auto now = value(i);
            if (!now)
            {
                continue;
            }
            after.push_back(i);
            if (*now < 64)
            {
                taken.insert(taken.end(), after.begin(), after.end());
                break;
            }
        }
    }
    std::ranges::sort(taken);
    return taken;
}

// Why the pedals as changed would be out of order, one having passed the next of its pedal.
std::optional<Refusal> pedalPassed(const EventList& events, std::span<const std::size_t> which,
                                   std::span<const Event> changed)
{
    std::array<std::optional<Event>, 3> last; // as each would be
    std::size_t taken = 0;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        auto event = events[i];
        if (taken < which.size() && which[taken] == i)
        {
            event = changed[taken++];
        }
        if (!isPedal(event))
        {
            continue;
        }
        const auto controller = std::get<ControlChange>(event.data).controller;
        auto& before = last[controller == 64 ? 0 : controller == 66 ? 1 : 2];
        if (before && event.tick < before->tick)
        {
            const bool moved = event.tick != events[i].tick;
            return Refusal{Refusal::Reason::Order, moved ? event : *before,
                           moved ? *before : event};
        }
        before = event;
    }
    return std::nullopt;
}

} // namespace

Transformed stretch(const EventList& events, std::span<const std::size_t> which,
                    std::int64_t numerator, std::int64_t denominator, Tick about, Tick end,
                    bool notesOnly)
{
    const Ratio ratio{numerator, denominator};
    const auto all = withLifts(events, which);
    auto changed = takenEvents(events, all);
    for (auto& event : changed)
    {
        if (notesOnly && !event.isNote() && (!isPedal(event) || event.tick < about))
        {
            continue;
        }
        const auto was = event;
        event.tick = about + ratio.of(event.tick - about);
        if (auto* note = std::get_if<Note>(&event.data))
        {
            note->duration = std::max<Tick>(ratio.of(note->duration), 1);
        }
        if (event.tick >= end)
        {
            return Refusal{Refusal::Reason::PastEnd, was, std::nullopt};
        }
    }
    if (auto refusal = pedalPassed(events, all, changed))
    {
        return *std::move(refusal);
    }
    return finish(events, all, changed, false);
}

std::vector<ChordObject> stretchChordObjects(std::span<const ChordObject> objects,
                                             std::span<const std::size_t> which,
                                             std::int64_t numerator, std::int64_t denominator,
                                             Tick about)
{
    const Ratio ratio{numerator, denominator};
    std::vector<ChordObject> result(objects.begin(), objects.end());
    for (const auto i : which)
    {
        // Its end rather than its length, so rounding opens no gap between two that touch.
        const auto end = about + ratio.of(objects[i].end() - about);
        result[i].start = about + ratio.of(objects[i].start - about);
        result[i].length = std::max<Tick>(end - result[i].start, 1);
    }
    return result;
}

std::vector<ChordObject> changeChordObjectLengths(std::span<const ChordObject> objects,
                                                  std::span<const std::size_t> which,
                                                  LengthChange how, Tick amount,
                                                  const std::function<Tick(Tick)>& limit)
{
    std::vector<ChordObject> result(objects.begin(), objects.end());
    for (std::size_t n = 0; n < which.size(); ++n)
    {
        const auto i = which[n];
        const auto& object = objects[i];
        auto length = object.length;
        if (how == LengthChange::Fixed)
        {
            length = amount;
        }
        else if (how == LengthChange::Percent)
        {
            length = object.length * amount / 100;
        }
        else if (n + 1 < which.size())
        {
            length = objects[which[n + 1]].start - object.start;
        }
        auto end = std::min(object.start + std::max<Tick>(length, 1), limit(object.start));
        if (i + 1 < objects.size())
        {
            end = std::min(end, objects[i + 1].start);
        }
        result[i].length = end - object.start;
    }
    return result;
}

Transformed changeLengths(const EventList& events, std::span<const std::size_t> which,
                          LengthChange how, Tick amount,
                          const std::function<bool(Tick first, Tick tick)>& together)
{
    // Each note's new length by its index.
    std::vector<std::pair<std::size_t, Tick>> to;
    if (how == LengthChange::Legato)
    {
        const auto chords = chordsOf(events, which, together);
        for (std::size_t c = 0; c + 1 < chords.size(); ++c)
        {
            const auto next = chordStart(events, chords[c + 1]);
            for (const auto i : chords[c])
            {
                to.emplace_back(i, std::max<Tick>(next - events[i].tick, 1));
            }
        }
    }
    else
    {
        for (const auto i : which)
        {
            if (const auto* note = std::get_if<Note>(&events[i].data))
            {
                to.emplace_back(i, how == LengthChange::Fixed
                                       ? std::max<Tick>(amount, 1)
                                       : std::max<Tick>(note->duration * amount / 100, 1));
            }
        }
    }
    auto changed = takenEvents(events, which);
    for (std::size_t n = 0; n < which.size(); ++n)
    {
        const auto found = std::ranges::find(to, which[n], &std::pair<std::size_t, Tick>::first);
        if (found != to.end())
        {
            std::get<Note>(changed[n].data).duration = found->second;
        }
    }
    return finish(events, which, changed, true);
}

bool isSwitchController(int controller)
{
    return controller >= 64 && controller <= 68;
}

bool isThinnable(int controller)
{
    const auto in = [&](int low, int high) { return controller >= low && controller <= high; };
    return in(1, 5) || in(7, 31) || in(70, 79) || in(85, 87) || in(89, 95) || in(102, 119);
}

namespace
{

// These messages can invalidate a controller value known from an earlier event.
bool resetsControlContext(const EventData& data)
{
    const auto* cc = std::get_if<ControlChange>(&data);
    return (cc && cc->controller == 121) || std::holds_alternative<ProgramChange>(data) ||
           std::holds_alternative<SysEx>(data);
}

struct Point
{
    std::size_t index;
    int stream;
    int value;
};

std::vector<Point> controlPoints(const EventList& events, std::span<const std::size_t> which,
                                 ControlStreams what)
{
    using Kind = ControlStreams::Kind;
    std::vector<Point> points;
    for (const auto i : which)
    {
        const auto& data = events[i].data;
        if (const auto* change = std::get_if<ControlChange>(&data))
        {
            if (isThinnable(change->controller) &&
                (what.kind == Kind::All ||
                 (what.kind == Kind::Controller && change->controller == what.controller)))
            {
                points.push_back({i, change->controller, change->value});
            }
        }
        else if (const auto* bend = std::get_if<PitchBend>(&data))
        {
            if (what.kind == Kind::All || what.kind == Kind::Bend)
            {
                points.push_back({i, 1000, bend->value});
            }
        }
        else if (const auto* pressure = std::get_if<ChannelPressure>(&data))
        {
            if (what.kind == Kind::All || what.kind == Kind::Aftertouch)
            {
                points.push_back({i, 1001, pressure->value});
            }
        }
        else if (const auto* poly = std::get_if<PolyPressure>(&data))
        {
            if (what.kind == Kind::All || what.kind == Kind::Aftertouch)
            {
                points.push_back({i, 2000 + poly->pitch, poly->value});
            }
        }
    }
    return points;
}

// The events with those marked dropped left out.
EventList without(const EventList& events, const std::vector<bool>& dropped)
{
    EventList kept;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (!dropped[i])
        {
            kept.insert(events[i]);
        }
    }
    return kept;
}

} // namespace

Transformed thin(const EventList& events, std::span<const std::size_t> which, ControlStreams what,
                 Tick spacing, int step, Tick gestureGap)
{
    auto points = controlPoints(events, which, what);
    std::ranges::stable_sort(points, {}, &Point::stream);
    std::vector<bool> dropped(events.size(), false);
    for (std::size_t start = 0; start < points.size();)
    {
        auto end = start;
        while (end < points.size() && points[end].stream == points[start].stream)
        {
            ++end;
        }
        // One stream, in time order, in gestures.
        std::optional<std::size_t> kept;
        for (auto n = start; n < end; ++n)
        {
            const auto tick = events[points[n].index].tick;
            const bool first = n == start || tick - events[points[n - 1].index].tick > gestureGap;
            const bool last = n + 1 == end || events[points[n + 1].index].tick - tick > gestureGap;
            const bool enough = kept && tick - events[points[*kept].index].tick >= spacing &&
                                std::abs(points[n].value - points[*kept].value) >= step;
            if (first || last || points[n].value == 0 || enough)
            {
                kept = n;
                continue;
            }
            dropped[points[n].index] = true;
        }
        start = end;
    }
    return without(events, dropped);
}

int controlCentre(ControlStreams what)
{
    return what.kind == ControlStreams::Kind::Controller &&
                   (what.controller == 8 || what.controller == 10)
               ? 64
               : 0;
}

namespace
{

std::optional<int> controlNumber(std::string_view text, int low, int high)
{
    if (text.starts_with('+'))
    {
        text.remove_prefix(1);
    }
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size() || value < low ||
        value > high)
    {
        return std::nullopt;
    }
    return value;
}

EventList shapedControls(const EventList& events, std::span<const std::size_t> which,
                         ControlStreams what, bool resets,
                         const std::function<double(const Point&)>& shape)
{
    std::vector<Event> changed(events.all().begin(), events.all().end());
    for (const auto& point : controlPoints(events, which, what))
    {
        if (resets && point.value == 0)
        {
            continue;
        }
        const int low = point.stream == 1000 ? -8192 : 0;
        const int high = point.stream == 1000 ? 8191 : 127;
        const int value =
            static_cast<int>(std::lround(std::clamp(shape(point), double(low), double(high))));
        auto event = events[point.index];
        std::visit(
            [&](auto& data)
            {
                using T = std::decay_t<decltype(data)>;
                if constexpr (std::is_same_v<T, ControlChange> || std::is_same_v<T, PitchBend> ||
                              std::is_same_v<T, ChannelPressure> || std::is_same_v<T, PolyPressure>)
                {
                    data.value = static_cast<decltype(data.value)>(value);
                }
            },
            event.data);
        changed[point.index] = std::move(event);
    }
    EventList result;
    for (auto& event : changed)
    {
        result.insert(std::move(event));
    }
    return result;
}

} // namespace

std::optional<ControlScale> parseControlRange(std::string_view text, ControlStreams what)
{
    const bool bend = what.kind == ControlStreams::Kind::Bend;
    const auto dash = text.find('-', text.starts_with('-') ? 1 : 0);
    if (dash == std::string_view::npos)
    {
        return std::nullopt;
    }
    const auto low = controlNumber(text.substr(0, dash), bend ? -8192 : 0, bend ? 8191 : 127);
    const auto high = controlNumber(text.substr(dash + 1), bend ? -8192 : 0, bend ? 8191 : 127);
    if (!low || !high || *low > *high)
    {
        return std::nullopt;
    }
    return ControlScale{ControlScale::Kind::Fit, *low, *high};
}

std::optional<ControlScale> parseControlScale(std::string_view text, ControlStreams what)
{
    if (text.ends_with('%'))
    {
        const auto value = controlNumber(text.substr(0, text.size() - 1), 0, 1000);
        if (value)
        {
            return ControlScale{ControlScale::Kind::Percent, *value};
        }
        return std::nullopt;
    }
    if (const auto range = parseControlRange(text, what))
    {
        return range;
    }
    if (text.starts_with('+') || text.starts_with('-'))
    {
        const int most = what.kind == ControlStreams::Kind::Bend ? 16383 : 127;
        if (const auto value = controlNumber(text, -most, most))
        {
            return ControlScale{ControlScale::Kind::Offset, *value};
        }
    }
    return std::nullopt;
}

Transformed scaleControls(const EventList& events, std::span<const std::size_t> which,
                          ControlStreams what, ControlScale scale)
{
    // Resets aren't part of the contour fitted into a new range.
    std::map<int, std::pair<int, int>> bounds;
    if (scale.kind == ControlScale::Kind::Fit)
    {
        for (const auto& point : controlPoints(events, which, what))
        {
            if (point.value == 0)
            {
                continue;
            }
            const auto [it, inserted] = bounds.try_emplace(point.stream, point.value, point.value);
            if (!inserted)
            {
                it->second.first = std::min(it->second.first, point.value);
                it->second.second = std::max(it->second.second, point.value);
            }
        }
    }
    return shapedControls(
        events, which, what, true,
        [&](const Point& point) -> double
        {
            switch (scale.kind)
            {
            case ControlScale::Kind::Percent:
            {
                const int centre = controlCentre({ControlStreams::Kind::Controller, point.stream});
                return centre + (point.value - centre) * (scale.first / 100.0);
            }
            case ControlScale::Kind::Offset:
                return point.value + scale.first;
            case ControlScale::Kind::Fit:
            {
                const auto [low, high] = bounds.at(point.stream);
                if (low == high)
                {
                    return point.value;
                }
                return scale.first +
                       double(point.value - low) * (scale.second - scale.first) / (high - low);
            }
            }
            return point.value;
        });
}

Transformed limitControls(const EventList& events, std::span<const std::size_t> which,
                          ControlStreams what, int low, int high)
{
    return shapedControls(events, which, what, true,
                          [&](const Point& point) { return std::clamp(point.value, low, high); });
}

Transformed invertControls(const EventList& events, std::span<const std::size_t> which,
                           ControlStreams what)
{
    return shapedControls(events, which, what, false,
                          [](const Point& point)
                          {
                              if (point.stream == 1000)
                              {
                                  return -point.value;
                              }
                              return (point.stream == 8 || point.stream == 10 ? 128 : 127) -
                                     point.value;
                          });
}

Transformed smoothControls(const EventList& events, std::span<const std::size_t> which,
                           ControlStreams what, const std::function<Tick(Tick)>& window,
                           int strength, Tick gestureGap)
{
    auto points = controlPoints(events, which, what);
    std::ranges::stable_sort(points, {}, &Point::stream);
    std::vector<double> values(events.size());
    for (std::size_t start = 0; start < points.size();)
    {
        auto end = start;
        while (end < points.size() && points[end].stream == points[start].stream)
        {
            ++end;
        }
        // Prefix sums keep dense imported automation from needing a scan for every event.
        std::vector<double> sums{0};
        for (auto n = start; n < end; ++n)
        {
            sums.push_back(sums.back() + points[n].value);
        }
        const auto first = points.begin() + static_cast<std::ptrdiff_t>(start);
        const auto last = points.begin() + static_cast<std::ptrdiff_t>(end);
        const auto tickOf = [&](const Point& point) { return events[point.index].tick; };
        for (auto n = start; n < end; ++n)
        {
            const auto& point = points[n];
            const auto tick = tickOf(point);
            values[point.index] = point.value;
            const bool beginning = n == start || tick - tickOf(points[n - 1]) > gestureGap;
            const bool ending = n + 1 == end || tickOf(points[n + 1]) - tick > gestureGap;
            if (beginning || ending || point.value == 0)
            {
                continue;
            }
            const auto half = std::max<Tick>(window(tick), 1) / 2;
            // Compare distances rather than adding the window to a time near Tick's limit.
            const auto low =
                std::lower_bound(first, last, tick, [&](const Point& other, Tick at)
                                 { return tickOf(other) < at && at - tickOf(other) > half; });
            const auto high =
                std::upper_bound(first, last, tick, [&](Tick at, const Point& other)
                                 { return tickOf(other) > at && tickOf(other) - at > half; });
            const auto lo = static_cast<std::size_t>(low - first);
            const auto hi = static_cast<std::size_t>(high - first);
            const double mean = (sums[hi] - sums[lo]) / static_cast<double>(hi - lo);
            values[point.index] += (mean - point.value) * (strength / 100.0);
        }
        start = end;
    }
    return shapedControls(events, which, what, true,
                          [&](const Point& point) { return values[point.index]; });
}

Transformed dedupeControls(const EventList& events, std::span<const std::size_t> which,
                           ControlStreams what)
{
    std::vector<bool> selected(events.size(), false);
    for (const auto i : which)
    {
        selected[i] = true;
    }
    std::vector<std::size_t> indices(events.size());
    std::iota(indices.begin(), indices.end(), std::size_t{0});
    const auto points = controlPoints(events, indices, what);
    std::size_t next = 0;
    std::map<int, int> held;
    std::vector<bool> dropped(events.size(), false);
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto& data = events[i].data;
        if (resetsControlContext(data))
        {
            // A reset or a change of patch can invalidate values known from earlier events.
            held.clear();
        }
        if (next == points.size() || points[next].index != i)
        {
            continue;
        }
        const auto& point = points[next++];
        const auto previous = held.find(point.stream);
        dropped[i] = selected[i] && previous != held.end() && previous->second == point.value;
        held[point.stream] = point.value;
    }
    return without(events, dropped);
}

Transformed retrogradeControls(const EventList& events, std::span<const std::size_t> which,
                               Lane lane, Tick from, Tick to)
{
    if (from < 0 || to <= from || lane.kind == Lane::Kind::Velocity ||
        (lane.kind == Lane::Kind::Controller && !isThinnable(lane.controller)))
    {
        return events;
    }
    std::vector<bool> selected(events.size(), false);
    for (const auto i : which)
    {
        selected[i] = true;
    }
    std::optional<int> held;
    std::vector<std::pair<Event, int>> transitions;
    EventData representative = lane.kind == Lane::Kind::PitchBend ? EventData{PitchBend{0}}
                               : lane.kind == Lane::Kind::Pressure
                                   ? EventData{ChannelPressure{0}}
                                   : EventData{ControlChange{lane.controller, 0}};
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto& event = events[i];
        if (event.tick >= to)
        {
            break;
        }
        if (resetsControlContext(event.data))
        {
            if (event.tick > from)
            {
                return Refusal{Refusal::Reason::ControlStateChange, event, std::nullopt};
            }
            held.reset();
        }
        if (!lane.shows(event.data))
        {
            continue;
        }
        representative = event.data;
        if (event.tick >= from && !selected[i])
        {
            return Refusal{Refusal::Reason::PartialControlContour, event, std::nullopt};
        }
        if (event.tick > from)
        {
            if (!held)
            {
                return Refusal{
                    Refusal::Reason::UnknownControlValue, {from, representative}, std::nullopt};
            }
            transitions.emplace_back(event, *held);
        }
        held = lane.value(event.data);
    }
    if (!held)
    {
        return Refusal{Refusal::Reason::UnknownControlValue, {from, representative}, std::nullopt};
    }
    // A known constant contour already sounds the same backwards; keep its messages intact.
    if (std::ranges::all_of(transitions, [&](const auto& each) { return each.second == *held; }))
    {
        return events;
    }
    EventList result;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto& event = events[i];
        if (!(event.tick >= from && event.tick < to && lane.shows(event.data)))
        {
            result.insert(event);
        }
    }
    auto boundary = Event{from, representative};
    lane.setValue(boundary.data, *held);
    result.insert(boundary);
    // For each old transition the value on its left becomes the new value on its right.
    // Reversing the iteration also preserves the correct held value at coincident messages.
    for (auto it = transitions.rbegin(); it != transitions.rend(); ++it)
    {
        auto event = it->first;
        event.tick = from + (to - event.tick);
        lane.setValue(event.data, it->second);
        result.insert(event);
    }
    return result;
}

Transformed removed(const EventList& events, std::span<const std::size_t> which,
                    const std::function<bool(const Event&)>& drop)
{
    std::vector<bool> dropped(events.size(), false);
    for (const auto i : which)
    {
        dropped[i] = drop(events[i]);
    }
    return without(events, dropped);
}

Transformed remapController(const EventList& events, std::span<const std::size_t> which, int from,
                            int to)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        if (auto* change = std::get_if<ControlChange>(&event.data);
            change != nullptr && change->controller == from)
        {
            change->controller = static_cast<std::uint8_t>(to);
        }
    }
    return finish(events, which, changed, false);
}

Transformed remapProgram(const EventList& events, std::span<const std::size_t> which, int from,
                         int to)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        if (auto* program = std::get_if<ProgramChange>(&event.data);
            program && program->program == from)
        {
            program->program = static_cast<std::uint8_t>(to);
        }
    }
    return finish(events, which, changed, false);
}

Transformed remapPitch(const EventList& events, std::span<const std::size_t> which, int from,
                       int to)
{
    return repitched(events, which, [&](int pitch) { return pitch == from ? to : pitch; });
}

bool isPedal(const Event& event)
{
    const auto* change = std::get_if<ControlChange>(&event.data);
    return change != nullptr &&
           (change->controller == 64 || change->controller == 66 || change->controller == 67);
}

bool hasPedals(const EventList& events, std::span<const std::size_t> which)
{
    return std::ranges::any_of(which, [&](std::size_t i) { return isPedal(events[i]); });
}

namespace
{

// The events taken as quantize() changes them, in the same order, before they're put back.
// Where a note or chord object from one tick to another goes; none where it would have no length.
std::optional<std::pair<Tick, Tick>>
quantizedSpan(Tick from, Tick end, const std::function<Tick(Tick)>& nearest, const QuantizeHow& how)
{
    using Move = QuantizeHow::Move;
    const auto towards = [&](Tick at, Tick to) { return at + (to - at) * how.strength / 100; };
    const auto length = end - from;
    auto start = from;
    if (how.move == Move::Starts || how.move == Move::Both)
    {
        start = towards(from, nearest(from));
    }
    auto finish = how.move == Move::Starts ? start + length : end;
    if (how.move == Move::Ends || how.move == Move::Both)
    {
        finish = towards(end, how.nearestEnd ? how.nearestEnd(end) : nearest(end));
    }
    if (how.move == Move::Lengths && how.step)
    {
        const auto step = std::max<Tick>(how.step(from), 1);
        const auto steps = std::max<Tick>((length + step / 2) / step, 1);
        finish = start + length + (steps * step - length) * how.strength / 100;
    }
    if (finish <= start && how.step)
    {
        // Too short to keep an end of its own: a step long, from its start with both, to
        // the next line with ends.
        const auto step = std::max<Tick>(how.step(from), 1);
        const auto line = nearest(start);
        finish = how.move == Move::Both ? start + step : (line > start ? line : line + step);
    }
    if (finish <= start)
    {
        return std::nullopt;
    }
    return std::pair{start, finish};
}

std::variant<std::vector<Event>, Refusal> quantizeTaken(const EventList& events,
                                                        std::span<const std::size_t> which,
                                                        const std::function<Tick(Tick)>& nearest,
                                                        bool pedals, const QuantizeHow& how,
                                                        const std::vector<bool>& pinned = {})
{
    auto changed = takenEvents(events, which);
    // Each note's start, and how far it moved, in tick order.
    auto moves = how.alsoMoved;
    for (std::size_t k = 0; k < changed.size(); ++k)
    {
        auto& event = changed[k];
        if (!event.isNote())
        {
            continue;
        }
        if (!pinned.empty() && pinned[k])
        {
            moves.emplace_back(event.tick, 0); // its pedalling stays with the unmoved note
            continue;
        }
        auto& note = std::get<Note>(event.data);
        const auto end = event.tick + note.duration;
        const auto to = quantizedSpan(event.tick, end, nearest, how);
        if (!to)
        {
            continue; // left as it was
        }
        const auto [start, finish] = *to;
        moves.emplace_back(event.tick, start - event.tick);
        event.tick = start;
        note.duration = finish - start;
    }
    std::ranges::sort(moves);
    if (pedals)
    {
        for (auto& event : changed)
        {
            if (!isPedal(event))
            {
                continue;
            }
            // The latest note at or before it.
            const auto after =
                std::ranges::upper_bound(moves, event.tick, {}, &std::pair<Tick, Tick>::first);
            if (after != moves.begin())
            {
                event.tick = std::max<Tick>(event.tick + std::prev(after)->second, 0);
            }
        }
        // Each pedal's events, the track's whole, keep their order.
        if (auto refusal = pedalPassed(events, which, changed))
        {
            return *std::move(refusal);
        }
    }
    return changed;
}

} // namespace

Transformed quantize(const EventList& events, std::span<const std::size_t> which,
                     const std::function<Tick(Tick)>& nearest, bool pedals, const QuantizeHow& how)
{
    auto changed = quantizeTaken(events, which, nearest, pedals, how);
    if (const auto* refusal = std::get_if<Refusal>(&changed))
    {
        return *refusal;
    }
    return finish(events, which, std::get<std::vector<Event>>(changed), true);
}

QuantizedChords quantizeChordObjects(std::span<const ChordObject> objects,
                                     std::span<const std::size_t> which,
                                     const std::function<Tick(Tick)>& nearest,
                                     const QuantizeHow& how, const std::function<Tick(Tick)>& limit)
{
    QuantizedChords result;
    result.objects.assign(objects.begin(), objects.end());
    auto& moved = result.objects;
    for (const auto i : which)
    {
        if (const auto to = quantizedSpan(objects[i].start, objects[i].end(), nearest, how))
        {
            moved[i].start = to->first;
            moved[i].length = to->second - to->first;
        }
    }
    // Leaving one where it is may put it where another has moved, so again until none is.
    const auto distance = [&](std::size_t i)
    { return std::abs(moved[i].start - objects[i].start); };
    std::vector<std::size_t> left;
    for (bool again = true; again;)
    {
        again = false;
        for (std::size_t i = 0; i + 1 < moved.size(); ++i)
        {
            if (moved[i].start < moved[i + 1].start)
            {
                continue;
            }
            const auto stays = distance(i + 1) >= distance(i) ? i + 1 : i;
            moved[stays] = objects[stays];
            left.push_back(stays);
            again = true;
        }
    }
    for (std::size_t i = 0; i < moved.size(); ++i)
    {
        auto end = moved[i].end();
        if (i + 1 < moved.size())
        {
            const auto next = moved[i + 1].start;
            end = objects[i].end() == objects[i + 1].start ? next : std::min(end, next);
        }
        moved[i].length = std::min(end, limit(moved[i].start)) - moved[i].start;
    }
    for (const auto i : which)
    {
        if (!objects[i].muted)
        {
            result.moved.emplace_back(objects[i].start, moved[i].start - objects[i].start);
        }
    }
    result.leftInPlace = left.size();
    if (!left.empty())
    {
        result.firstLeft = objects[std::ranges::min(left)].start;
    }
    return result;
}

std::variant<QuantizedTrack, Refusal> quantizeAll(const EventList& events,
                                                  const std::function<Tick(Tick)>& nearest,
                                                  bool pedals, const QuantizeHow& how)
{
    std::vector<std::size_t> which(events.size());
    for (std::size_t i = 0; i < which.size(); ++i)
    {
        which[i] = i;
    }
    // Of two notes of a pitch that would start on one line, the one that would move further
    // stays where it is, the later if they'd move as far, until none would; leaving one where
    // it is may put it where another has moved, so again.
    std::vector<bool> pinned(events.size(), false);
    std::vector<Event> changed;
    for (;;)
    {
        auto result = quantizeTaken(events, which, nearest, pedals, how, pinned);
        if (const auto* refusal = std::get_if<Refusal>(&result))
        {
            return *refusal;
        }
        changed = std::move(std::get<std::vector<Event>>(result));
        std::map<std::pair<std::uint8_t, Tick>, std::size_t> first;
        bool more = false;
        for (std::size_t k = 0; k < changed.size(); ++k)
        {
            if (!changed[k].isNote())
            {
                continue;
            }
            const auto key = std::pair{std::get<Note>(changed[k].data).pitch, changed[k].tick};
            const auto [at, added] = first.emplace(key, k);
            if (added)
            {
                continue;
            }
            const auto earlier = at->second;
            const auto moved = [&](std::size_t i)
            { return std::abs(changed[i].tick - events[i].tick); };
            const auto pin = moved(k) >= moved(earlier) ? k : earlier;
            at->second = pin == k ? earlier : k; // the one that keeps the line
            if (!pinned[pin])
            {
                pinned[pin] = true;
                more = true;
            }
        }
        if (!more)
        {
            break;
        }
    }
    QuantizedTrack quantized;
    for (std::size_t k = 0; k < pinned.size(); ++k)
    {
        if (pinned[k])
        {
            quantized.firstLeft = quantized.leftInPlace == 0 ? events[k].tick : quantized.firstLeft;
            ++quantized.leftInPlace;
        }
    }
    auto entries = finishEntries(events, which, changed, true);
    if (const auto* refusal = std::get_if<Refusal>(&entries))
    {
        return *refusal;
    }
    auto& all = std::get<std::vector<Entry>>(entries);
    // As an event list keeps them: by tick, then other events before notes, then as stored.
    std::ranges::stable_sort(all,
                             [](const Entry& a, const Entry& b)
                             {
                                 return std::tuple{a.event.tick, a.event.isNote(), a.from} <
                                        std::tuple{b.event.tick, b.event.isNote(), b.from};
                             });
    quantized.events.reserve(all.size());
    for (auto& entry : all)
    {
        quantized.events.push_back({std::move(entry.event), events[entry.from].tick});
    }
    return quantized;
}

Tick nearestGridLine(const MeterMap& meter, Tick tick, Tick step, int swing)
{
    step = std::max<Tick>(step, 1);
    const auto bar = meter.toBarBeatTick(tick).bar;
    const auto start = meter.barStart(bar);
    const auto next = meter.barStart(bar + 1);
    if (swing == 50)
    {
        const auto before = start + (tick - start) / step * step;
        const auto after = std::min(before + step, next);
        return tick - before >= after - tick ? after : before;
    }
    // The pair's lines: its start, the swung one, and the next pair's start.
    const auto pair = start + (tick - start) / (2 * step) * (2 * step);
    const std::array<Tick, 3> lines{pair, pair + 2 * step * swing / 100,
                                    std::min(pair + 2 * step, next)};
    Tick best = lines[0];
    for (const auto line : lines)
    {
        if (line <= next && std::abs(tick - line) <= std::abs(tick - best))
        {
            best = line;
        }
    }
    return best;
}

std::optional<VelocityChange> parseVelocityChange(std::string_view text)
{
    while (!text.empty() && text.front() == ' ')
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ')
    {
        text.remove_suffix(1);
    }
    auto kind = VelocityChange::Kind::Set;
    int sign = 1;
    if (text.ends_with('%'))
    {
        kind = VelocityChange::Kind::Percent;
        text.remove_suffix(1);
    }
    else if (text.starts_with('+') || text.starts_with('-'))
    {
        kind = VelocityChange::Kind::Add;
        sign = text.front() == '-' ? -1 : 1;
        text.remove_prefix(1);
    }
    int amount = 0;
    const auto* last = text.data() + text.size();
    const auto [end, error] = std::from_chars(text.data(), last, amount);
    if (text.empty() || error != std::errc{} || end != last)
    {
        return std::nullopt;
    }
    const bool fits = kind == VelocityChange::Kind::Set   ? amount >= 1 && amount <= 127
                      : kind == VelocityChange::Kind::Add ? amount <= 126
                                                          : amount <= 1000;
    if (!fits)
    {
        return std::nullopt;
    }
    return VelocityChange{kind, sign * amount};
}

std::uint8_t eased(std::uint8_t velocity, double target, VelocityLimits limits)
{
    if (!limits.soft)
    {
        return limited(target, limits);
    }
    // The change made on the curve's far side, where there's no limit, and brought back.
    const double v = velocity;
    const double floor = std::clamp(limits.floor, 1, 127);
    const double by = target - v;
    if (by > 0)
    {
        return limited(kneeTop(unkneeTop(v) + by), limits);
    }
    if (by < 0)
    {
        return limited(kneeBottom(unkneeBottom(v, floor) + by, floor), limits);
    }
    return limited(v, limits);
}

std::uint8_t changedVelocity(std::uint8_t velocity, VelocityChange change, VelocityLimits limits)
{
    switch (change.kind)
    {
    case VelocityChange::Kind::Set:
        return limited(change.amount, limits);
    case VelocityChange::Kind::Add:
        return eased(velocity, static_cast<double>(velocity) + change.amount, limits);
    case VelocityChange::Kind::Percent:
        return eased(velocity, static_cast<double>(velocity) * change.amount / 100.0, limits);
    }
    return velocity;
}

Transformed changeVelocity(const EventList& events, std::span<const std::size_t> which,
                           VelocityChange change, VelocityLimits limits)
{
    return changeNotes(events, which, [&](const Note& note, Tick)
                       { return changedVelocity(note.velocity, change, limits); });
}

Transformed liftVelocity(const EventList& events, std::span<const std::size_t> which, int percent,
                         VelocityLimits limits)
{
    return changeNotes(events, which,
                       [&](const Note& note, Tick)
                       {
                           const double v = note.velocity;
                           return limited(v + (127.0 - v) * percent / 100.0, limits);
                       });
}

Transformed lowerVelocity(const EventList& events, std::span<const std::size_t> which, int percent,
                          VelocityLimits limits)
{
    const double floor = std::clamp(limits.floor, 1, 127);
    return changeNotes(events, which,
                       [&](const Note& note, Tick)
                       {
                           const double v = note.velocity;
                           return v <= floor ? limited(v, limits)
                                             : limited(v - (v - floor) * percent / 100.0, limits);
                       });
}

Transformed limitVelocity(const EventList& events, std::span<const std::size_t> which, int low,
                          int high, VelocityLimits limits)
{
    return changeNotes(events, which, [&](const Note& note, Tick)
                       { return limited(std::clamp<int>(note.velocity, low, high), limits); });
}

Transformed rampVelocity(const EventList& events, std::span<const std::size_t> which,
                         VelocityRamp ramp, VelocityLimits limits)
{
    // From the first note's start to the last's, a chord's notes alike.
    std::optional<Tick> first;
    std::optional<Tick> last;
    for (const auto i : which)
    {
        if (std::holds_alternative<Note>(events[i].data))
        {
            first = std::min(first.value_or(events[i].tick), events[i].tick);
            last = std::max(last.value_or(events[i].tick), events[i].tick);
        }
    }
    const auto span = first ? *last - *first : Tick{0};
    return changeNotes(events, which,
                       [&](const Note& note, Tick tick)
                       {
                           const double along = span > 0 ? double(tick - *first) / double(span) : 0;
                           const double amount = ramp.from + (ramp.to - ramp.from) * along;
                           return ramp.percent
                                      ? eased(note.velocity, note.velocity * amount / 100.0, limits)
                                      : limited(amount, limits);
                       });
}

Transformed velocityDynamics(const EventList& events, std::span<const std::size_t> which,
                             const VelocityDynamics& dynamics, VelocityLimits limits)
{
    using Kind = VelocityDynamics::Kind;
    using Centre = VelocityDynamics::Centre;
    std::vector<std::size_t> notes;
    double sum = 0;
    for (const auto i : which)
    {
        if (const auto* note = std::get_if<Note>(&events[i].data))
        {
            notes.push_back(i);
            sum += note->velocity;
        }
    }
    if (notes.empty())
    {
        return changeNotes(events, which, [](const Note& note, Tick) { return note.velocity; });
    }
    const double mean = sum / static_cast<double>(notes.size());
    const auto local = [&](Tick tick)
    {
        const auto half = dynamics.window ? std::max<Tick>(dynamics.window(tick), 1) / 2 : 0;
        double total = 0;
        int count = 0;
        for (const auto i : notes)
        {
            if (events[i].tick >= tick - half && events[i].tick <= tick + half)
            {
                total += std::get<Note>(events[i].data).velocity;
                ++count;
            }
        }
        return total / count;
    };
    const double amount = dynamics.percent / 100.0;
    return changeNotes(
        events, which,
        [&](const Note& note, Tick tick)
        {
            const double v = note.velocity;
            if ((dynamics.above && v <= *dynamics.above) ||
                (dynamics.below && v >= *dynamics.below))
            {
                return note.velocity;
            }
            const double around = local(tick);
            if (dynamics.kind == Kind::Shape)
            {
                return eased(note.velocity, v + (around - mean) * (amount - 1.0), limits);
            }
            const double centre = dynamics.centre == Centre::Local     ? around
                                  : dynamics.centre == Centre::Average ? mean
                                                                       : dynamics.fixed;
            const double by = dynamics.kind == Kind::Compress ? 1.0 - amount : 1.0 + amount;
            return eased(note.velocity, centre + (v - centre) * by, limits);
        });
}

std::vector<std::vector<std::size_t>>
chordsOf(const EventList& events, std::span<const std::size_t> which,
         const std::function<bool(Tick first, Tick tick)>& together)
{
    std::vector<std::size_t> notes;
    for (const auto i : which)
    {
        if (std::holds_alternative<Note>(events[i].data))
        {
            notes.push_back(i);
        }
    }
    std::ranges::stable_sort(notes, {}, [&](std::size_t i) { return events[i].tick; });
    std::vector<std::vector<std::size_t>> chords;
    std::optional<Tick> first;
    for (const auto i : notes)
    {
        if (!first || !together(*first, events[i].tick))
        {
            first = events[i].tick;
            chords.emplace_back();
        }
        chords.back().push_back(i);
    }
    for (auto& chord : chords)
    {
        std::ranges::stable_sort(chord, {}, [&](std::size_t i)
                                 { return std::get<Note>(events[i].data).pitch; });
    }
    return chords;
}

Tick chordStart(const EventList& events, std::span<const std::size_t> chord)
{
    Tick start = events[chord.front()].tick;
    for (const auto i : chord)
    {
        start = std::min(start, events[i].tick);
    }
    return start;
}

Transformed chordVelocity(const EventList& events, std::span<const std::size_t> which,
                          const std::function<bool(Tick first, Tick tick)>& together,
                          ChordVelocity how, VelocityRamp amount, VelocityLimits limits)
{
    // Each note's new velocity by its index, then the notes taken changed to them.
    std::vector<std::pair<std::size_t, std::uint8_t>> to;
    for (const auto& chord : chordsOf(events, which, together))
    {
        if (chord.size() < 2)
        {
            continue;
        }
        double sum = 0;
        for (const auto i : chord)
        {
            sum += std::get<Note>(events[i].data).velocity;
        }
        const double mean = sum / static_cast<double>(chord.size());
        for (std::size_t n = 0; n < chord.size(); ++n)
        {
            const auto v = std::get<Note>(events[chord[n]].data).velocity;
            const double along = static_cast<double>(n) / static_cast<double>(chord.size() - 1);
            const double by = amount.from / 100.0;
            const auto changed =
                how == ChordVelocity::Accent
                    ? eased(v, v + (n + 1 == chord.size() ? amount.from : -amount.from), limits)
                : how == ChordVelocity::Balance
                    ? limited(amount.from + (amount.to - amount.from) * along, limits)
                : how == ChordVelocity::Compress ? eased(v, mean + (v - mean) * (1.0 - by), limits)
                                                 : eased(v, mean + (v - mean) * (1.0 + by), limits);
            to.emplace_back(chord[n], changed);
        }
    }
    auto changed = takenEvents(events, which);
    for (std::size_t n = 0; n < which.size(); ++n)
    {
        const auto found =
            std::ranges::find(to, which[n], &std::pair<std::size_t, std::uint8_t>::first);
        if (found != to.end())
        {
            std::get<Note>(changed[n].data).velocity = found->second;
        }
    }
    return finish(events, which, changed, false);
}

std::optional<std::vector<int>> voiced(std::span<const int> pitches, Voicing how, int amount)
{
    constexpr int octave = 12;
    const auto count = static_cast<int>(pitches.size());
    if (count < 2 || (how == Voicing::Drop && (amount < 1 || count < amount)))
    {
        return std::nullopt;
    }
    std::vector<int> to(pitches.begin(), pitches.end());
    switch (how)
    {
    case Voicing::InvertUp:
        for (int n = 0; n < amount; ++n)
        {
            auto& moved = *std::ranges::min_element(to);
            const int top = std::ranges::max(to);
            while (moved <= top)
            {
                moved += octave;
            }
        }
        break;
    case Voicing::InvertDown:
        for (int n = 0; n < amount; ++n)
        {
            auto& moved = *std::ranges::max_element(to);
            const int bottom = std::ranges::min(to);
            while (moved >= bottom)
            {
                moved -= octave;
            }
        }
        break;
    case Voicing::Drop:
        to[static_cast<std::size_t>(count - amount)] -= octave;
        break;
    case Voicing::Close:
    {
        const int bass = to.front();
        for (std::size_t n = 1; n < to.size(); ++n)
        {
            int at = bass + (to[n] - bass) % octave;
            if (at == bass)
            {
                at += octave;
            }
            const auto placed = to.begin() + static_cast<std::ptrdiff_t>(n);
            while (std::find(to.begin(), placed, at) != placed)
            {
                at += octave;
            }
            to[n] = at;
        }
        break;
    }
    case Voicing::Spread:
        for (std::size_t n = 1; n < to.size(); n += 2)
        {
            to[n] += octave;
        }
        break;
    }
    auto sorted = to;
    std::ranges::sort(sorted);
    if (sorted.front() < 0 || sorted.back() > 127 ||
        std::ranges::adjacent_find(sorted) != sorted.end())
    {
        return std::nullopt;
    }
    return to;
}

std::optional<std::vector<int>> voiced(std::span<const int> pitches,
                                       std::span<const VoicingStep> steps)
{
    std::vector<int> to(pitches.begin(), pitches.end());
    for (const auto& step : steps)
    {
        // Each step takes the notes lowest first, as an inversion leaves them out of order;
        // its pitches are put back in the notes' own order.
        std::vector<std::size_t> order(to.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::ranges::stable_sort(order, {}, [&](std::size_t n) { return to[n]; });
        std::vector<int> sorted;
        for (const auto n : order)
        {
            sorted.push_back(to[n]);
        }
        const auto now = voiced(sorted, step.how, step.amount);
        if (!now)
        {
            return std::nullopt;
        }
        for (std::size_t n = 0; n < order.size(); ++n)
        {
            to[order[n]] = (*now)[n];
        }
    }
    return to;
}

namespace
{

// The notes taken, those given a new pitch by index changed to it.
Transformed withPitches(const EventList& events, std::span<const std::size_t> which,
                        std::span<const std::pair<std::size_t, std::uint8_t>> to)
{
    auto notes = takenEvents(events, which);
    for (std::size_t n = 0; n < which.size(); ++n)
    {
        const auto found =
            std::ranges::find(to, which[n], &std::pair<std::size_t, std::uint8_t>::first);
        if (found != to.end())
        {
            std::get<Note>(notes[n].data).pitch = found->second;
        }
    }
    return finish(events, which, notes, false);
}

} // namespace

Revoiced voiceChords(const EventList& events, std::span<const std::size_t> which,
                     const std::function<bool(Tick first, Tick tick)>& together, Voicing how,
                     int amount)
{
    const std::array steps{VoicingStep{.how = how, .amount = amount}};
    return voiceChords(events, which, together, steps);
}

Revoiced voiceChords(const EventList& events, std::span<const std::size_t> which,
                     const std::function<bool(Tick first, Tick tick)>& together,
                     std::span<const VoicingStep> steps)
{
    // Each note's new pitch by its index, then the notes taken changed to them.
    std::vector<std::pair<std::size_t, std::uint8_t>> to;
    std::size_t changed = 0;
    std::size_t left = 0;
    for (const auto& chord : chordsOf(events, which, together))
    {
        const auto tooFew = [&](const VoicingStep& step)
        {
            return step.how == Voicing::Drop &&
                   chord.size() < static_cast<std::size_t>(step.amount);
        };
        if (chord.size() < 2 || std::ranges::any_of(steps, tooFew))
        {
            continue;
        }
        std::vector<int> pitches;
        for (const auto i : chord)
        {
            pitches.push_back(std::get<Note>(events[i].data).pitch);
        }
        const auto now = voiced(pitches, steps);
        if (!now)
        {
            ++left;
            continue;
        }
        if (*now != pitches)
        {
            ++changed;
        }
        for (std::size_t n = 0; n < chord.size(); ++n)
        {
            to.emplace_back(chord[n], static_cast<std::uint8_t>((*now)[n]));
        }
    }
    return {.events = withPitches(events, which, to), .changed = changed, .left = left};
}

int voicingDistance(std::span<const int> from, std::span<const int> to)
{
    int distance = 0;
    if (from.size() == to.size())
    {
        for (std::size_t n = 0; n < from.size(); ++n)
        {
            distance += std::abs(from[n] - to[n]);
        }
        return distance;
    }
    const auto nearest = [](int pitch, std::span<const int> among)
    {
        int least = std::numeric_limits<int>::max();
        for (const auto other : among)
        {
            least = std::min(least, std::abs(pitch - other));
        }
        return least;
    };
    for (const auto pitch : from)
    {
        distance += nearest(pitch, to);
    }
    for (const auto pitch : to)
    {
        distance += nearest(pitch, from);
    }
    return distance;
}

std::optional<std::vector<int>> nearestVoicing(std::span<const int> pitches,
                                               std::span<const int> before,
                                               std::span<const VoicingStep> shape,
                                               PitchRange within)
{
    const auto inverted = [&](int inversions)
    {
        std::vector<VoicingStep> steps;
        if (inversions != 0)
        {
            steps.push_back({.how = inversions > 0 ? Voicing::InvertUp : Voicing::InvertDown,
                             .amount = std::abs(inversions)});
        }
        steps.insert(steps.end(), shape.begin(), shape.end());
        return voiced(pitches, steps);
    };
    return nearestVoicing(pitches, before, static_cast<int>(pitches.size()) - 1, inverted, within);
}

std::optional<std::vector<int>>
nearestVoicing(std::span<const int> pitches, std::span<const int> before, int most,
               const std::function<std::optional<std::vector<int>>(int inversions)>& inverted,
               PitchRange within)
{
    constexpr int octave = 12;
    if (pitches.size() < 2 || before.empty())
    {
        return std::nullopt;
    }
    const std::vector<int> played(pitches.begin(), pitches.end());
    struct Best
    {
        std::vector<int> pitches; // in the chord's order
        int outside = 0;          // of the range
        int distance = 0;
        int fromPlayed = 0;
        int sum = 0;
    };
    std::optional<Best> best;
    for (int inversions = -most; inversions <= most; ++inversions)
    {
        const auto shaped = inverted(inversions);
        if (!shaped)
        {
            continue;
        }
        const auto [low, high] = std::ranges::minmax(*shaped);
        // Every octave the shape fits in, within 0-127.
        for (int by = -low / octave; high + by * octave <= 127; ++by)
        {
            Best candidate{.pitches = *shaped};
            for (auto& pitch : candidate.pitches)
            {
                pitch += by * octave;
                candidate.sum += pitch;
            }
            auto sorted = candidate.pitches;
            std::ranges::sort(sorted);
            candidate.outside = within.outside(sorted.front(), sorted.back());
            candidate.distance = voicingDistance(before, sorted);
            candidate.fromPlayed = voicingDistance(played, sorted);
            const auto order = [](const Best& each)
            { return std::tie(each.outside, each.distance, each.fromPlayed, each.sum); };
            if (!best || order(candidate) < order(*best))
            {
                best = std::move(candidate);
            }
        }
    }
    if (!best)
    {
        return std::nullopt;
    }
    return std::move(best->pitches);
}

Revoiced voiceChordsNearest(const EventList& events, std::span<const std::size_t> which,
                            const std::function<bool(Tick first, Tick tick)>& together,
                            std::span<const VoicingStep> shape, PitchRange within)
{
    const auto chords = chordsOf(events, which, together);
    const auto pitchesOf = [&](std::span<const std::size_t> chord)
    {
        std::vector<int> pitches;
        for (const auto i : chord)
        {
            pitches.push_back(std::get<Note>(events[i].data).pitch);
        }
        return pitches;
    };
    // The last chord before the first taken, from the part's unmuted notes outside them.
    std::vector<int> before;
    if (!chords.empty())
    {
        const auto start = chordStart(events, chords.front());
        std::vector<std::size_t> taken(which.begin(), which.end());
        std::ranges::sort(taken);
        std::vector<std::size_t> earlier;
        for (std::size_t i = 0; i < events.size(); ++i)
        {
            if (std::holds_alternative<Note>(events[i].data) && !events[i].muted &&
                events[i].tick < start && !std::ranges::binary_search(taken, i))
            {
                earlier.push_back(i);
            }
        }
        const auto found = chordsOf(events, earlier, together);
        for (auto chord = found.rbegin(); chord != found.rend(); ++chord)
        {
            if (chord->size() >= 2)
            {
                before = pitchesOf(*chord);
                break;
            }
        }
    }
    std::vector<std::pair<std::size_t, std::uint8_t>> to;
    std::size_t changed = 0;
    std::size_t left = 0;
    std::size_t outside = 0;
    for (const auto& chord : chords)
    {
        const auto tooFew = [&](const VoicingStep& step)
        {
            return step.how == Voicing::Drop &&
                   chord.size() < static_cast<std::size_t>(step.amount);
        };
        if (chord.size() < 2)
        {
            continue;
        }
        const auto pitches = pitchesOf(chord);
        if (std::ranges::any_of(shape, tooFew))
        {
            before = pitches;
            continue;
        }
        const auto now = nearestVoicing(pitches, before.empty() ? pitches : before, shape, within);
        if (!now)
        {
            ++left;
            before = pitches;
            continue;
        }
        if (*now != pitches)
        {
            ++changed;
        }
        for (std::size_t n = 0; n < chord.size(); ++n)
        {
            to.emplace_back(chord[n], static_cast<std::uint8_t>((*now)[n]));
        }
        before = *now;
        std::ranges::sort(before);
        outside += within.outside(before.front(), before.back()) > 0 ? 1 : 0;
    }
    return {.events = withPitches(events, which, to),
            .changed = changed,
            .left = left,
            .outside = outside};
}

std::optional<VelocityRamp> parseVelocityRange(std::string_view text, bool percentages)
{
    text = trimmed(text);
    const auto dash = text.find('-');
    if (dash == std::string_view::npos)
    {
        return std::nullopt;
    }
    auto from = trimmed(text.substr(0, dash));
    auto to = trimmed(text.substr(dash + 1));
    const bool percent = from.ends_with('%') && to.ends_with('%');
    if (percent != (from.ends_with('%') || to.ends_with('%')) || (percent && !percentages))
    {
        return std::nullopt;
    }
    if (percent)
    {
        from.remove_suffix(1);
        to.remove_suffix(1);
    }
    const auto a = number(from);
    const auto b = number(to);
    const int most = percent ? 1000 : 127;
    const int least = percent ? 0 : 1;
    if (!a || !b || *a < least || *a > most || *b < least || *b > most)
    {
        return std::nullopt;
    }
    return VelocityRamp{percent, *a, *b};
}

std::optional<int> parsePercent(std::string_view text)
{
    text = trimmed(text);
    if (text.ends_with('%'))
    {
        text.remove_suffix(1);
    }
    const auto value = number(text);
    if (!value || *value < 0 || *value > 100)
    {
        return std::nullopt;
    }
    return value;
}

Transformed humanize(const EventList& events, std::span<const std::size_t> which,
                     const std::function<Tick(Tick)>& maxShift, int maxVelocity, Tick end,
                     const std::function<std::int64_t(std::int64_t, std::int64_t)>& random)
{
    auto changed = takenEvents(events, which);
    for (auto& event : changed)
    {
        auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr)
        {
            continue;
        }
        const auto most = std::max<Tick>(maxShift(event.tick), 0);
        event.tick =
            std::clamp<Tick>(event.tick + random(-most, most), 0, std::max<Tick>(end - 1, 0));
        note->velocity =
            clampedVelocity(std::int64_t{note->velocity} + random(-maxVelocity, maxVelocity));
    }
    return finish(events, which, changed, true);
}

EventList cutAt(const EventList& events, Tick tick, const std::function<bool(const Note&)>& which)
{
    EventList cut;
    for (const auto& event : events.all())
    {
        const auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr || event.tick >= tick || event.tick + note->duration <= tick ||
            !which(*note))
        {
            cut.insert(event);
            continue;
        }
        auto before = *note;
        before.duration = tick - event.tick;
        before.releaseVelocity = Note{}.releaseVelocity;
        auto after = *note;
        after.duration = event.tick + note->duration - tick;
        cut.insert({event.tick, before});
        cut.insert({tick, after});
    }
    return cut;
}

} // namespace modal::core
