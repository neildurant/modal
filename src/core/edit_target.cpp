// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/edit_target.hpp>

#include <algorithm>
#include <memory>

namespace modal::core
{

namespace
{

EventList shiftedEvents(const EventList& source, Tick offset)
{
    EventList events;
    for (auto event : source.all())
    {
        event.tick += offset;
        events.insert(std::move(event));
    }
    return events;
}

} // namespace

std::optional<std::size_t> sectionWithId(const Song& song, std::uint64_t id)
{
    const auto sections = song.sections();
    const auto found =
        std::ranges::find_if(sections, [&](const auto& section) { return section->id() == id; });
    return found == sections.end()
               ? std::nullopt
               : std::optional{static_cast<std::size_t>(found - sections.begin())};
}

std::optional<TargetTake> targetTake(const Song& song, const EditTarget& target)
{
    if (!target.take)
        return std::nullopt;
    const auto section = sectionWithId(song, target.take->section);
    if (!section)
        return std::nullopt;
    const auto* part = song.sections()[*section]->content(target.track);
    const auto* take = part ? part->take(target.take->take) : nullptr;
    return take ? std::optional{TargetTake{*section, take}} : std::nullopt;
}

std::optional<std::pair<Tick, Tick>> targetSpan(const Song& song, const EditTarget& target)
{
    const auto found = targetTake(song, target);
    if (!found)
        return std::nullopt;
    const auto start = song.sectionStart(found->section);
    return std::pair{start + found->take->from, start + found->take->to};
}

std::shared_ptr<const EventList> targetEvents(const Song& song, const EditTarget& target)
{
    if (!target.take)
        return song.eventSnapshot(target.track);
    static const auto kNone = std::make_shared<const EventList>();
    const auto found = targetTake(song, target);
    if (!found)
        return kNone;
    const auto start = song.sectionStart(found->section);
    if (start == 0)
        return {song.sections()[found->section], &found->take->events};
    return std::make_shared<const EventList>(shiftedEvents(found->take->events, start));
}

bool updateTargetEvents(Song& song, const EditTarget& target,
                        const std::function<void(EventList&)>& edit)
{
    if (!target.take)
        return song.updateEvents(target.track, edit);
    const auto found = targetTake(song, target);
    if (!found)
        return false;
    const auto start = song.sectionStart(found->section);
    auto events = shiftedEvents(found->take->events, start);
    edit(events);
    const auto from = start + found->take->from;
    const auto to = start + found->take->to;
    if (std::ranges::any_of(events.all(), [&](const Event& event)
                            { return event.tick < from || event.tick >= to; }))
        return false;
    auto relative = shiftedEvents(events, -start);
    return song.updatePart(found->section, target.track,
                           [&](TrackContent& part)
                           {
                               for (auto& take : part.takes)
                               {
                                   if (take.id == target.take->take)
                                       take.events = std::move(relative);
                               }
                           });
}

} // namespace modal::core
