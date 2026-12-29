// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/tick_list.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::ui
{

CommandResult Workspace::choosePaneTrack()
{
    if (shown() != ViewKind::PianoRoll)
        return CommandResult::error("Choosing a pane's track works only in the piano roll");
    const auto tracks = document_.song().tracks();
    if (tracks.empty())
        return CommandResult::error("There are no tracks to choose from");
    std::vector<core::TrackId> ids;
    std::vector<std::string> names; // what typing narrows by
    for (const auto& track : tracks)
    {
        ids.push_back(track->id());
        names.push_back(std::to_string(ids.size()) + "  " + track->name);
    }
    const auto was = pianoRoll().track();
    ChoiceList list{std::move(names), was, true};
    list.name("track");
    const auto place = pianoRoll().place();
    chooser_.emplace("Track: ", std::move(list),
                     [this, was](std::size_t chosen)
                     {
                         showPaneTrack(chosen);
                         if (chosen == was)
                             return;
                         // A selection, or a take being edited, is the track's left.
                         if (selection_)
                             endVisual();
                         pianoRoll().editTake(std::nullopt);
                     });
    chooser_->setLabels(trackRows(ids));
    // The pane shows each track as it's reached, and the one before again on leaving.
    chooser_->setPreview([this](std::size_t chosen) { showPaneTrack(chosen); },
                         [this, was, place]
                         {
                             // Playback may have moved on meanwhile.
                             if (pianoRoll().time() == place.tick)
                                 pianoRoll().restore(place);
                             else
                                 showPaneTrack(was);
                             layOut();
                             heard_ = noteHeardHere();
                         });
    return {true};
}

void Workspace::leaveSelection()
{
    regionGrowth_.reset();
    if (!selection_)
        return;
    widenSelection(); // so an object the cursor has left isn't kept as one
    pianoRoll().keepWaiting({.selection = *std::exchange(selection_, std::nullopt),
                             .beforeObject = std::exchange(beforeObject_, std::nullopt),
                             .cursor = view().cursor(),
                             .version = document_.version()});
    if (mode_ == Mode::Visual)
        mode_ = Mode::Normal;
}

void Workspace::resumeSelection()
{
    auto waiting = pianoRoll().takeWaiting();
    if (!waiting)
        return;
    view().setCursor(waiting->cursor);
    if (wasPlaying_)
        following_ = false; // the cursor's its other end, which playback isn't to move
    selection_ = std::move(waiting->selection);
    beforeObject_ = std::move(waiting->beforeObject);
    mode_ = Mode::Visual;
    const bool edited = waiting->version != document_.version();
    // The view's place is its own again, perhaps on another page.
    if (selection_->object)
    {
        selection_->object->after = view().place();
        selection_->object->moved = selection_->object->moved || edited;
    }
    if (selection_->movedNotes)
    {
        auto notes = *selection_->movedNotes;
        notes.after = view().place();
        selection_->movedNotes =
            edited ? nullptr : std::make_shared<const Selection::MovedNotes>(std::move(notes));
    }
}

void Workspace::goToPaneOf(std::optional<core::TrackId> track)
{
    if (!track || pianoRolls_->all().size() == 1)
        return;
    const auto pane = pianoRolls_->showing(*track);
    if (!pane || *pane == pianoRolls_->focus())
        return;
    if (shown() == ViewKind::PianoRoll)
        leaveSelection();
    pianoRolls_->focus(*pane);
    layOut();
    // The cursor's going somewhere of its own, so a selection waiting there ends, but for gv.
    if (auto waiting = pianoRoll().takeWaiting())
        lastSelection_ = SavedSelection{std::move(waiting->selection), waiting->cursor,
                                        std::move(waiting->beforeObject)};
}

void Workspace::changePanes(const std::function<void(PianoRollPanes&)>& change)
{
    closeTakeChoice();
    closeSettingsDraft();
    document_.breakMerge();
    leaveSelection();
    change(*pianoRolls_);
    layOut();
    resumeSelection();
    if (wasPlaying_)
        showPlayhead();
    heard_ = noteHeardHere(); // come back to, not landed on, so not heard
}

CommandResult Workspace::paneCommand(std::string_view command, int count)
{
    const auto no = [](std::string why)
    { return CommandResult{true, std::move(why), false, true}; };
    const auto panes = pianoRolls_->all().size();
    const auto focus = pianoRolls_->focus();
    const auto n = static_cast<std::size_t>(std::max(count, 1));
    if (command == "pane-split")
    {
        if (!pianoRolls_->roomFor(panes + 1))
            return no("No room for another pane: each needs " +
                      std::to_string(PianoRollPanes::kLeastRows) + " rows");
        changePanes([](PianoRollPanes& all) { all.split(); });
        return {true};
    }
    if (panes == 1)
        return no("There's only one pane: " + keysOf("pane-split") + " splits it");
    if (command == "pane-close")
    {
        if (selection_)
            endVisual(); // goes with it, but for gv
        changePanes([](PianoRollPanes& all) { all.close(); });
    }
    else if (command == "pane-only")
        changePanes([](PianoRollPanes& all) { all.closeOthers(); });
    else if (command == "pane-taller" || command == "pane-shorter")
    {
        if (pianoRolls_->someHidden())
            return no("The window's too short for every pane, so their heights stay as they are");
        const bool taller = command == "pane-taller";
        const int rows = std::min(std::max(count, 1), 1000) * PianoRollPanes::kResizeRows;
        bool changed = false;
        changePanes([&](PianoRollPanes& all)
                    { changed = all.resizeFocused(taller ? rows : -rows); });
        if (!changed)
            return no(std::string{taller ? "No taller: each other pane" : "No shorter: a pane"} +
                      " needs " + std::to_string(PianoRollPanes::kLeastRows) + " rows");
    }
    else if (command == "pane-even")
        changePanes([](PianoRollPanes& all) { all.even(); });
    else if (command == "pane-below" || command == "pane-above")
    {
        const bool below = command == "pane-below";
        const auto room = below ? panes - 1 - focus : focus;
        if (room == 0)
            return no(below ? "This is the bottom pane" : "This is the top pane");
        const auto by = std::min(n, room);
        changePanes([&](PianoRollPanes& all) { all.focus(below ? focus + by : focus - by); });
    }
    else
    {
        const auto by = n % panes;
        const auto to = (command == "pane-next" ? focus + by : focus + panes - by) % panes;
        changePanes([&](PianoRollPanes& all) { all.focus(to); });
    }
    return {true};
}

void Workspace::showPaneTrack(std::size_t track)
{
    if (pianoRoll().track() != track)
        pianoRoll().chooseTrack(track);
    layOut();                 // as its keyboard may be wider or narrower
    heard_ = noteHeardHere(); // looked at, not landed on, so not heard
}

} // namespace modal::ui
