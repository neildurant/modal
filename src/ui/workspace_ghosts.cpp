// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/tick_list.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace modal::ui
{

std::vector<core::TrackId> Workspace::ghostsShown(core::TrackId track) const
{
    // Those ticked so far while choosing, even with ghosts hidden, to see what's being chosen.
    if (ghostChoice_ && ghostChoice_->track == track)
    {
        std::vector<core::TrackId> ghosts;
        for (const auto i : ghostChoice_->list.ticked())
            ghosts.push_back(ghostChoice_->others[i]);
        return ghosts;
    }
    const auto* here = ghosts_ ? document_.song().track(track) : nullptr;
    return here != nullptr ? here->ghosts : std::vector<core::TrackId>{};
}

core::GhostPercussion Workspace::ghostPercussionShown(core::TrackId track) const
{
    if (ghostChoice_ && ghostChoice_->track == track && ghostChoice_->percussion)
        return *ghostChoice_->percussion;
    const auto* here = document_.song().track(track);
    return here != nullptr ? here->ghostPercussionShown() : core::GhostPercussion::Pitches;
}

bool Workspace::percussionTicked() const
{
    return ghostChoice_ && std::ranges::any_of(ghostsShown(ghostChoice_->track),
                                               [&](core::TrackId id)
                                               {
                                                   const auto* track = document_.song().track(id);
                                                   return track != nullptr && track->percussion;
                                               });
}

void Workspace::showGhosts()
{
    if (ghosts_)
        return;
    if (lineHandler_)
        lineHandler_("set ghosts=on");
    ghosts_ = true;
}

bool Workspace::toggleGhosts()
{
    if (lineHandler_)
        lineHandler_("set ghosts!");
    else
        ghosts_ = !ghosts_;
    const auto id = view().cursor().track;
    const auto* track = id ? document_.song().track(*id) : nullptr;
    const bool none = track == nullptr || track->ghosts.empty();
    setMessage(!ghosts_ ? "Ghosts hidden"
               : none   ? "Ghosts shown, once this track has some (, g chooses them)"
                        : "Ghosts shown",
               MessageKind::Information);
    return true;
}

std::vector<std::u32string> Workspace::trackRows(std::span<const core::TrackId> tracks) const
{
    const auto& song = document_.song();
    std::vector<NumberedName> names;
    for (std::size_t i = 0; i < song.tracks().size(); ++i)
    {
        const auto& track = *song.tracks()[i];
        if (std::ranges::find(tracks, track.id()) != tracks.end())
            names.push_back({i + 1, track.name});
    }
    auto rows = numberedNames(names);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        // As the comp plays them, less muted ones.
        const auto events = song.soundingEvents(tracks[i]);
        const auto notes = std::ranges::count_if(
            events.all(), [](const core::Event& event)
            { return !event.muted && std::holds_alternative<core::Note>(event.data); });
        rows[i] += decodeUtf8("  " + noteCountText(static_cast<std::size_t>(notes)) +
                              (song.track(tracks[i])->percussion ? "  percussion" : ""));
    }
    return rows;
}

CommandResult Workspace::chooseGhosts()
{
    const auto& song = document_.song();
    const auto id = view().cursor().track;
    const auto* track = id ? song.track(*id) : nullptr;
    if (track == nullptr)
        return CommandResult::error("Select a track to show ghosts behind");
    const auto tracks = song.tracks();
    if (tracks.size() < 2)
        return CommandResult::error("There's no other track to show as a ghost");

    std::vector<core::TrackId> others;
    std::vector<bool> ticked;
    std::size_t after = 0; // the first track after this one
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto other = tracks[i]->id();
        if (other == *id)
        {
            after = others.size();
            continue;
        }
        others.push_back(other);
        ticked.push_back(std::ranges::find(track->ghosts, other) != track->ghosts.end());
    }
    auto rows = trackRows(others);
    // From the first ghost there is, or the track after this one.
    const auto first = std::ranges::find(ticked, true);
    const auto current = first != ticked.end() ? static_cast<std::size_t>(first - ticked.begin())
                                               : std::min(after, others.size() - 1);
    ghostChoice_.emplace(GhostChoice{TickList{std::move(rows), "track", std::move(ticked), current},
                                     *id, std::move(others), std::nullopt});
    return {true};
}

bool Workspace::ghostChoiceKey(const Key& key)
{
    message_.clear();
    const auto match = keymap_.match(Mode::CommandLine, std::vector<Key>{key});
    const auto command =
        match.binding ? std::string_view{match.binding->command} : std::string_view{};
    if (command == "panic")
        return run("panic", 0).changed;
    if (command == "command-line-cancel")
    {
        ghostChoice_.reset();
        return true;
    }
    if (command != "command-line-run")
    {
        // b, the band or their pitches, for percussion: nothing to change with none ticked.
        if (key.named == NamedKey::None && (key.modifiers & (kCtrl | kAlt)) == 0 &&
            key.character == U'b')
        {
            if (percussionTicked())
            {
                using enum core::GhostPercussion;
                ghostChoice_->percussion =
                    ghostPercussionShown(ghostChoice_->track) == Band ? Pitches : Band;
            }
            return true;
        }
        ghostChoice_->list.key(key, command);
        return true;
    }
    // What's ticked and no more: with nothing ticked, no ghosts.
    const auto id = ghostChoice_->track;
    const auto ghosts = ghostsShown(id);
    const auto percussion = ghostChoice_->percussion;
    ghostChoice_.reset();
    const auto& song = document_.song();
    const auto* track = song.track(id);
    if (track == nullptr)
        return true;
    std::string said;
    if (ghosts.empty())
        said = "No ghosts";
    else if (ghosts.size() > 3)
        said = "Ghosts: " + std::to_string(ghosts.size()) + " tracks";
    else
    {
        const auto tracks = song.tracks();
        for (std::size_t i = 0; i < tracks.size(); ++i)
        {
            if (std::ranges::find(ghosts, tracks[i]->id()) != ghosts.end())
                said += (said.empty() ? "" : ", ") + std::to_string(i + 1) + " " + tracks[i]->name;
        }
        said = (ghosts.size() == 1 ? "Ghost: " : "Ghosts: ") + said;
    }
    document_.edit("Ghosts of " + track->name, view().place(),
                   [&](core::Song& changed)
                   {
                       changed.updateTrack(id,
                                           [&](core::Track& t)
                                           {
                                               t.ghosts = ghosts;
                                               if (percussion)
                                                   t.ghostPercussion = percussion;
                                           });
                   });
    showGhosts();
    refresh();
    setMessage(said, MessageKind::Information);
    return true;
}

Region Workspace::ghostChoiceRegion() const
{
    const auto bar = messageRow();
    // No wider than its rows, to leave as much as can be of the ghosts being ticked in view.
    const Rect field{0, bar.y, cell_.width, cell_.height};
    return ghostChoice_->list.region(field, {0, 0, bar.width, field.y}, cell_);
}

} // namespace modal::ui
