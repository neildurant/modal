// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace modal::ui
{

namespace
{

struct Scope
{
    std::string_view object;
    std::string_view name;
};

constexpr std::array kScopes{
    Scope{"object-note", "note"},
    Scope{"object-chord", "chord"},
    Scope{"object-beat", "beat"},
    Scope{"object-bar-contents", "bar"},
    Scope{"object-section-contents", "section"},
    Scope{"object-track", "track"},
    Scope{"object-song", "whole song"},
};

using Span = std::pair<core::Tick, core::Tick>;

bool contains(Span outer, Span inner)
{
    return outer.first <= inner.first && outer.second >= inner.second;
}

} // namespace

bool Workspace::regionStillCurrent() const
{
    const auto& current = regionGrowth_->current;
    return selection_ && regionGrowth_->version == document_.version() &&
           selection_ == current.selection && selection_->where == where() &&
           view().cursor() == current.cursor && view().selectionIndex() == current.index;
}

Workspace::RegionStep Workspace::regionStep(std::size_t next) const
{
    return {selection_,      beforeObject_,           view().place(),
            view().cursor(), view().selectionIndex(), next};
}

void Workspace::restoreRegionStep(const RegionStep& step)
{
    selection_ = step.selection;
    beforeObject_ = step.beforeObject;
    view().restore(step.place);
    if (selection_ && selection_->object)
        selection_->object->after = view().place();
    mode_ = selection_ ? Mode::Visual : Mode::Normal;
}

CommandResult Workspace::growRegion()
{
    const auto here = where();
    if (here != Where::Strip && !view().cursor().track)
        return {false, "Go to a track to grow a selection", false, true};
    if (regionGrowth_ && !regionStillCurrent())
        regionGrowth_.reset();

    std::size_t next = regionGrowth_ ? regionGrowth_->current.next : 0;
    if (!regionGrowth_ && selection_)
    {
        // A hand-made range starts with time. An explicit object starts at its rung.
        next = 2;
        if (const auto& object = selection_->object)
        {
            const auto found = std::ranges::find(kScopes, object->name, &Scope::object);
            if (found != kScopes.end())
                next = static_cast<std::size_t>(found - kScopes.begin()) + 1;
        }
    }
    const auto before = regionStep(next);
    const auto originalObject = selection_ ? selection_->object : std::nullopt;

    const auto bounds = [&]() -> std::optional<Span>
    {
        if (!selection_)
            return std::nullopt;
        if (here == Where::Strip)
        {
            const auto cursor = view().selectionIndex();
            if (!cursor)
                return std::nullopt;
            const auto anchor = selection_->index.value_or(*cursor);
            const auto [first, last] = std::minmax(anchor, *cursor);
            const auto& song = document_.song();
            return Span{song.sectionStart(first), song.sectionStart(last + 1)};
        }
        return view().selectionSpan();
    };
    const auto beforeBounds = bounds();
    // Notes belong to a beat or bar by their starts, including when they sound past its end.
    const auto beforeStarts =
        selection_ && selection_->starts && !selection_->cut ? selection_->starts : beforeBounds;
    const auto rows = [&]() -> std::optional<std::pair<std::size_t, std::size_t>>
    {
        if (here != Where::EventList || !selection_ || !selection_->index)
            return std::nullopt;
        const auto first = *selection_->index;
        const auto last = view().selectionIndex().value_or(first);
        return std::pair{std::min(first, last), std::max(first, last)};
    };
    const auto beforeRows = rows();
    const bool preserveTracks = here == Where::Tracks && selection_ &&
                                (selection_->kind == SelectionKind::Range ||
                                 selection_->anchor.track != before.cursor.track);
    const auto refused = refused_;
    const auto macroFailed = macros_.failed;
    std::vector<std::size_t> beforeEvents;
    if (beforeRows)
    {
        if (auto target = view().target("visual", 0); target && !target->parts.empty())
            beforeEvents = std::move(target->parts.front().events);
        std::ranges::sort(beforeEvents);
        refused_ = refused;
        macros_.failed = macroFailed;
        message_.clear();
    }
    const auto resetAttempt = [&]
    {
        restoreRegionStep(before);
        refused_ = refused;
        macros_.failed = macroFailed;
        message_.clear();
    };

    for (; next < kScopes.size(); ++next)
    {
        const auto [object, name] = kScopes[next];
        const bool small = next < 2;
        if ((here == Where::Strip && name != "section" && name != "whole song") ||
            (here != Where::Strip && name == "whole song") || (here == Where::Tracks && next < 3))
            continue;

        if (small && originalObject)
            view().restore(originalObject->at);
        else if (beforeStarts && here != Where::Strip)
        {
            auto cursor = before.cursor;
            cursor.tick = beforeStarts->first;
            view().setCursor(cursor);
        }
        if (small || here == Where::EventList)
        {
            // A chord of one note is the same step as the note. In the event list a
            // conductor row may share the track's list without being one of its events.
            auto target = view().target(object, 0);
            if (!target || target->parts.empty() ||
                (name == "chord" && target->parts.front().events.size() < 2))
            {
                resetAttempt();
                continue;
            }
            if (here == Where::EventList && beforeRows)
            {
                auto& events = target->parts.front().events;
                std::ranges::sort(events);
                if (events == beforeEvents || !std::ranges::includes(events, beforeEvents))
                {
                    resetAttempt();
                    continue;
                }
            }
        }

        const auto at = view().place();
        selection_ = Selection{.anchor = view().cursor(),
                               .where = here,
                               .index = view().selectionIndex(),
                               .span = std::nullopt};
        mode_ = Mode::Visual;
        beforeObject_.reset();
        if (preserveTracks)
        {
            // Grow in time on the already selected tracks, including silent tracks.
            const auto span = view().objectSpan(object, 0);
            if (!span)
            {
                resetAttempt();
                continue;
            }
            selection_->kind = before.selection->kind;
            selection_->anchor.track = before.selection->anchor.track;
            selection_->anchor.tick = span->first;
            view().setCursor({before.cursor.track, span->second - 1, before.cursor.pitch});
            if (selection_->kind == SelectionKind::Rows)
                selection_->span = span;
        }
        else
        {
            beforeObject_ = *selection_;
            if (here == Where::PianoRoll && !small)
                selection_->span = view().objectSpan(object, 0);
            view().selectObject(object, 0, *selection_);
            selection_->object = Selection::Object{std::string{object}, 0, at, view().place()};
        }

        const auto afterBounds = bounds();
        const auto afterRows = rows();
        const bool widerPitchScope = here == Where::PianoRoll && before.selection &&
                                     before.selection->kind != SelectionKind::Range && !small;
        const bool containsRows =
            !beforeRows || (afterRows && afterRows->first <= beforeRows->first &&
                            afterRows->second >= beforeRows->second);
        const bool grows =
            afterBounds && (!beforeStarts || contains(*afterBounds, *beforeStarts)) &&
            containsRows &&
            (here == Where::EventList
                 ? afterRows != beforeRows
                 : name == "chord" || afterBounds != beforeBounds || widerPitchScope);
        if (refused_ || !grows)
        {
            resetAttempt();
            continue;
        }
        if (before.selection)
        {
            selection_->filter = before.selection->filter;
            selection_->cut = before.selection->cut;
        }
        document_.breakMerge();
        if (!regionGrowth_)
            regionGrowth_.emplace(RegionGrowth{document_.version(), {}, {}});
        regionGrowth_->previous.push_back(before);
        regionGrowth_->current = regionStep(next + 1);
        const auto shown = here == Where::EventList && name == "note" ? "event"
                           : preserveTracks && name == "track"        ? "all bars"
                                                                      : name;
        return {true, "Selected " + std::string{shown}};
    }

    resetAttempt();
    return {false, "No larger selection here", false, true};
}

CommandResult Workspace::shrinkRegion()
{
    if (!regionGrowth_ || !regionStillCurrent())
    {
        regionGrowth_.reset();
        return {false, "No earlier selection to restore", false, true};
    }
    auto previous = std::move(regionGrowth_->previous.back());
    regionGrowth_->previous.pop_back();
    restoreRegionStep(previous);
    if (regionGrowth_->previous.empty())
        regionGrowth_.reset();
    else
        regionGrowth_->current = regionStep(previous.next);
    return {true, selection_ ? "Previous selection restored" : "Selection cleared"};
}

} // namespace modal::ui
