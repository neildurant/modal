// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/takes.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <span>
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
// in it, its value and an event setting a value.
struct Stream
{
    std::function<std::optional<int>(const Event&)> value;
    std::function<EventData(int)> make;
};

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
        if (r > 0)
        {
            const auto at = range.from;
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
            // Down at the join if either holds it, the higher value where both do, unless the
            // incoming take has an event of its own there.
            if ((held || entryDown) && first != at)
            {
                const auto value = std::max(held ? held->value : 0, entryDown ? *entry : 0);
                if (state != value)
                {
                    result.added.push_back({at, stream.make(value)});
                    state = value;
                }
            }
            if (held)
            {
                if (first <= held->release)
                {
                    held.reset(); // the incoming take's own pedalling from here
                }
                else if (held->release < range.to)
                {
                    if (!entryDown)
                    {
                        result.added.push_back({held->release, stream.make(held->releaseValue)});
                        state = held->releaseValue;
                    }
                    held.reset();
                }
            }
            dropFirst = !here.empty() && changesNothing(state, valueOf(here.front()));
            if (dropFirst)
            {
                result.dropped.push_back(here.front());
            }
        }
        for (std::size_t n = dropFirst ? 1 : 0; n < here.size(); ++n)
        {
            state = valueOf(here[n]);
        }
    }
}

// Pitch bend and channel aftertouch: the incoming take's value at the join.
void valueAtJoins(const TrackContent& part, const ResolvedComp& resolved,
                  std::span<const TakeRange> ranges, const Stream& stream, int rest,
                  JoinResult& result)
{
    const auto events = resolved.events.all();
    const auto found = inRanges(resolved, ranges, stream);
    std::optional<int> state;
    for (std::size_t r = 0; r < ranges.size(); ++r)
    {
        const auto& range = ranges[r];
        const auto& here = found[r];
        const auto* incoming = part.take(range.take);
        if (r > 0 && incoming != nullptr &&
            (here.empty() || events[here.front()].tick != range.from))
        {
            const auto entry = valueBefore(incoming->events, stream, range.from).value_or(rest);
            if (state.value_or(rest) != entry)
            {
                result.added.push_back({range.from, stream.make(entry)});
                state = entry;
            }
        }
        for (const auto i : here)
        {
            state = stream.value(events[i]);
        }
    }
}

} // namespace

std::optional<PerformedComp> performComp(const TrackContent& part, const ResolvedComp& resolved)
{
    if (part.takes.size() < 2 && part.comp.empty())
    {
        return std::nullopt;
    }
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
    const auto ranges = activeTakeRanges(part, from, to);
    if (ranges.size() < 2)
    {
        return std::nullopt;
    }
    const auto events = resolved.events.all();

    // Retriggers: each note ends where one of its pitch from another take starts before its end.
    std::vector<Tick> ends(events.size(), -1);
    std::array<std::vector<std::size_t>, 128> byPitch;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (const auto* note = std::get_if<Note>(&events[i].data))
        {
            byPitch[note->pitch].push_back(i);
        }
    }
    std::vector<NoteCut> cuts;
    for (const auto& notes : byPitch)
    {
        for (std::size_t n = 0; n < notes.size(); ++n)
        {
            const auto& event = events[notes[n]];
            const auto& note = std::get<Note>(event.data);
            const auto end = event.tick + note.duration;
            for (std::size_t later = n + 1; later < notes.size() && events[notes[later]].tick < end;
                 ++later)
            {
                if (resolved.takes[notes[later]] != resolved.takes[notes[n]])
                {
                    ends[notes[n]] = events[notes[later]].tick;
                    cuts.push_back({event.tick, note.pitch, ends[notes[n]]});
                    break;
                }
            }
        }
    }

    JoinResult joins;
    for (const auto pedal : kPedals)
    {
        const Stream stream{[pedal](const Event& event) -> std::optional<int>
                            {
                                const auto* cc = std::get_if<ControlChange>(&event.data);
                                return cc && cc->controller == pedal ? std::optional<int>{cc->value}
                                                                     : std::nullopt;
                            },
                            [pedal](int value) -> EventData
                            { return ControlChange{pedal, static_cast<std::uint8_t>(value)}; }};
        pedalAtJoins(part, resolved, ranges, stream, joins);
    }
    const Stream bend{[](const Event& event) -> std::optional<int>
                      {
                          const auto* bent = std::get_if<PitchBend>(&event.data);
                          return bent ? std::optional<int>{bent->value} : std::nullopt;
                      },
                      [](int value) -> EventData
                      { return PitchBend{static_cast<std::int16_t>(value)}; }};
    valueAtJoins(part, resolved, ranges, bend, 0, joins);
    const Stream pressure{[](const Event& event) -> std::optional<int>
                          {
                              const auto* pressed = std::get_if<ChannelPressure>(&event.data);
                              return pressed ? std::optional<int>{pressed->value} : std::nullopt;
                          },
                          [](int value) -> EventData
                          { return ChannelPressure{static_cast<std::uint8_t>(value)}; }};
    valueAtJoins(part, resolved, ranges, pressure, 0, joins);

    if (cuts.empty() && joins.added.empty() && joins.dropped.empty())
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
    std::ranges::sort(cuts, {}, [](const NoteCut& cut) { return std::pair{cut.start, cut.pitch}; });
    performed.cuts = std::move(cuts);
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
