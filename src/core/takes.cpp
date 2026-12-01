// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/takes.hpp>

#include <algorithm>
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
            Take made{id, 0, length, 0, playingEvents(edited), edited.newTakeColour()};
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
    const auto playing = playingEvents(*part);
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
