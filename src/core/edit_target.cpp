// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/edit_target.hpp>

#include <algorithm>
#include <memory>
#include <vector>

namespace modal::core
{

namespace
{

// A take's events in song time, as last made, and what they were made from: the section, as it
// was (sections don't change, so the same one alive means the same take), and where it started.
struct TakeView
{
    EditTarget target;
    std::weak_ptr<const Section> section;
    Tick start = 0;
    EventList events;
};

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

const EventList& targetEvents(const Song& song, const EditTarget& target)
{
    if (!target.take)
        return song.events(target.track);
    static const EventList kNone;
    const auto found = targetTake(song, target);
    if (!found)
        return kNone;
    // A few kept, one for each target asked for lately, so what one call returns stays as it is
    // while another target is read.
    static std::vector<std::unique_ptr<TakeView>> views;
    const auto& section = song.sections()[found->section];
    const auto start = song.sectionStart(found->section);
    auto it = std::ranges::find_if(views, [&](const auto& view) { return view->target == target; });
    if (it == views.end())
    {
        if (views.size() >= 4)
            views.erase(views.begin());
        views.push_back(std::make_unique<TakeView>(TakeView{target, {}, 0, {}}));
        it = views.end() - 1;
    }
    auto& view = **it;
    if (view.section.lock() != section || view.start != start)
    {
        EventList events;
        for (auto event : found->take->events.all())
        {
            event.tick += start;
            events.insert(event);
        }
        view.section = section;
        view.start = start;
        view.events = std::move(events);
    }
    return view.events;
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
    auto events = targetEvents(song, target);
    edit(events);
    const auto from = start + found->take->from;
    const auto to = start + found->take->to;
    if (std::ranges::any_of(events.all(), [&](const Event& event)
                            { return event.tick < from || event.tick >= to; }))
        return false;
    EventList relative;
    for (auto event : events.all())
    {
        event.tick -= start;
        relative.insert(event);
    }
    return song.updatePart(found->section, target.track,
                           [&](TrackContent& part)
                           {
                               for (auto& take : part.takes)
                               {
                                   if (take.id == target.take->take)
                                       take.events = relative;
                               }
                           });
}

} // namespace modal::core
