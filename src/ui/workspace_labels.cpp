// SPDX-License-Identifier: GPL-3.0-or-later

// Moving a label to the cursor's time (agreed 25 November 2026, its details 8 December 2026),
// chosen from the labels, the nearest first, or named.

#include <modal/core/armed_range.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace modal::ui
{

CommandResult Workspace::moveLabelCommand(std::string_view name)
{
    const auto& song = document_.song();
    const auto labels = song.labels();
    if (labels.empty())
        return CommandResult::error("No labels to move: " + keysOf("label") + " puts one here");
    const auto to = view().cursor().tick;
    // As :loop takes them: a name, or one shared across sections with its section's.
    const auto names = loopLabelNames();
    while (!name.empty() && name.front() == ' ')
        name.remove_prefix(1);
    while (!name.empty() && name.back() == ' ')
        name.remove_suffix(1);
    if (name.size() >= 2 && name.front() == '"' && name.back() == '"')
        name = name.substr(1, name.size() - 2);
    if (!name.empty())
    {
        const std::string wanted{name};
        if (std::ranges::count(names, wanted) != 1)
        {
            const auto count = std::ranges::count(labels, wanted, &core::Label::name);
            return CommandResult::error(count > 1 ? "Several labels are named " + wanted +
                                                        ": choose one with " + keysOf("label-move")
                                                  : "No label named " + wanted);
        }
        return moveLabel(static_cast<std::size_t>(std::ranges::find(names, wanted) - names.begin()),
                         to);
    }
    // The label nearest the cursor first, earlier of two as near.
    std::vector<std::string> choices;
    std::size_t nearest = 0;
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        choices.push_back(names[i] + "  " + positionText(song.meter(), labels[i].tick));
        if (std::abs(labels[i].tick - to) < std::abs(labels[nearest].tick - to))
            nearest = i;
    }
    ChoiceList list{std::move(choices), nearest, true};
    list.name("label");
    chooser_.emplace("Move to " + positionText(song.meter(), to) + ": ", std::move(list),
                     [this, to](std::size_t chosen) { report(moveLabel(chosen, to)); });
    return {true};
}

CommandResult Workspace::moveLabel(std::size_t index, core::Tick to)
{
    const auto& song = document_.song();
    const auto label = song.labels()[index];
    const auto from = positionText(song.meter(), label.tick);
    const auto there = positionText(song.meter(), to);
    core::MovedLabel moved;
    document_.edit("Move label " + label.name + " to " + there, view().place(),
                   [&](core::Song& edited) { moved = core::moveLabel(edited, index, to); });
    refresh();
    if (!moved.done)
        return CommandResult::error(moved.refused);
    auto message = "Moved " + label.name + " from " + from + " to " + there;
    if (moved.name != label.name)
    {
        const auto& now = document_.song();
        message += ", as " + moved.name + ", " + now.sections()[now.sectionAt(to)]->name() +
                   " having a " + label.name;
    }
    return {true, std::move(message)};
}

} // namespace modal::ui
