// SPDX-License-Identifier: GPL-3.0-or-later

// Merging tracks (decided 8 December 2026): the cursor's track, or a V selection's, into another
// chosen from a list, asking how where their settings or drum maps differ.

#include <modal/core/merge.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace modal::ui
{

namespace
{

// A track's name, or "track 3" for one without.
std::string trackName(const core::Song& song, core::TrackId id)
{
    const auto tracks = song.tracks();
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        if (tracks[i]->id() == id)
            return tracks[i]->name.empty() ? "track " + std::to_string(i + 1) : tracks[i]->name;
    }
    return "the track";
}

// Words in a list: "a", "a and b", "a, b and c".
std::string listed(const std::vector<std::string>& words)
{
    std::string text;
    for (std::size_t i = 0; i < words.size(); ++i)
    {
        if (i > 0)
            text += i + 1 == words.size() ? " and " : ", ";
        text += words[i];
    }
    return text;
}

// "Bass", or "Bass and Pad", in the order given.
std::string trackNames(const core::Song& song, const std::vector<core::TrackId>& ids)
{
    std::vector<std::string> names;
    for (const auto id : ids)
        names.push_back(trackName(song, id));
    return listed(names);
}

} // namespace

CommandResult Workspace::mergeTracksCommand()
{
    if (editingTake())
        return {false, "Merge whole tracks, not a take: Backspace to leave the take", false, true};
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    const auto here = where();
    const auto cursor = view().cursor();
    const auto& song = document_.underlying();
    if (!cursor.track || song.track(*cursor.track) == nullptr ||
        (here != Where::Tracks && here != Where::TrackList && here != Where::PianoRoll &&
         here != Where::EventList && here != Where::Lane))
        return CommandResult::error("Go to a track to merge first");
    std::vector<core::TrackId> sources{*cursor.track};
    if (selection_)
    {
        // Whole tracks only (decided 8 December 2026): part of one can be yanked onto a new
        // track and merged from there.
        if (selection_->kind != SelectionKind::Rows ||
            (here != Where::Tracks && here != Where::TrackList))
            return CommandResult::error("Merging takes whole tracks: V selects them");
        if (const auto block = trackBlock())
        {
            sources.clear();
            for (std::size_t i = 0; i < block->second; ++i)
                sources.push_back(song.tracks()[block->first + i]->id());
        }
    }
    if (std::ranges::all_of(sources,
                            [&](core::TrackId id)
                            {
                                return song.performedEvents(id).empty() && song.ramps(id).empty() &&
                                       song.chordObjects(id).empty();
                            }))
        return {false, "Nothing plays on " + trackNames(song, sources) + " to merge", false, true};
    // Numbered, as a track is easier found by its number among many (decided after trial,
    // 8 December 2026), lined up as the import chooser's are; typing finds either.
    const auto tracks = song.tracks();
    const auto numberWidth = std::to_string(tracks.size()).size();
    std::vector<std::string> labels;
    std::vector<core::TrackId> targets;
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto id = tracks[i]->id();
        if (std::ranges::find(sources, id) == sources.end())
        {
            auto number = std::to_string(i + 1);
            number.insert(0, numberWidth - number.size(), ' ');
            labels.push_back(number + "  " + trackName(song, id));
            targets.push_back(id);
        }
    }
    if (targets.empty())
        return CommandResult::error("No other track to merge into");
    ChoiceList list{std::move(labels), 0, true};
    list.name("track");
    chooser_.emplace("Merge " + trackNames(song, sources) + " into: ", std::move(list),
                     [this, sources, targets = std::move(targets)](std::size_t chosen)
                     { report(mergeInto(sources, targets[chosen])); });
    return {true};
}

CommandResult Workspace::mergeInto(std::vector<core::TrackId> sources, core::TrackId target)
{
    // Where settings or drum maps differ, asking how (decided 8 December 2026); channel and
    // port aren't asked about, as moving notes to another sound is what merging is for.
    const auto& song = document_.underlying();
    const auto differences = core::mergeDifferences(song, sources, target);
    if (differences.empty())
        return mergeTracks(sources, target, core::MergeSound::AsStored);
    std::vector<core::TrackId> differing;
    std::vector<std::string> what;
    const auto add = [&](bool differs, const std::string& word)
    {
        if (differs && std::ranges::find(what, word) == what.end())
            what.push_back(word);
    };
    for (const auto& difference : differences)
    {
        differing.push_back(difference.source);
        add(difference.transpose, "transpose");
        add(difference.velocity, "velocity offset");
        add(difference.timeOffset, "time offset");
        add(difference.quantize, "quantise");
    }
    for (const auto& difference : differences)
        add(difference.drumMap, "drum map");
    const bool settings = std::ranges::any_of(differences, &core::MergeDifference::settings);
    const bool one = sources.size() == 1;
    const auto names = trackNames(song, differing);
    const auto question = names + (differing.size() == 1 ? " differs" : " differ") + " from " +
                          trackName(song, target) + " in " + listed(what) + ": ";
    std::vector<std::string> choices;
    if (settings)
    {
        // Processing rather than sounding as on the source, which reads as if it kept the
        // source's sound, where the target's instrument plays it; whose settings named in
        // both, so they read as a pair (decided after trial, 8 December 2026).
        const auto whose = one ? trackName(song, sources.front()) + "'s" : std::string{"their"};
        choices.push_back("Merge, disregarding " + whose + " track settings");
        choices.push_back("Process " + whose + " track settings before merging");
    }
    else
    {
        choices.emplace_back("Merge anyway");
    }
    choices.emplace_back("Cancel");
    askChoice(question, std::move(choices),
              [this, sources = std::move(sources), target, settings](std::size_t chosen)
              {
                  const std::size_t cancel = settings ? 2 : 1;
                  if (chosen == cancel)
                      return;
                  report(mergeTracks(sources, target,
                                     chosen == 1 ? core::MergeSound::AsOnSource
                                                 : core::MergeSound::AsStored));
              });
    return {true};
}

CommandResult Workspace::mergeTracks(const std::vector<core::TrackId>& sources,
                                     core::TrackId target, core::MergeSound sound)
{
    const auto& song = document_.underlying();
    const auto names = trackNames(song, sources);
    const auto into = trackName(song, target);
    std::variant<core::Merged, core::MergeRefusal> result = core::MergeRefusal{};
    document_.edit("Merge " + names + " into " + into, view().place(), [&](core::Song& edited)
                   { result = core::mergeTracks(edited, sources, target, sound); });
    endVisual();
    refresh();
    if (const auto* refusal = std::get_if<core::MergeRefusal>(&result))
    {
        const auto& now = document_.underlying();
        return {false,
                refusal->track == target ? refusal->reason
                                         : trackName(now, refusal->track) + ": " + refusal->reason,
                true, true};
    }
    const auto& merged = std::get<core::Merged>(result);
    auto message = "Merged " + names + " into " + into + ": " + std::to_string(merged.events) +
                   (merged.events == 1 ? " event" : " events");
    if (merged.ramps > 0)
        message +=
            " and " + std::to_string(merged.ramps) + (merged.ramps == 1 ? " ramp" : " ramps");
    if (sound == core::MergeSound::AsOnSource)
        message += ", track settings processed";
    if (merged.leftInPlace > 0)
        message += "; quantise left " + std::to_string(merged.leftInPlace) +
                   (merged.leftInPlace == 1 ? " note" : " notes") + " where stored";
    if (merged.quantizeFallback)
        message += "; quantise would reverse pedals, so not applied";
    return {true, std::move(message)};
}

} // namespace modal::ui
