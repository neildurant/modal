// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/takes.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <tuple>
#include <utility>

namespace modal::core
{

std::uint32_t activeSource(const TrackContent& part, Tick at)
{
    auto choice = std::ranges::upper_bound(part.comp, at, {}, &TakeRange::from);
    if (choice != part.comp.begin() && at < std::prev(choice)->to)
    {
        return std::prev(choice)->take;
    }
    for (auto take = part.takes.rbegin(); take != part.takes.rend(); ++take)
    {
        if (at >= take->from && at < take->to)
        {
            return take->id;
        }
    }
    return 0;
}

std::vector<TakeRange> activeTakeRanges(const TrackContent& part, Tick from, Tick to)
{
    if (from >= to)
    {
        return {};
    }
    std::vector<Tick> boundaries{from, to};
    const auto addBoundaries = [&](const auto& ranges)
    {
        for (const auto& range : ranges)
        {
            if (range.from > from && range.from < to)
            {
                boundaries.push_back(range.from);
            }
            if (range.to > from && range.to < to)
            {
                boundaries.push_back(range.to);
            }
        }
    };
    addBoundaries(part.takes);
    addBoundaries(part.comp);
    std::ranges::sort(boundaries);
    const auto duplicates = std::ranges::unique(boundaries);
    boundaries.erase(duplicates.begin(), duplicates.end());

    std::vector<TakeRange> result;
    for (std::size_t i = 1; i < boundaries.size(); ++i)
    {
        const auto start = boundaries[i - 1];
        const auto source = activeSource(part, start);
        if (!result.empty() && result.back().take == source)
        {
            result.back().to = boundaries[i];
        }
        else
        {
            result.push_back({start, boundaries[i], source});
        }
    }
    return result;
}

std::optional<std::uint32_t> playingTake(const TrackContent& part, Tick at)
{
    const auto source = activeSource(part, at);
    return source == 0 ? std::nullopt : std::optional{source};
}

bool hasNone(const TrackContent& part)
{
    return std::ranges::any_of(part.comp, [](const TakeRange& range) { return range.take == 0; });
}

bool hasComping(const TrackContent& part)
{
    // A range chosen silent is a choice; one choosing a take is only where takes overlap.
    if (hasNone(part))
    {
        return true;
    }
    for (std::size_t i = 0; i < part.takes.size(); ++i)
    {
        for (std::size_t j = i + 1; j < part.takes.size(); ++j)
        {
            const auto& a = part.takes[i];
            const auto& b = part.takes[j];
            if (a.from < b.to && b.from < a.to)
            {
                return true;
            }
        }
    }
    return false;
}

ResolvedComp resolveComp(const TrackContent& part)
{
    ResolvedComp resolved;
    for (const auto& take : part.takes)
    {
        for (const auto& event : take.events.all())
        {
            if (activeSource(part, event.tick) == take.id)
            {
                const auto at = resolved.events.insert(event);
                resolved.takes.insert(resolved.takes.begin() + static_cast<std::ptrdiff_t>(at),
                                      take.id);
            }
        }
    }
    return resolved;
}

EventList playingEvents(const TrackContent& part)
{
    return resolveComp(part).events;
}

namespace
{

constexpr std::array<std::uint8_t, 3> kPedals{64, 66, 67}; // sustain, sostenuto, soft
constexpr int kPedalDown = 64;
constexpr Tick kNever = std::numeric_limits<Tick>::max();

bool isPedal(std::uint8_t controller)
{
    return std::ranges::find(kPedals, controller) != kPedals.end();
}

bool isDown(std::optional<int> value)
{
    return value && *value >= kPedalDown;
}

// Whether sending a pedal's value would change nothing: a release while up, or a press while
// down at that value.
bool changesNothing(std::optional<int> state, int value)
{
    return isDown(state) ? value == *state : value < kPedalDown;
}

// One stream of events a join rule follows, such as a pedal or pitch bend: whether an event is
// in it, its value, an event setting a value, and the value it rests at before any event, if it
// has one.
struct Stream
{
    JoinStream id;
    std::function<std::optional<int>(const Event&)> value;
    std::function<EventData(int)> make;
    std::optional<int> rest;
};

Stream streamOf(JoinStream id)
{
    using Kind = JoinStream::Kind;
    switch (id.kind)
    {
    case Kind::Controller:
        return {id,
                [n = id.number](const Event& event) -> std::optional<int>
                {
                    const auto* cc = std::get_if<ControlChange>(&event.data);
                    return cc && cc->controller == n ? std::optional<int>{cc->value} : std::nullopt;
                },
                [n = id.number](int value) -> EventData
                { return ControlChange{n, static_cast<std::uint8_t>(value)}; }, std::nullopt};
    case Kind::Program:
        return {id,
                [](const Event& event) -> std::optional<int>
                {
                    const auto* program = std::get_if<ProgramChange>(&event.data);
                    return program ? std::optional<int>{program->program} : std::nullopt;
                },
                [](int value) -> EventData
                { return ProgramChange{static_cast<std::uint8_t>(value)}; }, std::nullopt};
    case Kind::PitchBend:
        return {id,
                [](const Event& event) -> std::optional<int>
                {
                    const auto* bent = std::get_if<PitchBend>(&event.data);
                    return bent ? std::optional<int>{bent->value} : std::nullopt;
                },
                [](int value) -> EventData { return PitchBend{static_cast<std::int16_t>(value)}; },
                0};
    case Kind::Pressure:
        return {id,
                [](const Event& event) -> std::optional<int>
                {
                    const auto* pressed = std::get_if<ChannelPressure>(&event.data);
                    return pressed ? std::optional<int>{pressed->value} : std::nullopt;
                },
                [](int value) -> EventData
                { return ChannelPressure{static_cast<std::uint8_t>(value)}; }, 0};
    case Kind::Note:
        break;
    }
    return {id, [](const Event&) -> std::optional<int> { return std::nullopt; },
            [](int) -> EventData { return ControlChange{}; }, std::nullopt};
}

// The value a take's own events leave at a tick, before it.
std::optional<int> valueBefore(const EventList& events, const Stream& stream, Tick at)
{
    std::optional<int> value;
    for (const auto& event : events.all())
    {
        if (event.tick >= at)
        {
            break;
        }
        if (const auto v = stream.value(event))
        {
            value = v;
        }
    }
    return value;
}

// The resolved events of a stream in each range, by index, in time order.
std::vector<std::vector<std::size_t>>
inRanges(const ResolvedComp& resolved, std::span<const TakeRange> ranges, const Stream& stream)
{
    std::vector<std::vector<std::size_t>> found(ranges.size());
    std::size_t range = 0;
    const auto events = resolved.events.all();
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (!stream.value(events[i]))
        {
            continue;
        }
        while (range < ranges.size() && events[i].tick >= ranges[range].to)
        {
            ++range;
        }
        if (range < ranges.size() && events[i].tick >= ranges[range].from)
        {
            found[range].push_back(i);
        }
    }
    return found;
}

// Every range of the part, None's and gaps included, over the time its takes and choices cover.
std::vector<TakeRange> partRanges(const TrackContent& part)
{
    Tick from = kNever;
    Tick to = 0;
    for (const auto& take : part.takes)
    {
        from = std::min(from, take.from);
        to = std::max(to, take.to);
    }
    for (const auto& range : part.comp)
    {
        from = std::min(from, range.from);
        to = std::max(to, range.to);
    }
    return from < to ? activeTakeRanges(part, from, to) : std::vector<TakeRange>{};
}

// The rule at the join into a range, chosen or the default.
const JoinChoice* choiceAt(const TrackContent& part, const Join& join, JoinStream stream)
{
    const auto it =
        std::ranges::find_if(part.joins,
                             [&](const JoinChoice& choice)
                             {
                                 return choice.at == join.at && choice.outgoing == join.outgoing &&
                                        choice.incoming == join.incoming && choice.stream == stream;
                             });
    return it == part.joins.end() ? nullptr : &*it;
}

JoinRule ruleAt(const TrackContent& part, const Join& join, JoinStream stream)
{
    const auto* choice = choiceAt(part, join, stream);
    return choice ? choice->rule : defaultJoinRule(stream);
}

Join joinInto(std::span<const TakeRange> ranges, std::size_t r)
{
    return {ranges[r].from, ranges[r - 1].take, ranges[r].take};
}

// The range a tick is in, or the number of ranges if none.
std::size_t rangeAt(std::span<const TakeRange> ranges, Tick at)
{
    const auto it = std::ranges::upper_bound(ranges, at, {}, &TakeRange::from);
    if (it == ranges.begin() || at >= std::prev(it)->to)
    {
        return ranges.size();
    }
    return static_cast<std::size_t>(std::distance(ranges.begin(), std::prev(it)));
}

struct JoinResult
{
    std::vector<Event> added;
    std::vector<std::size_t> dropped; // indices into the resolved events
};

void pedalAtJoins(const TrackContent& part, const ResolvedComp& resolved,
                  std::span<const TakeRange> ranges, const Stream& stream, JoinResult& result)
{
    const auto events = resolved.events.all();
    const auto valueOf = [&](std::size_t i) { return *stream.value(events[i]); };
    const auto found = inRanges(resolved, ranges, stream);
    std::optional<int> state; // the value sent last
    // The press playing from before a join, until its take releases it.
    struct Held
    {
        int value;
        Tick release;
        int releaseValue;
    };
    std::optional<Held> held;
    for (std::size_t r = 0; r < ranges.size(); ++r)
    {
        const auto& range = ranges[r];
        const auto& here = found[r];
        bool dropFirst = false;
        std::optional<Tick> releasedAt; // an outgoing release sent inside this range
        int releasedValue = 0;
        if (r > 0)
        {
            const auto at = range.from;
            const auto rule = ruleAt(part, joinInto(ranges, r), stream.id);
            if (!held && isDown(state))
            {
                Held made{*state, kNever, 0};
                if (const auto* take = part.take(ranges[r - 1].take))
                {
                    for (const auto& event : take->events.startingIn(at, kNever))
                    {
                        if (const auto v = stream.value(event); v && *v < kPedalDown)
                        {
                            made.release = event.tick;
                            made.releaseValue = *v;
                            break;
                        }
                    }
                }
                held = made;
            }
            const auto* incoming = part.take(range.take);
            const auto entry = incoming ? valueBefore(incoming->events, stream, at) : std::nullopt;
            const bool entryDown = isDown(entry);
            const auto first = here.empty() ? kNever : events[here.front()].tick;
            if (rule == JoinRule::IncomingOnly)
            {
                // The incoming take's own state from the join, unless it has an event there.
                held.reset();
                if (incoming != nullptr && first != at && !changesNothing(state, entry.value_or(0)))
                {
                    result.added.push_back({at, stream.make(entry.value_or(0))});
                    state = entry.value_or(0);
                }
            }
            else
            {
                // Down at the join if either holds it, the higher value where both do, unless
                // the incoming take has an event of its own there.
                if ((held || entryDown) && first != at)
                {
                    const auto value = std::max(held ? held->value : 0, entryDown ? *entry : 0);
                    if (state != value)
                    {
                        result.added.push_back({at, stream.make(value)});
                        state = value;
                    }
                }
                if (held && rule == JoinRule::OutgoingRelease)
                {
                    // The outgoing release whatever the incoming take does.
                    if (held->release < range.to)
                    {
                        result.added.push_back({held->release, stream.make(held->releaseValue)});
                        releasedAt = held->release;
                        releasedValue = held->releaseValue;
                        held.reset();
                    }
                }
                else if (held)
                {
                    if (first <= held->release)
                    {
                        held.reset(); // the incoming take's own pedalling from here
                    }
                    else if (held->release < range.to)
                    {
                        if (!entryDown)
                        {
                            result.added.push_back(
                                {held->release, stream.make(held->releaseValue)});
                            state = held->releaseValue;
                        }
                        held.reset();
                    }
                }
            }
            // After an outgoing release the incoming take's first event follows that.
            const auto then =
                releasedAt && first > *releasedAt ? std::optional<int>{releasedValue} : state;
            dropFirst = !here.empty() && changesNothing(then, valueOf(here.front()));
            if (dropFirst)
            {
                result.dropped.push_back(here.front());
            }
        }
        for (std::size_t n = dropFirst ? 1 : 0; n < here.size(); ++n)
        {
            state = valueOf(here[n]);
        }
        if (releasedAt && (here.empty() || events[here.back()].tick < *releasedAt))
        {
            state = releasedValue;
        }
    }
}

// Program changes go with the bank the incoming take had chosen for them, sent before them.
void addBank(const Take& take, Tick before, Tick at, JoinResult& result)
{
    for (const std::uint8_t controller : {std::uint8_t{0}, std::uint8_t{32}})
    {
        const auto stream = streamOf({JoinStream::Kind::Controller, controller});
        if (const auto value = valueBefore(take.events, stream, before))
        {
            result.added.push_back({at, stream.make(*value)});
        }
    }
}

// A stream's value at each join as its rule has it: carried on, the incoming take's own at the
// join (its rest value where it has none) or its first after the join.
void valueAtJoins(const TrackContent& part, const ResolvedComp& resolved,
                  std::span<const TakeRange> ranges, const Stream& stream,
                  const ProgramState& before, JoinResult& result)
{
    const auto events = resolved.events.all();
    const auto found = inRanges(resolved, ranges, stream);
    const bool program = stream.id.kind == JoinStream::Kind::Program;
    std::optional<int> state = program ? before.program : std::nullopt;
    // The bank playing at a tick: one sent at an earlier join, or else the comp's last before
    // it, or what played as the part started.
    std::vector<Event> banks; // sent at joins
    const auto bankAt = [&](std::uint8_t controller, Tick at)
    {
        std::optional<int> value = controller == 0 ? before.bankMsb : before.bankLsb;
        Tick when = -1;
        const auto bank = streamOf({JoinStream::Kind::Controller, controller});
        for (const auto& event : events)
        {
            if (event.tick >= at)
                break;
            if (const auto v = bank.value(event))
            {
                value = v;
                when = event.tick;
            }
        }
        for (const auto& event : banks)
        {
            if (event.tick < at && event.tick >= when)
            {
                if (const auto v = bank.value(event))
                    value = v;
            }
        }
        return value;
    };
    for (std::size_t r = 0; r < ranges.size(); ++r)
    {
        const auto& range = ranges[r];
        const auto& here = found[r];
        const auto* incoming = part.take(range.take);
        if (r > 0 && incoming != nullptr &&
            (here.empty() || events[here.front()].tick != range.from))
        {
            const auto rule = ruleAt(part, joinInto(ranges, r), stream.id);
            std::optional<int> value;
            Tick source = range.from; // where the incoming take sets it
            if (rule == JoinRule::AtEntry)
            {
                value = valueBefore(incoming->events, stream, range.from);
                if (!value)
                {
                    value = stream.rest;
                }
            }
            else if (rule == JoinRule::Next && !here.empty())
            {
                value = stream.value(events[here.front()]);
                source = events[here.front()].tick + 1;
            }
            const auto playing = state ? state : stream.rest;
            bool changes = value && playing != value;
            // The same program in another bank is another sound.
            for (const std::uint8_t controller : {std::uint8_t{0}, std::uint8_t{32}})
            {
                if (!program || !value)
                    break;
                const auto bank = valueBefore(
                    incoming->events, streamOf({JoinStream::Kind::Controller, controller}), source);
                changes = changes || (bank && bank != bankAt(controller, range.from));
            }
            if (changes)
            {
                if (program)
                {
                    const auto first = static_cast<std::ptrdiff_t>(result.added.size());
                    addBank(*incoming, source, range.from, result);
                    banks.insert(banks.end(), result.added.begin() + first, result.added.end());
                }
                result.added.push_back({range.from, stream.make(*value)});
                state = value;
                // Next moves the incoming take's first value to the join, rather than sending
                // it twice.
                if (rule == JoinRule::Next)
                {
                    result.dropped.push_back(here.front());
                }
            }
        }
        for (const auto i : here)
        {
            state = stream.value(events[i]);
        }
    }
}

// The streams the rules follow in a part: the pedals, pitch bend and aftertouch always, and
// controllers and the program where a rule is chosen for them, as they carry on otherwise.
std::vector<JoinStream> followedStreams(const TrackContent& part)
{
    using Kind = JoinStream::Kind;
    std::vector<JoinStream> streams;
    for (const auto pedal : kPedals)
    {
        streams.push_back({Kind::Controller, pedal});
    }
    streams.push_back({Kind::PitchBend, 0});
    streams.push_back({Kind::Pressure, 0});
    for (const auto& choice : part.joins)
    {
        if (choice.stream.kind != Kind::Note &&
            std::ranges::find(streams, choice.stream) == streams.end())
        {
            streams.push_back(choice.stream);
        }
    }
    return streams;
}

} // namespace

std::optional<PerformedComp> performComp(const TrackContent& part, const ResolvedComp& resolved,
                                         const ProgramState& before)
{
    if (part.takes.size() < 2 && part.comp.empty())
    {
        return std::nullopt;
    }
    const auto ranges = partRanges(part);
    if (ranges.size() < 2)
    {
        return std::nullopt;
    }
    const auto events = resolved.events.all();

    // Notes of a pitch from another take starting before one ends: by default it's retriggered,
    // ending there; tied, it plays to the later end and the incoming one goes; kept, it plays to
    // its end and the incoming one goes.
    std::vector<Tick> ends(events.size(), -1);
    std::vector<bool> droppedNotes(events.size(), false);
    std::array<std::vector<std::size_t>, 128> byPitch;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (const auto* note = std::get_if<Note>(&events[i].data))
        {
            byPitch[note->pitch].push_back(i);
        }
    }
    std::vector<JoinedNote> joined;
    for (const auto& notes : byPitch)
    {
        for (std::size_t n = 0; n < notes.size(); ++n)
        {
            if (droppedNotes[notes[n]])
            {
                continue;
            }
            const auto& event = events[notes[n]];
            const auto& note = std::get<Note>(event.data);
            const auto end = event.tick + note.duration;
            for (std::size_t later = n + 1; later < notes.size() && events[notes[later]].tick < end;
                 ++later)
            {
                const auto j = notes[later];
                if (resolved.takes[j] == resolved.takes[notes[n]])
                {
                    continue;
                }
                const auto r = rangeAt(ranges, events[j].tick);
                const auto rule =
                    r > 0 && r < ranges.size()
                        ? ruleAt(part, joinInto(ranges, r), {JoinStream::Kind::Note, note.pitch})
                        : JoinRule::Retrigger;
                if (rule == JoinRule::Tie)
                {
                    const auto& incoming = std::get<Note>(events[j].data);
                    ends[notes[n]] = std::max(end, events[j].tick + incoming.duration);
                    droppedNotes[j] = true;
                    if (ends[notes[n]] != end)
                    {
                        joined.push_back({event.tick, note.pitch, ends[notes[n]]});
                    }
                }
                else if (rule == JoinRule::KeepOutgoing)
                {
                    droppedNotes[j] = true;
                }
                else
                {
                    ends[notes[n]] = events[j].tick;
                    joined.push_back({event.tick, note.pitch, ends[notes[n]]});
                }
                if (droppedNotes[j])
                {
                    joined.push_back({events[j].tick, note.pitch, events[j].tick});
                }
                break;
            }
        }
    }

    JoinResult joins;
    for (const auto& id : followedStreams(part))
    {
        const auto stream = streamOf(id);
        if (id.kind == JoinStream::Kind::Controller && isPedal(id.number))
        {
            pedalAtJoins(part, resolved, ranges, stream, joins);
        }
        else
        {
            valueAtJoins(part, resolved, ranges, stream, before, joins);
        }
    }
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (droppedNotes[i])
        {
            joins.dropped.push_back(i);
        }
    }

    const bool lengthened = std::ranges::any_of(ends, [](Tick end) { return end >= 0; });
    if (!lengthened && joins.added.empty() && joins.dropped.empty())
    {
        return std::nullopt;
    }
    std::ranges::sort(joins.dropped);
    PerformedComp performed;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (std::ranges::binary_search(joins.dropped, i))
        {
            continue;
        }
        auto event = events[i];
        if (ends[i] >= 0)
        {
            std::get<Note>(event.data).duration = ends[i] - event.tick;
        }
        performed.events.insert(std::move(event));
    }
    for (auto& event : joins.added)
    {
        performed.events.insert(std::move(event));
    }
    std::ranges::sort(joined, {},
                      [](const JoinedNote& note) { return std::pair{note.start, note.pitch}; });
    performed.notes = std::move(joined);
    return performed;
}

EventList performedEvents(const TrackContent& part)
{
    auto resolved = resolveComp(part);
    if (auto performed = performComp(part, resolved))
    {
        return std::move(performed->events);
    }
    return std::move(resolved.events);
}

std::vector<Join> partJoins(const TrackContent& part)
{
    const auto ranges = partRanges(part);
    std::vector<Join> joins;
    for (std::size_t r = 1; r < ranges.size(); ++r)
    {
        joins.push_back(joinInto(ranges, r));
    }
    return joins;
}

std::vector<Tick> joinTimes(const Song& song, TrackId track)
{
    std::vector<Tick> times;
    for (std::size_t i = 0; i < song.sections().size(); ++i)
    {
        if (const auto* part = song.sections()[i]->content(track))
        {
            for (const auto& join : partJoins(*part))
            {
                times.push_back(song.sectionStart(i) + join.at);
            }
        }
    }
    return times;
}

bool hasChoices(const TrackContent& part, const Join& join)
{
    return std::ranges::any_of(part.joins,
                               [&](const JoinChoice& choice)
                               {
                                   return choice.at == join.at &&
                                          choice.outgoing == join.outgoing &&
                                          choice.incoming == join.incoming;
                               });
}

std::vector<JoinItem> joinItems(const TrackContent& part, const Join& join)
{
    using Kind = JoinStream::Kind;
    const auto ranges = partRanges(part);
    const auto r = rangeAt(ranges, join.at);
    if (r == 0 || r == ranges.size() || joinInto(ranges, r) != join)
    {
        return {};
    }
    const auto& range = ranges[r];
    const auto resolved = resolveComp(part);
    const auto events = resolved.events.all();
    const auto performed = performComp(part, resolved);
    const auto played = performed ? performed->events.all() : events;
    const auto* incoming = part.take(join.incoming);
    std::vector<JoinItem> items;
    const auto item = [&](JoinStream stream)
    {
        const auto* choice = choiceAt(part, join, stream);
        JoinItem made;
        made.stream = stream;
        made.rule = choice ? choice->rule : defaultJoinRule(stream);
        made.chosen = choice != nullptr;
        return made;
    };

    // Notes: each outgoing note overlapped by one of its pitch from the incoming range.
    std::vector<JoinItem> notes;
    for (std::size_t i = 0; i < events.size() && events[i].tick < join.at; ++i)
    {
        const auto* note = std::get_if<Note>(&events[i].data);
        if (!note || events[i].tick + note->duration <= join.at)
        {
            continue;
        }
        const auto end = events[i].tick + note->duration;
        for (std::size_t j = i + 1; j < events.size() && events[j].tick < std::min(end, range.to);
             ++j)
        {
            const auto* other = std::get_if<Note>(&events[j].data);
            if (other && other->pitch == note->pitch && events[j].tick >= join.at &&
                resolved.takes[j] != resolved.takes[i])
            {
                auto made = item({Kind::Note, note->pitch});
                made.outgoingStart = events[i].tick;
                made.outgoingEnd = end;
                made.incomingStart = events[j].tick;
                made.incomingEnd = events[j].tick + other->duration;
                notes.push_back(made);
                break;
            }
        }
    }
    std::ranges::sort(notes, {}, [](const JoinItem& made) { return made.stream.number; });
    items = std::move(notes);

    const auto ramped = [&](const Stream& stream)
    {
        return std::ranges::any_of(part.ramps,
                                   [&](const ControllerRamp& ramp)
                                   {
                                       return ramp.start <= join.at && join.at <= ramp.end() &&
                                              ramp.lane.shows(stream.make(0));
                                   });
    };
    const auto describe = [&](JoinStream id)
    {
        const auto stream = streamOf(id);
        auto made = item(id);
        made.carried =
            valueBefore(performed ? performed->events : resolved.events, stream, join.at);
        if (!made.carried)
        {
            made.carried = stream.rest;
        }
        if (incoming != nullptr)
        {
            made.entry = valueBefore(incoming->events, stream, join.at);
            if (!made.entry)
            {
                made.entry = stream.rest;
            }
            for (const auto& event : incoming->events.startingIn(join.at, range.to))
            {
                if (const auto value = stream.value(event))
                {
                    made.next = value;
                    made.nextAt = event.tick;
                    break;
                }
            }
        }
        return std::pair{made, stream};
    };
    // Pedals either take holds at the join.
    for (const auto pedal : kPedals)
    {
        const auto made = describe({Kind::Controller, pedal}).first;
        if (made.chosen || isDown(made.carried) || isDown(made.entry))
        {
            items.push_back(made);
        }
    }
    // Controllers and the program wherever the incoming take's value differs from what's
    // carried; pitch bend and aftertouch too.
    std::vector<JoinStream> others;
    const auto consider = [&](const Event& event)
    {
        if (const auto* cc = std::get_if<ControlChange>(&event.data);
            cc && !isPedal(cc->controller))
        {
            others.push_back({Kind::Controller, cc->controller});
        }
        else if (std::holds_alternative<ProgramChange>(event.data))
        {
            others.push_back({Kind::Program, 0});
        }
    };
    for (const auto& event : played)
    {
        if (event.tick >= join.at)
        {
            break;
        }
        consider(event);
    }
    if (incoming != nullptr)
    {
        for (const auto& event : incoming->events.all())
        {
            if (event.tick >= range.to)
            {
                break;
            }
            consider(event);
        }
    }
    others.push_back({Kind::PitchBend, 0});
    others.push_back({Kind::Pressure, 0});
    std::ranges::sort(others);
    const auto unique = std::ranges::unique(others);
    others.erase(unique.begin(), unique.end());
    for (const auto id : others)
    {
        const auto described = describe(id);
        const auto& made = described.first;
        const auto& stream = described.second;
        if (incoming == nullptr || ramped(stream))
        {
            continue;
        }
        // An event of the incoming take's own at the join takes effect there.
        const bool authored = std::ranges::any_of(incoming->events.startingIn(join.at, join.at + 1),
                                                  [&](const Event& event)
                                                  { return stream.value(event).has_value(); });
        const bool differs =
            (made.entry && made.entry != made.carried) || (made.next && made.next != made.carried);
        if (made.chosen || (!authored && differs))
        {
            items.push_back(made);
        }
    }
    return items;
}

bool chooseJoinRule(TrackContent& part, const Join& join, JoinStream stream, JoinRule rule)
{
    if (std::ranges::find(joinRules(stream), rule) == joinRules(stream).end())
    {
        return false;
    }
    const auto before = ruleAt(part, join, stream);
    std::erase_if(part.joins,
                  [&](const JoinChoice& choice)
                  {
                      return choice.at == join.at && choice.outgoing == join.outgoing &&
                             choice.incoming == join.incoming && choice.stream == stream;
                  });
    if (rule != defaultJoinRule(stream))
    {
        part.joins.push_back({join.at, join.outgoing, join.incoming, stream, rule});
    }
    keepJoinChoices(part);
    return before != rule;
}

std::optional<JoinLimits> joinLimits(const TrackContent& part, const Join& join)
{
    using Why = JoinLimit::Why;
    const auto ranges = partRanges(part);
    const auto r = rangeAt(ranges, join.at);
    if (r == 0 || r >= ranges.size() || joinInto(ranges, r) != join)
    {
        return std::nullopt;
    }
    const auto& before = ranges[r - 1];
    const auto& after = ranges[r];
    JoinLimits limits{
        .earliest = {before.from + 1, r > 1 ? Why::JoinBefore : Why::PartStarts, before.from},
        .latest = {after.to - 1, r + 1 < ranges.size() ? Why::JoinAfter : Why::PartEnds, after.to}};
    if (const auto* incoming = part.take(join.incoming);
        incoming != nullptr && incoming->from >= limits.earliest.at)
    {
        limits.earliest = {incoming->from, Why::IncomingStarts, incoming->from};
    }
    if (const auto* outgoing = part.take(join.outgoing);
        outgoing != nullptr && outgoing->to <= limits.latest.at)
    {
        limits.latest = {outgoing->to, Why::OutgoingEnds, outgoing->to};
    }
    return limits;
}

bool moveJoin(TrackContent& part, const Join& join, Tick to)
{
    const auto limits = joinLimits(part, join);
    if (!limits || to < limits->earliest.at || to > limits->latest.at)
    {
        return false;
    }
    if (to == join.at)
    {
        return true;
    }
    if (to < join.at)
    {
        assignTake(part, {to, join.at, join.incoming});
    }
    else
    {
        assignTake(part, {join.at, to, join.outgoing});
    }
    for (auto& choice : part.joins)
    {
        if (choice.at == join.at && choice.outgoing == join.outgoing &&
            choice.incoming == join.incoming)
        {
            choice.at = to;
        }
    }
    keepJoinChoices(part);
    return true;
}

void keepJoinChoices(TrackContent& part)
{
    if (part.joins.empty())
    {
        return;
    }
    const auto joins = partJoins(part);
    std::erase_if(part.joins,
                  [&](const JoinChoice& choice)
                  {
                      const Join join{choice.at, choice.outgoing, choice.incoming};
                      const auto rules = joinRules(choice.stream);
                      return std::ranges::find(joins, join) == joins.end() ||
                             choice.rule == defaultJoinRule(choice.stream) ||
                             std::ranges::find(rules, choice.rule) == rules.end();
                  });
    const auto key = [](const JoinChoice& choice)
    { return std::tuple{choice.at, choice.outgoing, choice.incoming, choice.stream}; };
    std::ranges::sort(part.joins, {}, key);
    const auto repeated = std::ranges::unique(part.joins, {}, key);
    part.joins.erase(repeated.begin(), repeated.end());
}

namespace
{

// The take an event at a tick goes into, made or grown if need be.
Take& takeFor(TrackContent& part, Tick at, Tick length, const NewTakeId& newId)
{
    if (const auto id = activeSource(part, at); id != 0)
    {
        return *std::ranges::find(part.takes, id, &Take::id);
    }
    const auto added = [&](Tick from, Tick to) -> Take&
    {
        const auto colour = part.newTakeColour();
        return part.takes.emplace_back(Take{newId(), from, to, 0, {}, colour});
    };
    const auto none = std::ranges::find_if(part.comp, [&](const TakeRange& range)
                                           { return at >= range.from && at < range.to; });
    if (none != part.comp.end())
    {
        const auto range = *none;
        auto& made = added(range.from, range.to);
        assignTake(part, {range.from, range.to, made.id});
        return made;
    }
    if (part.takes.empty())
    {
        return added(0, length);
    }
    // A gap: no take covers it, so it lies between where one ends and the next starts.
    Tick gapFrom = 0;
    Tick gapTo = length;
    for (const auto& take : part.takes)
    {
        if (take.to <= at)
        {
            gapFrom = std::max(gapFrom, take.to);
        }
        else
        {
            gapTo = std::min(gapTo, take.from);
        }
    }
    const auto newest = [&](auto matches) -> Take*
    {
        const auto it = std::ranges::find_if(part.takes.rbegin(), part.takes.rend(), matches);
        return it == part.takes.rend() ? nullptr : &*it;
    };
    if (auto* before = newest([&](const Take& take) { return take.to == gapFrom; }))
    {
        before->to = gapTo;
        return *before;
    }
    auto* after = newest([&](const Take& take) { return take.from == gapTo; });
    after->from = gapFrom;
    return *after;
}

} // namespace

void replacePlayingEvents(TrackContent& part, EventList events, Tick length, const NewTakeId& newId)
{
    const auto hide = [&](EventList& source, std::uint32_t id)
    {
        EventList hidden;
        for (const auto& event : source.all())
        {
            if (activeSource(part, event.tick) != id)
            {
                hidden.insert(event);
            }
        }
        source = std::move(hidden);
    };
    const bool held =
        std::ranges::any_of(part.takes, [](const Take& take) { return !take.events.empty(); });
    for (auto& take : part.takes)
    {
        hide(take.events, take.id);
    }
    for (auto event : events.all())
    {
        const auto at = event.tick;
        takeFor(part, at, length, newId).events.insert(std::move(event));
    }
    // A part whose only take has lost all it held is empty again, as it was before entering
    // material made the take. A take made empty by hand stays, as it was asked for.
    if (held && part.takes.size() == 1 && part.comp.empty() && part.takes[0].events.empty())
    {
        part.takes.clear();
    }
}

void assignTake(TrackContent& part, TakeRange range)
{
    std::vector<TakeRange> choices;
    for (auto old : part.comp)
    {
        if (old.to <= range.from || old.from >= range.to)
        {
            choices.push_back(old);
        }
        else
        {
            if (old.from < range.from)
            {
                choices.push_back({old.from, range.from, old.take});
            }
            if (old.to > range.to)
            {
                choices.push_back({range.to, old.to, old.take});
            }
        }
    }
    choices.push_back(range);
    std::ranges::sort(choices, {}, &TakeRange::from);
    part.comp.clear();
    for (const auto& choice : choices)
    {
        if (!part.comp.empty() && part.comp.back().to == choice.from &&
            part.comp.back().take == choice.take)
        {
            part.comp.back().to = choice.to;
        }
        else
        {
            part.comp.push_back(choice);
        }
    }
}

bool chooseTake(Song& song, std::size_t section, TrackId track, std::uint32_t take)
{
    if (section >= song.sections().size())
    {
        return false;
    }
    const auto* part = song.sections()[section]->content(track);
    const auto* chosen = part ? part->take(take) : nullptr;
    return chosen && song.updatePart(section, track, [&](TrackContent& edited)
                                     { assignTake(edited, {chosen->from, chosen->to, take}); });
}

bool restoreTake(Song& song, std::size_t section, TrackId track, std::uint32_t take)
{
    if (section >= song.sections().size())
    {
        return false;
    }
    const auto* part = song.sections()[section]->content(track);
    const auto* restored = part ? part->take(take) : nullptr;
    if (!restored)
    {
        return false;
    }
    const auto ranges = activeTakeRanges(*part, restored->from, restored->to);
    if (std::ranges::all_of(ranges, [&](const TakeRange& range) { return range.take == take; }))
    {
        return false;
    }
    return chooseTake(song, section, track, take);
}

std::uint32_t bakeComp(Song& song, std::size_t section, TrackId track)
{
    if (section >= song.sections().size())
    {
        return 0;
    }
    const auto* part = song.sections()[section]->content(track);
    if (!part || part->takes.empty() || (part->takes.size() == 1 && !hasNone(*part)))
    {
        return 0;
    }
    const auto length = song.sections()[section]->length();
    const auto id = song.nextTakeId();
    const bool baked = song.updatePart(
        section, track,
        [&](TrackContent& edited)
        {
            Take made{id, 0, length, 0, performedEvents(edited), edited.newTakeColour()};
            edited.comp.clear();
            edited.takes = {std::move(made)};
        });
    return baked ? id : 0;
}

std::uint32_t bakeCompToTrack(Song& song, TrackId source, TrackId destination, Tick from, Tick to)
{
    if (source == destination || from >= to || from < 0)
    {
        return 0;
    }
    if (const auto* onto = song.track(destination);
        onto != nullptr && onto->drumMap &&
        std::ranges::any_of(song.chordObjects(source), [&](const ChordObject& object)
                            { return object.start < to && object.end() > from; }))
    {
        return 0; // a track with a drum map can't have chord objects
    }
    // Everything is read before the song changes, as each change rebuilds what it plays.
    struct Piece
    {
        std::size_t section;
        TrackContent part;
    };
    std::vector<Piece> pieces;
    // What plays, the join rules applied.
    const auto& played = song.performedEvents(source);
    const auto& there = song.performedEvents(destination);
    const auto id = song.nextTakeId();
    for (std::size_t s = song.sectionAt(from); s < song.sections().size(); ++s)
    {
        const auto start = song.sectionStart(s);
        const auto end = song.sectionStart(s + 1);
        const auto first = std::max(from, start);
        const auto last = std::min(to, end);
        if (first >= last)
        {
            break;
        }
        const auto& section = *song.sections()[s];
        const auto* had = section.content(destination);
        const auto* sourcePart = section.content(source);
        const auto in = played.startingIn(first, last);
        if (in.empty() && (had == nullptr || there.startingIn(first, last).empty()) &&
            (sourcePart == nullptr || (sourcePart->ramps.empty() && sourcePart->chords.empty())) &&
            (had == nullptr || had->chords.empty()))
        {
            continue;
        }
        TrackContent part;
        // The source's ramps go as ramps, making their events again.
        if (sourcePart != nullptr)
        {
            for (const auto& ramp : sourcePart->ramps)
            {
                if (ramp.start >= first - start && ramp.start < last - start)
                {
                    part.ramps.push_back(ramp);
                }
            }
        }
        const auto copied = part.ramps.size();
        Take take{id, 0, section.length(), 0, {}, 0};
        const auto add = [&](std::span<const Event> events, bool ownedByCopies)
        {
            for (auto event : events)
            {
                event.tick -= start;
                if (ownedByCopies &&
                    std::ranges::any_of(part.ramps.begin(),
                                        part.ramps.begin() + static_cast<std::ptrdiff_t>(copied),
                                        [&](const ControllerRamp& ramp)
                                        { return ramp.owns(event); }))
                {
                    continue;
                }
                take.events.insert(std::move(event));
            }
        };
        add(there.startingIn(start, first), false);
        add(in, true);
        add(there.startingIn(last, end), false);
        const auto inRange = [&](const ControllerRamp& ramp)
        { return ramp.end() >= first - start && ramp.start < last - start; };
        if (had != nullptr)
        {
            for (const auto& ramp : had->ramps)
            {
                if (!inRange(ramp))
                {
                    part.ramps.push_back(ramp);
                }
            }
            take.colour = had->newTakeColour();
        }
        std::ranges::sort(part.ramps, {}, &ControllerRamp::start);
        // Chord objects as ramps are: the source's in the range, cut to it, in place of the
        // destination's there, which are cut to what's outside it.
        const auto cutTo = [](ChordObject object, Tick from, Tick to) -> std::optional<ChordObject>
        {
            const auto start = std::max(object.start, from);
            const auto end = std::min(object.end(), to);
            if (start >= end)
            {
                return std::nullopt;
            }
            object.start = start;
            object.length = end - start;
            return object;
        };
        if (had != nullptr)
        {
            for (const auto& object : had->chords)
            {
                for (const auto& [a, b] :
                     {std::pair{Tick{0}, first - start}, std::pair{last - start, section.length()}})
                {
                    if (auto piece = cutTo(object, a, b))
                    {
                        part.chords.push_back(*piece);
                    }
                }
            }
        }
        if (sourcePart != nullptr)
        {
            for (const auto& object : sourcePart->chords)
            {
                if (auto piece = cutTo(object, first - start, last - start))
                {
                    part.chords.push_back(*piece);
                }
            }
        }
        std::ranges::sort(part.chords, {}, &ChordObject::start);
        part.takes = {std::move(take)};
        pieces.push_back({s, std::move(part)});
    }
    if (pieces.empty())
    {
        return 0;
    }
    song.reserveTakeIds(id + 1);
    bool changed = false;
    for (auto& piece : pieces)
    {
        changed = song.updatePart(piece.section, destination,
                                  [&](TrackContent& part) { part = std::move(piece.part); }) ||
                  changed;
    }
    return changed ? id : 0;
}

Discarded discardTake(Song& song, std::size_t section, TrackId track, std::uint32_t take)
{
    if (section >= song.sections().size())
    {
        return {};
    }
    const auto* part = song.sections()[section]->content(track);
    const auto* discarded = part ? part->take(take) : nullptr;
    if (!discarded)
    {
        return {};
    }
    std::optional<std::uint32_t> replacement;
    const bool changed = song.updatePart(
        section, track,
        [&](TrackContent& edited)
        {
            std::erase_if(edited.comp, [&](const TakeRange& range) { return range.take == take; });
            std::erase_if(edited.takes, [&](const Take& other) { return other.id == take; });
            if (edited.takes.empty())
            {
                edited.comp.clear();
            }
            replacement = playingTake(edited, discarded->from);
        });
    return {changed, replacement};
}

namespace
{

// Whether a take made by hand is heard where it's made, or what played there plays on.
enum class Heard : std::uint8_t
{
    Chosen,
    Unchanged,
};

// Adds a take to a part, numbered from the song's count and given the part's free colour, and
// chooses it over its span, or keeps what played there. Returns its number, or zero if the part
// couldn't take it.
std::uint32_t addTake(Song& song, std::size_t section, TrackId track, Take made, Heard heard)
{
    if (section >= song.sections().size() || made.from < 0 || made.to <= made.from ||
        made.to > song.sections()[section]->length())
    {
        return 0;
    }
    // The song raises its count past a take put in, so the next number is this one's.
    made.id = song.nextTakeId();
    const bool added =
        song.updatePart(section, track,
                        [&](TrackContent& part)
                        {
                            made.colour = part.newTakeColour();
                            if (heard == Heard::Unchanged)
                            {
                                // The newest take plays where nothing's chosen,
                                // so the takes playing over its span are chosen
                                // there; where none was, it's silent either way.
                                for (const auto& range : activeTakeRanges(part, made.from, made.to))
                                {
                                    if (range.take != 0)
                                        assignTake(part, range);
                                }
                            }
                            part.takes.push_back(made);
                            if (heard == Heard::Chosen)
                                assignTake(part, {made.from, made.to, made.id});
                        });
    return added ? made.id : 0;
}

} // namespace

std::uint32_t newTake(Song& song, std::size_t section, TrackId track, Tick from, Tick to)
{
    return addTake(song, section, track, Take{0, from, to, 0, {}, 0}, Heard::Unchanged);
}

std::uint32_t duplicateTake(Song& song, std::size_t section, TrackId track, std::uint32_t take)
{
    if (section >= song.sections().size())
    {
        return 0;
    }
    const auto* part = song.sections()[section]->content(track);
    const auto* original = part ? part->take(take) : nullptr;
    return original ? addTake(song, section, track, *original, Heard::Chosen) : 0;
}

std::uint32_t createTakeFromComp(Song& song, std::size_t section, TrackId track, Tick from, Tick to)
{
    if (section >= song.sections().size())
    {
        return 0;
    }
    const auto* part = song.sections()[section]->content(track);
    if (!part || part->takes.empty())
    {
        return 0;
    }
    Take made{0, from, to, 0, {}, 0};
    const auto playing = performedEvents(*part);
    for (const auto& event : playing.all())
    {
        if (event.tick >= from && event.tick < to)
        {
            made.events.insert(event);
        }
    }
    return addTake(song, section, track, std::move(made), Heard::Chosen);
}

} // namespace modal::core
