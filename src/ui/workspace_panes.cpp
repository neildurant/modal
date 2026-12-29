// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/tick_list.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <string>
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

void Workspace::showPaneTrack(std::size_t track)
{
    if (pianoRoll().track() != track)
        pianoRoll().chooseTrack(track);
    layOut();                 // as its keyboard may be wider or narrower
    heard_ = noteHeardHere(); // looked at, not landed on, so not heard
}

} // namespace modal::ui
